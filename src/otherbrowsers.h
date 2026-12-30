#pragma once

#include <QString>
#include <QVariantList>

// The other web browsers on this computer, for a site that doesn't let
// Hermod in (Google's sign-in, see SiteAgent::refused).
namespace OtherBrowsers {
// { id, name } of each, the default one first, then by name. Never Hermod or
// its site apps, nor what the app menu leaves out.
QVariantList list();
// Opens a web page (http or https, nothing else) in one of them.
bool open(const QString &id, const QString &url);
}
