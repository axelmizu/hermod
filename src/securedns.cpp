#include "securedns.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QUrl>
#include <QtWebEngineCore/qwebengineglobalsettings.h>

namespace {

struct Provider { const char *id, *name, *about, *address; };

// Each was tried from a home connection before it went on this list.
const Provider kProviders[] = {
    { "quad9", "Quad9", "A foundation in Switzerland. Doesn't answer for known malware sites.", "https://dns.quad9.net/dns-query" },
    { "dns4eu", "DNS4EU", "Set up by the European Union. Blocks nothing.", "https://unfiltered.joindns4.eu/dns-query" },
    { "cloudflare", "Cloudflare", "A large company in the USA, often the quickest. Blocks nothing.", "https://cloudflare-dns.com/dns-query" },
    { "adguard", "AdGuard", "A company in Cyprus. Doesn't answer for many ad and tracker sites.", "https://dns.adguard-dns.com/dns-query" },
};

// Chromium (DnsOverHttpsProbeRunner) only uses a server it may fall back from
// after the server has given an address for this name.
const char kTried[] = "www.gstatic.com";

// As it's typed in: https:// may be left out.
QUrl typed(const QString &custom)
{
    QString text = custom.trimmed();
    if (!text.isEmpty() && !text.contains(QLatin1String("://")))
        text.prepend(QLatin1String("https://"));
    text.remove(QLatin1String("{?dns}"));   // how some providers write it
    return QUrl(text, QUrl::StrictMode);
}

} // namespace

QVariantList SecureDns::providers()
{
    QVariantList out;
    for (const Provider &p : kProviders)
        out += QVariantMap { { QStringLiteral("id"), QString::fromLatin1(p.id) }, { QStringLiteral("name"), QString::fromLatin1(p.name) },
                             { QStringLiteral("about"), QString::fromLatin1(p.about) } };
    return out;
}

QString SecureDns::address(const QString &provider, const QString &custom)
{
    for (const Provider &p : kProviders)
        if (provider == QLatin1String(p.id))
            return QString::fromLatin1(p.address);
    return provider == QLatin1String("custom") && problem(custom).isEmpty() ? typed(custom).toString(QUrl::FullyEncoded) : QString();
}

QString SecureDns::problem(const QString &custom)
{
    const QUrl url = typed(custom);
    if (custom.trimmed().isEmpty())
        return QStringLiteral("Type your provider's address, like https://dns.example.org/dns-query");
    if (!url.isValid() || url.host().isEmpty() || custom.trimmed().contains(QLatin1Char(' ')))
        return QStringLiteral("That isn't an address.");
    if (url.scheme() != QLatin1String("https"))
        return QStringLiteral("The address has to start with https://");
    if (!url.userInfo().isEmpty() || url.hasFragment() || url.toString().contains(QLatin1Char('{')))
        return QStringLiteral("Only an address, without a password or other marks.");
    if (url.path().length() < 2)
        return QStringLiteral("The address needs the part after the name too, often /dns-query");
    return QString();
}

bool SecureDns::use(const QString &provider, const QString &custom, bool strict)
{
    using namespace QWebEngineGlobalSettings;
    DnsMode mode;
    const QString where = address(provider, custom);
    if (!where.isEmpty()) {
        mode.secureMode = strict ? SecureDnsMode::SecureOnly : SecureDnsMode::SecureWithFallback;
        // Asked with GET: some providers only take that.
        mode.serverTemplates = { where + (where.contains(QLatin1Char('?')) ? QStringLiteral("{&dns}") : QStringLiteral("{?dns}")) };
    }
    return setDnsMode(mode);
}

QByteArray SecureDns::question(const QByteArray &name)
{
    QByteArray out("\0\0\1\0\0\1\0\0\0\0\0\0", 12);   // no number, as it's meant for caches; one question
    for (const QByteArray &part : name.split('.'))
        out += char(part.size()) + part;
    out += QByteArray("\0\0\1\0\1", 5);   // an IPv4 address, on the internet
    return out;
}

QString SecureDns::judge(const QByteArray &answer)
{
    const auto byte = [&](int i) { return uchar(answer.at(i)); };
    if (answer.size() < 12 || !(byte(2) & 0x80))
        return QStringLiteral("silent");
    const bool found = (byte(3) & 0x0f) == 0 && (byte(6) << 8 | byte(7)) > 0;
    // Blockers often give 0.0.0.0, which the engine doesn't mind.
    return found ? QStringLiteral("works") : QStringLiteral("unusable");
}

void SecureDns::check(const QString &provider, const QString &custom)
{
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
        m_reply->deleteLater();
        m_reply = nullptr;
    }
    const QString where = address(provider, custom);
    if (where.isEmpty()) {
        setState(QString());
        return;
    }
    if (!m_network) {
        m_network = new QNetworkAccessManager(this);
        m_network->setRedirectPolicy(QNetworkRequest::ManualRedirectPolicy);
    }
    const QByteArray asked = question(kTried).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    QNetworkRequest request(QUrl(where + (where.contains(QLatin1Char('?')) ? QLatin1Char('&') : QLatin1Char('?')) + QStringLiteral("dns=") + QString::fromLatin1(asked)));
    request.setRawHeader("Accept", "application/dns-message");
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Mozilla/5.0"));
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    request.setTransferTimeout(5000);
    setState(QStringLiteral("checking"));
    m_reply = m_network->get(request);
    connect(m_reply, &QNetworkReply::finished, this, [this] {
        QNetworkReply *reply = m_reply;
        m_reply = nullptr;
        reply->deleteLater();
        const bool right = reply->error() == QNetworkReply::NoError
            && reply->header(QNetworkRequest::ContentTypeHeader).toString().startsWith(QLatin1String("application/dns-message"));
        setState(right ? judge(reply->read(4096)) : QStringLiteral("silent"));
    });
}

void SecureDns::setState(const QString &state)
{
    if (state == m_state)
        return;
    m_state = state;
    emit stateChanged();
}
