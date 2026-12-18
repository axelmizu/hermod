#include "https.h"

#include <QHostAddress>
#include <QUrl>

namespace Https {

bool isLocalHost(const QString &hostName)
{
    QString h = hostName.toLower();
    if (h.startsWith(QLatin1Char('[')) && h.endsWith(QLatin1Char(']')))
        h = h.mid(1, h.size() - 2);
    if (h.endsWith(QLatin1Char('.')))
        h.chop(1);
    if (h.isEmpty())
        return true;
    QHostAddress address;
    if (address.setAddress(h))
        return address.isLoopback() || address.isPrivateUse() || address.isLinkLocal()
                || address.isInSubnet(QHostAddress::parseSubnet(QStringLiteral("100.64.0.0/10"))); // carrier and VPN networks
    if (!h.contains(QLatin1Char('.')))
        return true;
    for (const char *suffix : { ".localhost", ".local", ".lan", ".home.arpa", ".internal" })
        if (h.endsWith(QLatin1String(suffix)))
            return true;
    return false;
}

QString upgradedUrl(const QString &url)
{
    QUrl u(url);
    u.setScheme(QStringLiteral("https"));
    if (u.port() == 80)
        u.setPort(-1);
    return u.toString(QUrl::FullyEncoded);
}

}
