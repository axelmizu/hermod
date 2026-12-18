// Cookies per site: refusing other sites' cookies inside a page
// ("third-party", mostly trackers) and deleting one site's cookies.
#pragma once

#include <QHash>
#include <QList>
#include <QMutex>
#include <QNetworkCookie>
#include <QObject>
#include <QSet>
#include <QStringList>

#include <atomic>

class QQuickWebEngineProfile;

class SiteData : public QObject
{
    Q_OBJECT
public:
    explicit SiteData(QObject *parent = nullptr);

    // Watches this profile's cookies and filters them (call once per profile).
    Q_INVOKABLE void attach(QObject *profile);
    // Other sites' cookies are refused, except inside the sites listed.
    Q_INVOKABLE void setThirdPartyBlocked(bool blocked, const QStringList &allowedSites);
    // Deletes the cookies of host's site (example.com and every
    // sub.example.com) from profile; returns how many.
    Q_INVOKABLE int clearCookies(QObject *profile, const QString &host);
    // The site a host belongs to: its registrable domain (www.bbc.co.uk ->
    // bbc.co.uk); an address or a name without one stays as it is.
    Q_INVOKABLE static QString siteOf(const QString &host);

    // The rules, for tests.
    static bool cookieBelongsTo(const QString &cookieDomain, const QString &site);
    static bool refuse(bool blocked, bool thirdParty, const QString &firstPartyHost, const QSet<QString> &allowedSites);

private:
    QHash<QQuickWebEngineProfile *, QList<QNetworkCookie>> m_cookies;
    std::atomic<bool> m_blocked { true };
    QMutex m_lock; // m_allowed is read from the network side
    QSet<QString> m_allowed;
};
