// Taking tracking parameters out of addresses with AdGuard's $removeparam
// rules (src/linkclean.cpp). With a copy of AdGuard's URL Tracking filter as
// the argument, it also reads that and times it.

#include "../src/linkclean.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>

#include <cstdio>

static int failures = 0;

static void check(bool ok, const char *what, const QString &got = QString())
{
    if (!ok) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s %s\n", what, qPrintable(got));
    }
}

static void same(const LinkCleaner &c, const char *address, const char *expected, const char *removed = nullptr)
{
    QStringList gone;
    const QString got = c.clean(QUrl(QString::fromUtf8(address)), &gone).toString(QUrl::FullyEncoded);
    check(got == QString::fromUtf8(expected), address, QStringLiteral("-> ") + got);
    if (removed)
        check(gone.join(QLatin1Char(',')) == QString::fromUtf8(removed), address,
              QStringLiteral("removed ") + gone.join(QLatin1Char(',')));
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    LinkCleaner c;
    c.addList(QByteArrayLiteral(
        "! Title: made up\n"
        "$removeparam=utm_source\n"
        "$removeparam=utm_medium\n"
        "$removeparam=fbclid\n"
        "$removeparam=/^utm_/\n"
        "$removeparam=/^__s=[A-Za-z0-9]{6\\,}/,domain=~keep.example\n"
        "$removeparam=gclid,domain=shop.example|~outlet.shop.example\n"
        "||news.example^$removeparam=ref\n"
        "||news.example/story$removeparam=from\n"
        "||search.example/?q=*&t=$document,removeparam=t\n"
        "||api.example^$removeparam=sid,xmlhttprequest\n"
        "||both.example^$removeparam=sid,xmlhttprequest,document\n"
        "||all.example/landing$removeparam\n"
        "||only.example^$removeparam=~id\n"
        "?from=glia^$removeparam=from\n"
        "@@||archive.example^$removeparam\n"
        "@@||partner.example^$removeparam=fbclid\n"
        "||weird.example^$removeparam=x,third-party\n"
        "||weird.example^$removeparam=y,~document\n"
        "||weird.example^$removeparam=z,app=org.example\n"
        "||bad.example^$removeparam=x,badfilter\n"
        "||bad.example^$removeparam=/[/\n"
        "! a comment $removeparam=nothing\n"
        "example.com##.ad\n"
        "||ads.example^\n"));

    // Nothing to take: the same address.
    same(c, "https://plain.example/page", "https://plain.example/page");
    same(c, "https://plain.example/page?id=4&q=boats", "https://plain.example/page?id=4&q=boats");
    same(c, "https://plain.example/page#utm_source=x", "https://plain.example/page#utm_source=x");
    // By name and by a regular expression, in order, keeping the rest as written.
    same(c, "https://plain.example/a?utm_source=mail&id=7&fbclid=Ab_12&utm_campaign=winter",
         "https://plain.example/a?id=7", "utm_source,fbclid,utm_campaign");
    same(c, "https://plain.example/a?fbclid=x", "https://plain.example/a", "fbclid");
    same(c, "https://plain.example/a?fbclid=x#top", "https://plain.example/a#top");
    same(c, "https://plain.example/a?q=caf%C3%A9&utm_medium=x&n=a%20b", "https://plain.example/a?q=caf%C3%A9&n=a%20b");
    // Names are compared as they are: "FBCLID" isn't "fbclid", and
    // "fbclid2" isn't either; a value that happens to be one stays.
    same(c, "https://plain.example/a?FBCLID=1&fbclid2=1&x=fbclid", "https://plain.example/a?FBCLID=1&fbclid2=1&x=fbclid");
    // A name written with percent signs is still the name.
    same(c, "https://plain.example/a?%66bclid=1&k=2", "https://plain.example/a?k=2");
    // http too, but not other kinds of address.
    same(c, "http://plain.example/?utm_source=x", "http://plain.example/");
    same(c, "ftp://plain.example/?utm_source=x", "ftp://plain.example/?utm_source=x");
    // With a value: the regular expression sees name=value; ~keep.example is left out.
    same(c, "https://plain.example/?__s=abc123", "https://plain.example/");
    same(c, "https://plain.example/?__s=ab", "https://plain.example/?__s=ab");
    same(c, "https://www.keep.example/?__s=abc123", "https://www.keep.example/?__s=abc123");
    // Only on the sites named, and not on the one left out.
    same(c, "https://shop.example/?gclid=1", "https://shop.example/");
    same(c, "https://www.shop.example/?gclid=1", "https://www.shop.example/");
    same(c, "https://outlet.shop.example/?gclid=1", "https://outlet.shop.example/?gclid=1");
    same(c, "https://other.example/?gclid=1", "https://other.example/?gclid=1");
    // A site's own rules, with its names under it, not a name that ends the same.
    same(c, "https://news.example/a?ref=tw&id=1", "https://news.example/a?id=1");
    same(c, "https://m.news.example/a?ref=tw", "https://m.news.example/a");
    same(c, "https://fakenews.example/a?ref=tw", "https://fakenews.example/a?ref=tw");
    same(c, "https://news.example/story/1?from=x", "https://news.example/story/1");
    same(c, "https://news.example/other?from=x", "https://news.example/other?from=x");
    // A pattern with a "*" and "&" in it.
    same(c, "https://search.example/?q=boats&t=h_&ia=web", "https://search.example/?q=boats&ia=web");
    same(c, "https://search.example/?t=h_&q=boats", "https://search.example/?t=h_&q=boats");
    // Rules for requests a page makes itself, not for addresses opened.
    same(c, "https://api.example/?sid=1", "https://api.example/?sid=1");
    same(c, "https://both.example/?sid=1", "https://both.example/");
    // Every parameter, and every one but one.
    same(c, "https://all.example/landing?a=1&b=2", "https://all.example/landing");
    same(c, "https://all.example/other?a=1", "https://all.example/other?a=1");
    same(c, "https://only.example/p?a=1&id=5&b=2", "https://only.example/p?id=5");
    // A pattern without a site.
    same(c, "https://any.example/?from=glia&x=1", "https://any.example/?x=1");
    same(c, "https://any.example/?from=gliamore", "https://any.example/?from=gliamore");
    // Exceptions: all rules, or the rule of one name.
    same(c, "https://archive.example/web/?utm_source=x&fbclid=y", "https://archive.example/web/?utm_source=x&fbclid=y");
    same(c, "https://partner.example/?utm_source=x&fbclid=y", "https://partner.example/?fbclid=y");
    // Rules Hermod can't follow are left out, not guessed at.
    same(c, "https://weird.example/?x=1&y=2&z=3", "https://weird.example/?x=1&y=2&z=3");
    same(c, "https://bad.example/?x=1", "https://bad.example/?x=1");
    // Empty parts and a lone "?" don't trip it up.
    same(c, "https://plain.example/?&utm_source=1&&k=2", "https://plain.example/?&&k=2");
    same(c, "https://plain.example/?", "https://plain.example/?");
    same(c, "https://user@plain.example:8443/p?utm_source=1", "https://user@plain.example:8443/p");
    check(c.ruleCount() == 15, "rules read", QString::number(c.ruleCount()));

    // The real list, if there is one.
    if (argc > 1) {
        QFile f(QString::fromLocal8Bit(argv[1]));
        check(f.open(QIODevice::ReadOnly), "open the list");
        const QByteArray text = f.readAll();
        QElapsedTimer t;
        t.start();
        LinkCleaner real;
        real.addList(text);
        const qint64 readMs = t.elapsed();
        std::printf("%d rules read in %lld ms\n", real.ruleCount(), static_cast<long long>(readMs));
        check(real.ruleCount() > 1000, "rules in the real list");
        QStringList gone;
        const QUrl tracked(QStringLiteral("https://www.example.org/article?utm_source=newsletter&utm_medium=email&id=42&fbclid=IwAR0abc&gclid=Cj0K"));
        const QString got = real.clean(tracked, &gone).toString();
        std::printf("%s\n  -> %s (%s)\n", qPrintable(tracked.toString()), qPrintable(got), qPrintable(gone.join(QLatin1Char(','))));
        check(got == QStringLiteral("https://www.example.org/article?id=42"), "real list cleans", got);
        const QUrl plain(QStringLiteral("https://www.example.org/search?q=boats&page=2"));
        check(real.clean(plain) == plain, "real list leaves plain parameters");
        const QUrl bare(QStringLiteral("https://www.example.org/article"));
        // How long it takes, for an address with parameters and one without.
        const int rounds = 20000;
        t.restart();
        for (int i = 0; i < rounds; ++i)
            real.clean(tracked);
        const double withMs = double(t.nsecsElapsed()) / 1e6 / rounds;
        t.restart();
        for (int i = 0; i < rounds; ++i)
            real.clean(bare);
        const double withoutNs = double(t.nsecsElapsed()) / rounds;
        std::printf("%.3f ms for an address with tracking, %.0f ns for one without parameters\n", withMs, withoutNs);
    }

    if (failures)
        std::fprintf(stderr, "%d failed\n", failures);
    else
        std::printf("all passed\n");
    return failures ? 1 : 0;
}
