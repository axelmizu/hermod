#include "sitedata.h"

#include <QNetworkCookieJar>
#include <QTimeZone>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QHostAddress>
#include <QProcess>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QUrl>
#include <QWebEngineCookieStore>
#include <QtWebEngineQuick/QQuickWebEngineProfile>

#include <libpsl.h>

SiteData::SiteData(QObject *parent)
    : QObject(parent)
{
}

QString SiteData::siteOf(const QString &hostName)
{
    QString host = hostName.toLower();
    if (host.endsWith(QLatin1Char('.')))
        host.chop(1);
    // libpsl reads 127.0.0.1 as a name (site "0.1"): an address is its own site.
    if (host.isEmpty() || !QHostAddress(host).isNull())
        return host;
    const QByteArray ascii = QUrl::toAce(host);
    const char *site = psl_registrable_domain(psl_builtin(), ascii.constData());
    return site ? QUrl::fromAce(QByteArray(site)) : host;
}

bool SiteData::cookieBelongsTo(const QString &cookieDomain, const QString &site)
{
    QString domain = cookieDomain.toLower();
    if (domain.startsWith(QLatin1Char('.')))
        domain.remove(0, 1);
    return !site.isEmpty() && (domain == site || domain.endsWith(QLatin1Char('.') + site));
}

bool SiteData::refuse(bool blocked, bool thirdParty, const QString &firstPartyHost, const QSet<QString> &allowedSites)
{
    return blocked && thirdParty && !allowedSites.contains(siteOf(firstPartyHost));
}

void SiteData::attach(QObject *object)
{
    auto *profile = qobject_cast<QQuickWebEngineProfile *>(object);
    if (!profile || m_cookies.contains(profile))
        return;
    m_cookies.insert(profile, {});
    QWebEngineCookieStore *store = profile->cookieStore();
    // The engine tells of cookies made from now on; the ones from before are
    // in its file (allCookies). Asking for them with loadAllCookies() brings
    // none (Qt 6.12).
    connect(store, &QWebEngineCookieStore::cookieAdded, this, [this, profile](const QNetworkCookie &cookie) {
        auto &list = m_cookies[profile];
        list.removeIf([&cookie](const Made &m) { return m.cookie.hasSameIdentifier(cookie); });
        list.append({ cookie, QDateTime::currentMSecsSinceEpoch() });
        m_gone[profile].remove(cookieKey(cookie));
    });
    connect(store, &QWebEngineCookieStore::cookieRemoved, this, [this, profile](const QNetworkCookie &cookie) {
        m_cookies[profile].removeIf([&cookie](const Made &m) { return m.cookie.hasSameIdentifier(cookie); });
        m_gone[profile].insert(cookieKey(cookie));
    });
    connect(profile, &QObject::destroyed, this, [this, profile] { m_cookies.remove(profile); m_gone.remove(profile); });
    store->setCookieFilter([this](const QWebEngineCookieStore::FilterRequest &request) {
        if (!m_blocked.load(std::memory_order_relaxed) || !request.thirdParty)
            return true;
        QMutexLocker locker(&m_lock);
        return !refuse(true, true, request.firstPartyUrl.host(), m_allowed);
    });
}

void SiteData::setThirdPartyBlocked(bool blocked, const QStringList &allowedSites)
{
    QSet<QString> allowed;
    for (const QString &site : allowedSites)
        if (!site.trimmed().isEmpty())
            allowed.insert(siteOf(site.trimmed()));
    {
        QMutexLocker locker(&m_lock);
        m_allowed = allowed;
    }
    m_blocked.store(blocked, std::memory_order_relaxed);
}

QString SiteData::cookieKey(const QNetworkCookie &cookie)
{
    return cookie.domain().toLower() + QLatin1Char('\n') + QString::fromUtf8(cookie.name()) + QLatin1Char('\n') + cookie.path();
}

bool SiteData::readCookies(const QString &file, QList<Made> *cookies)
{
    const QString connection = QStringLiteral("cookies");
    bool ok = false;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
        db.setDatabaseName(file);
        if (QFile::exists(file) && db.open()) {
            QSqlQuery q(db);
            ok = q.exec(QStringLiteral("SELECT host_key, name, path, is_secure, creation_utc, value, expires_utc FROM cookies"));
            while (ok && q.next()) {
                QNetworkCookie cookie(q.value(1).toString().toUtf8(), q.value(5).toString().toUtf8());
                cookie.setDomain(q.value(0).toString());
                cookie.setPath(q.value(2).toString());
                cookie.setSecure(q.value(3).toBool());
                if (const qint64 expires = q.value(6).toLongLong(); expires > 0)
                    cookie.setExpirationDate(QDateTime::fromMSecsSinceEpoch(expires / 1000 - 11644473600000LL, QTimeZone::UTC));
                // Chromium counts microseconds from 1601.
                cookies->append({ cookie, q.value(4).toLongLong() / 1000 - 11644473600000LL });
            }
        }
    }
    QSqlDatabase::removeDatabase(connection);
    return ok;
}

bool SiteData::allCookies(QQuickWebEngineProfile *profile, QList<Made> *cookies) const
{
    bool ok = true;
    QSet<QString> have;
    if (!profile->isOffTheRecord()) {
        // Read from a copy, made by another process: if Hermod itself opened
        // and closed the file, the engine (in the same process) would lose
        // its lock on it.
        QTemporaryDir folder;
        const QString copy = folder.filePath(QStringLiteral("Cookies"));
        QList<Made> written;
        ok = folder.isValid()
                && QProcess::execute(QStringLiteral("cp"), { QStringLiteral("--"), profile->persistentStoragePath() + QStringLiteral("/Cookies"), copy }) == 0
                && readCookies(copy, &written);
        const QSet<QString> gone = m_gone.value(profile);
        for (const Made &m : std::as_const(written)) {
            const QString key = cookieKey(m.cookie);
            if (gone.contains(key))
                continue; // deleted just now
            have.insert(key);
            cookies->append(m);
        }
    }
    // Cookies that end with the session are never in the file, and new ones
    // only after up to half a minute.
    const QList<Made> since = m_cookies.value(profile);
    for (const Made &m : since)
        if (!have.contains(cookieKey(m.cookie)))
            cookies->append(m);
    return ok;
}

int SiteData::clearCookies(QObject *object, const QString &host)
{
    auto *profile = qobject_cast<QQuickWebEngineProfile *>(object);
    if (!profile || !m_cookies.contains(profile))
        return 0;
    const QString site = siteOf(host);
    int count = 0;
    QList<Made> cookies;
    allCookies(profile, &cookies);
    for (const Made &m : std::as_const(cookies)) {
        if (cookieBelongsTo(m.cookie.domain(), site)) {
            profile->cookieStore()->deleteCookie(m.cookie);
            ++count;
        }
    }
    return count;
}

int SiteData::clearCookiesSince(QObject *object, double since)
{
    auto *profile = qobject_cast<QQuickWebEngineProfile *>(object);
    if (!profile || !m_cookies.contains(profile))
        return -1;
    QList<Made> cookies;
    const bool ok = allCookies(profile, &cookies);
    if (since <= 0) {
        profile->cookieStore()->deleteAllCookies();
        return int(cookies.size());
    }
    if (!ok)
        return -1;
    int count = 0;
    for (const Made &m : std::as_const(cookies)) {
        if (m.time >= qint64(since)) {
            profile->cookieStore()->deleteCookie(m.cookie);
            ++count;
        }
    }
    return count;
}

bool SiteData::isColourStorage(const QString &storageName)
{
    static const QRegularExpression valid(QStringLiteral("^hermod-c-[a-z0-9]{1,24}$"));
    return valid.match(storageName).hasMatch();
}

bool SiteData::removeStorage(QObject *object, const QString &storageName)
{
    auto *profile = qobject_cast<QQuickWebEngineProfile *>(object);
    if (!profile || profile->isOffTheRecord() || !isColourStorage(storageName))
        return false;
    bool ok = true;
    for (const QString &own : { profile->persistentStoragePath(), profile->cachePath() }) {
        QDir dir(own);
        if (own.isEmpty() || !dir.cdUp())
            continue;
        const QString path = dir.filePath(storageName);
        if (QFileInfo(path).isDir() && !QFileInfo(path).isSymLink())
            ok = QDir(path).removeRecursively() && ok;
    }
    return ok;
}

bool SiteData::forgets(const QString &mode, const QSet<QString> &listed, const QString &site)
{
    if (site.isEmpty())
        return false;
    if (mode == QLatin1String("chosen"))
        return listed.contains(site);
    if (mode == QLatin1String("allBut"))
        return !listed.contains(site);
    return false;
}

QList<QNetworkCookie> SiteData::toForget(const QList<QNetworkCookie> &cookies, const QString &mode, const QStringList &listed,
                                         const QStringList &openSites, QStringList *sites)
{
    QSet<QString> list, open;
    for (const QString &s : listed)
        list.insert(siteOf(s.trimmed()));
    for (const QString &s : openSites)
        open.insert(siteOf(s.trimmed()));
    QList<QNetworkCookie> out;
    QSet<QString> gone;
    for (const QNetworkCookie &c : cookies) {
        QString domain = c.domain();
        if (domain.startsWith(QLatin1Char('.')))
            domain.remove(0, 1);
        const QString site = siteOf(domain);
        if (forgets(mode, list, site) && !open.contains(site)) {
            out << c;
            gone.insert(site);
        }
    }
    if (sites) {
        *sites = gone.values();
        sites->sort();
    }
    return out;
}

QStringList SiteData::forgetSites(QObject *object, const QString &mode, const QStringList &listed,
                                  const QStringList &openSites, bool everything)
{
    auto *profile = qobject_cast<QQuickWebEngineProfile *>(object);
    if (!profile || !m_cookies.contains(profile) || profile->isOffTheRecord()
        || (mode != QLatin1String("chosen") && mode != QLatin1String("allBut")))
        return {};
    QList<Made> made;
    if (everything)
        allCookies(profile, &made);
    else
        made = m_cookies.value(profile);
    QList<QNetworkCookie> cookies;
    for (const Made &m : std::as_const(made))
        cookies << m.cookie;
    QStringList sites;
    for (const QNetworkCookie &c : toForget(cookies, mode, listed, openSites, &sites))
        profile->cookieStore()->deleteCookie(c);
    return sites;
}

namespace {
// QNetworkCookieJar knows which cookies go where; its list is protected.
struct Jar : QNetworkCookieJar {
    using QNetworkCookieJar::setAllCookies;
};
}

QString SiteData::headerFor(const QList<Made> &cookies, const QUrl &url)
{
    Jar jar;
    QList<QNetworkCookie> list;
    for (const Made &m : cookies)
        list << m.cookie;
    jar.setAllCookies(list);
    QStringList parts;
    for (const QNetworkCookie &c : jar.cookiesForUrl(url))
        parts << QString::fromUtf8(c.name() + '=' + c.value());
    return parts.join(QLatin1String("; "));
}

QString SiteData::cookieHeader(QObject *object, const QString &address) const
{
    auto *profile = qobject_cast<QQuickWebEngineProfile *>(object);
    if (!profile)
        return QString();
    QList<Made> cookies;
    allCookies(profile, &cookies);
    return headerFor(cookies, QUrl(address));
}
