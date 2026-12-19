#include "notifier.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPointer>
#include <QQmlEngine>
#include <QStandardPaths>
#include <QUrl>
#include <QWebEngineNotification>

namespace {
const QString service = QStringLiteral("org.freedesktop.Notifications");
const QString path = QStringLiteral("/org/freedesktop/Notifications");
const QString interface = QStringLiteral("org.freedesktop.Notifications");
}

Notifier::Notifier(QObject *parent)
    : QObject(parent)
{
    // Site icons, saved for the notification service to show. Left over
    // from the last run: removed.
    m_iconDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/notifications");
    QDir(m_iconDir).removeRecursively();

    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(service, path, interface, QStringLiteral("ActionInvoked"), this,
                SLOT(actionInvoked(uint, QString)));
    bus.connect(service, path, interface, QStringLiteral("NotificationClosed"), this,
                SLOT(notificationClosed(uint, uint)));
}

Notifier::~Notifier()
{
    // Their pages are gone with Hermod: nothing would answer a click.
    QList<uint> ids = m_shown.keys();
    ids += m_downloads.keys();
    if (m_phone != 0)
        ids += m_phone;
    for (const uint id : std::as_const(ids)) {
        QDBusMessage call = QDBusMessage::createMethodCall(service, path, interface, QStringLiteral("CloseNotification"));
        call << id;
        QDBusConnection::sessionBus().call(call, QDBus::NoBlock);
    }
    QDir(m_iconDir).removeRecursively();
}

void Notifier::present(QWebEngineNotification *notification, bool fromPrivate)
{
    if (!notification)
        return;
    // QML hands it over to be collected; it must live until it is closed.
    QQmlEngine::setObjectOwnership(notification, QQmlEngine::CppOwnership);
    notification->setParent(this);

    const QUrl origin = notification->origin();
    const QString key = notification->tag().isEmpty()
            ? QString() : origin.toString() + QLatin1Char('\n') + notification->tag();
    const uint replaces = key.isEmpty() ? 0 : m_byKey.value(key);
    if (replaces != 0) {
        // The site replaces its earlier notification with this one.
        Shown old = m_shown.take(replaces);
        m_byKey.remove(key);
        if (old.notification) {
            old.notification->disconnect(this);
            old.notification->deleteLater();
        }
        if (!old.icon.isEmpty())
            QFile::remove(old.icon);
    }

    QString icon;
    if (!notification->icon().isNull() && QDir().mkpath(m_iconDir)) {
        icon = m_iconDir + QStringLiteral("/%1.png").arg(++m_iconCount);
        if (!notification->icon().save(icon, "PNG"))
            icon.clear();
    }

    // The body says which site it is from: the service shows the sender as Hermod.
    QString body = notification->message();
    if (!origin.host().isEmpty())
        body += (body.isEmpty() ? QString() : QStringLiteral("\n")) + origin.host();

    QVariantMap hints { { QStringLiteral("desktop-entry"), QStringLiteral("org.valkyrieos.Browser") } };
    if (!icon.isEmpty())
        hints.insert(QStringLiteral("image-path"), QUrl::fromLocalFile(icon).toString());

    QDBusMessage call = QDBusMessage::createMethodCall(service, path, interface, QStringLiteral("Notify"));
    call << QStringLiteral("Hermod") << replaces << QStringLiteral("org.valkyrieos.Browser")
         << notification->title() << body
         << QStringList { QStringLiteral("default"), QStringLiteral("Open") }
         << hints << int(-1);

    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call), this);
    QPointer<QWebEngineNotification> guard(notification);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, guard, key, icon, fromPrivate] {
        watcher->deleteLater();
        const QDBusPendingReply<uint> reply = *watcher;
        if (reply.isError() || !guard) {
            if (reply.isError())
                qWarning("Hermod: the notification couldn't be shown: %s", qPrintable(reply.error().message()));
            if (guard)
                guard->deleteLater();
            if (!icon.isEmpty())
                QFile::remove(icon);
            return;
        }
        const uint id = reply.value();
        m_shown.insert(id, { guard.data(), key, icon, fromPrivate });
        if (!key.isEmpty())
            m_byKey.insert(key, id);
        guard->show();
        // The page closed it (a chat that was read elsewhere, say).
        connect(guard.data(), &QWebEngineNotification::closed, this, [this, id] {
            closeOnDesktop(id);
            forget(id);
        });
    });
}

void Notifier::downloadFinished(const QString &filePath, bool ok, const QString &reason)
{
    const QString name = QFileInfo(filePath).fileName();
    const QStringList actions = ok ? QStringList { QStringLiteral("default"), QStringLiteral("Open"),
                                                   QStringLiteral("folder"), QStringLiteral("Show in folder") }
                                   : QStringList { QStringLiteral("default"), QStringLiteral("Show downloads") };
    QDBusMessage call = QDBusMessage::createMethodCall(service, path, interface, QStringLiteral("Notify"));
    call << QStringLiteral("Hermod") << uint(0) << QStringLiteral("org.valkyrieos.Browser")
         << (ok ? QStringLiteral("Download finished") : QStringLiteral("Download failed"))
         << (ok || reason.isEmpty() ? name : name + QLatin1Char('\n') + reason) << actions
         << QVariantMap { { QStringLiteral("desktop-entry"), QStringLiteral("org.valkyrieos.Browser") },
                          { QStringLiteral("category"), ok ? QStringLiteral("transfer.complete") : QStringLiteral("transfer.error") } }
         << int(-1);
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, filePath, ok] {
        watcher->deleteLater();
        const QDBusPendingReply<uint> reply = *watcher;
        if (reply.isError())
            qWarning("Hermod: the download notification couldn't be shown: %s", qPrintable(reply.error().message()));
        else
            m_downloads.insert(reply.value(), { filePath, ok });
    });
}

void Notifier::fromPhone(const QString &title, const QString &text)
{
    // Some services read HTML in the text; it's shown as it was written.
    auto *asking = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(
            QDBusMessage::createMethodCall(service, path, interface, QStringLiteral("GetCapabilities"))), this);
    connect(asking, &QDBusPendingCallWatcher::finished, this, [this, asking, title, text] {
        asking->deleteLater();
        const QDBusPendingReply<QStringList> can = *asking;
        const bool markup = !can.isError() && can.value().contains(QStringLiteral("body-markup"));
        showFromPhone(title, markup ? text.toHtmlEscaped() : text);
    });
}

void Notifier::showFromPhone(const QString &title, const QString &body)
{
    QDBusMessage call = QDBusMessage::createMethodCall(service, path, interface, QStringLiteral("Notify"));
    call << QStringLiteral("Hermod") << m_phone << QStringLiteral("org.valkyrieos.Browser") << title << body
         << QStringList { QStringLiteral("default"), QStringLiteral("Show") }
         << QVariantMap { { QStringLiteral("desktop-entry"), QStringLiteral("org.valkyrieos.Browser") },
                          { QStringLiteral("category"), QStringLiteral("im.received") } }
         << int(-1);
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        const QDBusPendingReply<uint> reply = *watcher;
        if (reply.isError())
            qWarning("Hermod: the phone's notification couldn't be shown: %s", qPrintable(reply.error().message()));
        else
            m_phone = reply.value();
    });
}

void Notifier::actionInvoked(uint id, const QString &action)
{
    if (id != 0 && id == m_phone) {
        emit phoneClicked();
        return;
    }
    if (m_downloads.contains(id)) {
        const auto [file, finished] = m_downloads.value(id);
        emit downloadAction(file, action == QLatin1String("folder") ? QStringLiteral("folder")
                                  : finished ? QStringLiteral("open") : QStringLiteral("downloads"));
        return;
    }
    const Shown shown = m_shown.value(id);
    if (!shown.notification || action != QLatin1String("default"))
        return;
    emit clicked(shown.notification->origin().toString());
    shown.notification->click();
}

void Notifier::notificationClosed(uint id, uint /*reason*/)
{
    m_downloads.remove(id);
    if (id == m_phone)
        m_phone = 0;
    const Shown shown = m_shown.value(id);
    if (!shown.notification)
        return;
    shown.notification->disconnect(this);
    shown.notification->close();
    forget(id);
}

void Notifier::closePrivate()
{
    const QList<uint> ids = m_shown.keys();
    for (const uint id : ids) {
        if (m_shown.value(id).fromPrivate) {
            closeOnDesktop(id);
            forget(id);
        }
    }
}

void Notifier::closeOnDesktop(uint id)
{
    QDBusMessage call = QDBusMessage::createMethodCall(service, path, interface, QStringLiteral("CloseNotification"));
    call << id;
    QDBusConnection::sessionBus().asyncCall(call);
}

void Notifier::forget(uint id)
{
    const Shown shown = m_shown.take(id);
    if (!shown.key.isEmpty() && m_byKey.value(shown.key) == id)
        m_byKey.remove(shown.key);
    if (!shown.icon.isEmpty())
        QFile::remove(shown.icon);
    if (shown.notification) {
        shown.notification->disconnect(this);
        shown.notification->deleteLater();
    }
}
