#include "reader.h"

#include <QRegularExpression>
#include <QUrl>

namespace {

QString str(const char *text) { return QString::fromUtf8(text); }

// A colour from look, or the fallback: only #rgb, #rrggbb or #aarrggbb go in the CSS.
QString colour(const QVariantMap &look, const char *key, const char *fallback)
{
    static const QRegularExpression ok(str("^#(?:[0-9a-fA-F]{3}|[0-9a-fA-F]{6}|[0-9a-fA-F]{8})$"));
    const QString c = look.value(QString::fromLatin1(key)).toString();
    if (!ok.match(c).hasMatch())
        return QString::fromLatin1(fallback);
    // Qt writes alpha first, CSS last.
    return c.size() == 9 ? QLatin1Char('#') + c.mid(3) + c.mid(1, 2) : c;
}

} // namespace

namespace Reader {

QString clean(QString html)
{
    static const QRegularExpression paired(
            str("<(script|iframe|frame|frameset|object|embed|applet|noscript|template|style)\\b[^>]*>.*?</\\1\\s*>"),
            QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression single(
            str("<(?:script|iframe|frame|frameset|object|embed|applet|noscript|template|style|meta|base|link)\\b[^>]*>"),
            QRegularExpression::CaseInsensitiveOption);
    html.remove(paired);
    html.remove(single);
    return html;
}

QString page(const QVariantMap &article, const QVariantMap &look, bool kept)
{
    const auto text = [&article](const char *key) {
        return article.value(QString::fromLatin1(key)).toString().simplified().toHtmlEscaped();
    };
    QString content = clean(article.value(str("content")).toString());
    const QUrl url(article.value(str("url")).toString());
    const bool web = url.scheme() == str("https") || url.scheme() == str("http");
    QString site = text("siteName");
    if (site.isEmpty() && web)
        site = url.host().toHtmlEscaped();

    QStringList meta;
    if (!text("byline").isEmpty())
        meta << text("byline");
    const int words = article.value(str("words")).toInt();
    if (words > 0) {
        const int minutes = qMax(1, qRound(words / 230.0));
        meta << (minutes == 1 ? str("1 min read") : QString::number(minutes) + str(" min read"));
    }

    static const QRegularExpression langOk(str("^[A-Za-z]{1,8}(?:-[A-Za-z0-9]{1,8})*$"));
    const QString lang = article.value(str("lang")).toString().trimmed();
    const QString dir = article.value(str("dir")).toString().trimmed().toLower();
    QString attributes;
    if (langOk.match(lang).hasMatch())
        attributes += str(" lang=\"%1\"").arg(lang);
    if (dir == str("ltr") || dir == str("rtl") || dir == str("auto"))
        attributes += str(" dir=\"%1\"").arg(dir);
    const bool serif = look.value(str("font")).toString() == str("serif");
    attributes += str(" data-font=\"%1\"").arg(serif ? str("serif") : str("sans"));

    const bool light = look.value(str("light")).toBool();
    const QString accent = colour(look, "accent", "#88C0D0");
    QString css = str(R"(
:root { color-scheme: @SCHEME@; }
html { background: @BG@; color: @TEXT@; }
body { margin: 0; font-size: 19px; line-height: 1.65; overflow-wrap: break-word; }
html[data-font="sans"] body { font-family: "Inter", "Noto Sans", "Cantarell", system-ui, sans-serif; }
html[data-font="serif"] body { font-family: "Noto Serif", "DejaVu Serif", "Liberation Serif", Georgia, serif; }
main { max-width: 38em; margin: 0 auto; padding: 64px 28px 96px; }
header .site { color: @SUBTEXT@; font-size: .8em; margin: 0 0 .5em; }
h1 { font-size: 1.9em; line-height: 1.2; margin: 0 0 .45em; }
header .meta { color: @SUBTEXT@; font-size: .85em; margin: 0; }
header { margin-bottom: 2em; padding-bottom: 1.4em; border-bottom: 1px solid @BORDER@; }
article h1, article h2, article h3, article h4 { line-height: 1.3; }
a { color: @ACCENT@; }
::selection { background: color-mix(in srgb, @ACCENT@ 38%, transparent); }
img, video, svg, picture, figure { max-width: 100%; height: auto; }
figure { margin: 1.4em 0; }
figcaption { color: @SUBTEXT@; font-size: .85em; text-align: center; margin-top: .4em; }
pre, code, kbd, samp { font-family: "JetBrainsMono Nerd Font", "JetBrains Mono", monospace; font-size: .85em; }
code { background: @SURFACE@; border-radius: 5px; padding: .1em .3em; }
pre { background: @SURFACE@; border-radius: 8px; padding: 12px 14px; overflow-x: auto; line-height: 1.45; }
pre code { background: none; padding: 0; }
blockquote { margin: 1.2em 0; padding: 0 0 0 1em; border-left: 3px solid @ACCENT@; color: @SUBTEXT@; }
table { border-collapse: collapse; display: block; max-width: 100%; overflow-x: auto; }
th, td { border: 1px solid @BORDER@; padding: 6px 10px; }
hr { border: none; border-top: 1px solid @BORDER@; }
footer { margin-top: 3em; padding-top: 1.4em; border-top: 1px solid @BORDER@; font-size: .85em; color: @SUBTEXT@; }
)");
    css.replace(str("@SCHEME@"), light ? str("light") : str("dark"));
    css.replace(str("@BG@"), colour(look, "bg", light ? "#ECEFF4" : "#0F1117"));
    css.replace(str("@SURFACE@"), colour(look, "surface", light ? "#E5E9F0" : "#171A21"));
    css.replace(str("@TEXT@"), colour(look, "text", light ? "#2E3440" : "#ECEFF4"));
    css.replace(str("@SUBTEXT@"), colour(look, "subtext", light ? "#4C566A" : "#8A93A6"));
    css.replace(str("@BORDER@"), colour(look, "border", light ? "#D8DEE9" : "#262B36"));
    css.replace(str("@ACCENT@"), accent);

    // Nothing runs in the page and nothing but pictures and media loads:
    // the view has JavaScript off too, and takes no navigation but clicks.
    const QString policy = kept ? str("default-src 'none'; img-src 'self' data:; media-src 'none'; style-src 'unsafe-inline'; "
                                      "font-src data:; frame-src 'none'; form-action 'none'; base-uri 'none'")
                                : str("default-src 'none'; img-src * data: blob:; media-src *; style-src 'unsafe-inline'; "
                                      "font-src data:; frame-src 'none'; form-action 'none'; base-uri 'none'");
    const auto build = [&](const QString &body) {
        QString out = str("<!DOCTYPE html>\n<html%1>\n<head>\n<meta charset=\"utf-8\">\n"
                          "<meta http-equiv=\"Content-Security-Policy\" content=\"%2\">\n"
                          "<meta name=\"viewport\" content=\"width=device-width\">\n<title>%3</title>\n<style>%4</style>\n</head>\n"
                          "<body>\n<main>\n<header>\n")
                .arg(attributes, policy, text("title"), css);
        if (!site.isEmpty())
            out += str("<p class=\"site\">%1</p>\n").arg(site);
        out += str("<h1>%1</h1>\n").arg(text("title"));
        if (!meta.isEmpty())
            out += str("<p class=\"meta\">%1</p>\n").arg(meta.join(str(" · ")));
        out += str("</header>\n<article>\n") + body + str("\n</article>\n");
        if (web)
            out += str("<footer><a href=\"%1\">Original page</a></footer>\n").arg(url.toString(QUrl::FullyEncoded).toHtmlEscaped());
        out += str("</main>\n</body>\n</html>\n");
        return out;
    };
    QString out = build(content);
    if (out.toUtf8().size() > maxPageBytes) {
        // Pictures inside the page itself are the usual reason: they go.
        static const QRegularExpression inlined(str("\\s(?:src|srcset)\\s*=\\s*(?:\"data:[^\"]*\"|'data:[^']*')"),
                                                QRegularExpression::CaseInsensitiveOption);
        content.remove(inlined);
        out = build(content);
    }
    return out.toUtf8().size() > maxPageBytes ? QString() : out;
}

} // namespace Reader
