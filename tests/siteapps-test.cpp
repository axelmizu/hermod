// Site apps (src/siteapps.cpp, src/desktopapps.cpp) in a throwaway home: the
// menu entries, and finding a page's name and icon, with a made-up web server.
#include "../src/desktopapps.h"
#include "../src/siteapps.h"

#include <QBuffer>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>

static int failures = 0;
static QString s(const char *text) { return QString::fromUtf8(text); }
static void check(bool ok, const char *what, const QString &got = QString())
{
    QTextStream out(stdout);
    out << (ok ? "ok    " : "FAIL  ") << what;
    if (!ok && !got.isEmpty())
        out << "  (" << got << ")";
    out << Qt::endl;
    if (!ok)
        ++failures;
}
static QByteArray picture(int size, const char *format)
{
    QImage image(size, size, QImage::Format_ARGB32);
    image.fill(Qt::red);
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, format);
    return data;
}

int main(int argc, char **argv)
{
    QTemporaryDir home;
    qputenv("HOME", home.path().toUtf8());
    qputenv("XDG_DATA_HOME", (home.path() + s("/data")).toUtf8());
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    const QString menu = home.path() + s("/data/applications/");
    const auto text = [&menu](const QString &id) {
        QFile f(menu + DesktopApps::appId(id) + s(".desktop"));
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    };

    // ---- the menu entries
    SiteApps first((QString())), work(s("work"));
    const QVariant red = QImage(picture(256, "PNG").isEmpty() ? QImage() : QImage::fromData(picture(256, "PNG")));
    const QString mail = first.install(s("Mail & more"), s("https://mail.example.com/in box?a=1;b=%20"), red).value(s("id")).toString();
    check(DesktopApps::validId(mail) && mail.startsWith(s("mail-more-")), "installed, with a plain id", mail);
    const SiteApp back = DesktopApps::find(mail);
    check(back.name == s("Mail & more") && back.url == s("https://mail.example.com/in%20box?a=1;b=%20") && back.profile.isEmpty()
                  && QFile::exists(back.icon), "and read back the same", back.url);
    check(text(mail).contains(s(" --profile default --site-app ") + mail + s("\n")), "its command names the app and the profile", text(mail));
    check(first.install(s("Post"), back.url, red).value(s("id")).toString() == mail && first.list().size() == 1
                  && DesktopApps::find(mail).name == s("Post"), "the same page again replaces it");
    const QString other = work.install(s("Post"), back.url, red).value(s("id")).toString();
    check(other != mail && first.list().size() == 1 && work.list().size() == 1, "another profile's is another app");
    check(first.app(other).isEmpty() && !first.remove(other), "and not this one's to open or remove");

    const QString sneaky = first.install(s("Evil\nExec=rm -rf ~\n[Desktop Action x]\\n"), s("https://e.example/"), red).value(s("id")).toString();
    const QStringList lines = text(sneaky).split(QLatin1Char('\n'));
    check(lines.filter(QRegularExpression(s("^Exec="))).size() == 1 && lines.filter(QRegularExpression(s("^\\["))).size() == 1
                  && !text(sneaky).contains(s("\nExec=rm")), "a name can't add lines to the file", text(sneaky));
    check(DesktopApps::find(sneaky).name == s("Evil Exec=rm -rf ~ [Desktop Action x]\\n"), "it's just an odd name", DesktopApps::find(sneaky).name);
    for (const char *bad : { "javascript:alert(1)", "file:///etc/passwd", "https://", "" })
        check(first.install(s("Bad"), s(bad), red).contains(s("error")), "not a web address", s(bad));
    check(first.install(s(" \n"), s("https://x.example/"), red).contains(s("error")), "no app without a name");
    for (const char *bad : { "../x-aaaaaa", "x", "x-AAAAAA", "", "-aaaaaa", "x-aaaaa" })
        check(!DesktopApps::validId(s(bad)), "not an id", s(bad));
    QFile foreign(menu + s("org.valkyrieos.Browser.fake-aaaaaa.desktop"));
    check(foreign.open(QIODevice::WriteOnly) && foreign.write("[Desktop Entry]\nName=Not Hermod's\n") > 0, "someone else's file there");
    foreign.close();
    check(!first.remove(s("fake-aaaaaa")) && foreign.exists() && DesktopApps::find(s("fake-aaaaaa")).id.isEmpty(), "is neither listed nor deleted");
    DesktopApps::removeAllOf(s("work"));
    check(work.list().isEmpty() && first.list().size() == 2, "a deleted profile's apps go, the others stay");
    check(first.remove(mail) && text(mail).isEmpty() && !QFile::exists(back.icon), "removed, with its icon");

    // ---- pictures
    check(SiteApps::decode(picture(64, "PNG")).width() == 64 && SiteApps::decode(picture(64, "JPEG")).width() == 64, "PNG and JPEG are read");
    check(SiteApps::decode(picture(64, "BMP")).isNull() && SiteApps::decode("<svg xmlns='http://www.w3.org/2000/svg'/>").isNull()
                  && SiteApps::decode(QByteArray("\x89PNG\r\n\x1a\nnot one", 16)).isNull() && SiteApps::decode({}).isNull(), "anything else isn't");
    check(SiteApps::decode(picture(4200, "PNG")).isNull(), "nor a huge one");

    // ---- what a page may make Hermod fetch
    const QUrl safe(s("https://a.example/x")), plain(s("http://a.example/x"));
    check(SiteApps::mayFetch(safe, QUrl(s("https://cdn.example/i.png"))) && !SiteApps::mayFetch(safe, QUrl(s("http://a.example/i.png"))), "an https page: https only");
    check(SiteApps::mayFetch(plain, QUrl(s("http://a.example/i.png"))) && !SiteApps::mayFetch(plain, QUrl(s("http://192.168.1.1/i.png")))
                  && !SiteApps::mayFetch(plain, QUrl(s("http://a.example:81/i.png"))), "an http page: its own site only");
    check(!SiteApps::mayFetch(safe, QUrl(s("file:///etc/passwd"))) && !SiteApps::mayFetch(safe, QUrl(s("ftp://a.example/i.png"))), "never a file");
    const QUrl manifestUrl(s("https://a.example/app/site.webmanifest"));
    const auto start = [&](const char *value) { return SiteApps::startAddress({ { s("start_url"), s(value) } }, manifestUrl, safe).toString(); };
    check(start("./?pwa") == s("https://a.example/app/?pwa"), "the manifest's start, from its own folder", start("./?pwa"));
    check(start("https://evil.example/") == safe.toString() && start("javascript:1") == safe.toString() && start("") == safe.toString(), "not another site's");

    // ---- finding them, from a web server
    QTcpServer server;
    QStringList asked;
    bool told = false;
    QHash<QString, QByteArray> pages {
        { s("/m.json"), R"({"name":"A very long name for such a small app","short_name":"Tiny","start_url":"/home",
            "icons":[{"src":"/broken.png","sizes":"256x256"},{"src":"/mask.png","sizes":"256x256","purpose":"maskable"},
                     {"src":"/v.svg","sizes":"any"},{"src":"/big.png","sizes":"512x512"},{"src":"/small.png","sizes":"48x48"}]})" },
        { s("/broken.png"), "not a picture" }, { s("/big.png"), picture(512, "PNG") }, { s("/small.png"), picture(48, "PNG") },
    };
    server.listen(QHostAddress::LocalHost);
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
        QTcpSocket *socket = server.nextPendingConnection();
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            const QByteArray request = socket->readAll();
            const QString path = QString::fromLatin1(request.split(' ').value(1));
            told = told || request.toLower().contains("cookie:") || request.toLower().contains("referer:");
            asked << path;
            const QByteArray body = pages.value(path);
            socket->write((body.isEmpty() ? QByteArray("HTTP/1.1 404 No\r\n") : QByteArray("HTTP/1.1 200 OK\r\nSet-Cookie: a=b\r\n"))
                          + "Connection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
    });
    const QString site = s("http://127.0.0.1:%1").arg(server.serverPort());
    const auto look = [&](const QString &found) {
        asked.clear();
        QVariantMap out;
        QEventLoop loop;
        const auto done = QObject::connect(&first, &SiteApps::looked, &loop, [&](const QVariantMap &details) { out = details; loop.quit(); });
        QTimer::singleShot(20000, &loop, &QEventLoop::quit);
        first.look(site + s("/page"), s("The title"), found);
        loop.exec();
        QObject::disconnect(done);
        return out;
    };
    QVariantMap r = look(s("{\"manifest\":\"%1/m.json\"}").arg(site));
    check(r.value(s("name")) == s("Tiny") && r.value(s("url")) == site + s("/home") && r.value(s("size")) == 512
                  && r.value(s("icon")).toString().startsWith(s("data:image/png;base64,")), "a manifest's name, start and icon", r.value(s("name")).toString());
    check(asked == QStringList({ s("/m.json"), s("/broken.png"), s("/big.png") }), "only what's needed is fetched", asked.join(QLatin1Char(' ')));
    r = look(s("{\"icons\":[{\"src\":\"/small.png\"}]}"));
    check(r.value(s("name")) == s("The title") && r.value(s("size")) == 48 && r.value(s("url")) == site + s("/page"), "without one: the title and its small icon");
    r = look(s("not json"));
    check(r.value(s("icon")).toString().isEmpty() && r.value(s("name")) == s("The title"), "a page that says nothing has no icon");
    check(!told, "no cookies or referrer are sent");
    // Another page before the first one's answer is there (its downloads are
    // under way): only the last one tells.
    int answers = 0;
    const auto counted = QObject::connect(&first, &SiteApps::looked, &first, [&answers](const QVariantMap &) { ++answers; });
    for (int i = 0; i < 20; ++i) {
        first.look(site + s("/page"), s("Earlier"), s("{\"manifest\":\"%1/m.json\"}").arg(site));
        QEventLoop turn;
        QTimer::singleShot(i % 5, &turn, &QEventLoop::quit);
        turn.exec();
    }
    r = look(s("{\"icons\":[{\"src\":\"/small.png\"}]}"));
    QObject::disconnect(counted);
    check(r.value(s("name")) == s("The title") && r.value(s("size")) == 48 && answers >= 1, "a search that's replaced ends quietly");

    QTextStream(stdout) << (failures ? "FAILED" : "all passed") << Qt::endl;
    return failures ? 1 : 0;
}
