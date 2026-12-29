// Pages of the reading list kept to read offline (src/offline.cpp): which
// pictures, the article's HTML, keeping within the space chosen, copies of
// read pages going, and what's left after a restart.
//
// offline-test full <folder>: keeping where the disk is full, for real. Run it
// on a small disk of its own, e.g. without root:
//   unshare -rm sh -c 'mount -t tmpfs -o size=2m tmpfs DIR && offline-test full DIR'
#include "../src/offline.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <cstdio>

static int failures = 0;

static void check(bool ok, const char *what, const QString &detail = QString())
{
    std::printf("%s  %s%s\n", ok ? "ok  " : "FAIL", what, detail.isEmpty() ? "" : qPrintable(QStringLiteral("  (") + detail + QLatin1Char(')')));
    if (!ok)
        ++failures;
}

static QString s(const char *text) { return QString::fromUtf8(text); }

// A data: URL of n bytes of a made-up picture.
static QString picture(int n, const char *type = "image/png")
{
    return s("data:") + s(type) + s(";base64,") + QString::fromLatin1(QByteArray(n, 'x').toBase64());
}

static int full(const QString &folder)
{
    Offline offline(folder);
    const QString url = s("https://news.example/big");
    // The disk has room at first only if it's bigger than the reserve: then
    // it's the writing that fails. Either way it's "disk".
    if (!offline.begin(url, 1e9)) {
        check(offline.status(url).value(s("state")) == s("disk"), "a disk with less free than the reserve: not begun", offline.status(url).value(s("state")).toString());
    } else {
        QString why;
        for (int i = 0; i < 40 && why.isEmpty(); ++i)
            why = offline.addPicture(url, i, picture(1000 * 1000), 1e9);
        check(why == s("disk"), "the disk filled up while keeping", why);
        offline.fail(url, why);
        check(offline.status(url).value(s("state")) == s("disk"), "said so", offline.status(url).value(s("state")).toString());
    }
    check(!QDir(folder + QLatin1Char('/') + offline.idFor(url) + s(".part")).exists(), "and nothing of it left");
    return failures ? 1 : 0;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc == 3 && QByteArray(argv[1]) == "full")
        return full(QString::fromLocal8Bit(argv[2]));

    const QString page = s("https://news.example/2026/story.html");

    // Which pictures.
    {
        const QString html = s(
            "<p><img src=\"pics/one.jpg\" alt=\"one\"></p>"
            "<img src=\"small.jpg\" srcset=\"a-400.jpg 400w, a-1200.jpg 1200w, a-2400.jpg 2400w\">"
            "<img srcset=\"b-1x.png 1x, b-2x.png 2x, b-3x.png 3x\">"
            "<img srcset=\"c-2000.jpg 2000w, c-3000.jpg 3000w\">"
            "<img src=\"https://cdn.example/x.jpg?w=800&amp;h=600\">"
            "<img src=\"pics/one.jpg\">"
            "<img src=\"data:image/png;base64,AAAA\">"
            "<img src=\"javascript:alert(1)\">"
            "<picture><source srcset=\"d.webp\"><img src=\"d.jpg\"></picture>");
        Offline offline(QTemporaryDir().path());
        const QStringList got = offline.picturesIn(html, page);
        const QStringList want { s("https://news.example/2026/pics/one.jpg"), s("https://news.example/2026/a-1200.jpg"),
                                 s("https://news.example/2026/b-2x.png"), s("https://news.example/2026/c-2000.jpg"),
                                 s("https://cdn.example/x.jpg?w=800&h=600"), s("https://news.example/2026/d.jpg") };
        check(got == want, "relative ones, the size closest to 1600 wide, &amp; read, each once, no data: or javascript:", got.join(s(" ")));
        QString many;
        for (int i = 0; i < 100; ++i)
            many += s("<img src=\"p%1.jpg\">").arg(i);
        check(offline.picturesIn(many, page).size() == Offline::maxPictures, "at most 60");

        const QString rewritten = Offline::rewrite(html, page, got, { 0, 1, 5 });
        check(rewritten.contains(s("<img alt=\"one\" src=\"p/0\">")), "a kept one points at its file", rewritten);
        check(rewritten.contains(s("<img src=\"p/1\">")) && !rewritten.contains(s("srcset")), "srcset gone");
        check(rewritten.contains(s("<img src=\"p/5\"></picture>")) && !rewritten.contains(s("<source")), "a <picture>'s <img> alone");
        check(!rewritten.contains(s("cdn.example")) && !rewritten.contains(s("b-2x")), "one not kept has no address (nothing loads)");
        check(rewritten.contains(s("data:image/png;base64,AAAA")) && !rewritten.contains(s("javascript")), "a picture inside the page stays");
        const QString handlers = Offline::rewrite(s("<img src=\"a.jpg\" onerror=\"x()\" onload='y()'>"), page, { s("https://news.example/2026/a.jpg") }, { 0 });
        check(handlers == s("<img src=\"p/0\">"), "no on... attributes", handlers);
    }

    QTemporaryDir temp;
    const QString dir = temp.path() + s("/offline");
    const double big = 1e9;
    const QVariantMap article { { s("title"), s("A story") }, { s("content"), s("<p>Words</p><img src=\"one.jpg\"><img src=\"two.jpg\"><script>x()</script>") },
                                { s("words"), 300 } };

    // Keeping one.
    {
        Offline offline(dir);
        check(offline.status(page).value(s("state")).toString().isEmpty(), "never kept");
        check(offline.begin(page, big), "begun");
        check(offline.status(page).value(s("state")) == s("keeping"), "keeping");
        check(offline.addPicture(page, 0, picture(1000), big).isEmpty(), "a picture kept");
        check(offline.addPicture(page, 1, picture(1000, "text/html"), big) == s("skip"), "not a picture: skipped");
        check(offline.addPicture(page, 1, s("not a data url"), big) == s("skip"), "nonsense: skipped");
        check(offline.addPicture(page, 1, picture(Offline::maxPictureBytes + 1), big) == s("skip"), "too big: skipped");
        check(offline.addPicture(page, 99, picture(10), big) == s("skip"), "past the last: skipped");
        const QVariantMap st = offline.finish(page, article, big);
        check(st.value(s("state")) == s("kept") && st.value(s("pictures")).toInt() == 1 && st.value(s("bytes")).toDouble() > 1000,
              "kept, with its picture", QString::number(st.value(s("bytes")).toDouble()));
        const QString html = offline.page(page, { { s("light"), false } });
        check(html.contains(s("src=\"p/0\"")) && html.contains(s("<img>")) && !html.contains(s("<script")), "its page: the kept picture, no script", html.left(0));
        check(html.contains(s("img-src 'self' data:")) && html.contains(s("media-src 'none'")), "and nothing else loads");
        check(html.contains(s("A story")) && html.contains(page), "with its title and the original's address");
        QString file;
        QByteArray type;
        check(offline.picture(offline.idFor(page), 0, &file, &type) && type == "image/png" && QFile(file).size() == 1000, "its picture's file and type");
        check(!offline.picture(offline.idFor(page), 1, &file, &type), "not one that wasn't kept");
        check(!offline.picture(s("../x"), 0, &file, &type), "nor another folder");
        check(offline.usedBytes() == qint64(st.value(s("bytes")).toDouble()), "the space it uses");
        const QString shownAt = offline.show(page, {});
        check(shownAt == s("hermod-saved://") + offline.idFor(page) + s("/") && offline.shown(offline.idFor(page)).contains("src=\"p/0\""),
              "shown at an address of its own", shownAt);
        check(offline.show(s("https://never.example/"), {}).isEmpty(), "nothing to show without a copy");

        // Kept again: the old copy stays till the new one is done.
        offline.begin(page, big);
        offline.fail(page, s("none"));
        check(offline.status(page).value(s("state")) == s("kept"), "a try that failed leaves the copy");

        const QString other = s("https://other.example/");
        offline.begin(other, big);
        offline.fail(other, s("none"));
        check(offline.status(other).value(s("state")) == s("none"), "a page without an article: said so");
        offline.begin(other, big);
        offline.fail(other, s("rubbish"));
        check(offline.status(other).value(s("state")) == s("failed"), "an unknown reason is a failure");
    }

    // After a restart.
    {
        QDir().mkpath(dir + s("/0123456789abcdef0123456789abcdef.part/p"));
        QDir().mkpath(dir + s("/fedcba9876543210fedcba9876543210/p"));
        Offline offline(dir);
        check(offline.status(page).value(s("state")) == s("kept"), "the copy is still there");
        check(!QDir(dir + s("/0123456789abcdef0123456789abcdef.part")).exists(), "half a copy goes");
        check(!QDir(dir + s("/fedcba9876543210fedcba9876543210")).exists(), "a folder nothing knows goes");
        offline.begin(s("https://cut.example/"), big);
    }
    {
        Offline offline(dir);
        check(offline.status(s("https://cut.example/")).value(s("state")) == s("failed"), "cut off while keeping: failed");
        offline.show(page, {});
        offline.forget(page);
        check(offline.status(page).value(s("state")).toString().isEmpty() && !QDir(dir + QLatin1Char('/') + offline.idFor(page)).exists()
                  && offline.shown(offline.idFor(page)).isEmpty(),
              "forgotten: gone");
    }

    // The space chosen.
    {
        Offline offline(dir);
        offline.forgetAll();
        const auto keep = [&](const QString &url, int bytes, double limit) {
            offline.begin(url, limit);
            const QString why = offline.addPicture(url, 0, picture(bytes), limit);
            if (!why.isEmpty()) {
                offline.fail(url, why);
                return why;
            }
            return offline.finish(url, article, limit).value(s("state")).toString();
        };
        const double limit = 10000;
        check(keep(s("https://a.example/"), 3000, limit) == s("kept"), "one");
        check(keep(s("https://b.example/"), 3000, limit) == s("kept"), "two");
        check(keep(s("https://c.example/"), 3000, limit) == s("kept"), "three");
        check(keep(s("https://d.example/"), 3000, limit) == s("limit"), "a fourth unread doesn't fit: unread ones stay");
        const double now = double(QDateTime::currentMSecsSinceEpoch());
        offline.markRead(s("https://b.example/"), true, now - 1000);
        offline.markRead(s("https://a.example/"), true, now);
        check(keep(s("https://d.example/"), 3000, limit) == s("kept"), "with read ones, it fits");
        check(offline.status(s("https://b.example/")).value(s("state")).toString().isEmpty()
                  && offline.status(s("https://a.example/")).value(s("state")) == s("kept"),
              "the one read longest ago went");
        check(keep(s("https://e.example/"), 20000, 1e9) == s("kept"), "a big one with more room");
        check(keep(s("https://f.example/"), 20000, limit) == s("limit"), "bigger than all the room: not kept");

        // Read 31 days ago: gone; unread ones stay.
        offline.markRead(s("https://c.example/"), true, now - 31.0 * 24 * 3600 * 1000);
        const QStringList gone = offline.cleanup(now, 1e9, 30);
        check(gone == QStringList { s("https://c.example/") }, "read a month ago: its copy goes", gone.join(s(" ")));
        // Less room: read ones go first, then the oldest unread.
        offline.cleanup(now, 21000, 30);
        check(offline.status(s("https://a.example/")).value(s("state")).toString().isEmpty() && offline.usedBytes() <= 21000,
              "room made smaller: the read one first", QString::number(offline.usedBytes()));
        offline.markRead(s("https://e.example/"), true, now);
        check(offline.status(s("https://e.example/")).value(s("readAt")).toDouble() == now, "marked read");
        offline.markRead(s("https://e.example/"), false, now);
        check(offline.status(s("https://e.example/")).value(s("state")) == s("kept")
                  && offline.status(s("https://e.example/")).value(s("readAt")).toDouble() == 0, "unread again");
    }

    // A folder that can't be written to.
    {
        QTemporaryDir locked;
        Offline offline(locked.path());
        QFile::setPermissions(locked.path(), QFile::ReadOwner | QFile::ExeOwner);
        check(!offline.begin(page, big) && offline.status(page).value(s("state")) == s("failed"), "can't write: failed, not kept",
              offline.status(page).value(s("state")).toString());
        QFile::setPermissions(locked.path(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    }

    if (failures)
        std::fprintf(stderr, "%d failed\n", failures);
    else
        std::printf("offline: all passed\n");
    return failures ? 1 : 0;
}
