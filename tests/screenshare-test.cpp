// Screen sharing (src/screenshare.cpp) with a stand-in for the desktop's
// portal, on a bus of its own. The test itself plays the web engine: it uses
// GLib's shared connection, as the engine does.
#include <gio/gio.h>
#include <gio/gunixfdlist.h>

#include "../src/screenshare.h"

#include <cstdio>
#include <functional>

#include <sys/socket.h>
#include <unistd.h>

#include <QCoreApplication>
#include <QMap>
#include <QSemaphore>
#include <QThread>

static int failures = 0;
#define CHECK(x) do { if (!(x)) { ++failures; std::printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)

static bool until(const std::function<bool()> &done, int ms = 5000)
{
    QElapsedTimer t;
    t.start();
    while (!done()) {
        if (t.elapsed() > ms)
            return false;
        QCoreApplication::processEvents();
        g_main_context_iteration(nullptr, FALSE);
        QThread::msleep(2);
    }
    return true;
}

// ---- the portal, in a thread of its own

static const char *const description =
    "<node><interface name='org.freedesktop.portal.ScreenCast'>"
    "<method name='CreateSession'><arg type='a{sv}' direction='in'/><arg type='o' direction='out'/></method>"
    "<method name='OpenPipeWireRemote'><arg type='o' direction='in'/><arg type='a{sv}' direction='in'/><arg type='h' direction='out'/></method>"
    "<property name='AvailableSourceTypes' type='u' access='read'/></interface>"
    "<interface name='org.freedesktop.portal.Session'><method name='Close'/></interface></node>";

struct Portal
{
    QMutex mutex;
    QMap<QByteArray, int> closed; // how often each session was told to
    QSemaphore *ready = nullptr;
    GDBusNodeInfo *info = g_dbus_node_info_new_for_xml(description, nullptr);

    int closedTimes(const QByteArray &session)
    {
        const QMutexLocker lock(&mutex);
        return closed.value(session);
    }
};

static void portalCall(GDBusConnection *bus, const char *sender, const char *path, const char *, const char *method, GVariant *body,
                       GDBusMethodInvocation *call, void *data)
{
    auto *portal = static_cast<Portal *>(data);
    static const GDBusInterfaceVTable table = { portalCall, nullptr, nullptr, {} };
    if (g_str_equal(method, "CreateSession")) {
        GVariant *options = g_variant_get_child_value(body, 0);
        const char *token = "";
        g_variant_lookup(options, "session_handle_token", "&s", &token);
        const QByteArray session = "/org/freedesktop/portal/desktop/session/" + QByteArray(sender).mid(1).replace('.', '_') + '/' + token;
        g_dbus_connection_register_object(bus, session.constData(), portal->info->interfaces[1], &table, portal, nullptr, nullptr);
        g_variant_unref(options);
        g_dbus_method_invocation_return_value(call, g_variant_new("(o)", session.constData()));
    } else if (g_str_equal(method, "OpenPipeWireRemote")) {
        int ends[2];
        g_assert(socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends) == 0);
        GUnixFDList *list = g_unix_fd_list_new_from_array(ends, 1);
        g_dbus_method_invocation_return_value_with_unix_fd_list(call, g_variant_new("(h)", 0), list);
        g_object_unref(list);
        ::close(ends[1]);
    } else {
        {
            const QMutexLocker lock(&portal->mutex);
            ++portal->closed[path];
        }
        g_dbus_method_invocation_return_value(call, nullptr);
    }
}

static GVariant *portalProperty(GDBusConnection *, const char *, const char *, const char *, const char *, GError **, void *)
{
    return g_variant_new_uint32(3);
}

static void *portalThread(void *data)
{
    auto *portal = static_cast<Portal *>(data);
    GMainContext *context = g_main_context_new();
    g_main_context_push_thread_default(context);
    GDBusConnection *bus = g_dbus_connection_new_for_address_sync(
        g_getenv("DBUS_SESSION_BUS_ADDRESS"),
        GDBusConnectionFlags(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT | G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION), nullptr, nullptr, nullptr);
    static const GDBusInterfaceVTable table = { portalCall, portalProperty, nullptr, {} };
    g_dbus_connection_register_object(bus, "/org/freedesktop/portal/desktop", portal->info->interfaces[0], &table, portal, nullptr, nullptr);
    GVariant *named = g_dbus_connection_call_sync(bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "RequestName",
                                                  g_variant_new("(su)", "org.freedesktop.portal.Desktop", 0), nullptr, G_DBUS_CALL_FLAGS_NONE, -1, nullptr, nullptr);
    g_assert(named);
    g_variant_unref(named);
    portal->ready->release();
    g_main_loop_run(g_main_loop_new(context, FALSE));
    return nullptr;
}

// ---- the web engine

static GDBusConnection *engine = nullptr;

static QByteArray createSession(const char *token)
{
    GVariantBuilder options;
    g_variant_builder_init(&options, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&options, "{sv}", "session_handle_token", g_variant_new_string(token));
    GVariant *reply = g_dbus_connection_call_sync(engine, "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
                                                  "org.freedesktop.portal.ScreenCast", "CreateSession", g_variant_new("(a{sv})", &options),
                                                  nullptr, G_DBUS_CALL_FLAGS_NONE, 5000, nullptr, nullptr);
    g_assert(reply);
    const char *path = nullptr;
    g_variant_get(reply, "(&o)", &path);
    const QByteArray session = path;
    g_variant_unref(reply);
    return session;
}

static int openRemote(const QByteArray &session)
{
    GUnixFDList *list = nullptr;
    GVariant *reply = g_dbus_connection_call_with_unix_fd_list_sync(
        engine, "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop", "org.freedesktop.portal.ScreenCast", "OpenPipeWireRemote",
        g_variant_new("(oa{sv})", session.constData(), nullptr), nullptr, G_DBUS_CALL_FLAGS_NONE, 5000, nullptr, &list, nullptr, nullptr);
    g_assert(reply);
    const int fd = g_unix_fd_list_get(list, 0, nullptr);
    g_object_unref(list);
    g_variant_unref(reply);
    return fd;
}

struct Told
{
    int times = 0;
    QByteArray sender;
};

static unsigned listen(const QByteArray &session, Told *told)
{
    return g_dbus_connection_signal_subscribe(
        engine, "org.freedesktop.portal.Desktop", "org.freedesktop.portal.Session", "Closed", session.constData(), nullptr, G_DBUS_SIGNAL_FLAGS_NONE,
        [](GDBusConnection *, const char *sender, const char *, const char *, const char *, GVariant *, void *data) {
            auto *told = static_cast<Told *>(data);
            ++told->times;
            told->sender = sender;
        },
        told, nullptr);
}

int main(int argc, char **argv)
{
    char *daemon = g_find_program_in_path("dbus-daemon");
    if (!daemon) {
        std::printf("no dbus-daemon here\n");
        return 77;
    }
    g_free(daemon);
    GTestDBus *bus = g_test_dbus_new(G_TEST_DBUS_NONE);
    g_test_dbus_up(bus);
    qputenv("XDG_SESSION_TYPE", "wayland");
    qputenv("WAYLAND_DISPLAY", "wayland-test");
    QCoreApplication app(argc, argv);

    QSemaphore ready;
    Portal portal;
    portal.ready = &ready;
    g_thread_new("portal", portalThread, &portal);
    ready.acquire();
    engine = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
    g_assert(engine);
    g_dbus_connection_set_exit_on_close(engine, FALSE);

    {
        ScreenShare share;
        QList<int> started, ended, stuck, offers;
        QObject::connect(&share, &ScreenShare::started, [&](int id) { started.append(id); });
        QObject::connect(&share, &ScreenShare::ended, [&](int id) { ended.append(id); });
        QObject::connect(&share, &ScreenShare::stuck, [&](int id) { stuck.append(id); });
        QObject::connect(&share, &ScreenShare::offered, [&](bool screens, bool windows) { offers.append(screens + 2 * windows); });

        CHECK(ScreenShare::desktopAsks());
        share.look();
        CHECK(until([&] { return offers == QList<int> { 3 }; }));

        // It begins, and ends when the engine lets go of the picture. Then the
        // session is closed too.
        const int first = share.expect();
        const QByteArray one = createSession("one");
        int fd = openRemote(one);
        CHECK(until([&] { return started == QList<int> { first }; }));
        CHECK(!until([&] { return !ended.isEmpty(); }, 1200));
        // Also when the same socket is open under another number.
        const int moved = dup(fd);
        ::close(fd);
        CHECK(!until([&] { return !ended.isEmpty(); }, 1200));
        ::close(moved);
        CHECK(until([&] { return ended == QList<int> { first } && portal.closedTimes(one) == 1; }));

        // The user stops it: the desktop and the engine both hear about it,
        // the engine from the portal.
        const int second = share.expect();
        const QByteArray two = createSession("two");
        Told told, other;
        const unsigned s1 = listen(two, &told), s2 = listen(one, &other);
        fd = openRemote(two);
        CHECK(until([&] { return started.value(1) == second; }));
        share.stop(second);
        share.stop(second);
        CHECK(until([&] { return told.times > 0 && portal.closedTimes(two) > 0; }));
        char *owner = nullptr;
        GVariant *reply = g_dbus_connection_call_sync(engine, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "GetNameOwner",
                                                      g_variant_new("(s)", "org.freedesktop.portal.Desktop"), nullptr, G_DBUS_CALL_FLAGS_NONE, -1, nullptr, nullptr);
        g_variant_get(reply, "(s)", &owner);
        CHECK(told.sender == owner && told.times == 1 && other.times == 0);
        g_free(owner);
        g_variant_unref(reply);
        ::close(fd);
        CHECK(until([&] { return ended.value(1) == second; }));

        // Two at the same time, which begin in the other order; and one that
        // was never chosen in between.
        const int a = share.expect();
        const QByteArray sa = createSession("a");
        share.expect();
        createSession("never");
        const int b = share.expect();
        const QByteArray sb = createSession("b");
        const int fb = openRemote(sb), fa = openRemote(sa);
        CHECK(until([&] { return started.mid(2) == QList<int>({ b, a }); }));
        ::close(fa);
        CHECK(until([&] { return ended.mid(2) == QList<int> { a }; }));
        CHECK(portal.closedTimes(sa) == 1 && portal.closedTimes(sb) == 0);

        // One that won't stop.
        share.stop(b);
        CHECK(until([&] { return stuck == QList<int> { b }; }));
        ::close(fb);
        CHECK(until([&] { return ended.value(3) == b; }));
        CHECK(portal.closedTimes(sb) == 1);

        // Nobody was asked about this one: it's seen all the same.
        const QByteArray unknown = createSession("unknown");
        fd = openRemote(unknown);
        CHECK(until([&] { return started.size() == 5; }));
        CHECK(started.last() > b);
        ::close(fd);
        CHECK(until([&] { return ended.size() == 5; }));
        CHECK(stuck.size() == 1);
        g_dbus_connection_signal_unsubscribe(engine, s1);
        g_dbus_connection_signal_unsubscribe(engine, s2);
    }
    std::printf(failures ? "%d failed\n" : "all passed\n", failures);
    std::fflush(stdout);
    g_test_dbus_stop(bus);
    _exit(failures ? 1 : 0);
}
