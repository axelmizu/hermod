// Checks the importer on small made-up profiles of each browser kind, laid out
// in a temporary home folder as the browsers lay them out.

#include "../src/importer.h"
#include "../src/safestorage.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>

#include <cstdio>

static int failures = 0;

static void check(bool ok, const char *what, const QString &got = QString())
{
    if (!ok) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s %s\n", what, qPrintable(got));
    }
}

static QString s(const char *text) { return QString::fromUtf8(text); }

static void writeFile(const QString &path, const QByteArray &content)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        check(false, "create", path);
    f.write(content);
}

// Runs SQL statements on a new database file.
static void makeDb(const QString &path, const QStringList &statements)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(s("QSQLITE"), s("fixture"));
        db.setDatabaseName(path);
        db.open();
        QSqlQuery q(db);
        for (const QString &sql : statements)
            if (!q.exec(sql))
                check(false, "fixture SQL", sql + s(": ") + q.lastError().text());
        db.close();
    }
    QSqlDatabase::removeDatabase(s("fixture"));
}

static QStringList urls(const QList<Import::Bookmark> &list)
{
    QStringList out;
    for (const auto &b : list)
        out << b.url;
    return out;
}

// Each bookmark's folders: "Menu/Folder" ("" at the top).
static QStringList paths(const QList<Import::Bookmark> &list)
{
    QStringList out;
    for (const Import::Bookmark &b : list)
        out << b.folders.join(QLatin1Char('/'));
    return out;
}

static QString describe(const QList<Import::Source> &sources)
{
    QStringList out;
    for (const auto &x : sources)
        out << x.browser + s("/") + x.profile + s("/") + x.kind;
    return out.join(s(", "));
}

int main(int argc, char **argv)
{
    // No desktop keyring is ever asked: the test passes made-up secrets.
    qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nonexistent/hermod-import-test");
    QCoreApplication app(argc, argv);
    QTemporaryDir tmp;
    const QString home = tmp.path() + s("/home");
    const auto h = [&](const char *rel) { return home + QLatin1Char('/') + QString::fromUtf8(rel); };

    // ---- Firefox, in the newer ~/.config/mozilla place, with ~/.mozilla linked to it
    const QString ff = h(".config/mozilla/firefox");
    writeFile(ff + s("/profiles.ini"),
              "[General]\nStartWithLastProfile=1\n\n[Profile1]\nName=empty\nIsRelative=1\nPath=x.empty\n\n"
              "[Profile0]\nName=default-release\nIsRelative=1\nPath=abc.default-release\nDefault=1\n");
    makeDb(ff + s("/abc.default-release/places.sqlite"), {
        s("CREATE TABLE moz_places (id INTEGER PRIMARY KEY, url TEXT, title TEXT, visit_count INTEGER, last_visit_date INTEGER, hidden INTEGER)"),
        s("CREATE TABLE moz_bookmarks (id INTEGER PRIMARY KEY, type INTEGER, fk INTEGER, parent INTEGER, position INTEGER, title TEXT, guid TEXT)"),
        s("INSERT INTO moz_places VALUES (1, 'https://a.example/', 'A page', 3, 1700000000000000, 0)"),
        s("INSERT INTO moz_places VALUES (2, 'https://b.example/', 'B page', 1, 1700000100000000, 0)"),
        s("INSERT INTO moz_places VALUES (3, 'https://c.example/', 'C page', 0, NULL, 0)"),
        s("INSERT INTO moz_places VALUES (4, 'https://d.example/', 'D page', 0, NULL, 0)"),
        s("INSERT INTO moz_places VALUES (5, 'https://e.example/', 'E page', 0, NULL, 0)"),
        s("INSERT INTO moz_places VALUES (6, 'javascript:alert(1)', 'Bookmarklet', 0, NULL, 0)"),
        s("INSERT INTO moz_places VALUES (7, 'https://hidden.example/', 'Hidden', 5, 1700000200000000, 1)"),
        s("INSERT INTO moz_bookmarks VALUES (1, 2, NULL, 0, 0, '', 'root________')"),
        s("INSERT INTO moz_bookmarks VALUES (2, 2, NULL, 1, 0, 'menu', 'menu________')"),
        s("INSERT INTO moz_bookmarks VALUES (3, 2, NULL, 1, 1, 'toolbar', 'toolbar_____')"),
        s("INSERT INTO moz_bookmarks VALUES (4, 2, NULL, 1, 2, 'tags', 'tags________')"),
        s("INSERT INTO moz_bookmarks VALUES (5, 2, NULL, 1, 3, 'unfiled', 'unfiled_____')"),
        s("INSERT INTO moz_bookmarks VALUES (6, 2, NULL, 1, 4, 'mobile', 'mobile______')"),
        s("INSERT INTO moz_bookmarks VALUES (10, 2, NULL, 2, 0, 'A folder', 'folder000001')"),
        s("INSERT INTO moz_bookmarks VALUES (11, 1, 1, 10, 0, 'A bookmark', 'bm0000000001')"),
        s("INSERT INTO moz_bookmarks VALUES (12, 1, 2, 2, 1, 'B bookmark', 'bm0000000002')"),
        s("INSERT INTO moz_bookmarks VALUES (13, 1, 4, 3, 1, 'D bookmark', 'bm0000000004')"),
        s("INSERT INTO moz_bookmarks VALUES (14, 1, 3, 3, 0, 'C bookmark', 'bm0000000003')"),
        s("INSERT INTO moz_bookmarks VALUES (15, 1, 5, 5, 0, 'E bookmark', 'bm0000000005')"),
        s("INSERT INTO moz_bookmarks VALUES (16, 1, 6, 5, 1, 'Bookmarklet', 'bm0000000006')"),
        // A tag: a folder under tags with a bookmark row of its own.
        s("INSERT INTO moz_bookmarks VALUES (20, 2, NULL, 4, 0, 'news', 'tag000000001')"),
        s("INSERT INTO moz_bookmarks VALUES (21, 1, 7, 20, 0, NULL, 'tag000000002')"),
    });
    QDir().mkpath(h(""));
    QFile::link(ff, h(".mozilla-firefox-link"));
    QDir().mkpath(h(".mozilla"));
    QFile::link(ff, h(".mozilla/firefox"));

    // ---- Brave, two profiles; Opera with its profile in the folder itself
    const QString brave = h(".config/BraveSoftware/Brave-Browser");
    writeFile(brave + s("/Local State"),
              R"({"profile":{"info_cache":{"Default":{"name":"Person 1"},"Profile 1":{"name":"Work"}}}})");
    writeFile(brave + s("/Default/Bookmarks"), R"({"roots":{
        "bookmark_bar":{"type":"folder","children":[
            {"type":"url","name":"X site","url":"https://x.example/"},
            {"type":"folder","name":"F","children":[{"type":"url","name":"Y site","url":"https://y.example/"}]}]},
        "other":{"type":"folder","children":[{"type":"url","name":"","url":"https://z.example/"},
                                            {"type":"url","name":"X again","url":"https://x.example/"}]},
        "synced":{"type":"folder","children":[]}},"version":1})");
    // Chrome time: microseconds since 1601.
    makeDb(brave + s("/Default/History"), {
        s("CREATE TABLE urls (id INTEGER PRIMARY KEY, url TEXT, title TEXT, visit_count INTEGER, typed_count INTEGER, last_visit_time INTEGER, hidden INTEGER)"),
        s("INSERT INTO urls VALUES (1, 'https://x.example/', 'X site', 7, 0, 13344473600000000, 0)"),
        s("INSERT INTO urls VALUES (2, 'chrome://settings/', 'Settings', 2, 0, 13344473600000000, 0)"),
    });
    writeFile(brave + s("/Profile 1/Bookmarks"),
              R"({"roots":{"bookmark_bar":{"children":[{"type":"url","name":"W","url":"https://w.example/"}]}}})");
    writeFile(h(".config/opera/Bookmarks"),
              R"({"roots":{"bookmark_bar":{"children":[{"type":"url","name":"O","url":"https://o.example/"}]}}})");

    // ---- Falkon
    writeFile(h(".config/falkon/profiles/default/bookmarks.json"), R"({"roots":{
        "bookmark_menu":{"children":[{"type":"url","name":"Menu one","url":"https://m.example/"}]},
        "bookmark_bar":{"children":[{"type":"url","name":"Bar one","url":"https://bar.example/"}]}},"version":1})");
    makeDb(h(".config/falkon/profiles/default/browsedata.db"), {
        s("CREATE TABLE history (id INTEGER PRIMARY KEY, title TEXT, url TEXT, date INTEGER, count INTEGER)"),
        s("INSERT INTO history VALUES (1, 'Bar one', 'https://bar.example/', 1700000000000, 4)"),
    });

    // ---- qutebrowser: one row per visit
    writeFile(h(".config/qutebrowser/bookmarks/urls"), "https://q1.example/ Q One\nhttps://q3.example/\n");
    writeFile(h(".config/qutebrowser/quickmarks"), "my site https://q2.example/\n");
    makeDb(h(".local/share/qutebrowser/history.sqlite"), {
        s("CREATE TABLE History (url TEXT, title TEXT, atime INTEGER, redirect INTEGER)"),
        s("INSERT INTO History VALUES ('https://q1.example/', 'Old title', 1600000000, 0)"),
        s("INSERT INTO History VALUES ('https://q1.example/', 'New title', 1700000000, 0)"),
        s("INSERT INTO History VALUES ('https://redirected.example/', 'R', 1700000000, 1)"),
    });

    // ---- GNOME Web (history only) and Konqueror (XBEL bookmarks)
    makeDb(h(".local/share/epiphany/ephy-history.db"), {
        s("CREATE TABLE urls (id INTEGER PRIMARY KEY, url TEXT, title TEXT, visit_count INTEGER, typed_count INTEGER, last_visit_time INTEGER)"),
        s("INSERT INTO urls VALUES (1, 'https://g.example/', 'G', 2, 0, 1700000000)"),
    });
    writeFile(h(".local/share/konqueror/bookmarks.xml"),
              "<?xml version=\"1.0\"?>\n<!DOCTYPE xbel>\n<xbel><folder><title>Stuff</title>"
              "<bookmark href=\"https://k.example/a?b=1&amp;c=2\"><title>K &amp; co</title></bookmark>"
              "<bookmark href=\"https://k2.example/\"/></folder></xbel>\n");

    // ---- finding them
    const QList<Import::Source> sources = Import::findSources(home);
    const QString found = describe(sources);
    check(sources.size() == 8, "eight sources", found);
    const auto has = [&](const char *what) { return found.contains(QString::fromUtf8(what)); };
    check(has("Firefox//firefox") && !found.contains(s("empty")), "Firefox once, by name alone", found);
    check(has("Brave/Person 1/chromium") && has("Brave/Work/chromium"), "Brave's two profiles", found);
    check(has("Opera//chromium"), "Opera", found);
    check(has("Falkon//falkon") && has("qutebrowser//qutebrowser") && has("GNOME Web//epiphany") && has("Konqueror//xbel"),
          "Falkon, qutebrowser, GNOME Web, Konqueror", found);

    // ---- installed, but never opened: Chrome as a program and a Flatpak,
    // Chromium as a Flatpak; Brave and Opera have profiles; Vivaldi's file
    // isn't executable, so it isn't a program.
    const QString bin = h("bin"), flatpaks = h("flatpak/app"), snaps = h("snap-root");
    for (const char *name : { "google-chrome-stable", "brave", "vivaldi-stable" }) {
        writeFile(bin + QLatin1Char('/') + s(name), "#!/bin/sh\n");
        if (s(name) != s("vivaldi-stable"))
            QFile::setPermissions(bin + QLatin1Char('/') + s(name), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    }
    for (const char *id : { "com.google.Chrome", "org.chromium.Chromium" })
        QDir().mkpath(flatpaks + QLatin1Char('/') + s(id));
    QDir().mkpath(snaps + s("/opera"));
    const QStringList installed = Import::installedBrowsers({ bin }, { flatpaks, h("no-such-dir") }, snaps);
    check(installed == QStringList { s("Google Chrome"), s("Chromium"), s("Brave") }, "installed browsers",
          installed.join(QLatin1Char(',')));
    const QStringList unopened = Import::unopenedBrowsers(installed, sources);
    check(unopened == QStringList { s("Google Chrome"), s("Chromium") }, "installed but never opened",
          unopened.join(QLatin1Char(',')));

    // ---- reading them
    Import::Data d = Import::readFirefox(ff + s("/abc.default-release"));
    check(urls(d.bookmarks) == QStringList { s("https://c.example/"), s("https://d.example/"), s("https://a.example/"),
                                            s("https://b.example/"), s("https://e.example/") },
          "Firefox bookmarks: toolbar, menu with its folder, other; no tags or bookmarklets", urls(d.bookmarks).join(s(" ")));
    check(d.history.size() == 2 && d.history.at(0).url == s("https://b.example/") && d.history.at(0).lastMs == 1700000100000LL
                  && d.history.at(1).visits == 3,
          "Firefox history: newest first, in ms, no hidden pages");
    check(paths(d.bookmarks) == QStringList { s(""), s(""), s("Bookmarks menu/A folder"), s("Bookmarks menu"), s("Other bookmarks") },
          "Firefox folders: the toolbar at the top", paths(d.bookmarks).join(s(" | ")));

    d = Import::readChromium(brave + s("/Default"));
    check(urls(d.bookmarks) == QStringList { s("https://x.example/"), s("https://y.example/"), s("https://z.example/") },
          "Chromium bookmarks: bar, folders, other; no repeats", urls(d.bookmarks).join(s(" ")));
    check(d.bookmarks.at(2).title == s("https://z.example/"), "untitled bookmark gets its address");
    check(paths(d.bookmarks) == QStringList { s(""), s("F"), s("Other bookmarks") }, "Chromium folders: the bar at the top",
          paths(d.bookmarks).join(s(" | ")));
    check(d.history.size() == 1 && d.history.at(0).lastMs == 1700000000000LL && d.history.at(0).visits == 7,
          "Chromium history: 1601 time to ms, no chrome:// pages",
          d.history.isEmpty() ? s("none") : QString::number(d.history.at(0).lastMs));

    d = Import::readFalkon(h(".config/falkon/profiles/default"));
    check(urls(d.bookmarks) == QStringList { s("https://bar.example/"), s("https://m.example/") }, "Falkon bookmarks",
          urls(d.bookmarks).join(s(" ")));
    check(d.history.size() == 1 && d.history.at(0).visits == 4, "Falkon history");

    d = Import::readQutebrowser(h(".config/qutebrowser"), h(".local/share/qutebrowser"));
    check(d.bookmarks.size() == 3 && d.bookmarks.at(0).title == s("Q One") && d.bookmarks.at(2).title == s("my site"),
          "qutebrowser bookmarks and quickmarks");
    check(d.history.size() == 1 && d.history.at(0).visits == 2 && d.history.at(0).title == s("New title")
                  && d.history.at(0).lastMs == 1700000000000LL,
          "qutebrowser history: visits counted, latest title, no redirects",
          d.history.isEmpty() ? s("none") : d.history.at(0).title);

    d = Import::readEpiphany(h(".local/share/epiphany"));
    check(d.history.size() == 1 && d.history.at(0).lastMs == 1700000000000LL, "GNOME Web history in seconds");

    d = Import::readBookmarksFile(h(".local/share/konqueror/bookmarks.xml"));
    check(d.bookmarks.size() == 2 && d.bookmarks.at(0).url == s("https://k.example/a?b=1&c=2")
                  && d.bookmarks.at(0).title == s("K & co") && d.bookmarks.at(1).title == s("https://k2.example/"),
          "XBEL bookmarks", urls(d.bookmarks).join(s(" ")));
    check(paths(d.bookmarks) == QStringList { s("Stuff"), s("Stuff") }, "XBEL folders", paths(d.bookmarks).join(s(" | ")));

    const QString html = tmp.path() + s("/bookmarks.html");
    writeFile(html, "<!DOCTYPE NETSCAPE-Bookmark-file-1>\n<TITLE>Bookmarks</TITLE><DL><p>\n"
                    "<DT><H3 ADD_DATE=\"1\" PERSONAL_TOOLBAR_FOLDER=\"true\">Bookmarks bar</H3><DL><p>\n"
                    "<DT><H3>Folder</H3><DL><p>\n"
                    "<DT><A HREF=\"https://h1.example/?a=1&amp;b=2\" ADD_DATE=\"1\" ICON=\"data:x\">Caf&eacute; &amp; <b>Bar</b> &#8211; &#x263A;</A>\n"
                    "</DL><p>\n</DL><p>\n<DT><a href=\"javascript:void(0)\">JS</a>\n"
                    "<DT><H3>Other &amp; more</H3><DL><p>\n<DT><H3>Inner</H3><DL><p></DL><p>\n"
                    "<DT><A HREF=\"https://h2.example/\">\n  Two\n</A>\n</DL><p>\n</DL>\n");
    d = Import::readBookmarksFile(html);
    check(d.bookmarks.size() == 2 && d.bookmarks.at(0).url == s("https://h1.example/?a=1&b=2")
                  && d.bookmarks.at(1).title == s("Two"),
          "HTML bookmarks", urls(d.bookmarks).join(s(" ")));
    check(paths(d.bookmarks) == QStringList { s("Folder"), s("Other & more") },
          "HTML folders: the toolbar folder is the top, an empty folder closes", paths(d.bookmarks).join(s(" | ")));
    check(!d.bookmarks.isEmpty() && d.bookmarks.at(0).title == QString::fromUtf8("Caf&eacute; & Bar \u2013 \u263A"),
          "HTML titles: tags dropped, numeric and basic references decoded",
          d.bookmarks.isEmpty() ? QString() : d.bookmarks.at(0).title);
    writeFile(tmp.path() + s("/empty.html"), "<html><body>nothing</body></html>");
    check(!Import::readBookmarksFile(tmp.path() + s("/empty.html")).error.isEmpty(), "a file with no bookmarks says so");

    // ---- exported, and read again
    {
        const auto mark = [](const QString &url, const QString &title, qint64 added) {
            return QVariant(QVariantMap { { s("url"), url }, { s("title"), title }, { s("added"), added } });
        };
        const auto folder = [](const QString &name, const QVariantList &items) {
            return QVariant(QVariantMap { { s("name"), name }, { s("items"), items } });
        };
        const QString odd = QString::fromUtf8("Café \"<b>&amp;\" ☺");
        const QVariantList items {
            mark(s("https://e1.example/?a=1&b=\"2\""), odd, 1700000000123LL),
            folder(s("Work & <play>"), { folder(s("Inner"), { mark(s("https://e2.example/"), QString(), 0) }), mark(s("https://e3.example/"), s("Three\nlines"), 5000) }),
            folder(s("Empty"), {}),
        };
        const QString file = tmp.path() + s("/exported bookmarks.html");
        QString error;
        check(Import::writeBookmarksFile(file, items, &error) == 3 && error.isEmpty(), "bookmarks are exported", error);
        d = Import::readBookmarksFile(file);
        check(urls(d.bookmarks) == QStringList { s("https://e1.example/?a=1&b=\"2\""), s("https://e2.example/"), s("https://e3.example/") },
              "and all come back, in order", urls(d.bookmarks).join(s(" ")));
        check(d.bookmarks.size() == 3 && d.bookmarks.at(0).title == odd && d.bookmarks.at(2).title == s("Three lines"), "with their titles",
              d.bookmarks.isEmpty() ? QString() : d.bookmarks.at(0).title);
        check(paths(d.bookmarks) == QStringList { QString(), s("Work & <play>/Inner"), s("Work & <play>") }, "and folders", paths(d.bookmarks).join(s(" | ")));
        QFile f(file);
        check(f.open(QIODevice::ReadOnly) && f.readAll().contains("ADD_DATE=\"1700000000\""), "and when they were added, in seconds");
        check(Import::writeBookmarksFile(tmp.path() + s("/nowhere/x.html"), items, &error) == -1 && !error.isEmpty(), "a file that can't be written says so");
    }

    // ---- writing into Hermod's database, which already has a bookmark and a page
    const QString store = tmp.path() + s("/store.sqlite");
    makeDb(store, {
        s("CREATE TABLE history (url TEXT PRIMARY KEY, title TEXT, visits INTEGER, last INTEGER)"),
        s("CREATE TABLE bookmarks (url TEXT PRIMARY KEY, title TEXT, added INTEGER)"),
        s("CREATE TABLE session (pos INTEGER, url TEXT, title TEXT)"),
        s("INSERT INTO bookmarks VALUES ('https://c.example/', 'Mine', 5)"),
        s("INSERT INTO history VALUES ('https://a.example/', 'Mine', 10, 1800000000000)"),
    });
    d = Import::readFirefox(ff + s("/abc.default-release"));
    Import::Written w = Import::write(store, d, true, true);
    check(w.error.isEmpty() && w.bookmarks == 4 && w.history == 2, "write: 4 new bookmarks, 2 pages",
          QStringLiteral("%1 %2 %3").arg(w.bookmarks).arg(w.history).arg(w.error));
    w = Import::write(store, d, true, true);
    check(w.bookmarks == 0, "importing again adds no bookmarks twice");
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(s("QSQLITE"), s("verify"));
        db.setDatabaseName(store);
        db.open();
        QSqlQuery q(db);
        q.exec(s("SELECT title, visits, last FROM history WHERE url = 'https://a.example/'"));
        q.next();
        check(q.value(0).toString() == s("Mine") && q.value(1).toInt() == 10 && q.value(2).toLongLong() == 1800000000000LL,
              "a page Hermod knows keeps its title, larger count and later visit");
        q.exec(s("SELECT visits FROM history WHERE url = 'https://b.example/'"));
        q.next();
        check(q.value(0).toInt() == 1, "importing twice doesn't double visits");
        q.exec(s("SELECT url, title FROM bookmarks ORDER BY added"));
        QStringList order;
        while (q.next())
            order << q.value(1).toString();
        check(order == QStringList { s("Mine"), s("D bookmark"), s("A bookmark"), s("B bookmark"), s("E bookmark") },
              "bookmarks: Hermod's own first, its title kept, then the import in order", order.join(s(", ")));
        // Folders: written under the top folder given (none here), made once.
        q.exec(s("SELECT f.name, COALESCE(p.name, ''), (SELECT COUNT(*) FROM bookmarks b WHERE b.folder = f.id)"
                 " FROM folders f LEFT JOIN folders p ON p.id = f.parent ORDER BY f.id"));
        QStringList folders;
        while (q.next())
            folders << q.value(0).toString() + s("<") + q.value(1).toString() + s(":") + q.value(2).toString();
        check(folders == QStringList { s("Bookmarks menu<:1"), s("A folder<Bookmarks menu:1"), s("Other bookmarks<:1") },
              "folders made for the import, each once, with its bookmarks", folders.join(s(", ")));
        q.exec(s("SELECT folder FROM bookmarks WHERE url = 'https://c.example/'"));
        q.next();
        check(q.value(0).toInt() == 0, "a bookmark Hermod had stays where it was");
        db.close();
    }
    QSqlDatabase::removeDatabase(s("verify"));

    // Only history, from a source the user unticked bookmarks for.
    w = Import::write(store, Import::readChromium(brave + s("/Default")), false, true);
    check(w.bookmarks == 0 && w.history == 1, "history only");

    // Into a "From Brave" folder, which is made once; the bar's bookmarks go
    // straight in it, the others in their folders.
    {
        const QString fresh = tmp.path() + s("/fresh.sqlite");
        w = Import::write(fresh, Import::readChromium(brave + s("/Default")), true, false, s("From Brave"));
        Import::Data more;
        more.bookmarks = { { s("https://later.example/"), s("Later"), { s("F") } } };
        Import::Written w2 = Import::write(fresh, more, true, false, s("From Brave"));
        QSqlDatabase db = QSqlDatabase::addDatabase(s("QSQLITE"), s("verify2"));
        db.setDatabaseName(fresh);
        db.open();
        QSqlQuery q(db);
        q.exec(s("SELECT b.title, COALESCE(f.name, ''), COALESCE(p.name, '') FROM bookmarks b"
                 " LEFT JOIN folders f ON f.id = b.folder LEFT JOIN folders p ON p.id = f.parent ORDER BY b.rowid"));
        QStringList where;
        while (q.next())
            where << q.value(0).toString() + s("@") + q.value(2).toString() + s("/") + q.value(1).toString();
        check(w.bookmarks == 3 && w2.bookmarks == 1
                      && where == QStringList { s("X site@/From Brave"), s("Y site@From Brave/F"),
                                                s("https://z.example/@From Brave/Other bookmarks"), s("Later@From Brave/F") },
              "into a new database, under a top folder, folders used again", where.join(s(", ")));
        q.exec(s("SELECT COUNT(*) FROM folders WHERE name = 'From Brave'"));
        q.next();
        check(q.value(0).toInt() == 1, "the top folder is made once");
        db.close();
    }
    QSqlDatabase::removeDatabase(s("verify2"));

    // ---- Chrome signed in to a Google account keeps the account's bookmarks
    // in AccountBookmarks (since 2025), and encrypted copies of both files
    // (EncryptedBookmarks2, EncryptedAccountBookmarks2) that are next to
    // become the only ones. In a home of its own.
    {
        QTemporaryDir otherHome;
        const QString chrome = otherHome.path() + s("/.config/google-chrome");
        writeFile(chrome + s("/Local State"), R"({"profile":{"info_cache":{"Default":{"name":"Signed in"},
            "Profile 1":{"name":"Both"},"Profile 2":{"name":"Encrypted"},"Profile 3":{"name":"Fixed key"}}}})");
        const QByteArray account = R"({"checksum":"0","roots":{
            "bookmark_bar":{"type":"folder","children":[{"type":"url","name":"Mail","url":"https://mail.example/"}]},
            "other":{"type":"folder","children":[{"type":"url","name":"Docs","url":"https://docs.example/"}]},
            "synced":{"type":"folder","children":[]}},"version":1})";
        const QByteArray local = R"({"checksum":"0","roots":{
            "bookmark_bar":{"type":"folder","children":[{"type":"url","name":"Here","url":"https://here.example/"},
                                                       {"type":"url","name":"Mail too","url":"https://mail.example/"}]}},"version":1})";
        writeFile(chrome + s("/Default/AccountBookmarks"), account);
        writeFile(chrome + s("/Profile 1/Bookmarks"), local);
        writeFile(chrome + s("/Profile 1/AccountBookmarks"), account);
        writeFile(chrome + s("/Profile 2/EncryptedBookmarks2"), SafeStorage::encrypt(local, "made-up secret"));
        writeFile(chrome + s("/Profile 2/EncryptedAccountBookmarks2"), SafeStorage::encrypt(account, "made-up secret"));
        writeFile(chrome + s("/Profile 3/EncryptedBookmarks2"), SafeStorage::encrypt(local, QByteArray()));

        QStringList withBookmarks;
        for (const Import::Source &src : Import::findSources(otherHome.path()))
            if (src.bookmarks)
                withBookmarks << src.profile;
        withBookmarks.sort();
        check(withBookmarks == QStringList { s("Both"), s("Encrypted"), s("Fixed key"), s("Signed in") },
              "Chrome profiles with only account or encrypted bookmarks are found", withBookmarks.join(s(", ")));

        const QStringList all { s("https://here.example/"), s("https://mail.example/"), s("https://docs.example/") };
        d = Import::readChromium(chrome + s("/Default"));
        check(urls(d.bookmarks) == QStringList { s("https://mail.example/"), s("https://docs.example/") } && d.error.isEmpty(),
              "only the account's bookmarks", urls(d.bookmarks).join(s(" ")));
        int asked = 0;
        const auto keyring = [&asked](QString *) {
            ++asked;
            return QList<QByteArray> { "another browser's secret", "made-up secret" };
        };
        d = Import::readChromium(chrome + s("/Profile 1"), keyring);
        check(urls(d.bookmarks) == all && asked == 0, "the computer's and the account's bookmarks, no repeats, no keyring",
              urls(d.bookmarks).join(s(" ")));
        d = Import::readChromium(chrome + s("/Profile 2"), keyring);
        check(urls(d.bookmarks) == all && asked == 1 && d.error.isEmpty(), "encrypted bookmarks, the keyring asked once",
              urls(d.bookmarks).join(s(" ")) + s(" asked ") + QString::number(asked));
        d = Import::readChromium(chrome + s("/Profile 2"));
        check(d.bookmarks.isEmpty() && d.error.contains(s("encrypted")), "no keyring: says the bookmarks are encrypted", d.error);
        d = Import::readChromium(chrome + s("/Profile 2"), [](QString *error) {
            *error = s("the keyring stayed locked");
            return QList<QByteArray>();
        });
        check(d.bookmarks.isEmpty() && d.error.contains(s("keyring")), "locked keyring: says so", d.error);
        d = Import::readChromium(chrome + s("/Profile 3"));
        check(urls(d.bookmarks) == QStringList { s("https://here.example/"), s("https://mail.example/") },
              "bookmarks encrypted with the fixed key need no keyring", urls(d.bookmarks).join(s(" ")));

        const auto isJson = [](const QByteArray &plain) { return plain.startsWith('{'); };
        check(SafeStorage::decrypt(SafeStorage::encrypt("{text}", "k"), { "k" }) == "{text}", "decrypt what encrypt wrote");
        check(SafeStorage::decrypt(SafeStorage::encrypt("{text}", "k"), { "wrong" }, isJson).isNull(), "a wrong key opens nothing");
        check(SafeStorage::decrypt("v12" + QByteArray(16, 'x'), { "k" }).isNull(), "an unknown kind of blob is left alone");
        check(SafeStorage::decrypt("v11" + QByteArray(15, 'x'), { "k" }).isNull(), "a cut-off blob is left alone");
    }

    if (failures == 0)
        std::printf("import: all checks passed\n");
    return failures == 0 ? 0 : 1;
}
