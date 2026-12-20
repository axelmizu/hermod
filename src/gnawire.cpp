#include "gnawire.h"

#include <QHash>
#include <QJsonDocument>
#include <QPointer>
#include <QRegularExpression>
#include <QTcpSocket>
#include <QTimer>
#include <QtEndian>

#include <openssl/evp.h>
#include <openssl/rand.h>

#include <memory>

#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace {
using Cipher = std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)>;
const unsigned char *bytes(const QByteArray &data) { return reinterpret_cast<const unsigned char *>(data.constData()); }
unsigned char *bytes(char *data) { return reinterpret_cast<unsigned char *>(data); }
}

QByteArray GnaWire::randomBytes(int count)
{
    QByteArray out(count, Qt::Uninitialized);
    if (RAND_bytes(bytes(out.data()), count) != 1)
        qFatal("Hermod: no random numbers from the system");
    return out;
}

QByteArray GnaWire::seal(const QByteArray &key, const Packet &packet, const QByteArray &about)
{
    const QByteArray head = QJsonDocument(packet.head).toJson(QJsonDocument::Compact);
    QByteArray plain(4, Qt::Uninitialized);
    qToBigEndian(quint32(head.size()), plain.data());
    plain += head + packet.body;

    const QByteArray nonce = randomBytes(nonceSize);
    QByteArray out(nonceSize + plain.size() + tagSize, Qt::Uninitialized);
    memcpy(out.data(), nonce.constData(), nonceSize);
    const Cipher c(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
    int n = 0, last = 0;
    if (key.size() != keySize || !c || EVP_EncryptInit_ex(c.get(), EVP_chacha20_poly1305(), nullptr, bytes(key), bytes(nonce)) != 1
        || EVP_EncryptUpdate(c.get(), nullptr, &n, bytes(about), int(about.size())) != 1
        || EVP_EncryptUpdate(c.get(), bytes(out.data()) + nonceSize, &n, bytes(plain), int(plain.size())) != 1
        || EVP_EncryptFinal_ex(c.get(), bytes(out.data()) + nonceSize + n, &last) != 1
        || EVP_CIPHER_CTX_ctrl(c.get(), EVP_CTRL_AEAD_GET_TAG, tagSize, out.data() + nonceSize + plain.size()) != 1)
        return {};
    return out;
}

bool GnaWire::decrypt(const QByteArray &key, const QByteArray &sealed, const QByteArray &about, QByteArray *plain, qsizetype most)
{
    const qsizetype size = sealed.size() - nonceSize - tagSize;
    if (key.size() != keySize || size < 0 || size > most)
        return false;
    QByteArray tag = sealed.right(tagSize);
    QByteArray out(size, Qt::Uninitialized);
    const Cipher c(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
    int n = 0, last = 0;
    if (!c || EVP_DecryptInit_ex(c.get(), EVP_chacha20_poly1305(), nullptr, bytes(key), bytes(sealed)) != 1
        || EVP_DecryptUpdate(c.get(), nullptr, &n, bytes(about), int(about.size())) != 1
        || EVP_DecryptUpdate(c.get(), bytes(out.data()), &n, bytes(sealed) + nonceSize, int(size)) != 1
        || EVP_CIPHER_CTX_ctrl(c.get(), EVP_CTRL_AEAD_SET_TAG, tagSize, tag.data()) != 1
        || EVP_DecryptFinal_ex(c.get(), bytes(out.data()) + n, &last) != 1)
        return false;
    *plain = out;
    return true;
}

bool GnaWire::open(const QByteArray &key, const QByteArray &sealed, const QByteArray &about, Packet *packet, qsizetype most)
{
    QByteArray plain;
    if (!decrypt(key, sealed, about, &plain, most) || plain.size() < 4)
        return false;
    const quint32 head = qFromBigEndian<quint32>(plain.constData());
    if (head > quint32(plain.size() - 4))
        return false;
    const QJsonDocument json = QJsonDocument::fromJson(plain.mid(4, head));
    if (!json.isObject())
        return false;
    packet->head = json.object();
    packet->body = plain.mid(4 + head);
    return true;
}

GnaServer::GnaServer(Handler handler, QObject *parent)
    : QObject(parent)
    , m_handler(std::move(handler))
{
}

// A socket that only speaks with devices directly on the same network. Each
// computer that passes a packet on takes one off its "time to live". So what
// was passed on (by a VPN server at home, say, which puts its own address on
// it) arrives with less than the 64 phones and computers start with, and
// answers sent with 1 get no further than the network itself.
static qintptr directSocket(const QHostAddress &address, quint16 port)
{
    const int fd = ::socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return -1;
    const int yes = 1, answers = 1, atLeast = 64;
    sockaddr_in to {};
    to.sin_family = AF_INET;
    to.sin_port = htons(port);
    to.sin_addr.s_addr = htonl(address.toIPv4Address());
    // All of it or nothing. What it accepts has the same limits.
    if (::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes) == 0 && ::setsockopt(fd, IPPROTO_IP, IP_TTL, &answers, sizeof answers) == 0
        && ::setsockopt(fd, IPPROTO_IP, IP_MINTTL, &atLeast, sizeof atLeast) == 0 && ::bind(fd, reinterpret_cast<sockaddr *>(&to), sizeof to) == 0
        && ::listen(fd, 50) == 0)
        return fd;
    ::close(fd);
    return -1;
}

bool GnaServer::listen(const QList<Place> &places, quint16 port)
{
    close();
    for (const Place &place : places) {
        auto *server = new QTcpServer(this);
        m_servers.append(server);
        connect(server, &QTcpServer::newConnection, this, [this, server, place] { accept(server, place); });
        const qintptr fd = directSocket(place.address, port);
        if (fd < 0 || !server->setSocketDescriptor(fd)) {
            if (fd >= 0)
                ::close(int(fd));
            close();
            return false;
        }
    }
    m_places = places;
    return !places.isEmpty();
}

void GnaServer::close()
{
    // Open connections stay, to get the answers they wait for.
    for (QTcpServer *server : std::as_const(m_servers)) {
        server->close();
        server->deleteLater();
    }
    m_servers.clear();
    m_places.clear();
}

bool GnaServer::isNear(const QHostAddress &address)
{
    bool ok = false;
    const QHostAddress v4(address.toIPv4Address(&ok));
    if (!ok)
        return address.isLoopback();
    // The private ranges, link-local, and the one VPNs like Tailscale use.
    for (const char *net : { "127.0.0.0/8", "10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16", "169.254.0.0/16", "100.64.0.0/10" })
        if (v4.isInSubnet(QHostAddress::parseSubnet(QString::fromLatin1(net))))
            return true;
    return false;
}

GnaServer::Parsed GnaServer::parse(const QByteArray &data, Request *request, int *status)
{
    const auto refuse = [status](int why) {
        *status = why;
        return Bad;
    };
    const qsizetype end = data.indexOf("\r\n\r\n");
    if (end < 0 ? data.size() > maxHead : end > maxHead)
        return refuse(431);
    if (end < 0)
        return Incomplete;
    const QList<QByteArray> lines = data.left(end).split('\n');
    const QList<QByteArray> first = lines.value(0).trimmed().split(' ');
    if (first.size() != 3 || !first.at(2).startsWith("HTTP/1.") || !first.at(1).startsWith('/') || first.at(1).size() > 200)
        return refuse(400);
    QHash<QByteArray, QByteArray> headers;
    for (qsizetype i = 1; i < lines.size(); ++i) {
        const qsizetype colon = lines.at(i).indexOf(':');
        if (colon < 1)
            return refuse(400);
        const QByteArray name = lines.at(i).left(colon).toLower();
        // Twice the same is how requests are smuggled past a check.
        if ((name == "host" || name == "origin" || name == "content-length") && headers.contains(name))
            return refuse(400);
        headers.insert(name, lines.at(i).mid(colon + 1).trimmed());
    }
    // Asked for by its number, as the code does: a site whose name was
    // pointed at this computer (DNS rebinding) is turned away here.
    static const QRegularExpression number(QStringLiteral("^[0-9]{1,3}(\\.[0-9]{1,3}){3}(:[0-9]{1,5})?$"));
    const QByteArray host = headers.value("host");
    if (!number.match(QString::fromLatin1(host)).hasMatch())
        return refuse(403);
    // And only by its own page.
    if (headers.contains("origin") && headers.value("origin") != "http://" + host)
        return refuse(403);

    request->method = first.at(0);
    request->path = first.at(1).left(first.at(1).indexOf('?') < 0 ? first.at(1).size() : first.at(1).indexOf('?'));
    request->body.clear();
    if (request->method == "GET")
        return Complete;
    if (request->method != "POST")
        return refuse(405);
    bool ok = false;
    const qlonglong size = headers.value("content-length").toLongLong(&ok);
    if (!ok || size < 0 || headers.contains("transfer-encoding"))
        return refuse(411);
    if (size > maxBody)
        return refuse(413);
    if (data.size() < end + 4 + size)
        return Incomplete;
    request->body = data.mid(end + 4, size);
    return Complete;
}

void GnaServer::accept(QTcpServer *server, const Place &place)
{
    while (QTcpSocket *socket = server->nextPendingConnection()) {
        socket->setParent(this); // it may outlive this server
        // Only from the same network, not from one behind or beside it.
        if (m_open >= maxConnections || !isNear(socket->peerAddress()) || !socket->peerAddress().isInSubnet(place.address, place.prefix)) {
            socket->abort();
            socket->deleteLater();
            continue;
        }
        ++m_open;
        connect(socket, &QObject::destroyed, this, [this] { --m_open; });
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        // Enough for a slow phone, not for one that only holds on.
        auto *patience = new QTimer(socket);
        patience->setSingleShot(true);
        patience->start(15000);
        connect(patience, &QTimer::timeout, socket, [socket] { socket->abort(); socket->deleteLater(); });
        const auto data = std::make_shared<QByteArray>();
        connect(socket, &QTcpSocket::readyRead, this, [this, socket, patience, data] {
            data->append(socket->readAll());
            patience->start(15000);
            Request request;
            int status = 400;
            const Parsed parsed = parse(*data, &request, &status);
            if (parsed == Incomplete)
                return;
            // One request only; whatever else comes is thrown away.
            patience->stop();
            data->clear();
            socket->disconnect(this);
            connect(socket, &QObject::destroyed, this, [this] { --m_open; });
            connect(socket, &QTcpSocket::readyRead, socket, [socket] { socket->readAll(); });
            if (parsed == Bad) {
                answer(socket, { status, "text/plain; charset=utf-8", "No.\n" });
                return;
            }
            const QPointer<QTcpSocket> there(socket);
            m_handler(request, [there](const Answer &a) {
                if (there)
                    answer(there, a);
            });
        });
    }
}

void GnaServer::answer(QTcpSocket *socket, const Answer &a)
{
    static const QHash<int, QByteArray> reasons { { 200, "OK" }, { 400, "Bad Request" }, { 403, "Forbidden" }, { 404, "Not Found" },
        { 405, "Method Not Allowed" }, { 411, "Length Required" }, { 413, "Content Too Large" }, { 431, "Header Too Large" } };
    if (socket->state() != QAbstractSocket::ConnectedState)
        return;
    // A phone that stops reading doesn't hold its place for ever.
    QTimer::singleShot(60000, socket, [socket] { socket->abort(); socket->deleteLater(); });
    socket->write("HTTP/1.1 " + QByteArray::number(a.status) + ' ' + reasons.value(a.status, "Error")
                  + "\r\nContent-Type: " + a.type + "\r\nContent-Length: " + QByteArray::number(a.body.size())
                  + "\r\nConnection: close\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY"
                    "\r\nReferrer-Policy: no-referrer\r\nCross-Origin-Resource-Policy: same-origin"
                    "\r\nContent-Security-Policy: default-src 'none'; script-src 'self'; style-src 'self'; connect-src 'self'; "
                    "img-src 'self' blob:; base-uri 'none'; form-action 'none'; frame-ancestors 'none'\r\n\r\n");
    socket->write(a.body);
    socket->disconnectFromHost();
}
