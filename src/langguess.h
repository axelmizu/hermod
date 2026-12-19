// Which language a text is in, from its letters and its commonest words.
// Only among the languages Hermod can translate (src/translator.h), and only
// on this computer. Made for a page's worth of text; "" when it's unsure.
#pragma once

#include <QString>

// A code as the translator's: "de", "zh-Hans", "zh-Hant", ...
QString guessLanguage(const QString &text);
// What a page calls its language ("pt-BR", "zh-TW", "no") as one of those
// codes; the plain language if it isn't one ("eo").
QString plainLanguage(const QString &tag);
