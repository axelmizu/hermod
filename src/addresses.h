#pragma once

#include <QString>

// Web addresses as people read and type them.
namespace Addresses {
// A host name as it's safe to show: in its own letters ("münchen.de"), or in
// its xn-- form where it could pass for another ("аррӏе.com" in Cyrillic).
QString safeHost(const QString &host);
// For reading: without https://, a user name (evil.example's "google.com@"
// is no part of where a page is from) or characters that can't be seen.
QString shown(const QString &url);
// The same, but complete: what the address bar holds while it's edited.
QString editable(const QString &url);
// Which site that is ("example.com", without www.), for messages. Never as a
// key to keep something under: that's Backend::host.
QString siteName(const QString &url);

// The address meant by what was typed, or "" if it's words to search for.
QString typed(const QString &text);
}
