// The local networks this computer is on, told apart well enough to know the
// user's own again: by the router's hardware address, and by which of the
// connections saved in NetworkManager it is. A name alone (an SSID) proves
// nothing, as anyone can give a network any name.
#pragma once

#include <QHostAddress>
#include <QList>
#include <QObject>
#include <QTimer>

class Networks : public QObject
{
    Q_OBJECT
public:
    struct Network
    {
        QString id;      // the same only for the same network
        QString name;    // to show
        QHostAddress address;
        int prefix = 32;
        bool wireless = false;
        bool open = false; // Wi-Fi without a password
        // What it was found by; gone as soon as one of these changes.
        QString interface, router;
        bool operator==(const Network &o) const
        {
            return id == o.id && name == o.name && address == o.address && prefix == o.prefix && open == o.open && interface == o.interface && router == o.router;
        }
    };
    // A way out of this computer, as the kernel has it.
    struct Way
    {
        QString interface;
        QHostAddress gateway;
        QString router; // its hardware address, or "" if it isn't known yet
    };

    explicit Networks(QObject *parent = nullptr);
    ~Networks() override;

    // Looks now and whenever something changes, from here on.
    virtual void watch();
    // The likeliest first. Only networks that can be recognised.
    QList<Network> list() const { return m_list; }
    void set(const QList<Network> &list);

    // /proc/net/route and /proc/net/arp.
    static QList<Way> ways(const QByteArray &routes, const QByteArray &neighbours);
    // Whether an access point lets in anyone (NetworkManager's numbers).
    static bool letsAnyoneIn(uint flags, uint wpa, uint rsn);

signals:
    void changed();

private:
    void happened();
    void look();
    QList<Network> here(bool *unknown) const;
    static QList<Network> still(const QList<Network> &list, const QList<Network> &now);

    QList<Network> m_list;
    int m_round = 0;
    int m_tries = 0;
    int m_kernel = -1;
    QTimer m_soon;
    QTimer m_regularly;
};
