#include "gna.h"

#include "pictures.h"

#include <QBuffer>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QMimeDatabase>
#include <QPainter>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlError>
#include <QStorageInfo>
#include <QSysInfo>
#include <QUrl>

#include <qrencode.h>

#include <algorithm>
#include <memory>

namespace {

QString str(const char *text) { return QString::fromUtf8(text); }

constexpr int pairingSeconds = 300;
constexpr int pollSeconds = 25;
constexpr int keptMessages = 500;
constexpr qint64 chunkSize = 1024 * 1024;
constexpr qint64 largestFromPhone = 4LL * 1024 * 1024 * 1024;
constexpr qint64 largestToPhone = 500LL * 1024 * 1024; // the phone's page holds it in memory
constexpr qsizetype longestText = 64 * 1024;
// What packets are sealed with besides the key: one can't be passed off as
// coming from the other side, nor an answer as being to another question.
const QByteArray fromPhone = "gna1 phone";
const QByteArray fromHermod = "gna1 hermod";

QString hex(const QByteArray &bytes) { return QString::fromLatin1(bytes.toHex()); }
QString base64(const QByteArray &bytes) { return QString::fromLatin1(bytes.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals)); }

// One line of plain text.
QString line(const QString &text, int max)
{
    QString out;
    for (const QChar c : text)
        out += c.category() == QChar::Other_Control || c.category() == QChar::Other_Format ? QLatin1Char(' ') : c;
    return out.simplified().left(max).trimmed();
}

const char *const columns = "id, uid, device, kind, text, path, name, type, size, time, rev, gone";

} // namespace

Gna::Gna(const QString &dataDir, const QString &downloads, Networks *networks, QObject *parent)
    : QObject(parent)
    , m_near(networks)
    , m_connection(str("gna-%1").arg(quintptr(this)))
    , m_downloads(downloads)
    , m_server([this](const GnaServer::Request &request, const GnaServer::Reply &reply) { handle(request, reply); })
{
    QDir().mkpath(dataDir);
    const QString file = dataDir + str("/gna.sqlite");
    QSqlDatabase db = QSqlDatabase::addDatabase(str("QSQLITE"), m_connection);
    db.setDatabaseName(file);
    if (db.open()) {
        // The phones' keys are in it.
        QFile::setPermissions(file, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        query(str("CREATE TABLE IF NOT EXISTS state (name TEXT PRIMARY KEY, value TEXT)"));
        query(str("CREATE TABLE IF NOT EXISTS devices (id TEXT PRIMARY KEY, name TEXT, key BLOB, seen INTEGER)"));
        query(str("CREATE TABLE IF NOT EXISTS networks (id TEXT PRIMARY KEY, name TEXT)"));
        query(str("CREATE TABLE IF NOT EXISTS messages (id INTEGER PRIMARY KEY AUTOINCREMENT, uid TEXT UNIQUE, device TEXT, kind TEXT, "
                  "text TEXT, path TEXT, name TEXT, type TEXT, size INTEGER, time INTEGER, rev INTEGER, gone INTEGER DEFAULT 0)"));
    } else {
        m_problem = str("Its messages can't be kept: ") + db.lastError().text();
    }
    m_on = state(str("on"), str("1")) == str("1");
    for (QSqlQuery q = query(str("SELECT id, name, key, seen FROM devices")); q.next();)
        m_devices.insert(q.value(0).toString(), { q.value(1).toString(), q.value(2).toByteArray(), QDateTime::fromMSecsSinceEpoch(q.value(3).toLongLong()) });
    for (QSqlQuery q = query(str("SELECT id, name FROM networks")); q.next();)
        m_allowed.insert(q.value(0).toString(), q.value(1).toString());

    // What a crash left of files half received (another profile may be
    // receiving one right now).
    for (const QFileInfo &part : QDir(m_downloads).entryInfoList({ str(".gna-*.part") }, QDir::Files | QDir::Hidden))
        if (part.lastModified().daysTo(QDateTime::currentDateTime()) >= 1)
            QFile::remove(part.filePath());

    m_pairingEnd.setSingleShot(true);
    connect(&m_pairingEnd, &QTimer::timeout, this, &Gna::stopPairing);
    // Uploads that stopped, sessions no one uses, phones that went away.
    m_tidy.setInterval(10000);
    connect(&m_tidy, &QTimer::timeout, this, [this] {
        const QDateTime now = QDateTime::currentDateTime();
        const auto stopped = m_uploads.removeIf([&now](const std::pair<const QString &, Upload &> &u) { return u.second.last.secsTo(now) > 600; });
        if (stopped > 0)
            emit arrivingChanged();
        m_sessions.removeIf([&now](const std::pair<const QByteArray &, Session &> &s) { return s.second.last.secsTo(now) > 24 * 3600; });
        QSet<QString> online;
        for (auto it = m_devices.cbegin(); it != m_devices.cend(); ++it)
            if (it->seen.secsTo(now) < pollSeconds + 15)
                online.insert(it.key());
        if (online != m_online) {
            m_online = online;
            emit changed();
        }
    });
    connect(m_near, &Networks::changed, this, [this] {
        listen();
        emit changed();
    });
    if (m_on && !m_allowed.isEmpty())
        m_near->watch();
    listen();
}

Gna::~Gna()
{
    for (const auto &[id, device] : m_devices.asKeyValueRange())
        query(str("UPDATE devices SET seen = ? WHERE id = ?"), { device.seen.toMSecsSinceEpoch(), id });
    QSqlDatabase::database(m_connection, false).close();
    QSqlDatabase::removeDatabase(m_connection);
}

// ---- what's kept

QSqlQuery Gna::query(const QString &sql, const QVariantList &values) const
{
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(sql);
    for (const QVariant &value : values)
        q.addBindValue(value);
    if (!q.exec())
        qWarning("Hermod: Gna's messages: %s", qPrintable(q.lastError().text()));
    return q;
}

QString Gna::state(const QString &name, const QString &otherwise) const
{
    QSqlQuery q = query(str("SELECT value FROM state WHERE name = ?"), { name });
    return q.next() ? q.value(0).toString() : otherwise;
}

void Gna::setState(const QString &name, const QString &value)
{
    query(str("INSERT OR REPLACE INTO state (name, value) VALUES (?, ?)"), { name, value });
}

qint64 Gna::revision() const
{
    QSqlQuery q = query(str("SELECT COALESCE(MAX(rev), 0) FROM messages"));
    return q.next() ? q.value(0).toLongLong() : 0;
}

// ---- listening

void Gna::setOn(bool on)
{
    if (on == m_on)
        return;
    m_on = on;
    setState(str("on"), on ? str("1") : str("0"));
    if (on)
        m_near->watch();
    listen();
    emit changed();
}

void Gna::listen()
{
    const QList<GnaServer::Place> where = m_on ? places() : QList<GnaServer::Place>();
    if (where.isEmpty() && !m_pairing.device.isEmpty()) {
        // The code has this network's address.
        m_pairing = {};
        m_pairingEnd.stop();
        emit pairingChanged();
    }
    if (where.isEmpty() || (m_devices.isEmpty() && !m_pairing.active())) {
        m_server.close();
        // Those that wait for news hear that there won't be any.
        const QList<Waiting> waiting = std::exchange(m_waiting, {});
        for (const Waiting &w : waiting)
            w.answer({ { str("error"), str("session") } }, {});
        m_sessions.clear();
        m_online.clear();
        if (m_uploads.isEmpty()) // or else they end by themselves
            m_tidy.stop();
        return;
    }
    if (m_server.isListening() && m_server.places() == where)
        return;
    // Always the same port, so a phone's page keeps its address (and its key
    // with it). Every profile has its own.
    m_problem.clear();
    const quint16 before = quint16(state(str("port")).toUInt());
    if (before == 0 || !m_server.listen(where, before)) {
        for (int tries = 0; tries < 20 && !m_server.isListening(); ++tries)
            m_server.listen(where, quint16(47600 + QRandomGenerator::global()->bounded(100)));
        if (!m_server.isListening())
            m_problem = str("Phones can't connect: no port is free.");
        else if (before != 0 && !m_devices.isEmpty())
            m_problem = str("Another program took this computer's usual port, so phones have to scan a code again.");
        if (m_server.isListening())
            setState(str("port"), QString::number(m_server.port()));
    }
    m_tidy.start();
    emit changed();
}

QList<GnaServer::Place> Gna::places() const
{
    QList<GnaServer::Place> out;
    for (const Networks::Network &n : m_near->list())
        if (m_allowed.contains(n.id) && !n.open)
            out.append({ n.address, n.prefix });
    return out;
}

QVariantList Gna::networks() const
{
    QVariantList out;
    const QList<Networks::Network> near = m_near->list();
    for (QSqlQuery q = query(str("SELECT id, name FROM networks ORDER BY rowid")); q.next();) {
        const QString id = q.value(0).toString();
        const bool here = std::any_of(near.cbegin(), near.cend(), [&id](const Networks::Network &n) { return n.id == id; });
        out.append(QVariantMap { { str("id"), id }, { str("name"), q.value(1).toString() }, { str("here"), here } });
    }
    return out;
}

QVariantMap Gna::here() const
{
    const QList<Networks::Network> near = m_near->list();
    if (near.isEmpty())
        return {};
    Networks::Network n = near.first();
    for (const Networks::Network &other : near)
        if (m_allowed.contains(other.id)) {
            n = other;
            break;
        }
    return { { str("id"), n.id }, { str("name"), n.name }, { str("open"), n.open }, { str("allowed"), m_allowed.contains(n.id) } };
}

bool Gna::allowNetwork(const QString &id)
{
    for (const Networks::Network &n : m_near->list()) {
        if (n.id != id || n.open)
            continue;
        const QString name = line(n.name, 60);
        m_allowed.insert(id, name);
        query(str("INSERT OR REPLACE INTO networks (id, name) VALUES (?, ?)"), { id, name });
        listen();
        emit changed();
        return true;
    }
    return false;
}

void Gna::removeNetwork(const QString &id)
{
    if (m_allowed.remove(id) == 0)
        return;
    query(str("DELETE FROM networks WHERE id = ?"), { id });
    listen();
    emit changed();
}

// ---- phones

QVariantList Gna::devices() const
{
    QVariantList out;
    for (QSqlQuery q = query(str("SELECT id FROM devices ORDER BY rowid")); q.next();) {
        const QString id = q.value(0).toString();
        const Device d = m_devices.value(id);
        out.append(QVariantMap { { str("id"), id }, { str("name"), d.name }, { str("seen"), d.seen }, { str("online"), m_online.contains(id) } });
    }
    return out;
}

void Gna::startPairing(const QString &device)
{
    if (!isWorking())
        return;
    m_pairing = {};
    m_pairing.device = m_devices.contains(device) ? device : hex(GnaWire::randomBytes(8));
    m_pairing.codeKey = GnaWire::randomBytes(GnaWire::keySize);
    m_pairing.until.setRemainingTime(pairingSeconds * 1000);
    m_pairingEnd.start(pairingSeconds * 1000);
    listen();
    emit pairingChanged();
}

void Gna::stopPairing()
{
    if (m_pairing.device.isEmpty())
        return;
    m_pairing = {};
    m_pairingEnd.stop();
    listen();
    emit pairingChanged();
}

void Gna::nextAddress()
{
    ++m_address;
    emit pairingChanged();
}

QVariantMap Gna::pairing() const
{
    if (!m_pairing.active() || !m_server.isListening())
        return {};
    const QList<GnaServer::Place> here = m_server.places();
    // The key is after the #, which browsers never send.
    const QString url = str("http://%1:%2/#%3.%4").arg(here.at(m_address % here.size()).address.toString()).arg(m_server.port())
                                .arg(m_pairing.device, base64(m_pairing.codeKey));
    return { { str("url"), url }, { str("code"), qrCode(url) }, { str("device"), m_pairing.device }, { str("addresses"), here.size() } };
}

void Gna::renameDevice(const QString &id, const QString &name)
{
    const QString clean = line(name, 40);
    if (!m_devices.contains(id) || clean.isEmpty())
        return;
    m_devices[id].name = clean;
    query(str("UPDATE devices SET name = ? WHERE id = ?"), { clean, id });
    emit changed();
    emit messagesChanged();
}

void Gna::removeDevice(const QString &id)
{
    if (m_devices.remove(id) == 0)
        return;
    query(str("DELETE FROM devices WHERE id = ?"), { id });
    // Told now: later it may find nothing listening.
    forget(id, "removed");
    if (m_pairing.device == id)
        stopPairing();
    listen();
    emit changed();
}

void Gna::forget(const QString &device, const char *why)
{
    m_sessions.removeIf([&device](const std::pair<const QByteArray &, Session &> &s) { return s.second.device == device; });
    const QList<Waiting> waiting = std::exchange(m_waiting, {});
    for (const Waiting &w : waiting) {
        if (w.device == device)
            w.answer({ { str("error"), str(why) } }, {});
        else
            m_waiting.append(w);
    }
    m_online.remove(device);
    if (m_uploads.removeIf([&device](const std::pair<const QString &, Upload &> &u) { return u.second.device == device; }) > 0)
        emit arrivingChanged();
}

// ---- messages

QString Gna::firstLink(const QString &text)
{
    static const QRegularExpression link(str("\\bhttps?://[^\\s<>\"]+"), QRegularExpression::CaseInsensitiveOption);
    QString found = link.match(text).captured();
    while (!found.isEmpty() && str(".,;:!?)'").contains(found.back()))
        found.chop(1);
    const QUrl url(found, QUrl::StrictMode);
    return url.isValid() && !url.host().isEmpty() ? found : QString();
}

QVariantMap Gna::message(const QSqlQuery &q) const
{
    const QString device = q.value(2).toString();
    const QString path = q.value(5).toString();
    return { { str("id"), q.value(0).toInt() }, { str("fromPhone"), !device.isEmpty() },
             { str("from"), device.isEmpty() ? QString() : m_devices.contains(device) ? m_devices.value(device).name : str("A phone") },
             { str("kind"), q.value(3).toString() }, { str("text"), q.value(4).toString() }, { str("link"), firstLink(q.value(4).toString()) },
             { str("path"), path }, { str("there"), !path.isEmpty() && QFileInfo(path).isFile() },
             { str("name"), q.value(6).toString() }, { str("picture"), q.value(7).toString().startsWith(str("image/")) },
             { str("size"), q.value(8).toLongLong() }, { str("time"), QDateTime::fromMSecsSinceEpoch(q.value(9).toLongLong()) } };
}

QVariantList Gna::messages() const
{
    QVariantList out;
    for (QSqlQuery q = query(str("SELECT ") + str(columns) + str(" FROM messages WHERE gone = 0 ORDER BY id")); q.next();)
        out.append(message(q));
    return out;
}

int Gna::unread() const
{
    QSqlQuery q = query(str("SELECT COUNT(*) FROM messages WHERE gone = 0 AND device != '' AND id > ?"), { state(str("seen"), str("0")).toLongLong() });
    return q.next() ? q.value(0).toInt() : 0;
}

void Gna::markSeen()
{
    if (unread() == 0)
        return;
    QSqlQuery q = query(str("SELECT COALESCE(MAX(id), 0) FROM messages"));
    if (q.next())
        setState(str("seen"), q.value(0).toString());
    emit messagesChanged();
}

bool Gna::known(const QString &uid) const { return query(str("SELECT 1 FROM messages WHERE uid = ?"), { uid }).next(); }

void Gna::add(const QString &uid, const QString &device, const QString &kind, const QString &text, const QString &path,
              const QString &name, const QString &type, qint64 size)
{
    if (known(uid))
        return;
    query(str("INSERT INTO messages (uid, device, kind, text, path, name, type, size, time, rev) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
          // Not null: "" is this computer.
          { uid, device.isNull() ? str("") : device, kind, text, path, name, type, size, QDateTime::currentMSecsSinceEpoch(), revision() + 1 });
    query(str("DELETE FROM messages WHERE id <= (SELECT MAX(id) FROM messages) - ?"), { keptMessages });
    messagesMoved();
    if (!device.isEmpty()) {
        QSqlQuery q = query(str("SELECT ") + str(columns) + str(" FROM messages WHERE uid = ?"), { uid });
        if (q.next())
            emit received(message(q));
    }
}

void Gna::messagesMoved()
{
    ++m_version;
    emit messagesChanged();
    const qint64 now = revision();
    const QList<Waiting> waiting = std::exchange(m_waiting, {});
    for (const Waiting &w : waiting) {
        if (w.since < now)
            w.answer({ { str("rev"), now }, { str("messages"), since(w.since, w.device) } }, {});
        else
            m_waiting.append(w);
    }
}

bool Gna::sendText(const QString &text)
{
    const QString clean = text.trimmed();
    if (clean.isEmpty() || clean.size() > longestText)
        return false;
    add(hex(GnaWire::randomBytes(8)), str(""), str("text"), clean, {}, {}, {}, 0);
    return true;
}

QString Gna::sendFile(const QString &fileOrUrl)
{
    const QUrl url(fileOrUrl);
    const QFileInfo file(url.isLocalFile() ? url.toLocalFile() : fileOrUrl);
    if (!file.isFile() || !file.isReadable())
        return file.isDir() ? str("Folders can't be sent, only files.") : str("That file can't be read.");
    if (file.size() > largestToPhone)
        return str("“%1” is too large: up to 500 MB can be sent to a phone.").arg(file.fileName());
    // It isn't copied: the phone gets it from where it is.
    add(hex(GnaWire::randomBytes(8)), str(""), str("file"), {}, file.absoluteFilePath(), line(file.fileName(), 200),
        QMimeDatabase().mimeTypeForFile(file).name(), file.size());
    return {};
}

void Gna::remove(int id)
{
    // The phones have to hear of it, so what's left of it stays, empty.
    query(str("UPDATE messages SET gone = 1, text = '', path = '', name = '', type = '', size = 0, rev = ? WHERE id = ? AND gone = 0"), { revision() + 1, id });
    m_thumbnails.remove(id);
    messagesMoved();
}

void Gna::clear()
{
    query(str("UPDATE messages SET text = '', path = '', name = '', type = '', size = 0, gone = 1, rev = ? WHERE gone = 0"), { revision() + 1 });
    m_thumbnails.clear();
    messagesMoved();
}

QByteArray Gna::smallPicture(int id)
{
    if (m_thumbnails.contains(id))
        return m_thumbnails.value(id);
    QSqlQuery q = query(str("SELECT path, type FROM messages WHERE id = ? AND gone = 0"), { id });
    QByteArray out;
    if (q.next() && q.value(1).toString().startsWith(str("image/"))) {
        QFile file(q.value(0).toString());
        if (file.size() < 60 * 1024 * 1024 && file.open(QIODevice::ReadOnly)) {
            const QImage image = Pictures::read(&file, 12000, QSize(480, 480));
            // On white: a JPEG has no see-through parts.
            QImage flat(image.size(), QImage::Format_RGB32);
            flat.fill(Qt::white);
            if (!image.isNull()) {
                QPainter(&flat).drawImage(0, 0, image);
                QBuffer buffer(&out);
                buffer.open(QIODevice::WriteOnly);
                flat.save(&buffer, "JPEG", 80);
            }
        }
    }
    if (m_thumbnails.size() > 200)
        m_thumbnails.clear();
    m_thumbnails.insert(id, out);
    return out;
}

QString Gna::thumbnail(int id)
{
    const QByteArray picture = smallPicture(id);
    return picture.isEmpty() ? QString() : str("data:image/jpeg;base64,") + QString::fromLatin1(picture.toBase64());
}

QString Gna::qrCode(const QString &text) const
{
    const std::unique_ptr<QRcode, decltype(&QRcode_free)> code(
            QRcode_encodeString8bit(text.toUtf8().constData(), 0, text.size() < 200 ? QR_ECLEVEL_M : QR_ECLEVEL_L), QRcode_free);
    if (!code)
        return {};
    // Four modules of white around it, as the standard asks.
    const int side = code->width + 8, scale = std::max(2, 480 / side);
    QImage image(side * scale, side * scale, QImage::Format_RGB32);
    image.fill(Qt::white);
    for (int y = 0; y < code->width * scale; ++y)
        for (int x = 0; x < code->width * scale; ++x)
            if (code->data[(y / scale) * code->width + x / scale] & 1)
                image.setPixel(x + 4 * scale, y + 4 * scale, qRgb(0, 0, 0));
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return str("data:image/png;base64,") + QString::fromLatin1(png.toBase64());
}

// ---- what phones ask

void Gna::handle(const GnaServer::Request &r, const GnaServer::Reply &reply)
{
    if (r.method == "GET") {
        static const QHash<QByteArray, std::pair<QString, QByteArray>> files {
            { "/", { str("index.html"), "text/html; charset=utf-8" } },
            { "/gna.js", { str("gna.js"), "text/javascript; charset=utf-8" } },
            { "/gna.css", { str("gna.css"), "text/css; charset=utf-8" } },
            { "/icon.svg", { str("icon.svg"), "image/svg+xml" } },
            { "/noble/chacha.js", { str("noble/chacha.js"), "text/javascript; charset=utf-8" } },
            { "/noble/_arx.js", { str("noble/_arx.js"), "text/javascript; charset=utf-8" } },
            { "/noble/_poly1305.js", { str("noble/_poly1305.js"), "text/javascript; charset=utf-8" } },
            { "/noble/utils.js", { str("noble/utils.js"), "text/javascript; charset=utf-8" } },
        };
        const auto [name, type] = files.value(r.path);
        QFile file(str(":/gna/") + name);
        if (name.isEmpty() || !file.open(QIODevice::ReadOnly)) {
            reply({ 404, "text/plain; charset=utf-8", "Not here.\n" });
            return;
        }
        reply({ 200, type, file.readAll().replace("{{title}}", title().toUtf8()) });
        return;
    }
    if (r.method == "POST" && r.path.startsWith("/api/"))
        api(QString::fromLatin1(r.path.mid(5)), r.body, reply);
    else
        reply({ 404, "text/plain; charset=utf-8", "Not here.\n" });
}

void Gna::api(const QString &id, const QByteArray &sealed, const GnaServer::Reply &reply)
{
    const QByteArray nonce = sealed.left(GnaWire::nonceSize);
    const auto refuse = [&reply] { reply({ 403, "text/plain; charset=utf-8", "No.\n" }); };
    const auto with = [reply, nonce](const QByteArray &key) -> Answer {
        return [reply, nonce, key](const QJsonObject &head, const QByteArray &body) {
            reply({ 200, "application/octet-stream", GnaWire::seal(key, { head, body }, fromHermod + nonce) });
        };
    };
    GnaWire::Packet packet;
    const bool pairing = m_pairing.active() && m_pairing.device == id;

    // The code's key: only to be given the one to keep, and only to the
    // first that asks (who may ask again if the answer got lost).
    if (pairing && GnaWire::open(m_pairing.codeKey, sealed, fromPhone, &packet)) {
        const QString claim = packet.head.value(str("claim")).toString();
        if (claim.size() < 16 || (!m_pairing.claim.isEmpty() && m_pairing.claim != claim)) {
            refuse();
            return;
        }
        m_pairing.claim = claim;
        if (m_pairing.newKey.isEmpty())
            m_pairing.newKey = GnaWire::randomBytes(GnaWire::keySize);
        with(m_pairing.codeKey)({ { str("key"), base64(m_pairing.newKey) } }, {});
        return;
    }
    // It has its own key now: the phone is connected and the code is over.
    if (pairing && !m_pairing.newKey.isEmpty() && GnaWire::open(m_pairing.newKey, sealed, fromPhone, &packet)) {
        const QByteArray key = m_pairing.newKey;
        const QString name = m_devices.contains(id) ? m_devices.value(id).name : line(packet.head.value(str("name")).toString(), 40);
        forget(id, "session");
        m_devices.insert(id, { name.isEmpty() ? str("Phone") : name, key, QDateTime::currentDateTime() });
        query(str("INSERT OR REPLACE INTO devices (id, name, key, seen) VALUES (?, ?, ?, ?)"),
              { id, m_devices.value(id).name, key, QDateTime::currentMSecsSinceEpoch() });
        m_pairing = {};
        m_pairingEnd.stop();
        m_online.insert(id);
        emit pairingChanged();
        emit changed();
        emit paired(m_devices.value(id).name);
    } else if (!m_devices.contains(id) || !GnaWire::open(m_devices.value(id).key, sealed, fromPhone, &packet)) {
        refuse();
        return;
    }

    const Answer answer = with(m_devices.value(id).key);
    m_devices[id].seen = QDateTime::currentDateTime();
    if (!m_online.contains(id)) {
        m_online.insert(id);
        emit changed();
    }
    const QString op = packet.head.value(str("op")).toString();
    if (op == str("hello")) {
        hello(id, packet.head, answer);
        return;
    }
    // Every other request is part of a session, which ends with Hermod, and
    // has an id of its own: one that was recorded can't be sent again.
    const auto session = m_sessions.find(packet.head.value(str("s")).toString().toLatin1());
    const QString once = packet.head.value(str("id")).toString();
    if (session == m_sessions.end() || session->device != id || session->used.size() > 50000) {
        answer({ { str("error"), str("session") } }, {});
        return;
    }
    if (once.size() < 8 || session->used.contains(once)) {
        refuse();
        return;
    }
    session->used.insert(once);
    session->last = QDateTime::currentDateTime();
    request(id, op, packet, answer);
}

void Gna::hello(const QString &device, const QJsonObject &, const Answer &answer)
{
    // A few at a time (tabs left open on the phone); the one used longest
    // ago makes room.
    QList<QByteArray> mine;
    for (auto it = m_sessions.cbegin(); it != m_sessions.cend(); ++it)
        if (it->device == device)
            mine.append(it.key());
    if (mine.size() >= 8)
        m_sessions.remove(*std::min_element(mine.cbegin(), mine.cend(), [this](const QByteArray &a, const QByteArray &b) {
            return m_sessions.value(a).last < m_sessions.value(b).last;
        }));
    const QByteArray session = GnaWire::randomBytes(16).toHex();
    m_sessions.insert(session, { device, {}, QDateTime::currentDateTime() });
    const qint64 now = revision();
    // The last hundred; "since" skips what was deleted before.
    QSqlQuery q = query(str("SELECT COALESCE(MIN(rev), 1) FROM (SELECT rev FROM messages WHERE gone = 0 ORDER BY id DESC LIMIT 100)"));
    const qint64 from = q.next() ? q.value(0).toLongLong() - 1 : 0;
    QJsonArray messages;
    for (const QJsonValue &m : since(from, device))
        if (!m.toObject().contains(str("gone")))
            messages.append(m);
    answer({ { str("v"), 1 }, { str("s"), QString::fromLatin1(session) }, { str("title"), title() },
             { str("computer"), QSysInfo::machineHostName() }, { str("name"), m_devices.value(device).name },
             { str("chunk"), chunkSize - 1024 }, { str("rev"), now }, { str("messages"), messages } }, {});
}

QJsonArray Gna::since(qint64 from, const QString &device) const
{
    QJsonArray out;
    for (QSqlQuery q = query(str("SELECT ") + str(columns) + str(" FROM messages WHERE rev > ? ORDER BY id"), { from }); q.next();) {
        const int id = q.value(0).toInt();
        if (q.value(11).toInt() != 0) {
            out.append(QJsonObject { { str("id"), id }, { str("gone"), true } });
            continue;
        }
        const QVariantMap m = message(q);
        out.append(QJsonObject { { str("id"), id }, { str("uid"), q.value(1).toString() }, { str("mine"), q.value(2).toString() == device },
                                 { str("from"), m.value(str("from")).toString() }, { str("kind"), m.value(str("kind")).toString() },
                                 { str("text"), m.value(str("text")).toString() }, { str("name"), m.value(str("name")).toString() },
                                 { str("type"), q.value(7).toString() }, { str("size"), q.value(8).toLongLong() },
                                 { str("there"), m.value(str("there")).toBool() }, { str("time"), q.value(9).toLongLong() } });
    }
    return out;
}

void Gna::poll(const QString &device, qint64 from, const Answer &answer)
{
    const qint64 now = revision();
    if (from < now) {
        answer({ { str("rev"), now }, { str("messages"), since(from, device) } }, {});
        return;
    }
    // Held until there's something, or for a while: then the phone asks again.
    const auto said = std::make_shared<bool>(false);
    const auto once = [said, answer](const QJsonObject &head, const QByteArray &body) {
        if (!std::exchange(*said, true))
            answer(head, body);
    };
    if (m_waiting.size() >= 32)
        m_waiting.takeFirst().answer({ { str("rev"), now } }, {});
    m_waiting.append({ device, from, once });
    QTimer::singleShot(pollSeconds * 1000, this, [once, now] { once({ { str("rev"), now } }, {}); });
}

void Gna::request(const QString &device, const QString &op, const GnaWire::Packet &packet, const Answer &answer)
{
    const QJsonObject &head = packet.head;
    const auto error = [&answer](const char *what) { answer({ { str("error"), str(what) } }, {}); };
    static const QRegularExpression uidPattern(str("^[0-9a-f]{16,64}$"));

    if (op == str("poll")) {
        poll(device, head.value(str("since")).toInteger(), answer);
    } else if (op == str("text")) {
        const QString uid = head.value(str("uid")).toString(), text = head.value(str("text")).toString().trimmed();
        if (!uidPattern.match(uid).hasMatch() || text.isEmpty() || text.size() > longestText) {
            error("text");
            return;
        }
        add(uid, device, str("text"), text, {}, {}, {}, 0);
        answer({ { str("done"), true } }, {});
    } else if (op == str("file") || op == str("chunk") || op == str("cancel")) {
        if (!uidPattern.match(head.value(str("uid")).toString()).hasMatch())
            error("file");
        else
            upload(device, op, packet, answer);
    } else if (op == str("get") || op == str("thumb")) {
        // Only what's in the messages, by its number.
        const int id = head.value(str("message")).toInt();
        if (op == str("thumb")) {
            const QByteArray picture = smallPicture(id);
            answer({ { str("size"), picture.size() } }, picture);
            return;
        }
        QSqlQuery q = query(str("SELECT path, size FROM messages WHERE id = ? AND gone = 0 AND kind = 'file'"), { id });
        QFile file(q.next() ? q.value(0).toString() : QString());
        const qint64 offset = head.value(str("offset")).toInteger();
        // A file that changed size since isn't the one that was sent.
        if (file.fileName().isEmpty() || !QFileInfo(file.fileName()).isFile() || file.size() != q.value(1).toLongLong()
            || !file.open(QIODevice::ReadOnly) || offset < 0 || !file.seek(offset)) {
            error("gone");
            return;
        }
        answer({ { str("size"), file.size() } }, file.read(chunkSize - 1024));
    } else if (op == str("delete")) {
        remove(head.value(str("message")).toInt());
        answer({ { str("done"), true } }, {});
    } else if (op == str("leave")) {
        answer({ { str("done"), true } }, {});
        // Not while its request is being answered.
        QTimer::singleShot(0, this, [this, device] { removeDevice(device); });
    } else {
        error("op");
    }
}

// ---- files from a phone

QString Gna::safeName(const QString &name)
{
    QString out;
    // Only its last part, without what folders, shells or eyes trip over.
    for (const QChar c : name.section(QLatin1Char('/'), -1).section(QLatin1Char('\\'), -1))
        if (c.category() != QChar::Other_Control && c.category() != QChar::Other_Format && c.category() != QChar::Separator_Line
            && c.category() != QChar::Separator_Paragraph && !str("<>:\"|?*").contains(c))
            out += c;
    out = out.trimmed();
    while (out.startsWith(QLatin1Char('.')) || out.startsWith(QLatin1Char('-')) || out.startsWith(QLatin1Char(' ')))
        out.remove(0, 1);
    // File systems count bytes (255); the ending is kept.
    const QString ending = QFileInfo(out).suffix().left(16);
    while (out.toUtf8().size() > 180)
        out = ending.isEmpty() ? out.chopped(1) : out.chopped(ending.size() + 2) + QLatin1Char('.') + ending;
    return out.isEmpty() ? str("file") : out;
}

QVariantList Gna::arriving() const
{
    QVariantList out;
    for (const Upload &u : m_uploads)
        out.append(QVariantMap { { str("name"), u.name }, { str("size"), u.size }, { str("received"), u.received } });
    return out;
}

void Gna::upload(const QString &device, const QString &op, const GnaWire::Packet &packet, const Answer &answer)
{
    const QJsonObject &head = packet.head;
    const QString uid = head.value(str("uid")).toString();
    const auto error = [&answer](const char *what) { answer({ { str("error"), str(what) } }, {}); };
    auto it = m_uploads.find(uid);
    if (it != m_uploads.end() && it->device != device) {
        error("file");
        return;
    }
    if (op == str("cancel")) {
        if (it != m_uploads.end())
            m_uploads.erase(it);
        emit arrivingChanged();
        answer({ { str("done"), true } }, {});
        return;
    }
    if (it == m_uploads.end()) {
        if (known(uid)) {
            // It's all here: the phone missed the answer.
            answer({ { str("done"), true } }, {});
            return;
        }
        if (op != str("file")) {
            error("restart");
            return;
        }
        Upload u { device, safeName(head.value(str("name")).toString()), line(head.value(str("type")).toString(), 100).toLower(),
                   head.value(str("size")).toInteger(-1), 0, {}, QDateTime::currentDateTime() };
        if (u.size < 0 || u.size > largestFromPhone) {
            error("large");
            return;
        }
        QDir().mkpath(m_downloads);
        qint64 coming = u.size;
        int mine = 0;
        for (const Upload &other : std::as_const(m_uploads)) {
            coming += other.size - other.received;
            mine += other.device == device ? 1 : 0;
        }
        if (QStorageInfo(m_downloads).bytesAvailable() < coming + 200 * 1024 * 1024) {
            error("space");
            return;
        }
        if (mine >= 8) {
            error("many");
            return;
        }
        // Under a name of its own until it's complete; gone if it never is.
        u.file = std::shared_ptr<QFile>(new QFile(m_downloads + str("/.gna-") + uid + str(".part")), [](QFile *f) {
            if (f->isOpen())
                f->remove();
            delete f;
        });
        if (!u.file->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            error("write");
            return;
        }
        it = m_uploads.insert(uid, u);
    } else if (op == str("chunk")) {
        // Again, or not in order: the phone goes on from what's here.
        if (head.value(str("offset")).toInteger(-1) == it->received && !packet.body.isEmpty()) {
            if (it->received + packet.body.size() > it->size || it->file->write(packet.body) != packet.body.size()) {
                m_uploads.erase(it);
                emit arrivingChanged();
                error("write");
                return;
            }
            it->received += packet.body.size();
        }
    }
    it->last = QDateTime::currentDateTime();
    if (it->received < it->size) {
        answer({ { str("received"), it->received } }, {});
        emit arrivingChanged();
        return;
    }
    // Complete. Never over a file that's there.
    const Upload u = *it;
    const bool written = u.file->flush() && u.file->error() == QFileDevice::NoError;
    const QFileInfo wanted(u.name);
    const QString ending = wanted.suffix().isEmpty() ? QString() : QLatin1Char('.') + wanted.suffix();
    const QString base = u.name.chopped(ending.size());
    QString path = m_downloads + QLatin1Char('/') + u.name;
    u.file->close();
    bool moved = false;
    for (int i = 1; written && !moved && i < 1000; ++i) {
        if (i > 1)
            path = m_downloads + QLatin1Char('/') + base + str(" (%1)").arg(i - 1) + ending;
        moved = !QFileInfo::exists(path) && !QFileInfo(path).isSymLink() && u.file->rename(path);
    }
    m_uploads.remove(uid);
    emit arrivingChanged();
    if (!moved) {
        u.file->remove();
        error("write");
        return;
    }
    // What it is, going by what's in it; the phone's word only for its name.
    add(uid, device, str("file"), {}, path, QFileInfo(path).fileName(), QMimeDatabase().mimeTypeForFile(path).name(), u.size);
    answer({ { str("done"), true } }, {});
}
