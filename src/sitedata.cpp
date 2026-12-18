#include "sitedata.h"

#include <QHostAddress>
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
    connect(store, &QWebEngineCookieStore::cookieAdded, this, [this, profile](const QNetworkCookie &cookie) {
        auto &list = m_cookies[profile];
        list.removeIf([&cookie](const QNetworkCookie &c) { return c.hasSameIdentifier(cookie); });
        list.append(cookie);
    });
    connect(store, &QWebEngineCookieStore::cookieRemoved, this, [this, profile](const QNetworkCookie &cookie) {
        m_cookies[profile].removeIf([&cookie](const QNetworkCookie &c) { return c.hasSameIdentifier(cookie); });
    });
    connect(profile, &QObject::destroyed, this, [this, profile] { m_cookies.remove(profile); });
    store->setCookieFilter([this](const QWebEngineCookieStore::FilterRequest &request) {
        if (!m_blocked.load(std::memory_order_relaxed) || !request.thirdParty)
            return true;
        QMutexLocker locker(&m_lock);
        return !refuse(true, true, request.firstPartyUrl.host(), m_allowed);
    });
    store->loadAllCookies();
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

int SiteData::clearCookies(QObject *object, const QString &host)
{
    auto *profile = qobject_cast<QQuickWebEngineProfile *>(object);
    if (!profile || !m_cookies.contains(profile))
        return 0;
    const QString site = siteOf(host);
    int count = 0;
    const QList<QNetworkCookie> cookies = m_cookies.value(profile);
    for (const QNetworkCookie &cookie : cookies) {
        if (cookieBelongsTo(cookie.domain(), site)) {
            profile->cookieStore()->deleteCookie(cookie);
            ++count;
        }
    }
    return count;
}
