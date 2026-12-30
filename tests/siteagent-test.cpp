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

    const auto refused = [](const char *url) { return SiteAgent::refused(QUrl(QString::fromUtf8(url))); };
    check(refused("https://accounts.google.com/v3/signin/rejected?continue=x&rrk=1"), "Google's page saying no");
    check(refused("https://accounts.google.com/signin/rejected"), "without a version too");
    check(!refused("https://accounts.google.com/v3/signin/identifier"), "not its email page");
    check(!refused("https://accounts.google.com/v3/signin/challenge/pwd?x=/signin/rejected"), "nor one with it in its query");
    check(!refused("http://accounts.google.com/v3/signin/rejected"), "nor over http");
    check(!refused("https://accounts.google.com.example.net/v3/signin/rejected") && !refused("https://example.net/v3/signin/rejected"),
          "nor another site's");

    const auto again = [](const char *page, const char *from) {
        return SiteAgent::startAgainAt(QUrl(QString::fromUtf8(page)), QUrl(QString::fromUtf8(from))).toString();
    };
    const char *mail = "https://accounts.google.com/v3/signin/rejected?continue=https%3A%2F%2Fmail.google.com%2Fmail%2F&hl=en";
    const QString start = QStringLiteral("https://accounts.google.com/");
    check(again(mail, "https://github.com/login") == QStringLiteral("https://github.com/login"), "start again at the site they came from");
    check(again(mail, "") == QStringLiteral("https://mail.google.com/mail/"), "or where Google was to go on to");
    check(again(mail, "https://accounts.google.com/x") == QStringLiteral("https://mail.google.com/mail/"), "never at the sign-in itself");
    check(again("https://accounts.google.com/v3/signin/rejected", "") == start, "or at Google's sign-in's start");
    check(again("https://accounts.google.com/v3/signin/rejected?continue=https%3A%2F%2Fexample.net%2F", "") == start,
          "not at another site named in the address");
    check(again("https://accounts.google.com/v3/signin/rejected?continue=https%3A%2F%2Fnotgoogle.com%2F", "") == start
          && again("https://accounts.google.com/v3/signin/rejected?continue=http%3A%2F%2Fmail.google.com%2F", "") == start,
          "nor a look-alike, nor over http");
    check(again(mail, "file:///etc/passwd") == QStringLiteral("https://mail.google.com/mail/"), "nor at a file");

    if (failures)
        std::fprintf(stderr, "%d failed\n", failures);
    else
        std::printf("siteagent: all passed\n");
    return failures ? 1 : 0;
}
