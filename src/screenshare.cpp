#include <gio/gio.h>
#include <gio/gunixfdlist.h>

#include "screenshare.h"

#include <algorithm>

#include <dirent.h>
#include <sys/stat.h>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>

namespace {

constexpr char portalName[] = "org.freedesktop.portal.Desktop";
constexpr char portalPath[] = "/org/freedesktop/portal/desktop";
constexpr char castInterface[] = "org.freedesktop.portal.ScreenCast";
constexpr char sessionInterface[] = "org.freedesktop.portal.Session";
constexpr int expectFor = 10000; // ms from being allowed to beginning
constexpr int lookEvery = 500;
constexpr int stopWithin = 3000;

QByteArray lastPart(const QByteArray &path)
{
    return path.mid(path.lastIndexOf('/') + 1);
}

bool isSocket(int fd, unsigned long socket)
{
    struct stat s;
    return fstat(fd, &s) == 0 && S_ISSOCK(s.st_mode) && s.st_ino == socket;
}

// The number under which that socket is open, or -1.
int openAs(unsigned long socket)
{
    int found = -1;
    if (DIR *all = opendir("/proc/self/fd")) {
        while (const dirent *e = readdir(all)) {
            const int fd = QByteArray(e->d_name).toInt();
            if (e->d_name[0] != '.' && fd != dirfd(all) && isSocket(fd, socket)) {
                found = fd;
                break;
            }
        }
        closedir(all);
    }
    return found;
}

} // namespace

ScreenShare::ScreenShare(QObject *parent)
    : QObject(parent)
{
    m_clock.start();
    m_timer.setInterval(lookEvery);
    connect(&m_timer, &QTimer::timeout, this, &ScreenShare::check);
}

ScreenShare::~ScreenShare()
{
    if (!m_bus)
        return;
    g_dbus_connection_remove_filter(m_bus, m_filter);
    g_object_unref(m_bus);
}

// As WebRTC decides it (IsRunningUnderWayland).
bool ScreenShare::desktopAsks()
{
    return qgetenv("XDG_SESSION_TYPE").startsWith("wayland") && !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY");
}

void ScreenShare::look()
{
    if (!desktopAsks()) {
        QMetaObject::invokeMethod(this, [this] { emit offered(true, true); }, Qt::QueuedConnection);
        return;
    }
    QDBusMessage ask = QDBusMessage::createMethodCall(QLatin1String(portalName), QLatin1String(portalPath),
                                                      QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    ask << QString::fromLatin1(castInterface) << QStringLiteral("AvailableSourceTypes");
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(ask, 8000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        const QDBusPendingReply<QDBusVariant> reply = *watcher;
        const uint types = reply.isError() ? 0 : reply.value().variant().toUInt();
        watcher->deleteLater();
        emit offered(types & 1, types & 2);
    });
}

int ScreenShare::expect()
{
    if (!m_bus && desktopAsks()) {
        m_bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
        if (m_bus)
            m_filter = g_dbus_connection_add_filter(m_bus, &ScreenShare::passing, this, nullptr);
    }
    const QMutexLocker lock(&m_mutex);
    ++m_last;
    if (m_bus)
        m_expected.append({ m_last, m_clock.elapsed() });
    return m_last;
}

// Everything that goes over the connection comes by here, in GLib's thread.
GDBusMessage *ScreenShare::passing(GDBusConnection *, GDBusMessage *message, gboolean incoming, gpointer self)
{
    auto *share = static_cast<ScreenShare *>(self);
    return incoming ? share->received(message) : share->sent(message);
}

GDBusMessage *ScreenShare::sent(GDBusMessage *message)
{
    if (g_dbus_message_get_message_type(message) != G_DBUS_MESSAGE_TYPE_METHOD_CALL
        || g_strcmp0(g_dbus_message_get_interface(message), castInterface) != 0)
        return message;
    const QByteArray member = g_dbus_message_get_member(message);
    GVariant *body = g_dbus_message_get_body(message);
    const QMutexLocker lock(&m_mutex);
    if (member == "CreateSession" && body && g_variant_is_of_type(body, G_VARIANT_TYPE("(a{sv})"))) {
        // The portal makes the session's path from this.
        GVariant *options = g_variant_get_child_value(body, 0);
        const char *token = nullptr;
        if (g_variant_lookup(options, "session_handle_token", "&s", &token)) {
            while (!m_expected.isEmpty() && m_clock.elapsed() - m_expected.first().at > expectFor)
                m_expected.removeFirst();
            m_sessions.insert(token, m_expected.isEmpty() ? 0 : m_expected.takeFirst().id);
        }
        g_variant_unref(options);
    } else if (member == "OpenPipeWireRemote" && body && g_variant_is_of_type(body, G_VARIANT_TYPE("(oa{sv})"))) {
        const char *session = nullptr;
        g_variant_get(body, "(&oa{sv})", &session, nullptr);
        Share share;
        share.session = session;
        share.id = m_sessions.take(lastPart(share.session));
        if (share.id == 0)
            share.id = ++m_last; // nobody's, but it must be seen
        m_opening.insert(g_dbus_message_get_serial(message), share);
    }
    return message;
}

GDBusMessage *ScreenShare::received(GDBusMessage *message)
{
    const GDBusMessageType type = g_dbus_message_get_message_type(message);
    if (type == G_DBUS_MESSAGE_TYPE_METHOD_RETURN || type == G_DBUS_MESSAGE_TYPE_ERROR) {
        const QMutexLocker lock(&m_mutex);
        const auto opening = m_opening.constFind(g_dbus_message_get_reply_serial(message));
        if (opening == m_opening.constEnd())
            return message;
        Share share = *opening;
        m_opening.erase(opening);
        GUnixFDList *fds = g_dbus_message_get_unix_fd_list(message);
        struct stat s;
        if (type == G_DBUS_MESSAGE_TYPE_METHOD_RETURN && fds && g_unix_fd_list_get_length(fds) > 0
            && fstat(g_unix_fd_list_peek_fds(fds, nullptr)[0], &s) == 0) {
            share.socket = s.st_ino;
            share.portal = g_dbus_message_get_sender(message);
            QMetaObject::invokeMethod(this, [this, share] { begun(share); }, Qt::QueuedConnection);
        }
    } else if (type == G_DBUS_MESSAGE_TYPE_SIGNAL && g_strcmp0(g_dbus_message_get_interface(message), sessionInterface) == 0
               && g_strcmp0(g_dbus_message_get_sender(message), g_dbus_connection_get_unique_name(m_bus)) == 0) {
        // From stop(): to the engine it comes from the portal.
        const QMutexLocker lock(&m_mutex);
        const QByteArray portal = m_ending.take(g_dbus_message_get_path(message));
        GDBusMessage *changed = portal.isEmpty() ? nullptr : g_dbus_message_copy(message, nullptr);
        if (changed) {
            g_dbus_message_set_sender(changed, portal.constData());
            g_object_unref(message);
            return changed;
        }
    }
    return message;
}

void ScreenShare::begun(Share share)
{
    m_shares.append(share);
    m_timer.start();
    emit started(share.id);
}

// The engine closes the socket the picture comes from when the page stops,
// goes elsewhere or is closed, and when the desktop ends it.
void ScreenShare::check()
{
    const QList<Share> all = m_shares;
    for (const Share &share : all) {
        const int fd = isSocket(share.fd, share.socket) ? share.fd : openAs(share.socket);
        const auto here = std::find_if(m_shares.begin(), m_shares.end(), [&share](const Share &s) { return s.id == share.id; });
        if (here == m_shares.end())
            continue;
        if (fd >= 0) {
            here->fd = fd;
            continue;
        }
        m_shares.erase(here);
        // The engine leaves the session open, and the desktop may go on
        // showing that the screen is shared.
        if (!share.stopping)
            close(share);
        emit ended(share.id);
    }
    if (m_shares.isEmpty())
        m_timer.stop();
}

void ScreenShare::close(const Share &share)
{
    g_dbus_connection_call(m_bus, share.portal.constData(), share.session.constData(), sessionInterface, "Close", nullptr, nullptr,
                           G_DBUS_CALL_FLAGS_NO_AUTO_START, stopWithin, nullptr, nullptr, nullptr);
}

void ScreenShare::stop(int id)
{
    const auto share = std::find_if(m_shares.begin(), m_shares.end(), [id](const Share &s) { return s.id == id; });
    if (share == m_shares.end() || share->stopping)
        return;
    share->stopping = true;
    // The desktop stops giving the picture. It doesn't say so to who asked
    // for that, so the engine wouldn't tell the page: it gets the message the
    // desktop sends when it ends the sharing itself.
    close(*share);
    {
        const QMutexLocker lock(&m_mutex);
        m_ending.insert(share->session, share->portal);
    }
    g_dbus_connection_emit_signal(m_bus, g_dbus_connection_get_unique_name(m_bus), share->session.constData(), sessionInterface, "Closed",
                                  g_variant_new("(a{sv})", nullptr), nullptr);
    QTimer::singleShot(stopWithin, this, [this, id] {
        if (std::any_of(m_shares.cbegin(), m_shares.cend(), [id](const Share &s) { return s.id == id; }))
            emit stuck(id);
    });
}
