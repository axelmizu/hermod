// Warning before known scam and malware sites. Two public lists are
// downloaded whole and looked up on this computer: the addresses you visit
// are never sent anywhere. Phishing.Database (MIT) has the scam sites, the
// URLhaus filter (CC0) the ones that hand out malware.
#pragma once

#include <QObject>
#include <QMutex>
#include <QTimer>
#include <QUrl>
#include <QWaitCondition>

#include <memory>

class QNetworkAccessManager;
class QThread;
class ScamList;

class ScamCheck : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY changed)
    Q_PROPERTY(bool updating READ updating NOTIFY changed)
    // Hosts in the lists, and when the older list was last known to be
    // current (ms since 1970); 0 without lists.
    Q_PROPERTY(int sites READ sites NOTIFY changed)
    Q_PROPERTY(double updated READ updated NOTIFY changed)
    Q_PROPERTY(QString lastError READ lastError NOTIFY changed)

public:
    // dir: where the lists are kept, shared by all profiles.
    explicit ScamCheck(const QString &dir, QObject *parent = nullptr);
    ~ScamCheck() override;

    bool enabled() const { return m_enabled; }
    void setEnabled(bool on);
    bool updating() const { return m_downloads > 0; }
    int sites() const;
    double updated() const;
    QString lastError() const { return m_lastError; }

    // "scam", "malware", or empty for an address that isn't listed.
    Q_INVOKABLE QString check(const QString &url) const;
    Q_INVOKABLE void updateNow() { update(true); }

signals:
    void changed();

private:
    struct Source;
    static const Source kSources[2];

    QString path(const Source &s) const;
    QUrl address(const Source &s) const;
    void update(bool force);
    void download(const Source &s);
    void load();
    void loadIfNewer();

    QString m_dir;
    QUrl m_store; // HERMOD_SCAM_STORE, for tests: lists from this computer
    bool m_enabled = false;
    QString m_lastError;
    QNetworkAccessManager *m_network = nullptr;
    int m_downloads = 0;
    QTimer m_timer;

    QThread *m_thread = nullptr;
    bool m_loadAgain = false;
    qint64 m_loadedStamp = 0;

    mutable QMutex m_mutex; // guards the members below
    mutable QWaitCondition m_loaded;
    std::shared_ptr<const ScamList> m_list;
    bool m_firstLoad = false;
};
