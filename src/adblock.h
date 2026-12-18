// Hermod's built-in ad blocking, with AdGuard's filter lists.
//
// Network rules ("||ads.example.com^$third-party") are checked for every
// request through Qt WebEngine's request interceptor; element hiding rules
// ("example.com##.ad-banner") become a style sheet the pages get as they
// load (see cosmeticScript). Rules that need AdGuard's own scripts
// (scriptlets, redirects, HTML filtering) are not supported.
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

signals:
    void enabledChanged();
    void listsChanged();
    void allowedSitesChanged();
    void updatingChanged();
    void engineChanged();
    void countsChanged();

private:
    void saveSettings() const;
    void rebuild();
    void downloadLists(bool force);
    void download(int id);
    QString listPath(int id) const;
    bool hostAllowed(const QString &host) const;
    std::shared_ptr<const FilterEngine> engine() const;
    quint8 pageFlags(const std::shared_ptr<const FilterEngine> &engine, const QUrl &page) const;

    bool m_enabled = true;
    std::atomic<bool> m_enabledFlag { true };
    std::atomic<bool> m_gpc { true };
    QList<int> m_enabledLists;
    QStringList m_allowed;
    QHash<int, qint64> m_updated;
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
    QHash<QString, int> m_counts;
    mutable QHash<QString, quint8> m_pageFlags;

    QTimer m_updateTimer;
    QTimer m_notifyTimer;
    std::atomic<bool> m_notifyPending { false };
    int m_countsVersion = 0;
};
