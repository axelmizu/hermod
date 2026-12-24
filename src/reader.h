// Reader view's page: the article Mozilla Readability found in a page
// (data/readability, run in Tab.qml), alone, in Hermod's colours.
#pragma once

#include <QString>
#include <QVariantMap>

namespace Reader {

// The most HTML a page loaded with loadHtml may be: Qt sends it as a data:
// URL in base64, and Chromium takes URLs up to 2 MiB.
constexpr qsizetype maxPageBytes = 1500 * 1000;

// article: { title, byline, siteName, content (HTML), words, lang, dir, url };
// look: { bg, surface, text, subtext, accent, border (#rrggbb), light (bool),
// font ("serif" or "sans") }. Empty if it would be too big to show.
// kept: a page kept to read offline (Offline), whose pictures come from its
// own address alone, and nothing else (no media) loads.
QString page(const QVariantMap &article, const QVariantMap &look, bool kept = false);

// The article's HTML without what has no place in it: scripts, frames,
// plug-ins, forms' targets, and <meta>, <base> and <link> elements (a
// <meta http-equiv="refresh"> would take the reader elsewhere).
QString clean(QString html);

} // namespace Reader
