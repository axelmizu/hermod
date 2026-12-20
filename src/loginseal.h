// How a saved password is encrypted, and how a site is written: shared by
// Passwords and the sync of passwords (SyncLogins).
#pragma once

#include <QByteArray>
#include <QString>

namespace Logins {

// "https://example.com:8443" from an address; "" if it isn't a web page's.
QString originOf(const QString &url);

} // namespace Logins

namespace LoginSeal {

// The key, from Hermod's secret in the keyring (SafeStorage::hermodSecret).
QByteArray keyFrom(const QByteArray &secret);
// AES-256-GCM: "h1", a random 12-byte nonce, the text, a 16-byte tag. site
// is bound to it: the text can't be read under another site's name.
QByteArray seal(const QByteArray &plain, const QByteArray &key, const QString &site);
QByteArray unseal(const QByteArray &sealed, const QByteArray &key, const QString &site, bool *ok);

} // namespace LoginSeal
