#include "syncplace.h"

#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkCookie>
#include <QNetworkCookieJar>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QXmlStreamReader>

#include "syncdata.h"

namespace {

QString str(const char *s) { return QString::fromLatin1(s); }

bool isOurs(const QString &name)
{
    QString computer, kind;
    return SyncWire::splitName(name, &computer, &kind);
}

// A server's cookies are of no use here.
class NoCookies : public QNetworkCookieJar
{
public:
    using QNetworkCookieJar::QNetworkCookieJar;
    QList<QNetworkCookie> cookiesForUrl(const QUrl &) const override { return {}; }
    bool setCookiesFromUrl(const QList<QNetworkCookie> &, const QUrl &) override { return false; }
};

} // namespace

std::unique_ptr<SyncPlace> SyncPlace::make(const Settings &settings, QString *problem)
{
    if (settings.kind == QLatin1String("folder")) {
        QString folder = settings.address;
        if (folder.startsWith(QLatin1String("file:")))
            folder = QUrl(folder).toLocalFile();
        if (folder.startsWith(QLatin1String("~/")))
            folder = QDir::homePath() + folder.mid(1);
        if (!QDir::isAbsolutePath(folder)) {
            *problem = str("Choose a folder first.");
            return nullptr;
        }
        return std::make_unique<FolderPlace>(QDir::cleanPath(folder));
    }
    const QUrl url = DavPlace::whole(settings.address, problem);
    return url.isEmpty() ? nullptr : std::make_unique<DavPlace>(url, settings.user, settings.password);
}

// ---- a folder

SyncPlace::Trouble FolderPlace::look(bool *found)
{
    const QFileInfo info(m_folder);
    if (!info.isDir())
        return { str("That folder isn't there."), true };
    // The folder itself, or the one it's in.
    if (info.fileName() != QLatin1String(folderName))
        m_folder += QLatin1Char('/') + str(folderName);
    *found = QFileInfo(m_folder).isDir();
    if (!QFileInfo(*found ? m_folder : info.filePath()).isWritable())
        return { str("Hermod may not write in that folder.") };
    return {};
}

SyncPlace::Trouble FolderPlace::create()
{
    return QDir().mkdir(m_folder) ? Trouble() : Trouble { str("The folder %1 couldn't be made there.").arg(str(folderName)) };
}

SyncPlace::Trouble FolderPlace::list(QList<File> *files)
{
    // It's never made again by itself: a drive that isn't plugged in would
    // get a folder where it belongs.
    if (!QFileInfo(m_folder).isDir()) {
        const QString around = QFileInfo(m_folder).path();
        if (QFileInfo(around).isDir())
            return { str("There's no sync in %1 any more. If you ended it on another computer, stop it here too. If that's a drive, see if it's connected.").arg(around), true };
        return { str("The folder %1 isn't there.").arg(around), true };
    }
    const QDir dir(m_folder);
    if (!QFileInfo(m_folder).isReadable())
        return { str("Hermod may not read the folder %1.").arg(m_folder) };
    const QFileInfoList all = dir.entryInfoList(QDir::Files);
    for (const QFileInfo &f : all)
        if (isOurs(f.fileName()))
            files->append({ f.fileName(), str("%1-%2").arg(f.lastModified().toMSecsSinceEpoch()).arg(f.size()), f.size() });
    return {};
}

SyncPlace::Trouble FolderPlace::get(const QString &name, QByteArray *content)
{
    QFile file(m_folder + QLatin1Char('/') + name);
    if (!file.open(QIODevice::ReadOnly))
        return { str("A file of the sync couldn't be read: %1").arg(file.errorString()), !file.exists() };
    *content = file.readAll();
    return file.error() == QFile::NoError ? Trouble() : Trouble { str("A file of the sync couldn't be read: %1").arg(file.errorString()) };
}

SyncPlace::Trouble FolderPlace::put(const QString &name, const QByteArray &content)
{
    if (!QFileInfo(m_folder).isDir())
        return { str("The folder %1 isn't there.").arg(m_folder), true };
    QSaveFile file(m_folder + QLatin1Char('/') + name);
    // Some network drives can't make the new file beside the old one first.
    file.setDirectWriteFallback(true);
    if (!file.open(QIODevice::WriteOnly) || file.write(content) != content.size() || !file.commit())
        return { str("A file of the sync couldn't be written: %1").arg(file.errorString()) };
    return {};
}

SyncPlace::Trouble FolderPlace::remove(const QString &name)
{
    QFile file(m_folder + QLatin1Char('/') + name);
    if (file.remove() || !file.exists())
        return {};
    return { str("A file of the sync couldn't be deleted: %1").arg(file.errorString()) };
}

SyncPlace::Trouble FolderPlace::removeAll()
{
    QDir().rmdir(m_folder); // only if it's empty
    return {};
}

// ---- a WebDAV server

DavPlace::DavPlace(const QUrl &url, const QString &user, const QString &password)
    : m_url(url), m_user(user), m_password(password), m_network(new QNetworkAccessManager)
{
    m_network->setCookieJar(new NoCookies(m_network.get()));
    m_network->setTransferTimeout(30000);
}

DavPlace::~DavPlace() = default;

QUrl DavPlace::whole(const QString &typed, QString *problem)
{
    QString text = typed.trimmed();
    if (text.isEmpty()) {
        *problem = str("Type the server's address first.");
        return {};
    }
    // Some programs show WebDAV addresses their own way.
    for (const auto &[from, to] : { std::pair("davs://", "https://"), std::pair("dav://", "http://"), std::pair("webdavs://", "https://"), std::pair("webdav://", "http://") })
        if (text.startsWith(QLatin1String(from), Qt::CaseInsensitive))
            text = str(to) + text.mid(int(qstrlen(from)));
    if (!text.contains(QLatin1String("://")))
        text.prepend(QLatin1String("https://"));
    QUrl url(text, QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty() || (url.scheme() != QLatin1String("https") && url.scheme() != QLatin1String("http"))) {
        *problem = str("That isn't an address of a server.");
        return {};
    }
    if (url.scheme() == QLatin1String("http")) {
        // The password would be readable on the way. On one's own network
        // that may be all there is.
        const QHostAddress host(url.host());
        const bool near = url.host() == QLatin1String("localhost") || url.host().endsWith(QLatin1String(".local"))
                || (!host.isNull() && (host.isLoopback() || host.isPrivateUse() || host.isLinkLocal()));
        if (!near) {
            *problem = str("The address has to start with https://. Without it, others could read the server's password.");
            return {};
        }
    }
    url.setUserInfo(QString());
    url.setQuery(QString());
    url.setFragment(QString());
    if (!url.path().endsWith(QLatin1Char('/')))
        url.setPath(url.path() + QLatin1Char('/'));
    return url;
}

QList<SyncPlace::File> DavPlace::parseList(const QByteArray &text, bool *folder)
{
    static const QString dav = QStringLiteral("DAV:");
    QList<File> out;
    *folder = false;
    QXmlStreamReader xml(text);
    File file;
    QString etag, changed;
    bool isFolder = false;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.namespaceUri() != dav)
            continue;
        const auto name = xml.name();
        if (xml.isStartElement()) {
            if (name == QLatin1String("response")) {
                file = {};
                etag.clear();
                changed.clear();
                isFolder = false;
            } else if (name == QLatin1String("href")) {
                const QString path = QUrl(xml.readElementText(QXmlStreamReader::SkipChildElements).trimmed()).path(QUrl::FullyDecoded);
                file.name = path.section(QLatin1Char('/'), -1, -1, QString::SectionSkipEmpty);
            } else if (name == QLatin1String("getetag")) {
                etag = xml.readElementText(QXmlStreamReader::SkipChildElements).trimmed();
            } else if (name == QLatin1String("getlastmodified")) {
                changed = xml.readElementText(QXmlStreamReader::SkipChildElements).trimmed();
            } else if (name == QLatin1String("getcontentlength")) {
                file.size = xml.readElementText(QXmlStreamReader::SkipChildElements).trimmed().toLongLong();
            } else if (name == QLatin1String("collection")) {
                isFolder = true;
            }
        } else if (xml.isEndElement() && name == QLatin1String("response")) {
            if (isFolder) {
                *folder = true;
            } else if (isOurs(file.name)) {
                file.tag = !etag.isEmpty() ? etag : changed + QLatin1Char('-') + QString::number(file.size);
                out.append(file);
            }
        }
    }
    if (xml.hasError())
        *folder = false;
    return out;
}

DavPlace::Answer DavPlace::ask(const QByteArray &method, const QUrl &url, const QByteArray &body, const QByteArray &type)
{
    QNetworkRequest request(url);
    // Only ever to the server that was chosen, so it isn't followed elsewhere.
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    request.setHeader(QNetworkRequest::UserAgentHeader, str("Hermod"));
    if (!m_user.isEmpty())
        request.setRawHeader("Authorization", "Basic " + (m_user + QLatin1Char(':') + m_password).toUtf8().toBase64());
    if (!type.isEmpty())
        request.setHeader(QNetworkRequest::ContentTypeHeader, type);
    if (method == "PROPFIND")
        request.setRawHeader("Depth", "1");

    const std::unique_ptr<QNetworkReply> reply(m_network->sendCustomRequest(request, method, body));
    // The thread being asked to stop ends this loop too.
    QEventLoop loop;
    QObject::connect(reply.get(), &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QObject::connect(reply.get(), &QNetworkReply::downloadProgress, &loop, [&](qint64 so, qint64 all) {
        if (so > SyncWire::largest || all > SyncWire::largest)
            reply->abort();
    });
    if (!reply->isFinished())
        loop.exec();
    Answer out;
    if (!reply->isFinished()) {
        reply->abort();
        out.error = str("Hermod is closing.");
        return out;
    }
    out.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    out.body = reply->readAll();
    out.elsewhere = url.resolved(reply->header(QNetworkRequest::LocationHeader).toUrl());
    if (out.status == 0 || reply->error() == QNetworkReply::OperationCanceledError || reply->error() == QNetworkReply::RemoteHostClosedError) {
        out.status = 0;
        switch (reply->error()) {
        case QNetworkReply::HostNotFoundError: out.error = str("There's no server with that name, or this computer is offline."); break;
        case QNetworkReply::ConnectionRefusedError: out.error = str("The server doesn't answer."); break;
        case QNetworkReply::SslHandshakeFailedError: out.error = str("The server's certificate isn't one this computer trusts."); break;
        case QNetworkReply::OperationCanceledError:
        case QNetworkReply::TimeoutError: out.error = str("The server took too long to answer."); break;
        default: out.error = str("The server can't be reached: %1").arg(reply->errorString());
        }
    }
    return out;
}

SyncPlace::Trouble DavPlace::trouble(const Answer &a)
{
    if (a.status >= 200 && a.status < 300)
        return {};
    if (a.status == 0)
        return { a.error };
    if (a.status == 401)
        return { str("The server doesn't accept that username and password.") };
    if (a.status == 403)
        return { str("The server doesn't allow that there.") };
    if (a.status == 404 || a.status == 409 || a.status == 410)
        return { str("The folder isn't on the server."), true };
    if (a.status == 413 || a.status == 507)
        return { str("There's no room left on the server.") };
    if (a.status == 429)
        return { str("The server wants Hermod to wait for a while.") };
    if (a.status >= 300 && a.status < 400)
        return { str("The server sends Hermod to another address: %1").arg(a.elsewhere.toString(QUrl::RemoveQuery | QUrl::RemoveUserInfo)) };
    return { str("The server answered with an error (%1).").arg(a.status) };
}

QUrl DavPlace::inside(const QString &name) const
{
    QUrl url = m_url;
    url.setPath(m_url.path() + name);
    return url;
}

DavPlace::Answer DavPlace::listAt(const QUrl &url, QList<File> *files, bool *folder)
{
    *folder = false;
    Answer a = ask("PROPFIND", url,
                   "<?xml version=\"1.0\" encoding=\"utf-8\"?><propfind xmlns=\"DAV:\"><prop>"
                   "<resourcetype/><getetag/><getlastmodified/><getcontentlength/></prop></propfind>",
                   "application/xml; charset=utf-8");
    if (a.status == 207)
        *files = parseList(a.body, folder);
    return a;
}

SyncPlace::Trouble DavPlace::look(bool *found)
{
    *found = false;
    QList<File> files;
    bool folder = false;
    Answer a = listAt(m_url, &files, &folder);
    if (a.status == 401 || a.status == 0)
        return trouble(a);
    if (!folder && !m_user.isEmpty()) {
        // Nextcloud's and ownCloud's files are further in than the address
        // people know.
        QUrl cloud = m_url;
        QString base = m_url.path();
        if (const qsizetype at = base.indexOf(QLatin1String("/index.php")); at >= 0)
            base = base.left(at + 1);
        if (!base.contains(QLatin1String("/remote.php/"))) {
            cloud.setPath(base + str("remote.php/dav/files/") + m_user + QLatin1Char('/'));
            const Answer other = listAt(cloud, &files, &folder);
            if (folder)
                m_url = cloud;
            else if (other.status == 401)
                a = other;
        }
    }
    if (!folder) {
        Trouble t = trouble(a);
        if (!t.wrong() || a.status == 405 || a.status == 501 || (a.status >= 300 && a.status < 400))
            t.text = str("There's a server there, but not a WebDAV folder. Copy the WebDAV address from its settings.");
        return t;
    }
    if (m_url.path().section(QLatin1Char('/'), -2, -2) == QLatin1String(folderName)) {
        *found = true;
        return {};
    }
    const QUrl own = inside(str(folderName) + QLatin1Char('/'));
    const Answer b = listAt(own, &files, found);
    if (b.status != 404 && !*found)
        return trouble(b).wrong() ? trouble(b) : Trouble { str("The server's answer makes no sense.") };
    m_url = own;
    return {};
}

SyncPlace::Trouble DavPlace::create()
{
    return trouble(ask("MKCOL", m_url));
}

SyncPlace::Trouble DavPlace::list(QList<File> *files)
{
    bool folder = false;
    const Answer a = listAt(m_url, files, &folder);
    const Trouble t = trouble(a);
    if (t.missing)
        return { str("There's no sync on the server any more. If you ended it on another computer, stop it here too."), true };
    return t.wrong() || folder ? t : Trouble { str("The server's answer makes no sense.") };
}

SyncPlace::Trouble DavPlace::get(const QString &name, QByteArray *content)
{
    const Answer a = ask("GET", inside(name));
    *content = a.body;
    return trouble(a);
}

SyncPlace::Trouble DavPlace::put(const QString &name, const QByteArray &content)
{
    return trouble(ask("PUT", inside(name), content, "application/octet-stream"));
}

SyncPlace::Trouble DavPlace::remove(const QString &name)
{
    const Trouble t = trouble(ask("DELETE", inside(name)));
    return t.missing ? Trouble() : t;
}

SyncPlace::Trouble DavPlace::removeAll()
{
    // Deleting a folder on a server takes what's in it along: only if there's
    // nothing that isn't Hermod's.
    const Answer a = ask("PROPFIND", m_url, {}, {});
    QXmlStreamReader xml(a.body);
    int entries = 0;
    while (!xml.atEnd())
        if (xml.readNext() == QXmlStreamReader::StartElement && xml.namespaceUri() == QLatin1String("DAV:") && xml.name() == QLatin1String("response"))
            ++entries;
    return a.status == 207 && !xml.hasError() && entries == 1 ? trouble(ask("DELETE", m_url)) : Trouble();
}
