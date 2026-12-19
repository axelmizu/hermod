// Gna (src/gna.cpp, src/gnawire.cpp): sealing, pairing, what's refused, and
// files both ways, with a made-up phone in throwaway folders.
#include "../src/gna.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTextStream>

#include <netinet/in.h>
#include <sys/socket.h>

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
static QByteArray un64(const QString &text) { return QByteArray::fromBase64(text.toLatin1(), QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals); }

// What data/gna/gna.js does.
struct Phone
{
    Gna &gna;
    QString id;
    QByteArray key;
    QString session;
    int status = 0;
    int count = 0;
    QByteArray body, lastSealed;

    QJsonObject raw(const QByteArray &sealed, const QByteArray &about)
    {
        status = 0;
        QJsonObject head;
        gna.handle({ "POST", "/api/" + id.toLatin1(), sealed }, [&](const GnaServer::Answer &a) {
            status = a.status;
            GnaWire::Packet p;
            if (a.status == 200 && GnaWire::open(key, a.body, about, &p)) {
                head = p.head;
                body = p.body;
            } else if (a.status == 200) {
                status = -1;
            }
        });
        return head;
    }
    QJsonObject say(const QJsonObject &head, const QByteArray &bytes = {})
    {
        lastSealed = GnaWire::seal(key, { head, bytes }, "gna1 phone");
        return raw(lastSealed, "gna1 hermod" + lastSealed.left(12));
    }
    QJsonObject ask(const char *op, QJsonObject head = {}, const QByteArray &bytes = {})
    {
        head.insert(s("op"), s(op));
        head.insert(s("s"), session);
        head.insert(s("id"), s("request%1").arg(++count));
        return say(head, bytes);
    }
    QJsonObject hello()
    {
        const QJsonObject r = say({ { s("op"), s("hello") }, { s("name"), s("Pixel\n9") } });
        session = r.value(s("s")).toString();
        return r;
    }
    // Reads the code and swaps its key; false if the code doesn't work.
    bool scan(const QString &url, const char *claim = "0123456789abcdef")
    {
        const QString secret = url.section(QLatin1Char('#'), 1);
        id = secret.section(QLatin1Char('.'), 0, 0);
        key = un64(secret.section(QLatin1Char('.'), 1));
        const QByteArray next = un64(say({ { s("op"), s("hello") }, { s("claim"), s(claim) } }).value(s("key")).toString());
        if (next.size() != GnaWire::keySize)
            return false;
        key = next;
        return true;
    }
};

// Only the networks the test says there are.
struct MadeUpNetworks : Networks
{
    void watch() override { }
};

static int parsed(const QByteArray &request, GnaServer::Request *out = nullptr)
{
    GnaServer::Request r;
    int status = 0;
    const auto p = GnaServer::parse(request, out ? out : &r, &status);
    return p == GnaServer::Complete ? 200 : p == GnaServer::Incomplete ? 0 : status;
}
// ttl: as if it had been passed on by 64 - ttl computers. farthest: take only
// answers that could have been passed on by so many.
static QByteArray fetch(quint16 port, const QByteArray &request, const char *from = "127.0.0.1", int ttl = 64, int farthest = 0)
{
    QTcpSocket socket;
    QByteArray got;
    QEventLoop loop;
    QObject::connect(&socket, &QTcpSocket::connected, &socket, [&] { socket.write(request); });
    QObject::connect(&socket, &QTcpSocket::readyRead, &socket, [&] { got += socket.readAll(); });
    QObject::connect(&socket, &QTcpSocket::disconnected, &loop, &QEventLoop::quit);
    QObject::connect(&socket, &QTcpSocket::errorOccurred, &loop, &QEventLoop::quit);
    QTimer::singleShot(1500, &loop, &QEventLoop::quit);
    socket.bind(QHostAddress(s(from)));
    const int least = farthest + 1;
    ::setsockopt(int(socket.socketDescriptor()), IPPROTO_IP, IP_TTL, &ttl, sizeof ttl);
    ::setsockopt(int(socket.socketDescriptor()), IPPROTO_IP, IP_MINTTL, &least, sizeof least);
    socket.connectToHost(QHostAddress::LocalHost, port);
    loop.exec();
    return got;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir home;
    const QString data = home.path() + s("/data"), down = home.path() + s("/Downloads");
    QDir().mkpath(down);

    // ---- sealing: the example of RFC 8439, 2.8.2
    const QByteArray key = QByteArray::fromHex("808182838485868788898a8b8c8d8e8f909192939495969798999a9b9c9d9e9f");
    const QByteArray about = QByteArray::fromHex("50515253c0c1c2c3c4c5c6c7");
    QByteArray sealed = QByteArray::fromHex("070000004041424344454647"
        "d31a8d34648e60db7b86afbc53ef7ec2a4aded51296e08fea9e2b5a736ee62d63dbea45e8ca9671282fafb69da92728b1a71de0a9e060b2905d6a5b67ecd3b36"
        "92ddbd7f2d778b8c9803aee328091b58fab324e4fad675945585808b4831d7bc3ff4def08e4b7a9de576d26586cec64b61161ae10b594f09e26a7e902ecbd0600691");
    QByteArray plain;
    check(GnaWire::decrypt(key, sealed, about, &plain) && plain.startsWith("Ladies and Gentlemen of the class of '99"), "the standard's example opens");
    for (const int at : { 0, 12, 60, int(sealed.size()) - 1 }) {
        QByteArray bad = sealed;
        bad[at] = char(bad.at(at) ^ 1);
        check(!GnaWire::decrypt(key, bad, about, &plain), "changed by one bit, it doesn't");
    }
    check(!GnaWire::decrypt(key, sealed, "other", &plain) && !GnaWire::decrypt(key, sealed.left(27), about, &plain) && !GnaWire::decrypt(key, {}, about, &plain),
          "nor for another question, nor cut short");
    GnaWire::Packet packet;
    check(GnaWire::open(key, GnaWire::seal(key, { { { s("a"), 1 } }, "bytes" }, about), about, &packet) && packet.body == "bytes" && packet.head.value(s("a")) == 1, "a packet there and back");

    // ---- requests
    const QByteArray host = "Host: 192.168.1.5:47600\r\n";
    GnaServer::Request request;
    check(parsed("GET /x?y=1 HTTP/1.1\r\n" + host + "\r\n", &request) == 200 && request.path == "/x", "a plain request");
    check(parsed("GET / HTTP/1.1\r\n" + host) == 0, "half of one waits for the rest");
    check(parsed("POST /api/a HTTP/1.1\r\n" + host + "Origin: http://192.168.1.5:47600\r\nContent-Length: 3\r\n\r\nab") == 0
                  && parsed("POST /api/a HTTP/1.1\r\n" + host + "Content-Length: 3\r\n\r\nabcd", &request) == 200 && request.body == "abc", "a body, only as long as it says");
    check(parsed("GET / HTTP/1.1\r\nHost: evil.example\r\n\r\n") == 403 && parsed("GET / HTTP/1.1\r\n\r\n") == 403
                  && parsed("GET / HTTP/1.1\r\nHost: 192.168.1.5.evil.example\r\n\r\n") == 403, "only by number: names can be pointed here");
    check(parsed("POST /api/a HTTP/1.1\r\n" + host + "Origin: https://evil.example\r\nContent-Length: 0\r\n\r\n") == 403
                  && parsed("POST /api/a HTTP/1.1\r\n" + host + "Origin: null\r\nContent-Length: 0\r\n\r\n") == 403, "not for other sites' pages");
    check(parsed("POST /api/a HTTP/1.1\r\n" + host + "Content-Length: 99999999\r\n\r\n") == 413 && parsed("POST /api/a HTTP/1.1\r\n" + host + "Content-Length: -1\r\n\r\n") == 411
                  && parsed("POST /api/a HTTP/1.1\r\n" + host + "Transfer-Encoding: chunked\r\nContent-Length: 1\r\n\r\na") == 411
                  && parsed("POST /api/a HTTP/1.1\r\n" + host + "Content-Length: 1\r\nContent-Length: 2\r\n\r\nab") == 400, "odd lengths are refused");
    check(parsed(QByteArray(9000, 'a')) == 431 && parsed("GET / HTTP/1.1\r\n" + host + "X: " + QByteArray(9000, 'a') + "\r\n\r\n") == 431, "and endless headers");
    check(parsed("PUT / HTTP/1.1\r\n" + host + "\r\n") == 405 && parsed("nonsense\r\n\r\n") == 400 && parsed("GET http://a/ HTTP/1.1\r\n" + host + "\r\n") == 400, "and what isn't a request");
    for (const char *near : { "127.0.0.1", "192.168.1.9", "10.2.3.4", "172.31.0.1", "169.254.1.1", "100.100.1.1", "::ffff:192.168.1.9" })
        check(GnaServer::isNear(QHostAddress(s(near))), "near", s(near));
    for (const char *far : { "8.8.8.8", "172.32.0.1", "192.169.0.1", "100.128.0.1", "2001:db8::1", "::ffff:8.8.8.8" })
        check(!GnaServer::isNear(QHostAddress(s(far))), "not near", s(far));

    // ---- which network this is
    const QByteArray routes = "Iface\tDestination\tGateway \tFlags\tRefCnt\tUse\tMetric\tMask\t\tMTU\tWindow\tIRTT\n"
        "wlan0\t00000000\t0101A8C0\t0003\t0\t0\t600\t00000000\t0\t0\t0\n"
        "wlan0\t0001A8C0\t00000000\t0001\t0\t0\t600\t00FFFFFF\t0\t0\t0\n"
        "eth0\t00000000\t0102A8C0\t0003\t0\t0\t100\t00000000\t0\t0\t0\n"
        "tun0\t00000000\t00000000\t0001\t0\t0\t50\t00000000\t0\t0\t0\nnonsense\n";
    const QByteArray neighbours = "IP address       HW type     Flags       HW address            Mask     Device\n"
        "192.168.1.1      0x1         0x2         AA:bb:cc:00:11:22     *        wlan0\n"
        "192.168.1.1      0x1         0x2         66:66:66:66:66:66     *        eth0\n"
        "192.168.2.1      0x1         0x0         00:00:00:00:00:00     *        eth0\n";
    const QList<Networks::Way> ways = Networks::ways(routes, neighbours);
    check(ways.size() == 2 && ways.at(0).interface == s("eth0") && ways.at(0).gateway == QHostAddress(s("192.168.2.1")) && ways.at(0).router.isEmpty(), "the best way first; its router isn't known yet");
    check(ways.size() == 2 && ways.at(1).gateway == QHostAddress(s("192.168.1.1")) && ways.at(1).router == s("aa:bb:cc:00:11:22"), "another's router is, on its own interface");
    check(Networks::ways({}, {}).isEmpty() && Networks::ways("x\ny z\n", "x\n").isEmpty(), "no network at all");
    check(Networks::letsAnyoneIn(0, 0, 0) && Networks::letsAnyoneIn(1, 0, 0x8 | 0x80 | 0x800), "Wi-Fi without a password, also when it's encrypted");
    check(!Networks::letsAnyoneIn(1, 0, 0) && !Networks::letsAnyoneIn(1, 0, 0x188) && !Networks::letsAnyoneIn(1, 0x144, 0) && !Networks::letsAnyoneIn(1, 0, 0x400), "and with one");

    // ---- setting it up: this computer's own address stands in for a network
    MadeUpNetworks near;
    const Networks::Network homeNet { s("uuid-home|aa:aa"), s("Home\nWi-Fi"), QHostAddress(s("127.0.0.1")), 30, true, false, s("wlan0"), s("aa:aa") };
    Networks::Network cafe = homeNet, sameName = homeNet, noPassword = homeNet;
    cafe.id = s("uuid-cafe|bb:bb"), cafe.name = s("Caf\u00e9"), cafe.router = s("bb:bb");
    sameName.id = s("uuid-home|cc:cc"), sameName.router = s("cc:cc"); // another router, all else the same
    noPassword.open = true;
    auto gna = std::make_unique<Gna>(data, down, &near);
    gna->startPairing();
    check(gna->port() == 0 && gna->pairing().isEmpty() && gna->networks().isEmpty() && gna->here().isEmpty(), "nothing works before it's set up");
    check(!gna->allowNetwork(homeNet.id), "nor can a network be chosen that isn't here");
    near.set({ noPassword });
    check(gna->here().value(s("open")).toBool() && !gna->allowNetwork(homeNet.id) && gna->networks().isEmpty(), "nor one without a password");
    near.set({ homeNet });
    check(gna->here().value(s("name")) == homeNet.name && !gna->here().value(s("allowed")).toBool() && !gna->isWorking(), "a network is only offered");
    gna->startPairing();
    check(gna->port() == 0 && gna->pairing().isEmpty(), "being on it isn't enough");
    check(gna->allowNetwork(homeNet.id) && gna->isWorking() && gna->networks().first().toMap().value(s("name")) == s("Home Wi-Fi"), "chosen: now it works here");

    // ---- pairing
    check(gna->port() == 0 && gna->devices().isEmpty(), "nothing listens before there's a phone");
    const auto code = [&gna] {
        return gna->pairing().value(s("url")).toString();
    };
    gna->startPairing();
    check(gna->port() != 0, "with a code on show it does");
    const quint16 port = gna->port();
    QString url = code();
    check(url.startsWith(s("http://127.0.0.1:")) && url.section(QLatin1Char('#'), 1).size() == 16 + 1 + 43 && gna->pairing().value(s("code")).toString().startsWith(s("data:image/png")), "the code", url.left(30));
    Phone phone { *gna, {}, {}, {}, 0, 0, {}, {} };
    Phone stranger { *gna, s("0123456789abcdef"), key, {}, 0, 0, {}, {} };
    stranger.hello();
    check(stranger.status == 403, "someone without the code is refused");
    check(phone.scan(url), "the phone swaps the code's key for its own");
    Phone second { *gna, {}, {}, {}, 0, 0, {}, {} };
    check(!second.scan(url, "fedcba9876543210") && second.status == 403, "a second phone can't use the same code");
    check(Phone { *gna, {}, {}, {}, 0, 0, {}, {} }.scan(url), "the first may ask again, if the answer got lost");
    check(gna->devices().isEmpty(), "not connected until it has its key");
    QJsonObject r = phone.hello();
    check(r.value(s("v")) == 1 && !phone.session.isEmpty() && gna->devices().size() == 1 && gna->devices().first().toMap().value(s("name")) == s("Pixel 9"), "connected, its name tidied");
    check(gna->pairing().isEmpty() && !Phone { *gna, {}, {}, {}, 0, 0, {}, {} }.scan(url), "a picture of the code is no use any more");

    // ---- messages
    check(gna->sendText(s("  From the computer https://a.example/x. ")) && !gna->sendText(s(" \n")), "a note, but not an empty one");
    r = phone.ask("poll", { { s("since"), 0 } });
    QJsonObject m = r.value(s("messages")).toArray().at(0).toObject();
    check(m.value(s("text")) == s("From the computer https://a.example/x.") && !m.value(s("mine")).toBool(), "the phone gets it", QString::fromUtf8(QJsonDocument(r).toJson()));
    check(gna->messages().first().toMap().value(s("link")) == s("https://a.example/x"), "its link, without the full stop");
    check(Gna::firstLink(s("javascript:alert(1) file:///etc/passwd")).isEmpty(), "other addresses aren't links");
    const QJsonObject note { { s("uid"), s("00000000000000aa") }, { s("text"), s("From the phone") } };
    int told = 0;
    QObject::connect(gna.get(), &Gna::received, [&told](const QVariantMap &) { ++told; });
    check(phone.ask("text", note).value(s("done")).toBool() && gna->unread() == 1 && told == 1, "and sends one");
    const QByteArray recorded = phone.lastSealed;
    check(phone.ask("text", note).value(s("done")).toBool() && gna->messages().size() == 2 && told == 1, "twice the same is one");
    phone.raw(recorded, {});
    check(phone.status == 403 && gna->messages().size() == 2, "a recorded request can't be sent again");
    stranger.id = phone.id;
    stranger.ask("text", note);
    check(stranger.status == 403, "nor can one with another key");
    gna->markSeen();
    check(gna->unread() == 0, "read");
    const QString good = phone.session;
    phone.session = s("made up");
    check(phone.ask("poll").value(s("error")) == s("session"), "a session that isn't one");
    phone.session = good;

    // A poll is held until there's something.
    const qint64 now = phone.hello().value(s("rev")).toInteger();
    QJsonObject late;
    bool answered = false;
    const QByteArray asking = GnaWire::seal(phone.key, { { { s("op"), s("poll") }, { s("s"), phone.session }, { s("id"), s("long-poll") }, { s("since"), now } }, {} }, "gna1 phone");
    gna->handle({ "POST", "/api/" + phone.id.toLatin1(), asking }, [&](const GnaServer::Answer &a) {
        GnaWire::Packet p;
        answered = GnaWire::open(phone.key, a.body, "gna1 hermod" + asking.left(12), &p);
        late = p.head;
    });
    check(!answered, "nothing new: no answer yet");
    gna->sendText(s("Now"));
    check(answered && late.value(s("messages")).toArray().size() == 1, "then at once");

    // ---- files from the phone
    const auto send = [&phone](const char *uid, const QString &name, const QByteArray &bytes) {
        QJsonObject answer = phone.ask("file", { { s("uid"), s(uid) }, { s("name"), name }, { s("size"), bytes.size() } });
        for (qint64 at = 0; !answer.contains(s("done")) && !answer.contains(s("error")); at = answer.value(s("received")).toInteger())
            answer = phone.ask("chunk", { { s("uid"), s(uid) }, { s("offset"), at } }, bytes.mid(at, 1000));
        return answer;
    };
    const auto content = [](const QString &path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("(none)"); };
    QByteArray big(2500, 'x');
    big[2400] = 'y';
    check(send("00000000000000b1", s("notes.txt"), big).value(s("done")).toBool() && content(down + s("/notes.txt")) == big, "a file in three parts");
    check(send("00000000000000b2", s("notes.txt"), "other").value(s("done")).toBool() && content(down + s("/notes.txt")) == big
                  && content(down + s("/notes (1).txt")) == "other", "never over one that's there");
    check(send("00000000000000b3", s("empty"), {}).value(s("done")).toBool() && content(down + s("/empty")).isEmpty(), "an empty one");
    QFile outside(home.path() + s("/outside"));
    check(outside.open(QIODevice::WriteOnly) && outside.write("kept") == 4, "a file elsewhere");
    outside.close();
    QFile::link(home.path() + s("/outside"), down + s("/link.txt"));
    QFile::link(home.path() + s("/nowhere"), down + s("/dangling.txt"));
    send("00000000000000b4", s("../outside"), "evil");
    send("00000000000000b5", s("link.txt"), "evil");
    send("00000000000000b6", s("dangling.txt"), "evil");
    check(content(home.path() + s("/outside")) == "kept" && !QFile::exists(home.path() + s("/nowhere")) && content(down + s("/outside")) == "evil",
          "never outside the folder, nor through a link in it");
    for (const auto &[bad, want] : std::initializer_list<std::pair<const char *, const char *>> {
                 { "../../.bashrc", "bashrc" }, { "/etc/passwd", "passwd" }, { "..", "file" }, { "", "file" }, { "a\nb\x1b.txt", "ab.txt" },
                 { "C:\\x\\y.doc", "y.doc" }, { "-rf", "rf" }, { "photo\u202egpj.exe", "photogpj.exe" } })
        check(Gna::safeName(s(bad)) == s(want), "a safe name", s(bad) + s(" -> ") + Gna::safeName(s(bad)));
    const QString longName = Gna::safeName(QString(400, QChar(0x00e9)) + s(".jpeg"));
    check(longName.toUtf8().size() <= 180 && longName.endsWith(s(".jpeg")), "a long one is cut, not its ending", longName);

    // Interrupted, then on from where it was; a part that comes twice counts once.
    const QString uid = s("00000000000000c1");
    phone.ask("file", { { s("uid"), uid }, { s("name"), s("go-on.bin") }, { s("size"), 6 } });
    phone.ask("chunk", { { s("uid"), uid }, { s("offset"), 0 } }, "abc");
    check(phone.ask("chunk", { { s("uid"), uid }, { s("offset"), 0 } }, "abc").value(s("received")) == 3, "the same part again");
    phone.hello();
    check(phone.ask("file", { { s("uid"), uid }, { s("name"), s("go-on.bin") }, { s("size"), 6 } }).value(s("received")) == 3 && gna->arriving().size() == 1, "after a lost connection, on from there");
    check(phone.ask("chunk", { { s("uid"), uid }, { s("offset"), 3 } }, "def").value(s("done")).toBool() && content(down + s("/go-on.bin")) == "abcdef", "and it's whole");
    phone.ask("file", { { s("uid"), s("00000000000000c2") }, { s("name"), s("more.bin") }, { s("size"), 2 } });
    check(phone.ask("chunk", { { s("uid"), s("00000000000000c2") }, { s("offset"), 0 } }, "abc").value(s("error")) == s("write"), "more than it said is refused");
    phone.ask("file", { { s("uid"), s("00000000000000c3") }, { s("name"), s("stop.bin") }, { s("size"), 5 } });
    phone.ask("cancel", { { s("uid"), s("00000000000000c3") } });
    check(QDir(down).entryList({ s("*.part") }, QDir::Files | QDir::Hidden).isEmpty() && !QFile::exists(down + s("/more.bin")) && !QFile::exists(down + s("/stop.bin")), "nothing is left of those");
    check(phone.ask("file", { { s("uid"), s("00000000000000c4") }, { s("name"), s("x") }, { s("size"), double(1LL << 50) } }).value(s("error")) == s("large")
                  && phone.ask("file", { { s("uid"), s("../x") }, { s("name"), s("x") }, { s("size"), 1 } }).value(s("error")) == s("file"), "nor too large, nor with an odd id");

    // ---- files to the phone
    QImage image(1200, 800, QImage::Format_RGB32);
    image.fill(Qt::red);
    image.save(home.path() + s("/photo.png"));
    check(gna->sendFile(s("file://") + home.path() + s("/photo.png")).isEmpty() && !gna->sendFile(home.path()).isEmpty() && !gna->sendFile(s("/nowhere")).isEmpty(), "a file is sent, a folder isn't");
    const int id = gna->messages().last().toMap().value(s("id")).toInt();
    r = phone.ask("get", { { s("message"), id }, { s("offset"), 0 } });
    check(phone.body == content(home.path() + s("/photo.png")) && r.value(s("size")) == phone.body.size(), "and arrives the same");
    phone.ask("thumb", { { s("message"), id } });
    check(QImage::fromData(phone.body, "JPEG").size() == QSize(480, 320), "with a small picture");
    const int noteId = gna->messages().first().toMap().value(s("id")).toInt();
    check(phone.ask("get", { { s("message"), noteId }, { s("offset"), 0 } }).value(s("error")) == s("gone")
                  && phone.ask("get", { { s("message"), 9999 }, { s("offset"), 0 } }).value(s("error")) == s("gone")
                  && phone.ask("get", { { s("message"), id }, { s("offset"), -5 } }).value(s("error")) == s("gone"), "only files that were sent");
    QFile(home.path() + s("/photo.png")).resize(10);
    check(phone.ask("get", { { s("message"), id }, { s("offset"), 0 } }).value(s("error")) == s("gone"), "and not one that changed since");
    phone.ask("delete", { { s("message"), id } });
    check(gna->messages().last().toMap().value(s("id")).toInt() != id && QFile::exists(home.path() + s("/photo.png")), "a deleted message leaves the file");

    // ---- the web server, for real
    const QByteArray me = "Host: 127.0.0.1:" + QByteArray::number(port) + "\r\n";
    QByteArray page = fetch(port, "GET / HTTP/1.1\r\n" + me + "\r\n");
    check(page.startsWith("HTTP/1.1 200") && page.contains("Content-Security-Policy: default-src 'none'") && page.contains("<title>Gn\xc3\xa1</title>") && !page.contains("{{"), "the page");
    for (const char *file : { "gna.js", "gna.css", "icon.svg", "noble/chacha.js", "noble/_arx.js", "noble/_poly1305.js", "noble/utils.js" })
        check(fetch(port, QByteArray("GET /") + file + " HTTP/1.1\r\n" + me + "\r\n").startsWith("HTTP/1.1 200"), "its parts", s(file));
    for (const char *file : { "/../gna.sqlite", "/%2e%2e/x", "/gna.sqlite", "/index.html", "/api/x" })
        check(fetch(port, QByteArray("GET ") + file + " HTTP/1.1\r\n" + me + "\r\n").startsWith("HTTP/1.1 404"), "nothing else", s(file));
    check(fetch(port, "POST /api/x HTTP/1.1\r\n" + me + "Content-Length: 5\r\n\r\nhello").startsWith("HTTP/1.1 403"), "nor without a key");
    check(fetch(port, "GET / HTTP/1.1\r\nHost: evil.example\r\n\r\n").startsWith("HTTP/1.1 403"), "nor by name");
    check(fetch(port, "GET / HTTP/1.1\r\n" + me + "\r\n", "127.0.0.2").startsWith("HTTP/1.1 200") && fetch(port, "GET / HTTP/1.1\r\n" + me + "\r\n", "127.0.0.9").isEmpty(),
          "only for addresses of the same network");
    const QByteArray front = "GET / HTTP/1.1\r\n" + me + "\r\n";
    check(fetch(port, front, "127.0.0.1", 128).startsWith("HTTP/1.1 200") && fetch(port, front, "127.0.0.1", 63).isEmpty(), "not for what another computer passed on");
    check(fetch(port, front, "127.0.0.1", 64, 1).isEmpty(), "and its answers can't be passed on either");

    // ---- somewhere else
    const auto closed = [&] { return gna->port() == 0 && !gna->isWorking() && fetch(port, "GET / HTTP/1.1\r\n" + me + "\r\n").isEmpty(); };
    near.set({ cafe });
    check(closed() && gna->networks().size() == 1 && !gna->networks().first().toMap().value(s("here")).toBool(), "on another network it's closed");
    gna->startPairing();
    check(gna->port() == 0 && gna->pairing().isEmpty() && !gna->devices().first().toMap().value(s("online")).toBool(), "without codes or phones");
    near.set({ sameName });
    check(closed(), "also with the same name and address, but another router");
    near.set({ noPassword });
    check(closed(), "also at home, if the password is gone");
    near.set({});
    check(closed(), "and without a network");
    near.set({ cafe, homeNet });
    check(gna->port() == port && gna->isWorking() && gna->here().value(s("id")) == homeNet.id, "at home it's open again, at the same port");
    check(phone.ask("poll").value(s("error")) == s("session") && phone.hello().value(s("v")) == 1, "and the phone goes on");
    gna->startPairing();
    near.set({ cafe });
    check(gna->pairing().isEmpty(), "leaving ends a code on show");
    near.set({ homeNet });
    check(gna->pairing().isEmpty() && gna->port() == port, "for good");

    // ---- kept, and ended
    const int kept = int(gna->messages().size());
    const QByteArray oldKey = phone.key;
    check(QFile::permissions(data + s("/gna.sqlite")) == (QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadUser | QFileDevice::WriteUser), "only the user can read what's kept");
    gna.reset();
    gna = std::make_unique<Gna>(data, down, &near);
    check(gna->port() == port && gna->messages().size() == kept, "after a restart: the same port, the same messages");
    Phone again { *gna, phone.id, phone.key, phone.session, 0, 0, {}, {} };
    check(again.ask("poll").value(s("error")) == s("session") && !again.hello().value(s("messages")).toArray().isEmpty(), "the phone says hello again");
    gna->startPairing(phone.id);
    check(again.scan(code()) && again.hello().value(s("v")) == 1 && gna->devices().size() == 1 && again.key != oldKey, "the same phone with a new code is still one");
    Phone old { *gna, phone.id, oldKey, {}, 0, 0, {}, {} };
    old.hello();
    check(old.status == 403, "its old key is over");
    gna->setOn(false);
    check(gna->port() == 0 && fetch(port, "GET / HTTP/1.1\r\n" + me + "\r\n").isEmpty(), "switched off: nothing listens");
    gna->setOn(true);
    gna->clear();
    check(gna->messages().isEmpty() && gna->port() == port, "cleared");
    again.hello();
    QString news;
    const QByteArray held = GnaWire::seal(again.key, { { { s("op"), s("poll") }, { s("s"), again.session }, { s("id"), s("held-poll") }, { s("since"), 1 << 30 } }, {} }, "gna1 phone");
    gna->handle({ "POST", "/api/" + phone.id.toLatin1(), held }, [&](const GnaServer::Answer &a) {
        GnaWire::Packet p;
        GnaWire::open(again.key, a.body, "gna1 hermod" + held.left(12), &p);
        news = p.head.value(s("error")).toString();
    });
    check(news.isEmpty(), "a phone is waiting");
    gna->removeDevice(phone.id);
    check(news == s("removed"), "it hears that it was removed", news);
    again.hello();
    check(again.status == 403 && gna->port() == 0 && gna->devices().isEmpty(), "disconnected: refused, and nothing listens");
    gna->startPairing();
    gna->stopPairing();
    check(gna->port() == 0 && gna->pairing().isEmpty(), "nor after a code that wasn't used");
    gna->removeNetwork(homeNet.id);
    gna->startPairing();
    check(gna->networks().isEmpty() && !gna->isWorking() && gna->pairing().isEmpty(), "a network taken back: it has to be set up again");
    check(gna->qrCode(s("https://example.org/")).startsWith(s("data:image/png")) && gna->qrCode(QString(5000, QLatin1Char('a'))).isEmpty(), "any text as a code, up to a length");

    QTextStream(stdout) << (failures ? "FAILED" : "all passed") << Qt::endl;
    return failures ? 1 : 0;
}
