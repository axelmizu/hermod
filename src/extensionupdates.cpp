#include "extensionupdates.h"

#include "netproblem.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QThread>
#include <QtWebEngineCore/qtwebenginecoreglobal.h>

#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <memory>

namespace {

QString str(const char *s) { return QString::fromUtf8(s); }

constexpr qint64 largest = 512LL * 1024 * 1024;

// Both at once, so that there's never a moment without the extension; where
// the file system can't, one after the other.
bool exchange(const QString &a, const QString &b)
{
    const QByteArray one = QFile::encodeName(a), two = QFile::encodeName(b);
    if (renameat2(AT_FDCWD, one.constData(), AT_FDCWD, two.constData(), RENAME_EXCHANGE) == 0)
        return true;
    if (errno != EINVAL && errno != ENOSYS && errno != ENOTSUP)
        return false;
    const QString aside = b + str(".aside");
    QDir(aside).removeRecursively();
    if (!QDir().rename(a, aside))
        return false;
    if (!QDir().rename(b, a)) {
        QDir().rename(aside, a);
        return false;
    }
    return QDir().rename(aside, b);
}

} // namespace

ExtensionUpdates::ExtensionUpdates(const QString &folder, QObject *parent)
    : QObject(parent), m_folder(folder), m_server(str("https://clients2.google.com/service/update2/crx"))
{
    // For the tests: a made-up store on this computer.
    const QUrl store(qEnvironmentVariable("HERMOD_EXTENSION_STORE"));
    if (store.host() == QLatin1String("127.0.0.1")) {
        m_server = store;
        m_testing = true;
        // And the made-up store's key, instead of the Chrome Web Store's.
        const QByteArray key = QByteArray::fromHex(qgetenv("HERMOD_EXTENSION_STORE_KEY"));
        if (key.size() == 32)
            m_storeKey = key;
    }
}

ExtensionUpdates::~ExtensionUpdates()
{
    if (m_thread)
        m_thread->wait();
}

const ExtensionUpdates::Installed *ExtensionUpdates::find(const QString &storeId) const
{
    const auto it = std::find_if(m_installed.begin(), m_installed.end(), [&storeId](const Installed &i) { return i.storeId == storeId; });
    return it == m_installed.end() ? nullptr : &*it;
}

void ExtensionUpdates::setInstalled(const QVariantList &installed)
{
    m_installed.clear();
    // The id becomes a folder's name.
    static const QRegularExpression id(str("\\A[a-p]{32}\\z"));
    for (const QVariant &v : installed) {
        const QVariantMap m = v.toMap();
        if (!id.match(m.value(str("storeId")).toString()).hasMatch())
            continue;
        m_installed.append({ m.value(str("storeId")).toString(), m.value(str("name")).toString(), m.value(str("version")).toString(),
                             m.value(str("path")).toString(), m.value(str("skip")).toString() });
    }
    look();
}

// What's waiting, and is still newer than what's installed.
void ExtensionUpdates::look()
{
    QVariantList ready;
    const QDir dir(m_folder);
    for (const QString &name : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (m_thread && name.endsWith(str(".part")))
            continue; // being unpacked
        const Installed *one = find(name);
        const QJsonObject after = one ? ExtensionPackage::manifestIn(dir.filePath(name)) : QJsonObject();
        const QString version = after.value(str("version")).toString();
        if (version.isEmpty() || version == one->skip || !ExtensionPackage::isNewer(version, one->version)) {
            QDir(dir.filePath(name)).removeRecursively();
            continue;
        }
        ready.append(QVariantMap { { str("storeId"), name }, { str("name"), one->name }, { str("from"), one->version }, { str("version"), version },
                                   { str("rights"), ExtensionPackage::newRights(ExtensionPackage::manifestIn(one->path), after) } });
    }
    if (ready == m_ready)
        return;
    m_ready = ready;
    emit changed();
}

QNetworkReply *ExtensionUpdates::get(const QUrl &url, int timeout)
{
    if (!m_network) {
        m_network = new QNetworkAccessManager(this);
        m_network->setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);
    }
    QNetworkRequest request(url);
    request.setTransferTimeout(timeout);
    QNetworkReply *reply = m_network->get(request);
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 got, qint64) {
        if (got > largest)
            reply->abort();
    });
    return reply;
}

void ExtensionUpdates::check()
{
    if (m_busy)
        return;
    m_failed.clear();
    if (m_installed.isEmpty())
        return finish(QString());
    m_busy = true;
    emit changed();
    // As Chrome asks: which ones there are, and their versions.
    QString query = str("response=updatecheck&acceptformat=crx3&prodversion=") + QString::fromLatin1(qWebEngineChromiumVersion());
    for (const Installed &i : std::as_const(m_installed))
        query += str("&x=id%3D") + i.storeId + str("%26v%3D") + QString::fromLatin1(QUrl::toPercentEncoding(i.version)) + str("%26uc");
    QUrl url(m_server);
    url.setQuery(query);
    QNetworkReply *reply = get(url, 30000);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError)
            return finish(str("The store can't be reached: %1").arg(netProblem(reply)));
        bool ok = false;
        m_offers = ExtensionPackage::offersIn(reply->readAll(), &ok);
        if (!ok)
            return finish(str("The store's answer can't be read."));
        fetchNext();
    });
}

void ExtensionUpdates::fetchNext()
{
    while (!m_offers.isEmpty()) {
        const ExtensionPackage::Offer offer = m_offers.takeFirst();
        const Installed *one = find(offer.storeId);
        if (!one || offer.version == one->skip || !ExtensionPackage::isNewer(offer.version, one->version)
            || ExtensionPackage::manifestIn(folderOf(offer.storeId)).value(str("version")).toString() == offer.version)
            continue;
        const QString name = one->name;
        const auto failed = [this, name](const QString &problem) {
            m_failed = name + str(" wasn't updated. ") + problem;
            fetchNext();
        };
        if (offer.from.scheme() != QLatin1String("https") && !(m_testing && offer.from.host() == m_server.host()))
            return failed(str("The store sent an address that isn't secure."));
        QNetworkReply *reply = get(offer.from, 60000);
        connect(reply, &QNetworkReply::finished, this, [this, reply, offer, failed] {
            reply->deleteLater();
            if (reply->error() != QNetworkReply::NoError)
                return failed(str("The download failed: %1").arg(netProblem(reply)));
            // Checking and unpacking take a moment with large ones.
            auto problem = std::make_shared<QString>();
            m_thread = QThread::create([problem, offer, storeKey = m_storeKey, crx = reply->readAll(), part = folderOf(offer.storeId) + str(".part"), whole = folderOf(offer.storeId)] {
                qint64 zip = 0;
                if (!offer.sha256.isEmpty() && QCryptographicHash::hash(crx, QCryptographicHash::Sha256).toHex() != offer.sha256)
                    *problem = str("The download was damaged.");
                else
                    *problem = ExtensionPackage::verify(crx, offer.storeId, &zip, storeKey);
                if (!problem->isEmpty())
                    return;
                QDir(part).removeRecursively();
                *problem = ExtensionPackage::unpack(QByteArray::fromRawData(crx.constData() + zip, crx.size() - zip), part);
                if (problem->isEmpty()) {
                    const QJsonObject manifest = ExtensionPackage::manifestIn(part);
                    if (manifest.isEmpty())
                        *problem = str("The extension's file is damaged.");
                    else if (manifest.value(str("version")).toString() != offer.version)
                        *problem = str("The store sent another version than it said.");
                    else if (manifest.value(str("manifest_version")).toInt() != 3)
                        *problem = str("The new version is made for another system than Hermod's.");
                    QDir(whole).removeRecursively();
                    if (problem->isEmpty() && !QDir().rename(part, whole))
                        *problem = str("Its files can't be written.");
                }
                QDir(part).removeRecursively();
            });
            connect(m_thread, &QThread::finished, this, [this, problem, failed] {
                m_thread->deleteLater();
                m_thread = nullptr;
                if (!problem->isEmpty())
                    return failed(*problem);
                look();
                fetchNext();
            });
            m_thread->start();
        });
        return;
    }
    finish(m_failed);
}

void ExtensionUpdates::finish(const QString &problem)
{
    m_busy = false;
    m_problem = problem;
    emit changed();
    emit checked(problem.isEmpty());
}

bool ExtensionUpdates::swap(const QString &storeId)
{
    const Installed *one = find(storeId);
    return one && QFileInfo::exists(one->path + str("/manifest.json")) && QFileInfo::exists(folderOf(storeId) + str("/manifest.json"))
            && exchange(one->path, folderOf(storeId));
}

void ExtensionUpdates::drop(const QString &storeId)
{
    if (!storeId.isEmpty())
        QDir(folderOf(storeId)).removeRecursively();
    look();
}
