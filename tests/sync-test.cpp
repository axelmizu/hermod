// Sync: made-up computers that change things at the same time, the sealed
// files, and a folder and a small WebDAV server to keep them in.
#include "../src/loginseal.h"
#include "../src/sync.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSet>
#include <QSignalSpy>
#include <QSqlError>
#include <QSqlQuery>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <cstdio>
#include <memory>

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); ++failures; } } while (0)
#define SAME(a, b) do { const QString x_ = a, y_ = b; if (x_ != y_) { std::printf("FAILED line %d:\n  got  %s\n  want %s\n", __LINE__, qPrintable(x_), qPrintable(y_)); ++failures; } } while (0)
static QString s(const char *t) { return QString::fromUtf8(t); }

constexpr qint64 start = 1800000000000; // the made-up now
static qint64 now = start;
static const QString code = SyncWire::newCode();

// The files in the made-up place, and how often each was written.
struct Shelf
{
    QMap<QString, std::pair<int, QByteArray>> files;
};

// A computer with a database as Store.qml makes it.
struct Machine
{
    QTemporaryDir dir;
    QString connection;
    std::unique_ptr<SyncData> data;
    SyncWire::Keys keys = SyncWire::keysOf(code);

    static void schema(QSqlDatabase db)
    {
        QSqlQuery q(db);
        for (const char *sql : { "CREATE TABLE history (url TEXT PRIMARY KEY, title TEXT, visits INTEGER, last INTEGER)",
                                 "CREATE TABLE bookmarks (url TEXT PRIMARY KEY, title TEXT, added INTEGER, folder INTEGER DEFAULT 0, pos REAL)",
                                 "CREATE TABLE folders (id INTEGER PRIMARY KEY, name TEXT, parent INTEGER DEFAULT 0, pos REAL)",
                                 "CREATE TABLE reading (url TEXT PRIMARY KEY, title TEXT, added INTEGER, read INTEGER DEFAULT 0)" })
            if (!q.exec(s(sql)))
                std::printf("schema: %s\n", qPrintable(q.lastError().text()));
    }
    explicit Machine(const char *name)
    {
        static int count = 0;
        connection = s("m%1").arg(++count);
        QSqlDatabase db = QSqlDatabase::addDatabase(s("QSQLITE"), connection);
        db.setDatabaseName(dir.path() + s("/store.sqlite"));
        db.open();
        schema(db);
        data = std::make_unique<SyncData>(connection, dir.path() + s("/backups"));
        data->setKeys(keys);
        data->set(s("name"), s(name));
    }
    ~Machine()
    {
        data.reset();
        QSqlDatabase::database(connection).close();
        QSqlDatabase::removeDatabase(connection);
    }
    QVariant sql(const char *text, const QVariantList &values = {}) const
    {
        QSqlQuery q(QSqlDatabase::database(connection));
        q.prepare(s(text));
        for (const QVariant &v : values)
            q.addBindValue(v);
        if (!q.exec())
            std::printf("%s: %s\n", text, qPrintable(q.lastError().text()));
        if (text[0] == 'I')
            return q.lastInsertId();
        return q.next() ? q.value(0) : QVariant();
    }
    double next(qint64 folder) const
    {
        return sql("SELECT MAX(p) FROM (SELECT COALESCE(pos, 0) AS p FROM folders WHERE parent = ? UNION ALL SELECT COALESCE(pos, added) FROM bookmarks WHERE folder = ?)",
                   { folder, folder }).toDouble() + 1;
    }
    // As Store.qml does them.
    static QString url(const QString &name) { return s("https://") + name + s(".example/"); }
    void add(const QString &name, qint64 folder = 0) { sql("INSERT OR IGNORE INTO bookmarks (url, title, added, folder, pos) VALUES (?, ?, ?, ?, ?)", { url(name), name, now, folder, next(folder) }); }
    qint64 folder(const QString &name, qint64 parent = 0) { return sql("INSERT INTO folders (name, parent, pos) VALUES (?, ?, ?)", { name, parent, next(parent) }).toLongLong(); }
    qint64 id(const QString &name) const { return sql("SELECT id FROM folders WHERE name = ?", { name }).toLongLong(); }
    void remove(const QString &name) { sql("DELETE FROM bookmarks WHERE url = ?", { url(name) }); }
    void title(const QString &name, const QString &title) { sql("UPDATE bookmarks SET title = ? WHERE url = ?", { title, url(name) }); }
    QList<qint64> tree(qint64 id) const
    {
        QList<qint64> out { id };
        for (int i = 0; i < out.size(); ++i) {
            QSqlQuery q(QSqlDatabase::database(connection));
            q.exec(s("SELECT id FROM folders WHERE parent = %1").arg(out.at(i)));
            while (q.next())
                if (!out.contains(q.value(0).toLongLong()))
                    out.append(q.value(0).toLongLong());
        }
        return out;
    }
    QStringList removeFolder(qint64 id)
    {
        QStringList gone;
        for (const qint64 f : tree(id)) {
            QSqlQuery q(QSqlDatabase::database(connection));
            q.exec(s("SELECT url FROM bookmarks WHERE folder = %1").arg(f));
            while (q.next())
                gone.append(q.value(0).toString());
            sql("DELETE FROM bookmarks WHERE folder = ?", { f });
            sql("DELETE FROM folders WHERE id = ?", { f });
        }
        return gone;
    }
    struct Entry { bool folder; qint64 id; QString url; QString title; };
    QList<Entry> in(qint64 folder) const
    {
        QList<Entry> out;
        QSqlQuery q(QSqlDatabase::database(connection));
        q.exec(s("SELECT 1, id, '', name, COALESCE(pos, 0) AS p FROM folders WHERE parent = %1 UNION ALL "
                 "SELECT 0, 0, url, title, COALESCE(pos, added) FROM bookmarks WHERE folder = %1 ORDER BY p").arg(folder));
        while (q.next())
            out.append({ q.value(0).toInt() == 1, q.value(1).toLongLong(), q.value(2).toString(), q.value(3).toString() });
        return out;
    }
    void order(qint64 folder, const QList<Entry> &entries)
    {
        for (int n = 0; n < entries.size(); ++n) {
            if (entries.at(n).folder)
                sql("UPDATE folders SET parent = ?, pos = ? WHERE id = ?", { folder, n + 1, entries.at(n).id });
            else
                sql("UPDATE bookmarks SET folder = ?, pos = ? WHERE url = ?", { folder, n + 1, entries.at(n).url });
        }
    }
    // Moves what's at a place in a folder to another place in it.
    void shift(qint64 folder, int from, int to)
    {
        QList<Entry> e = in(folder);
        e.move(from, to);
        order(folder, e);
    }
    // "a b News(c d) e"
    QString shown(qint64 folder = 0) const
    {
        QStringList out;
        for (const Entry &e : in(folder))
            out.append(e.folder ? e.title + QLatin1Char('(') + shown(e.id) + QLatin1Char(')') : e.title);
        return out.join(QLatin1Char(' '));
    }
    void visit(const QString &name, qint64 when = 0)
    {
        sql("INSERT INTO history (url, title, visits, last) VALUES (?, ?, 1, ?) ON CONFLICT(url) DO UPDATE SET visits = visits + 1, last = excluded.last",
            { url(name), name, when ? when : now });
    }
    QString pages() const
    {
        QStringList out;
        QSqlQuery q(QSqlDatabase::database(connection));
        q.exec(s("SELECT title FROM history ORDER BY last, url"));
        while (q.next())
            out.append(q.value(0).toString());
        return out.join(QLatin1Char(' '));
    }
    QString reading() const
    {
        QStringList out;
        QSqlQuery q(QSqlDatabase::database(connection));
        q.exec(s("SELECT title, read FROM reading ORDER BY url"));
        while (q.next())
            out.append(q.value(0).toString() + (q.value(1).toInt() ? s("+") : s("-")));
        return out.join(QLatin1Char(' '));
    }

    // What SyncWorker does, without the waiting. False: taken out.
    SyncData::Outcome last;
    bool sync(Shelf &shelf)
    {
        const QString error = data->absorb(now);
        if (!error.isEmpty())
            std::printf("absorb: %s\n", qPrintable(error));
        QList<SyncData::File> theirs;
        for (auto it = shelf.files.begin(); it != shelf.files.end(); ++it) {
            if (it.key().startsWith(data->me()) || data->knownTag(it.key()) == QString::number(it->first))
                continue;
            SyncData::File f { it.key(), QString::number(it->first), {} };
            SyncWire::unpack(keys, f.name, it->second, &f.content);
            theirs.append(f);
        }
        last = data->merge(theirs, now);
        if (!last.error.isEmpty())
            std::printf("merge: %s\n", qPrintable(last.error));
        if (last.removedMe)
            return false;
        data->keepOnly(shelf.files.keys());
        const auto mine = data->files(now);
        for (auto it = mine.begin(); it != mine.end(); ++it) {
            const QByteArray json = QJsonDocument(it.value()).toJson();
            if (data->written(it.key()) == json)
                continue;
            QJsonObject content = it.value();
            content.insert(s("seen"), double(now));
            shelf.files[it.key()].first++;
            shelf.files[it.key()].second = SyncWire::pack(keys, it.key(), content);
            data->setWritten(it.key(), json);
        }
        for (const QString &name : data->writtenNames())
            if (!mine.contains(name)) {
                shelf.files.remove(name);
                data->setWritten(name, {});
            }
        return true;
    }
};

static void settle(Shelf &shelf, const QList<Machine *> &all, int rounds = 3)
{
    for (int i = 0; i < rounds; ++i)
        for (Machine *m : all) {
            now += 1000;
            m->sync(shelf);
        }
}

// ---- the code and the files

// ---- passwords

// The saved passwords of a computer, as Passwords has them.
struct Safe
{
    QTemporaryDir dir;
    QString connection;
    QString me;
    QByteArray secret;
    std::unique_ptr<SyncLogins> logins;
    QHash<QString, QJsonObject> read; // the others' files as they were last read

    static void schema(QSqlDatabase db)
    {
        QSqlQuery q(db);
        for (const char *sql : { "CREATE TABLE logins (id INTEGER PRIMARY KEY, origin TEXT NOT NULL, username TEXT NOT NULL, password BLOB NOT NULL, "
                                 "created INTEGER, changed INTEGER, used INTEGER DEFAULT 0, uses INTEGER DEFAULT 0, UNIQUE (origin, username))",
                                 "CREATE TABLE replaced (id INTEGER PRIMARY KEY, origin TEXT NOT NULL, username TEXT NOT NULL, password BLOB NOT NULL, time INTEGER, gone INTEGER)" })
            if (!q.exec(s(sql)))
                std::printf("schema: %s\n", qPrintable(q.lastError().text()));
    }
    explicit Safe(const char *name, const QString &syncCode = code) : me(s(name)), secret(QByteArray("the keyring of ") + name)
    {
        static int count = 0;
        connection = s("safe%1").arg(++count);
        QSqlDatabase db = QSqlDatabase::addDatabase(s("QSQLITE"), connection);
        db.setDatabaseName(dir.path() + s("/passwords.sqlite"));
        db.open();
        schema(db);
        logins = std::make_unique<SyncLogins>(connection, secret, SyncWire::keysOf(syncCode).names);
    }
    ~Safe()
    {
        logins.reset();
        QSqlDatabase::database(connection).close();
        QSqlDatabase::removeDatabase(connection);
    }
    QVariant sql(const char *text, const QVariantList &values = {}) const
    {
        QSqlQuery q(QSqlDatabase::database(connection));
        q.prepare(s(text));
        for (const QVariant &v : values)
            q.addBindValue(v);
        if (!q.exec())
            std::printf("%s: %s\n", text, qPrintable(q.lastError().text()));
        return q.next() ? q.value(0) : QVariant();
    }
    static QString site(const QString &name) { return s("https://") + name + s(".example"); }
    // "shop/anna" is a login; as Passwords does these.
    void save(const QString &login, const QString &password)
    {
        const QString origin = site(login.section(QLatin1Char('/'), 0, 0));
        sql("INSERT INTO logins (origin, username, password, created, changed) VALUES (?, ?, ?, ?, ?) "
            "ON CONFLICT (origin, username) DO UPDATE SET password = excluded.password, changed = excluded.changed",
            { origin, login.section(QLatin1Char('/'), 1), LoginSeal::seal(password.toUtf8(), LoginSeal::keyFrom(secret), origin), now, now });
    }
    // The triggers go by the real clock.
    void left(const QString &login)
    {
        if (logins->isReady())
            sql("UPDATE sync_left SET time = ? WHERE origin = ? AND username = ?", { now, site(login.section(QLatin1Char('/'), 0, 0)), login.section(QLatin1Char('/'), 1) });
    }
    void remove(const QString &login)
    {
        sql("DELETE FROM logins WHERE origin = ? AND username = ?", { site(login.section(QLatin1Char('/'), 0, 0)), login.section(QLatin1Char('/'), 1) });
        left(login);
    }
    void rename(const QString &login, const QString &username)
    {
        sql("UPDATE logins SET username = ?, changed = ? WHERE origin = ? AND username = ?",
            { username, now, site(login.section(QLatin1Char('/'), 0, 0)), login.section(QLatin1Char('/'), 1) });
        left(login);
    }
    QString shown(const char *table = "logins") const
    {
        QStringList out;
        QSqlQuery q(QSqlDatabase::database(connection));
        q.exec(s("SELECT origin, username, password%1 FROM %2").arg(s(table) == s("replaced") ? s(", gone") : s(", 0"), s(table)));
        while (q.next()) {
            bool ok = false;
            const QByteArray plain = LoginSeal::unseal(q.value(2).toByteArray(), LoginSeal::keyFrom(secret), q.value(0).toString(), &ok);
            out.append(QUrl(q.value(0).toString()).host().section(QLatin1Char('.'), 0, 0) + QLatin1Char('/') + q.value(1).toString() + QLatin1Char('=')
                       + (ok ? QString::fromUtf8(plain) : s("?")) + (q.value(3).toInt() ? s(" gone") : QString()));
        }
        out.sort();
        return out.join(s(", "));
    }
    SyncLogins::Outcome last;
    // Only files that changed since they were read, as SyncWorker gives them.
    void sync(QMap<QString, QJsonObject> &shelf)
    {
        if (!logins->isReady()) {
            CHECK(logins->begin().isEmpty());
            read.clear();
        }
        CHECK(logins->absorb(now, me).isEmpty());
        QList<QJsonObject> theirs;
        for (auto it = shelf.begin(); it != shelf.end(); ++it) {
            if (it.key() == me || (read.contains(it.key()) && read.value(it.key()) == it.value()))
                continue;
            read.insert(it.key(), it.value());
            theirs.append(it.value());
        }
        last = logins->merge(theirs, now, me);
        SAME(last.error, QString());
        shelf[me] = logins->content();
    }
};

static void settleSafes(QMap<QString, QJsonObject> &shelf, const QList<Safe *> &all)
{
    for (int i = 0; i < 3; ++i)
        for (Safe *m : all) {
            now += 1000;
            m->sync(shelf);
        }
}

static void logins()
{
    now = start;
    QMap<QString, QJsonObject> shelf;
    Safe a("a"), b("b"), c("c");
    // Joining: nothing goes, and of two passwords the one changed last is it.
    a.save(s("shop/anna"), s("old"));
    a.save(s("mail/anna"), s("a1"));
    a.save(s("same/anna"), s("same"));
    now += 1000;
    b.save(s("shop/anna"), s("new"));
    b.save(s("bank/anna"), s("b1"));
    b.save(s("same/anna"), s("same"));
    settleSafes(shelf, { &a, &b });
    SAME(a.shown(), s("bank/anna=b1, mail/anna=a1, same/anna=same, shop/anna=new"));
    SAME(b.shown(), a.shown());
    SAME(a.shown("replaced"), s("shop/anna=old"));
    SAME(b.shown("replaced"), QString());
    // Nothing more to say: the files stay as they are.
    const QMap<QString, QJsonObject> before = shelf;
    settleSafes(shelf, { &a, &b });
    CHECK(shelf == before && a.last.taken == 0);

    // Changed, deleted and renamed.
    a.save(s("mail/anna"), s("a2"));
    b.remove(s("bank/anna"));
    b.rename(s("same/anna"), s("anna@same.example"));
    settleSafes(shelf, { &a, &b });
    SAME(a.shown(), s("mail/anna=a2, same/anna@same.example=same, shop/anna=new"));
    SAME(b.shown(), a.shown());
    SAME(a.shown("replaced"), s("bank/anna=b1 gone, same/anna=same gone, shop/anna=old"));
    SAME(b.shown("replaced"), s("mail/anna=a1"));
    // What was deleted can be saved again.
    a.save(s("bank/anna"), s("b2"));
    settleSafes(shelf, { &a, &b });
    SAME(b.shown(), s("bank/anna=b2, mail/anna=a2, same/anna@same.example=same, shop/anna=new"));

    // Deleted there, while here it was deleted and saved again.
    a.remove(s("bank/anna"));
    now += 1000;
    b.remove(s("bank/anna"));
    now += 1000;
    a.save(s("bank/anna"), s("b2"));
    settleSafes(shelf, { &b, &a });
    CHECK(b.shown().contains(s("bank/anna=b2")) && a.shown() == b.shown());

    // Neither passwords nor the sites of what's gone are there to be read.
    a.remove(s("bank/anna"));
    settleSafes(shelf, { &a, &b });
    for (Safe *m : { &a, &b }) {
        QSqlQuery(QSqlDatabase::database(m->connection)).exec(s("VACUUM"));
        QSqlQuery q(QSqlDatabase::database(m->connection));
        q.exec(s("SELECT key || COALESCE(by, '') || hex(print) FROM sync_logins"));
        while (q.next())
            CHECK(QRegularExpression(s("\\A[0-9a-f]{32}[a-z]*([0-9A-F]{64})?\\z")).match(q.value(0).toString()).hasMatch());
        CHECK(m->sql("SELECT COUNT(*) FROM sync_left").toInt() == 0);
    }

    // The latest change wins, whenever its computer comes back. Deleting an
    // old password doesn't take a newer one away.
    now += 1000;
    a.save(s("mail/anna"), s("from a"));
    now += 1000;
    b.save(s("mail/anna"), s("from b"));
    now += 1000;
    a.remove(s("shop/anna"));
    now += 1000;
    b.save(s("shop/anna"), s("newer"));
    now += 5 * SyncData::day;
    a.sync(shelf); // only looks now
    settleSafes(shelf, { &b, &a });
    SAME(a.shown(), s("mail/anna=from b, same/anna@same.example=same, shop/anna=newer"));
    SAME(b.shown(), a.shown());

    // A third one that had what was deleted elsewhere joins: it stays, for all.
    Safe late("late");
    now -= 20 * SyncData::day;
    late.save(s("bank/anna"), s("mine"));
    late.save(s("mail/anna"), s("ancient"));
    now += 20 * SyncData::day;
    settleSafes(shelf, { &late, &a, &b });
    for (Safe *m : { &late, &a, &b })
        SAME(m->shown(), s("bank/anna=mine, mail/anna=from b, same/anna@same.example=same, shop/anna=newer"));
    SAME(late.shown("replaced"), s("mail/anna=ancient"));

    // Switched off and on again: as if joining.
    SyncLogins::end(b.connection);
    CHECK(!b.logins->isReady() && !QSqlDatabase::database(b.connection).tables().contains(s("sync_left")));
    b.remove(s("bank/anna"));
    b.save(s("alone/anna"), s("x"));
    shelf.remove(b.me);
    settleSafes(shelf, { &a, &late });
    SAME(a.shown(), s("bank/anna=mine, mail/anna=from b, same/anna@same.example=same, shop/anna=newer"));
    settleSafes(shelf, { &b, &a, &late });
    for (Safe *m : { &late, &a, &b })
        SAME(m->shown(), s("alone/anna=x, bank/anna=mine, mail/anna=from b, same/anna@same.example=same, shop/anna=newer"));

    // Another sync: nothing of the last one counts.
    Safe other("other", SyncWire::newCode());
    other.sync(shelf);
    SAME(other.shown(), QString());

    // A keyring with another key: what can't be read is mended by the others,
    // and never taken for changed or deleted.
    b.sql("UPDATE logins SET password = ? WHERE origin = ?", { LoginSeal::seal("lost", QByteArray(32, 'x'), Safe::site(s("mail"))), Safe::site(s("mail")) });
    b.sql("INSERT INTO logins (origin, username, password, changed) VALUES (?, 'anna', ?, 1)",
          { Safe::site(s("unreadable")), LoginSeal::seal("lost", QByteArray(32, 'x'), Safe::site(s("unreadable"))) });
    b.sync(shelf);
    CHECK(!shelf.value(b.me).isEmpty());
    settleSafes(shelf, { &a });
    CHECK(a.shown().contains(s("mail/anna=from b")) && !a.shown().contains(s("unreadable")));
    b.read.clear();
    b.sync(shelf);
    CHECK(b.shown().contains(s("mail/anna=from b")) && b.shown().contains(s("unreadable/anna=?")));
    b.remove(s("unreadable/anna"));

    // A clock that's years ahead wins only until the others change it.
    const qint64 right = now;
    now += 2000 * SyncData::day;
    b.save(s("alone/anna"), s("future"));
    b.sync(shelf);
    now = right + 1000;
    settleSafes(shelf, { &a, &b });
    CHECK(a.shown().contains(s("alone/anna=future")));
    const QMap<QString, QJsonObject> quiet = shelf;
    settleSafes(shelf, { &a, &b });
    CHECK(shelf == quiet);
    a.save(s("alone/anna"), s("today"));
    settleSafes(shelf, { &a, &b });
    CHECK(a.shown().contains(s("alone/anna=today")) && b.shown() == a.shown());

    // What was put aside goes after a month.
    settleSafes(shelf, { &late });
    SAME(late.shown("replaced"), s("alone/anna=x, mail/anna=ancient"));
    now += 31 * SyncData::day;
    settleSafes(shelf, { &a, &b, &late });
    for (Safe *m : { &a, &b, &late })
        SAME(m->shown("replaced"), QString());

    // Made-up and damaged files change nothing.
    const QString was = a.shown();
    const QString key = shelf.value(b.me).keys().first();
    shelf[s("bad")] = { { key, QJsonArray { 1, double(now), s("bad"), s("https://evil.example"), s("anna"), s("gotcha"), 0, 0 } },
                        { s("nonsense"), QJsonArray { 0, double(now), s("bad") } }, { QString(32, QLatin1Char('a')), s("text") },
                        { QString(32, QLatin1Char('b')), QJsonArray { 1, double(now), s("bad"), s("javascript:1"), s("x"), s("y"), 0, 0 } } };
    a.sync(shelf);
    SAME(a.shown(), was);
}

// Anything in any order: in the end everybody has what was done last to each
// login, and nothing another computer took away is lost at once.
static void anyLogins(quint32 seed)
{
    now = start;
    QRandomGenerator random(seed);
    QMap<QString, QJsonObject> shelf;
    QList<std::shared_ptr<Safe>> all;
    const int count = 2 + random.bounded(3);
    QList<Safe *> raw;
    for (int i = 0; i < count; ++i) {
        all.append(std::make_shared<Safe>(qPrintable(QString(QChar(u'a' + i)))));
        raw.append(all.last().get());
    }
    settleSafes(shelf, raw);
    QMap<QString, QString> expected;
    for (int step = 0; step < 60; ++step) {
        now += 1 + random.bounded(100000);
        Safe &m = *raw.at(random.bounded(count));
        const QString login = s("s%1/u%2").arg(random.bounded(4)).arg(random.bounded(3));
        const QStringList there = m.shown().split(s(", "), Qt::SkipEmptyParts);
        const bool has = std::any_of(there.begin(), there.end(), [&login](const QString &t) { return t.startsWith(login + QLatin1Char('=')); });
        const QString password = s("p%1").arg(step);
        switch (random.bounded(6)) {
        case 0:
        case 1:
            m.save(login, password);
            expected[login] = password;
            break;
        case 2:
            if (has) {
                m.remove(login);
                expected.remove(login);
            }
            break;
        case 3: {
            const QString name = s("n%1").arg(step), to = login.section(QLatin1Char('/'), 0, 0) + QLatin1Char('/') + name;
            if (has) {
                const QString kept = there.filter(QRegularExpression(QLatin1Char('^') + login + QLatin1Char('='))).first().section(QLatin1Char('='), 1);
                m.rename(login, name);
                expected.remove(login);
                expected[to] = kept;
            }
            break;
        }
        default:
            m.sync(shelf);
        }
    }
    std::shuffle(raw.begin(), raw.end(), random);
    settleSafes(shelf, raw);
    QStringList want;
    for (auto it = expected.begin(); it != expected.end(); ++it)
        want.append(it.key() + QLatin1Char('=') + it.value());
    want.sort();
    for (Safe *m : raw) {
        if (m->shown() != want.join(s(", ")))
            std::printf("  seed %u\n", seed);
        SAME(m->shown(), want.join(s(", ")));
    }
}

static void codes()
{
    CHECK(code.size() == 39 && code.count(QLatin1Char('-')) == 7);
    CHECK(SyncWire::newCode() != code);
    SAME(SyncWire::tidyCode(code), code);
    SAME(SyncWire::tidyCode(QString(code).toLower().replace(QLatin1Char('-'), QLatin1Char(' ')).replace(QLatin1Char('0'), QLatin1Char('o')).replace(QLatin1Char('1'), QLatin1Char('l'))), code);
    // Any one letter typed wrong is noticed.
    int noticed = 0;
    for (int i = 0; i < code.size(); ++i) {
        QString wrong = code;
        if (wrong.at(i) == QLatin1Char('-'))
            continue;
        wrong[i] = wrong.at(i) == QLatin1Char('7') ? QLatin1Char('8') : QLatin1Char('7');
        noticed += SyncWire::tidyCode(wrong).isEmpty();
    }
    CHECK(noticed == 32);
    CHECK(SyncWire::tidyCode(s("")).isEmpty() && SyncWire::tidyCode(code.left(30)).isEmpty() && SyncWire::tidyCode(code + s("A")).isEmpty());
    CHECK(SyncWire::tidyCode(s("ÄÖÜß-€ 漢字")).isEmpty());

    const SyncWire::Keys keys = SyncWire::keysOf(code);
    CHECK(keys.files.size() == 32 && keys.names.size() == 32 && keys.files != keys.names);
    CHECK(!SyncWire::keysOf(s("nonsense")).isValid());
    const QString name = s("0123456789abcdef-state");
    const QByteArray sealed = SyncWire::pack(keys, name, { { s("secret"), s("https://example.com/") } });
    QJsonObject out;
    CHECK(SyncWire::unpack(keys, name, sealed, &out) && out.value(s("secret")).toString() == s("https://example.com/") && out.value(s("v")).toInt() == 1);
    CHECK(!sealed.contains("example") && !sealed.contains("secret"));
    CHECK(!SyncWire::unpack(keys, s("0123456789abcdef-tabs"), sealed, &out));            // another file's
    CHECK(!SyncWire::unpack(SyncWire::keysOf(SyncWire::newCode()), name, sealed, &out)); // another code
    CHECK(!SyncWire::unpack({}, name, sealed, &out));
    for (int i = 0; i < sealed.size(); i += 7) {
        QByteArray bad = sealed;
        bad[i] = char(bad[i] ^ 1);
        CHECK(!SyncWire::unpack(keys, name, bad, &out));
        CHECK(!SyncWire::unpack(keys, name, sealed.left(i), &out));
    }
    // More than a phone's message may have.
    QString large;
    for (int i = 0; i < 400000; ++i)
        large += QString::number(QRandomGenerator::global()->generate(), 36);
    CHECK(SyncWire::unpack(keys, name, SyncWire::pack(keys, name, { { s("x"), large } }), &out) && out.value(s("x")).toString() == large);

    QString computer, kind;
    CHECK(SyncWire::splitName(name, &computer, &kind) && computer == s("0123456789abcdef") && kind == s("state"));
    CHECK(SyncWire::splitName(s("0123456789abcdef-w2976"), &computer, &kind) && kind == s("w2976"));
    for (const char *no : { "", "state", "0123456789abcdef", "0123456789abcdef-state.sync-conflict-1", "../0123456789abcdef-state", "0123456789ABCDEF-state", "0123456789abcdef-w", "0123456789abcdef-state\n" })
        CHECK(!SyncWire::splitName(s(no), &computer, &kind));
}

// ---- bookmarks

static void joining()
{
    Shelf shelf;
    Machine a("A"), b("B");
    a.add(s("a"));
    const qint64 news = a.folder(s("News"));
    a.add(s("n1"), news);
    a.add(s("b"));
    a.data->begin(false);
    CHECK(a.sync(shelf));
    SAME(a.shown(), s("a News(n1) b"));
    CHECK(!a.last.bookmarks); // nothing changed for the pages that show them

    // B has some of the same, some of its own, and something A deleted.
    a.add(s("old"));
    now += 1000;
    a.sync(shelf);
    a.remove(s("old"));
    a.title(s("b"), s("Bee"));
    now += 1000;
    a.sync(shelf);
    b.add(s("x"));
    b.add(s("b"));
    const qint64 bnews = b.folder(s("News"));
    b.add(s("n2"), bnews);
    b.add(s("old"), b.folder(s("Keep"), bnews));
    b.data->begin(true);
    now += 1000;
    CHECK(b.sync(shelf));
    SAME(b.shown(), s("a News(n1 n2 Keep(old)) Bee x")); // A's name for b, B's after A's, nothing lost, one News
    CHECK(b.last.bookmarks);
    CHECK(b.data->backups().size() == 1); // as it was before joining
    settle(shelf, { &a, &b });
    SAME(a.shown(), b.shown());
    const int writes = shelf.files.value(a.data->me() + s("-state")).first;
    settle(shelf, { &a, &b });
    CHECK(shelf.files.value(a.data->me() + s("-state")).first == writes); // and then it's quiet
    CHECK(!a.last.bookmarks && !b.last.bookmarks);
    // What it was before joining can be brought back, without anything twice.
    b.remove(s("x"));
    CHECK(b.data->restore(b.data->backups().first().toMap().value(s("file")).toString()) == 1);
    SAME(b.shown(), s("a News(n1 n2 Keep(old)) Bee x"));
    CHECK(b.data->restore(s("../store.sqlite")) == -1);
}

static void together()
{
    Shelf shelf;
    Machine a("A"), b("B"), c("C");
    for (const char *n : { "a", "b", "c", "d", "e", "f" })
        a.add(s(n));
    a.data->begin(false);
    a.sync(shelf);
    b.data->begin(true);
    c.data->begin(true);
    settle(shelf, { &a, &b, &c });
    SAME(b.shown(), s("a b c d e f"));
    SAME(c.shown(), s("a b c d e f"));

    // One moved here, another there: both stay moved.
    a.shift(0, 0, 5); // b c d e f a
    b.shift(0, 3, 0); // d a b c e f
    settle(shelf, { &a, &b, &c });
    SAME(a.shown(), s("d b c e f a"));
    SAME(b.shown(), a.shown());
    SAME(c.shown(), a.shown());

    // A name changed here while the folder is put in order there.
    a.title(s("c"), s("Cee"));
    b.shift(0, 5, 0); // writes every place
    settle(shelf, { &b, &a, &c });
    SAME(a.shown(), s("a d b Cee e f"));
    SAME(c.shown(), a.shown());

    // Deleted here while it's only moved along there: it stays deleted.
    a.remove(s("d"));
    b.shift(0, 5, 0);
    settle(shelf, { &a, &b, &c });
    SAME(b.shown(), s("f a b Cee e"));
    SAME(a.shown(), b.shown());

    // A folder deleted here, while something's put in it there: it's kept,
    // with only that in it.
    const qint64 work = a.folder(s("Work"));
    a.add(s("w1"), work);
    a.folder(s("Deep"), work);
    settle(shelf, { &a, &b, &c });
    SAME(c.shown(), s("f a b Cee e Work(w1 Deep())"));
    a.removeFolder(a.id(s("Work")));
    b.add(s("new"), b.id(s("Deep")));
    settle(shelf, { &a, &b, &c });
    SAME(a.shown(), s("f a b Cee e Work(Deep(new))"));
    SAME(b.shown(), a.shown());
    SAME(c.shown(), a.shown());

    // Two folders put into each other.
    a.folder(s("One"));
    a.folder(s("Two"));
    settle(shelf, { &a, &b, &c });
    a.order(a.id(s("One")), { { true, a.id(s("Two")), {}, {} } });
    b.order(b.id(s("Two")), { { true, b.id(s("One")), {}, {} } });
    settle(shelf, { &a, &b, &c });
    CHECK(a.shown().contains(s("One")) && a.shown().contains(s("Two")));
    SAME(b.shown(), a.shown());
    SAME(c.shown(), a.shown());

    // A folder's number used again isn't the old folder.
    Machine d("D");
    d.data->begin(true);
    settle(shelf, { &d, &a });
    const qint64 last = d.folder(s("Short"));
    settle(shelf, { &d, &a });
    d.removeFolder(last);
    CHECK(d.folder(s("Other")) == last);
    a.add(s("late"), a.id(s("Short")));
    settle(shelf, { &d, &a, &b });
    CHECK(a.shown().contains(s("Short(late)")) && a.shown().contains(s("Other()")));
    SAME(d.shown(), a.shown());

    // Deleted and added again.
    a.remove(s("b"));
    settle(shelf, { &a, &b });
    b.add(s("b"));
    settle(shelf, { &a, &b });
    CHECK(a.shown().split(QLatin1Char(' ')).contains(s("b")));
    SAME(a.shown(), b.shown());
}

static void reading()
{
    Shelf shelf;
    Machine a("A"), b("B");
    const auto put = [](Machine &m, const char *n) { m.sql("INSERT OR REPLACE INTO reading (url, title, added, read) VALUES (?, ?, ?, 0)", { Machine::url(s(n)), s(n), now }); };
    put(a, "one");
    put(b, "two");
    a.data->begin(false);
    a.sync(shelf);
    b.data->begin(true);
    settle(shelf, { &a, &b });
    SAME(a.reading(), s("one- two-"));
    SAME(b.reading(), s("one- two-"));
    a.sql("UPDATE reading SET read = 1 WHERE title = 'one'");
    b.sql("DELETE FROM reading WHERE title = 'two'");
    settle(shelf, { &a, &b });
    CHECK(a.last.error.isEmpty());
    SAME(a.reading(), s("one+"));
    SAME(b.reading(), s("one+"));
}

// ---- clocks, long absences, computers taken out

static void clocks()
{
    Shelf shelf;
    Machine a("A"), b("B");
    a.add(s("a"));
    a.data->begin(false);
    a.sync(shelf);
    b.data->begin(true);
    settle(shelf, { &a, &b });
    // A's clock is ten years ahead for a while.
    const qint64 real = now;
    now = real + 3650 * SyncData::day;
    a.title(s("a"), s("Future"));
    a.sync(shelf);
    now = real + 1000;
    settle(shelf, { &a, &b });
    SAME(b.shown(), s("Future"));
    b.title(s("a"), s("Later"));
    settle(shelf, { &b, &a });
    SAME(a.shown(), s("Later")); // not stuck until that year
    SAME(b.shown(), s("Later"));
    // A slow clock's changes still count after the ones it knows of.
    now -= 3600 * 1000;
    a.title(s("a"), s("Slow"));
    a.sync(shelf);
    now += 3600 * 1000;
    settle(shelf, { &b, &a });
    SAME(b.shown(), s("Slow"));
}

static void absence()
{
    Shelf shelf;
    Machine a("A"), b("B"), c("C");
    for (const char *n : { "a", "b", "c" })
        a.add(s(n));
    a.data->begin(false);
    a.sync(shelf);
    b.data->begin(true);
    c.data->begin(true);
    settle(shelf, { &a, &b, &c });
    // B is off for half a year. What was deleted stays deleted, what B added
    // meanwhile comes along.
    b.add(s("mine"));
    a.remove(s("a"));
    a.sync(shelf);
    now += 180 * SyncData::day;
    settle(shelf, { &a, &c });
    settle(shelf, { &b, &a, &c });
    SAME(b.shown(), s("b c mine"));
    SAME(a.shown(), b.shown());
    // C is never seen again. Its file has a bookmark that's deleted, and
    // when nobody remembers that any more, it still doesn't come back.
    a.remove(s("b"));
    for (int i = 0; i < 18; ++i) {
        now += 30 * SyncData::day;
        a.add(s("m%1").arg(i)); // so that its file is written
        b.add(s("n%1").arg(i));
        settle(shelf, { &a, &b }, 1);
    }
    CHECK(!a.shown().split(QLatin1Char(' ')).contains(s("b")));
    for (const SyncData::Item &i : a.data->items())
        CHECK(i.alive); // forgotten
    Machine d("D");
    d.data->begin(true);
    settle(shelf, { &d, &a, &b });
    CHECK(!d.shown().split(QLatin1Char(' ')).contains(s("b")));
    SAME(d.shown(), a.shown());
}

static void computers()
{
    Shelf shelf;
    Machine a("A"), b("B"), c("C");
    a.add(s("a"));
    a.data->begin(false);
    a.sync(shelf);
    b.data->begin(true);
    c.data->begin(true);
    b.data->setTabs({ QJsonArray { s("https://open.example/"), s("Open") }, QJsonArray { s("javascript:alert(1)"), s("No") } }, now);
    settle(shelf, { &a, &b, &c });
    const QVariantList all = a.data->computers();
    CHECK(all.size() == 3 && all.at(0).toMap().value(s("me")).toBool());
    for (const QVariant &v : all)
        if (v.toMap().value(s("name")).toString() == s("B")) {
            const QVariantList tabs = v.toMap().value(s("tabs")).toList();
            CHECK(tabs.size() == 1 && tabs.at(0).toMap().value(s("title")).toString() == s("Open"));
        }
    // Taken out: it stops, and keeps what it has.
    a.data->removeComputer(b.data->me(), now);
    now += 1000;
    a.sync(shelf);
    CHECK(a.data->computers().size() == 2);
    b.add(s("after"));
    CHECK(!b.sync(shelf));
    SAME(b.shown(), s("a after"));
    settle(shelf, { &a, &c });
    CHECK(c.data->computers().size() == 2);
    SAME(a.shown(), s("a"));
    // It leaves and joins again: with a new id, and what it has now.
    b.data->begin(true);
    b.data->set(s("name"), s("B"));
    settle(shelf, { &b, &a, &c });
    SAME(a.shown(), s("a after"));
    // Another computer with a copy of this one's id: it gets its own.
    const QString before = a.data->me();
    a.data->becomeAnother();
    CHECK(a.data->me() != before);
    settle(shelf, { &a, &c });
    SAME(a.shown(), s("a after"));

    // Switched off and on again, nothing that was deleted meanwhile goes away.
    c.data->want(s("bookmarks"), false);
    c.remove(s("a"));
    settle(shelf, { &c, &a });
    CHECK(!c.data->files(now).value(c.data->me() + s("-state")).contains(s("items")));
    SAME(a.shown(), s("a after"));
    c.data->want(s("bookmarks"), true);
    settle(shelf, { &c, &a });
    SAME(c.shown(), s("a after"));
}

static void backups()
{
    Shelf shelf;
    Machine a("A"), b("B");
    const qint64 f = a.folder(s("Many"));
    for (int i = 0; i < 30; ++i)
        a.add(s("p%1").arg(i), f);
    a.data->begin(false);
    a.sync(shelf);
    b.data->begin(true);
    settle(shelf, { &a, &b });
    CHECK(b.data->backups().isEmpty()); // it had none when it joined
    a.removeFolder(f);
    settle(shelf, { &a, &b });
    SAME(b.shown(), s(""));
    const QVariantList kept = b.data->backups();
    CHECK(kept.size() == 1 && kept.at(0).toMap().value(s("count")).toInt() == 30);
    CHECK(b.data->restore(kept.at(0).toMap().value(s("file")).toString()) == 30);
    settle(shelf, { &b, &a });
    CHECK(a.shown().startsWith(s("Many(p0 p1 p2 ")));
    SAME(a.shown(), b.shown());
}

// ---- history

static void history()
{
    Shelf shelf;
    Machine a("A"), b("B");
    const qint64 day = SyncData::day;
    a.visit(s("ancient"), now - 100 * day);
    a.visit(s("week"), now - 7 * day);
    a.visit(s("a1"), now - 5000);
    b.visit(s("b1"), now - 4000);
    a.data->begin(false);
    a.sync(shelf);
    b.data->begin(true);
    settle(shelf, { &a, &b });
    SAME(a.pages(), s("ancient week a1 b1"));
    SAME(b.pages(), s("week a1 b1")); // not the old ones
    int weeks = 0;
    for (const QString &name : shelf.files.keys())
        weeks += name.startsWith(a.data->me()) && name.contains(s("-w"));
    CHECK(weeks == 2);
    // Opened on both: the latest time, the higher count.
    a.visit(s("b1"));
    a.visit(s("b1"));
    settle(shelf, { &a, &b });
    CHECK(b.sql("SELECT visits FROM history WHERE title = 'b1'").toInt() == 3);
    CHECK(b.sql("SELECT last FROM history WHERE title = 'b1'") == a.sql("SELECT last FROM history WHERE title = 'b1'"));
    // Forgotten here: forgotten there, and not in any file.
    a.sql("DELETE FROM history WHERE title = 'b1'");
    settle(shelf, { &a, &b });
    SAME(b.pages(), s("week a1"));
    for (const auto &f : shelf.files.keys()) {
        QJsonObject content;
        SyncWire::unpack(a.keys, f, shelf.files.value(f).second, &content);
        CHECK(!QJsonDocument(content).toJson().contains("b1.example"));
    }
    // Opened again later, it's there again.
    b.visit(s("b1"));
    settle(shelf, { &b, &a });
    SAME(a.pages(), s("ancient week a1 b1"));
    // Everything cleared here is cleared there, also what wasn't known here.
    b.visit(s("unknown"));
    now += 1000;
    a.sql("DELETE FROM history");
    a.sync(shelf);
    settle(shelf, { &b, &a });
    SAME(b.pages(), s(""));
    SAME(a.pages(), s(""));
    a.visit(s("fresh"));
    settle(shelf, { &a, &b });
    SAME(b.pages(), s("fresh"));
    // Off here: nothing comes or goes.
    b.data->want(s("history"), false);
    a.visit(s("a2"));
    b.visit(s("b2"));
    settle(shelf, { &a, &b });
    SAME(a.pages(), s("fresh a2"));
    SAME(b.pages(), s("fresh b2"));
    CHECK(shelf.files.keys().filter(b.data->me() + s("-w")).isEmpty());
    b.data->want(s("history"), true);
    settle(shelf, { &b, &a });
    SAME(a.pages(), s("fresh a2 b2"));
    SAME(b.pages(), s("fresh a2 b2"));
}

// ---- many changes in any order

static void anything(quint32 seed)
{
    QRandomGenerator random(seed);
    const auto below = [&random](int n) { return int(random.bounded(n)); };
    Shelf shelf;
    std::vector<std::unique_ptr<Machine>> all;
    QSet<QString> added, deleted;
    for (int i = 0; i < 4; ++i) {
        all.push_back(std::make_unique<Machine>("M"));
        Machine &m = *all.back();
        for (int k = 0; k < 4; ++k) {
            const QString n = s("s%1x%2").arg(k + i).arg(seed);
            m.add(n, k % 2 ? m.folder(s("F%1").arg(k)) : 0);
            added.insert(Machine::url(n));
        }
        m.data->begin(i > 0);
        now += 10;
        m.sync(shelf);
    }
    for (int step = 0; step < 150; ++step) {
        Machine &m = *all[size_t(below(4))];
        now += below(5000);
        QList<qint64> folders { 0 };
        QSqlQuery q(QSqlDatabase::database(m.connection));
        q.exec(s("SELECT id FROM folders ORDER BY id"));
        while (q.next())
            folders.append(q.value(0).toLongLong());
        q.finish();
        const qint64 f = folders.at(below(int(folders.size())));
        switch (below(9)) {
        case 0:
        case 1: {
            const QString n = s("k%1x%2").arg(step).arg(seed);
            m.add(n, f);
            added.insert(Machine::url(n));
            break;
        }
        case 2:
            m.folder(s("G%1").arg(step), f);
            break;
        case 3: {
            const auto in = m.in(f);
            if (in.size() > 1)
                m.shift(f, below(int(in.size())), below(int(in.size())));
            break;
        }
        case 4: { // into another folder
            const auto in = m.in(f);
            const qint64 to = folders.at(below(int(folders.size())));
            if (in.isEmpty())
                break;
            const auto e = in.at(below(int(in.size())));
            if (e.folder && m.tree(e.id).contains(to))
                break;
            auto there = m.in(to);
            there.removeIf([&e](const Machine::Entry &x) { return x.folder == e.folder && x.id == e.id && x.url == e.url; });
            there.append(e);
            m.order(to, there);
            break;
        }
        case 5: {
            const auto in = m.in(f);
            if (in.isEmpty() || in.first().folder)
                break;
            deleted.insert(in.first().url);
            m.sql("DELETE FROM bookmarks WHERE url = ?", { in.first().url });
            break;
        }
        case 6:
            if (f && below(3) == 0)
                for (const QString &url : m.removeFolder(f))
                    deleted.insert(url);
            break;
        default:
            m.sync(shelf);
        }
    }
    QList<Machine *> list;
    for (const auto &m : all)
        list.append(m.get());
    settle(shelf, list, 4);
    const QString want = all[0]->shown();
    for (const auto &m : all) {
        if (m->shown() != want)
            std::printf("seed %u differs:\n  %s\n  %s\n", seed, qPrintable(m->shown()), qPrintable(want));
        CHECK(m->shown() == want);
        CHECK(!m->last.bookmarks);
        // Nothing is lost that nobody deleted, and nothing is out of sight.
        int seen = 0;
        for (const QString &url : std::as_const(added)) {
            const bool there = m->sql("SELECT 1 FROM bookmarks WHERE url = ?", { url }).toInt() == 1;
            if (!deleted.contains(url))
                CHECK(there);
            seen += there;
        }
        int shown = 0;
        for (const qint64 f : m->tree(0))
            for (const Machine::Entry &e : m->in(f))
                shown += !e.folder;
        CHECK(shown == seen && m->sql("SELECT COUNT(*) FROM bookmarks").toInt() == seen);
    }
}

static void speed()
{
    Shelf shelf;
    Machine a("A"), b("B");
    QSqlDatabase::database(a.connection).transaction();
    qint64 f = 0;
    for (int i = 0; i < 5000; ++i) {
        if (i % 50 == 0)
            f = a.folder(s("Folder %1").arg(i));
        a.sql("INSERT INTO bookmarks (url, title, added, folder, pos) VALUES (?, ?, ?, ?, ?)",
              { s("https://www.site%1.example/articles/%2/a-title-of-some-length").arg(i % 700).arg(i), s("A title of some length, number %1").arg(i), now, f, i });
    }
    for (int i = 0; i < 60000; ++i)
        a.sql("INSERT INTO history (url, title, visits, last) VALUES (?, ?, 1, ?)",
              { s("https://www.site%1.example/pages/%2?from=somewhere").arg(i % 3000).arg(i), s("A page with a title, number %1").arg(i), now - i * 120000LL });
    QSqlDatabase::database(a.connection).commit();
    a.data->begin(false);
    b.data->begin(true);
    QElapsedTimer t;
    const auto took = [&t](const char *what) { std::printf("%-44s %5lld ms\n", what, (long long)t.restart()); };
    t.start();
    a.sync(shelf);
    took("5000 bookmarks and 60000 pages, the first time");
    b.sync(shelf);
    took("another computer joins");
    b.sync(shelf);
    took("nothing new");
    b.visit(s("one"));
    b.add(s("two"));
    t.restart();
    b.sync(shelf);
    took("one page and one bookmark more");
    a.sync(shelf);
    took("which the first one gets");
    qint64 size = 0, week = 0;
    for (auto it = shelf.files.begin(); it != shelf.files.end(); ++it) {
        size += it->second.size();
        if (it.key().contains(s("-w")))
            week = std::max<qint64>(week, it->second.size());
    }
    std::printf("%lld files, %lld kB, a full week %lld kB, bookmarks %lld kB\n", (long long)shelf.files.size(), (long long)size / 1000, (long long)week / 1000,
                (long long)shelf.files.value(a.data->me() + s("-state")).second.size() / 1000);
}

// ---- the places, and the worker

// WebDAV, as little as Hermod needs.
class Dav : public QTcpServer
{
public:
    QHash<QString, std::pair<int, QByteArray>> files;
    QSet<QString> folders { s("/"), s("/dav/") };
    QByteArray login = "Basic " + QByteArray("me:pass wörd").toBase64();
    QStringList asked;
    int fail = 0;       // the status of every answer, if not 0
    bool silent = false;
    Dav()
    {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *c = nextPendingConnection())
                connect(c, &QTcpSocket::readyRead, this, [this, c] {
                    QByteArray all = c->property("read").toByteArray() + c->readAll();
                    for (;;) {
                        const qsizetype end = all.indexOf("\r\n\r\n");
                        if (end < 0)
                            break;
                        const QList<QByteArray> head = all.left(end).split('\n');
                        qsizetype length = 0;
                        QByteArray who;
                        for (const QByteArray &line : head) {
                            if (line.toLower().startsWith("content-length:"))
                                length = line.mid(15).trimmed().toLongLong();
                            if (line.toLower().startsWith("authorization:"))
                                who = line.mid(14).trimmed();
                        }
                        if (all.size() < end + 4 + length)
                            break;
                        const QByteArray body = all.mid(end + 4, length);
                        all = all.mid(end + 4 + length);
                        const QList<QByteArray> first = head.first().trimmed().split(' ');
                        if (!silent)
                            answer(c, first.value(0), QString::fromUtf8(QByteArray::fromPercentEncoding(first.value(1))), body, who);
                    }
                    c->setProperty("read", all);
                });
        });
    }
    QString address(const char *path) const { return s("http://127.0.0.1:%1%2").arg(serverPort()).arg(s(path)); }
    void answer(QTcpSocket *c, const QByteArray &method, const QString &path, const QByteArray &body, const QByteArray &who)
    {
        asked += QString::fromLatin1(method) + QLatin1Char(' ') + path;
        int status = 404;
        QByteArray out;
        const QString parent = path.left(path.lastIndexOf(QLatin1Char('/'), -2) + 1);
        if (fail) {
            status = fail;
        } else if (who != login) {
            status = 401;
        } else if (method == "PROPFIND") {
            if (folders.contains(path)) {
                status = 207;
                out = "<?xml version=\"1.0\"?><d:multistatus xmlns:d=\"DAV:\" xmlns:oc=\"http://owncloud.org/ns\">";
                const auto entry = [&out](const QString &p, const QByteArray &props) {
                    out += "<d:response><d:href>" + QUrl::toPercentEncoding(p, "/") + "</d:href><d:propstat><d:prop>" + props + "</d:prop></d:propstat></d:response>";
                };
                entry(path, "<d:resourcetype><d:collection/></d:resourcetype>");
                for (auto it = files.begin(); it != files.end(); ++it)
                    if (it.key().startsWith(path) && !it.key().mid(path.size()).contains(QLatin1Char('/')))
                        entry(it.key(), "<d:resourcetype/><d:getetag>&quot;" + QByteArray::number(it->first) + "&quot;</d:getetag><d:getcontentlength>" + QByteArray::number(it->second.size()) + "</d:getcontentlength>");
                out += "</d:multistatus>";
            }
        } else if (method == "MKCOL") {
            status = folders.contains(path) ? 405 : folders.contains(parent) ? 201 : 409;
            if (status == 201)
                folders.insert(path);
        } else if (method == "GET" && files.contains(path)) {
            status = 200;
            out = files.value(path).second;
        } else if (method == "PUT") {
            status = folders.contains(parent) ? 201 : 409;
            if (status == 201) {
                files[path].first++;
                files[path].second = body;
            }
        } else if (method == "DELETE") {
            status = files.remove(path) || folders.remove(path) ? 204 : 404;
        }
        c->write("HTTP/1.1 " + QByteArray::number(status) + " X\r\nContent-Length: " + QByteArray::number(out.size()) + "\r\nContent-Type: application/xml\r\n\r\n" + out);
    }
};

static bool until(const std::function<bool()> &ok, int ms = 10000)
{
    QElapsedTimer t;
    t.start();
    while (!ok() && t.elapsed() < ms) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(5);
    }
    return ok();
}

struct Home
{
    QTemporaryDir dir;
    QString connection = s("home%1").arg(quintptr(this));
    QByteArray secret = "a made-up keyring's secret";
    bool locked = false;
    std::unique_ptr<Sync> sync;
    int stored = 0;
    int taken = 0, replaced = 0;
    Home()
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(s("QSQLITE"), connection);
        db.setDatabaseName(dir.path() + s("/store.sqlite"));
        db.open();
        Machine::schema(db);
        open();
    }
    // The saved passwords, with the same key as the sync has.
    Safe safe { "home" };
    void login(const char *login, const char *password)
    {
        now = QDateTime::currentMSecsSinceEpoch();
        safe.save(s(login), s(password));
        sync->changed(s("items"));
    }
    ~Home()
    {
        sync.reset();
        QSqlDatabase::database(connection).close();
        QSqlDatabase::removeDatabase(connection);
    }
    void open()
    {
        sync = std::make_unique<Sync>(dir.path() + s("/backups"), [this](bool, QString *error) {
            if (locked)
                *error = s("The keyring stayed locked.");
            return locked ? QByteArray() : secret;
        });
        QObject::connect(sync.get(), &Sync::stored, sync.get(), [this] { ++stored; });
        QObject::connect(sync.get(), &Sync::storedPasswords, sync.get(), [this](int n) { ++taken; replaced += n; });
        safe.secret = secret;
        sync->setDatabaseFile(dir.path() + s("/store.sqlite"));
        sync->setPasswordsFile(safe.dir.path() + s("/passwords.sqlite"));
        sync->open();
    }
    void sql(const QString &text)
    {
        QSqlQuery q(QSqlDatabase::database(connection));
        if (!q.exec(text))
            std::printf("%s: %s\n", qPrintable(text), qPrintable(q.lastError().text()));
    }
    void add(const char *name)
    {
        sql(s("INSERT INTO bookmarks (url, title, added, folder, pos) VALUES ('https://%1.example/', '%1', 1, 0, 1)").arg(s(name)));
        sync->changed(s("items"));
    }
    bool has(const char *name)
    {
        QSqlQuery q(QSqlDatabase::database(connection));
        return q.exec(s("SELECT 1 FROM bookmarks WHERE title = '%1'").arg(s(name))) && q.next();
    }
    QString state() const { return sync->info().value(s("state")).toString(); }
    QString problem() const { return sync->info().value(s("problem")).toString(); }
    QString begin(const QVariantMap &place, const QString &code = QString())
    {
        QSignalSpy spy(sync.get(), &Sync::begun);
        sync->start(place, code);
        return until([&] { return !spy.isEmpty(); }) ? spy.first().first().toString() : s("(no answer)");
    }
    QVariantMap look(const QVariantMap &place)
    {
        QSignalSpy spy(sync.get(), &Sync::looked);
        sync->look(place);
        return until([&] { return !spy.isEmpty(); }) ? spy.first().first().toMap() : QVariantMap();
    }
};

// Asks again and again, but not while it's busy.
static void nudge(Home &h)
{
    if (h.state() != s("busy"))
        h.sync->syncNow();
}

static void workers(const QVariantMap &place, const std::function<QStringList()> &files)
{
    Home a, b;
    CHECK(until([&] { return a.sync->info().contains(s("on")); }));
    CHECK(!a.sync->on());
    {
        QSqlQuery q(QSqlDatabase::database(a.connection));
        q.exec(s("SELECT 1 FROM sqlite_master WHERE name LIKE 'sync%'"));
        CHECK(!q.next()); // nothing is made for who doesn't use it
    }
    a.add("first");
    b.add("other");
    QVariantMap there = a.look(place);
    SAME(there.value(s("problem")).toString(), s(""));
    CHECK(!there.value(s("found")).toBool());
    CHECK(files().isEmpty());
    CHECK(b.begin(place, code).startsWith(s("There's no sync in that place")));
    a.locked = true;
    CHECK(a.begin(place).contains(s("stayed locked")));
    CHECK(!a.sync->on() && files().isEmpty());
    a.locked = false;
    SAME(a.begin(place), s(""));
    CHECK(until([&] { return a.state() == s("ok"); }));
    const QString join = a.sync->info().value(s("code")).toString();
    CHECK(Sync::codeFits(join));
    CHECK(files().filter(s("-state")).size() == 1);

    CHECK(b.look(place).value(s("found")).toBool());
    CHECK(b.begin(place).startsWith(s("There's a sync in that place already")));
    CHECK(b.begin(place, s("ABCD")).startsWith(s("That isn't a whole code")));
    CHECK(b.begin(place, SyncWire::newCode()).startsWith(s("That code is for another sync")));
    CHECK(!b.sync->on() && !b.has("first"));
    SAME(b.begin(place, join.toLower()), s(""));
    CHECK(until([&] { return b.has("first") && b.state() == s("ok"); }));
    CHECK(b.has("other") && b.stored == 1);
    a.sync->syncNow();
    CHECK(until([&] { return a.has("other") && a.state() == s("ok"); }));
    // By itself, in a while (the time runs faster here).
    a.add("later");
    b.sync->syncNow();
    CHECK(until([&] { if (!b.has("later")) nudge(b); return b.has("later"); }));
    CHECK(until([&] { return b.sync->info().value(s("computers")).toList().size() == 2 && b.state() == s("ok"); }));

    // Closed and opened again.
    a.sync.reset();
    a.open();
    CHECK(until([&] { return a.state() == s("ok"); }));
    SAME(a.sync->info().value(s("code")).toString(), join);

    // Another keyring: the code can't be read.
    a.sync.reset();
    const QByteArray secret = a.secret;
    a.secret = "another";
    a.open();
    CHECK(until([&] { return a.state() == s("problem"); }));
    CHECK(a.problem().startsWith(s("The keyring has another key")));
    a.sync.reset();
    a.secret = secret;
    a.open();
    CHECK(until([&] { return a.state() == s("ok"); }));

    // A copy of B's whole folder on a third computer.
    Home c;
    c.sync.reset();
    b.sync.reset();
    QSqlDatabase::database(c.connection).close();
    QFile::remove(c.dir.path() + s("/store.sqlite"));
    CHECK(QFile::copy(b.dir.path() + s("/store.sqlite"), c.dir.path() + s("/store.sqlite")));
    QSqlDatabase::database(c.connection).open();
    b.open();
    b.add("onB");
    CHECK(until([&] { return b.state() == s("ok") && files().filter(s("-state")).size() == 2; }));
    b.sync->syncNow();
    CHECK(until([&] { if (!a.has("onB")) nudge(a); return a.has("onB"); }));
    c.open();
    c.add("onC");
    CHECK(until([&] { return c.state() == s("ok") && c.has("onB") && files().filter(s("-state")).size() == 3; }));
    CHECK(until([&] { if (!a.has("onC")) nudge(a); return a.has("onC"); }));

    // One taken out stops by itself.
    QString id;
    for (const QVariant &v : c.sync->info().value(s("computers")).toList())
        if (v.toMap().value(s("me")).toBool())
            id = v.toMap().value(s("id")).toString();
    a.sync->removeComputer(id);
    CHECK(until([&] { nudge(c); return !c.sync->on(); }));
    CHECK(c.sync->info().value(s("left")).toString().startsWith(s("This computer was taken out")));
    CHECK(c.has("onC"));

    // Leaving takes one's own files along; ending it for all, everything.
    b.sync->stop(false);
    CHECK(until([&] { return !b.sync->on(); }));
    CHECK(files().filter(s("-state")).size() == 1 && b.has("onB"));
    a.sync->stop(true);
    CHECK(until([&] { return !a.sync->on(); }));
    CHECK(files().isEmpty() && a.has("onB"));
    // One that comes later hears about it, and keeps everything.
    SAME(a.begin(place), s(""));
    CHECK(until([&] { return a.state() == s("ok"); }));
    SAME(b.begin(place, a.sync->info().value(s("code")).toString()), s(""));
    CHECK(until([&] { return b.state() == s("ok"); }));
    a.sync->stop(true);
    CHECK(until([&] { return !a.sync->on(); }));
    CHECK(until([&] { nudge(b); return b.state() == s("problem"); }));
    CHECK(b.problem().contains(s("stop it here too")) && b.has("onB") && files().isEmpty());
    b.sync->stop(false);
    CHECK(until([&] { return !b.sync->on(); }));
    CHECK(!a.look(place).value(s("found")).toBool());
}

static void folder()
{
    QTemporaryDir disk;
    const QString ours = disk.path() + s("/HermodSync");
    const auto files = [&] { return QDir(ours).entryList(QDir::Files); };
    const QVariantMap place { { s("kind"), s("folder") }, { s("address"), QUrl::fromLocalFile(disk.path()).toString() } };
    workers(place, files);
    CHECK(!QFileInfo::exists(ours)); // and the folder too

    Home a, b;
    SAME(a.look({ { s("kind"), s("folder") }, { s("address"), disk.path() + s("/nowhere") } }).value(s("problem")).toString(), s("That folder isn't there."));
    CHECK(!a.look({ { s("kind"), s("folder") }, { s("address"), s("") } }).value(s("problem")).toString().isEmpty());
    SAME(a.begin(place), s(""));
    CHECK(until([&] { return a.state() == s("ok"); }));
    // The folder itself is found as well as the one it's in.
    SAME(b.begin({ { s("kind"), s("folder") }, { s("address"), ours } }, a.sync->info().value(s("code")).toString()), s(""));
    CHECK(until([&] { return b.state() == s("ok"); }));
    // A folder says that something changed: nobody asks here.
    a.add("quick");
    CHECK(until([&] { return b.has("quick"); }));
    // A drive that isn't there: nothing is made in its place, nothing is
    // lost, and it goes on when it's back.
    CHECK(until([&] { return a.state() == s("ok") && b.state() == s("ok"); }));
    QDir(disk.path()).rename(s("HermodSync"), s("away"));
    a.add("offline");
    CHECK(until([&] { nudge(a); return a.state() == s("problem"); }));
    CHECK(a.problem().contains(s("stop it here too")) && !QFileInfo::exists(ours));
    QString problem;
    QList<SyncPlace::File> none;
    SyncPlace::Settings unplugged;
    unplugged.kind = s("folder");
    unplugged.address = disk.path() + s("/nowhere/HermodSync");
    CHECK(SyncPlace::make(unplugged, &problem)->list(&none).text.contains(s("isn't there")));
    QDir(disk.path()).rename(s("away"), s("HermodSync"));
    CHECK(until([&] { nudge(a); return a.state() == s("ok"); }));
    CHECK(until([&] { if (!b.has("offline")) nudge(b); return b.has("offline"); }));
    // Other files there are nobody's business, and a damaged one is passed over.
    QFile note(ours + s("/notes.txt"));
    CHECK(note.open(QIODevice::WriteOnly) && note.write("mine") == 4);
    note.close();
    const QString own = QDir(ours).entryList({ s("*-state") }).first();
    QFile bad(ours + QLatin1Char('/') + own);
    CHECK(bad.resize(50));
    a.add("still");
    CHECK(until([&] { if (b.has("still")) return true; nudge(a); nudge(b); return false; }));
    b.sync->stop(false);
    a.sync->stop(true);
    CHECK(until([&] { return !a.sync->on() && !b.sync->on(); }));
    CHECK(files() == QStringList(s("notes.txt")));
}

// Passwords between two computers with keyrings of their own.
static void passwords()
{
    QTemporaryDir disk;
    const QVariantMap place { { s("kind"), s("folder") }, { s("address"), disk.path() } };
    const auto inPlace = [&](const QString &code) { // what each state file has of them
        QStringList out;
        const QDir dir(disk.path() + s("/HermodSync"));
        for (const QString &name : dir.entryList({ s("*-state") })) {
            QFile f(dir.filePath(name));
            QJsonObject content;
            CHECK(f.open(QIODevice::ReadOnly));
            const QByteArray sealed = f.readAll();
            CHECK(!sealed.contains("secret one") && !sealed.contains("shop.example"));
            CHECK(SyncWire::unpack(SyncWire::keysOf(code), name, sealed, &content));
            out.append(content.contains(s("logins")) ? QString::number(content.value(s("logins")).toObject().size()) : s("-"));
        }
        out.sort();
        return out.join(QLatin1Char(' '));
    };
    const auto tables = [](Home &h) {
        QSqlQuery q(QSqlDatabase::database(h.safe.connection));
        q.exec(s("SELECT COUNT(*) FROM sqlite_master WHERE name LIKE 'sync%' OR tbl_name LIKE 'sync%'"));
        return q.next() ? q.value(0).toInt() : -1;
    };
    Home a, b;
    a.sync.reset();
    b.sync.reset();
    a.secret = "the keyring of one";
    b.secret = "the keyring of another";
    a.open();
    b.open();
    a.login("shop/anna", "secret one");
    b.login("bank/anna", "secret two");
    SAME(a.begin(place), s(""));
    CHECK(until([&] { return a.state() == s("ok"); }));
    const QString join = a.sync->info().value(s("code")).toString();
    a.add("one");
    SAME(b.begin(place, join), s(""));
    CHECK(until([&] { return b.has("one") && b.state() == s("ok"); }));
    // Off until it's switched on, on each.
    CHECK(!a.sync->info().value(s("passwords")).toBool() && !b.sync->info().value(s("passwords")).toBool());
    SAME(inPlace(join), s("- -"));
    CHECK(tables(a) == 0 && tables(b) == 0);
    a.sync->want(s("passwords"), true);
    CHECK(until([&] { return inPlace(join) == s("- 1"); }));
    a.add("two");
    CHECK(until([&] { if (!b.has("two")) nudge(b); return b.has("two"); }));
    SAME(b.safe.shown(), s("bank/anna=secret two"));
    b.sync->want(s("passwords"), true);
    CHECK(until([&] { return b.safe.shown() == s("bank/anna=secret two, shop/anna=secret one"); }));
    CHECK(until([&] { if (b.safe.shown() != a.safe.shown()) nudge(a); return b.safe.shown() == a.safe.shown(); }));
    CHECK(until([&] { return a.taken == 1 && b.taken == 1; }) && a.replaced == 0 && b.replaced == 0);
    // A folder says when it changes.
    a.login("shop/anna", "secret three");
    CHECK(until([&] { return b.safe.shown() == s("bank/anna=secret two, shop/anna=secret three"); }));
    CHECK(until([&] { return b.replaced == 1; }));
    SAME(b.safe.shown("replaced"), s("shop/anna=secret one"));
    // Changed and deleted while Hermod wasn't running.
    b.sync.reset();
    now = QDateTime::currentMSecsSinceEpoch();
    b.safe.save(s("shop/anna"), s("secret four"));
    b.safe.sql("DELETE FROM logins WHERE origin = ?", { Safe::site(s("bank")) });
    b.open();
    CHECK(until([&] { return a.safe.shown() == s("shop/anna=secret four"); }));
    SAME(a.safe.shown("replaced"), s("bank/anna=secret two gone, shop/anna=secret three"));
    // What was last written is noted here as a hash that gives nothing away.
    CHECK(until([&] { return a.state() == s("ok") && b.state() == s("ok"); }));
    {
        QSqlQuery q(QSqlDatabase::database(a.connection));
        q.exec(s("SELECT s.value, f.hash FROM sync_settings s, sync_files f WHERE s.key = 'me' AND f.name = s.value || '-state'"));
        CHECK(q.next());
        QFile f(disk.path() + s("/HermodSync/") + q.value(0).toString() + s("-state"));
        QJsonObject content;
        CHECK(f.open(QIODevice::ReadOnly) && SyncWire::unpack(SyncWire::keysOf(join), q.value(0).toString() + s("-state"), f.readAll(), &content));
        for (const char *extra : { "run", "seen", "v" })
            content.remove(s(extra));
        CHECK(q.value(1).toByteArray().size() == 32
              && q.value(1).toByteArray() != QCryptographicHash::hash(QJsonDocument(content).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256));
    }
    // Switched off: they leave the place, and stay on both.
    a.sync->want(s("passwords"), false);
    CHECK(until([&] { return inPlace(join).startsWith(s("- ")) && a.state() == s("ok"); }));
    CHECK(tables(a) == 0);
    a.login("new/anna", "only here");
    a.add("three");
    CHECK(until([&] { return b.has("three"); }));
    SAME(b.safe.shown(), s("shop/anna=secret four"));
    CHECK(a.safe.shown().contains(s("shop/anna=secret four")));
    b.sync->stop(false);
    a.sync->stop(true);
    CHECK(until([&] { return !a.sync->on() && !b.sync->on(); }));
    CHECK(tables(a) == 0 && tables(b) == 0);
    SAME(b.safe.shown(), s("shop/anna=secret four"));
}

static void webdav()
{
    Dav server;
    const auto files = [&] { QStringList out = server.files.keys(); out.sort(); return out; };
    const auto place = [&](const char *path, const char *password = "pass wörd") {
        return QVariantMap { { s("kind"), s("webdav") }, { s("address"), server.address(path) }, { s("user"), s("me") }, { s("password"), s(password) } };
    };
    workers(place("/dav"), files);
    CHECK(!server.folders.contains(s("/dav/HermodSync/")));

    Home a;
    CHECK(a.look(place("/dav", "wrong")).value(s("problem")).toString().contains(s("username and password")));
    CHECK(a.look(place("/nothing")).value(s("problem")).toString().contains(s("isn't on the server")));
    // Nextcloud's address, as people know it.
    server.folders.insert(s("/cloud/remote.php/dav/files/me/"));
    SAME(a.look(place("/cloud")).value(s("problem")).toString(), s(""));
    SAME(a.begin(place("/cloud/index.php/apps/files/")), s(""));
    CHECK(until([&] { return a.state() == s("ok"); }));
    CHECK(server.folders.contains(s("/cloud/remote.php/dav/files/me/HermodSync/")));
    // The server is full, then down, then back.
    server.fail = 507;
    a.add("more");
    CHECK(until([&] { nudge(a); return a.problem().contains(s("no room")); }));
    server.fail = 0;
    CHECK(until([&] { nudge(a); return a.state() == s("ok"); }));
    CHECK(a.problem().isEmpty());
    // Quitting while it doesn't answer doesn't wait for it.
    server.silent = true;
    server.asked.clear();
    a.sync->syncNow();
    CHECK(until([&] { return !server.asked.isEmpty() || a.state() == s("busy"); }));
    QElapsedTimer t;
    t.start();
    a.sync.reset();
    CHECK(t.elapsed() < 2000);

    // Addresses.
    const auto whole = [](const char *typed) {
        QString problem;
        const QUrl url = DavPlace::whole(s(typed), &problem);
        return url.isEmpty() ? s("! ") + problem.left(20) : url.toString();
    };
    SAME(whole("cloud.example.com"), s("https://cloud.example.com/"));
    SAME(whole(" https://cloud.example.com/remote.php/dav/files/me "), s("https://cloud.example.com/remote.php/dav/files/me/"));
    SAME(whole("davs://cloud.example.com/x/"), s("https://cloud.example.com/x/"));
    SAME(whole("http://cloud.example.com/"), s("! The address has to s"));
    SAME(whole("http://192.168.1.20:8080/dav"), s("http://192.168.1.20:8080/dav/"));
    SAME(whole("http://nas.local/"), s("http://nas.local/"));
    SAME(whole("https://me:secret@cloud.example.com/"), s("https://cloud.example.com/"));
    SAME(whole("ftp://example.com/"), s("! That isn't an addres"));
    SAME(whole(""), s("! Type the server's ad"));
    // Other servers' ways to write a list.
    bool is = false;
    const auto list = DavPlace::parseList("<?xml version=\"1.0\"?><D:multistatus xmlns:D=\"DAV:\"><D:response><D:href>https://x.example/HermodSync/</D:href><D:propstat><D:prop>"
                                          "<D:resourcetype><D:collection/></D:resourcetype></D:prop></D:propstat></D:response><D:response><D:href>/HermodSync/0123456789abcdef%2Dstate</D:href>"
                                          "<D:propstat><D:prop><D:getlastmodified>Sat, 19 Dec 2026 10:00:00 GMT</D:getlastmodified><D:getcontentlength>12</D:getcontentlength></D:prop></D:propstat>"
                                          "</D:response><D:response><D:href>/HermodSync/other</D:href></D:response></D:multistatus>", &is);
    CHECK(is && list.size() == 1 && list.value(0).name == s("0123456789abcdef-state") && list.value(0).tag == s("Sat, 19 Dec 2026 10:00:00 GMT-12"));
    CHECK(DavPlace::parseList("<html><body>Sign in</body></html>", &is).isEmpty() && !is);
}

int main(int argc, char **argv)
{
    qputenv("HERMOD_SYNC_PACE", "50");
    QCoreApplication app(argc, argv);
    // sync-test speed: how long it takes with a lot of everything.
    if (argc > 1 && qstrcmp(argv[1], "speed") == 0) {
        speed();
        return failures ? 1 : 0;
    }
    // sync-test <how many> <from>: only made-up changes, with those seeds.
    if (argc > 2) {
        for (int seed = atoi(argv[2]), end = seed + atoi(argv[1]); seed < end; ++seed)
            anything(quint32(seed)), anyLogins(quint32(seed));
        std::printf(failures ? "%d failed\n" : "all passed\n", failures);
        return failures ? 1 : 0;
    }
    codes();
    joining();
    together();
    reading();
    clocks();
    absence();
    computers();
    backups();
    history();
    const int seeds = argc > 1 ? atoi(argv[1]) : 8;
    for (int seed = 1; seed <= seeds; ++seed)
        anything(quint32(seed)), anyLogins(quint32(seed));
    logins();
    folder();
    passwords();
    webdav();
    std::printf(failures ? "%d failed\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
