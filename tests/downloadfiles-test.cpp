// DownloadFiles (src/downloadfiles.cpp): keeping what the engine has of an
// unfinished download, and continuing it, against a little web server here.
#include "../src/downloadfiles.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <cstdio>
#include <functional>

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); ++failures; } } while (0)

static bool until(const std::function<bool()> &done, int ms = 5000)
{
    QElapsedTimer t;
    t.start();
    while (!done() && t.elapsed() < ms)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    return done();
}

static QByteArray made(int size, int seed)
{
    QByteArray b(size, Qt::Uninitialized);
    for (int i = 0; i < size; ++i)
        b[i] = char((i * 7 + seed + i / 251) & 0xff);
    return b;
}

// Serves `body` at any address; with ranges unless `ranges` is false, or
// answers `status` (403, a web page) instead.
struct Server : QTcpServer {
    QByteArray body;
    bool ranges = true;
    int status = 0;
    QList<QByteArray> asked; // each request's Range header
    Server()
    {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *s = nextPendingConnection()) {
                connect(s, &QTcpSocket::readyRead, s, [this, s] {
                    const QByteArray head = s->readAll();
                    if (!head.contains("\r\n\r\n"))
                        return;
                    QByteArray range;
                    for (const QByteArray &line : head.split('\n'))
                        if (line.toLower().startsWith("range:"))
                            range = line.mid(6).trimmed();
                    asked << range;
                    QByteArray out;
                    if (status == 403) {
                        out = "HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
                    } else if (status == 200) {
                        const QByteArray page = "<html>Sign in</html>";
                        out = "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nContent-Length: " + QByteArray::number(page.size())
                                + "\r\nConnection: close\r\n\r\n" + page;
                    } else if (ranges && range.startsWith("bytes=")) {
                        const qint64 from = range.mid(6, range.indexOf('-') - 6).toLongLong();
                        out = "HTTP/1.1 206 Partial Content\r\nContent-Type: application/octet-stream\r\nContent-Range: bytes "
                                + QByteArray::number(from) + '-' + QByteArray::number(body.size() - 1) + '/' + QByteArray::number(body.size())
                                + "\r\nContent-Length: " + QByteArray::number(body.size() - from) + "\r\nConnection: close\r\n\r\n"
                                + body.mid(from);
                    } else {
                        out = "HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nContent-Length: "
                                + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
                    }
                    s->write(out);
                    s->disconnectFromHost();
                });
                connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            }
        });
    }
    QString url() const { return QStringLiteral("http://127.0.0.1:%1/file.bin").arg(serverPort()); }
};

static QByteArray read(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
static void write(const QString &path, const QByteArray &bytes)
{
    QFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        f.write(bytes);
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir dir;
    DownloadFiles files;
    QHash<int, QString> done, failed;
    QList<int> restarted;
    QObject::connect(&files, &DownloadFiles::finished, [&](int id, const QString &p) { done.insert(id, p); });
    QObject::connect(&files, &DownloadFiles::failed, [&](int id, const QString &r, qint64) { failed.insert(id, r); });
    QObject::connect(&files, &DownloadFiles::restarted, [&](int id) { restarted << id; });

    // Content-Range.
    {
        qint64 start = 0, total = 0;
        CHECK(DownloadFiles::parseContentRange("bytes 100-199/1000", &start, &total) && start == 100 && total == 1000);
        CHECK(DownloadFiles::parseContentRange("bytes 5-9/*", &start, &total) && total == -1);
        CHECK(!DownloadFiles::parseContentRange("items 1-2/3", &start, &total));
    }

    // Keeping: a second name for the engine's file, which survives its deletion.
    {
        const QString path = dir.filePath(QStringLiteral("keep.bin"));
        CHECK(files.keep(path) == -1);
        write(DownloadFiles::inProgressPath(path), made(1000, 1));
        CHECK(files.keep(path) == 1000);
        QFile::remove(DownloadFiles::inProgressPath(path));
        CHECK(files.kept(path) == 1000);
        // A crash leaves the engine's own file: it becomes the kept one.
        const QString crashed = dir.filePath(QStringLiteral("crash.bin"));
        write(DownloadFiles::inProgressPath(crashed), made(300, 2));
        CHECK(files.kept(crashed) == 300);
        CHECK(QFileInfo::exists(DownloadFiles::keptPath(crashed)));
        files.forget(crashed);
        CHECK(files.kept(crashed) == -1);
    }

    // Names and folders.
    {
        const QString a = dir.filePath(QStringLiteral("a.tar.gz"));
        CHECK(files.uniquePath(a) == a);
        write(a, "x");
        CHECK(files.uniquePath(a) == dir.filePath(QStringLiteral("a (2).tar.gz")));
        write(dir.filePath(QStringLiteral("a (2).tar.gz.download")), "x");
        CHECK(files.uniquePath(a) == dir.filePath(QStringLiteral("a (3).tar.gz")));
        CHECK(files.folderProblem(dir.path()).isEmpty());
        CHECK(files.folderProblem(dir.filePath(QStringLiteral("nope"))) == QStringLiteral("missing"));
        const QString b = dir.filePath(QStringLiteral("moved/b.txt"));
        QDir(dir.path()).mkdir(QStringLiteral("moved"));
        CHECK(files.move(a, b).isEmpty());
        CHECK(QFileInfo::exists(b) && !QFileInfo::exists(a));
        CHECK(!files.move(a, b).isEmpty());
    }

    Server server;
    const QByteArray body = made(400 * 1024, 3);
    server.body = body;

    // Continued: asks from a little before the end, compares, adds the rest.
    {
        const QString path = dir.filePath(QStringLiteral("big.bin"));
        write(DownloadFiles::keptPath(path), body.left(250 * 1024));
        const int id = files.resume({ { QStringLiteral("url"), server.url() }, { QStringLiteral("path"), path },
                                      { QStringLiteral("total"), body.size() }, { QStringLiteral("cookies"), QStringLiteral("a=1") } });
        CHECK(until([&] { return done.contains(id) || failed.contains(id); }));
        CHECK(done.value(id) == path);
        CHECK(read(path) == body);
        CHECK(!QFileInfo::exists(DownloadFiles::keptPath(path)));
        CHECK(server.asked.last() == "bytes=" + QByteArray::number(250 * 1024 - DownloadFiles::overlap) + '-');
        CHECK(restarted.isEmpty());
    }

    // The file changed on the site: fetched again from the start.
    {
        const QString path = dir.filePath(QStringLiteral("changed.bin"));
        write(DownloadFiles::keptPath(path), made(250 * 1024, 9));
        const int id = files.resume({ { QStringLiteral("url"), server.url() }, { QStringLiteral("path"), path } });
        CHECK(until([&] { return done.contains(id) || failed.contains(id); }));
        CHECK(restarted.contains(id));
        CHECK(read(path) == body);
        CHECK(server.asked.last().isEmpty());
    }

    // A site that sends no parts: all of it again.
    {
        server.ranges = false;
        const QString path = dir.filePath(QStringLiteral("whole.bin"));
        write(DownloadFiles::keptPath(path), body.left(100 * 1024));
        const int id = files.resume({ { QStringLiteral("url"), server.url() }, { QStringLiteral("path"), path } });
        CHECK(until([&] { return done.contains(id) || failed.contains(id); }));
        CHECK(read(path) == body);
        server.ranges = true;
    }

    // A name that was taken meanwhile: the next free one.
    {
        const QString path = dir.filePath(QStringLiteral("taken.bin"));
        write(path, "someone else's");
        write(DownloadFiles::keptPath(path), body.left(200 * 1024));
        const int id = files.resume({ { QStringLiteral("url"), server.url() }, { QStringLiteral("path"), path } });
        CHECK(until([&] { return done.contains(id) || failed.contains(id); }));
        CHECK(done.value(id) == dir.filePath(QStringLiteral("taken (2).bin")));
        CHECK(read(path) == "someone else's");
    }

    // Refused, and a sign-in page: failed, and what is kept stays.
    {
        server.status = 403;
        const QString path = dir.filePath(QStringLiteral("refused.bin"));
        write(DownloadFiles::keptPath(path), body.left(100 * 1024));
        int id = files.resume({ { QStringLiteral("url"), server.url() }, { QStringLiteral("path"), path } });
        CHECK(until([&] { return failed.contains(id); }));
        CHECK(failed.value(id).contains(QStringLiteral("refused")));
        CHECK(QFileInfo(DownloadFiles::keptPath(path)).size() == 100 * 1024);
        server.status = 200;
        id = files.resume({ { QStringLiteral("url"), server.url() }, { QStringLiteral("path"), path } });
        CHECK(until([&] { return failed.contains(id); }));
        CHECK(failed.value(id).contains(QStringLiteral("page")));
        CHECK(QFileInfo(DownloadFiles::keptPath(path)).size() == 100 * 1024);
        server.status = 0;
    }

    // Stopped: kept or deleted.
    {
        const QString path = dir.filePath(QStringLiteral("stopped.bin"));
        write(DownloadFiles::keptPath(path), body.left(100 * 1024));
        int id = files.resume({ { QStringLiteral("url"), server.url() }, { QStringLiteral("path"), path } });
        files.stop(id, true);
        CHECK(QFileInfo::exists(DownloadFiles::keptPath(path)));
        id = files.resume({ { QStringLiteral("url"), server.url() }, { QStringLiteral("path"), path } });
        files.stop(id, false);
        CHECK(!QFileInfo::exists(DownloadFiles::keptPath(path)));
        until([] { return false; }, 200);
        CHECK(!done.contains(id) && !failed.contains(id));
    }

    std::printf("%s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
