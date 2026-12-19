// Site notifications (the web Notifications API) as desktop notifications,
// over the freedesktop notification service (valkyrie-notify on ValkyrieOS).
// Clicking one tells the page and shows its tab; closing one tells the page;
// a page that closes or replaces its notification takes it off the desktop.
// Also Hermod's own: a download finished or failed.
#pragma once

#include <QHash>
#include <QObject>
#include <QString>
#include <QWebEngineNotification>

class Notifier : public QObject
{
    Q_OBJECT

public:
    explicit Notifier(QObject *parent = nullptr);
    ~Notifier() override;

    // From WebEngineProfile.presentNotification (fromPrivate: a private
    // window's profile).
    Q_INVOKABLE void present(QWebEngineNotification *notification, bool fromPrivate = false);
    // The private session ended: its sites' notifications leave the desktop.
    Q_INVOKABLE void closePrivate();
    // A download that finished (ok) or failed. Clicking a finished one
    // opens the file, and it has a "Show in folder" button; clicking a
    // failed one shows Hermod's downloads.
    Q_INVOKABLE void downloadFinished(const QString &filePath, bool ok, const QString &reason);
    // Something the phone sent (Gna); clicking it shows it.
    Q_INVOKABLE void fromPhone(const QString &title, const QString &text);

signals:
    // The user clicked the notification of a page from origin.
    void clicked(const QString &origin);
    // On a download's notification: "open", "folder" or "downloads".
    void downloadAction(const QString &filePath, const QString &action);
    void phoneClicked();

private slots:
    void actionInvoked(uint id, const QString &action);
    void notificationClosed(uint id, uint reason);

private:
    struct Shown
    {
        QWebEngineNotification *notification = nullptr;
        QString key; // origin and tag: a notification with the same replaces this one
        QString icon;
        bool fromPrivate = false;
    };
    void forget(uint id);
    void closeOnDesktop(uint id);

    QHash<uint, Shown> m_shown;
    QHash<uint, std::pair<QString, bool>> m_downloads; // notification id -> file, finished
    QHash<QString, uint> m_byKey;
    void showFromPhone(const QString &title, const QString &body);
    uint m_phone = 0; // the one from the phone: the next replaces it
    QString m_iconDir;
    quint64 m_iconCount = 0;
};
