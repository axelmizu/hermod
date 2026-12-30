#include "siteagent.h"

#include <QSysInfo>
#include <QRegularExpression>
#include <QUrl>
#include <QUrlQuery>

namespace SiteAgent {

// Firefox's newest version when this Hermod was made (Firefox 162 came out
// on 8 December 2026): move it on with Hermod's releases now and then.
static const char firefoxVersion[] = "162.0";

QByteArray firefox()
{
    const QString cpu = QSysInfo::currentCpuArchitecture();
    const QByteArray arch = cpu == QLatin1String("arm64") ? QByteArrayLiteral("aarch64")
        : cpu == QLatin1String("i386")                    ? QByteArrayLiteral("i686")
                                                          : QByteArrayLiteral("x86_64");
    return QByteArrayLiteral("Mozilla/5.0 (X11; Linux ") + arch + QByteArrayLiteral("; rv:") + firefoxVersion
        + QByteArrayLiteral(") Gecko/20100101 Firefox/") + firefoxVersion;
}

QString script()
{
    // A getter with the property's own name, as the browser's are.
    return QStringLiteral("(function () {\n"
                          "  if (location.protocol !== 'https:' || location.hostname !== 'accounts.google.com') return;\n"
                          "  const ua = %1;\n"
                          "  const define = (name, value) => {\n"
                          "    const get = Object.getOwnPropertyDescriptor({ get [name]() { return value; } }, name).get;\n"
                          "    Object.defineProperty(Navigator.prototype, name, { get, configurable: true, enumerable: true });\n"
                          "  };\n"
                          "  define('userAgent', ua);\n"
                          "  define('appVersion', '5.0 (X11)');\n"
                          "})();\n")
        .arg(QLatin1Char('"') + QString::fromLatin1(firefox()) + QLatin1Char('"'));
}

QByteArray forUrl(const QUrl &url)
{
    const QString scheme = url.scheme();
    if (scheme != QLatin1String("https") && scheme != QLatin1String("http"))
        return QByteArray();
    if (url.host() == QLatin1String("accounts.google.com"))
        return firefox();
    return QByteArray();
}

bool refused(const QUrl &url)
{
    static const QRegularExpression page(QStringLiteral("^/(v[0-9]+/)?signin/rejected/?$"));
    return url.scheme() == QLatin1String("https") && url.host() == QLatin1String("accounts.google.com")
        && page.match(url.path()).hasMatch();
}

QUrl startAgainAt(const QUrl &refusedPage, const QUrl &cameFrom)
{
    const auto usable = [](const QUrl &u) {
        return u.isValid() && (u.scheme() == QLatin1String("https") || u.scheme() == QLatin1String("http"))
            && !u.host().isEmpty() && u.host() != QLatin1String("accounts.google.com") && u.userInfo().isEmpty();
    };
    if (usable(cameFrom))
        return cameFrom;
    // "continue" is only believed for Google's own sites.
    const QUrl next(QUrlQuery(refusedPage).queryItemValue(QStringLiteral("continue"), QUrl::FullyDecoded));
    static const QRegularExpression google(QStringLiteral("(^|\\.)(google|youtube)\\.com$"));
    if (usable(next) && next.scheme() == QLatin1String("https") && google.match(next.host()).hasMatch())
        return next;
    return QUrl(QStringLiteral("https://accounts.google.com/"));
}

}
