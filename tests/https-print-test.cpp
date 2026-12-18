// HTTPS-only mode's rules (src/https.cpp) and how the paper chosen in the
// desktop's print dialog is read (src/printer.cpp).

#include "../src/https.h"
#include "../src/printer.h"

#include <QCoreApplication>
#include <QPageSize>

#include <cstdio>

static int failures = 0;

static void check(bool ok, const char *what, const QString &got = QString())
{
    if (!ok) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s %s\n", what, qPrintable(got));
    }
}

static QVariantMap setup(std::initializer_list<std::pair<const char *, QVariant>> pairs)
{
    QVariantMap map;
    for (const auto &[key, value] : pairs)
        map.insert(QLatin1String(key), value);
    return map;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    // Left on http://: this computer and the local network.
    for (const char *host : { "localhost", "LOCALHOST", "app.localhost", "127.0.0.1", "127.8.9.1", "[::1]", "::1",
                              "10.0.0.1", "172.16.4.2", "172.31.255.255", "192.168.1.1", "169.254.10.20",
                              "100.64.0.1", "100.127.255.254", "[fe80::1]", "[fd12:3456::1]",
                              "router", "nas.local", "printer.lan", "pi.home.arpa", "db.internal", "nas.local.", "" })
        check(Https::isLocalHost(QLatin1String(host)), "should be local:", QLatin1String(host));
    // Asked for over https://: everything else.
    for (const char *host : { "example.com", "www.example.com", "8.8.8.8", "1.1.1.1", "172.32.0.1", "100.128.0.1",
                              "192.169.1.1", "[2001:db8::1]", "local.example.com", "lan.example.org",
                              "example.localhost.com", "internal.example.net" })
        check(!Https::isLocalHost(QLatin1String(host)), "should not be local:", QLatin1String(host));

    const auto upgraded = [](const char *url) { return Https::upgradedUrl(QLatin1String(url)); };
    check(upgraded("http://example.com/a?b=1#c") == QLatin1String("https://example.com/a?b=1#c"), "upgrade",
          upgraded("http://example.com/a?b=1#c"));
    check(upgraded("http://example.com:80/") == QLatin1String("https://example.com/"), "port 80 dropped",
          upgraded("http://example.com:80/"));
    check(upgraded("http://example.com:8080/x") == QLatin1String("https://example.com:8080/x"), "other port kept",
          upgraded("http://example.com:8080/x"));
    check(upgraded("http://user@example.com/") == QLatin1String("https://user@example.com/"), "user kept",
          upgraded("http://user@example.com/"));

    // Paper: by size first (the GTK dialog's mm), then by its PPD name, else A4.
    const auto paper = [](const QVariantMap &s) { return QPageSize::PageSizeId(Printer::pageSizeId(s)); };
    check(paper(setup({ { "Width", 148.0 }, { "Height", 210.0 } })) == QPageSize::A5, "A5 by size");
    check(paper(setup({ { "Width", 215.9 }, { "Height", 279.4 } })) == QPageSize::Letter, "Letter by size");
    check(paper(setup({ { "Width", 215.9 }, { "Height", 355.6 } })) == QPageSize::Legal, "Legal by size");
    check(paper(setup({ { "Width", 210.2 }, { "Height", 297.1 } })) == QPageSize::A4, "A4 by nearly its size");
    check(paper(setup({ { "PPDName", QStringLiteral("Letter") } })) == QPageSize::Letter, "Letter by name");
    check(paper(setup({ { "PPDName", QStringLiteral("a3") } })) == QPageSize::A3, "A3 by name");
    // (In printer names "B5" is the Japanese size; ISO B5 is "ISOB5".)
    check(paper(setup({ { "Width", 123.0 }, { "Height", 45.0 }, { "PPDName", QStringLiteral("B5") } })) == QPageSize::JisB5,
          "an odd size falls back to the name");
    check(paper(setup({ { "PPDName", QStringLiteral("ISOB5") } })) == QPageSize::B5, "ISO B5 by name");
    check(paper(setup({ { "Width", 123.0 }, { "Height", 45.0 } })) == QPageSize::A4, "an odd size with no name: A4");
    check(paper(QVariantMap()) == QPageSize::A4, "nothing: A4");

    check(Printer::landscape(setup({ { "Orientation", QStringLiteral("landscape") } })), "landscape");
    check(Printer::landscape(setup({ { "Orientation", QStringLiteral("reverse_landscape") } })), "reverse landscape");
    check(!Printer::landscape(setup({ { "Orientation", QStringLiteral("portrait") } })), "portrait");
    check(!Printer::landscape(QVariantMap()), "no orientation: portrait");

    if (failures == 0)
        std::printf("all https and print checks passed\n");
    return failures == 0 ? 0 : 1;
}
