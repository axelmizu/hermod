// Which site a host belongs to, which cookies "clear site data" deletes, and
// when another site's cookie is refused (src/sitedata.cpp).

#include "../src/sitedata.h"

#include <QCoreApplication>

#include <cstdio>

static int failures = 0;

static void check(bool ok, const char *what, const QString &got = QString())
{
    if (!ok) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s %s\n", what, qPrintable(got));
    }
}

static void site(const char *host, const char *expected)
{
    const QString got = SiteData::siteOf(QString::fromUtf8(host));
    check(got == QString::fromUtf8(expected), host, QStringLiteral("-> ") + got);
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    // A site is the part of the name its owner registered.
    site("example.com", "example.com");
    site("www.example.com", "example.com");
    site("a.b.c.example.com", "example.com");
    site("WWW.Example.COM.", "example.com");
    site("www.bbc.co.uk", "bbc.co.uk");
    site("someone.github.io", "someone.github.io");
    site("www.bücher.de", "bücher.de");
    site("www.xn--bcher-kva.de", "bücher.de");
    // Without a registered name: the host as it is.
    site("co.uk", "co.uk");
    site("localhost", "localhost");
    site("nas.local", "nas.local");
    site("127.0.0.1", "127.0.0.1");
    site("192.168.1.20", "192.168.1.20");
    site("::1", "::1");
    site("fe80::1", "fe80::1");
    site("", "");

    // A cookie belongs to the site and every name under it.
    struct Belongs { const char *domain, *site; bool expected; };
    for (const Belongs &b : { Belongs { "example.com", "example.com", true },
                              Belongs { ".example.com", "example.com", true },
                              Belongs { "shop.example.com", "example.com", true },
                              Belongs { ".Shop.EXAMPLE.com", "example.com", true },
                              Belongs { "notexample.com", "example.com", false },
                              Belongs { "example.com.evil.net", "example.com", false },
                              Belongs { "example.org", "example.com", false },
                              Belongs { "example.com", "", false },
                              Belongs { "127.0.0.1", "127.0.0.1", true },
                              Belongs { "10.0.0.1", "127.0.0.1", false } })
        check(SiteData::cookieBelongsTo(QLatin1String(b.domain), QString::fromUtf8(b.site)) == b.expected,
              b.expected ? "should belong:" : "shouldn't belong:", QLatin1String(b.domain) + QStringLiteral(" / ") + QLatin1String(b.site));

    // Another site's cookie inside a page is refused while the setting is
    // on, unless the page's site is allowed; the page's own never are.
    const QSet<QString> none;
    const QSet<QString> allowed { QStringLiteral("example.com") };
    const QSet<QString> lan { QStringLiteral("192.168.1.20") };
    check(SiteData::refuse(true, true, QStringLiteral("news.example.org"), none), "third-party should be refused");
    check(!SiteData::refuse(true, false, QStringLiteral("news.example.org"), none), "first-party should be kept");
    check(!SiteData::refuse(false, true, QStringLiteral("news.example.org"), none), "setting off: should be kept");
    check(!SiteData::refuse(true, true, QStringLiteral("www.example.com"), allowed), "allowed site: should be kept");
    check(!SiteData::refuse(true, true, QStringLiteral("EXAMPLE.com"), allowed), "allowed site, other case: should be kept");
    check(SiteData::refuse(true, true, QStringLiteral("example.org"), allowed), "site not allowed: should be refused");
    check(SiteData::refuse(true, true, QStringLiteral("notexample.com"), allowed), "look-alike site: should be refused");
    check(!SiteData::refuse(true, true, QStringLiteral("192.168.1.20"), lan), "allowed address: should be kept");
    check(SiteData::refuse(true, true, QStringLiteral("10.0.1.20"), lan), "other address: should be refused");

    if (failures)
        std::fprintf(stderr, "%d failed\n", failures);
    else
        std::printf("sitedata: all passed\n");
    return failures ? 1 : 0;
}
