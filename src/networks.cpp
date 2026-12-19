#include "networks.h"

#include "gnawire.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFile>
#include <QNetworkInterface>
#include <QSocketNotifier>
#include <QUdpSocket>
#include <QtEndian>

#include <functional>
#include <memory>

#include <linux/rtnetlink.h>
#include <sys/socket.h>
#include <unistd.h>

namespace {

QString str(const char *text) { return QString::fromUtf8(text); }
const QString nm = QStringLiteral("org.freedesktop.NetworkManager");

QByteArray contents(const char *path)
{
    QFile file(str(path));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

using Properties = std::function<void(bool ok, const QVariantMap &values)>;
void properties(QObject *owner, const QString &path, const QString &interface, const Properties &then)
{
    QDBusMessage call = QDBusMessage::createMethodCall(nm, path, str("org.freedesktop.DBus.Properties"), str("GetAll"));
    call << interface;
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(call, 3000), owner);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, owner, [watcher, then] {
        watcher->deleteLater();
        const QDBusPendingReply<QVariantMap> reply = *watcher;
        then(!reply.isError(), reply.isError() ? QVariantMap() : reply.value());
    });
}

// Which saved connection an interface has. ok is false if it couldn't be
// found out; without NetworkManager there's none, which is an answer too.
struct Connection
{
    bool ok = false;
    QString uuid, name;
    bool open = false;
};
void connectionOf(QObject *owner, const QString &interface, const std::function<void(const Connection &)> &then)
{
    const QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected()) {
        then({ true, {}, {}, false });
        return;
    }
    QDBusMessage call = QDBusMessage::createMethodCall(nm, str("/org/freedesktop/NetworkManager"), nm, str("GetDeviceByIpIface"));
    call << interface;
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(call, 3000), owner);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, owner, [owner, watcher, then] {
        watcher->deleteLater();
        const QDBusPendingReply<QDBusObjectPath> device = *watcher;
        if (device.isError()) {
            // It isn't there, or doesn't know the interface. Too busy to
            // answer is another matter.
            const QDBusError error = device.error();
            then({ error.type() == QDBusError::ServiceUnknown || error.name() == nm + str(".UnknownDevice"), {}, {}, false });
            return;
        }
        properties(owner, device.value().path(), nm + str(".Device"), [owner, then](bool ok, const QVariantMap &device) {
            const QString active = device.value(str("ActiveConnection")).value<QDBusObjectPath>().path();
            if (!ok || active.isEmpty() || active == str("/")) {
                then({ ok, {}, {}, false });
                return;
            }
            properties(owner, active, nm + str(".Connection.Active"), [owner, then](bool ok, const QVariantMap &connection) {
                const Connection found { ok && !connection.value(str("Uuid")).toString().isEmpty(), connection.value(str("Uuid")).toString(),
                                         connection.value(str("Id")).toString(), false };
                if (!found.ok || connection.value(str("Type")).toString() != str("802-11-wireless")) {
                    then(found);
                    return;
                }
                properties(owner, connection.value(str("SpecificObject")).value<QDBusObjectPath>().path(), nm + str(".AccessPoint"),
                           [then, found](bool ok, const QVariantMap &point) {
                    Connection wifi = found;
                    wifi.ok = ok && point.contains(str("RsnFlags"));
                    wifi.open = Networks::letsAnyoneIn(point.value(str("Flags")).toUInt(), point.value(str("WpaFlags")).toUInt(), point.value(str("RsnFlags")).toUInt());
                    then(wifi);
                });
            });
        });
    });
}

} // namespace

Networks::Networks(QObject *parent)
    : QObject(parent)
{
    m_soon.setSingleShot(true);
    connect(&m_soon, &QTimer::timeout, this, &Networks::look);
    m_regularly.setInterval(60000);
    connect(&m_regularly, &QTimer::timeout, this, &Networks::look);
}

Networks::~Networks()
{
    if (m_kernel >= 0)
        ::close(m_kernel);
}

void Networks::set(const QList<Network> &list)
{
    if (list == m_list)
        return;
    m_list = list;
    emit changed();
}

bool Networks::letsAnyoneIn(uint flags, uint wpa, uint rsn)
{
    if ((wpa | rsn) == 0)
        return (flags & 0x1) == 0; // NM_802_11_AP_FLAGS_PRIVACY: WEP
    // A password, SAE or a company login. Enhanced Open encrypts, but lets
    // anyone in.
    return ((wpa | rsn) & (0x100 | 0x200 | 0x400 | 0x2000)) == 0;
}

QList<Networks::Way> Networks::ways(const QByteArray &routes, const QByteArray &neighbours)
{
    QHash<QString, QString> routers; // interface + address
    for (const QByteArray &line : neighbours.split('\n').mid(1)) {
        const QList<QByteArray> f = line.simplified().split(' ');
        bool ok = false;
        // Flags: 2 is "complete".
        if (f.size() >= 6 && (f.at(2).toUInt(&ok, 16) & 0x2) && ok && f.at(3) != "00:00:00:00:00:00")
            routers.insert(QString::fromLatin1(f.at(5) + ' ' + f.at(0)), QString::fromLatin1(f.at(3).toLower()));
    }
    QList<std::pair<int, Way>> found;
    for (const QByteArray &line : routes.split('\n').mid(1)) {
        const QList<QByteArray> f = line.simplified().split(' ');
        if (f.size() < 8 || f.at(1) != "00000000" || f.at(7) != "00000000")
            continue;
        bool ok = false;
        const QHostAddress gateway(qFromBigEndian(f.at(2).toUInt(&ok, 16)));
        if (!ok || gateway.toIPv4Address() == 0)
            continue;
        const QString interface = QString::fromLatin1(f.at(0));
        found.append({ f.at(6).toInt(), { interface, gateway, routers.value(interface + QLatin1Char(' ') + gateway.toString()) } });
    }
    std::stable_sort(found.begin(), found.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    QList<Way> out;
    for (const auto &[metric, way] : std::as_const(found))
        out.append(way);
    return out;
}

void Networks::watch()
{
    if (m_regularly.isActive())
        return;
    m_regularly.start();
    // The kernel says when a link, an address or a route comes or goes.
    m_kernel = ::socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_ROUTE);
    sockaddr_nl address {};
    address.nl_family = AF_NETLINK;
    address.nl_groups = RTMGRP_LINK | RTMGRP_IPV4_IFADDR | RTMGRP_IPV4_ROUTE;
    if (m_kernel >= 0 && ::bind(m_kernel, reinterpret_cast<sockaddr *>(&address), sizeof address) == 0) {
        auto *notifier = new QSocketNotifier(m_kernel, QSocketNotifier::Read, this);
        connect(notifier, &QSocketNotifier::activated, this, &Networks::happened);
    } else {
        qWarning("Hermod: the kernel doesn't tell about networks; looking every few seconds instead");
        m_regularly.setInterval(3000);
    }
    look();
}

void Networks::happened()
{
    // What it was doesn't matter, and some may have been lost: it's only a
    // reason to look.
    char buffer[16384];
    while (::recv(m_kernel, buffer, sizeof buffer, 0) > 0) { }
    ++m_round; // what's being asked was about before
    set(still(m_list, here(nullptr))); // at once; a new one can take its time
    m_tries = 0;
    m_soon.start(150);
}

QList<Networks::Network> Networks::here(bool *unknown) const
{
    QList<Network> out;
    for (const Way &way : ways(contents("/proc/net/route"), contents("/proc/net/arp"))) {
        const QNetworkInterface net = QNetworkInterface::interfaceFromName(way.interface);
        // Not through a VPN's tunnel.
        if (net.type() != QNetworkInterface::Wifi && net.type() != QNetworkInterface::Ethernet)
            continue;
        for (const QNetworkAddressEntry &entry : net.addressEntries()) {
            if (entry.ip().protocol() != QAbstractSocket::IPv4Protocol || !GnaServer::isNear(entry.ip()) || !way.gateway.isInSubnet(entry.ip(), entry.prefixLength()))
                continue;
            if (way.router.isEmpty()) {
                if (unknown)
                    *unknown = true;
                // Anything sent to it makes the kernel ask for its hardware
                // address (port 9 throws away what it gets).
                QUdpSocket().writeDatagram("\n", way.gateway, 9);
                break;
            }
            const bool wireless = net.type() == QNetworkInterface::Wifi;
            out.append({ {}, (wireless ? str("Wi-Fi") : str("Wired network")) + str(" (router ") + way.gateway.toString() + QLatin1Char(')'),
                         entry.ip(), entry.prefixLength(), wireless, false, way.interface, way.router });
            break;
        }
    }
    return out;
}

// Those of the list that are there now.
QList<Networks::Network> Networks::still(const QList<Network> &list, const QList<Network> &now)
{
    QList<Network> left;
    for (const Network &was : list)
        for (const Network &is : now)
            if (is.interface == was.interface && is.router == was.router && is.address == was.address && is.prefix == was.prefix) {
                left.append(was);
                break;
            }
    return left;
}

void Networks::look()
{
    bool unknown = false;
    const QList<Network> found = here(&unknown);
    if (unknown && ++m_tries < 12)
        m_soon.start(500);
    set(still(m_list, found));
    if (found.isEmpty())
        return;
    const int round = ++m_round;
    struct Asked { QList<Network> list; QList<bool> known; qsizetype left; };
    const auto asked = std::make_shared<Asked>(Asked { found, QList<bool>(found.size(), false), found.size() });
    for (qsizetype i = 0; i < found.size(); ++i)
        connectionOf(this, found.at(i).interface, [this, round, asked, i](const Connection &c) {
            Network &n = asked->list[i];
            asked->known[i] = c.ok;
            n.id = c.uuid + QLatin1Char('|') + n.router;
            if (!c.name.isEmpty())
                n.name = c.name;
            n.open = c.open;
            if (--asked->left > 0 || round != m_round)
                return;
            QList<Network> out;
            for (qsizetype k = 0; k < asked->list.size(); ++k)
                if (asked->known.at(k))
                    out.append(asked->list.at(k));
            if (out.size() < asked->list.size() && ++m_tries < 12)
                m_soon.start(1000);
            // It may have changed again while this was asked.
            set(still(out, here(nullptr)));
        });
}
