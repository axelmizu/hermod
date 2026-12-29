// Which sites get another user agent (src/siteagent.cpp): Google's sign-in
// alone, never a look-alike address.
#include "../src/siteagent.h"

#include <QCoreApplication>
#include <QUrl>
#include <cstdio>

static int failures = 0;

static void check(bool ok, const char *what)
{
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok)
        ++failures;
}

static bool firefox(const char *url)
{
    return SiteAgent::forUrl(QUrl(QString::fromUtf8(url))) == SiteAgent::firefox();
}

static bool own(const char *url)
{
    return SiteAgent::forUrl(QUrl(QString::fromUtf8(url))).isEmpty();
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QByteArray ua = SiteAgent::firefox();
    check(ua.startsWith("Mozilla/5.0 (X11; Linux ") && ua.contains("; rv:") && ua.contains(") Gecko/20100101 Firefox/"),
          "Firefox's user agent, for Linux");
    check(!ua.contains("Chrome") && !ua.contains("QtWebEngine"), "nothing of Chrome or Qt in it");

    check(firefox("https://accounts.google.com/v3/signin/identifier?hl=en"), "Google's sign-in");
    check(firefox("https://ACCOUNTS.Google.com/ServiceLogin"), "whatever its letters' case");
    check(firefox("http://accounts.google.com/"), "over http too (it's sent on to https)");
    check(own("https://www.google.com/search?q=accounts.google.com"), "not Google's search");
    check(own("https://myaccount.google.com/"), "not other Google sites");
    check(own("https://accounts.google.com.example.net/"), "not an address that starts like it");
    check(own("https://example.net/accounts.google.com"), "not a page with it in its path");
    check(own("https://example.net/?r=https://accounts.google.com/"), "nor in its query");
    check(own("wss://accounts.google.com/"), "only pages and their requests (http, https)");
    check(own("https://chromewebstore.google.com/"), "the Chrome Web Store keeps Hermod's own (it wants Chrome)");

    const QString js = SiteAgent::script();
    check(js.contains(QStringLiteral("location.hostname !== 'accounts.google.com') return;")), "the script does nothing elsewhere");
    check(js.contains(QStringLiteral("location.protocol !== 'https:'")), "nor on http");
    check(js.contains(QLatin1Char('"') + QString::fromLatin1(ua) + QLatin1Char('"')), "it gives scripts the same user agent");
    check(js.contains(QStringLiteral("define('userAgent'")) && js.contains(QStringLiteral("define('appVersion', '5.0 (X11)')")),
          "navigator.userAgent and appVersion, as Firefox has them");

    if (failures)
        std::fprintf(stderr, "%d failed\n", failures);
    else
        std::printf("siteagent: all passed\n");
    return failures ? 1 : 0;
}
