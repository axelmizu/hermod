#include "importer.h"
#include "safestorage.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>
#include <QXmlStreamReader>

#include <algorithm>
#include <atomic>
#include <memory>

namespace Import {

namespace {

QString str(const char *s)
{
    return QString::fromLatin1(s);
}

// Only pages: no javascript:, place: (Firefox's saved searches) or about: entries.
bool keep(const QString &url)
{
    return url.startsWith(str("https://")) || url.startsWith(str("http://"))
            || url.startsWith(str("file:/"));
}

// Seconds, milliseconds or microseconds since 1970, by size.
qint64 toMs(qint64 t)
{
    if (t > 100000000000000LL)
        return t / 1000;
    if (t > 100000000000LL)
        return t;
    return t * 1000;
}

// A SQLite database read from a copy: browsers lock their own files while
// they run, and a copy also can't harm the original. The -wal file holds the
// latest changes of a database in WAL mode.
class Copy
{
public:
    explicit Copy(const QString &file)
    {
        static std::atomic<int> counter { 0 };
        m_name = str("hermod-import-%1").arg(++counter);
        if (!QFileInfo::exists(file)) {
            error = str("%1 is missing.").arg(QFileInfo(file).fileName());
            return;
        }
        const QString copy = m_dir.path() + QLatin1Char('/') + QFileInfo(file).fileName();
        if (!m_dir.isValid() || !QFile::copy(file, copy)) {
            error = str("%1 can't be read.").arg(QFileInfo(file).fileName());
            return;
        }
        if (QFileInfo::exists(file + str("-wal")))
            QFile::copy(file + str("-wal"), copy + str("-wal"));
        QSqlDatabase db = QSqlDatabase::addDatabase(str("QSQLITE"), m_name);
        db.setDatabaseName(copy);
        if (!db.open())
            error = db.lastError().text();
    }
    ~Copy()
    {
        {
            QSqlDatabase db = QSqlDatabase::database(m_name, false);
            if (db.isValid())
                db.close();
        }
        QSqlDatabase::removeDatabase(m_name);
    }
    QSqlDatabase db() const { return QSqlDatabase::database(m_name, false); }

    QString error;

private:
    QString m_name;
    QTemporaryDir m_dir;
};

void addBookmark(QList<Bookmark> &out, QSet<QString> &seen, const QString &url, const QString &title)
{
    if (!keep(url) || seen.contains(url))
        return;
    seen.insert(url);
    out.append({ url, title.trimmed().isEmpty() ? url : title.trimmed() });
}

// history from a query giving url, title, visits, last visit (in ms).
QString readHistory(QSqlQuery &q, QList<Page> &out)
{
    while (q.next()) {
        const QString url = q.value(0).toString();
        if (keep(url))
            out.append({ url, q.value(1).toString(), qMax<qint64>(1, q.value(2).toLongLong()), q.value(3).toLongLong() });
    }
    return QString();
}

// Chrome's and Falkon's bookmarks.json: folders with children.
void walkJson(const QJsonObject &node, QList<Bookmark> &out, QSet<QString> &seen)
{
    if (node.value(str("type")).toString() == str("url"))
        addBookmark(out, seen, node.value(str("url")).toString(), node.value(str("name")).toString());
    for (const QJsonValue &child : node.value(str("children")).toArray())
        walkJson(child.toObject(), out, seen);
}

// The "roots" of a bookmarks.json; seen skips bookmarks read already.
void jsonBookmarks(const QJsonObject &roots, const QStringList &order, QList<Bookmark> &out, QSet<QString> &seen)
{
    QStringList keys;
    for (const QString &k : order)
        if (roots.contains(k))
            keys << k;
    for (const QString &k : roots.keys())
        if (!keys.contains(k) && !k.contains(str("trash"), Qt::CaseInsensitive))
            keys << k;
    for (const QString &k : std::as_const(keys))
        if (roots.value(k).isObject())
            walkJson(roots.value(k).toObject(), out, seen);
}

QJsonObject jsonRoots(const QByteArray &json)
{
    return QJsonDocument::fromJson(json).object().value(str("roots")).toObject();
}

QString jsonBookmarksFile(const QString &file, const QStringList &order, QList<Bookmark> &out)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
        return str("%1 can't be read.").arg(QFileInfo(file).fileName());
    QSet<QString> seen;
    jsonBookmarks(jsonRoots(f.readAll()), order, out, seen);
    return QString();
}

// Text from a bookmarks file: tags dropped, character references decoded.
QString decodeHtml(QString html)
{
    static const QRegularExpression tag(str("<[^>]*>"));
    static const QRegularExpression ref(str("&(#[0-9]+|#[xX][0-9a-fA-F]+|[a-zA-Z]+);"));
    html.remove(tag);
    QString out;
    qsizetype from = 0;
    for (auto it = ref.globalMatch(html); it.hasNext();) {
        const auto m = it.next();
        out += QStringView(html).mid(from, m.capturedStart() - from);
        from = m.capturedEnd();
        const QString name = m.captured(1);
        char32_t c = 0;
        if (name.startsWith(str("#x")) || name.startsWith(str("#X")))
            c = name.mid(2).toUInt(nullptr, 16);
        else if (name.startsWith(QLatin1Char('#')))
            c = name.mid(1).toUInt();
        else if (name == str("amp")) c = '&';
        else if (name == str("lt")) c = '<';
        else if (name == str("gt")) c = '>';
        else if (name == str("quot")) c = '"';
        else if (name == str("apos")) c = '\'';
        else if (name == str("nbsp")) c = ' ';
        if (c > 0 && c <= 0x10FFFF)
            out += QString::fromUcs4(&c, 1);
        else
            out += m.captured(0);
    }
    out += QStringView(html).mid(from);
    return out.simplified();
}

QString readIni(const QString &file, QList<QMap<QString, QString>> &sections)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return str("can't read");
    while (!f.atEnd()) {
        const QString line = QString::fromUtf8(f.readLine()).trimmed();
        if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) {
            sections.append({ { str("["), line.mid(1, line.size() - 2) } });
        } else if (!sections.isEmpty()) {
            const qsizetype eq = line.indexOf(QLatin1Char('='));
            if (eq > 0)
                sections.last().insert(line.left(eq).trimmed(), line.mid(eq + 1).trimmed());
        }
    }
    return QString();
}

} // namespace

// ---- Firefox and its relatives (places.sqlite)

Data readFirefox(const QString &profileDir)
{
    Data data;
    Copy places(profileDir + str("/places.sqlite"));
    if (!places.error.isEmpty()) {
        data.error = places.error;
        return data;
    }
    {
        // Bookmarks in the order Firefox shows them: the toolbar first, then
        // the menu, other bookmarks and mobile, each folder in place. Tags
        // (also bookmark rows) are left out.
        QSqlQuery q(places.db());
        const bool ok = q.exec(str(
                "WITH RECURSIVE tree(id, sortkey) AS ("
                "  SELECT b.id, CASE b.guid WHEN 'toolbar_____' THEN '0' WHEN 'menu________' THEN '1'"
                "                           WHEN 'unfiled_____' THEN '2' ELSE '3' END"
                "  FROM moz_bookmarks b"
                "  WHERE b.parent = (SELECT id FROM moz_bookmarks WHERE guid = 'root________')"
                "    AND b.guid <> 'tags________'"
                "  UNION ALL"
                "  SELECT b.id, tree.sortkey || '.' || printf('%08d', b.position)"
                "  FROM moz_bookmarks b JOIN tree ON b.parent = tree.id)"
                " SELECT p.url, b.title FROM tree"
                " JOIN moz_bookmarks b ON b.id = tree.id JOIN moz_places p ON p.id = b.fk"
                " WHERE b.type = 1 ORDER BY tree.sortkey"));
        if (!ok) {
            data.error = q.lastError().text();
            return data;
        }
        QSet<QString> seen;
        while (q.next())
            addBookmark(data.bookmarks, seen, q.value(0).toString(), q.value(1).toString());
    }
    {
        QSqlQuery q(places.db());
        q.prepare(str("SELECT url, title, visit_count, last_visit_date / 1000 FROM moz_places"
                      " WHERE last_visit_date IS NOT NULL AND visit_count > 0 AND hidden = 0"
                      " ORDER BY last_visit_date DESC LIMIT ?"));
        q.addBindValue(historyLimit);
        if (!q.exec())
            data.error = q.lastError().text();
        else
            readHistory(q, data.history);
    }
    return data;
}

// ---- Chrome, Chromium, Brave, Vivaldi, Edge, Opera, ... (Bookmarks, History)

// A profile's bookmark files: the computer's own, and since 2025 those of
// the Google account it's signed in to (often the only ones). Each also has
// an encrypted copy, and Chrome is moving to keeping only that.
static const std::pair<const char *, const char *> chromiumBookmarkFiles[] = {
    { "Bookmarks", "EncryptedBookmarks2" },
    { "AccountBookmarks", "EncryptedAccountBookmarks2" },
};

Data readChromium(const QString &profileDir, const std::function<QList<QByteArray>(QString *error)> &secrets)
{
    Data data;
    QSet<QString> seen;
    QList<QByteArray> keys;
    bool asked = false;
    QString keyError;
    for (const auto &[clear, encrypted] : chromiumBookmarkFiles) {
        const QString clearFile = profileDir + QLatin1Char('/') + QLatin1String(clear);
        const QString encryptedFile = profileDir + QLatin1Char('/') + QLatin1String(encrypted);
        QByteArray json;
        if (QFileInfo::exists(clearFile)) {
            QFile f(clearFile);
            if (!f.open(QIODevice::ReadOnly)) {
                data.error = str("%1 can't be read.").arg(QLatin1String(clear));
                continue;
            }
            json = f.readAll();
        } else if (QFileInfo::exists(encryptedFile)) {
            QFile f(encryptedFile);
            const QByteArray blob = f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
            // The keyring is asked only for a "v11" file, once.
            if (blob.startsWith("v11") && !asked && secrets) {
                asked = true;
                keys = secrets(&keyError);
            }
            json = SafeStorage::decrypt(blob, keys, [](const QByteArray &plain) { return !jsonRoots(plain).isEmpty(); });
            if (json.isNull()) {
                qWarning("import: %s couldn't be decrypted: %s", encrypted,
                         qPrintable(keyError.isEmpty() ? str("no key opens it") : keyError));
                data.error = str("The bookmarks are encrypted, and the key to them couldn't be read from the desktop's keyring.");
                continue;
            }
        } else {
            continue;
        }
        jsonBookmarks(jsonRoots(json), { str("bookmark_bar"), str("other"), str("synced") }, data.bookmarks, seen);
    }
    if (QFileInfo::exists(profileDir + str("/History"))) {
        Copy history(profileDir + str("/History"));
        if (!history.error.isEmpty()) {
            data.error = history.error;
            return data;
        }
        // Chrome counts time in microseconds since 1601.
        QSqlQuery q(history.db());
        q.prepare(str("SELECT url, title, visit_count, (last_visit_time - 11644473600000000) / 1000 FROM urls"
                      " WHERE last_visit_time > 0 AND hidden = 0 ORDER BY last_visit_time DESC LIMIT ?"));
        q.addBindValue(historyLimit);
        if (!q.exec())
            data.error = q.lastError().text();
        else
            readHistory(q, data.history);
    }
    return data;
}

// ---- Falkon (bookmarks.json, browsedata.db)

Data readFalkon(const QString &profileDir)
{
    Data data;
    if (QFileInfo::exists(profileDir + str("/bookmarks.json")))
        data.error = jsonBookmarksFile(profileDir + str("/bookmarks.json"),
                                   { str("bookmark_bar"), str("bookmark_menu"), str("other"), str("unsorted") },
                                   data.bookmarks);
    if (QFileInfo::exists(profileDir + str("/browsedata.db"))) {
        Copy db(profileDir + str("/browsedata.db"));
        if (!db.error.isEmpty()) {
            data.error = db.error;
            return data;
        }
        QSqlQuery q(db.db());
        q.prepare(str("SELECT url, title, count, date FROM history ORDER BY date DESC LIMIT ?"));
        q.addBindValue(historyLimit);
        if (!q.exec())
            data.error = q.lastError().text();
        else
            readHistory(q, data.history);
    }
    return data;
}

// ---- qutebrowser (bookmarks/urls, quickmarks, history.sqlite)

Data readQutebrowser(const QString &configDir, const QString &dataDir)
{
    Data data;
    QSet<QString> seen;
    // "URL title" per line; quickmarks are "name URL".
    QFile urls(configDir + str("/bookmarks/urls"));
    if (urls.open(QIODevice::ReadOnly | QIODevice::Text)) {
        while (!urls.atEnd()) {
            const QString line = QString::fromUtf8(urls.readLine()).trimmed();
            const qsizetype space = line.indexOf(QLatin1Char(' '));
            addBookmark(data.bookmarks, seen, space < 0 ? line : line.left(space), space < 0 ? QString() : line.mid(space + 1));
        }
    }
    QFile quickmarks(configDir + str("/quickmarks"));
    if (quickmarks.open(QIODevice::ReadOnly | QIODevice::Text)) {
        while (!quickmarks.atEnd()) {
            const QString line = QString::fromUtf8(quickmarks.readLine()).trimmed();
            const qsizetype space = line.lastIndexOf(QLatin1Char(' '));
            if (space > 0)
                addBookmark(data.bookmarks, seen, line.mid(space + 1), line.left(space));
        }
    }
    if (QFileInfo::exists(dataDir + str("/history.sqlite"))) {
        Copy db(dataDir + str("/history.sqlite"));
        if (!db.error.isEmpty()) {
            data.error = db.error;
            return data;
        }
        // One row per visit; the title is the latest visit's (SQLite takes
        // the other columns from the row with the MAX).
        QSqlQuery q(db.db());
        q.prepare(str("SELECT url, title, COUNT(*), MAX(atime) * 1000 FROM History WHERE redirect = 0"
                      " GROUP BY url ORDER BY MAX(atime) DESC LIMIT ?"));
        q.addBindValue(historyLimit);
        if (!q.exec())
            data.error = q.lastError().text();
        else
            readHistory(q, data.history);
    }
    return data;
}

// ---- GNOME Web (ephy-history.db; its bookmarks file is in a format Qt can't read)

Data readEpiphany(const QString &dataDir)
{
    Data data;
    Copy db(dataDir + str("/ephy-history.db"));
    if (!db.error.isEmpty()) {
        data.error = db.error;
        return data;
    }
    QSqlQuery q(db.db());
    q.prepare(str("SELECT url, title, visit_count, last_visit_time FROM urls ORDER BY last_visit_time DESC LIMIT ?"));
    q.addBindValue(historyLimit);
    if (!q.exec()) {
        data.error = q.lastError().text();
        return data;
    }
    readHistory(q, data.history);
    for (Page &p : data.history)
        p.lastMs = toMs(p.lastMs);
    return data;
}

// ---- exported bookmarks files: Netscape HTML, or XBEL (Konqueror, Falkon, ...)

Data readBookmarksFile(const QString &file)
{
    Data data;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) {
        data.error = str("The file can't be read.");
        return data;
    }
    if (f.size() > 64 * 1024 * 1024) {
        data.error = str("The file is too big to be a bookmarks file.");
        return data;
    }
    const QString text = QString::fromUtf8(f.readAll());
    QSet<QString> seen;
    if (text.contains(str("<xbel"))) {
        QXmlStreamReader xml(text);
        QString href;
        while (!xml.atEnd()) {
            xml.readNext();
            if (xml.isStartElement() && xml.name() == str("bookmark")) {
                href = xml.attributes().value(str("href")).toString();
            } else if (xml.isStartElement() && xml.name() == str("title") && !href.isEmpty()) {
                addBookmark(data.bookmarks, seen, href, xml.readElementText());
                href.clear();
            } else if (xml.isEndElement() && xml.name() == str("bookmark") && !href.isEmpty()) {
                addBookmark(data.bookmarks, seen, href, QString());
                href.clear();
            }
        }
        if (xml.hasError() && data.bookmarks.isEmpty())
            data.error = str("This XBEL file can't be read: %1").arg(xml.errorString());
    } else {
        static const QRegularExpression link(
                str("<a\\s[^>]*?href\\s*=\\s*\"([^\"]*)\"[^>]*>(.*?)</a>"),
                QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
        for (auto it = link.globalMatch(text); it.hasNext();) {
            const auto m = it.next();
            addBookmark(data.bookmarks, seen, decodeHtml(m.captured(1)), decodeHtml(m.captured(2)));
        }
    }
    if (data.bookmarks.isEmpty() && data.error.isEmpty())
        data.error = str("No bookmarks were found in this file.");
    return data;
}

// ---- finding them

QList<Source> findSources(const QString &home)
{
    QList<Source> out;
    QSet<QString> seenPaths;
    const auto add = [&](Source s) {
        const QString canonical = QFileInfo(s.path).canonicalFilePath();
        if (canonical.isEmpty() || seenPaths.contains(canonical) || (!s.bookmarks && !s.history))
            return;
        seenPaths.insert(canonical);
        s.path = canonical;
        s.id = s.kind + QLatin1Char('|') + canonical;
        out.append(s);
    };
    const auto h = [&](const char *rel) { return home + QLatin1Char('/') + QLatin1String(rel); };

    // Firefox and its relatives: profiles.ini lists the profiles. (Firefox
    // 147 and later keep them in ~/.config/mozilla/firefox.)
    const QList<std::pair<const char *, QStringList>> firefoxes = {
        { "Firefox", { h(".config/mozilla/firefox"), h(".mozilla/firefox"),
                       h(".var/app/org.mozilla.firefox/config/mozilla/firefox"),
                       h(".var/app/org.mozilla.firefox/.mozilla/firefox"), h("snap/firefox/common/.mozilla/firefox") } },
        { "LibreWolf", { h(".config/librewolf/librewolf"), h(".librewolf"),
                         h(".var/app/io.gitlab.librewolf-community/.librewolf") } },
        { "Floorp", { h(".floorp"), h(".var/app/one.ablaze.floorp/.floorp") } },
        { "Waterfox", { h(".waterfox"), h(".var/app/net.waterfox.waterfox/.waterfox") } },
        { "Zen", { h(".config/zen"), h(".zen"), h(".var/app/app.zen_browser.zen/.zen") } },
        { "Mullvad Browser", { h(".mullvad-browser"), h(".var/app/net.mullvad.MullvadBrowser/.mullvad-browser") } },
    };
    for (const auto &[browser, dirs] : firefoxes) {
        for (const QString &dir : dirs) {
            QList<QMap<QString, QString>> sections;
            if (!readIni(dir + str("/profiles.ini"), sections).isEmpty())
                continue;
            for (const auto &section : std::as_const(sections)) {
                if (!section.value(str("[")).startsWith(str("Profile")) || !section.contains(str("Path")))
                    continue;
                const QString path = section.value(str("IsRelative")) == str("0")
                        ? section.value(str("Path")) : dir + QLatin1Char('/') + section.value(str("Path"));
                if (QFileInfo::exists(path + str("/places.sqlite")))
                    add({ {}, str(browser), section.value(str("Name")), str("firefox"), path, {}, true, true });
            }
        }
    }

    // Chrome and the browsers built on Chromium: "Local State" names the
    // profiles (Default, Profile 1, ...). Opera keeps its one profile in the
    // folder itself.
    const QList<std::pair<const char *, QStringList>> chromiums = {
        { "Google Chrome", { h(".config/google-chrome"), h(".var/app/com.google.Chrome/config/google-chrome") } },
        { "Google Chrome Beta", { h(".config/google-chrome-beta") } },
        { "Google Chrome Dev", { h(".config/google-chrome-unstable") } },
        { "Chromium", { h(".config/chromium"), h(".var/app/org.chromium.Chromium/config/chromium"),
                        h("snap/chromium/common/chromium"),
                        h(".var/app/io.github.ungoogled_software.ungoogled_chromium/config/chromium") } },
        { "Brave", { h(".config/BraveSoftware/Brave-Browser"), h(".config/BraveSoftware/Brave-Browser-Beta"),
                     h(".config/BraveSoftware/Brave-Browser-Nightly"),
                     h(".var/app/com.brave.Browser/config/BraveSoftware/Brave-Browser") } },
        { "Vivaldi", { h(".config/vivaldi"), h(".config/vivaldi-snapshot"), h(".var/app/com.vivaldi.Vivaldi/config/vivaldi") } },
        { "Microsoft Edge", { h(".config/microsoft-edge"), h(".config/microsoft-edge-beta"), h(".config/microsoft-edge-dev"),
                              h(".var/app/com.microsoft.Edge/config/microsoft-edge") } },
        { "Opera", { h(".config/opera"), h(".config/opera-beta"), h(".config/opera-developer"),
                     h(".var/app/com.opera.Opera/config/opera") } },
        { "Yandex Browser", { h(".config/yandex-browser") } },
        { "Thorium", { h(".config/thorium") } },
    };
    const auto chromiumSource = [&](const char *browser, const QString &path, const QString &name) {
        bool b = false;
        for (const auto &[clear, encrypted] : chromiumBookmarkFiles)
            b = b || QFileInfo::exists(path + QLatin1Char('/') + QLatin1String(clear))
                    || QFileInfo::exists(path + QLatin1Char('/') + QLatin1String(encrypted));
        const bool hi = QFileInfo::exists(path + str("/History"));
        add({ {}, str(browser), name, str("chromium"), path, {}, b, hi });
    };
    for (const auto &[browser, dirs] : chromiums) {
        for (const QString &dir : dirs) {
            if (!QFileInfo(dir).isDir())
                continue;
            chromiumSource(browser, dir, QString()); // Opera
            QFile state(dir + str("/Local State"));
            QJsonObject cache;
            if (state.open(QIODevice::ReadOnly))
                cache = QJsonDocument::fromJson(state.readAll()).object()
                                .value(str("profile")).toObject().value(str("info_cache")).toObject();
            QStringList folders = cache.keys();
            if (!folders.contains(str("Default")))
                folders.prepend(str("Default"));
            for (const QString &folder : std::as_const(folders))
                chromiumSource(browser, dir + QLatin1Char('/') + folder,
                               cache.value(folder).toObject().value(str("name")).toString(folder));
        }
    }

    for (const QString &base : { h(".config/falkon/profiles"), h(".var/app/org.kde.falkon/config/falkon/profiles") }) {
        for (const QFileInfo &p : QDir(base).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            const QString path = p.filePath();
            add({ {}, str("Falkon"), p.fileName(), str("falkon"), path, {},
                  QFileInfo::exists(path + str("/bookmarks.json")), QFileInfo::exists(path + str("/browsedata.db")) });
        }
    }

    const QList<std::pair<QString, QString>> qutebrowsers = {
        { h(".config/qutebrowser"), h(".local/share/qutebrowser") },
        { h(".var/app/org.qutebrowser.qutebrowser/config/qutebrowser"), h(".var/app/org.qutebrowser.qutebrowser/data/qutebrowser") },
    };
    for (const auto &[config, dataDir] : qutebrowsers) {
        const bool b = QFileInfo::exists(config + str("/bookmarks/urls")) || QFileInfo::exists(config + str("/quickmarks"));
        const bool hi = QFileInfo::exists(dataDir + str("/history.sqlite"));
        if (b || hi)
            add({ {}, str("qutebrowser"), {}, str("qutebrowser"), QFileInfo(config).isDir() ? config : dataDir, dataDir, b, hi });
    }

    for (const QString &dir : { h(".local/share/epiphany"), h(".var/app/org.gnome.Epiphany/data/epiphany") })
        if (QFileInfo::exists(dir + str("/ephy-history.db")))
            add({ {}, str("GNOME Web"), {}, str("epiphany"), dir, {}, false, true });

    if (QFileInfo::exists(h(".local/share/konqueror/bookmarks.xml")))
        add({ {}, str("Konqueror"), {}, str("xbel"), h(".local/share/konqueror/bookmarks.xml"), {}, true, false });

    // A browser with one profile is shown by its name alone.
    for (Source &s : out) {
        const auto same = std::count_if(out.cbegin(), out.cend(), [&](const Source &o) { return o.browser == s.browser; });
        if (same == 1)
            s.profile.clear();
    }
    return out;
}

// How each browser is installed: its programs, Flatpak app ids and Snaps.
// Only the installs whose folders findSources looks in.
struct Install
{
    const char *browser; // as findSources names it
    std::vector<const char *> programs;
    std::vector<const char *> flatpaks;
    std::vector<const char *> snaps;
};

static const std::vector<Install> installs = {
    { "Firefox", { "firefox", "firefox-esr", "firefox-developer-edition", "firefox-nightly" }, { "org.mozilla.firefox" }, { "firefox" } },
    { "LibreWolf", { "librewolf" }, { "io.gitlab.librewolf-community" }, {} },
    { "Floorp", { "floorp" }, { "one.ablaze.floorp" }, {} },
    { "Waterfox", { "waterfox" }, { "net.waterfox.waterfox" }, {} },
    { "Zen", { "zen-browser" }, { "app.zen_browser.zen" }, {} },
    { "Mullvad Browser", { "mullvad-browser" }, { "net.mullvad.MullvadBrowser" }, {} },
    { "Google Chrome", { "google-chrome-stable", "google-chrome" }, { "com.google.Chrome" }, {} },
    { "Google Chrome Beta", { "google-chrome-beta" }, {}, {} },
    { "Google Chrome Dev", { "google-chrome-unstable" }, {}, {} },
    { "Chromium", { "chromium", "chromium-browser" },
      { "org.chromium.Chromium", "io.github.ungoogled_software.ungoogled_chromium" }, { "chromium" } },
    { "Brave", { "brave", "brave-browser", "brave-browser-beta", "brave-browser-nightly" }, { "com.brave.Browser" }, {} },
    { "Vivaldi", { "vivaldi-stable", "vivaldi", "vivaldi-snapshot" }, { "com.vivaldi.Vivaldi" }, {} },
    { "Microsoft Edge", { "microsoft-edge-stable", "microsoft-edge-beta", "microsoft-edge-dev" }, { "com.microsoft.Edge" }, {} },
    { "Opera", { "opera", "opera-beta", "opera-developer" }, { "com.opera.Opera" }, {} },
    { "Yandex Browser", { "yandex-browser", "yandex-browser-stable" }, {}, {} },
    { "Thorium", { "thorium-browser" }, {}, {} },
    { "Falkon", { "falkon" }, { "org.kde.falkon" }, {} },
    { "qutebrowser", { "qutebrowser" }, { "org.qutebrowser.qutebrowser" }, {} },
    { "GNOME Web", { "epiphany" }, { "org.gnome.Epiphany" }, {} },
    { "Konqueror", { "konqueror" }, {}, {} },
};

QStringList installedBrowsers(const QStringList &binDirs, const QStringList &flatpakDirs, const QString &snapDir)
{
    QStringList out;
    for (const Install &i : installs) {
        const bool program = std::any_of(i.programs.cbegin(), i.programs.cend(), [&](const char *p) {
            return !QStandardPaths::findExecutable(str(p), binDirs).isEmpty();
        });
        const bool flatpak = std::any_of(i.flatpaks.cbegin(), i.flatpaks.cend(), [&](const char *id) {
            return std::any_of(flatpakDirs.cbegin(), flatpakDirs.cend(),
                               [&](const QString &dir) { return QFileInfo(dir + QLatin1Char('/') + str(id)).isDir(); });
        });
        const bool snap = !snapDir.isEmpty() && std::any_of(i.snaps.cbegin(), i.snaps.cend(), [&](const char *name) {
            return QFileInfo(snapDir + QLatin1Char('/') + str(name)).isDir();
        });
        if (program || flatpak || snap)
            out.append(str(i.browser));
    }
    return out;
}

QStringList unopenedBrowsers(const QStringList &installed, const QList<Source> &found)
{
    QStringList out;
    for (const QString &browser : installed)
        if (std::none_of(found.cbegin(), found.cend(), [&](const Source &s) { return s.browser == browser; }))
            out.append(browser);
    return out;
}

Data readSource(const Source &s)
{
    if (s.kind == str("firefox"))
        return readFirefox(s.path);
    if (s.kind == str("chromium"))
        return readChromium(s.path, [browser = s.browser](QString *error) { return SafeStorage::secrets(browser, error); });
    if (s.kind == str("falkon"))
        return readFalkon(s.path);
    if (s.kind == str("qutebrowser"))
        return readQutebrowser(s.path, s.dataPath);
    if (s.kind == str("epiphany"))
        return readEpiphany(s.path);
    if (s.kind == str("xbel"))
        return readBookmarksFile(s.path);
    Data d;
    d.error = str("Unknown browser.");
    return d;
}

// ---- writing into Hermod's database

Written write(const QString &databaseFile, const Data &data, bool bookmarks, bool history)
{
    Written w;
    static std::atomic<int> counter { 0 };
    const QString name = str("hermod-store-%1").arg(++counter);
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(str("QSQLITE"), name);
        db.setDatabaseName(databaseFile);
        // Hermod may be saving a visit at the same moment.
        db.setConnectOptions(str("QSQLITE_BUSY_TIMEOUT=10000"));
        if (!db.open()) {
            w.error = db.lastError().text();
        } else {
            QSqlQuery q(db);
            // As in Store.qml, for a database Hermod has never opened.
            q.exec(str("CREATE TABLE IF NOT EXISTS history (url TEXT PRIMARY KEY, title TEXT, visits INTEGER, last INTEGER)"));
            q.exec(str("CREATE INDEX IF NOT EXISTS history_last ON history(last)"));
            q.exec(str("CREATE TABLE IF NOT EXISTS bookmarks (url TEXT PRIMARY KEY, title TEXT, added INTEGER)"));
            db.transaction();
            if (bookmarks) {
                // After Hermod's own, in the other browser's order.
                const qint64 base = QDateTime::currentMSecsSinceEpoch();
                q.prepare(str("INSERT OR IGNORE INTO bookmarks (url, title, added) VALUES (?, ?, ?)"));
                for (qsizetype i = 0; i < data.bookmarks.size(); ++i) {
                    q.addBindValue(data.bookmarks.at(i).url);
                    q.addBindValue(data.bookmarks.at(i).title);
                    q.addBindValue(base + i);
                    if (q.exec())
                        w.bookmarks += q.numRowsAffected() > 0 ? 1 : 0;
                    else if (w.error.isEmpty())
                        w.error = q.lastError().text();
                }
            }
            if (history) {
                q.prepare(str("INSERT INTO history (url, title, visits, last) VALUES (?, ?, ?, ?) "
                              "ON CONFLICT(url) DO UPDATE SET visits = MAX(history.visits, excluded.visits), "
                              "last = MAX(history.last, excluded.last), "
                              "title = CASE WHEN history.title = '' THEN excluded.title ELSE history.title END"));
                for (const Page &p : data.history) {
                    q.addBindValue(p.url);
                    q.addBindValue(p.title);
                    q.addBindValue(p.visits);
                    q.addBindValue(p.lastMs);
                    if (q.exec())
                        ++w.history;
                    else if (w.error.isEmpty())
                        w.error = q.lastError().text();
                }
            }
            if (!db.commit() && w.error.isEmpty())
                w.error = db.lastError().text();
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(name);
    return w;
}

} // namespace Import

// ---- Importer, for QML

Importer::Importer(QObject *parent)
    : QObject(parent)
{
}

Importer::~Importer()
{
    if (m_thread)
        m_thread->wait();
}

QVariantList Importer::sources()
{
    m_sources = Import::findSources(QDir::homePath());
    QVariantList out;
    for (const Import::Source &s : std::as_const(m_sources))
        out.append(QVariantMap { { QStringLiteral("id"), s.id },
                                 { QStringLiteral("browser"), s.browser },
                                 { QStringLiteral("profile"), s.profile },
                                 { QStringLiteral("bookmarks"), s.bookmarks },
                                 { QStringLiteral("history"), s.history } });
    return out;
}

QStringList Importer::unopened()
{
    const QString home = QDir::homePath();
    const QStringList installed = Import::installedBrowsers(
            {}, { home + QStringLiteral("/.local/share/flatpak/app"), QStringLiteral("/var/lib/flatpak/app") },
            QStringLiteral("/snap"));
    return Import::unopenedBrowsers(installed, Import::findSources(home));
}

void Importer::start(const QString &sourceId, bool bookmarks, bool history)
{
    for (const Import::Source &s : std::as_const(m_sources)) {
        if (s.id == sourceId) {
            const QString name = s.profile.isEmpty() ? s.browser : s.browser + QStringLiteral(" (") + s.profile + QLatin1Char(')');
            run(name, [s] { return Import::readSource(s); }, bookmarks && s.bookmarks, history && s.history);
            return;
        }
    }
    emit finished({ { QStringLiteral("error"), QStringLiteral("That browser is no longer there.") } });
}

void Importer::startFile(const QString &fileOrUrl)
{
    const QUrl url(fileOrUrl);
    const QString path = url.isLocalFile() ? url.toLocalFile() : fileOrUrl;
    run(QFileInfo(path).fileName(), [path] { return Import::readBookmarksFile(path); }, true, false);
}

void Importer::run(const QString &name, std::function<Import::Data()> read, bool bookmarks, bool history)
{
    if (m_thread)
        return;
    auto result = std::make_shared<QVariantMap>();
    const QString database = m_databaseFile;
    m_thread = QThread::create([=] {
        const Import::Data data = read();
        QVariantMap r { { QStringLiteral("name"), name } };
        if (!data.error.isEmpty() && data.bookmarks.isEmpty() && data.history.isEmpty()) {
            r.insert(QStringLiteral("error"), data.error);
        } else {
            const Import::Written w = Import::write(database, data, bookmarks, history);
            if (bookmarks)
                r.insert(QStringLiteral("bookmarks"), w.bookmarks);
            if (history)
                r.insert(QStringLiteral("history"), w.history);
            if (!w.error.isEmpty())
                r.insert(QStringLiteral("error"), w.error);
            // Some of it couldn't be read (the bookmarks, say): said after
            // what was imported.
            else if (!data.error.isEmpty())
                r.insert(QStringLiteral("note"), data.error);
        }
        *result = r;
    });
    connect(m_thread, &QThread::finished, this, [this, result] {
        m_thread->deleteLater();
        m_thread = nullptr;
        emit busyChanged();
        emit finished(*result);
    });
    m_thread->start();
    emit busyChanged();
}
