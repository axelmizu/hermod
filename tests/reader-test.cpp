// Reader view's page (src/reader.cpp): what the page supplied is escaped or
// cleaned, the colours are checked, and it never gets too big to show.
#include "../src/reader.h"

#include <QCoreApplication>
#include <QTextStream>

static int failures = 0;

static void check(bool ok, const char *what, const QString &got = QString())
{
    QTextStream out(stdout);
    out << (ok ? "ok    " : "FAIL  ") << what;
    if (!ok && !got.isEmpty())
        out << "  (" << got.left(300) << ")";
    out << Qt::endl;
    if (!ok)
        ++failures;
}

static QString s(const char *text) { return QString::fromUtf8(text); }

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QVariantMap look { { s("bg"), s("#101010") }, { s("text"), s("#eeeeee") }, { s("accent"), s("#ff88C0D0") },
                             { s("subtext"), s("red; } body { display: none") }, { s("light"), false }, { s("font"), s("serif") } };
    QVariantMap article { { s("title"), s("A <b>title</b> & more %1") }, { s("byline"), s("By Someone") },
                          { s("siteName"), QString() }, { s("url"), s("https://news.example/a/b?c=1&d=2") },
                          { s("words"), 1150 }, { s("lang"), s("en-GB") }, { s("dir"), s("rtl\" onload=\"x") },
                          { s("content"), s("<p>Text</p><script>alert(1)</script><SCRIPT src=x></SCRIPT>"
                                            "<iframe src=\"https://ads.example/\"></iframe><meta http-equiv=\"refresh\" content=\"0;url=https://elsewhere.example/\">"
                                            "<base href=\"https://elsewhere.example/\"><link rel=stylesheet href=x><p>More</p>") } };
    QString page = Reader::page(article, look);

    check(page.contains(s("<title>A &lt;b&gt;title&lt;/b&gt; &amp; more %1</title>")) && page.contains(s("<h1>A &lt;b&gt;title")),
          "the title is escaped", page.left(400));
    check(page.contains(s("<p class=\"site\">news.example</p>")), "no site name: the host");
    check(page.contains(s("By Someone · 5 min read")), "byline and minutes (1150 words)");
    check(page.contains(s("<html lang=\"en-GB\" data-font=\"serif\">")), "lang kept, a bad dir dropped, the font");
    check(!page.contains(s("<script"), Qt::CaseInsensitive) && !page.contains(s("<iframe")) && !page.contains(s("refresh"))
                  && !page.contains(s("elsewhere.example")) && !page.contains(s("<link")),
          "scripts, frames, meta, base and link removed from the article");
    check(page.contains(s("<p>Text</p>")) && page.contains(s("<p>More</p>")), "the article's text kept");
    check(page.contains(s("Content-Security-Policy")) && page.contains(s("default-src 'none'")), "a policy that lets nothing run");
    check(page.contains(s("background: #101010")) && page.contains(s("color: #88C0D0")), "colours, alpha moved last",
          page.mid(page.indexOf(s("a { color")), 30));
    check(!page.contains(s("display: none")) && page.contains(s("color: #8A93A6")), "a bad colour gets the default");
    check(page.contains(s("<a href=\"https://news.example/a/b?c=1&amp;d=2\">Original page</a>")), "a link to the page");

    article[s("url")] = s("javascript:alert(1)");
    article[s("words")] = 0;
    page = Reader::page(article, QVariantMap { { s("light"), true } });
    check(!page.contains(s("Original page")) && !page.contains(s("javascript:")), "no link to a page that isn't on the web");
    check(!page.contains(s("min read")) && page.contains(s("data-font=\"sans\"")) && page.contains(s("color-scheme: light")),
          "no words: no minutes; sans by default; light");

    // Too big: pictures inside the page go; still too big: nothing.
    const QString picture = s("<img src=\"data:image/png;base64,") + QString(400 * 1000, QLatin1Char('A')) + s("\" alt=\"p\">");
    article[s("content")] = s("<p>Words</p>") + picture + picture + picture + picture;
    page = Reader::page(article, look);
    check(!page.isEmpty() && !page.contains(s("data:image")) && page.contains(s("<img alt=\"p\">")),
          "too big: pictures inside the page removed", QString::number(page.size()));
    article[s("content")] = s("<p>") + QString(Reader::maxPageBytes, QLatin1Char('w')) + s("</p>");
    check(Reader::page(article, look).isEmpty(), "too much text: nothing");

    QTextStream(stdout) << (failures ? "FAILED: " : "all passed") << (failures ? QString::number(failures) : QString()) << Qt::endl;
    return failures ? 1 : 0;
}
