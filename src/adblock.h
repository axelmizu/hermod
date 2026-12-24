// Hermod's built-in ad blocking, with AdGuard's filter lists.
//
// Network rules ("||ads.example.com^$third-party") are checked for every
// request through Qt WebEngine's request interceptor; element hiding rules
// ("example.com##.ad-banner") become a style sheet the pages get as they
// load (see cosmeticScript). Rules that need AdGuard's own scripts
// (scriptlets, redirects, HTML filtering) are not supported. It also takes
// tracking parameters out of the addresses tabs open (LinkCleaner, with
// AdGuard's URL Tracking filter), even with ad blocking off.
#pragma once

#include <QDateTime>
#include <QHash>
#include <QMutex>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QWaitCondition>
#include <QtWebEngineCore/QWebEngineUrlRequestInterceptor>

#include <atomic>
#include <memory>

class QNetworkAccessManager;
class QThread;
class FilterEngine;
class LinkCleaner;

class AdBlocker : public QWebEngineUrlRequestInterceptor
{
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
    // [{ id, name, description, enabled, updated (ms since 1970, 0: never), rules }]
    Q_PROPERTY(QVariantList lists READ lists NOTIFY listsChanged)
    Q_PROPERTY(QStringList allowedSites READ allowedSites NOTIFY allowedSitesChanged)
    Q_PROPERTY(bool updating READ updating NOTIFY updatingChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY engineChanged)
    Q_PROPERTY(int networkRules READ networkRules NOTIFY engineChanged)
    Q_PROPERTY(int hidingRules READ hidingRules NOTIFY engineChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY listsChanged)
    // Raised (at most a few times a second) when blocked counts change.
    Q_PROPERTY(int countsVersion READ countsVersion NOTIFY countsChanged)
    // Taking tracking out of links: rules read, and when the list was last
    // downloaded (ms since 1970, 0: never).
    Q_PROPERTY(int linkRules READ linkRules NOTIFY engineChanged)
    Q_PROPERTY(double linksUpdated READ linksUpdated NOTIFY listsChanged)
    // Parts of pages the user hid (Tab's picker), by site: [{ site, selector,
    // label, added (ms since 1970) }], newest first.
    Q_PROPERTY(QVariantList hidden READ hidden NOTIFY hiddenChanged)

public:
    explicit AdBlocker(QObject *parent = nullptr);
    ~AdBlocker() override;

    void interceptRequest(QWebEngineUrlRequestInfo &info) override;

    bool enabled() const { return m_enabled; }
    void setEnabled(bool on);
    QVariantList lists() const;
    QStringList allowedSites() const;
    bool updating() const { return m_downloads > 0; }
    bool ready() const;
    int networkRules() const;
    int hidingRules() const;
    QString lastError() const { return m_lastError; }
    int countsVersion() const { return m_countsVersion; }
    int linkRules() const;
    double linksUpdated() const;
    QVariantList hidden() const;

    // Block requests of this browser profile (a QML WebEngineProfile).
    Q_INVOKABLE void attach(QObject *profile);
    Q_INVOKABLE void setListEnabled(int id, bool on);
    Q_INVOKABLE void updateNow();
    // Sites where the user switched ad blocking off (by host, with subdomains).
    Q_INVOKABLE bool isSiteAllowed(const QString &url) const;
    Q_INVOKABLE void setSiteAllowed(const QString &urlOrHost, bool allowed);
    // Global Privacy Control: every request says "Sec-GPC: 1" (the request
    // interceptor is AdBlock's; a profile has only one).
    Q_INVOKABLE void setGpc(bool on) { m_gpc.store(on, std::memory_order_relaxed); }
    // Requests blocked for the page at pageUrl since it last started loading.
    Q_INVOKABLE int blockedCount(const QString &pageUrl) const;
    Q_INVOKABLE void resetCount(const QString &pageUrl);
    // JavaScript that hides the ad boxes of pageUrl, for the page's isolated
    // world at document creation; empty when there is nothing to hide.
    Q_INVOKABLE QString cosmeticScript(const QString &pageUrl) const;

    // Tracking taken out of addresses opened in tabs (not of forms), except
    // on the sites listed (registrable domains): links to them stay whole.
    Q_INVOKABLE void setCleanLinks(bool on, const QStringList &keepSites);
    // address without its tracking parameters, for copying a link; and
    // for a redirect a tab is sent (Tab opens that address instead).
    Q_INVOKABLE QString cleanLink(const QString &address) const;
    Q_INVOKABLE QString cleanRedirect(const QString &address);
    // What was taken out of the address of the page at pageUrl when it
    // opened, and the address as it was (empty if nothing was).
    Q_INVOKABLE QStringList removedFrom(const QString &pageUrl) const;
    Q_INVOKABLE QString originalOf(const QString &pageUrl) const;

    // Hiding parts of pages for good, on the page's site (its name without
    // "www.", and the names under it). Whatever ad blocking does, these
    // stay hidden: the user chose each one.
    Q_INVOKABLE void hide(const QString &pageUrl, const QString &selector, const QString &label);
    Q_INVOKABLE void unhide(const QString &site, const QString &selector);
    Q_INVOKABLE QVariantList hiddenOn(const QString &pageUrl) const;
    Q_INVOKABLE QString siteOfPage(const QString &pageUrl) const;
    // JavaScript that hides them, for the page's isolated world; run again
    // it changes what's hidden. Empty if nothing is, unless evenEmpty.
    Q_INVOKABLE QString hiddenScript(const QString &pageUrl, bool evenEmpty = false) const;

signals:
    void enabledChanged();
    void listsChanged();
    void allowedSitesChanged();
    void updatingChanged();
    void engineChanged();
    void countsChanged();
    void hiddenChanged();

private:
    void saveSettings() const;
    void rebuild();
    void downloadLists(bool force);
    void download(int id);
    QString listPath(int id) const;
    bool hostAllowed(const QString &host) const;
    std::shared_ptr<const FilterEngine> engine() const;
    quint8 pageFlags(const std::shared_ptr<const FilterEngine> &engine, const QUrl &page) const;
    void cleanNavigation(QWebEngineUrlRequestInfo &info);
    QString cleaned(const QString &address, bool remember);
    bool keepsLinks(const QUrl &url) const;
    QList<int> listsToFetch() const;
    void saveHidden() const;

    bool m_enabled = true;
    std::atomic<bool> m_enabledFlag { true };
    std::atomic<bool> m_gpc { true };
    bool m_cleanLinks = true;
    std::atomic<bool> m_cleanFlag { true };
    QList<int> m_enabledLists;
    QStringList m_allowed;
    QHash<int, qint64> m_updated;
    struct Hidden { QString site, selector, label; qint64 added; };
    QList<Hidden> m_hidden;
    QString m_dir;
    QString m_lastError;
    QNetworkAccessManager *m_network = nullptr;
    int m_downloads = 0;
    bool m_downloadedSomething = false;

    QThread *m_buildThread = nullptr;
    bool m_rebuildPending = false;

    mutable QMutex m_mutex; // guards the members below (the interceptor may run off the UI thread)
    std::shared_ptr<const FilterEngine> m_engine;
    bool m_firstBuild = false;        // the lists are being read at startup
    QWaitCondition m_firstBuildDone;  // requests wait for that (briefly)
    QStringList m_allowedSnapshot;
    std::shared_ptr<const LinkCleaner> m_cleaner;
    QStringList m_keepLinks;
    struct Cleaned { QString original; QStringList removed; };
    QHash<QString, Cleaned> m_cleaned; // by the page's address as it opened
    QHash<QString, int> m_counts;
    mutable QHash<QString, quint8> m_pageFlags;

    QTimer m_updateTimer;
    QTimer m_notifyTimer;
    std::atomic<bool> m_notifyPending { false };
    int m_countsVersion = 0;
};
