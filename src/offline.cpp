#include "offline.h"

#include "reader.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QUrl>
#include <QWebEngineUrlRequestJob>
#include <QWebEngineUrlScheme>
#include <QtWebEngineQuick/QQuickWebEngineProfile>

#include <algorithm>

namespace {

QString str(const char *text) { return QString::fromUtf8(text); }

const QRegularExpression &idPattern()
{
    static const QRegularExpression id(str("^[0-9a-f]{32}$"));
    return id;
}

// The attributes of a tag: name (lower case), its value as written, and decoded.
struct Attribute {
    QString name;
    QString raw;     // the whole attribute, as in the tag
    QString value;   // with &amp; and the like decoded
};

QString decoded(QString value)
{
    static const QRegularExpression entity(str("&(#x[0-9a-fA-F]{1,6}|#[0-9]{1,7}|amp|lt|gt|quot|apos|#39);"));
    QString out;
    qsizetype last = 0;
    auto it = entity.globalMatch(value);
    while (it.hasNext()) {
        const auto m = it.next();
        out += value.mid(last, m.capturedStart() - last);
        const QString e = m.captured(1);
        if (e == str("amp"))
            out += QLatin1Char('&');
        else if (e == str("lt"))
            out += QLatin1Char('<');
        else if (e == str("gt"))
            out += QLatin1Char('>');
        else if (e == str("quot"))
            out += QLatin1Char('"');
        else if (e == str("apos") || e == str("#39"))
            out += QLatin1Char('\'');
        else {
            bool ok = false;
            const uint code = e.startsWith(str("#x")) ? e.mid(2).toUInt(&ok, 16) : e.mid(1).toUInt(&ok, 10);
            if (ok && code > 0 && code <= 0x10FFFF) {
                const char32_t c = code;
                out += QString::fromUcs4(&c, 1);
            }
        }
        last = m.capturedEnd();
    }
    out += value.mid(last);
    return out;
}

QList<Attribute> attributesOf(const QString &tag)
{
    static const QRegularExpression attribute(
            str("\\s([A-Za-z_:][-A-Za-z0-9_:.]*)(?:\\s*=\\s*(?:\"([^\"]*)\"|'([^']*)'|([^\\s\"'>=`]+)))?"));
    QList<Attribute> out;
    // Past the tag's name.
    const qsizetype start = tag.indexOf(QRegularExpression(str("[\\s/>]")), 1);
    auto it = attribute.globalMatch(tag, start < 0 ? tag.size() : start);
    while (it.hasNext()) {
        const auto m = it.next();
        const QString value = m.hasCaptured(2) ? m.captured(2) : m.hasCaptured(3) ? m.captured(3) : m.captured(4);
        out.append({ m.captured(1).toLower(), m.captured(0), decoded(value) });
    }
    return out;
}

QString valueOf(const QList<Attribute> &attributes, const char *name)
{
    for (const Attribute &a : attributes)
        if (a.name == QLatin1String(name))
            return a.value;
    return QString();
}

QString absolute(const QString &address, const QString &pageUrl)
{
    const QString a = address.trimmed();
    if (a.isEmpty())
        return QString();
    const QUrl url = QUrl(pageUrl).resolved(QUrl(a));
    if (url.scheme() != str("https") && url.scheme() != str("http"))
        return QString();
    return url.adjusted(QUrl::RemoveFragment).toString(QUrl::FullyEncoded);
}

// The picture a srcset offers that's closest to 1600 pixels wide (the
// largest up to it, or else the smallest beyond), or the one for 2x at most.
QString fromSrcset(const QString &srcset)
{
    QString best;
    double bestWidth = 0;
    QString bestBeyond;
    double beyondWidth = 0;
    // Candidates are split at commas followed by a space or ending a URL; a
    // URL may itself hold commas.
    static const QRegularExpression candidate(str("\\s*([^\\s,][^\\s]*?)(?:\\s+([0-9.]+)([wx]))?\\s*(?:,|$)"));
    auto it = candidate.globalMatch(srcset);
    while (it.hasNext()) {
        const auto m = it.next();
        if (m.captured(1).isEmpty())
            continue;
        double size = m.captured(2).toDouble();
        const QString unit = m.captured(3);
        // Densities as widths: 1x is a column of 800 pixels, 2x of 1600.
        if (unit.isEmpty())
            size = 800;
        else if (unit == str("x"))
            size *= 800;
        if (size <= 1600) {
            if (best.isEmpty() || size > bestWidth)
                best = m.captured(1), bestWidth = size;
        } else if (bestBeyond.isEmpty() || size < beyondWidth) {
            bestBeyond = m.captured(1), beyondWidth = size;
        }
    }
    return best.isEmpty() ? bestBeyond : best;
}

bool isImageTag(const QString &tag) { return tag.startsWith(str("<img"), Qt::CaseInsensitive); }

const QRegularExpression &imageTag()
{
    static const QRegularExpression tag(str("<img\\b[^>]*>"), QRegularExpression::CaseInsensitiveOption);
    return tag;
}

QJsonObject readJson(const QString &file)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

bool writeJson(const QString &file, const QJsonObject &object)
{
    QSaveFile f(file);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    const QByteArray data = QJsonDocument(object).toJson(QJsonDocument::Compact);
    return f.write(data) == data.size() && f.commit();
}

qint64 sizeOf(const QString &path)
{
    qint64 total = 0;
    QDir dir(path);
    for (const QFileInfo &f : dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
        if (f.isDir())
            total += sizeOf(f.filePath());
        else
            total += f.size();
    }
    return total;
}

} // namespace

// ---- the scheme

OfflineSchemeHandler::OfflineSchemeHandler(Offline *offline)
    : QWebEngineUrlSchemeHandler(offline)
    , m_offline(offline)
{
}

void OfflineSchemeHandler::requestStarted(QWebEngineUrlRequestJob *job)
{
    const QUrl url = job->requestUrl();
    const QString id = url.host();
    const QUrl from = job->initiator();
    if (job->requestMethod() != "GET" || !idPattern().match(id).hasMatch()) {
        job->fail(QWebEngineUrlRequestJob::RequestDenied);
        return;
    }
    // The page, while Hermod shows it (Offline::show), opened by Hermod
    // (pages of the web can't open a local scheme's addresses).
    if (url.path() == QLatin1String("/")) {
        const QByteArray html = m_offline->shown(id);
        if (html.isEmpty() || (from.isValid() && from.toString() != QLatin1String("null")
                                && (from.scheme() != QLatin1String(Offline::schemeName()) || from.host() != id))) {
            job->fail(QWebEngineUrlRequestJob::RequestDenied);
            return;
        }
        auto *buffer = new QBuffer(job);
        buffer->setData(html);
        buffer->open(QIODevice::ReadOnly);
        job->reply("text/html", buffer);
        return;
    }
    // Its pictures: only for the kept page itself, not a page of the web nor
    // another kept page.
    static const QRegularExpression path(str("^/p/([0-9]{1,3})$"));
    const auto m = path.match(url.path());
    if (!m.hasMatch() || from.scheme() != QLatin1String(Offline::schemeName()) || from.host() != id) {
        if (qEnvironmentVariableIsSet("HERMOD_DEBUG_CONSOLE"))
            qInfo("[offline] refused %s from %s", qPrintable(url.toString()), qPrintable(from.toString()));
        job->fail(QWebEngineUrlRequestJob::RequestDenied);
        return;
    }
    QString file;
    QByteArray type;
    if (!m_offline->picture(id, m.captured(1).toInt(), &file, &type)) {
        job->fail(QWebEngineUrlRequestJob::UrlNotFound);
        return;
    }
    auto *device = new QFile(file, job);
    if (!device->open(QIODevice::ReadOnly)) {
        job->fail(QWebEngineUrlRequestJob::UrlNotFound);
        return;
    }
    job->reply(type, device);
}

// ---- keeping

Offline::Offline(const QString &dir, QObject *parent)
    : QObject(parent)
    , m_dir(dir.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + str("/offline") : dir)
    , m_handler(new OfflineSchemeHandler(this))
{
    bool ok = false;
    const qint64 reserve = qEnvironmentVariable("HERMOD_OFFLINE_RESERVE").toLongLong(&ok);
    if (ok && reserve >= 0)
        m_reserve = reserve;
    QDir().mkpath(m_dir);
    load();
}

void Offline::registerScheme()
{
    QWebEngineUrlScheme scheme(schemeName());
    scheme.setSyntax(QWebEngineUrlScheme::Syntax::Host);
    scheme.setDefaultPort(QWebEngineUrlScheme::PortUnspecified);
    // Not a local scheme: those have no origin of their own (as file: has
    // none), and the pictures go only to their own page's origin. What a page
    // of the web asks for is refused (OfflineSchemeHandler::requestStarted),
    // and without CorsEnabled nor FetchApiAllowed it can't read anything.
    scheme.setFlags(QWebEngineUrlScheme::SecureScheme);
    QWebEngineUrlScheme::registerScheme(scheme);
}

void Offline::attach(QObject *object)
{
    auto *profile = qobject_cast<QQuickWebEngineProfile *>(object);
    if (profile && !profile->urlSchemeHandler(schemeName()))
        profile->installUrlSchemeHandler(schemeName(), m_handler);
}

QString Offline::idFor(const QString &url) const
{
    return QString::fromLatin1(QCryptographicHash::hash(url.toUtf8(), QCryptographicHash::Sha256).toHex().left(32));
}

QString Offline::keptAddress(const QString &url) const
{
    return QString::fromLatin1(schemeName()) + str("://") + idFor(url) + QLatin1Char('/');
}

QString Offline::pathOf(const QString &id) const { return m_dir + QLatin1Char('/') + id; }

void Offline::load()
{
    const QJsonObject index = readJson(m_dir + str("/index.json"));
    for (auto it = index.begin(); it != index.end(); ++it) {
        if (!idPattern().match(it.key()).hasMatch())
            continue;
        const QJsonObject o = it.value().toObject();
        Entry e;
        e.url = o.value(str("url")).toString();
        e.state = o.value(str("state")).toString();
        e.bytes = qint64(o.value(str("bytes")).toDouble());
        e.at = qint64(o.value(str("at")).toDouble());
        e.readAt = qint64(o.value(str("readAt")).toDouble());
        e.pictures = o.value(str("pictures")).toInt();
        if (e.url.isEmpty() || idFor(e.url) != it.key())
            continue;
        // Cut off while keeping (a crash, a quit).
        if (e.state == str("keeping"))
            e.state = str("failed");
        // A copy that isn't there any more.
        if (e.state == str("kept") && !QFileInfo::exists(pathOf(it.key()) + str("/article.json")))
            continue;
        m_index.insert(it.key(), e);
    }
    // Halves of copies, and folders the index doesn't know.
    QDir dir(m_dir);
    for (const QFileInfo &f : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
        const QString name = f.fileName();
        const bool known = m_index.contains(name) && m_index.value(name).state == str("kept");
        if (name.endsWith(str(".part")) || (idPattern().match(name).hasMatch() && !known))
            QDir(f.filePath()).removeRecursively();
    }
    save();
}

void Offline::save()
{
    QJsonObject index;
    for (auto it = m_index.cbegin(); it != m_index.cend(); ++it) {
        const Entry &e = it.value();
        index.insert(it.key(), QJsonObject { { str("url"), e.url }, { str("state"), e.state }, { str("bytes"), double(e.bytes) },
                                             { str("at"), double(e.at) }, { str("readAt"), double(e.readAt) },
                                             { str("pictures"), e.pictures } });
    }
    writeJson(m_dir + str("/index.json"), index);
}

void Offline::touch()
{
    ++m_version;
    emit changed();
}

QVariantMap Offline::status(const QString &url) const
{
    const auto it = m_index.constFind(idFor(url));
    if (it == m_index.cend())
        return { { str("state"), QString() } };
    return { { str("state"), it->state }, { str("bytes"), double(it->bytes) }, { str("at"), double(it->at) },
             { str("readAt"), double(it->readAt) }, { str("pictures"), it->pictures } };
}

qint64 Offline::usedBytes() const
{
    qint64 total = 0;
    for (const Entry &e : m_index)
        if (e.state == str("kept"))
            total += e.bytes;
    return total;
}

QString Offline::chosenPicture(const QString &tag, const QString &pageUrl)
{
    const QList<Attribute> attributes = attributesOf(tag);
    const QString srcset = valueOf(attributes, "srcset");
    QString chosen = srcset.isEmpty() ? QString() : fromSrcset(srcset);
    if (chosen.isEmpty())
        chosen = valueOf(attributes, "src");
    return absolute(chosen, pageUrl);
}

QStringList Offline::picturesIn(const QString &html, const QString &pageUrl) const
{
    QStringList out;
    auto it = imageTag().globalMatch(html);
    while (it.hasNext() && out.size() < maxPictures) {
        const QString address = chosenPicture(it.next().captured(0), pageUrl);
        if (!address.isEmpty() && !out.contains(address))
            out << address;
    }
    return out;
}

QString Offline::rewrite(const QString &html, const QString &pageUrl, const QStringList &pictures, const QSet<int> &kept)
{
    static const QRegularExpression source(str("<source\\b[^>]*>"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression tags(str("<(?:img|source)\\b[^>]*>"), QRegularExpression::CaseInsensitiveOption);
    static const QSet<QString> dropped { str("src"), str("srcset"), str("sizes"), str("data-src"), str("data-srcset"),
                                         str("loading"), str("decoding"), str("fetchpriority") };
    QString out;
    qsizetype last = 0;
    auto it = tags.globalMatch(html);
    while (it.hasNext()) {
        const auto m = it.next();
        out += html.mid(last, m.capturedStart() - last);
        last = m.capturedEnd();
        const QString tag = m.captured(0);
        if (!isImageTag(tag))
            continue; // a <source>: the <img> of its <picture> is enough
        const QList<Attribute> attributes = attributesOf(tag);
        const int index = pictures.indexOf(chosenPicture(tag, pageUrl));
        const QString src = valueOf(attributes, "src").trimmed();
        QString rebuilt = str("<img");
        for (const Attribute &a : attributes)
            if (!dropped.contains(a.name) && !a.name.startsWith(str("on")))
                rebuilt += a.raw;
        if (index >= 0 && kept.contains(index))
            rebuilt += str(" src=\"p/%1\"").arg(index);
        else if (src.startsWith(str("data:image/"), Qt::CaseInsensitive))
            rebuilt += str(" src=\"%1\"").arg(src.toHtmlEscaped());
        out += rebuilt + QLatin1Char('>');
    }
    out += html.mid(last);
    out.remove(source);
    return out;
}

void Offline::setState(const QString &id, const QString &url, const QString &state)
{
    Entry &e = m_index[id];
    e.url = url;
    e.state = state;
    if (state != str("kept")) {
        e.bytes = 0;
        e.pictures = 0;
    }
    e.at = QDateTime::currentMSecsSinceEpoch();
    save();
    touch();
}

void Offline::removeCopy(const QString &id)
{
    m_shown.remove(id);
    QDir(pathOf(id)).removeRecursively();
    QDir(pathOf(id) + str(".part")).removeRecursively();
}

// After writing failed: was it the disk being full?
QString Offline::diskOrFailed(qint64 needed) const
{
    const QStorageInfo disk(m_dir);
    return disk.isValid() && disk.bytesAvailable() < qMax(m_reserve, needed) ? str("disk") : str("failed");
}

bool Offline::roomFor(qint64 bytes) const
{
    const QStorageInfo disk(m_dir);
    return !disk.isValid() || disk.bytesAvailable() - bytes >= m_reserve;
}

bool Offline::begin(const QString &url, double limitBytes)
{
    const QString id = idFor(url);
    const QString part = pathOf(id) + str(".part");
    QDir(part).removeRecursively();
    m_keeping.remove(id);
    if (!roomFor(0)) {
        setState(id, url, str("disk"));
        return false;
    }
    if (limitBytes <= 0) {
        setState(id, url, str("limit"));
        return false;
    }
    if (!QDir().mkpath(part + str("/p"))) {
        setState(id, url, diskOrFailed(4096));
        return false;
    }
    m_keeping.insert(id, {});
    // A copy kept before stays what it is till this one is done.
    if (m_index.value(id).state != str("kept"))
        setState(id, url, str("keeping"));
    return true;
}

QString Offline::addPicture(const QString &url, int index, const QString &dataUrl, double limitBytes)
{
    const QString id = idFor(url);
    auto it = m_keeping.find(id);
    if (it == m_keeping.end() || index < 0 || index >= maxPictures)
        return str("skip");
    // data:<type>[;base64],<data>
    const qsizetype comma = dataUrl.indexOf(QLatin1Char(','));
    if (!dataUrl.startsWith(str("data:")) || comma < 0)
        return str("skip");
    const QString head = dataUrl.mid(5, comma - 5);
    QString type = head.section(QLatin1Char(';'), 0, 0).trimmed().toLower();
    static const QRegularExpression typeOk(str("^image/[a-z0-9.+-]{1,40}$"));
    if (!typeOk.match(type).hasMatch())
        return str("skip");
    const QByteArray data = head.contains(str(";base64")) ? QByteArray::fromBase64(dataUrl.mid(comma + 1).toLatin1())
                                                        : QByteArray::fromPercentEncoding(dataUrl.mid(comma + 1).toUtf8());
    if (data.isEmpty() || data.size() > maxPictureBytes)
        return str("skip");
    if (it->bytes + data.size() > qint64(limitBytes))
        return str("limit");
    if (!roomFor(data.size()))
        return str("disk");
    QSaveFile f(pathOf(id) + str(".part/p/") + QString::number(index));
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit())
        return diskOrFailed(data.size());
    it->bytes += data.size();
    it->kept.insert(index);
    while (it->types.size() <= index)
        it->types << QString();
    it->types[index] = type;
    return QString();
}

QVariantMap Offline::finish(const QString &url, const QVariantMap &article, double limitBytes)
{
    const QString id = idFor(url);
    const auto keeping = m_keeping.find(id);
    if (keeping == m_keeping.end())
        return status(url);
    const Keeping k = *keeping;
    m_keeping.erase(keeping);
    const QString part = pathOf(id) + str(".part");

    QVariantMap kept = article;
    const QStringList pictures = picturesIn(article.value(str("content")).toString(), url);
    kept[str("content")] = rewrite(Reader::clean(article.value(str("content")).toString()), url, pictures, k.kept);
    kept[str("url")] = url;
    QJsonObject json = QJsonObject::fromVariantMap(kept);
    QJsonArray types;
    for (const QString &t : k.types)
        types.append(t);
    json.insert(str("pictureTypes"), types);
    if (!writeJson(part + str("/article.json"), json)) {
        const QString why = diskOrFailed(QJsonDocument(json).toJson(QJsonDocument::Compact).size());
        QDir(part).removeRecursively();
        if (m_index.value(id).state != str("kept"))
            setState(id, url, why);
        return status(url);
    }
    const qint64 bytes = sizeOf(part);
    // Room for it: read copies go, oldest read first; unread ones stay, and
    // then this one isn't kept.
    qint64 others = 0;
    QList<QPair<qint64, QString>> read;
    for (auto it = m_index.cbegin(); it != m_index.cend(); ++it) {
        if (it.key() == id || it->state != str("kept"))
            continue;
        others += it->bytes;
        if (it->readAt > 0)
            read.append({ it->readAt, it.key() });
    }
    std::sort(read.begin(), read.end());
    QStringList going;
    for (const auto &r : std::as_const(read)) {
        if (others + bytes <= qint64(limitBytes))
            break;
        others -= m_index.value(r.second).bytes;
        going << r.second;
    }
    if (others + bytes > qint64(limitBytes)) {
        QDir(part).removeRecursively();
        if (m_index.value(id).state != str("kept"))
            setState(id, url, str("limit"));
        return status(url);
    }
    for (const QString &g : std::as_const(going)) {
        removeCopy(g);
        m_index.remove(g);
    }
    QDir(pathOf(id)).removeRecursively();
    if (!QDir().rename(part, pathOf(id))) {
        QDir(part).removeRecursively();
        setState(id, url, str("failed"));
        return status(url);
    }
    Entry &e = m_index[id];
    const qint64 readAt = e.readAt;
    e = Entry { url, str("kept"), bytes, QDateTime::currentMSecsSinceEpoch(), readAt, int(k.kept.size()) };
    save();
    touch();
    return status(url);
}

void Offline::fail(const QString &url, const QString &state)
{
    const QString id = idFor(url);
    m_keeping.remove(id);
    QDir(pathOf(id) + str(".part")).removeRecursively();
    // A copy kept before stays.
    if (m_index.value(id).state == str("kept"))
        return;
    static const QSet<QString> states { str("none"), str("limit"), str("disk"), str("failed") };
    setState(id, url, states.contains(state) ? state : str("failed"));
}

bool Offline::picture(const QString &id, int index, QString *file, QByteArray *type) const
{
    if (!idPattern().match(id).hasMatch() || m_index.value(id).state != str("kept") || index < 0 || index >= maxPictures)
        return false;
    const QJsonArray types = readJson(pathOf(id) + str("/article.json")).value(str("pictureTypes")).toArray();
    const QString t = types.at(index).toString();
    if (t.isEmpty())
        return false;
    *file = pathOf(id) + str("/p/") + QString::number(index);
    *type = t.toLatin1();
    return QFileInfo::exists(*file);
}

QString Offline::page(const QString &url, const QVariantMap &look) const
{
    const QString id = idFor(url);
    if (m_index.value(id).state != str("kept"))
        return QString();
    QVariantMap article = readJson(pathOf(id) + str("/article.json")).toVariantMap();
    if (article.isEmpty())
        return QString();
    article[str("url")] = url;
    return Reader::page(article, look, true);
}

QString Offline::show(const QString &url, const QVariantMap &look)
{
    const QString html = page(url, look);
    if (html.isEmpty())
        return QString();
    m_shown.insert(idFor(url), html.toUtf8());
    return keptAddress(url);
}

void Offline::markRead(const QString &url, bool read, double now)
{
    const auto it = m_index.find(idFor(url));
    if (it == m_index.end())
        return;
    it->readAt = read ? qint64(now) : 0;
    save();
    touch();
}

void Offline::forget(const QString &url)
{
    const QString id = idFor(url);
    m_keeping.remove(id);
    removeCopy(id);
    if (m_index.remove(id)) {
        save();
        touch();
    }
}

void Offline::forgetAll()
{
    const QStringList ids = m_index.keys();
    for (const QString &id : ids)
        removeCopy(id);
    m_index.clear();
    m_keeping.clear();
    save();
    touch();
}

QStringList Offline::cleanup(double now, double limitBytes, int readDays)
{
    QStringList gone;
    const auto drop = [&](const QString &id) {
        gone << m_index.value(id).url;
        removeCopy(id);
        m_index.remove(id);
    };
    const qint64 after = qint64(readDays) * 24 * 3600 * 1000;
    for (const QString &id : m_index.keys())
        if (m_index.value(id).state == str("kept") && m_index.value(id).readAt > 0 && qint64(now) - m_index.value(id).readAt > after)
            drop(id);
    // Over the space chosen (it was made smaller): read ones first, then the
    // unread, oldest first.
    QList<std::tuple<int, qint64, QString>> order;
    for (auto it = m_index.cbegin(); it != m_index.cend(); ++it)
        if (it->state == str("kept"))
            order.append({ it->readAt > 0 ? 0 : 1, it->readAt > 0 ? it->readAt : it->at, it.key() });
    std::sort(order.begin(), order.end());
    for (const auto &o : std::as_const(order)) {
        if (usedBytes() <= qint64(limitBytes))
            break;
        drop(std::get<2>(o));
    }
    // Attempts that didn't keep anything are only remembered for a while.
    for (const QString &id : m_index.keys())
        if (m_index.value(id).state != str("kept") && qint64(now) - m_index.value(id).at > after)
            m_index.remove(id);
    save();
    if (!gone.isEmpty())
        touch();
    return gone;
}
