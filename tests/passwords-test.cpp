// Saved passwords (src/passwords.cpp): encryption, what's offered, import
// from made-up Chrome and Firefox profiles and password files, export.
// Everything is made up, in a throwaway folder, with a made-up keyring key.
#include "../src/firefoxlogins.h"
#include "../src/passwordcheck.h"
#include "../src/passwords.h"
#include "../src/safestorage.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTextStream>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

#undef slots // NSS has a struct field of this name
#include <nss.h>
#include <pk11pub.h>
#include <pk11sdr.h>
#include <secitem.h>

static int failures = 0;

static void check(bool ok, const char *what, const QString &got = QString())
{
    QTextStream out(stdout);
    out << (ok ? "ok    " : "FAIL  ") << what;
    if (!ok && !got.isEmpty())
        out << "  (" << got << ")";
    out << Qt::endl;
    if (!ok)
        ++failures;
}

static QString s(const char *text) { return QString::fromUtf8(text); }

static QString show(const QVariantMap &map)
{
    return QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(map)).toJson(QJsonDocument::Compact));
}

static void writeFile(const QString &path, const QByteArray &content)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    if (f.open(QIODevice::WriteOnly))
        f.write(content);
}

// A Firefox profile as Firefox makes it, its logins encrypted by NSS.
static bool makeFirefoxProfile(const QString &dir, const char *primaryPassword)
{
    QDir().mkpath(dir);
    if (NSS_InitReadWrite(QByteArray("sql:" + QFile::encodeName(dir)).constData()) != SECSuccess)
        return false;
    PK11SlotInfo *slot = PK11_GetInternalKeySlot();
    bool ok = slot && PK11_InitPin(slot, nullptr, primaryPassword) == SECSuccess
            && PK11_CheckUserPassword(slot, primaryPassword) == SECSuccess;
    const auto encrypt = [&ok](const char *text) {
        QByteArray plain(text);
        SECItem keyId { siBuffer, nullptr, 0 }, out { siBuffer, nullptr, 0 };
        SECItem in { siBuffer, reinterpret_cast<unsigned char *>(plain.data()), static_cast<unsigned int>(plain.size()) };
        ok = ok && PK11SDR_Encrypt(&keyId, &in, &out, nullptr) == SECSuccess;
        const QByteArray der(reinterpret_cast<const char *>(out.data), int(out.len));
        SECITEM_FreeItem(&out, PR_FALSE);
        return QString::fromLatin1(der.toBase64());
    };
    const QJsonArray logins {
        QJsonObject { { s("hostname"), s("https://fox.example") }, { s("httpRealm"), QJsonValue::Null }, { s("encryptedUsername"), encrypt("vixen") },
                      { s("encryptedPassword"), encrypt("dén-1") }, { s("timeCreated"), 1700000000000.0 } },
        QJsonObject { { s("hostname"), s("https://router.example") }, { s("httpRealm"), s("Router") }, { s("encryptedUsername"), encrypt("admin") },
                      { s("encryptedPassword"), encrypt("not-a-form") }, { s("timeCreated"), 1700000000000.0 } },
        QJsonObject { { s("hostname"), s("https://broken.example") }, { s("httpRealm"), QJsonValue::Null }, { s("encryptedUsername"), s("AAAA") },
                      { s("encryptedPassword"), s("AAAA") }, { s("timeCreated"), 1700000000000.0 } },
    };
    writeFile(dir + s("/logins.json"), QJsonDocument(QJsonObject { { s("logins"), logins } }).toJson());
    if (slot)
        PK11_FreeSlot(slot);
    return NSS_Shutdown() == SECSuccess && ok;
}

// Chrome's Login Data, with the columns that are read.
static void makeLoginData(const QString &file, const QList<QVariantList> &rows)
{
    QDir().mkpath(QFileInfo(file).path());
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(s("QSQLITE"), s("make"));
        db.setDatabaseName(file);
        db.open();
        QSqlQuery q(db);
        q.exec(s("CREATE TABLE logins (origin_url TEXT, username_value TEXT, password_value BLOB, date_created INTEGER, blacklisted_by_user INTEGER, scheme INTEGER)"));
        for (const QVariantList &row : rows) {
            q.prepare(s("INSERT INTO logins VALUES (?, ?, ?, ?, ?, ?)"));
            for (const QVariant &v : row)
                q.addBindValue(v);
            q.exec();
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(s("make"));
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    // Hermod's helper mode, which readFirefox starts.
    if (argc == 3 && qstrcmp(argv[1], FirefoxLogins::argument) == 0)
        return FirefoxLogins::run(QString::fromLocal8Bit(argv[2]));
    // A made-up profile to try importing by hand.
    if (argc == 4 && qstrcmp(argv[1], "--make-firefox") == 0)
        return makeFirefoxProfile(QString::fromLocal8Bit(argv[2]), argv[3]) ? 0 : 1;

    QTemporaryDir dir;

    // ---- sites
    check(Logins::originOf(s("https://Example.com/login?next=/")) == s("https://example.com")
                  && Logins::originOf(s("https://example.com:443/")) == s("https://example.com")
                  && Logins::originOf(s("http://127.0.0.1:8080/x")) == s("http://127.0.0.1:8080"), "a page's site");
    check(Logins::originOf(s("android://abc@com.app/")).isEmpty() && Logins::originOf(s("file:///etc/passwd")).isEmpty()
                  && Logins::originOf(s("about:blank")).isEmpty() && Logins::originOf(QString()).isEmpty(), "and what has none");

    // ---- encryption
    const QByteArray key(32, 'k');
    const QByteArray sealed = LoginSeal::seal("hunter2", key, s("https://a.example"));
    bool ok = false;
    check(LoginSeal::unseal(sealed, key, s("https://a.example"), &ok) == "hunter2" && ok, "encrypted and read again");
    check(!sealed.contains("hunter2") && LoginSeal::seal("hunter2", key, s("https://a.example")) != sealed, "never the same twice");
    check(LoginSeal::unseal(sealed, QByteArray(32, 'x'), s("https://a.example"), &ok).isEmpty() && !ok, "not with another key");
    check(LoginSeal::unseal(sealed, key, s("https://b.example"), &ok).isEmpty() && !ok, "nor as another site's");
    QByteArray changed = sealed;
    changed[16] = char(changed[16] ^ 1);
    check(LoginSeal::unseal(changed, key, s("https://a.example"), &ok).isEmpty() && !ok, "nor changed");
    check(LoginSeal::unseal("h1", key, s("https://a.example"), &ok).isEmpty() && !ok && LoginSeal::seal("x", "short", s("a")).isEmpty(),
          "nor cut short, nor with a bad key");

    // ---- saving
    int asked = 0, created = 0;
    QByteArray secret;
    bool keyring = false;
    const auto source = [&](bool create, QString *error) {
        ++asked;
        if (!keyring) {
            *error = s("There's no keyring (Secret Service) on this desktop.");
            return QByteArray();
        }
        if (secret.isEmpty() && create) {
            secret = "made-up secret";
            ++created;
        }
        return secret;
    };
    const QString file = dir.path() + s("/data/passwords.sqlite");
    {
        Passwords p(file, source);
        check(p.offer(s("https://shop.example/login"), s("anna"), s("pw1")).value(s("action")) == s("save"), "a new login is offered to be saved");
        check(asked == 0, "without opening the keyring");
        check(p.save(s("https://shop.example/login"), s("anna"), s("pw1")) == 0 && p.count() == 0 && p.problem().contains(s("no keyring")),
              "no keyring: nothing is saved, and why", p.problem());
        keyring = true;
        const int anna = p.save(s("https://shop.example/login"), s("anna"), s("pw1"));
        check(anna > 0 && p.count() == 1 && p.problem().isEmpty() && created == 1, "with one, it is");
        check(p.password(anna) == s("pw1"), "and can be read");
        check(p.offer(s("https://shop.example/"), s("anna"), s("pw1")).value(s("action")).toString().isEmpty(), "the same again: nothing to ask");
        const QVariantMap update = p.offer(s("https://shop.example/"), s("anna"), s("pw2"));
        check(update.value(s("action")) == s("update") && update.value(s("id")).toInt() == anna, "a changed password: update?");
        check(p.save(s("https://shop.example/"), s("anna"), s("pw2")) == anna && p.count() == 1 && p.password(anna) == s("pw2"), "updated, not added");
        check(p.offer(s("file:///x"), s("a"), s("b")).value(s("action")).toString().isEmpty()
                      && p.offer(s("https://shop.example/"), s("anna"), QString()).value(s("action")).toString().isEmpty(), "nothing for files or no password");

        // Pages to change a password don't say whose it is.
        const QVariantMap nameless = p.offer(s("https://shop.example/account"), QString(), s("pw9"));
        check(nameless.value(s("action")) == s("update") && nameless.value(s("id")).toInt() == anna
                      && nameless.value(s("username")) == s("anna"), "a new password without a name: the only login there");
        check(p.offer(s("https://shop.example/account"), QString(), s("pw2")).value(s("action")).toString().isEmpty(), "unless it has it already");
        const int extra = p.save(s("https://shop.example/"), s("zoe"), s("pw10"));
        check(p.offer(s("https://shop.example/account"), QString(), s("pw9")).value(s("action")) == s("save"), "with two there, no guessing whose");
        check(p.offer(s("https://shop.example/account"), QString(), s("pw10")).value(s("action")).toString().isEmpty(), "one of them has it: nothing to ask");
        p.remove(extra);

        // Which logins a page gets.
        const int other = p.save(s("https://login.shop.example/"), s("ben"), s("pw3"));
        p.save(s("http://shop.example/"), s("plain"), s("pw4"));
        p.save(s("https://shop.example.evil.test/"), s("mallory"), s("pw5"));
        const auto names = [&p](const char *url) {
            QStringList out;
            for (const QVariant &v : p.loginsFor(s(url)))
                out << v.toMap().value(s("username")).toString() + (v.toMap().value(s("exact")).toBool() ? s("!") : QString());
            return out.join(QLatin1Char(' '));
        };
        check(names("https://shop.example/x").startsWith(s("anna!")) && names("https://shop.example/x").contains(s("ben"))
                      && !names("https://shop.example/x").contains(s("mallory")), "its own first, then its site's, never another site's",
              names("https://shop.example/x"));
        check(names("http://shop.example/") == s("plain!"), "a page without https gets none saved with it", names("http://shop.example/"));
        check(names("https://elsewhere.example/").isEmpty(), "another site: none");

        // Changing and removing.
        check(p.edit(other, s("benjamin"), QString()) && p.password(other) == s("pw3"), "a new username keeps the password");
        check(p.edit(other, s("benjamin"), s("pw6")) && p.password(other) == s("pw6"), "a new password");
        const int second = p.save(s("https://shop.example/"), s("carl"), s("pw7"));
        check(!p.edit(second, s("anna"), QString()), "not the username of another login there");
        p.remove(second);
        check(p.password(second).isEmpty() && p.count() == 4, "removed");

        p.neverFor(s("https://bank.example/login"));
        check(p.isNever(s("https://bank.example/other")) && p.neverSites() == QStringList { s("https://bank.example") }
                      && p.offer(s("https://bank.example/login"), s("a"), s("b")).value(s("action")).toString().isEmpty(), "never for a site");
        p.allowAgain(s("https://bank.example"));
        check(!p.isNever(s("https://bank.example/")) && p.neverSites().isEmpty(), "and asked again");
    }

    // ---- passwords Hermod made up
    {
        const QString other = dir.path() + s("/data/suggested.sqlite");
        {
            keyring = false;
            Passwords p(other, source);
            check(p.keepSuggestion(s("https://new.example/join"), QString(), s("made-1")) == 0 && p.suggestions().isEmpty() && p.problem().contains(s("no keyring")),
                  "no keyring: a suggestion isn't kept, and why", p.problem());
            keyring = true;
            asked = 0;
            check(!p.offer(s("https://new.example/join"), s("anna"), s("typed")).value(s("suggested")).toBool() && asked == 0, "without any, the keyring isn't asked");
            check(p.keepSuggestion(s("file:///x"), QString(), s("made-1")) == 0 && p.keepSuggestion(s("https://new.example/"), QString(), QString()) == 0,
                  "none for a file, or without a password");
            check(p.keepSuggestion(s("https://new.example/join"), s("anna"), s("made-1")) > 0 && p.count() == 0, "kept, but not a login yet");
        }
        QFile raw(other);
        check(raw.open(QIODevice::ReadOnly) && !raw.readAll().contains("made-1"), "encrypted");
        Passwords p(other, source);
        const QVariantMap kept = p.suggestions().value(0).toMap();
        const int id = kept.value(s("id")).toInt();
        check(p.suggestions().size() == 1 && kept.value(s("username")) == s("anna") && kept.value(s("site")) == s("new.example")
                      && !kept.value(s("replaces")).toBool() && p.suggestion(id) == s("made-1"), "still there after a restart", show(kept));
        check(p.suggestions(s("https://login.new.example/")).size() == 1 && p.suggestions(s("http://new.example/")).isEmpty()
                      && p.suggestions(s("https://other.example/")).isEmpty() && p.suggestions(s("about:blank")).isEmpty(), "for its own site only");
        QVariantMap o = p.offer(s("https://login.new.example/"), s("anna@new.example"), s("made-1"));
        check(o.value(s("action")) == s("save") && o.value(s("suggested")).toBool(), "sent from another part of the site: recognised", show(o));
        check(!p.offer(s("https://new.example/"), s("anna"), s("typed")).value(s("suggested")).toBool()
                      && !p.offer(s("https://other.example/"), s("anna"), s("made-1")).value(s("suggested")).toBool(), "another password or site: not");
        const int login = p.save(s("https://new.example/"), s("anna@new.example"), s("made-1"));
        check(login > 0 && p.suggestions().isEmpty() && p.password(login) == s("made-1"), "once it's a login, it's off the list");

        // Changing a password: the old one stays until that's certain.
        p.keepSuggestion(s("https://new.example/password"), QString(), s("made-2"));
        o = p.offer(s("https://new.example/password"), QString(), s("made-2"));
        check(o.value(s("action")) == s("update") && o.value(s("suggested")).toBool() && p.password(login) == s("made-1"), "a new password for a saved login", show(o));
        check(p.suggestions().value(0).toMap().value(s("username")) == s("anna@new.example"), "kept for the only login there");
        const int named = p.keepSuggestion(s("https://new.example/password"), s("anna@new.example"), s("made-3"));
        const QVariantMap first = p.suggestions().value(0).toMap();
        check(p.suggestions().size() == 2 && first.value(s("id")).toInt() == named && first.value(s("replaces")).toBool(), "the newest first, and whether it replaces one");
        check(p.saveSuggestion(named) == login && p.password(login) == s("made-3") && p.suggestions().size() == 1 && p.count() == 1, "saved from the list");
        check(p.saveSuggestion(9999) == 0, "not one that isn't there");
        p.dropSuggestion(p.suggestions().value(0).toMap().value(s("id")).toInt());
        check(p.suggestions().isEmpty() && p.count() == 1, "taken off the list");
        p.save(s("https://new.example/"), s("ben"), s("typed"));
        p.dropSuggestion(p.keepSuggestion(s("https://new.example/password"), QString(), s("made-4")));
        p.keepSuggestion(s("https://new.example/password"), QString(), s("made-5"));
        check(p.suggestions().size() == 1 && p.suggestions().value(0).toMap().value(s("username")).toString().isEmpty(), "with two there, for nobody");
        check(p.makeUp({ { s("max"), 12 }, { s("rules"), s("maxlength: 30") } }).value(0).size() == 12
                      && p.makeUp({ { s("max"), 30 }, { s("rules"), s("maxlength: 12") } }).value(0).size() == 12
                      && p.makeUp({ { s("max"), -1 }, { s("min"), -1 } }).value(0).size() == 20, "the stricter of the fields and the rules");
    }
    QFile raw(file);
    check(raw.open(QIODevice::ReadOnly) && !raw.readAll().contains("pw2"), "no password in the file as it is");
    check((QFileInfo(file).permissions() & (QFileDevice::ReadGroup | QFileDevice::ReadOther)) == 0, "which only the user can read");
    {
        Passwords p(file, source);
        const int id = p.loginsFor(s("https://shop.example/")).value(0).toMap().value(s("id")).toInt();
        check(p.count() == 4 && p.password(id) == s("pw2"), "all there at the next start", p.password(id));
        secret = "another secret";
        Passwords q(file, source);
        check(q.password(id).isEmpty() && q.problem().contains(s("can't be decrypted")), "another key in the keyring: says so", q.problem());
        secret = "made-up secret";
    }

    // ---- password files
    const auto rows = Logins::parseCsv(s("a,\"b,\"\"c\"\"\r\nd\",e\r\n\r\n,x,\n"));
    check(rows.size() == 2 && rows.at(0) == QStringList { s("a"), s("b,\"c\"\r\nd"), s("e") } && rows.at(1) == QStringList { QString(), s("x"), QString() },
          "quotes, commas and line breaks in a field");
    writeFile(dir.path() + s("/bitwarden.csv"), "folder,favorite,type,name,notes,fields,reprompt,login_uri,login_username,login_password,login_totp\n"
                                                ",,login,Forum,,,0,https://forum.example/,dora,\"p,w\"\"8\",\n"
                                                ",,note,Wifi,secret,,0,,,,\n");
    const Logins::Found bitwarden = Logins::readCsv(dir.path() + s("/bitwarden.csv"));
    check(bitwarden.error.isEmpty() && bitwarden.logins.size() == 1 && bitwarden.logins.at(0).password == s("p,w\"8")
                  && bitwarden.logins.at(0).origin == s("https://forum.example") && !bitwarden.note.isEmpty(), "Bitwarden's, without its notes");
    writeFile(dir.path() + s("/wrong.csv"), "a,b\n1,2\n");
    check(!Logins::readCsv(dir.path() + s("/wrong.csv")).error.isEmpty() && !Logins::readCsv(dir.path() + s("/none.csv")).error.isEmpty(),
          "another file, or none: an error");
    {
        Passwords p(dir.path() + s("/csv.sqlite"), source);
        const QVariantMap first = p.merge(bitwarden);
        check(first.value(s("added")).toInt() == 1 && p.merge(bitwarden).value(s("same")).toInt() == 1 && p.count() == 1, "added once", show(first));
        Logins::Found newer = bitwarden;
        newer.logins[0].password = s("different");
        const int id = p.loginsFor(s("https://forum.example/")).value(0).toMap().value(s("id")).toInt();
        check(p.merge(newer).value(s("kept")).toInt() == 1 && p.password(id) == s("p,w\"8"), "a password saved here is kept");
        p.save(s("https://uni.example/"), s("élodie"), s(" spaces ünïcode "));
        const QString exported = dir.path() + s("/export.csv");
        const QVariantMap result = p.exportFile(QUrl::fromLocalFile(exported).toString());
        const Logins::Found again = Logins::readCsv(exported);
        check(result.value(s("count")).toInt() == 2 && again.logins.size() == 2 && again.logins.at(0).password == s("p,w\"8")
                      && again.logins.at(1).username == s("élodie") && again.logins.at(1).password == s(" spaces ünïcode "), "exported, and read back the same", show(result));
        check((QFileInfo(exported).permissions() & (QFileDevice::ReadGroup | QFileDevice::ReadOther)) == 0, "a file only the user can read");
    }

    // ---- Chrome
    const QString chrome = dir.path() + s("/chrome/Default");
    const qint64 chromeTime = (1700000000000LL + 11644473600000LL) * 1000;
    const QByteArray chromeSecret = "made-up chrome secret";
    makeLoginData(chrome + s("/Login Data"),
                  { { s("https://mail.example/login"), s("eve"), SafeStorage::encrypt("v11 pass", chromeSecret), chromeTime, 0, 0 },
                    { s("https://old.example/"), s("fay"), SafeStorage::encrypt("v10 pass", {}), chromeTime, 0, 0 },
                    { s("https://never.example/"), QString(), QByteArray(), chromeTime, 1, 0 },
                    { s("https://realm.example/"), s("gil"), SafeStorage::encrypt("basic", {}), chromeTime, 0, 1 },
                    { s("android://hash@com.app/"), s("hal"), SafeStorage::encrypt("app", {}), chromeTime, 0, 0 } });
    makeLoginData(chrome + s("/Login Data For Account"),
                  { { s("https://account.example/"), s("ida"), SafeStorage::encrypt("in the account", chromeSecret), chromeTime, 0, 0 } });
    int chromeAsked = 0;
    const Logins::Found fromChrome = Logins::readChromium(chrome, [&](QString *) { ++chromeAsked; return QList<QByteArray> { "wrong", chromeSecret }; });
    QStringList got;
    for (const Logins::Login &l : fromChrome.logins)
        got << l.origin + s(" ") + l.username + s(" ") + l.password;
    check(got == QStringList { s("https://mail.example eve v11 pass"), s("https://old.example fay v10 pass"), s("https://account.example ida in the account") }
                  && chromeAsked == 1, "Chrome's logins, its account's too; the keyring asked once", got.join(s(" | ")) + fromChrome.error);
    check(fromChrome.never == QStringList { s("https://never.example") } && fromChrome.logins.value(0).created == 1700000000000LL, "its never list, and when they were saved");
    const Logins::Found locked = Logins::readChromium(chrome, [](QString *error) { *error = s("the keyring stayed locked"); return QList<QByteArray>(); });
    check(locked.logins.size() == 1 && locked.note.contains(s("2 passwords")), "keyring locked: only what's readable, and says so", locked.note + locked.error);
    check(!Logins::readChromium(dir.path(), {}).error.isEmpty(), "no Login Data: an error");

    // ---- Firefox, through the helper process (this program again)
    const QString fox = dir.path() + s("/fox"), lockedFox = dir.path() + s("/fox2");
    check(makeFirefoxProfile(fox, "") && makeFirefoxProfile(lockedFox, "open sesame"), "made-up Firefox profiles");
    const Logins::Found fromFox = Logins::readFirefox(fox, QString(), app.applicationFilePath());
    check(fromFox.error.isEmpty() && fromFox.logins.size() == 1 && fromFox.logins.at(0).origin == s("https://fox.example")
                  && fromFox.logins.at(0).username == s("vixen") && fromFox.logins.at(0).password == s("dén-1")
                  && fromFox.logins.at(0).created == 1700000000000LL && fromFox.note.startsWith(s("1 ")), "Firefox's logins", fromFox.error + fromFox.note);
    const Logins::Found noPassword = Logins::readFirefox(lockedFox, QString(), app.applicationFilePath());
    const Logins::Found wrongPassword = Logins::readFirefox(lockedFox, s("nope"), app.applicationFilePath());
    check(noPassword.needsPassword && wrongPassword.needsPassword && noPassword.logins.isEmpty() && noPassword.error != wrongPassword.error,
          "a Primary Password: asked for, and a wrong one refused", noPassword.error + s(" | ") + wrongPassword.error);
    check(Logins::readFirefox(lockedFox, s("open sesame"), app.applicationFilePath()).logins.size() == 1, "the right one opens them");
    check(!Logins::readFirefox(dir.path(), QString(), app.applicationFilePath()).error.isEmpty()
                  && !Logins::readFirefox(fox, QString(), s("/nonexistent")).error.isEmpty(), "no profile, or no helper: an error");

    // ---- the whole way, in the background
    {
        Passwords p(dir.path() + s("/async.sqlite"), source);
        QVariantMap result;
        QEventLoop loop;
        QObject::connect(&p, &Passwords::importFinished, &loop, [&](const QVariantMap &r) { result = r; loop.quit(); });
        QTimer::singleShot(20000, &loop, &QEventLoop::quit);
        p.startImportFile(dir.path() + s("/export.csv"));
        const bool busy = p.busy();
        loop.exec();
        check(busy && !p.busy() && result.value(s("added")).toInt() == 2 && result.value(s("name")) == s("export.csv"), "imported in the background", show(result));
    }

    // ---- what another computer's change put aside
    {
        const QString file = dir.path() + s("/aside.sqlite");
        Passwords p(file, source);
        const int id = p.save(s("https://a.example/"), s("anna"), s("new"));
        QSqlDatabase db = QSqlDatabase::addDatabase(s("QSQLITE"), s("aside"));
        db.setDatabaseName(file);
        db.open();
        const auto put = [&](const char *site, const char *password, qint64 time, int gone) {
            QSqlQuery q(db);
            q.prepare(s("INSERT INTO replaced (origin, username, password, time, gone) VALUES (?, 'anna', ?, ?, ?)"));
            for (const QVariant &v : { QVariant(s(site)), QVariant(LoginSeal::seal(password, LoginSeal::keyFrom(source(false, nullptr)), s(site))), QVariant(time), QVariant(gone) })
                q.addBindValue(v);
            q.exec();
        };
        const qint64 today = QDateTime::currentMSecsSinceEpoch();
        put("https://a.example", "old", today - 1000, 0);
        put("https://b.example", "deleted", today - 2000, 1);
        put("https://c.example", "ancient", today - 31 * 24 * 3600 * 1000LL, 1);
        int edits = 0;
        QObject::connect(&p, &Passwords::edited, &p, [&edits] { ++edits; });
        const QVariantList list = p.replaced();
        check(list.size() == 2 && !list.at(0).toMap().value(s("gone")).toBool() && list.at(1).toMap().value(s("gone")).toBool()
                      && p.replacedPassword(list.at(0).toMap().value(s("id")).toInt()) == s("old"), "put aside for a month", show({ { s("list"), list } }));
        check(p.bringBack(list.at(0).toMap().value(s("id")).toInt()) && p.password(id) == s("old") && p.replaced().size() == 2
                      && p.replacedPassword(p.replaced().at(0).toMap().value(s("id")).toInt()) == s("new"), "brought back, the other one put aside instead");
        check(p.bringBack(list.at(1).toMap().value(s("id")).toInt()) && p.count() == 2 && p.replaced().size() == 1 && edits == 2, "a deleted one too");
        check(!p.bringBack(12345), "not one that isn't there");
        p.dropReplaced(p.replaced().at(0).toMap().value(s("id")).toInt());
        check(p.replaced().isEmpty(), "and off the list");
        {
            Passwords again(dir.path() + s("/aside.sqlite"), source);
            QSqlQuery q(db);
            check(q.exec(s("SELECT COUNT(*) FROM replaced")) && q.next() && q.value(0).toInt() == 0, "after a month they're gone for good");
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(s("aside"));

    // ---- which ones should be changed
    {
        const auto weak = [](const char *password, const char *name = "", const char *site = "") { return PasswordRules::weakness(s(password), s(name), s(site)); };
        for (const char *easy : { "abc", "hunter2", "12345678", "20061987", "aaaaaaaaaa", "abcabcabc", "qwertyuiop", "abcdefgh1", "1qwertyuiop1", "Passw0rd!", "P@ssword123", "Summer2024!", "iloveyou22" })
            check(!weak(easy).isEmpty(), easy);
        check(weak("anna.smith1", "anna.smith@mail.example") == s("Made of the username") && weak("Amazon2024", "", "amazon.de") == s("Made of the site's name")
                      && weak("hgkdlwmb") == s("Short for only letters"), "names, and only letters");
        for (const char *fine : { "correct horse battery staple", "xK9#mq2Lw!vT", "Tr4mpolin-Kaffee-7", "kdjwhgpqmzlt", "8f3a-91bc-77de", "péché mignon 42", "anna-likes-old-bridges" })
            check(weak(fine, "anna", "shop.example").isEmpty(), fine, weak(fine, "anna", "shop.example"));
        // The example everybody knows: "password" starts with 5BAA6.
        const QByteArray name = PasswordRules::leakName(s("password"));
        check(name == "5BAA61E4C9B93F3F0682250B6CF8331B7EE68FD8", "its fingerprint", QString::fromLatin1(name));
        const QByteArray answer = "003D68EB55068C33ACE09247EE4C639306B:3\r\n1E4C9B93F3F0682250B6CF8331B7EE68FD8:52256179\r\n01330C689E5D64F660D6947A93AD634EF8F:0\r\n";
        check(PasswordRules::leaksIn(answer, name) == 52256179 && PasswordRules::leaksIn(answer, PasswordRules::leakName(s("other"))) == 0, "found in an answer");
        check(PasswordRules::leaksIn("<html>Sign in</html>", name) == -1 && PasswordRules::leaksIn("", name) == -1
                      && PasswordRules::leaksIn("1E4C9B93F3F0682250B6CF8331B7EE68FD8:0", name) == 0, "and what's no answer");
    }
    {
        QTcpServer server;
        server.listen(QHostAddress::LocalHost);
        QStringList asked;
        QByteArray requests;
        bool broken = false;
        QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
            QTcpSocket *c = server.nextPendingConnection();
            QObject::connect(c, &QTcpSocket::readyRead, c, [&, c] {
                const QByteArray request = c->readAll();
                requests += request;
                asked.append(QString::fromLatin1(request.split(' ').value(1)));
                QByteArray body = "0018A45C4D1DEF81644B54AB7F969B88D65:10\r\n";
                for (const char *leaked : { "letmein now please", "used twice and leaked" }) {
                    const QByteArray name = PasswordRules::leakName(s(leaked));
                    if (asked.last().endsWith(QString::fromLatin1(name.left(5))))
                        body += name.mid(5) + ":77\r\n";
                }
                if (broken)
                    body = "<html>Wi-Fi</html>";
                c->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                c->disconnectFromHost();
            });
        });
        qputenv("HERMOD_LEAK_SERVER", s("http://127.0.0.1:%1/range/").arg(server.serverPort()).toUtf8());
        Passwords p(dir.path() + s("/check.sqlite"), source);
        PasswordCheck c(&p);
        const auto run = [&](bool leaks) {
            asked.clear();
            QEventLoop loop;
            QObject::connect(&c, &PasswordCheck::changed, &loop, [&] { if (!c.busy()) loop.quit(); });
            QTimer::singleShot(20000, &loop, &QEventLoop::quit);
            c.start(leaks);
            if (c.busy())
                loop.exec();
        };
        const auto found = [&] {
            QStringList out;
            for (const QVariant &v : c.findings()) {
                const QVariantMap m = v.toMap();
                out.append(m.value(s("site")).toString() + (m.value(s("leaked")).toInt() ? s(" leaked") : QString())
                           + (m.value(s("shared")).toStringList().isEmpty() ? QString() : s(" with ") + m.value(s("shared")).toStringList().join(QLatin1Char('+')))
                           + (m.value(s("weak")).toString().isEmpty() ? QString() : s(" weak")));
            }
            return out.join(s(", "));
        };
        run(true);
        check(c.time() > 0 && c.findings().isEmpty() && asked.isEmpty(), "nothing saved, nobody asked");
        p.save(s("https://fine.example/"), s("anna"), s("xK9#mq2Lw!vT"));
        const int leaked = p.save(s("https://leaked.example/"), s("anna"), s("letmein now please"));
        p.save(s("https://one.example/"), s("anna"), s("used twice and leaked"));
        const int two = p.save(s("https://two.example/"), s("anna"), s("used twice and leaked"));
        p.save(s("https://www.same.example/"), s("anna"), s("the same site, really"));
        p.save(s("https://login.same.example/"), s("anna"), s("the same site, really"));
        p.save(s("http://127.0.0.1:8080/"), s("anna"), s("12345678"));
        run(true);
        check(found() == s("one.example leaked with two.example, two.example leaked with one.example, leaked.example leaked, 127.0.0.1 weak"), "leaked, shared and weak", found());
        bool short5 = true;
        for (const QString &path : std::as_const(asked))
            short5 = short5 && QRegularExpression(s("\\A/range/[0-9A-F]{5}\\z")).match(path).hasMatch();
        check(asked.size() == 5 && short5 && c.done() == 5 && c.total() == 5, "five letters of each password, once", asked.join(QLatin1Char(' ')));
        check(requests.toLower().contains("add-padding: true") && !requests.contains("anna") && !requests.contains("example") && !requests.toLower().contains("cookie"), "and nothing else");
        // It's off the list once it's changed, also the others that shared it.
        p.markUsed(leaked);
        p.save(s("https://leaked.example/"), s("anna"), s("xK9#mq2Lw!vT-2"));
        p.edit(two, s("anna@two.example"), QString());
        check(found() == s("one.example leaked with two.example, two.example leaked with one.example, 127.0.0.1 weak"), "changed, and off the list", found());
        p.remove(two);
        check(found() == s("one.example leaked, 127.0.0.1 weak"), "not shared any more", found());
        run(false);
        check(asked.isEmpty() && found() == s("127.0.0.1 weak") && c.problem().isEmpty(), "without asking for leaks", found());
        broken = true;
        run(true);
        check(!c.busy() && c.done() == 0 && !c.problem().isEmpty() && found() == s("127.0.0.1 weak"), "a service that answers nonsense", c.problem());
        server.close();
        run(true);
        check(!c.busy() && c.done() == 0 && c.problem().contains(s("can't be reached")) && found() == s("127.0.0.1 weak"), "and none at all", c.problem());
        // Stopped: late answers don't count.
        c.start(true);
        c.stop();
        check(!c.busy() && c.problem().startsWith(s("You stopped")), "stopped");
        c.clear();
        check(c.findings().isEmpty() && c.time() == 0, "forgotten");
        Passwords locked(dir.path() + s("/check.sqlite"), [](bool, QString *error) { *error = s("The keyring stayed locked."); return QByteArray(); });
        PasswordCheck l(&locked);
        l.start(true);
        check(!l.busy() && l.time() == 0 && l.problem().contains(s("stayed locked")), "a locked keyring", l.problem());
    }

    QTextStream(stdout) << (failures ? "FAILED: " : "all passed") << (failures ? QString::number(failures) : QString()) << Qt::endl;
    return failures ? 1 : 0;
}
