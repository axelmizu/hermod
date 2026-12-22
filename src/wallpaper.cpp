#include "wallpaper.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QStandardPaths>
#include <QtEndian>

#include <algorithm>

namespace {

// valkyrie-core/src/run.rs DAY_PARTS: first hour, last hour, picture.
struct DayPart
{
    int first;
    int last;
    const char *picture;
};
const DayPart kDayParts[] = {
    { 5, 8, "midnight-pine.jpg" },  // morning
    { 9, 16, "glacier-peaks.jpg" }, // day
    { 17, 20, "obsidian-waves.jpg" }, // evening
    { 21, 4, "fjord-aurora.jpg" },  // night, round midnight
};

const char *pictureForHour(int hour)
{
    for (const DayPart &part : kDayParts) {
        const bool in = part.first <= part.last ? hour >= part.first && hour <= part.last
                                                : hour >= part.first || hour <= part.last;
        if (in)
            return part.picture;
    }
    return kDayParts[1].picture;
}

bool hasExtension(const QString &path, std::initializer_list<const char *> extensions)
{
    const QString suffix = QFileInfo(path).suffix();
    return std::any_of(extensions.begin(), extensions.end(), [&](const char *e) {
        return suffix.compare(QLatin1String(e), Qt::CaseInsensitive) == 0;
    });
}

bool isPicture(const QString &path)
{
    return hasExtension(path, { "jpg", "jpeg", "png", "webp" });
}

// valkyrie-core/src/wallpaper/engine.rs is_video.
bool isVideo(const QString &path)
{
    return hasExtension(path, { "mp4", "m4v", "webm", "mkv", "mov", "avi", "wmv", "mpg", "mpeg", "ogv" });
}

bool isFile(const QString &path)
{
    return !path.isEmpty() && QFileInfo(path).isFile();
}

// The pictures directly in a folder, in byte order, as the desktop lists them.
QStringList picturesIn(const QString &folder)
{
    QStringList found;
    if (folder.isEmpty())
        return found;
    const QDir dir(folder);
    for (const QFileInfo &entry : dir.entryInfoList(QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot))
        if (isPicture(entry.fileName()) && entry.isFile())
            found << entry.absoluteFilePath();
    std::sort(found.begin(), found.end(),
              [](const QString &a, const QString &b) { return a.toUtf8() < b.toUtf8(); });
    return found;
}

// A saved wallpaper source (valkyrie-core Source).
struct Source
{
    enum Kind { None, Picture, TimeOfDay, Slideshow, Engine, Video } kind = None;
    QString path;      // Picture, Video; Engine: the project's file
    QString engineKind; // Engine: scene, video or web
    QString preview;   // Engine: its preview picture, if any
    // Slideshow
    int intervalMinutes = 30;
    bool shuffle = false;
    QString folder;
    qint64 offset = 0;
    bool paused = false;
    qint64 pausedAt = 0;
};

Source decode(const QString &raw)
{
    Source s;
    const QString text = raw.trimmed();
    if (text == QLatin1String("time-of-day")) {
        s.kind = Source::TimeOfDay;
        return s;
    }
    const qsizetype colon = text.indexOf(QLatin1Char(':'));
    if (colon < 0)
        return s;
    const QString kind = text.left(colon);
    const QString value = text.mid(colon + 1);

    if (kind == QLatin1String("picture")) {
        if (!value.isEmpty()) {
            s.kind = Source::Picture;
            s.path = value;
        }
    } else if (kind == QLatin1String("slideshow")) {
        if (value.startsWith(QLatin1Char('{'))) {
            const QJsonDocument doc = QJsonDocument::fromJson(value.toUtf8());
            if (!doc.isObject())
                return s;
            const QJsonObject o = doc.object();
            s.intervalMinutes = o.value(QLatin1String("interval_minutes")).toInt(30);
            s.shuffle = o.value(QLatin1String("shuffle")).toBool(false);
            s.folder = o.value(QLatin1String("folder")).toString();
            s.offset = o.value(QLatin1String("offset")).toInteger(0);
            const QJsonValue pausedAt = o.value(QLatin1String("paused_at"));
            s.paused = pausedAt.isDouble();
            s.pausedAt = pausedAt.toInteger(0);
        } else {
            // The first releases saved slideshow:30:ordered.
            const QStringList parts = value.split(QLatin1Char(':'));
            bool ok = false;
            if (parts.size() != 2)
                return s;
            s.intervalMinutes = parts.at(0).toInt(&ok);
            if (!ok || (parts.at(1) != QLatin1String("ordered") && parts.at(1) != QLatin1String("shuffle")))
                return s;
            s.shuffle = parts.at(1) == QLatin1String("shuffle");
        }
        s.intervalMinutes = std::clamp(s.intervalMinutes, 1, 1440);
        if (!QDir::isAbsolutePath(s.folder))
            s.folder.clear();
        s.kind = Source::Slideshow;
    } else if (kind == QLatin1String("wallpaper-engine")) {
        const QJsonDocument doc = QJsonDocument::fromJson(value.toUtf8());
        if (!doc.isObject())
            return s;
        const QJsonObject o = doc.object();
        s.path = o.contains(QLatin1String("file")) ? o.value(QLatin1String("file")).toString()
                                                   : o.value(QLatin1String("scene")).toString();
        if (!QDir::isAbsolutePath(s.path))
            return s;
        s.engineKind = o.value(QLatin1String("kind")).toString(QStringLiteral("scene"));
        s.preview = o.value(QLatin1String("preview")).toString();
        s.kind = Source::Engine;
    } else if (kind == QLatin1String("video")) {
        // The path is a JSON string; Qt parses only arrays and objects.
        const QJsonDocument doc = QJsonDocument::fromJson("[" + value.toUtf8() + "]");
        const QString path = doc.isArray() ? doc.array().at(0).toString() : QString();
        if (QDir::isAbsolutePath(path) && isVideo(path)) {
            s.kind = Source::Video;
            s.path = path;
        }
    }
    return s;
}

QString settingString(const QVariantMap &settings, const QString &key)
{
    return settings.value(key).toString();
}

QString settingString(const QVariantMap &settings, const char *key)
{
    return settingString(settings, QLatin1String(key));
}

// The wallpaper of every desktop that has none of its own (wallpaper.rs for_all).
Source forAll(const QVariantMap &settings, const WallpaperPlaces &places)
{
    Source s;
    if (settingString(settings, "dynamic_wallpaper") == QLatin1String("true")) {
        s.kind = Source::TimeOfDay;
        return s;
    }
    const QString wallpaper = settings.contains(QLatin1String("wallpaper"))
            ? settingString(settings, "wallpaper")
            : places.defaultPicture;
    s = decode(wallpaper);
    if (s.kind == Source::Slideshow || s.kind == Source::Engine || s.kind == Source::Video)
        return s;
    Source picture;
    picture.kind = Source::Picture;
    picture.path = wallpaper;
    return picture;
}

QStringList gallery(const QVariantMap &settings, const QStringList &folders,
                    const WallpaperPlaces &places)
{
    QStringList all;
    QSet<QString> seen;
    const QStringList searched = QStringList { places.systemFolder, places.ownFolder } + folders;
    for (const QString &folder : searched)
        for (const QString &picture : picturesIn(folder))
            if (!seen.contains(picture)) {
                seen.insert(picture);
                all << picture;
            }
    QList<Source> inUse { forAll(settings, places) };
    for (int n = 1; n <= 4; ++n)
        inUse << decode(settingString(settings, QStringLiteral("wallpaper_desktop_%1").arg(n)));
    for (const Source &source : std::as_const(inUse))
        if (source.kind == Source::Picture && isFile(source.path) && !seen.contains(source.path)) {
            seen.insert(source.path);
            all << source.path;
        }
    return all;
}

// The slideshow's current picture (wallpaper.rs Slides::picture).
QString slide(const Source &s, QStringList pictures, const WallpaperPlaces &places, qint64 unixSeconds)
{
    if (pictures.isEmpty())
        return places.defaultPicture;
    if (s.shuffle) {
        quint64 state = 0x89371a837b3e1179ULL;
        for (qsizetype i = pictures.size() - 1; i >= 1; --i) {
            state ^= state << 13;
            state ^= state >> 7;
            state ^= state << 17;
            pictures.swapItemsAt(i, qsizetype(state % quint64(i + 1)));
        }
    }
    const qint64 position = s.paused
            ? s.pausedAt
            : qint64(quint64(unixSeconds) / (quint64(s.intervalMinutes) * 60)) + s.offset;
    const qint64 count = pictures.size();
    return pictures.at(((position % count) + count) % count);
}

// The text chunks at the start of a PNG (thumbnails.rs png_texts).
QString pngText(const QByteArray &bytes, const QByteArray &key)
{
    qsizetype at = 8;
    while (at + 8 <= bytes.size()) {
        const quint32 length = qFromBigEndian<quint32>(bytes.constData() + at);
        const QByteArray type = bytes.mid(at + 4, 4);
        if (type == "IDAT" || at + 8 + qsizetype(length) > bytes.size())
            break;
        if (type == "tEXt") {
            const QByteArray data = bytes.mid(at + 8, length);
            const qsizetype zero = data.indexOf('\0');
            if (zero > 0 && data.left(zero) == key)
                return QString::fromLatin1(data.mid(zero + 1));
        }
        at += 12 + qsizetype(length);
    }
    return QString();
}

// A video's thumbnail, if the desktop made one since the video last changed.
QString freshThumbnail(const QString &video, const QString &thumbnails)
{
    const QFileInfo info(video);
    if (!info.isFile())
        return QString();
    QFile png(thumbnailPlace(video, thumbnails));
    if (!png.open(QIODevice::ReadOnly))
        return QString();
    const QString mtime = pngText(png.read(4096), "Thumb::MTime");
    if (mtime != QString::number(info.lastModified().toSecsSinceEpoch()))
        return QString();
    return png.fileName();
}

QString videoOf(const Source &s)
{
    if (s.kind == Source::Video)
        return s.path;
    if (s.kind == Source::Engine && s.engineKind == QLatin1String("video"))
        return s.path;
    return QString();
}

} // namespace

WallpaperPlaces WallpaperPlaces::standard()
{
    WallpaperPlaces places;
    places.systemFolder = QStringLiteral("/usr/share/backgrounds/valkyrieos");
    places.defaultPicture = places.systemFolder + QStringLiteral("/fjord-aurora.jpg");
    places.ownFolder = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation)
            + QStringLiteral("/Wallpapers");
    places.thumbnails = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation)
            + QStringLiteral("/thumbnails/large");
    return places;
}

QString thumbnailPlace(const QString &path, const QString &thumbnails)
{
    // thumbnails.rs file_uri: every byte but these is percent-encoded.
    static const QByteArray plain = "-._~!$&'()*+,;=:@/";
    QByteArray uri = "file://";
    for (const char c : path.toUtf8()) {
        const uchar b = uchar(c);
        const bool keep = (b >= '0' && b <= '9') || (b >= 'A' && b <= 'Z') || (b >= 'a' && b <= 'z')
                || plain.contains(c);
        if (keep)
            uri += c;
        else
            uri += '%' + QByteArray::number(b, 16).toUpper().rightJustified(2, '0');
    }
    const QByteArray md5 = QCryptographicHash::hash(uri, QCryptographicHash::Md5).toHex();
    return thumbnails + QLatin1Char('/') + QString::fromLatin1(md5) + QStringLiteral(".png");
}

Wallpaper resolveWallpaper(const QVariantMap &settings, const QStringList &folders,
                           const WallpaperPlaces &places, qint64 unixSeconds, int hour,
                           const QString &screen)
{
    Source source = forAll(settings, places);
    if (!screen.isEmpty()) {
        const Source own = decode(settingString(settings, QStringLiteral("wallpaper_screen_") + screen));
        if (own.kind != Source::None)
            source = own;
    }
    Wallpaper result;

    // The still picture (wallpaper.rs Source::still).
    switch (source.kind) {
    case Source::Picture:
        result.still = source.path;
        break;
    case Source::TimeOfDay:
        result.still = places.systemFolder + QLatin1Char('/') + QLatin1String(pictureForHour(hour));
        break;
    case Source::Slideshow:
        result.still = slide(source, source.folder.isEmpty() ? gallery(settings, folders, places)
                                                             : picturesIn(source.folder),
                             places, unixSeconds);
        break;
    case Source::Engine:
    case Source::Video:
        if (source.kind == Source::Engine && isFile(source.preview))
            result.still = source.preview;
        else
            result.still = freshThumbnail(videoOf(source), places.thumbnails);
        break;
    case Source::None:
        break;
    }
    if (!isFile(result.still))
        result.still = isFile(places.defaultPicture) ? places.defaultPicture : QString();

    // A live video, unless live wallpapers are paused (wallpaper.rs resolve).
    const QJsonObject options =
            QJsonDocument::fromJson(settingString(settings, "wallpaper_options").toUtf8()).object();
    const QString video = videoOf(source);
    if (!options.value(QLatin1String("paused")).toBool(false) && isFile(video) && isVideo(video))
        result.video = video;
    return result;
}
