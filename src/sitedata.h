// Cookies per site: refusing other sites' cookies inside a page
// ("third-party", mostly trackers), deleting one site's cookies, and
// forgetting the sites left (Prefs.forgetSites).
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
    // Deletes the cookies made at or after since (ms since 1970; 0: all of
    // them) and returns how many, or -1 if their times can't be read.
    Q_INVOKABLE int clearCookiesSince(QObject *profile, double since);
    // The Cookie header a request to `address` would carry from `profile`
    // (continuing a download outside the engine). Expired ones are left out.
    Q_INVOKABLE QString cookieHeader(QObject *profile, const QString &address) const;
    // Forgetting sites when their last tab closes: in mode "chosen" the
    // sites listed, in "allBut" every site but those ("off": none). Deletes
    // the cookies of those that aren't in openSites (sites a tab of this
    // profile still shows) and returns the sites whose cookies went.
    // everything: also the cookies from before this run (in the engine's
    // file: at the start, or after the choice changed); otherwise only those
    // made since.
    Q_INVOKABLE QStringList forgetSites(QObject *profile, const QString &mode, const QStringList &listed,
                                        const QStringList &openSites, bool everything);
    // Removes what a profile named storageName (a colour's, hermod-c-...)
    // keeps on disk: its folders beside those of profile (Hermod's own). Only
    // while no profile of that name is in use, so at the start.
    Q_INVOKABLE bool removeStorage(QObject *profile, const QString &storageName);
    static bool isColourStorage(const QString &storageName);
    // A cookie and when it was made, ms since 1970.
    struct Made { QNetworkCookie cookie; qint64 time; };
    // The header for `url` from these cookies, by domain, path and https.
    static QString headerFor(const QList<Made> &cookies, const QUrl &url);
    // The cookies in a copy of Chromium's cookie file. False if it can't be read.
    static bool readCookies(const QString &file, QList<Made> *cookies);
    static QString cookieKey(const QNetworkCookie &cookie);
    // The site a host belongs to: its registrable domain (www.bbc.co.uk ->
    // bbc.co.uk); an address or a name without one stays as it is.
    Q_INVOKABLE static QString siteOf(const QString &host);

    // The rules, for tests.
    static bool cookieBelongsTo(const QString &cookieDomain, const QString &site);
    static bool refuse(bool blocked, bool thirdParty, const QString &firstPartyHost, const QSet<QString> &allowedSites);
    static bool forgets(const QString &mode, const QSet<QString> &listed, const QString &site);
    // The cookies of those sites, and the sites.
    static QList<QNetworkCookie> toForget(const QList<QNetworkCookie> &cookies, const QString &mode, const QStringList &listed,
                                          const QStringList &openSites, QStringList *sites = nullptr);

private:
    bool allCookies(QQuickWebEngineProfile *profile, QList<Made> *cookies) const;

    // Cookies made, and the keys of those deleted, since Hermod started.
    QHash<QQuickWebEngineProfile *, QList<Made>> m_cookies;
    QHash<QQuickWebEngineProfile *, QSet<QString>> m_gone;
    std::atomic<bool> m_blocked { true };
    QMutex m_lock; // m_allowed is read from the network side
    QSet<QString> m_allowed;
};
