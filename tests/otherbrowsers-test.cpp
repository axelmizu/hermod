// The other browsers (src/otherbrowsers.cpp), among made-up menu entries, and
// opening a page in one: a script that writes down what it was given.
#include "../src/otherbrowsers.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QThread>
#include <QVariantMap>
#include <cstdio>

static int failures = 0;

static void check(bool ok, const char *what)
{
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok)
        ++failures;
}

static void write(const QString &path, const QByteArray &text, bool program = false)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        qFatal("can't write a test file");
    f.write(text);
    if (program)
        f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
}

int main(int argc, char **argv)
{
    QTemporaryDir dir;
    const QString apps = dir.filePath(QStringLiteral("data/applications"));
    QDir().mkpath(apps);
    QDir().mkpath(dir.filePath(QStringLiteral("config")));
    // Before GLib looks at them.
    qputenv("XDG_DATA_HOME", QFile::encodeName(dir.filePath(QStringLiteral("data"))));
    qputenv("XDG_DATA_DIRS", QFile::encodeName(dir.filePath(QStringLiteral("none"))));
    qputenv("XDG_CONFIG_HOME", QFile::encodeName(dir.filePath(QStringLiteral("config"))));
    qputenv("XDG_CONFIG_DIRS", QFile::encodeName(dir.filePath(QStringLiteral("none"))));
    qputenv("HERMOD_TEST_STEPS", "x");
    qputenv("QT_WAYLAND_DISABLED_INTERFACES", "x");
    QCoreApplication app(argc, argv);

    const QString out = dir.filePath(QStringLiteral("out")), script = dir.filePath(QStringLiteral("browser.sh"));
    write(script, "#!/bin/sh\nprintf '%s|%s|%s|%s' \"$#\" \"$1\" \"$HERMOD_TEST_STEPS\" \"$QT_WAYLAND_DISABLED_INTERFACES\" > '"
                      + QFile::encodeName(out) + ".part'\nmv '" + QFile::encodeName(out) + ".part' '" + QFile::encodeName(out) + "'\n", true);
    const auto entry = [&](const char *file, const char *name, const char *categories, const char *types, const char *more = "") {
        write(apps + QLatin1Char('/') + QString::fromLatin1(file), QByteArray("[Desktop Entry]\nType=Application\nName=") + name + "\nExec="
              + QFile::encodeName(script) + " %u\nCategories=" + categories + "\nMimeType=" + types + "\n" + more);
    };
    const char *web = "text/html;x-scheme-handler/http;x-scheme-handler/https;";
    entry("zebra.desktop", "Zebra", "Network;WebBrowser;", web);
    entry("aurora.desktop", "Aurora", "Network;WebBrowser;", web);
    entry("standard.desktop", "Standard", "Network;WebBrowser;", web);
    entry("hidden.desktop", "Hidden", "Network;WebBrowser;", web, "NoDisplay=true\n");
    entry("mail.desktop", "Mail", "Network;Email;", web);
    entry("files.desktop", "Files", "Network;WebBrowser;", "text/html;");
    entry("org.valkyrieos.Browser.desktop", "Hermod", "Network;WebBrowser;", web);
    entry("org.valkyrieos.Browser.mail-3fa9c1.desktop", "Site app", "Network;WebBrowser;", web);
    write(dir.filePath(QStringLiteral("config/mimeapps.list")), "[Default Applications]\nx-scheme-handler/https=standard.desktop\n");

    QStringList names;
    for (const QVariant &b : OtherBrowsers::list())
        names.append(b.toMap().value(QStringLiteral("name")).toString());
    std::printf("      found: %s\n", qPrintable(names.join(QStringLiteral(", "))));
    check(names == QStringList({ QStringLiteral("Standard"), QStringLiteral("Aurora"), QStringLiteral("Zebra") }),
          "the browsers, the default one first; not Hermod, its site apps, hidden ones or other programs");

    const QString zebra = QStringLiteral("zebra.desktop");
    check(!OtherBrowsers::open(zebra, QStringLiteral("file:///etc/passwd")) && !OtherBrowsers::open(zebra, QStringLiteral("javascript:alert(1)"))
              && !OtherBrowsers::open(zebra, QStringLiteral("--help")) && !OtherBrowsers::open(zebra, QString()),
          "only web pages are opened");
    check(!OtherBrowsers::open(QStringLiteral("mail.desktop"), QStringLiteral("https://example.net/"))
              && !OtherBrowsers::open(QStringLiteral("org.valkyrieos.Browser.desktop"), QStringLiteral("https://example.net/")),
          "and only in one of those browsers");
    check(!QFile::exists(out), "nothing was started for them");

    check(OtherBrowsers::open(zebra, QStringLiteral("https://example.net/login?a=1&b=$(id);c d")), "a page opens");
    for (int i = 0; i < 100 && !QFile::exists(out); ++i)
        QThread::msleep(50);
    QFile f(out);
    const QByteArray got = f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    std::printf("      given: %s\n", got.constData());
    check(got == "1|https://example.net/login?a=1&b=$(id);c%20d||", "as one address, without Hermod's own settings");

    if (failures)
        std::fprintf(stderr, "%d failed\n", failures);
    else
        std::printf("otherbrowsers: all passed\n");
    return failures ? 1 : 0;
}
