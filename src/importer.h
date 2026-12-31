// Bookmarks and history from other browsers on this computer: Firefox and
// its relatives, Chrome and the browsers built on Chromium, Falkon,
// qutebrowser, GNOME Web and Konqueror, or any browser's exported bookmarks
// file (HTML or XBEL). Read into Hermod's own database (Store.qml).
#pragma once

#include <functional>

#include <atomic>

#include <QByteArray>
#include <QFile>
#include <QFileInfo>
#include <QList>
#include <QSqlDatabase>
#include <QSqlError>
#include <QTemporaryDir>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

class QThread;

namespace Import {

// A SQLite database read from a copy: browsers lock their own files while
// they run, and a copy also can't harm the original. The -wal file holds the
// latest changes of a database in WAL mode.
class Copy
{
public:
    explicit Copy(const QString &file)
    {
        const auto str = [](const char *s) { return QString::fromLatin1(s); };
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

struct Bookmark
{
    QString url;
    QString title;
    // The folders it's in, from the top of the other browser (its bookmarks
    // toolbar is the top): { "Other bookmarks", "Recipes" }.
    QStringList folders;
};

struct Page
{
    QString url;
    QString title;
    qint64 visits = 1;
    qint64 lastMs = 0; // milliseconds since 1970
};

struct Data
{
    QList<Bookmark> bookmarks;
    QList<Page> history;
    QString error;
};

// One browser profile found on disk.
struct Source
{
    QString id;      // stable within one run: kind + "|" + path
    QString browser; // "Firefox", "Brave", ...
    QString profile; // the profile's name, or "" when the browser has one
    QString kind;    // firefox, chromium, falkon, qutebrowser, epiphany, konqueror
    QString path;    // the profile folder (or the bookmarks file)
    QString dataPath; // a second folder some browsers use (qutebrowser's history)
    bool bookmarks = false;
    bool history = false;
};

// Where to look. home is the home folder (a test passes its own).
QList<Source> findSources(const QString &home);

// The browsers installed here: a program in binDirs (empty: PATH), a Flatpak
// in one of flatpakDirs, or a Snap in snapDir. Only installs whose data
// findSources knows where to look for.
QStringList installedBrowsers(const QStringList &binDirs, const QStringList &flatpakDirs, const QString &snapDir);
// Those of installed with no source found: a browser saves nothing until it
// has been opened, so a just-installed one has nothing to import yet.
QStringList unopenedBrowsers(const QStringList &installed, const QList<Source> &found);

// The newest history entries read from one source.
constexpr int historyLimit = 50000;

Data readSource(const Source &source);
Data readFirefox(const QString &profileDir);
// secrets gives the browser's Safe Storage secrets, for bookmarks that are
// only kept encrypted (SafeStorage::secrets; a test passes made-up ones).
Data readChromium(const QString &profileDir, const std::function<QList<QByteArray>(QString *error)> &secrets = {});
Data readFalkon(const QString &profileDir);
Data readQutebrowser(const QString &configDir, const QString &dataDir);
Data readEpiphany(const QString &dataDir);
// An exported bookmarks file: Netscape HTML (every browser exports it) or XBEL.
Data readBookmarksFile(const QString &file);
// Writes one, in Netscape HTML, that every browser can import. items is what's
// on the bookmarks bar (Store.bookmarkTree): { url, title, added } or
// { name, items }. Returns how many bookmarks are in it, or -1 with *error.
int writeBookmarksFile(const QString &file, const QVariantList &items, QString *error);

struct Written
{
    int bookmarks = 0; // new bookmarks (ones Hermod already had are skipped)
    int history = 0;   // history entries added or merged
    QString error;
};
// Adds data to Hermod's database file (the one Store.qml uses), keeping what
// is there: a page's visit count and last visit become the larger of the two.
// New bookmarks go in topFolder ("From Firefox"; empty: the top), in their
// folders; a folder of the same name there already is used again.
Written write(const QString &databaseFile, const Data &data, bool bookmarks, bool history,
              const QString &topFolder = QString());

} // namespace Import

class Importer : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)

public:
    explicit Importer(QObject *parent = nullptr);
    ~Importer() override;

    void setDatabaseFile(const QString &file) { m_databaseFile = file; }
    bool busy() const { return m_thread != nullptr; }

    // [{ id, browser, profile, bookmarks, history }], found again on each call.
    Q_INVOKABLE QVariantList sources();
    // Browsers installed here with nothing to import yet (never opened).
    Q_INVOKABLE QStringList unopened();
    // Imports in the background; ends with finished.
    Q_INVOKABLE void start(const QString &sourceId, bool bookmarks, bool history);
    // A bookmarks file the user picked (a path or file:// URL).
    Q_INVOKABLE void startFile(const QString &fileOrUrl);
    // Import::writeBookmarksFile: { count } or { error }.
    Q_INVOKABLE QVariantMap exportBookmarks(const QString &fileOrUrl, const QVariantList &items) const;

signals:
    void busyChanged();
    // { name, bookmarks, history, error }
    void finished(const QVariantMap &result);

private:
    void run(const QString &name, std::function<Import::Data()> read, bool bookmarks, bool history);

    QString m_databaseFile;
    QList<Import::Source> m_sources;
    QThread *m_thread = nullptr;
};
