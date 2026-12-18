// Bookmarks and history from other browsers on this computer: Firefox and
// its relatives, Chrome and the browsers built on Chromium, Falkon,
// qutebrowser, GNOME Web and Konqueror, or any browser's exported bookmarks
// file (HTML or XBEL). Read into Hermod's own database (Store.qml).
#pragma once

#include <functional>

#include <QList>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

class QThread;

namespace Import {

struct Bookmark
{
    QString url;
    QString title;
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

// The newest history entries read from one source.
constexpr int historyLimit = 50000;

Data readSource(const Source &source);
Data readFirefox(const QString &profileDir);
Data readChromium(const QString &profileDir);
Data readFalkon(const QString &profileDir);
Data readQutebrowser(const QString &configDir, const QString &dataDir);
Data readEpiphany(const QString &dataDir);
// An exported bookmarks file: Netscape HTML (every browser exports it) or XBEL.
Data readBookmarksFile(const QString &file);

struct Written
{
    int bookmarks = 0; // new bookmarks (ones Hermod already had are skipped)
    int history = 0;   // history entries added or merged
    QString error;
};
// Adds data to Hermod's database file (the one Store.qml uses), keeping what
// is there: a page's visit count and last visit become the larger of the two.
Written write(const QString &databaseFile, const Data &data, bool bookmarks, bool history);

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
    // Imports in the background; ends with finished.
    Q_INVOKABLE void start(const QString &sourceId, bool bookmarks, bool history);
    // A bookmarks file the user picked (a path or file:// URL).
    Q_INVOKABLE void startFile(const QString &fileOrUrl);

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
