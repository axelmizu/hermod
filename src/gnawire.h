// How Gna and a phone talk: sealed packets (GnaWire) over a very small web
// server (GnaServer) that only answers the local network.
#pragma once

#include <QByteArray>
#include <QHostAddress>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QTcpServer>

#include <functional>

class QTcpSocket;

// A packet is a JSON head and, for files, bytes. It's sealed with
// ChaCha20-Poly1305 (the phone's side: data/gna/noble) and a random nonce;
// "about" is what else must match, or it doesn't open.
namespace GnaWire {

constexpr int keySize = 32;
constexpr int nonceSize = 12;
constexpr int tagSize = 16;

struct Packet
{
    QJsonObject head;
    QByteArray body;
};

QByteArray randomBytes(int count);
QByteArray seal(const QByteArray &key, const Packet &packet, const QByteArray &about);
// most: what's larger isn't even tried.
bool open(const QByteArray &key, const QByteArray &sealed, const QByteArray &about, Packet *packet, qsizetype most = 1024 * 1024 + 4096);
// Only the decryption; for checking it against the standard's example.
bool decrypt(const QByteArray &key, const QByteArray &sealed, const QByteArray &about, QByteArray *plain, qsizetype most = 1024 * 1024 + 4096);

} // namespace GnaWire

// HTTP/1.1, one request per connection, GET and POST, no more than it needs.
class GnaServer : public QObject
{
    Q_OBJECT

public:
    struct Request
    {
        QByteArray method;
        QByteArray path;
        QByteArray body;
    };
    struct Answer
    {
        int status = 200;
        QByteArray type = "text/plain; charset=utf-8";
        QByteArray body;
    };
    // May be called later, once; nothing happens if the phone has gone.
    using Reply = std::function<void(const Answer &)>;
    using Handler = std::function<void(const Request &, const Reply &)>;

    static constexpr qsizetype maxHead = 8 * 1024;
    static constexpr qsizetype maxBody = 1024 * 1024 + 4096;
    static constexpr int maxConnections = 64;

    explicit GnaServer(Handler handler, QObject *parent = nullptr);

    // One of this computer's addresses, and how much of it is the network's.
    struct Place
    {
        QHostAddress address;
        int prefix = 32;
        bool operator==(const Place &o) const { return address == o.address && prefix == o.prefix; }
    };
    // Only at those addresses, only for what's directly on their networks,
    // and at all or none.
    bool listen(const QList<Place> &places, quint16 port);
    void close();
    bool isListening() const { return !m_servers.isEmpty(); }
    QList<Place> places() const { return m_places; }
    quint16 port() const { return m_servers.isEmpty() ? 0 : m_servers.first()->serverPort(); }

    // Is that address on this computer or a private network?
    static bool isNear(const QHostAddress &address);

    enum Parsed { Incomplete, Complete, Bad };
    // A request so far: what's still to come, or why it's refused (status).
    static Parsed parse(const QByteArray &data, Request *request, int *status);

private:
    void accept(QTcpServer *server, const Place &place);
    static void answer(QTcpSocket *socket, const Answer &answer);

    Handler m_handler;
    int m_open = 0;
    QList<QTcpServer *> m_servers;
    QList<Place> m_places;
};
