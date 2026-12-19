#include "siteapps.h"

#include "desktopapps.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QImageReader>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>

#include <algorithm>

namespace {

QString str(const char *text) { return QString::fromUtf8(text); }

QString iconFolder() { return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + str("/site-apps"); }

bool sameOrigin(const QUrl &a, const QUrl &b)
{
    const auto port = [](const QUrl &u) { return u.port(u.scheme() == QLatin1String("https") ? 443 : 80); };
    return a.scheme() == b.scheme() && a.host() == b.host() && port(a) == port(b);
}

// The largest of "48x48 192x192"; 0 if it doesn't say.
int largest(const QString &sizes)
{
    int out = 0;
    for (const QString &size : sizes.toLower().split(QLatin1Char(' '), Qt::SkipEmptyParts))
        out = std::max(out, size.section(QLatin1Char('x'), 0, 0).toInt());
    return out;
}

QVariantMap toMap(const SiteApp &app)
{
    return { { str("id"), app.id }, { str("name"), app.name }, { str("url"), app.url }, { str("icon"), app.icon } };
}

} // namespace

struct SiteApps::Search : QObject
{
    using QObject::QObject;
    QUrl page;
    QUrl start;
    QString name;
    QList<Candidate> icons;
    QImage best;
};

SiteApps::SiteApps(const QString &profile, QObject *parent)
    : QObject(parent)
    , m_profile(profile)
{
}

QVariantList SiteApps::list() const
{
    QVariantList out;
    for (const SiteApp &app : DesktopApps::list())
        if (app.profile == m_profile)
            out.append(toMap(app));
    return out;
}

QVariantMap SiteApps::app(const QString &id) const
{
    const SiteApp app = DesktopApps::find(id);
    return app.id.isEmpty() || app.profile != m_profile ? QVariantMap() : toMap(app);
}

bool SiteApps::mayFetch(const QUrl &page, const QUrl &url)
{
    if (url.scheme() == str("data"))
        return true;
    return !url.host().isEmpty() && (url.scheme() == str("https") || sameOrigin(page, url));
}

QUrl SiteApps::startAddress(const QJsonObject &manifest, const QUrl &manifestUrl, const QUrl &page)
{
    QUrl start = page;
    const QString wanted = manifest.value(str("start_url")).toString();
    if (!wanted.isEmpty()) {
        const QUrl u = manifestUrl.resolved(QUrl(wanted));
        if (u.isValid() && sameOrigin(u, page))
            start = u;
    }
    start.setUserInfo(QString());
    return start;
}

QList<SiteApps::Candidate> SiteApps::candidates(const QJsonObject &manifest, const QUrl &manifestUrl, const QJsonArray &links, const QUrl &page)
{
    QList<Candidate> out;
    const auto add = [&out, &page](const QUrl &url, int size) {
        const bool known = std::any_of(out.cbegin(), out.cend(), [&url](const Candidate &c) { return c.url == url; });
        if (!known && mayFetch(page, url) && !url.path().endsWith(str(".svg"), Qt::CaseInsensitive))
            out.append({ url, size });
    };
    for (const QJsonValue &v : manifest.value(str("icons")).toArray()) {
        const QJsonObject icon = v.toObject();
        // Maskable and one-colour icons are drawn for other uses.
        const QStringList purposes = icon.value(str("purpose")).toString().toLower().split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if ((purposes.isEmpty() || purposes.contains(str("any"))) && !icon.value(str("type")).toString().contains(str("svg")))
            add(manifestUrl.resolved(QUrl(icon.value(str("src")).toString())), largest(icon.value(str("sizes")).toString()));
    }
    for (const QJsonValue &v : links) {
        const QJsonObject icon = v.toObject();
        const int size = largest(icon.value(str("sizes")).toString());
        add(page.resolved(QUrl(icon.value(str("src")).toString())), size > 0 ? size : icon.value(str("apple")).toBool() ? 180 : 32);
    }
    add(page.resolved(QUrl(str("/favicon.ico"))), 16);
    // 256 is what's kept: the smallest that's at least that, or else the largest.
    const auto worth = [](int size) { return size >= 256 ? 1000000 - size : size; };
    std::stable_sort(out.begin(), out.end(), [&worth](const Candidate &a, const Candidate &b) { return worth(a.size) > worth(b.size); });
    return out.mid(0, 8);
}

QImage SiteApps::decode(const QByteArray &data)
{
    // By what's in it, not by what it's said to be, and only the formats the
    // web uses: Qt may have plugins for dozens of others.
    const QByteArray format = data.startsWith("\x89PNG\r\n\x1a\n")                     ? "png"
            : data.startsWith("\xff\xd8\xff")                                          ? "jpeg"
            : data.startsWith("RIFF") && data.mid(8, 4) == "WEBP"                      ? "webp"
            : data.startsWith(QByteArray("\0\0\1\0", 4))                               ? "ico"
                                                                                       : "";
    if (format.isEmpty())
        return {};
    QByteArray bytes = data;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, format);
    reader.setAutoDetectImageFormat(false);
    const auto sane = [](const QSize &size) { return size.isEmpty() || (size.width() <= 4096 && size.height() <= 4096); };
    QImage best;
    for (int i = 0, count = format == "ico" ? std::clamp(reader.imageCount(), 1, 32) : 1; i < count; ++i) {
        if (i > 0 && !reader.jumpToImage(i))
            break;
        if (!sane(reader.size()))
            continue;
        const QImage image = reader.read();
        if (!image.isNull() && sane(image.size()) && image.width() > best.width())
            best = image;
    }
    return best;
}

void SiteApps::fetch(Search *search, const QUrl &url, qint64 limit, const std::function<void(const QByteArray &)> &done)
{
    if (!mayFetch(search->page, url)) {
        QTimer::singleShot(0, search, [done] { done({}); });
        return;
    }
    QNetworkRequest request(url);
    request.setTransferTimeout(8000);
    request.setMaximumRedirectsAllowed(5);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         search->page.scheme() == str("https") ? QNetworkRequest::NoLessSafeRedirectPolicy
                                                               : QNetworkRequest::SameOriginRedirectPolicy);
    // Nothing that says who's asking.
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute, QNetworkRequest::Manual);
    request.setHeader(QNetworkRequest::UserAgentHeader, str("Mozilla/5.0"));
    QNetworkReply *reply = m_network.get(request);
    // A new search deletes this one, and its downloads with it: by then
    // nothing they say reaches it any more.
    reply->setParent(search);
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply, limit](qint64 received, qint64 total) {
        if (received > limit || total > limit)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, search, [reply, done] {
        const QByteArray data = reply->error() == QNetworkReply::NoError ? reply->readAll() : QByteArray();
        reply->deleteLater();
        done(data);
    });
}

void SiteApps::look(const QString &page, const QString &title, const QString &found)
{
    delete m_search;
    auto *search = new Search(this);
    m_search = search;
    search->page = QUrl(page);
    const QJsonObject says = QJsonDocument::fromJson(found.toUtf8()).object();
    const QUrl manifestUrl(says.value(str("manifest")).toString());
    const auto go = [this, search, says, manifestUrl, title](const QByteArray &data) {
        const QJsonObject manifest = QJsonDocument::fromJson(data).object();
        search->start = startAddress(manifest, manifestUrl, search->page);
        // The short name where the full one wouldn't fit under an icon.
        const QString full = DesktopApps::plainName(manifest.value(str("name")).toString(), 60);
        const QString brief = DesktopApps::plainName(manifest.value(str("short_name")).toString(), 60);
        const QStringList names { full.size() <= 24 ? full : QString(), brief, full,
                                  DesktopApps::plainName(says.value(str("name")).toString(), 60),
                                  DesktopApps::plainName(title, 60), search->page.host() };
        for (const QString &name : names)
            if (search->name.isEmpty())
                search->name = name;
        search->icons = candidates(manifest, manifestUrl, says.value(str("icons")).toArray(), search->page);
        tryIcons(search, 0);
    };
    if (manifestUrl.isEmpty())
        go({});
    else
        fetch(search, manifestUrl, 512 * 1024, go);
}

void SiteApps::tryIcons(Search *search, qsizetype i)
{
    if (i >= search->icons.size()) {
        finish(search);
        return;
    }
    fetch(search, search->icons.at(i).url, 4 * 1024 * 1024, [this, search, i](const QByteArray &data) {
        const QImage image = decode(data);
        if (image.width() > search->best.width())
            search->best = image;
        if (search->best.width() >= 128)
            finish(search);
        else
            tryIcons(search, i + 1);
    });
}

void SiteApps::finish(Search *search)
{
    QString icon;
    const int size = std::max(search->best.width(), search->best.height());
    if (size > 0) {
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        (size > 256 ? search->best.scaled(256, 256, Qt::KeepAspectRatio, Qt::SmoothTransformation) : search->best).save(&buffer, "PNG");
        icon = str("data:image/png;base64,") + QString::fromLatin1(png.toBase64());
    }
    const QVariantMap details { { str("page"), search->page.toString() }, { str("name"), search->name },
                                { str("url"), QString::fromLatin1(search->start.toEncoded()) },
                                { str("icon"), icon }, { str("size"), size } };
    m_search = nullptr;
    search->deleteLater();
    emit looked(details);
}

QVariantMap SiteApps::install(const QString &name, const QString &url, const QVariant &icon)
{
    const QImage image = icon.value<QImage>();
    SiteApp app { DesktopApps::makeId(name, url, m_profile), name, url, m_profile, {} };
    app.icon = iconFolder() + QLatin1Char('/') + app.id + str(".png");
    QDir().mkpath(iconFolder());
    QSaveFile f(app.icon);
    if (image.isNull() || !f.open(QIODevice::WriteOnly) || !image.save(&f, "PNG") || !f.commit())
        return { { str("error"), str("The app's icon couldn't be saved.") } };
    const QString error = DesktopApps::write(app);
    if (!error.isEmpty())
        return { { str("error"), error } };
    emit changed();
    return { { str("id"), app.id } };
}

bool SiteApps::remove(const QString &id)
{
    if (app(id).isEmpty() || !DesktopApps::remove(id))
        return false;
    QFile::remove(iconFolder() + QLatin1Char('/') + id + str(".png"));
    emit changed();
    return true;
}

void SiteApps::nameWindows(const QString &id) const
{
    QGuiApplication::setDesktopFileName(id.isEmpty() ? str("org.valkyrieos.Browser") : DesktopApps::appId(id));
}
