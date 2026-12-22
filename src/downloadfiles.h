#pragma once

#include <QHash>
#include <QObject>
#include <QUrl>
#include <QVariantMap>

class QFile;
class QNetworkAccessManager;
class QNetworkReply;

// The files of downloads, around what the engine does itself.
//
// The engine writes a download that hasn't ended next to where it goes, as
// NAME.download, and deletes that when Hermod quits. keep() makes a second
// name for it first, NAME.part (a hard link: nothing is copied), and resume()
// continues from there after a restart: it asks the site for the rest, from
// a little before the end of what is kept, and checks that the bytes it gets
// again are the same, so a file that has changed on the site meanwhile is
// fetched from the start instead of being joined to the old one.
//
// Also: whether a folder can take downloads, a name that isn't taken, and
// moving a finished download to where it was asked to go.
class DownloadFiles : public QObject
{
    Q_OBJECT
public:
    explicit DownloadFiles(QObject *parent = nullptr);
    ~DownloadFiles() override;

    static QString inProgressPath(const QString &path) { return path + QStringLiteral(".download"); }
    static QString keptPath(const QString &path) { return path + QStringLiteral(".part"); }

    // At quit: a second name for what the engine has of the unfinished
    // download that goes to `path`. The bytes kept, or -1 if there's nothing.
    Q_INVOKABLE qint64 keep(const QString &path);
    // What is kept for `path`: a .part, or a .download that a crash left
    // behind (then renamed to .part). -1 if nothing.
    Q_INVOKABLE qint64 kept(const QString &path);
    // Deletes what is kept for `path`.
    Q_INVOKABLE void forget(const QString &path);

    // "" if downloads can go in `folder`, else "missing" or "unwritable".
    Q_INVOKABLE QString folderProblem(const QString &folder) const;
    // `path`, or "name (2).ext" and so on if it's taken.
    Q_INVOKABLE QString uniquePath(const QString &path) const;
    // Moves a finished download; replaces what's at `to` (the file chooser
    // asked about that). "" if done, else what went wrong.
    Q_INVOKABLE QString move(const QString &from, const QString &to) const;

    // Continues the download to job.path from what is kept: url, path, total
    // (0 if not known), userAgent, cookies (a Cookie header), referrer.
    // Returns its number; progress, then finished or failed follow.
    Q_INVOKABLE int resume(const QVariantMap &job);
    // Stops one: keeps what it has (pausing) or deletes it (cancelling).
    Q_INVOKABLE void stop(int id, bool keepPart);

    // The overlap asked for again, to see that the file is still the same.
    static constexpr qint64 overlap = 64 * 1024;
    // "bytes 100-199/1000" -> start 100, total 1000 (-1 if "*"). False if not that.
    static bool parseContentRange(const QByteArray &value, qint64 *start, qint64 *total);

signals:
    void progress(int id, qint64 received, qint64 total);
    // Done: where the file is.
    void finished(int id, const QString &path);
    // Stopped by a problem; `kept` bytes stay for another try.
    void failed(int id, const QString &reason, qint64 kept);
    // The file had changed on the site: it's fetched from the start.
    void restarted(int id);

private:
    struct Job {
        int id = 0;
        QUrl url;
        QString path;
        QVariantMap headers;
        qint64 total = 0;
        qint64 received = 0;     // in the .part
        QByteArray tail;         // its last bytes, to compare with what comes again
        qint64 comparing = 0;    // bytes of `tail` not compared yet
        bool fromStart = false;
        QNetworkReply *reply = nullptr;
        QFile *file = nullptr;
        qint64 lastTold = 0;
    };
    void request(Job *job);
    void started(Job *job);
    void arrived(Job *job);
    void ended(Job *job);
    void restart(Job *job);
    void fail(Job *job, const QString &reason);
    void drop(Job *job);

    QNetworkAccessManager *m_net = nullptr;
    QHash<int, Job *> m_jobs;
    int m_next = 1;
};
