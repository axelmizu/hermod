#include "synclogins.h"

#include <algorithm>

#include <QCryptographicHash>
#include <QJsonArray>
#include <QMessageAuthenticationCode>
#include <QRegularExpression>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

#include "loginseal.h"

namespace {

QString str(const char *s) { return QString::fromLatin1(s); }

QByteArray mac(const QByteArray &text, const QByteArray &key)
{
    return QMessageAuthenticationCode::hash(text, key, QCryptographicHash::Sha256);
}

} // namespace

SyncLogins::SyncLogins(const QString &connection, const QByteArray &secret, const QByteArray &names)
    : m_connection(connection)
    , m_key(LoginSeal::keyFrom(secret))
    , m_printKey(mac("hermod sync: fingerprints", secret))
    , m_names(names)
    , m_mark(QString::fromLatin1(mac("hermod sync: passwords", names).left(16).toHex()))
{
}

bool SyncLogins::exec(const QString &sql, const QVariantList &values) const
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

QString SyncLogins::finish()
{
    if (m_error.isEmpty() && exec(str("COMMIT")))
        return {};
    QSqlQuery(db()).exec(str("ROLLBACK"));
    return m_error;
}

// ---- beginning and end

bool SyncLogins::isReady() const
{
    QSqlQuery q(db());
    return q.exec(str("SELECT value FROM sync_about WHERE key = 'sync'")) && q.next() && q.value(0).toString() == m_mark;
}

QString SyncLogins::begin()
{
    m_error.clear();
    if (!exec(str("BEGIN IMMEDIATE")))
        return m_error;
    exec(str("CREATE TABLE IF NOT EXISTS sync_about (key TEXT PRIMARY KEY, value TEXT)"));
    exec(str("CREATE TABLE IF NOT EXISTS sync_logins (key TEXT PRIMARY KEY, alive INTEGER, time INTEGER, by TEXT, print BLOB)"));
    // When a login was deleted, or got another name: nothing else remembers
    // it until the next look, which may be on another day.
    exec(str("CREATE TABLE IF NOT EXISTS sync_left (origin TEXT, username TEXT, time INTEGER, PRIMARY KEY (origin, username))"));
    const QString left = str("INSERT OR REPLACE INTO sync_left (origin, username, time) "
                             "VALUES (old.origin, old.username, CAST((julianday('now') - 2440587.5) * 86400000 AS INTEGER)); END");
    exec(str("CREATE TRIGGER IF NOT EXISTS sync_login_deleted AFTER DELETE ON logins BEGIN ") + left);
    exec(str("CREATE TRIGGER IF NOT EXISTS sync_login_renamed AFTER UPDATE OF username ON logins WHEN old.username <> new.username BEGIN ") + left);
    exec(str("DELETE FROM sync_logins"));
    exec(str("DELETE FROM sync_left"));
    exec(str("DELETE FROM sync_about"));
    exec(str("INSERT INTO sync_about (key, value) VALUES ('sync', ?), ('joined', '0')"), { m_mark });
    return finish();
}

void SyncLogins::end(const QString &connection)
{
    QSqlQuery q(QSqlDatabase::database(connection, false));
    for (const char *sql : { "DROP TRIGGER IF EXISTS sync_login_deleted", "DROP TRIGGER IF EXISTS sync_login_renamed", "DROP TABLE IF EXISTS sync_about",
                             "DROP TABLE IF EXISTS sync_logins", "DROP TABLE IF EXISTS sync_left" })
        q.exec(str(sql));
}

// ---- what's here

QString SyncLogins::keyOf(const QString &origin, const QString &username) const
{
    return QString::fromLatin1(mac("login\n" + origin.toUtf8() + '\n' + username.toUtf8(), m_names).left(16).toHex());
}

QByteArray SyncLogins::printOf(const QString &password) const { return mac(password.toUtf8(), m_printKey); }

QHash<QString, SyncLogins::Item> SyncLogins::known() const
{
    QHash<QString, Item> out;
    QSqlQuery q(db());
    q.setForwardOnly(true);
    q.exec(str("SELECT key, alive, time, by, print FROM sync_logins"));
    while (q.next())
        out.insert(q.value(0).toString(), { q.value(1).toInt() == 1, q.value(2).toLongLong(), q.value(3).toString(), q.value(4).toByteArray() });
    return out;
}

QHash<QString, SyncLogins::Row> SyncLogins::rows() const
{
    QHash<QString, Row> out;
    QSqlQuery q(db());
    q.setForwardOnly(true);
    if (!q.exec(str("SELECT id, origin, username, password, created, changed FROM logins")) && m_error.isEmpty())
        m_error = q.lastError().text().trimmed();
    while (q.next()) {
        Row r;
        r.id = q.value(0).toInt();
        r.origin = q.value(1).toString();
        r.username = q.value(2).toString();
        r.sealed = q.value(3).toByteArray();
        r.created = q.value(4).toLongLong();
        r.changed = q.value(5).toLongLong();
        r.password = QString::fromUtf8(LoginSeal::unseal(r.sealed, m_key, r.origin, &r.readable));
        out.insert(keyOf(r.origin, r.username), r);
    }
    return out;
}

void SyncLogins::note(const QString &key, const Item &item) const
{
    exec(str("INSERT OR REPLACE INTO sync_logins (key, alive, time, by, print) VALUES (?, ?, ?, ?, ?)"),
         { key, item.alive ? 1 : 0, item.time, item.by, item.alive ? item.print : QByteArray() });
}

// The time of a change here is when it was made, even if that was days ago:
// another computer may have changed the same login since. But it's always
// later than what was known of it.
void SyncLogins::look(QHash<QString, Item> &items, const QHash<QString, Row> &rows, qint64 now, const QString &me)
{
    // This computer's clock was wrong when something was changed (as SyncData::clamped).
    // Noted at once: else it would be as new again at every look.
    for (auto it = items.begin(); it != items.end(); ++it) {
        if (it->time > now + day) {
            it->time = now;
            note(it.key(), *it);
        }
    }
    QHash<QString, qint64> left;
    QSqlQuery q(db());
    q.exec(str("SELECT origin, username, time FROM sync_left"));
    while (q.next())
        left.insert(keyOf(q.value(0).toString(), q.value(1).toString()), std::min(q.value(2).toLongLong(), now));
    q.finish();

    for (auto it = rows.begin(); it != rows.end(); ++it) {
        if (!it->readable)
            continue; // encrypted with a key that's gone: nothing can be said of it
        const QByteArray print = printOf(it->password);
        const auto old = items.constFind(it.key());
        // (Deleted and saved again with the same password is a change too.)
        if (old != items.constEnd() && old->alive && old->print == print && !left.contains(it.key()))
            continue;
        const Item item { true, std::max({ old == items.constEnd() ? 0 : old->time + 1, std::min(it->changed, now), qint64(1) }), me, print };
        items.insert(it.key(), item);
        note(it.key(), item);
    }
    // What's gone: known of it, or saved and deleted since the last look.
    // Another computer may have it.
    for (auto it = items.begin(); it != items.end(); ++it)
        if (it->alive && !rows.contains(it.key()) && !left.contains(it.key()))
            left.insert(it.key(), now);
    for (auto it = left.begin(); it != left.end(); ++it) {
        const auto old = items.constFind(it.key());
        if (rows.contains(it.key()) || (old != items.constEnd() && !old->alive && old->time >= it.value()))
            continue;
        const Item item { false, std::max({ old == items.constEnd() ? 0 : old->time + 1, it.value(), qint64(1) }), me, {} };
        items.insert(it.key(), item);
        note(it.key(), item);
    }
    exec(str("DELETE FROM sync_left"));
}

QString SyncLogins::absorb(qint64 now, const QString &me)
{
    m_error.clear();
    if (!exec(str("BEGIN IMMEDIATE")))
        return m_error;
    QHash<QString, Item> items = known();
    look(items, rows(), now, me);
    return finish();
}

// ---- together

SyncLogins::Outcome SyncLogins::merge(const QList<QJsonObject> &theirs, qint64 now, const QString &me)
{
    Outcome outcome;
    m_error.clear();
    if (!exec(str("BEGIN IMMEDIATE"))) {
        outcome.error = m_error;
        return outcome;
    }
    QSqlQuery q(db());
    const bool joining = !q.exec(str("SELECT value FROM sync_about WHERE key = 'joined'")) || !q.next() || q.value(0).toString() != QLatin1String("1");
    q.finish();
    QHash<QString, Item> items = known();
    const QHash<QString, Row> here = rows();
    look(items, here, now, me);

    // What comes from the others: the latest of each.
    struct Coming { Item item; Row row; };
    QHash<QString, Coming> coming;
    static const QRegularExpression form(str("\\A[0-9a-f]{32}\\z"));
    for (const QJsonObject &list : theirs) {
        for (auto it = list.begin(); it != list.end(); ++it) {
            const QJsonArray a = it.value().toArray(); // alive, time, by[, site, username, password, created, changed]
            Coming c;
            c.item.alive = a.at(0).toInt() == 1;
            c.item.time = qint64(a.at(1).toDouble());
            c.item.by = a.at(2).toString();
            if (c.item.time > now + day) // from a clock that's wrong: it would win for years
                c.item.time = now;
            if (c.item.alive) {
                c.row.origin = a.at(3).toString();
                c.row.username = a.at(4).toString();
                c.row.password = a.at(5).toString();
                c.row.created = std::min(qint64(a.at(6).toDouble()), now);
                c.row.changed = std::min(qint64(a.at(7).toDouble()), now);
                if (c.row.password.isEmpty() || Logins::originOf(c.row.origin) != c.row.origin || keyOf(c.row.origin, c.row.username) != it.key())
                    continue;
                c.item.print = printOf(c.row.password);
            }
            if (!form.match(it.key()).hasMatch() || c.item.time <= 0)
                continue;
            const auto best = coming.constFind(it.key());
            if (best == coming.constEnd() || best->item.time < c.item.time || (best->item.time == c.item.time && best->item.by < c.item.by))
                coming.insert(it.key(), c);
        }
    }

    for (auto it = coming.constBegin(); it != coming.constEnd(); ++it) {
        const auto mine = items.constFind(it.key());
        const auto row = here.constFind(it.key());
        const bool unreadable = row != here.constEnd() && !row->readable;
        const bool later = mine == items.constEnd() || mine->time < it->item.time || (mine->time == it->item.time && mine->by < it->item.by);
        if (unreadable ? !it->item.alive : !later)
            continue; // one that can't be read here any more is mended by any that can
        if (!it->item.alive) {
            if (row != here.constEnd() && joining) {
                // Joining never takes anything away: from now on it counts as new.
                const Item again { true, std::max(it->item.time + 1, now), me, mine->print };
                note(it.key(), again);
                continue;
            }
            note(it.key(), it->item);
            if (row == here.constEnd())
                continue;
            exec(str("INSERT INTO replaced (origin, username, password, time, gone) VALUES (?, ?, ?, ?, 1)"), { row->origin, row->username, row->sealed, now });
            exec(str("DELETE FROM logins WHERE id = ?"), { row->id });
            ++outcome.taken;
            ++outcome.replaced;
            continue;
        }
        note(it.key(), it->item);
        if (row != here.constEnd() && row->readable && row->password == it->row.password)
            continue;
        const QByteArray sealed = LoginSeal::seal(it->row.password.toUtf8(), m_key, it->row.origin);
        if (sealed.isEmpty()) {
            m_error = str("A password couldn't be encrypted.");
            break;
        }
        if (row == here.constEnd()) {
            exec(str("INSERT INTO logins (origin, username, password, created, changed, used, uses) VALUES (?, ?, ?, ?, ?, 0, 0)"),
                 { it->row.origin, it->row.username, sealed, it->row.created, it->row.changed });
        } else {
            if (row->readable) {
                exec(str("INSERT INTO replaced (origin, username, password, time, gone) VALUES (?, ?, ?, ?, 0)"), { row->origin, row->username, row->sealed, now });
                ++outcome.replaced;
            }
            exec(str("UPDATE logins SET password = ?, changed = ? WHERE id = ?"), { sealed, it->row.changed, row->id });
        }
        ++outcome.taken;
    }
    // What was just deleted here wasn't deleted by the user.
    exec(str("DELETE FROM sync_left"));
    exec(str("DELETE FROM sync_logins WHERE alive = 0 AND time < ?"), { now - goneKept });
    exec(str("DELETE FROM replaced WHERE time < ?"), { now - replacedKept });
    exec(str("INSERT OR REPLACE INTO sync_about (key, value) VALUES ('joined', '1')"));
    outcome.error = finish();
    if (!outcome.error.isEmpty())
        outcome.taken = outcome.replaced = 0;
    return outcome;
}

QJsonObject SyncLogins::content() const
{
    QJsonObject out;
    const QHash<QString, Row> here = rows();
    const QHash<QString, Item> items = known();
    for (auto it = items.begin(); it != items.end(); ++it) {
        if (!it->alive) {
            out.insert(it.key(), QJsonArray { 0, double(it->time), it->by });
            continue;
        }
        // Changed since the last look, or not readable: the next one says it.
        const auto row = here.constFind(it.key());
        if (row != here.constEnd() && row->readable && printOf(row->password) == it->print)
            out.insert(it.key(), QJsonArray { 1, double(it->time), it->by, row->origin, row->username, row->password, double(row->created), double(row->changed) });
    }
    return out;
}
