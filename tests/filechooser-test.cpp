// FileChooser (src/filechooser.cpp) against a stand-in for the desktop's
// portal, on a bus of its own: what is asked, and every kind of answer.
// GLib before Qt: its structs have members called signals.
#include <gio/gio.h>

#include "../src/filechooser.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDir>
#include <QFile>
#include <QUrl>
#include <QElapsedTimer>
#include <QTimer>
#include <cstdio>
#include <functional>

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); ++failures; } } while (0)

static bool until(const std::function<bool()> &done, int ms = 3000)
{
    QElapsedTimer t;
    t.start();
    while (!done() && t.elapsed() < ms)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    return done();
}

// The portal: answers each request with `code` and `uris`, a little later.
class Portal : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.portal.FileChooser")
public:
    QDBusConnection bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("portal"));
    QString method, title, parent;
    QVariantMap options;
    uint code = 0;
    QStringList uris;

public slots:
    QDBusObjectPath OpenFile(const QString &parentWindow, const QString &t, const QVariantMap &o)
    {
        return answer(QStringLiteral("OpenFile"), parentWindow, t, o);
    }
    QDBusObjectPath SaveFile(const QString &parentWindow, const QString &t, const QVariantMap &o)
    {
        return answer(QStringLiteral("SaveFile"), parentWindow, t, o);
    }

private:
    QDBusObjectPath answer(const QString &m, const QString &parentWindow, const QString &t, const QVariantMap &o)
    {
        method = m;
        parent = parentWindow;
        title = t;
        options = o;
        const QString path = FileChooser::requestPath(QDBusConnection::sessionBus().baseService(),
                                                      o.value(QStringLiteral("handle_token")).toString());
        QTimer::singleShot(50, this, [this, path] {
            QDBusMessage response = QDBusMessage::createSignal(path, QStringLiteral("org.freedesktop.portal.Request"),
                                                               QStringLiteral("Response"));
            response << code << QVariantMap { { QStringLiteral("uris"), uris } };
            bus.send(response);
        });
        return QDBusObjectPath(path);
    }
};

int main(int argc, char **argv)
{
    char *daemon = g_find_program_in_path("dbus-daemon");
    if (!daemon) {
        std::printf("no dbus-daemon here\n");
        return 77;
    }
    g_free(daemon);
    GTestDBus *testBus = g_test_dbus_new(G_TEST_DBUS_NONE);
    g_test_dbus_up(testBus);
    qunsetenv("HERMOD_FILE_DIALOG");
    QCoreApplication app(argc, argv);

    // Qt's way of writing filters.
    {
        const auto f = FileChooser::parseFilters({ QStringLiteral("Bookmarks files (*.html *.htm)"),
                                                   QStringLiteral("All files (*)"), QStringLiteral("*.csv"),
                                                   QStringLiteral("Nothing ()") });
        CHECK(f.size() == 3);
        CHECK(f.value(0).name == QStringLiteral("Bookmarks files"));
        CHECK(f.value(0).patterns == QStringList({ QStringLiteral("*.html"), QStringLiteral("*.htm") }));
        CHECK(f.value(1).patterns == QStringList { QStringLiteral("*") });
        CHECK(f.value(2).name == QStringLiteral("*.csv"));
        CHECK(FileChooser::requestPath(QStringLiteral(":1.42"), QStringLiteral("t9"))
              == QStringLiteral("/org/freedesktop/portal/desktop/request/1_42/t9"));
    }

    // No portal on the bus: unavailable, and not tried again.
    {
        FileChooser chooser;
        CHECK(chooser.usable());
        QList<int> unavailable;
        QObject::connect(&chooser, &FileChooser::unavailable, [&](int r) { unavailable << r; });
        const int r = chooser.ask(nullptr, { { QStringLiteral("mode"), QStringLiteral("open") } });
        CHECK(until([&] { return !unavailable.isEmpty(); }));
        CHECK(unavailable == QList<int> { r });
        CHECK(!chooser.usable());
    }

    Portal portal;
    CHECK(portal.bus.registerObject(QStringLiteral("/org/freedesktop/portal/desktop"), &portal, QDBusConnection::ExportAllSlots));
    CHECK(portal.bus.registerService(QStringLiteral("org.freedesktop.portal.Desktop")));

    FileChooser chooser;
    QList<QPair<int, QStringList>> chosen;
    QList<int> cancelled, unavailable;
    QObject::connect(&chooser, &FileChooser::chosen, [&](int r, const QStringList &u) { chosen.append({ r, u }); });
    QObject::connect(&chooser, &FileChooser::cancelled, [&](int r) { cancelled << r; });
    QObject::connect(&chooser, &FileChooser::unavailable, [&](int r) { unavailable << r; });

    // Opening one file, in a folder, with filters.
    const QString folder = QDir::tempPath();
    portal.uris = QStringList { QStringLiteral("file:///tmp/a%20b.html") };
    int r = chooser.ask(nullptr, { { QStringLiteral("mode"), QStringLiteral("open") },
                                   { QStringLiteral("title"), QStringLiteral("Import bookmarks") },
                                   { QStringLiteral("folder"), QUrl::fromLocalFile(folder).toString() },
                                   { QStringLiteral("filters"), QStringList { QStringLiteral("Bookmarks files (*.html *.htm)"),
                                                                              QStringLiteral("All files (*)") } } });
    CHECK(until([&] { return !chosen.isEmpty(); }));
    CHECK(portal.method == QStringLiteral("OpenFile"));
    CHECK(portal.title == QStringLiteral("Import bookmarks"));
    CHECK(portal.parent.isEmpty());
    CHECK(!portal.options.contains(QStringLiteral("multiple")));
    CHECK(!portal.options.contains(QStringLiteral("directory")));
    CHECK(portal.options.value(QStringLiteral("current_folder")).toByteArray() == QFile::encodeName(folder) + '\0');
    {
        const QVariant filters = portal.options.value(QStringLiteral("filters"));
        CHECK(filters.canConvert<QDBusArgument>());
        CHECK(filters.value<QDBusArgument>().currentSignature() == QStringLiteral("a(sa(us))"));
        const QVariant current = portal.options.value(QStringLiteral("current_filter"));
        CHECK(current.value<QDBusArgument>().currentSignature() == QStringLiteral("(sa(us))"));
    }
    CHECK(chosen.value(0).first == r);
    CHECK(chosen.value(0).second == portal.uris);

    // Several files.
    chosen.clear();
    portal.uris = QStringList { QStringLiteral("file:///tmp/1"), QStringLiteral("file:///tmp/2") };
    r = chooser.ask(nullptr, { { QStringLiteral("mode"), QStringLiteral("openMany") } });
    CHECK(until([&] { return !chosen.isEmpty(); }));
    CHECK(portal.options.value(QStringLiteral("multiple")).toBool());
    CHECK(chosen.value(0).second.size() == 2);

    // Saving, with a name to start from; a folder that doesn't exist isn't sent.
    chosen.clear();
    portal.uris = QStringList { QStringLiteral("file:///tmp/passwords.csv") };
    r = chooser.ask(nullptr, { { QStringLiteral("mode"), QStringLiteral("save") },
                               { QStringLiteral("name"), QStringLiteral("passwords.csv") },
                               { QStringLiteral("folder"), QStringLiteral("/no/such/folder") } });
    CHECK(until([&] { return !chosen.isEmpty(); }));
    CHECK(portal.method == QStringLiteral("SaveFile"));
    CHECK(portal.options.value(QStringLiteral("current_name")).toString() == QStringLiteral("passwords.csv"));
    CHECK(!portal.options.contains(QStringLiteral("current_folder")));
    CHECK(chosen.value(0).first == r);

    // A folder: no filters.
    chosen.clear();
    portal.uris = QStringList { QStringLiteral("file:///tmp") };
    r = chooser.ask(nullptr, { { QStringLiteral("mode"), QStringLiteral("folder") },
                               { QStringLiteral("filters"), QStringList { QStringLiteral("All files (*)") } } });
    CHECK(until([&] { return !chosen.isEmpty(); }));
    CHECK(portal.options.value(QStringLiteral("directory")).toBool());
    CHECK(!portal.options.contains(QStringLiteral("filters")));

    // Cancelled, then ended some other way.
    portal.code = 1;
    r = chooser.ask(nullptr, { { QStringLiteral("mode"), QStringLiteral("open") } });
    CHECK(until([&] { return !cancelled.isEmpty(); }));
    CHECK(cancelled == QList<int> { r });
    portal.code = 2;
    r = chooser.ask(nullptr, { { QStringLiteral("mode"), QStringLiteral("open") } });
    CHECK(until([&] { return !unavailable.isEmpty(); }));
    CHECK(unavailable == QList<int> { r });
    CHECK(chooser.usable());

    // Asked for Qt's dialog.
    qputenv("HERMOD_FILE_DIALOG", "qt");
    CHECK(!chooser.usable());
    unavailable.clear();
    r = chooser.ask(nullptr, {});
    CHECK(until([&] { return !unavailable.isEmpty(); }));

    portal.bus.unregisterService(QStringLiteral("org.freedesktop.portal.Desktop"));
    g_test_dbus_down(testBus);
    g_object_unref(testBus);
    std::printf("%s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}

#include "filechooser-test.moc"
