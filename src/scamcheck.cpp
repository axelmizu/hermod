#include "scamcheck.h"

#include "scamlist.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSaveFile>
#include <QThread>

struct ScamCheck::Source {
    const char *name;
    const char *url;
    ScamList::Kind kind;
    int hours;   // between downloads
    int atLeast; // hosts; fewer means something went wrong on the way
};

const ScamCheck::Source ScamCheck::kSources[2] = {
    { "phishing", "https://raw.githubusercontent.com/Phishing-Database/Phishing.Database/master/phishing-domains-ACTIVE.txt",
      ScamList::Scam, 24, 20000 },
    { "malware", "https://malware-filter.gitlab.io/malware-filter/urlhaus-filter-domains-online.txt",
      ScamList::Malware, 12, 100 },
};

namespace {
constexpr qint64 kLargest = 40 * 1024 * 1024;
qint64 stamp(const QString &file)
{
    const QFileInfo info(file);
    return info.exists() ? info.lastModified().toMSecsSinceEpoch() : 0;
}
} // namespace

ScamCheck::ScamCheck(const QString &dir, QObject *parent)
    : QObject(parent), m_dir(dir)
{
    const QUrl store(qEnvironmentVariable("HERMOD_SCAM_STORE"));
    if (store.host() == QLatin1String("127.0.0.1"))
        m_store = store;
    m_timer.setInterval(3600 * 1000);
    connect(&m_timer, &QTimer::timeout, this, [this]() { update(false); });
}

ScamCheck::~ScamCheck()
{
    if (m_thread) {
        m_thread->wait();
        delete m_thread;
    }
}

QString ScamCheck::path(const Source &s) const { return m_dir + QStringLiteral("/%1.txt").arg(QLatin1String(s.name)); }

QUrl ScamCheck::address(const Source &s) const
{
    return m_store.isEmpty() ? QUrl(QLatin1String(s.url))
                             : m_store.resolved(QUrl(QStringLiteral("/%1.txt").arg(QLatin1String(s.name))));
}

void ScamCheck::setEnabled(bool on)
{
    if (on == m_enabled)
        return;
    m_enabled = on;
    if (on) {
        QDir().mkpath(m_dir);
        loadIfNewer();
        m_timer.start();
        QTimer::singleShot(1000, this, [this]() { update(false); });
    } else {
        m_timer.stop();
        QMutexLocker lock(&m_mutex);
        m_list.reset();
        m_loadedStamp = 0;
    }
    emit changed();
}

int ScamCheck::sites() const
{
    QMutexLocker lock(&m_mutex);
    return m_list ? m_list->size() : 0;
}

double ScamCheck::updated() const
{
    qint64 oldest = 0;
    for (const Source &s : kSources) {
        const qint64 t = stamp(path(s));
        if (t > 0 && (oldest == 0 || t < oldest))
            oldest = t;
    }
    return double(oldest);
}

QString ScamCheck::check(const QString &url) const
{
    if (!m_enabled)
        return QString();
    const QUrl u(url);
    const QString scheme = u.scheme();
    if (scheme != QLatin1String("http") && scheme != QLatin1String("https") && scheme != QLatin1String("ftp"))
        return QString();
    std::shared_ptr<const ScamList> list;
    {
        QMutexLocker lock(&m_mutex);
        // Right after start the lists are still being read (a fraction of a
        // second): wait rather than let the first page through.
        if (!m_list && m_firstLoad)
            m_loaded.wait(&m_mutex, QDeadlineTimer(2000));
        list = m_list;
    }
    if (!list)
        return QString();
    switch (list->find(u.host(QUrl::FullyEncoded))) {
    case ScamList::Scam: return QStringLiteral("scam");
    case ScamList::Malware: return QStringLiteral("malware");
    case ScamList::None: break;
    }
    return QString();
}

void ScamCheck::update(bool force)
{
    if (!m_enabled || m_downloads > 0)
        return;
    loadIfNewer(); // another profile's Hermod may have downloaded them
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (const Source &s : kSources) {
        const qint64 t = stamp(path(s));
        if (force || t == 0 || t > now || now - t > qint64(s.hours) * 3600 * 1000)
            download(s);
    }
}

void ScamCheck::download(const Source &s)
{
    if (!m_network) {
        m_network = new QNetworkAccessManager(this);
        m_network->setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);
    }
    QNetworkRequest request(address(s));
    request.setTransferTimeout(60000);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Hermod/") + QCoreApplication::applicationVersion());
    // Only downloaded again if it changed.
    QFile tag(path(s) + QStringLiteral(".etag"));
    if (QFile::exists(path(s)) && tag.open(QIODevice::ReadOnly))
        request.setRawHeader("If-None-Match", tag.readAll().trimmed());

    QNetworkReply *reply = m_network->get(request);
    if (m_downloads++ == 0)
        emit changed();
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 got, qint64) {
        if (got > kLargest)
            reply->abort();
    });
    const Source *source = &s;
    connect(reply, &QNetworkReply::finished, this, [this, reply, source]() {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QString file = path(*source);
        bool ok = false;
        if (reply->error() == QNetworkReply::NoError && status == 304) {
            QFile f(file); // unchanged: current as of now
            ok = f.open(QIODevice::ReadWrite) && f.setFileTime(QDateTime::currentDateTime(), QFileDevice::FileModificationTime);
        } else if (reply->error() == QNetworkReply::NoError && status == 200) {
            const QByteArray body = reply->readAll();
            // A page of an error or of a hotel's Wi-Fi is no list.
            ScamList counted;
            if (counted.add(body, source->kind) >= (m_store.isEmpty() ? source->atLeast : 1)) {
                QSaveFile f(file);
                ok = f.open(QIODevice::WriteOnly) && f.write(body) == body.size() && f.commit();
                QFile::remove(file + QStringLiteral(".etag"));
                QSaveFile t(file + QStringLiteral(".etag"));
                const QByteArray etag = reply->rawHeader("ETag");
                if (ok && !etag.isEmpty() && t.open(QIODevice::WriteOnly)) {
                    t.write(etag);
                    t.commit();
                }
            } else {
                m_lastError = QStringLiteral("The list of %1 sites was damaged, so Hermod kept the one it had.")
                                      .arg(source->kind == ScamList::Malware ? QStringLiteral("malware") : QStringLiteral("scam"));
            }
        } else {
            m_lastError = QStringLiteral("Couldn't download the lists: %1").arg(reply->errorString());
        }
        if (ok)
            m_lastError.clear();
        if (--m_downloads == 0)
            loadIfNewer();
        emit changed();
    });
}

void ScamCheck::loadIfNewer()
{
    qint64 newest = 0;
    for (const Source &s : kSources)
        newest = qMax(newest, stamp(path(s)));
    if (newest > 0 && newest != m_loadedStamp) {
        m_loadedStamp = newest;
        load();
    }
}

void ScamCheck::load()
{
    if (m_thread) {
        m_loadAgain = true;
        return;
    }
    {
        QMutexLocker lock(&m_mutex);
        m_firstLoad = !m_list;
    }
    m_thread = QThread::create([this]() {
        auto list = std::make_shared<ScamList>();
        QFile known(QStringLiteral(":/scam/wellknown.txt"));
        if (known.open(QIODevice::ReadOnly))
            list->setWellKnown(known.readAll());
        for (const Source &s : kSources) {
            QFile f(path(s));
            if (f.open(QIODevice::ReadOnly))
                list->add(f.readAll(), s.kind);
        }
        list->finish();
        QMutexLocker lock(&m_mutex);
        m_list = list;
        m_firstLoad = false;
        m_loaded.wakeAll();
    });
    connect(m_thread, &QThread::finished, this, [this]() {
        m_thread->deleteLater();
        m_thread = nullptr;
        if (!m_enabled) { // switched off meanwhile
            QMutexLocker lock(&m_mutex);
            m_list.reset();
        }
        emit changed();
        if (m_loadAgain && m_enabled)
            load();
        m_loadAgain = false;
    });
    m_thread->start();
}
