#pragma once

#include <QByteArray>
#include <QString>

class QUrl;

// Sites that turn Hermod away for what its engine says about itself.
// Google's sign-in (accounts.google.com) answers "This browser or app may not
// be secure" to Qt's engine whatever its Chrome version, but lets a browser
// saying it's Firefox sign in: only that site gets Firefox's user agent, both
// in the requests' User-Agent header (AdBlocker::interceptRequest) and for
// its scripts (script(), run in every frame before the page's own). The rest
// of the web keeps Hermod's own, Chrome's without "QtWebEngine".
namespace SiteAgent {
// The user agent sent to url instead of the profile's, or empty.
QByteArray forUrl(const QUrl &url);
// Firefox's, for this computer (e.g. "X11; Linux x86_64").
QByteArray firefox();
// A page script that gives navigator.userAgent (and appVersion) the same
// user agent in the frames of those sites, and does nothing elsewhere.
QString script();

// It isn't always enough: Google still turns Hermod away some of the time.
// Is url the page where it says so?
bool refused(const QUrl &url);
// Where to sign in instead, in another browser: the page the person came
// from, or else where Google was to go on to, or its sign-in's start.
QUrl startAgainAt(const QUrl &refusedPage, const QUrl &cameFrom);
}
