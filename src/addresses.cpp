#include "addresses.h"
#include "https.h"

#include <QDir>
#include <QHostAddress>
#include <QRegularExpression>
#include <QUrl>

#include <algorithm>

#include <libpsl.h>

namespace {

// Letters of other alphabets that look like Latin ones. A name made only of
// these is shown in its xn-- form (as Chromium does), unless what it ends in
// is of that alphabet too.
const QString kCyrillicLikeLatin = QStringLiteral("асԁеһіјӏорԗԛѕԝхуъьҽпгѵѡвкмнт");
const QString kGreekLikeLatin = QStringLiteral("αικνρυωηοτεχγβ");

bool oneAlphabet(const QString &label)
{
    bool latin = false, east = false, kana = false, hangul = false, bopomofo = false;
    QChar::Script other = QChar::Script_Common;
    for (const char32_t c : label.toUcs4()) {
        if (c == U'-' || (c >= U'0' && c <= U'9'))
            continue;
        if (c < 0x80) {
            latin = true;
            continue;
        }
        const QChar::Category category = QChar::category(c);
        const bool mark = category == QChar::Mark_NonSpacing || category == QChar::Mark_SpacingCombining;
        if (!QChar::isLetter(c) && !mark)
            return false;
        const QChar::Script script = QChar::script(c);
        switch (script) {
        case QChar::Script_Latin:
            // The accented letters of European languages; not ı and ĸ, nor
            // the phonetic letters further on, which pass for plain ones.
            if (c > 0x17f || c == 0x131 || c == 0x138)
                return false;
            latin = true;
            break;
        case QChar::Script_Han: east = true; break;
        case QChar::Script_Hiragana:
        case QChar::Script_Katakana: kana = true; break;
        case QChar::Script_Hangul: hangul = true; break;
        case QChar::Script_Bopomofo: bopomofo = true; break;
        case QChar::Script_Inherited:
        case QChar::Script_Common:
            // A mark on a letter that has it as one character already, or
            // the long vowel sign of Japanese.
            if (c != 0x30fc)
                return false;
            break;
        case QChar::Script_Cyrillic: case QChar::Script_Greek: case QChar::Script_Armenian: case QChar::Script_Hebrew:
        case QChar::Script_Arabic: case QChar::Script_Devanagari: case QChar::Script_Bengali: case QChar::Script_Gurmukhi:
        case QChar::Script_Gujarati: case QChar::Script_Oriya: case QChar::Script_Tamil: case QChar::Script_Telugu:
        case QChar::Script_Kannada: case QChar::Script_Malayalam: case QChar::Script_Sinhala: case QChar::Script_Thai:
        case QChar::Script_Lao: case QChar::Script_Tibetan: case QChar::Script_Myanmar: case QChar::Script_Georgian:
        case QChar::Script_Ethiopic: case QChar::Script_Khmer:
            if (other != QChar::Script_Common && other != script)
                return false;
            other = script;
            break;
        default:
            return false;
        }
    }
    const bool asian = east || kana || hangul || bopomofo;
    if (other != QChar::Script_Common)
        return !latin && !asian;
    // Japanese, Korean and Chinese names have Latin letters among theirs.
    return int(kana) + int(hangul) + int(bopomofo) <= 1;
}

bool looksLatin(const QString &label)
{
    bool any = false;
    for (const QChar c : label) {
        if (c == QLatin1Char('-') || (c >= QLatin1Char('0') && c <= QLatin1Char('9')))
            continue;
        if (!kCyrillicLikeLatin.contains(c) && !kGreekLikeLatin.contains(c))
            return false;
        any = true;
    }
    return any;
}

// Characters that can't be seen, or that turn the text around, as %XX.
QString withoutTricks(const QString &text)
{
    QString out;
    for (const QChar c : text) {
        const QChar::Category k = c.category();
        const bool hidden = k == QChar::Other_Control || k == QChar::Other_Format || k == QChar::Separator_Line || k == QChar::Separator_Paragraph
            || (k == QChar::Separator_Space && c != QLatin1Char(' '));
        // Zero-width joiners are part of some scripts' spelling.
        if (hidden && c != QChar(0x200c) && c != QChar(0x200d))
            out += QString::fromLatin1(QUrl::toPercentEncoding(QString(c)));
        else
            out += c;
    }
    return out;
}

bool isWeb(const QUrl &u) { return u.scheme() == QLatin1String("https") || u.scheme() == QLatin1String("http"); }

// //host:port/path of a web address, its parts as they're safe to show.
QString place(const QUrl &u)
{
    QString host = Addresses::safeHost(u.host());
    if (host.contains(QLatin1Char(':')))
        host = QLatin1Char('[') + host + QLatin1Char(']');
    QUrl rest(u);
    rest.setUserInfo(QString());
    return host + (u.port() >= 0 ? QLatin1Char(':') + QString::number(u.port()) : QString())
        + withoutTricks(rest.toString(QUrl::RemoveScheme | QUrl::RemoveAuthority));
}

// Does a name end in something names on the internet end in?
bool knownEnding(const QString &host)
{
    const QByteArray ascii = QUrl::toAce(host);
    const QByteArray last = ascii.mid(ascii.lastIndexOf('.') + 1);
    return !last.isEmpty() && psl_is_public_suffix2(psl_builtin(), last.constData(), PSL_TYPE_ANY | PSL_TYPE_NO_STAR_RULE);
}

} // namespace

QString Addresses::safeHost(const QString &host)
{
    const QString readable = QUrl::fromAce(QUrl::toAce(host, QUrl::IgnoreIDNWhitelist), QUrl::IgnoreIDNWhitelist);
    if (readable.isEmpty())
        return withoutTricks(host);
    QStringList labels = readable.split(QLatin1Char('.'));
    const auto plain = [](const QString &label) {
        return std::all_of(label.begin(), label.end(), [](QChar c) { return c.unicode() < 0x80; });
    };
    const bool foreignEnding = !plain(labels.last()) && oneAlphabet(labels.last());
    for (QString &label : labels)
        if (!plain(label) && (!oneAlphabet(label) || (looksLatin(label) && !foreignEnding)))
            label = QString::fromLatin1(QUrl::toAce(label, QUrl::IgnoreIDNWhitelist));
    return labels.join(QLatin1Char('.'));
}

QString Addresses::shown(const QString &url)
{
    const QUrl u(url);
    if (!u.isValid() || url.isEmpty())
        return QString();
    if (u.isLocalFile())
        return withoutTricks(u.toLocalFile());
    if (!isWeb(u))
        return withoutTricks(u.toDisplayString());
    QString s = place(u);
    // The slash at the end says nothing.
    if (s.endsWith(QLatin1Char('/')) && !u.hasQuery() && !u.hasFragment())
        s.chop(1);
    return s;
}

QString Addresses::editable(const QString &url)
{
    const QUrl u(url);
    if (!u.isValid() || !isWeb(u) || u.host().isEmpty())
        return withoutTricks(url);
    return u.scheme() + QStringLiteral("://") + place(u);
}

QString Addresses::siteName(const QString &url)
{
    const QUrl u(url);
    // SiteData::siteOf gives a bare name.
    QString h = safeHost(u.scheme().isEmpty() ? url : u.host());
    if (h.startsWith(QLatin1String("www.")))
        h.remove(0, 4);
    return h.isEmpty() ? withoutTricks(u.toDisplayString()) : h;
}

QString Addresses::typed(const QString &text)
{
    const QString t = text.trimmed();
    // A full URL ("file: not found" is words). javascript: is left out on
    // purpose: pasted into the address bar it runs code in the open page, a
    // common trick of scammers.
    static const QRegularExpression scheme(QStringLiteral("^(https?|file|ftp|about|view-source|data):(?!\\s)"),
                                           QRegularExpression::CaseInsensitiveOption);
    if (scheme.match(t).hasMatch())
        return QUrl::fromUserInput(t).toString(QUrl::FullyEncoded);

    if (t.startsWith(QLatin1Char('/')) || t.startsWith(QLatin1String("~/"))) {
        const QString path = t.startsWith(QLatin1Char('~')) ? QDir::homePath() + t.mid(1) : t;
        return QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded);
    }

    static const QRegularExpression hostLike(
            QStringLiteral("^(localhost|[0-9]{1,3}(\\.[0-9]{1,3}){3}|\\[[0-9a-fA-F:]+\\]|"
                           "([\\p{L}\\p{M}\\p{N}_-]+\\.)+\\p{L}[\\p{L}\\p{M}\\p{N}-]+)(?::([0-9]{1,5}))?([/?#]\\S*)?$"),
            QRegularExpression::UseUnicodePropertiesOption | QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch m = hostLike.match(t);
    if (!m.hasMatch())
        return QString();
    const QString host = m.captured(1);
    const int port = m.captured(4).toInt();
    const bool number = host.at(0) == QLatin1Char('[') || !m.captured(2).isEmpty();
    if (number && QHostAddress(host.startsWith(QLatin1Char('[')) ? host.mid(1, host.size() - 2) : host).isNull())
        return QString();
    // .test is for people making websites; no name on the internet ends in it.
    const bool local = number || Https::isLocalHost(host) || host.endsWith(QLatin1String(".test"), Qt::CaseInsensitive);
    const bool own = local || !knownEnding(host);
    // "node.js" is something to look up; with a port, it's an address.
    if (own && !local && port == 0)
        return QString();
    // Things at home (nas.lan, 192.168.1.1) rarely have a certificate, but
    // some ports are only ever used with one.
    const bool secure = !own || port == 443 || port == 8443 || port == 9443 || port == 8006;
    return QUrl::fromUserInput((secure ? QStringLiteral("https://") : QStringLiteral("http://")) + t).toString(QUrl::FullyEncoded);
}
