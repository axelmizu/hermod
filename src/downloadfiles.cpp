#include "downloadfiles.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QTemporaryFile>
#include <cerrno>
#include <unistd.h>

namespace {
bool debug() { return qEnvironmentVariableIntValue("HERMOD_DEBUG_CONSOLE") > 0; }
}

DownloadFiles::DownloadFiles(QObject *parent)
    : QObject(parent)
    , m_net(new QNetworkAccessManager(this))
{
    m_net->setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);
}

DownloadFiles::~DownloadFiles()
{
    // Quitting while continuing one: what it has stays for next time.
    for (Job *job : std::as_const(m_jobs)) {
        if (job->reply) {
            job->reply->disconnect(this);
            job->reply->abort();
        }
        delete job->file;
        delete job;
    }
}

qint64 DownloadFiles::keep(const QString &path)
{
    const QString source = inProgressPath(path);
    const QString target = keptPath(path);
    if (!QFileInfo::exists(source))
        return -1;
    QFile::remove(target);
    if (::link(QFile::encodeName(source).constData(), QFile::encodeName(target).constData()) != 0) {
        // A file system without hard links: a copy, then.
        if (!QFile::copy(source, target))
            return -1;
    }
    return QFileInfo(target).size();
}

qint64 DownloadFiles::kept(const QString &path)
{
    const QString target = keptPath(path);
    if (!QFileInfo::exists(target) && QFileInfo::exists(inProgressPath(path)))
        QFile::rename(inProgressPath(path), target); // left behind by a crash
    return QFileInfo::exists(target) ? QFileInfo(target).size() : -1;
}

void DownloadFiles::forget(const QString &path)
{
    QFile::remove(keptPath(path));
}

QString DownloadFiles::folderProblem(const QString &folder) const
{
    const QFileInfo info(folder);
    if (!info.exists() || !info.isDir())
        return QStringLiteral("missing");
    if (::access(QFile::encodeName(folder).constData(), W_OK | X_OK) != 0)
        return QStringLiteral("unwritable");
    return QString();
}

QString DownloadFiles::uniquePath(const QString &path) const
{
    auto taken = [](const QString &p) {
        return QFileInfo::exists(p) || QFileInfo::exists(inProgressPath(p)) || QFileInfo::exists(keptPath(p));
    };
    if (!taken(path))
        return path;
    const QFileInfo info(path);
    QString base = info.completeBaseName(), suffix = info.suffix();
    // "archive.tar.gz" keeps its two endings together.
    if (base.endsWith(QLatin1String(".tar"))) {
        base.chop(4);
        suffix.prepend(QLatin1String("tar."));
    }
    for (int n = 2; n < 10000; ++n) {
        const QString name = suffix.isEmpty() ? QStringLiteral("%1 (%2)").arg(base).arg(n)
                                              : QStringLiteral("%1 (%2).%3").arg(base).arg(n).arg(suffix);
        const QString candidate = info.dir().filePath(name);
        if (!taken(candidate))
            return candidate;
    }
    return path;
}

QString DownloadFiles::move(const QString &from, const QString &to) const
{
    if (from == to)
        return QString();
    if (!QFileInfo::exists(from))
        return QStringLiteral("The downloaded file isn't there any more");
    if (QFileInfo::exists(to) && !QFile::remove(to))
        return QStringLiteral("There's a file by that name that can't be replaced");
    // To another drive QFile copies, then deletes the first one.
    QFile file(from);
    if (!file.rename(to))
        return file.error() == QFileDevice::ResourceError ? QStringLiteral("The disk is full")
                                                           : QStringLiteral("It couldn't be moved there");
    return QString();
}

bool DownloadFiles::parseContentRange(const QByteArray &value, qint64 *start, qint64 *total)
{
    static const QRegularExpression form(QStringLiteral("^bytes\\s+(\\d+)-(\\d+)/(\\d+|\\*)$"));
    const QRegularExpressionMatch m = form.match(QString::fromLatin1(value.trimmed()));
    if (!m.hasMatch())
        return false;
    *start = m.captured(1).toLongLong();
    *total = m.captured(3) == QLatin1String("*") ? -1 : m.captured(3).toLongLong();
    return true;
}

int DownloadFiles::resume(const QVariantMap &options)
{
    auto *job = new Job;
    job->id = m_next++;
    job->url = QUrl(options.value(QStringLiteral("url")).toString());
    job->path = options.value(QStringLiteral("path")).toString();
    job->total = options.value(QStringLiteral("total")).toLongLong();
    job->headers = options;
    m_jobs.insert(job->id, job);
    kept(job->path); // a .download from a crash becomes the .part
    QMetaObject::invokeMethod(this, [this, id = job->id] {
        if (Job *j = m_jobs.value(id))
            request(j);
    }, Qt::QueuedConnection);
    return job->id;
}

void DownloadFiles::request(Job *job)
{
    const QString part = keptPath(job->path);
    delete job->file;
    job->file = new QFile(part);
    job->received = job->fromStart ? 0 : qMax<qint64>(0, QFileInfo(part).size());
    job->tail.clear();
    job->comparing = 0;
    QNetworkRequest request(job->url);
    request.setRawHeader("Accept-Encoding", "identity"); // byte ranges of the file itself
    const QString agent = job->headers.value(QStringLiteral("userAgent")).toString();
    if (!agent.isEmpty())
        request.setHeader(QNetworkRequest::UserAgentHeader, agent);
    const QString cookies = job->headers.value(QStringLiteral("cookies")).toString();
    if (!cookies.isEmpty())
        request.setRawHeader("Cookie", cookies.toUtf8());
    const QString referrer = job->headers.value(QStringLiteral("referrer")).toString();
    if (!referrer.isEmpty())
        request.setRawHeader("Referer", referrer.toUtf8());
    if (job->received > 0) {
        const qint64 from = qMax<qint64>(0, job->received - overlap);
        QFile reading(part);
        if (reading.open(QIODevice::ReadOnly) && reading.seek(from))
            job->tail = reading.read(job->received - from);
        if (job->tail.size() != job->received - from) {
            job->fromStart = true;
            job->received = 0;
            job->tail.clear();
        } else {
            request.setRawHeader("Range", "bytes=" + QByteArray::number(from) + '-');
        }
    }
    if (debug())
        qInfo().noquote() << "[downloads] continuing" << job->url.toString() << "from" << job->received
                          << (job->tail.isEmpty() ? "" : "comparing the last bytes");
    job->reply = m_net->get(request);
    QNetworkReply *reply = job->reply;
    connect(reply, &QNetworkReply::metaDataChanged, this, [this, id = job->id, reply] {
        Job *j = m_jobs.value(id);
        if (j && j->reply == reply)
            started(j);
    });
    connect(reply, &QIODevice::readyRead, this, [this, id = job->id, reply] {
        Job *j = m_jobs.value(id);
        if (j && j->reply == reply)
            arrived(j);
    });
    connect(reply, &QNetworkReply::finished, this, [this, id = job->id, reply] {
        reply->deleteLater();
        Job *j = m_jobs.value(id);
        if (j && j->reply == reply)
            ended(j);
    });
}

// What the site answers, before the file's bytes.
void DownloadFiles::started(Job *job)
{
    QNetworkReply *reply = job->reply;
    if (job->file->isOpen())
        return;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status >= 300 && status < 400)
        return; // a redirect is followed
    if (status == 206 && !job->tail.isEmpty()) {
        qint64 start = 0, total = 0;
        const qint64 from = job->received - job->tail.size();
        if (!parseContentRange(reply->rawHeader("Content-Range"), &start, &total) || start != from
            || (job->total > 0 && total > 0 && total != job->total)) {
            restart(job);
            return;
        }
        if (total > 0)
            job->total = total;
        job->comparing = job->tail.size();
        if (!job->file->open(QIODevice::ReadWrite)) {
            fail(job, QStringLiteral("The file couldn't be written"));
            return;
        }
        job->file->resize(job->received);
        job->file->seek(job->received);
        return;
    }
    if (status == 200) {
        // From the start: the site doesn't send parts, or it was asked for all.
        // A web page instead of a file that isn't one is a site asking to sign in.
        const QString type = reply->header(QNetworkRequest::ContentTypeHeader).toString();
        if (type.startsWith(QLatin1String("text/html")) && !job->path.endsWith(QLatin1String(".html"))
            && !job->path.endsWith(QLatin1String(".htm"))) {
            fail(job, QStringLiteral("The site sent a page instead of the file: download it again from the page"));
            return;
        }
        const qint64 length = reply->header(QNetworkRequest::ContentLengthHeader).toLongLong();
        if (length > 0)
            job->total = length;
        job->received = 0;
        job->tail.clear();
        if (!job->file->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            fail(job, QStringLiteral("The file couldn't be written"));
            return;
        }
        return;
    }
    if (status == 416 && job->total > 0 && job->received >= job->total) {
        return; // all of it was there already: ended() finishes it
    }
    if (status == 416) {
        restart(job);
        return;
    }
    if (status == 401 || status == 403)
        fail(job, QStringLiteral("The site refused to send it: download it again from the page"));
    else if (status == 404 || status == 410)
        fail(job, QStringLiteral("The site doesn't have the file any more"));
    else if (status != 0)
        fail(job, QStringLiteral("The site answered with an error (%1)").arg(status));
}

void DownloadFiles::arrived(Job *job)
{
    if (!job->file || !job->file->isOpen())
        return;
    QByteArray data = job->reply->readAll();
    if (job->comparing > 0) {
        const qint64 at = job->tail.size() - job->comparing;
        const qint64 n = qMin<qint64>(job->comparing, data.size());
        if (QByteArrayView(data).first(n) != QByteArrayView(job->tail).sliced(at, n)) {
            if (debug())
                qInfo().noquote() << "[downloads] the file changed on the site:" << job->url.toString();
            restart(job);
            return;
        }
        job->comparing -= n;
        data.remove(0, n);
    }
    if (data.isEmpty())
        return;
    if (job->file->write(data) != data.size()) {
        fail(job, errno == ENOSPC || job->file->error() == QFileDevice::ResourceError
                     ? QStringLiteral("The disk is full") : QStringLiteral("The file couldn't be written"));
        return;
    }
    job->received += data.size();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - job->lastTold >= 200) {
        job->lastTold = now;
        emit progress(job->id, job->received, job->total);
    }
}

void DownloadFiles::ended(Job *job)
{
    QNetworkReply *reply = job->reply;
    job->reply = nullptr;
    if (reply->error() != QNetworkReply::NoError && reply->error() != QNetworkReply::OperationCanceledError) {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status != 416) {
            if (job->file && job->file->isOpen())
                job->file->close();
            fail(job, status >= 400 ? QStringLiteral("The site answered with an error (%1)").arg(status)
                                    : QStringLiteral("The connection was lost"));
            return;
        }
    }
    if (job->file && job->file->isOpen()) {
        job->file->flush();
        job->file->close();
    }
    if (job->comparing > 0 || (job->total > 0 && job->received < job->total)) {
        fail(job, QStringLiteral("The site stopped sending it"));
        return;
    }
    // Its own .part doesn't count; a file that has come by that name meanwhile does.
    const QString where = QFileInfo::exists(job->path) ? uniquePath(job->path) : job->path;
    if (!QFile::rename(keptPath(job->path), where)) {
        fail(job, QStringLiteral("The finished file couldn't be named"));
        return;
    }
    emit progress(job->id, job->received, job->total);
    if (debug())
        qInfo().noquote() << "[downloads] continued to the end:" << where << job->received;
    const int id = job->id;
    drop(job);
    emit finished(id, where);
}

// The kept bytes aren't the start of the file the site has now.
void DownloadFiles::restart(Job *job)
{
    if (job->reply) {
        job->reply->disconnect(this);
        job->reply->abort();
        job->reply->deleteLater();
        job->reply = nullptr;
    }
    if (job->file)
        job->file->close();
    QFile::remove(keptPath(job->path));
    job->fromStart = true;
    emit restarted(job->id);
    request(job);
}

void DownloadFiles::fail(Job *job, const QString &reason)
{
    if (job->reply) {
        job->reply->disconnect(this);
        job->reply->abort();
        job->reply->deleteLater();
        job->reply = nullptr;
    }
    if (job->file && job->file->isOpen())
        job->file->close();
    const qint64 left = QFileInfo::exists(keptPath(job->path)) ? QFileInfo(keptPath(job->path)).size() : 0;
    if (debug())
        qInfo().noquote() << "[downloads] couldn't continue" << job->url.toString() << reason << "kept" << left;
    const int id = job->id;
    drop(job);
    emit failed(id, reason, left);
}

void DownloadFiles::stop(int id, bool keepPart)
{
    Job *job = m_jobs.value(id);
    if (!job)
        return;
    if (job->reply) {
        job->reply->disconnect(this);
        job->reply->abort();
        job->reply->deleteLater();
        job->reply = nullptr;
    }
    if (job->file && job->file->isOpen()) {
        job->file->flush();
        job->file->close();
    }
    if (!keepPart)
        QFile::remove(keptPath(job->path));
    drop(job);
}

void DownloadFiles::drop(Job *job)
{
    m_jobs.remove(job->id);
    delete job->file;
    delete job;
}
