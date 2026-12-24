// Which site a host belongs to, which cookies "clear site data" deletes, and
// when another site's cookie is refused (src/sitedata.cpp).

#include "../src/sitedata.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QUrl>
#include <QNetworkCookie>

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

    // When cookies were made, from a file like Chromium's.
    QTemporaryDir folder;
    const QString file = folder.filePath(QStringLiteral("Cookies"));
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("made"));
        db.setDatabaseName(file);
        check(db.open(), "made-up cookie file");
        QSqlQuery q(db);
        check(q.exec(QStringLiteral("CREATE TABLE cookies (creation_utc INTEGER, host_key TEXT, name TEXT, path TEXT, value TEXT, is_secure INTEGER, expires_utc INTEGER)")), "its table");
        // 2026-12-19 00:00:00 UTC, in microseconds since 1601; the second ends then.
        check(q.exec(QStringLiteral("INSERT INTO cookies VALUES (13442112000000000, '.Example.com', 'id', '/', 'x', 1, 0), "
                                    "(13442112000000000, 'www.example.com', 'id', '/shop', 'y', 0, 13442112000000000)")), "its cookies");
    }
    QSqlDatabase::removeDatabase(QStringLiteral("made"));
    QList<SiteData::Made> made;
    check(SiteData::readCookies(file, &made) && made.size() == 2, "two cookies read");
    if (made.size() == 2) {
        check(made[0].time == QDateTime(QDate(2026, 12, 19), QTime(0, 0), QTimeZone::UTC).toMSecsSinceEpoch(), "the time is right", QString::number(made[0].time));
        check(made[0].cookie.isSecure() && !made[1].cookie.isSecure() && made[1].cookie.path() == QStringLiteral("/shop"), "with what's needed to delete it");
        check(made[0].cookie.value() == "x" && made[1].cookie.value() == "y", "and with its value");
        check(made[0].cookie.isSessionCookie() && made[1].cookie.expirationDate() == QDateTime(QDate(2026, 12, 19), QTime(0, 0), QTimeZone::UTC),
              "and when it ends");
        check(SiteData::cookieKey(made[0].cookie) != SiteData::cookieKey(made[1].cookie), "two different cookies");
    }
    made.clear();
    check(!SiteData::readCookies(folder.filePath(QStringLiteral("none")), &made) && made.isEmpty(), "no file");
    QFile junk(folder.filePath(QStringLiteral("junk")));
    check(junk.open(QIODevice::WriteOnly) && junk.write(QByteArray(5000, 'j')) == 5000, "a damaged file is made");
    junk.close();
    check(!SiteData::readCookies(junk.fileName(), &made), "a damaged file");

    // Which cookies a request carries (a download continued outside the engine).
    {
        auto cookie = [](const char *name, const char *value, const char *domain, const char *path, bool secure, int days) {
            QNetworkCookie c(name, value);
            c.setDomain(QString::fromLatin1(domain));
            c.setPath(QString::fromLatin1(path));
            c.setSecure(secure);
            if (days != 0)
                c.setExpirationDate(QDateTime::currentDateTimeUtc().addDays(days));
            return SiteData::Made { c, 0 };
        };
        const QList<SiteData::Made> jar { cookie("site", "1", ".example.com", "/", true, 0),
                                          cookie("shop", "2", "www.example.com", "/shop", false, 30),
                                          cookie("old", "3", ".example.com", "/", false, -1),
                                          cookie("other", "4", ".example.org", "/", false, 0) };
        const QString shop = SiteData::headerFor(jar, QUrl(QStringLiteral("https://www.example.com/shop/file.zip")));
        check(shop.contains(QStringLiteral("site=1")) && shop.contains(QStringLiteral("shop=2")) && !shop.contains(QStringLiteral("old"))
                  && !shop.contains(QStringLiteral("other")), "the site's and the shop's, not expired or other sites' ones", shop);
        check(SiteData::headerFor(jar, QUrl(QStringLiteral("http://www.example.com/"))).isEmpty(), "a secure one only over https");
        check(SiteData::headerFor(jar, QUrl(QStringLiteral("https://example.com/a"))) == QStringLiteral("site=1"), "a host's own only for it");
    }

    // A colour's folders are removed by name: only names Hermod gives them.
    check(SiteData::isColourStorage(QStringLiteral("hermod-c-work")), "a colour's name");
    for (const char *bad : { "hermod", "hermod-c-", "hermod-c-../x", "hermod-c-a/b", "../hermod-c-a", "hermod-c-Work", "x-hermod-c-a" })
        check(!SiteData::isColourStorage(QString::fromUtf8(bad)), "not another folder", QString::fromUtf8(bad));

    // Forgetting sites when their last tab closes.
    {
        const QSet<QString> listed { QStringLiteral("example.com"), QStringLiteral("bank.example") };
        check(SiteData::forgets(QStringLiteral("chosen"), listed, QStringLiteral("example.com")), "chosen: a site listed");
        check(!SiteData::forgets(QStringLiteral("chosen"), listed, QStringLiteral("news.example")), "chosen: not one that isn't");
        check(!SiteData::forgets(QStringLiteral("allBut"), listed, QStringLiteral("bank.example")), "all but: not one kept");
        check(SiteData::forgets(QStringLiteral("allBut"), listed, QStringLiteral("news.example")), "all but: every other");
        check(!SiteData::forgets(QStringLiteral("off"), listed, QStringLiteral("example.com")), "off: none");
        check(!SiteData::forgets(QStringLiteral("allBut"), listed, QString()), "never a cookie without a site");

        auto cookie = [](const char *name, const char *domain) {
            QNetworkCookie c(name, "1");
            c.setDomain(QString::fromUtf8(domain));
            return c;
        };
        const QList<QNetworkCookie> jar { cookie("a", ".example.com"), cookie("b", "www.example.com"), cookie("c", "shop.example.com"),
                                          cookie("d", ".bank.example"), cookie("e", "news.example"), cookie("f", "127.0.0.1"),
                                          cookie("g", "localhost") };
        auto names = [](const QList<QNetworkCookie> &list) {
            QStringList out;
            for (const QNetworkCookie &c : list)
                out << QString::fromUtf8(c.name());
            return out.join(QLatin1Char(','));
        };
        const QStringList chosen { QStringLiteral("www.example.com"), QStringLiteral("127.0.0.1") };
        QStringList sites;
        QString got = names(SiteData::toForget(jar, QStringLiteral("chosen"), chosen, {}, &sites));
        check(got == QStringLiteral("a,b,c,f"), "chosen: a site with the names under it, and an address", got);
        check(sites.join(QLatin1Char(',')) == QStringLiteral("127.0.0.1,example.com"), "the sites that went", sites.join(QLatin1Char(',')));
        got = names(SiteData::toForget(jar, QStringLiteral("chosen"), chosen, { QStringLiteral("shop.example.com") }));
        check(got == QStringLiteral("f"), "not a site still open in a tab", got);
        got = names(SiteData::toForget(jar, QStringLiteral("allBut"), { QStringLiteral("bank.example"), QStringLiteral("localhost") },
                                       { QStringLiteral("news.example") }));
        check(got == QStringLiteral("a,b,c,f"), "all but those kept and those open", got);
        check(SiteData::toForget(jar, QStringLiteral("off"), chosen, {}).isEmpty(), "off: nothing");
    }

    if (failures)
        std::fprintf(stderr, "%d failed\n", failures);
    else
        std::printf("sitedata: all passed\n");
    return failures ? 1 : 0;
}
