// HTTPS-only mode's two rules, on their own so tests can check them.
#pragma once

#include <QString>

namespace Https {

// A host on the user's own network or computer: empty, a loopback,
// private or link-local address (or 100.64.0.0/10), a name without a dot,
// or one ending in .localhost, .local, .lan, .home.arpa or .internal.
// HTTPS-only mode leaves them be (routers, printers and local servers
// rarely have certificates).
bool isLocalHost(const QString &host);

// The https:// address for an http:// one (port 80 becomes the default).
QString upgradedUrl(const QString &url);

}
