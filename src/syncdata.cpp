#include "syncdata.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QMessageAuthenticationCode>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

#include "gnawire.h"

namespace {

QString str(const char *s) { return QString::fromLatin1(s); }

// Without I, L, O and U (Crockford's base 32).
const char alphabet[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
constexpr int randomPart = 17;
constexpr int checkPart = 3;

QByteArray check(const QByteArray &random)
{
    return QCryptographicHash::hash("hermod sync code" + random, QCryptographicHash::Sha256).left(checkPart);
}

QByteArray bytesOf(const QString &tidy)
{
    QByteArray out;
    quint32 bits = 0;
    int count = 0;
    for (const QChar c : tidy) {
        const char *at = c.unicode() < 128 && c.unicode() ? strchr(alphabet, char(c.unicode())) : nullptr;
        if (!at)
            return {};
        bits = (bits << 5) | quint32(at - alphabet);
        count += 5;
        if (count >= 8) {
            count -= 8;
            out += char((bits >> count) & 0xff);
        }
    }
    return out;
}

QJsonArray stampOf(const SyncData::Stamp &s) { return { double(s.time), s.by }; }
SyncData::Stamp stampFrom(const QJsonArray &a, int at, qint64 now)
{
    SyncData::Stamp s;
    s.time = qint64(a.at(at).toDouble());
    s.by = a.at(at + 1).toString();
    // From a clock that's wrong: it would win for years.
    if (s.time > now + SyncData::day)
        s.time = now;
    return s;
}

qint64 weekOf(qint64 time) { return time / (7 * SyncData::day); }

} // namespace

// ---- the code and the files

QString SyncWire::newCode()
{
    const QByteArray random = GnaWire::randomBytes(randomPart);
    if (random.size() != randomPart)
        return {};
    const QByteArray all = random + check(random);
    QString out;
    quint32 bits = 0;
    int count = 0, written = 0;
    for (const char c : all) {
        bits = (bits << 8) | quint8(c);
        count += 8;
        while (count >= 5) {
            count -= 5;
            if (written > 0 && written % 4 == 0)
                out += QLatin1Char('-');
            out += QLatin1Char(alphabet[(bits >> count) & 31]);
            ++written;
        }
    }
    return out;
}

QString SyncWire::tidyCode(const QString &typed)
{
    QString plain;
    for (QChar c : typed.toUpper()) {
        if (c == QLatin1Char('O'))
            c = QLatin1Char('0');
        else if (c == QLatin1Char('I') || c == QLatin1Char('L'))
            c = QLatin1Char('1');
        if (c.isLetterOrNumber())
            plain += c;
    }
    const QByteArray all = bytesOf(plain);
    if (plain.size() != 32 || all.size() != randomPart + checkPart || check(all.left(randomPart)) != all.mid(randomPart))
        return {};
    QString out;
    for (int i = 0; i < plain.size(); i += 4)
        out += (i ? str("-") : QString()) + plain.mid(i, 4);
    return out;
}

SyncWire::Keys SyncWire::keysOf(const QString &code)
{
    const QString tidy = tidyCode(code);
    if (tidy.isEmpty())
        return {};
    const QByteArray root = bytesOf(QString(tidy).remove(QLatin1Char('-'))).left(randomPart);
    const auto key = [&root](const char *what) { return QMessageAuthenticationCode::hash(what, root, QCryptographicHash::Sha256); };
    return { key("hermod sync: files"), key("hermod sync: names") };
}

QByteArray SyncWire::pack(const Keys &keys, const QString &name, const QJsonObject &content)
{
    return GnaWire::seal(keys.files, { { { str("v"), version } }, qCompress(QJsonDocument(content).toJson(QJsonDocument::Compact)) },
                         "hermod-sync/" + name.toUtf8());
}

bool SyncWire::unpack(const Keys &keys, const QString &name, const QByteArray &sealed, QJsonObject *content)
{
    GnaWire::Packet packet;
    if (!keys.isValid() || !GnaWire::open(keys.files, sealed, "hermod-sync/" + name.toUtf8(), &packet, largest))
        return false;
    *content = QJsonDocument::fromJson(qUncompress(packet.body)).object();
    // What a newer Hermod wrote may mean something else.
    content->insert(str("v"), packet.head.value(str("v")).toInt());
    return true;
}

bool SyncWire::splitName(const QString &name, QString *computer, QString *kind)
{
    static const QRegularExpression form(str("\\A([0-9a-f]{16})-(state|tabs|w[0-9]{1,6})\\z"));
    const QRegularExpressionMatch m = form.match(name);
    if (!m.hasMatch())
        return false;
    *computer = m.captured(1);
    *kind = m.captured(2);
    return true;
}

// ---- the database

SyncData::SyncData(const QString &connection, const QString &backups)
    : m_connection(connection), m_backups(backups)
{
    exec(str("CREATE TABLE IF NOT EXISTS sync_settings (key TEXT PRIMARY KEY, value TEXT)"));
    exec(str("CREATE TABLE IF NOT EXISTS sync_items (key TEXT PRIMARY KEY, data TEXT)"));
    // History: what's known of a page ("own": it was last opened here), and
    // what was removed. Pages go by a name that says nothing (key()).
    exec(str("CREATE TABLE IF NOT EXISTS sync_pages (key BLOB PRIMARY KEY, last INTEGER, own INTEGER)"));
    exec(str("CREATE TABLE IF NOT EXISTS sync_gone (key BLOB PRIMARY KEY, until INTEGER)"));
    exec(str("CREATE TABLE IF NOT EXISTS sync_files (name TEXT PRIMARY KEY, tag TEXT, hash BLOB)"));
    exec(str("CREATE TABLE IF NOT EXISTS sync_computers (id TEXT PRIMARY KEY, name TEXT, seen INTEGER, tabs TEXT, removed INTEGER DEFAULT 0)"));
    // A folder's name everywhere (its id is only this computer's). Folders made
    // since have none yet.
    QSqlQuery q(db());
    bool has = false;
    q.exec(str("PRAGMA table_info(folders)"));
    while (q.next())
        has = has || q.value(1).toString() == QLatin1String("uid");
    q.finish();
    if (!has)
        exec(str("ALTER TABLE folders ADD COLUMN uid TEXT"));
}

bool SyncData::exec(const QString &sql, const QVariantList &values) const
{
    QSqlQuery q(db());
    q.prepare(sql);
    for (const QVariant &v : values)
        q.addBindValue(v);
    if (q.exec())
        return true;
    if (m_error.isEmpty())
        m_error = q.lastError().text().trimmed();
    return false;
}

QString SyncData::setting(const QString &key, const QString &otherwise) const
{
    QSqlQuery q(db());
    q.prepare(str("SELECT value FROM sync_settings WHERE key = ?"));
    q.addBindValue(key);
    return q.exec() && q.next() ? q.value(0).toString() : otherwise;
}

void SyncData::set(const QString &key, const QString &value)
{
    exec(str("INSERT OR REPLACE INTO sync_settings (key, value) VALUES (?, ?)"), { key, value });
}

void SyncData::want(const QString &what, bool yes)
{
    if ((setting(what, what == QLatin1String("passwords") ? str("0") : str("1")) == QLatin1String("1")) == yes)
        return;
    db().transaction();
    set(what, yes ? str("1") : str("0"));
    if (what == QLatin1String("bookmarks")) {
        exec(str("DELETE FROM sync_items"));
        exec(str("UPDATE folders SET uid = NULL"));
        set(str("joined"), str("0"));
    } else if (what == QLatin1String("history")) {
        exec(str("DELETE FROM sync_pages"));
        exec(str("DELETE FROM sync_gone"));
    }
    readAgain(); // this part was passed over
    db().commit();
}

void SyncData::readAgain() { exec(str("UPDATE sync_files SET tag = '' WHERE hash IS NULL")); }

void SyncData::begin(bool joining)
{
    db().transaction();
    for (const char *table : { "sync_items", "sync_pages", "sync_gone", "sync_files", "sync_computers" })
        exec(str("DELETE FROM ") + str(table));
    exec(str("UPDATE folders SET uid = NULL"));
    set(str("joined"), joining ? str("0") : str("starting"));
    set(str("me"), QString::fromLatin1(GnaWire::randomBytes(8).toHex()));
    set(str("run"), QString());
    set(str("nextRun"), QString());
    db().commit();
}

void SyncData::becomeAnother()
{
    db().transaction();
    // What's known stays right; only the files are another computer's now.
    exec(str("DELETE FROM sync_files"));
    exec(str("DELETE FROM sync_computers WHERE id = ?"), { me() });
    set(str("me"), QString::fromLatin1(GnaWire::randomBytes(8).toHex()));
    set(str("run"), QString());
    set(str("nextRun"), QString());
    db().commit();
}

void SyncData::end()
{
    db().transaction();
    for (const char *table : { "sync_items", "sync_pages", "sync_gone", "sync_files", "sync_computers", "sync_settings" })
        exec(str("DELETE FROM ") + str(table));
    exec(str("UPDATE folders SET uid = NULL"));
    db().commit();
}

QString SyncData::key(QChar kind, const QString &url) const
{
    return kind + QLatin1Char(':')
            + QString::fromLatin1(QMessageAuthenticationCode::hash(url.toUtf8(), m_keys.names, QCryptographicHash::Sha256).left(16).toHex());
}

SyncData::Item SyncData::itemFrom(const QString &key, const QJsonObject &o, qint64 now)
{
    const QJsonArray e = o.value(str("e")).toArray(), n = o.value(str("n")).toArray(), p = o.value(str("p")).toArray();
    Item i;
    i.kind = key.isEmpty() ? QChar() : key.at(0);
    i.alive = e.at(0).toInt() == 1;
    i.aliveAt = stampFrom(e, 1, now);
    i.name = n.at(0).toString();
    i.nameAt = stampFrom(n, 1, now);
    i.parent = p.at(0).toString();
    i.pos = p.at(1).toDouble();
    i.placeAt = stampFrom(p, 2, now);
    i.url = o.value(str("u")).toString();
    i.added = qint64(o.value(str("a")).toDouble());
    return i;
}

SyncData::Items SyncData::items() const
{
    Items out;
    QSqlQuery q(db());
    q.setForwardOnly(true);
    q.exec(str("SELECT key, data FROM sync_items"));
    const qint64 ever = std::numeric_limits<qint64>::max() / 2;
    while (q.next())
        out.insert(q.value(0).toString(), itemFrom(q.value(0).toString(), QJsonDocument::fromJson(q.value(1).toString().toUtf8()).object(), ever));
    return out;
}

// This computer's clock was wrong when something was changed, and the others
// didn't believe it (stampFrom): neither may this one.
SyncData::Items SyncData::clamped(Items items, qint64 now)
{
    for (Item &i : items)
        for (Stamp *s : { &i.aliveAt, &i.nameAt, &i.placeAt })
            if (s->time > now + day)
                s->time = now;
    return items;
}

static QJsonObject jsonOf(const SyncData::Item &i)
{
    const auto with = [](QJsonArray values, const SyncData::Stamp &s) {
        for (const QJsonValue &v : stampOf(s))
            values.append(v);
        return values;
    };
    QJsonObject o { { str("e"), with({ i.alive ? 1 : 0 }, i.aliveAt) },
                    { str("n"), with({ i.name }, i.nameAt) },
                    { str("p"), with({ i.parent, i.pos }, i.placeAt) } };
    if (!i.url.isEmpty())
        o.insert(str("u"), i.url);
    if (i.added)
        o.insert(str("a"), double(i.added));
    return o;
}

void SyncData::save(const Items &before, const Items &after)
{
    const auto text = [](const Item &i) { return QString::fromUtf8(QJsonDocument(jsonOf(i)).toJson(QJsonDocument::Compact)); };
    for (auto it = after.begin(); it != after.end(); ++it) {
        const QString now = text(it.value());
        const auto old = before.constFind(it.key());
        if (old == before.constEnd() || text(*old) != now)
            exec(str("INSERT OR REPLACE INTO sync_items (key, data) VALUES (?, ?)"), { it.key(), now });
    }
    for (auto it = before.begin(); it != before.end(); ++it)
        if (!after.contains(it.key()))
            exec(str("DELETE FROM sync_items WHERE key = ?"), { it.key() });
}

// A time later than every change known, even if this computer's clock is slow.
qint64 SyncData::tick(const Items &items, qint64 now) const
{
    qint64 latest = now - 1;
    for (const Item &i : items)
        latest = std::max({ latest, i.aliveAt.time, i.nameAt.time, i.placeAt.time });
    return latest + 1;
}

// ---- what's here

SyncData::Local SyncData::readLocal(bool first)
{
    struct Folder { qint64 id; QString uid; QString name; qint64 parent; double pos; };
    QList<Folder> folders;
    QHash<qint64, int> at;
    QSqlQuery q(db());
    q.setForwardOnly(true);
    q.exec(str("SELECT id, uid, name, parent, COALESCE(pos, 0) FROM folders ORDER BY id"));
    while (q.next()) {
        at.insert(q.value(0).toLongLong(), int(folders.size()));
        folders.append({ q.value(0).toLongLong(), q.value(1).toString(), q.value(2).toString(), q.value(3).toLongLong(), q.value(4).toDouble() });
    }
    q.finish();
    // A new folder gets a name of its own. At first, though, folders with the
    // same name in the same place are the same one on every computer.
    QSet<QString> taken;
    for (const Folder &f : std::as_const(folders))
        taken.insert(f.uid);
    for (bool more = true; more;) {
        more = false;
        for (Folder &f : folders) {
            const bool top = !at.contains(f.parent) || f.parent == f.id;
            if (!f.uid.isEmpty() || (!top && folders.at(at.value(f.parent)).uid.isEmpty()))
                continue;
            const QString parent = top ? QString() : folders.at(at.value(f.parent)).uid;
            for (int n = 1; f.uid.isEmpty() || taken.contains(f.uid); ++n)
                f.uid = first ? key(QLatin1Char('f'), parent + QLatin1Char('\n') + f.name + QLatin1Char('\n') + QString::number(n)).mid(2)
                              : QString::fromLatin1(GnaWire::randomBytes(16).toHex());
            taken.insert(f.uid);
            exec(str("UPDATE folders SET uid = ? WHERE id = ?"), { f.uid, f.id });
            more = true;
        }
    }

    Local out;
    const auto folderKey = [&](qint64 id, qint64 self) {
        return id == self || !at.contains(id) || folders.at(at.value(id)).uid.isEmpty() ? QString() : str("f:") + folders.at(at.value(id)).uid;
    };
    const auto add = [&out](const Row &r) {
        out.rows.insert(r.key, r);
        out.order[r.parent].append(r.key);
    };
    for (const Folder &f : std::as_const(folders)) {
        if (f.uid.isEmpty())
            continue; // in a circle: nowhere to be seen
        Row r;
        r.key = str("f:") + f.uid;
        r.id = f.id;
        r.name = f.name;
        r.parent = folderKey(f.parent, f.id);
        r.pos = f.pos;
        out.folderIds.insert(r.key, f.id);
        add(r);
    }
    q.exec(str("SELECT url, title, added, folder, COALESCE(pos, added) FROM bookmarks ORDER BY rowid"));
    while (q.next()) {
        Row r;
        r.url = q.value(0).toString();
        r.key = key(QLatin1Char('b'), r.url);
        r.name = q.value(1).toString();
        r.added = q.value(2).toLongLong();
        r.parent = folderKey(q.value(3).toLongLong(), -1);
        r.pos = q.value(4).toDouble();
        add(r);
    }
    // As Store._itemsIn has them.
    for (QStringList &order : out.order)
        std::stable_sort(order.begin(), order.end(), [&out](const QString &a, const QString &b) { return out.rows[a].pos < out.rows[b].pos; });
    q.exec(str("SELECT url, title, added, read FROM reading"));
    while (q.next()) {
        Row r;
        r.url = q.value(0).toString();
        r.key = key(QLatin1Char('r'), r.url);
        r.name = q.value(1).toString();
        r.added = q.value(2).toLongLong();
        r.pos = q.value(3).toInt() == 1 ? 1 : 0;
        out.rows.insert(r.key, r);
    }
    return out;
}

// The items of a folder are in this order now. As few as possible get a new
// place, so that moving one here and another one there both last.
void SyncData::place(Items &items, const QString &folder, const QStringList &order, const Stamp &stamp)
{
    // The longest row of items that are in order already stays put.
    QList<int> ends, before(order.size(), -1);
    const auto less = [&](int a, int b) {
        const Item &x = items[order.at(a)], &y = items[order.at(b)];
        return x.pos != y.pos ? x.pos < y.pos : order.at(a) < order.at(b);
    };
    for (int i = 0; i < order.size(); ++i) {
        const Item &item = items[order.at(i)];
        if (item.parent != folder || item.placeAt.time == 0)
            continue;
        const auto at = std::lower_bound(ends.begin(), ends.end(), i, less);
        if (at != ends.begin())
            before[i] = *(at - 1);
        if (at == ends.end())
            ends.append(i);
        else
            *at = i;
    }
    QList<bool> stays(order.size(), false);
    for (int i = ends.isEmpty() ? -1 : ends.last(); i >= 0; i = before.at(i))
        stays[i] = true;

    const auto put = [&](int i, double pos) {
        Item &item = items[order.at(i)];
        item.parent = folder;
        item.pos = pos;
        item.placeAt = stamp;
    };
    for (int i = 0; i < order.size();) {
        if (stays.at(i)) {
            ++i;
            continue;
        }
        int end = i;
        while (end < order.size() && !stays.at(end))
            ++end;
        const int n = end - i;
        const bool hasBefore = i > 0, hasAfter = end < order.size();
        const double from = hasBefore ? items[order.at(i - 1)].pos : 0;
        const double to = hasAfter ? items[order.at(end)].pos : 0;
        if (hasBefore && hasAfter && to - from < 1e-6 * (n + 1)) {
            // No room left between them: all get new places.
            for (int k = 0; k < order.size(); ++k)
                put(k, k + 1);
            return;
        }
        for (int k = 0; k < n; ++k)
            put(i + k, hasBefore && hasAfter ? from + (to - from) * (k + 1) / (n + 1) : hasAfter ? to - n + k : from + k + 1);
        i = end;
    }
}

void SyncData::absorbItems(Items &items, qint64 now, Local *local)
{
    *local = readLocal(!joined());
    // When joining, what the other computers have counts for more.
    const Stamp stamp { joining() ? 1 : tick(items, now), me() };
    for (const Row &r : std::as_const(local->rows)) {
        Item &i = items[r.key];
        const bool isNew = i.aliveAt.time == 0 || !i.alive;
        i.kind = r.key.at(0);
        if (isNew) {
            i.alive = true;
            i.aliveAt = stamp;
            i.url = r.url;
            i.added = r.added;
        }
        if (isNew || i.name != r.name) {
            i.name = r.name;
            i.nameAt = stamp;
        }
        if (i.kind == QLatin1Char('r') && (isNew || i.pos != r.pos)) {
            i.pos = r.pos;
            i.placeAt = stamp;
        }
        if (isNew && i.kind != QLatin1Char('r'))
            i.placeAt = {}; // place() gives it one
    }
    for (auto it = local->order.constBegin(); it != local->order.constEnd(); ++it)
        place(items, it.key(), it.value(), stamp);
    for (auto it = items.begin(); it != items.end(); ++it) {
        if (it->alive && !local->rows.contains(it.key())) {
            it->alive = false;
            it->aliveAt = stamp;
        }
        if (!it->alive && it->kind != QLatin1Char('f')) {
            // Nothing is kept of it but that it's gone. (A folder keeps its
            // name: it comes back if another computer put something in it.)
            it->name.clear();
            it->url.clear();
        }
    }
}

// ---- what the others have

void SyncData::mergeItem(Items &items, const QString &key, const Item &theirs)
{
    const auto found = items.find(key);
    if (found == items.end()) {
        items.insert(key, theirs);
        return;
    }
    Item &i = *found;
    if (i.aliveAt < theirs.aliveAt) {
        i.alive = theirs.alive;
        i.aliveAt = theirs.aliveAt;
    }
    // The same change, but without the name of something that's gone.
    if (i.nameAt < theirs.nameAt || (i.nameAt == theirs.nameAt && i.name.isEmpty())) {
        i.name = theirs.name;
        i.nameAt = theirs.nameAt;
    }
    if (i.placeAt < theirs.placeAt) {
        i.parent = theirs.parent;
        i.pos = theirs.pos;
        i.placeAt = theirs.placeAt;
    }
    if (i.url.isEmpty())
        i.url = theirs.url;
    if (!i.added || (theirs.added && theirs.added < i.added))
        i.added = theirs.added;
}

// What two computers did at the same time can leave a bookmark in a folder
// that's gone, or two folders inside each other. Every computer mends that
// the same way.
void SyncData::repair(Items &items, qint64 now) const
{
    const Stamp stamp { tick(items, now), me() };
    const auto toTop = [&](Item &i) {
        i.parent.clear();
        i.placeAt = stamp;
    };
    QStringList keys = items.keys();
    keys.sort();
    for (bool more = true; more;) {
        more = false;
        for (const QString &k : std::as_const(keys)) {
            Item &i = items[k];
            if (!i.alive || i.kind == QLatin1Char('r') || i.parent.isEmpty())
                continue;
            const auto folder = items.find(i.parent);
            if (folder == items.end() || folder->kind != QLatin1Char('f')) {
                toTop(i);
            } else if (!folder->alive) {
                folder->alive = true;
                folder->aliveAt = stamp;
                more = true;
            }
        }
    }
    for (const QString &k : std::as_const(keys)) {
        if (!items[k].alive || items[k].kind != QLatin1Char('f'))
            continue;
        QStringList path { k };
        for (QString at = items[k].parent; !at.isEmpty(); at = items[at].parent) {
            if (path.contains(at)) {
                // keys are sorted, so the first one of a circle is found first.
                if (at == k)
                    toTop(items[k]);
                break;
            }
            path.append(at);
        }
    }
}

void SyncData::apply(const Items &items, const Local &local, qint64 now, Outcome *outcome)
{
    int leaving = 0;
    for (auto it = local.rows.begin(); it != local.rows.end(); ++it)
        leaving += it.key().startsWith(QLatin1Char('b')) && !items.value(it.key()).alive;
    if (leaving >= manyRemoved) {
        const QString error = backUp(now);
        if (!error.isEmpty()) {
            m_error = error;
            return;
        }
    }

    QHash<QString, qint64> ids = local.folderIds;
    for (auto it = local.rows.begin(); it != local.rows.end(); ++it) {
        if (items.value(it.key()).alive)
            continue;
        const QChar kind = it.key().at(0);
        if (kind == QLatin1Char('f'))
            exec(str("DELETE FROM folders WHERE id = ?"), { it->id });
        else
            exec(kind == QLatin1Char('b') ? str("DELETE FROM bookmarks WHERE url = ?") : str("DELETE FROM reading WHERE url = ?"), { it->url });
        (kind == QLatin1Char('r') ? outcome->reading : outcome->bookmarks) = true;
    }
    QMap<QString, QStringList> order;
    for (auto it = items.begin(); it != items.end(); ++it) {
        const Item &i = *it;
        if (!i.alive)
            continue;
        const auto here = local.rows.constFind(it.key());
        const bool isNew = here == local.rows.constEnd();
        if (i.kind == QLatin1Char('r')) {
            if (isNew)
                exec(str("INSERT OR REPLACE INTO reading (url, title, added, read) VALUES (?, ?, ?, ?)"), { i.url, i.name, i.added, i.pos == 1 ? 1 : 0 });
            else if (here->name != i.name || here->pos != i.pos)
                exec(str("UPDATE reading SET title = ?, read = ? WHERE url = ?"), { i.name, i.pos == 1 ? 1 : 0, i.url });
            else
                continue;
            outcome->reading = true;
            continue;
        }
        order[i.parent].append(it.key());
        if (!isNew && here->name == i.name)
            continue;
        outcome->bookmarks = true;
        if (i.kind == QLatin1Char('b')) {
            if (isNew)
                exec(str("INSERT OR REPLACE INTO bookmarks (url, title, added, folder, pos) VALUES (?, ?, ?, 0, 0)"), { i.url, i.name, i.added });
            else
                exec(str("UPDATE bookmarks SET title = ? WHERE url = ?"), { i.name, i.url });
        } else if (!isNew) {
            exec(str("UPDATE folders SET name = ? WHERE id = ?"), { i.name, here->id });
        } else {
            QSqlQuery q(db());
            q.prepare(str("INSERT INTO folders (name, parent, pos, uid) VALUES (?, 0, 0, ?)"));
            q.addBindValue(i.name);
            q.addBindValue(it.key().mid(2));
            if (!q.exec() && m_error.isEmpty())
                m_error = q.lastError().text();
            ids.insert(it.key(), q.lastInsertId().toLongLong());
        }
    }
    // Only folders where something moved are written.
    for (auto it = order.begin(); it != order.end(); ++it) {
        QStringList &keys = it.value();
        std::sort(keys.begin(), keys.end(), [&items](const QString &a, const QString &b) {
            const double x = items[a].pos, y = items[b].pos;
            return x != y ? x < y : a < b;
        });
        if (local.order.value(it.key()) == keys)
            continue;
        outcome->bookmarks = true;
        const qint64 folder = it.key().isEmpty() ? 0 : ids.value(it.key());
        for (int n = 0; n < keys.size(); ++n) {
            if (keys.at(n).startsWith(QLatin1Char('f')))
                exec(str("UPDATE folders SET parent = ?, pos = ? WHERE id = ?"), { folder, n + 1, ids.value(keys.at(n)) });
            else
                exec(str("UPDATE bookmarks SET folder = ?, pos = ? WHERE url = ?"), { folder, n + 1, items[keys.at(n)].url });
        }
    }
}

// ---- history

static const QByteArray everything = QByteArrayLiteral("*");

void SyncData::absorbHistory(qint64 now, QHash<QByteArray, QString> *urls)
{
    struct Known { qint64 last; bool own; };
    QHash<QByteArray, Known> known;
    QSqlQuery q(db());
    q.setForwardOnly(true);
    q.exec(str("SELECT key, last, own FROM sync_pages"));
    while (q.next())
        known.insert(q.value(0).toByteArray(), { q.value(1).toLongLong(), q.value(2).toInt() == 1 });
    q.exec(str("SELECT url, last FROM history WHERE last >= %1").arg(now - historyKept));
    while (q.next()) {
        const QString url = q.value(0).toString();
        const qint64 last = q.value(1).toLongLong();
        const QByteArray k = QMessageAuthenticationCode::hash(url.toUtf8(), m_keys.names, QCryptographicHash::Sha256).left(16);
        urls->insert(k, url);
        const auto it = known.constFind(k);
        if (it == known.constEnd() || it->last != last)
            exec(str("INSERT OR REPLACE INTO sync_pages (key, last, own) VALUES (?, ?, 1)"), { k, last });
    }
    q.exec(str("SELECT 1 FROM history LIMIT 1"));
    const bool none = !q.next();
    q.finish();
    bool removed = false;
    for (auto it = known.begin(); it != known.end(); ++it) {
        if (urls->contains(it.key()))
            continue;
        exec(str("DELETE FROM sync_pages WHERE key = ?"), { it.key() });
        if (it->last < now - historyKept)
            continue;
        removed = true;
        if (!none)
            exec(str("INSERT OR REPLACE INTO sync_gone (key, until) VALUES (?, ?)"), { it.key(), now });
    }
    if (removed && none) {
        exec(str("DELETE FROM sync_gone"));
        exec(str("INSERT INTO sync_gone (key, until) VALUES (?, ?)"), { everything, now });
    }
    exec(str("DELETE FROM sync_gone WHERE until < ?"), { now - historyKept });
}

void SyncData::mergeHistory(const QList<File> &files, qint64 now, QHash<QByteArray, QString> &urls, Outcome *outcome)
{
    QHash<QByteArray, qint64> gone;
    QSqlQuery q(db());
    q.setForwardOnly(true);
    q.exec(str("SELECT key, until FROM sync_gone"));
    while (q.next())
        gone.insert(q.value(0).toByteArray(), q.value(1).toLongLong());
    QHash<QByteArray, qint64> last;
    q.exec(str("SELECT key, last FROM sync_pages"));
    while (q.next())
        last.insert(q.value(0).toByteArray(), q.value(1).toLongLong());
    q.finish();

    // What was removed first, whichever file says so.
    for (const File &f : files) {
        const QJsonObject theirs = f.content.value(str("gone")).toObject();
        for (auto it = theirs.begin(); it != theirs.end(); ++it) {
            const QByteArray k = it.key() == QLatin1String("*") ? everything : QByteArray::fromHex(it.key().toLatin1());
            const qint64 until = std::min(qint64(it.value().toDouble()), now);
            if (until < now - historyKept || until <= gone.value(k))
                continue;
            gone.insert(k, until);
            exec(str("INSERT OR REPLACE INTO sync_gone (key, until) VALUES (?, ?)"), { k, until });
            if (k == everything) {
                QSqlQuery d(db());
                d.prepare(str("DELETE FROM history WHERE last <= ?"));
                d.addBindValue(until);
                d.exec();
                outcome->history = outcome->history || d.numRowsAffected() > 0;
                exec(str("DELETE FROM sync_pages WHERE last <= ?"), { until });
                last.removeIf([until](const std::pair<const QByteArray &, qint64 &> p) { return p.second <= until; });
            } else if (last.contains(k) && last.value(k) <= until) {
                exec(str("DELETE FROM history WHERE url = ?"), { urls.value(k) });
                exec(str("DELETE FROM sync_pages WHERE key = ?"), { k });
                last.remove(k);
                outcome->history = true;
            }
        }
    }
    const qint64 all = gone.value(everything);
    for (const File &f : files) {
        for (const QJsonValue &v : f.content.value(str("pages")).toArray()) {
            const QJsonArray a = v.toArray(); // address, title, last, visits
            const QString url = a.at(0).toString();
            const qint64 when = std::min(qint64(a.at(2).toDouble()), now);
            if (url.isEmpty() || when < now - historyKept || when <= all)
                continue;
            const QByteArray k = QMessageAuthenticationCode::hash(url.toUtf8(), m_keys.names, QCryptographicHash::Sha256).left(16);
            if (when <= gone.value(k) || when <= last.value(k))
                continue;
            last.insert(k, when);
            urls.insert(k, url);
            exec(str("INSERT INTO history (url, title, visits, last) VALUES (?, ?, ?, ?) ON CONFLICT(url) DO UPDATE SET "
                     "visits = MAX(visits, excluded.visits), last = excluded.last, "
                     "title = CASE WHEN excluded.title <> '' THEN excluded.title ELSE history.title END"),
                 { url, a.at(1).toString(), std::max(1, a.at(3).toInt()), when });
            exec(str("INSERT OR REPLACE INTO sync_pages (key, last, own) VALUES (?, ?, 0)"), { k, when });
            outcome->history = true;
        }
    }
}

// ---- together

QString SyncData::absorb(qint64 now)
{
    m_error.clear();
    if (!exec(str("BEGIN IMMEDIATE")))
        return m_error;
    if (wantsBookmarks()) {
        const Items before = items();
        Items after = clamped(before, now);
        Local local;
        absorbItems(after, now, &local);
        save(before, after);
    }
    if (wantsHistory()) {
        QHash<QByteArray, QString> urls;
        absorbHistory(now, &urls);
    }
    if (m_error.isEmpty())
        exec(str("COMMIT"));
    else
        QSqlQuery(db()).exec(str("ROLLBACK"));
    return m_error;
}

SyncData::Outcome SyncData::merge(const QList<File> &files, qint64 now)
{
    Outcome outcome;
    m_error.clear();
    if (!exec(str("BEGIN IMMEDIATE"))) {
        outcome.error = m_error;
        return outcome;
    }
    QList<File> good;
    for (const File &f : files) {
        QString computer, kind;
        if (!SyncWire::splitName(f.name, &computer, &kind))
            continue;
        exec(str("INSERT OR REPLACE INTO sync_files (name, tag, hash) VALUES (?, ?, NULL)"), { f.name, f.tag });
        if (f.content.isEmpty() || f.content.value(str("v")).toInt() > SyncWire::version || isRemoved(computer))
            continue;
        const qint64 written = std::min(qint64(f.content.value(str("seen")).toDouble()), now);
        if (kind == QLatin1String("state")) {
            exec(str("INSERT INTO sync_computers (id, name, seen) VALUES (?, ?, ?) "
                     "ON CONFLICT(id) DO UPDATE SET name = excluded.name, seen = excluded.seen"),
                 { computer, f.content.value(str("name")).toString().left(100), written });
            for (const QJsonValue &v : f.content.value(str("removed")).toArray()) {
                if (v.toString() == me())
                    outcome.removedMe = true;
                exec(str("INSERT INTO sync_computers (id, removed) VALUES (?, 1) ON CONFLICT(id) DO UPDATE SET removed = 1, tabs = NULL"),
                     { v.toString() });
            }
            // It may still have what was deleted so long ago that nobody
            // remembers it.
            if (written < now - computerKept)
                continue;
        } else if (kind == QLatin1String("tabs")) {
            exec(str("INSERT INTO sync_computers (id, seen, tabs) VALUES (?, 0, ?) ON CONFLICT(id) DO UPDATE SET tabs = excluded.tabs"),
                 { computer, QString::fromUtf8(QJsonDocument(f.content.value(str("tabs")).toArray()).toJson(QJsonDocument::Compact)) });
        }
        good.append(f);
    }
    if (outcome.removedMe) {
        QSqlQuery(db()).exec(str("ROLLBACK"));
        return outcome;
    }

    if (wantsBookmarks()) {
        const Items before = items();
        Items after = clamped(before, now);
        Local local;
        absorbItems(after, now, &local);
        const Items mine = after;
        QSet<QString> theirs;
        for (const File &f : std::as_const(good)) {
            const QJsonObject list = f.content.value(str("items")).toObject();
            for (auto it = list.begin(); it != list.end(); ++it) {
                const Item i = itemFrom(it.key(), it.value().toObject(), now);
                const bool page = i.kind == QLatin1Char('b') || i.kind == QLatin1Char('r');
                if ((!page && i.kind != QLatin1Char('f')) || !std::isfinite(i.pos) || (page && i.alive && i.url.isEmpty()))
                    continue;
                theirs.insert(it.key());
                mergeItem(after, it.key(), i);
            }
        }
        if (joining()) {
            // Joining never takes anything away here, and what only this
            // computer has goes after what the others have.
            const Stamp stamp { tick(after, now), me() };
            QMap<QString, double> last;
            for (auto it = after.begin(); it != after.end(); ++it) {
                if (!it->alive && mine.value(it.key()).alive && mine.contains(it.key())) {
                    const Item &was = mine[it.key()];
                    it->alive = true;
                    it->aliveAt = stamp;
                    it->name = was.name;
                    it->nameAt = stamp;
                    it->url = was.url;
                    it->parent = was.parent;
                    it->pos = was.pos;
                    it->placeAt = stamp;
                    theirs.remove(it.key());
                } else if (it->alive && theirs.contains(it.key())) {
                    last[it->parent] = std::max(last.value(it->parent, 0), it->pos);
                }
            }
            for (auto it = after.begin(); it != after.end(); ++it) {
                if (!it->alive || theirs.contains(it.key()))
                    continue;
                if (it->kind != QLatin1Char('r'))
                    it->pos += last.value(it->parent, 0);
                // From now on it counts like anything else.
                it->aliveAt = it->nameAt = it->placeAt = stamp;
            }
            const QString error = backUp(now);
            if (!error.isEmpty() && m_error.isEmpty())
                m_error = error;
        }
        set(str("joined"), str("1"));
        repair(after, now);
        for (auto it = after.begin(); it != after.end();) {
            if (!it->alive && it->kind != QLatin1Char('f')) {
                it->name.clear();
                it->url.clear();
            }
            if (!it->alive && it->aliveAt.time < now - goneKept)
                it = after.erase(it);
            else
                ++it;
        }
        if (m_error.isEmpty())
            apply(after, local, now, &outcome);
        save(before, after);
    }
    if (wantsHistory()) {
        QHash<QByteArray, QString> urls;
        absorbHistory(now, &urls);
        mergeHistory(good, now, urls, &outcome);
    }
    if (m_error.isEmpty() && exec(str("COMMIT")))
        return outcome;
    QSqlQuery(db()).exec(str("ROLLBACK"));
    Outcome failed;
    failed.error = m_error;
    return failed;
}

QMap<QString, QJsonObject> SyncData::files(qint64 now) const
{
    QMap<QString, QJsonObject> out;
    const QString mine = me() + QLatin1Char('-');
    QJsonObject state { { str("name"), setting(str("name")) } };
    QJsonArray removed;
    QSqlQuery q(db());
    q.setForwardOnly(true);
    q.exec(str("SELECT id FROM sync_computers WHERE removed = 1 ORDER BY id"));
    while (q.next())
        removed.append(q.value(0).toString());
    if (!removed.isEmpty())
        state.insert(str("removed"), removed);
    if (wantsBookmarks()) {
        QJsonObject list;
        const Items all = items();
        for (auto it = all.begin(); it != all.end(); ++it)
            list.insert(it.key(), jsonOf(*it));
        state.insert(str("items"), list);
    }
    if (wantsHistory()) {
        QJsonObject gone;
        q.exec(str("SELECT key, until FROM sync_gone"));
        while (q.next())
            gone.insert(q.value(0).toByteArray() == everything ? str("*") : QString::fromLatin1(q.value(0).toByteArray().toHex()), q.value(1).toDouble());
        state.insert(str("gone"), gone);

        QSet<QByteArray> own;
        q.exec(str("SELECT key FROM sync_pages WHERE own = 1"));
        while (q.next())
            own.insert(q.value(0).toByteArray());
        QMap<qint64, QJsonArray> weeks;
        q.exec(str("SELECT url, title, last, visits FROM history WHERE last >= %1 ORDER BY last, url").arg(now - historyKept));
        while (q.next()) {
            const QString url = q.value(0).toString();
            if (own.contains(QMessageAuthenticationCode::hash(url.toUtf8(), m_keys.names, QCryptographicHash::Sha256).left(16)))
                weeks[weekOf(q.value(2).toLongLong())].append(QJsonArray { url, q.value(1).toString(), q.value(2).toDouble(), q.value(3).toInt() });
        }
        for (auto it = weeks.begin(); it != weeks.end(); ++it)
            out.insert(mine + QLatin1Char('w') + QString::number(it.key()), { { str("pages"), it.value() } });
    }
    out.insert(mine + str("state"), state);
    if (wantsTabs()) {
        q.prepare(str("SELECT tabs FROM sync_computers WHERE id = ?"));
        q.addBindValue(me());
        q.exec();
        out.insert(mine + str("tabs"), { { str("tabs"), q.next() ? QJsonDocument::fromJson(q.value(0).toString().toUtf8()).array() : QJsonArray() } });
    }
    return out;
}

QList<QJsonObject> SyncData::loginsIn(const QList<File> &files, qint64 now, bool *removedMe) const
{
    QList<QJsonObject> out;
    *removedMe = false;
    for (const File &f : files) {
        QString computer, kind;
        if (!SyncWire::splitName(f.name, &computer, &kind) || kind != QLatin1String("state") || f.content.isEmpty()
            || f.content.value(str("v")).toInt() > SyncWire::version || isRemoved(computer))
            continue;
        for (const QJsonValue &v : f.content.value(str("removed")).toArray())
            *removedMe = *removedMe || v.toString() == me();
        // As in merge: one that's been away that long may still have what was deleted.
        const QJsonObject logins = f.content.value(str("logins")).toObject();
        if (!logins.isEmpty() && qint64(f.content.value(str("seen")).toDouble()) >= now - computerKept)
            out.append(logins);
    }
    return out;
}

// ---- the files there are

QString SyncData::knownTag(const QString &name) const
{
    QSqlQuery q(db());
    q.prepare(str("SELECT tag FROM sync_files WHERE name = ?"));
    q.addBindValue(name);
    return q.exec() && q.next() ? q.value(0).toString() : QString();
}

void SyncData::keepOnly(const QStringList &names)
{
    const QSet<QString> there(names.begin(), names.end());
    QStringList gone;
    QSqlQuery q(db());
    q.exec(str("SELECT name FROM sync_files"));
    while (q.next())
        if (!there.contains(q.value(0).toString()))
            gone.append(q.value(0).toString());
    q.finish();
    for (const QString &name : std::as_const(gone)) {
        exec(str("DELETE FROM sync_files WHERE name = ?"), { name });
        QString computer, kind;
        if (SyncWire::splitName(name, &computer, &kind) && computer != me()) {
            if (kind == QLatin1String("state"))
                exec(str("DELETE FROM sync_computers WHERE id = ? AND removed = 0"), { computer });
            else if (kind == QLatin1String("tabs"))
                exec(str("UPDATE sync_computers SET tabs = NULL WHERE id = ?"), { computer });
        }
    }
}

QByteArray SyncData::written(const QString &name) const
{
    QSqlQuery q(db());
    q.prepare(str("SELECT hash FROM sync_files WHERE name = ?"));
    q.addBindValue(name);
    return q.exec() && q.next() ? q.value(0).toByteArray() : QByteArray();
}

void SyncData::setWritten(const QString &name, const QByteArray &hash)
{
    if (hash.isEmpty())
        exec(str("DELETE FROM sync_files WHERE name = ?"), { name });
    else
        exec(str("INSERT OR REPLACE INTO sync_files (name, tag, hash) VALUES (?, '', ?)"), { name, hash });
}

QStringList SyncData::writtenNames() const
{
    QStringList out;
    QSqlQuery q(db());
    q.exec(str("SELECT name FROM sync_files WHERE hash IS NOT NULL"));
    while (q.next())
        out.append(q.value(0).toString());
    return out;
}

// ---- computers

QVariantList SyncData::computers() const
{
    QVariantList out { QVariantMap { { str("id"), me() }, { str("name"), setting(str("name")) }, { str("me"), true },
                                     { str("seen"), 0 }, { str("tabs"), QVariantList() } } };
    QSqlQuery q(db());
    q.prepare(str("SELECT id, name, seen, tabs FROM sync_computers WHERE removed = 0 AND id <> ? AND name IS NOT NULL ORDER BY seen DESC"));
    q.addBindValue(me());
    q.exec();
    while (q.next()) {
        QVariantList tabs;
        for (const QJsonValue &v : QJsonDocument::fromJson(q.value(3).toString().toUtf8()).array()) {
            const QString url = v.toArray().at(0).toString();
            if (url.startsWith(QLatin1String("https://")) || url.startsWith(QLatin1String("http://")))
                tabs.append(QVariantMap { { str("url"), url }, { str("title"), v.toArray().at(1).toString() } });
        }
        out.append(QVariantMap { { str("id"), q.value(0) }, { str("name"), q.value(1) }, { str("me"), false }, { str("seen"), q.value(2) }, { str("tabs"), tabs } });
    }
    return out;
}

void SyncData::setTabs(const QJsonArray &tabs, qint64 now)
{
    exec(str("INSERT INTO sync_computers (id, seen, tabs) VALUES (?, ?, ?) ON CONFLICT(id) DO UPDATE SET tabs = excluded.tabs"),
         { me(), now, QString::fromUtf8(QJsonDocument(tabs).toJson(QJsonDocument::Compact)) });
}

void SyncData::removeComputer(const QString &id, qint64 now)
{
    exec(str("INSERT INTO sync_computers (id, seen, removed) VALUES (?, ?, 1) ON CONFLICT(id) DO UPDATE SET removed = 1, tabs = NULL"), { id, now });
}

bool SyncData::isRemoved(const QString &id) const
{
    QSqlQuery q(db());
    q.prepare(str("SELECT 1 FROM sync_computers WHERE id = ? AND removed = 1"));
    q.addBindValue(id);
    return q.exec() && q.next();
}

// ---- copies of the bookmarks

QVariantList SyncData::backups() const
{
    QVariantList out;
    const QDir dir(m_backups);
    for (const QString &name : dir.entryList({ str("bookmarks-*.json") }, QDir::Files, QDir::Name | QDir::Reversed)) {
        // bookmarks-<time>-<count>.json
        const QStringList parts = name.chopped(5).split(QLatin1Char('-'));
        if (parts.size() == 3)
            out.append(QVariantMap { { str("file"), name }, { str("time"), parts.at(1).toLongLong() }, { str("count"), parts.at(2).toInt() } });
    }
    return out;
}

QString SyncData::backUp(qint64 now)
{
    QHash<qint64, std::pair<QString, qint64>> folders;
    QSqlQuery q(db());
    q.exec(str("SELECT id, name, parent FROM folders"));
    while (q.next())
        folders.insert(q.value(0).toLongLong(), { q.value(1).toString(), q.value(2).toLongLong() });
    QJsonArray list;
    q.exec(str("SELECT url, title, folder FROM bookmarks ORDER BY COALESCE(pos, added)"));
    while (q.next()) {
        QStringList path;
        for (qint64 f = q.value(2).toLongLong(); folders.contains(f) && path.size() < 100; f = folders.value(f).second)
            path.prepend(folders.value(f).first);
        list.append(QJsonObject { { str("url"), q.value(0).toString() }, { str("title"), q.value(1).toString() }, { str("folders"), QJsonArray::fromStringList(path) } });
    }
    q.finish();
    if (list.isEmpty())
        return {};
    QDir().mkpath(m_backups);
    QSaveFile file(m_backups + str("/bookmarks-%1-%2.json").arg(now).arg(list.size()));
    if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(QFile::ReadOwner | QFile::WriteOwner)
        || file.write(QJsonDocument(list).toJson(QJsonDocument::Compact)) < 0 || !file.commit())
        return str("A copy of the bookmarks couldn't be saved: %1").arg(file.errorString());
    const QVariantList all = backups();
    for (int i = 10; i < all.size(); ++i)
        QFile::remove(m_backups + QLatin1Char('/') + all.at(i).toMap().value(str("file")).toString());
    return {};
}

int SyncData::restore(const QString &name)
{
    bool known = false;
    for (const QVariant &v : backups())
        known = known || v.toMap().value(str("file")).toString() == name;
    QFile file(m_backups + QLatin1Char('/') + name);
    if (!known || !file.open(QIODevice::ReadOnly))
        return -1;
    const QJsonArray list = QJsonDocument::fromJson(file.readAll()).array();
    m_error.clear();
    if (!exec(str("BEGIN IMMEDIATE")))
        return -1;
    int added = 0;
    const auto next = [this](qint64 folder) {
        QSqlQuery q(db());
        q.prepare(str("SELECT MAX(p) FROM (SELECT COALESCE(pos, 0) AS p FROM folders WHERE parent = ? UNION ALL SELECT COALESCE(pos, added) FROM bookmarks WHERE folder = ?)"));
        q.addBindValue(folder);
        q.addBindValue(folder);
        return q.exec() && q.next() ? q.value(0).toDouble() + 1 : 1;
    };
    for (const QJsonValue &v : list) {
        const QString url = v.toObject().value(str("url")).toString();
        QSqlQuery q(db());
        q.prepare(str("SELECT 1 FROM bookmarks WHERE url = ?"));
        q.addBindValue(url);
        if (url.isEmpty() || (q.exec() && q.next()))
            continue;
        qint64 folder = 0;
        for (const QJsonValue &part : v.toObject().value(str("folders")).toArray()) {
            QSqlQuery f(db());
            f.prepare(str("SELECT id FROM folders WHERE parent = ? AND name = ?"));
            f.addBindValue(folder);
            f.addBindValue(part.toString());
            if (f.exec() && f.next()) {
                folder = f.value(0).toLongLong();
                continue;
            }
            f.prepare(str("INSERT INTO folders (name, parent, pos) VALUES (?, ?, ?)"));
            f.addBindValue(part.toString());
            f.addBindValue(folder);
            f.addBindValue(next(folder));
            if (!f.exec())
                m_error = f.lastError().text();
            folder = f.lastInsertId().toLongLong();
        }
        added += exec(str("INSERT INTO bookmarks (url, title, added, folder, pos) VALUES (?, ?, ?, ?, ?)"),
                      { url, v.toObject().value(str("title")).toString(), QDateTime::currentMSecsSinceEpoch(), folder, next(folder) });
    }
    if (m_error.isEmpty() && exec(str("COMMIT")))
        return added;
    QSqlQuery(db()).exec(str("ROLLBACK"));
    return -1;
}
