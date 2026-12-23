// Leaving the window icon out on Odin (src/odinicon.cpp): what the variable
// becomes, and when.
#include "../src/odinicon.h"

#include <QFile>
#include <QTemporaryDir>

#include <cstdio>

static int failures = 0;

static void check(bool ok, const char *what, const QByteArray &got = QByteArray())
{
    std::printf("%s %s %s\n", ok ? "ok  " : "FAIL", what, got.constData());
    if (!ok)
        ++failures;
}

int main()
{
    using OdinIcon::disabledInterfaces;
    const QByteArray icon = "xdg_toplevel_icon_manager_v1";
    QByteArray got = disabledInterfaces("");
    check(got == icon, "empty: just the icon's", got);
    got = disabledInterfaces("wp_fractional_scale_manager_v1");
    check(got == "wp_fractional_scale_manager_v1," + icon, "another one stays first", got);
    got = disabledInterfaces("a,b,");
    check(got == "a,b," + icon, "no empty name after a comma at the end", got);
    got = disabledInterfaces("a, " + icon + " ,b");
    check(got == "a, " + icon + " ,b", "already there, with spaces: unchanged", got);
    got = disabledInterfaces("xdg_toplevel_icon_manager_v10");
    check(got == "xdg_toplevel_icon_manager_v10," + icon, "only the whole name counts", got);

    QTemporaryDir folder;
    check(!OdinIcon::onOdin(QString()), "no runtime folder: not Odin");
    check(!OdinIcon::onOdin(folder.path()), "no socket: not Odin");
    QTemporaryDir nested;
    QFile version(nested.path() + QStringLiteral("/odin-version"));
    check(version.open(QIODevice::WriteOnly) && version.write("0.1.0") == 5, "the version file");
    version.close();
    check(OdinIcon::onOdin(nested.path()), "with the version file (a nested Odin has only that): Odin");
    QFile socket(folder.path() + QStringLiteral("/odin.sock"));
    check(socket.open(QIODevice::WriteOnly), "a stand-in for the socket");
    socket.close();
    check(OdinIcon::onOdin(folder.path()), "with the socket: Odin");

    qunsetenv("QT_WAYLAND_DISABLED_INTERFACES");
    qputenv("XDG_RUNTIME_DIR", QByteArray());
    check(!OdinIcon::apply() && qgetenv("QT_WAYLAND_DISABLED_INTERFACES").isEmpty(), "elsewhere: left alone");
    qputenv("XDG_RUNTIME_DIR", folder.path().toLocal8Bit());
    bool changed = OdinIcon::apply();
    got = qgetenv("QT_WAYLAND_DISABLED_INTERFACES");
    check(changed && got == icon, "on Odin: set", got);
    changed = OdinIcon::apply();
    got = qgetenv("QT_WAYLAND_DISABLED_INTERFACES");
    check(!changed && got == icon, "a second time: unchanged", got);
    qputenv("QT_WAYLAND_DISABLED_INTERFACES", "wp_viewporter");
    changed = OdinIcon::apply();
    got = qgetenv("QT_WAYLAND_DISABLED_INTERFACES");
    check(changed && got == "wp_viewporter," + icon, "what was set stays", got);

    std::printf(failures ? "%d failed\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
