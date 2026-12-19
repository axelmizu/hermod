// Gna: links, notes and files between this browser and the user's phone, in
// a page the phone opens by scanning a code. Named after the goddess Frigg
// sends on errands between the worlds. Everything stays on the local network
// and is sealed (GnaWire); the page is data/gna. What's said here to a phone
// is also what an app for it would speak (DESIGN.md).
#pragma once

#include "gnawire.h"
#include "networks.h"

#include <QDateTime>
#include <QDeadlineTimer>
#include <QFile>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QSqlQuery>
#include <QTimer>
#include <QVariantList>

#include <functional>
#include <memory>

class Gna : public QObject
{
    Q_OBJECT
    // Its name, everywhere it's shown.
    Q_PROPERTY(QString title READ title CONSTANT)
    // Nothing works before the user has set it up, by choosing the network
    // they're on: [{ id, name, here }]. It's closed on all others.
    Q_PROPERTY(QVariantList networks READ networks NOTIFY changed)
    // The network this computer is on: { id, name, open, allowed }, or {} if
    // there's none that could be recognised again.
    Q_PROPERTY(QVariantMap here READ here NOTIFY changed)
    // Phones may connect (nothing listens before there is one).
    Q_PROPERTY(bool on READ isOn WRITE setOn NOTIFY changed)
    // On, and on a network of the user's.
    Q_PROPERTY(bool working READ isWorking NOTIFY changed)
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
    // [{ id, name, seen, online }]
    Q_PROPERTY(QVariantList devices READ devices NOTIFY changed)
    // The code on show: { url, code (a data: address), device, addresses }, or {}.
    Q_PROPERTY(QVariantMap pairing READ pairing NOTIFY pairingChanged)
    // Files on their way from a phone: [{ name, size, received }].
    Q_PROPERTY(QVariantList arriving READ arriving NOTIFY arrivingChanged)
    // messages() changed; and how many came since the panel was last open.
    Q_PROPERTY(int version READ version NOTIFY messagesChanged)
    Q_PROPERTY(int unread READ unread NOTIFY messagesChanged)

public:
    // dataDir: where gna.sqlite is kept; downloads: where files go.
    Gna(const QString &dataDir, const QString &downloads, Networks *networks, QObject *parent = nullptr);
    ~Gna() override;

    QString title() const { return QStringLiteral("Gn\u00e1"); }
    bool isOn() const { return m_on; }
    void setOn(bool on);
    QVariantList networks() const;
    QVariantMap here() const;
    bool isWorking() const { return m_on && !places().isEmpty(); }
    QString problem() const { return m_problem; }
    QVariantList devices() const;
    QVariantMap pairing() const;
    QVariantList arriving() const;
    int version() const { return m_version; }
    int unread() const;

    // Starts to look which network this is (nobody asks before the panel is
    // opened, or it's been set up).
    Q_INVOKABLE void look() { m_near->watch(); }
    // The id is the one that was shown: it may be another network by now.
    Q_INVOKABLE bool allowNetwork(const QString &id);
    Q_INVOKABLE void removeNetwork(const QString &id);

    // Shows a code for a new phone, or for one it knows (it moved to another
    // network, or lost its key). The code works once, for five minutes.
    Q_INVOKABLE void startPairing(const QString &device = QString());
    Q_INVOKABLE void stopPairing();
    // This computer has several addresses: the code for the next one.
    Q_INVOKABLE void nextAddress();
    Q_INVOKABLE void renameDevice(const QString &id, const QString &name);
    Q_INVOKABLE void removeDevice(const QString &id);

    // Oldest first: [{ id, fromPhone, from, kind ("text" or "file"), text,
    // link, name, size, path, there, picture, time }].
    Q_INVOKABLE QVariantList messages() const;
    Q_INVOKABLE bool sendText(const QString &text);
    // A path or file:// address; why it can't be sent, or "".
    Q_INVOKABLE QString sendFile(const QString &fileOrUrl);
    Q_INVOKABLE void remove(int id);
    Q_INVOKABLE void clear();
    Q_INVOKABLE void markSeen();
    // A small picture of a message's file, as a data: address, or "".
    Q_INVOKABLE QString thumbnail(int id);
    // Any text as a QR code (a data: address), or "" if it's too long.
    Q_INVOKABLE QString qrCode(const QString &text) const;

    // What the server asks (public for the tests, which have no network).
    void handle(const GnaServer::Request &request, const GnaServer::Reply &reply);
    quint16 port() const { return m_server.port(); }

    // A file name that's safe to make in a folder, whatever the phone says.
    static QString safeName(const QString &name);
    static QString firstLink(const QString &text);

signals:
    void changed();
    void pairingChanged();
    void arrivingChanged();
    void messagesChanged();
    void paired(const QString &name);
    // Something came from a phone.
    void received(const QVariantMap &message);

private:
    struct Device
    {
        QString name;
        QByteArray key;
        QDateTime seen;
    };
    // The code shown has a key of its own, good only for being swapped for
    // the one the phone keeps: a picture of the code is no use later.
    struct Pairing
    {
        QString device;
        QByteArray codeKey;
        QByteArray newKey;   // given to whoever claims the code first
        QString claim;
        QDeadlineTimer until;
        bool active() const { return !device.isEmpty() && !until.hasExpired(); }
    };
    struct Session
    {
        QString device;
        QSet<QString> used;  // the ids of its requests: none works twice
        QDateTime last;
    };
    struct Upload
    {
        QString device;
        QString name;
        QString type;
        qint64 size = 0;
        qint64 received = 0;
        std::shared_ptr<QFile> file;
        QDateTime last;
    };
    struct Waiting
    {
        QString device;
        qint64 since;
        std::function<void(const QJsonObject &, const QByteArray &)> answer;
    };
    using Answer = std::function<void(const QJsonObject &, const QByteArray &)>;

    QSqlQuery query(const QString &sql, const QVariantList &values = {}) const;
    QString state(const QString &name, const QString &otherwise = QString()) const;
    void setState(const QString &name, const QString &value);
    qint64 revision() const;
    // Where it may listen now: this computer's addresses on allowed networks.
    QList<GnaServer::Place> places() const;
    void listen();

    void api(const QString &device, const QByteArray &sealed, const GnaServer::Reply &reply);
    void hello(const QString &device, const QJsonObject &head, const Answer &answer);
    void request(const QString &device, const QString &op, const GnaWire::Packet &packet, const Answer &answer);
    void upload(const QString &device, const QString &op, const GnaWire::Packet &packet, const Answer &answer);
    void poll(const QString &device, qint64 since, const Answer &answer);
    // why: what its held requests are told.
    void forget(const QString &device, const char *why);

    // uid: the phone's own id for it, so sending again after a lost answer
    // doesn't make two.
    void add(const QString &uid, const QString &device, const QString &kind, const QString &text, const QString &path,
             const QString &name, const QString &type, qint64 size);
    bool known(const QString &uid) const;
    void messagesMoved();
    QJsonArray since(qint64 revision, const QString &device) const;
    QVariantMap message(const QSqlQuery &row) const;
    QByteArray smallPicture(int id);

    Networks *m_near;
    QHash<QString, QString> m_allowed; // id and name
    QString m_connection;
    QString m_downloads;
    bool m_on = true;
    QString m_problem;
    int m_version = 0;
    int m_address = 0;
    QHash<QString, Device> m_devices;
    Pairing m_pairing;
    QTimer m_pairingEnd;
    QHash<QByteArray, Session> m_sessions;
    QHash<QString, Upload> m_uploads;
    QList<Waiting> m_waiting;
    QHash<int, QByteArray> m_thumbnails;
    QSet<QString> m_online;
    QTimer m_tidy;
    GnaServer m_server;
};
