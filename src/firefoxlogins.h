// Firefox's saved logins (logins.json), decrypted with NSS and the
// profile's key4.db. NSS is set up once per process, and Qt WebEngine's
// Chromium uses NSS too, so this runs in a process of its own: Hermod
// started again as `valkyrie-browser --firefox-logins PROFILE`, reading
// Firefox's Primary Password (if it has one) as a line on its standard input
// and writing JSON on its standard output:
//   { "logins": [{ "origin", "username", "password", "created" }],
//     "error": "...", "needsPassword": true }
#pragma once

#include <QString>

namespace FirefoxLogins {

constexpr const char *argument = "--firefox-logins";

// The helper process's work; its exit status.
int run(const QString &profileDir);

} // namespace FirefoxLogins
