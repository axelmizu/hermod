// Site notifications (the web Notifications API) as desktop notifications,
// over the freedesktop notification service (valkyrie-notify on ValkyrieOS).
// Clicking one tells the page and shows its tab; closing one tells the page;
// a page that closes or replaces its notification takes it off the desktop.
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

    // From WebEngineProfile.presentNotification.
    Q_INVOKABLE void present(QWebEngineNotification *notification);

signals:
    // The user clicked the notification of a page from origin.
    void clicked(const QString &origin);

private slots:
    void actionInvoked(uint id, const QString &action);
    void notificationClosed(uint id, uint reason);

private:
    struct Shown
    {
        QWebEngineNotification *notification = nullptr;
        QString key; // origin and tag: a notification with the same replaces this one
        QString icon;
    };
    void forget(uint id);
    void closeOnDesktop(uint id);

    QHash<uint, Shown> m_shown;
    QHash<QString, uint> m_byKey;
    QString m_iconDir;
    quint64 m_iconCount = 0;
};
