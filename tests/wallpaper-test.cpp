// Checks resolveWallpaper against the rules of valkyrie-core/src/wallpaper.rs.
// The expected slideshow shuffle and thumbnail name were computed separately
// (a Python port of the Rust code), not with this C++.

#include "../src/wallpaper.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QTemporaryDir>

#include <cstdio>

static int failures = 0;

static void check(bool ok, const char *what, const QString &got = QString())
{
    if (!ok) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s %s\n", what, qPrintable(got));
    }
}

static QString touch(const QString &path)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        check(false, "create", path);
    f.write("x");
    return path;
}

static QVariantMap settings(std::initializer_list<std::pair<const char *, QString>> pairs)
{
    QVariantMap map;
    for (const auto &[key, value] : pairs)
        map.insert(QLatin1String(key), value);
    return map;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir tmp;
    const QString t = tmp.path();

    WallpaperPlaces places;
    places.systemFolder = t + QStringLiteral("/system");
    places.defaultPicture = touch(places.systemFolder + QStringLiteral("/fjord-aurora.jpg"));
    for (const char *name : { "midnight-pine.jpg", "glacier-peaks.jpg", "obsidian-waves.jpg" })
        touch(places.systemFolder + QLatin1Char('/') + QLatin1String(name));
    places.ownFolder = t + QStringLiteral("/own");
    places.thumbnails = t + QStringLiteral("/thumbnails");
    const auto resolve = [&](const QVariantMap &s, qint64 seconds = 0, int hour = 12,
                             const QStringList &folders = {}) {
        return resolveWallpaper(s, folders, places, seconds, hour);
    };

    // A plain picture, a missing one, and no setting at all.
    const QString picture = touch(t + QStringLiteral("/pics/a b.png"));
    check(resolve(settings({ { "wallpaper", picture } })).still == picture, "picture");
    check(resolve(settings({ { "wallpaper", picture } })).video.isEmpty(), "picture has no video");
    check(resolve(settings({ { "wallpaper", t + QStringLiteral("/gone.jpg") } })).still
                  == places.defaultPicture, "missing picture -> default");
    check(resolve({}).still == places.defaultPicture, "no setting -> default");

    // A screen's own wallpaper wins on that screen only (wallpaper.rs for_screen).
    {
        const QString hill = touch(t + QStringLiteral("/pics/hill.png"));
        const QVariantMap s = settings({ { "wallpaper", picture },
                                         { "wallpaper_screen_HDMI-A-1", QStringLiteral("picture:") + hill } });
        const auto on = [&](const QString &screen) { return resolveWallpaper(s, {}, places, 0, 12, screen).still; };
        check(on(QStringLiteral("HDMI-A-1")) == hill, "the screen with its own wallpaper shows it");
        check(on(QStringLiteral("eDP-1")) == picture, "another screen shows the one of every screen");
        check(on(QString()) == picture, "no screen named: the one of every screen");
        check(resolveWallpaper(settings({ { "wallpaper", picture }, { "wallpaper_screen_eDP-1", QStringLiteral("nonsense") } }),
                               {}, places, 0, 12, QStringLiteral("eDP-1")).still == picture,
              "a screen's setting that makes no sense: the one of every screen");
        check(resolveWallpaper(settings({ { "wallpaper", picture }, { "wallpaper_screen_eDP-1", QStringLiteral("time-of-day") } }),
                               {}, places, 0, 7, QStringLiteral("eDP-1")).still.endsWith(QLatin1String("midnight-pine.jpg")),
              "a screen with the time-of-day wallpaper of its own");
    }

    // Time of day, which wins over the wallpaper key.
    const auto atHour = [&](int hour) {
        return QFileInfo(resolve(settings({ { "dynamic_wallpaper", QStringLiteral("true") },
                                            { "wallpaper", picture } }), 0, hour).still).fileName();
    };
    check(atHour(7) == QLatin1String("midnight-pine.jpg"), "morning", atHour(7));
    check(atHour(12) == QLatin1String("glacier-peaks.jpg"), "day", atHour(12));
    check(atHour(18) == QLatin1String("obsidian-waves.jpg"), "evening", atHour(18));
    check(atHour(23) == QLatin1String("fjord-aurora.jpg") && atHour(2) == QLatin1String("fjord-aurora.jpg"), "night");

    // Wallpaper Engine scene: its preview (JPEG or animated GIF), else the default.
    const QString scene = touch(t + QStringLiteral("/we/1/scene.pkg"));
    const QString previewJpg = touch(t + QStringLiteral("/we/1/preview.jpg"));
    const QString previewGif = touch(t + QStringLiteral("/we/2/preview.gif"));
    const auto engine = [](const QString &kind, const QString &file, const QString &preview) {
        return QStringLiteral("wallpaper-engine:{\"kind\":\"%1\",\"file\":\"%2\",\"assets\":null,\"preview\":%3}")
                .arg(kind, file, preview.isEmpty() ? QStringLiteral("null") : QLatin1Char('"') + preview + QLatin1Char('"'));
    };
    Wallpaper w = resolve(settings({ { "wallpaper", engine(QStringLiteral("scene"), scene, previewJpg) } }));
    check(w.still == previewJpg && w.video.isEmpty(), "scene -> preview.jpg", w.still);
    w = resolve(settings({ { "wallpaper", engine(QStringLiteral("web"), scene, previewGif) } }));
    check(w.still == previewGif, "web -> preview.gif", w.still);
    w = resolve(settings({ { "wallpaper", engine(QStringLiteral("scene"), scene, QString()) } }));
    check(w.still == places.defaultPicture, "scene without preview -> default", w.still);
    // The first version saved "scene" instead of "file" and no kind.
    w = resolve(settings({ { "wallpaper", QStringLiteral("wallpaper-engine:{\"scene\":\"%1\",\"assets\":null,\"preview\":\"%2\"}").arg(scene, previewJpg) } }));
    check(w.still == previewJpg, "old engine selection", w.still);

    // Videos: live unless paused; the still is the preview or the desktop's fresh thumbnail.
    const QString movie = touch(t + QStringLiteral("/we/3/clip.mp4"));
    w = resolve(settings({ { "wallpaper", engine(QStringLiteral("video"), movie, previewJpg) } }));
    check(w.video == movie && w.still == previewJpg, "engine video: live + preview", w.video);
    const QString videoSetting = QStringLiteral("video:\"%1\"").arg(movie);
    w = resolve(settings({ { "wallpaper", videoSetting } }));
    check(w.video == movie && w.still == places.defaultPicture, "video, no thumbnail yet", w.still);

    QImage thumb(4, 4, QImage::Format_RGB32);
    thumb.fill(Qt::blue);
    const QString mtime = QString::number(QFileInfo(movie).lastModified().toSecsSinceEpoch());
    thumb.setText(QStringLiteral("Thumb::MTime"), mtime);
    QDir().mkpath(places.thumbnails);
    const QString thumbPath = thumbnailPlace(movie, places.thumbnails);
    check(thumb.save(thumbPath, "PNG"), "write thumbnail");
    w = resolve(settings({ { "wallpaper", videoSetting } }));
    check(w.still == thumbPath, "video -> fresh thumbnail", w.still);
    thumb.setText(QStringLiteral("Thumb::MTime"), QStringLiteral("1"));
    thumb.save(thumbPath, "PNG");
    w = resolve(settings({ { "wallpaper", videoSetting } }));
    check(w.still == places.defaultPicture, "stale thumbnail -> default", w.still);

    w = resolve(settings({ { "wallpaper", videoSetting },
                           { "wallpaper_options", QStringLiteral("{\"paused\":true,\"fps\":30}") } }));
    check(w.video.isEmpty(), "paused -> no live video");
    check(resolve(settings({ { "wallpaper", QStringLiteral("video:\"%1\"").arg(t + QStringLiteral("/gone.mp4")) } })).video.isEmpty(),
          "missing video -> none");

    check(QFileInfo(thumbnailPlace(QStringLiteral("/tmp/a b/é(1).mp4"), QStringLiteral("/x"))).fileName()
                  == QLatin1String("d5d42ddefe328aedc287f48b278d3aa2.png"), "thumbnail name");

    // Slideshows: five pictures, one minute each.
    QStringList slides;
    for (int i = 0; i < 5; ++i)
        slides << touch(t + QStringLiteral("/slides/%1.jpg").arg(i));
    const auto show = [&](const QString &json, qint64 seconds) {
        return resolve(settings({ { "wallpaper", QStringLiteral("slideshow:") + json } }), seconds).still;
    };
    const QString folder = t + QStringLiteral("/slides");
    const QString ordered = QStringLiteral("{\"interval_minutes\":1,\"shuffle\":false,\"folder\":\"%1\",\"offset\":0,\"paused_at\":null}").arg(folder);
    check(show(ordered, 0) == slides[0] && show(ordered, 2 * 60 + 5) == slides[2] && show(ordered, 7 * 60) == slides[2],
          "slideshow, ordered", show(ordered, 2 * 60 + 5));
    // The Rust shuffle orders five pictures as 2, 3, 4, 1, 0.
    const QString shuffled = QString(ordered).replace(QStringLiteral("\"shuffle\":false"), QStringLiteral("\"shuffle\":true"));
    check(show(shuffled, 0) == slides[2] && show(shuffled, 3 * 60) == slides[1] && show(shuffled, 4 * 60) == slides[0],
          "slideshow, shuffled", show(shuffled, 0));
    const QString offsetJson = QString(ordered).replace(QStringLiteral("\"offset\":0"), QStringLiteral("\"offset\":-1"));
    check(show(offsetJson, 0) == slides[4], "slideshow, negative offset", show(offsetJson, 0));
    const QString pausedJson = QString(ordered).replace(QStringLiteral("\"paused_at\":null"), QStringLiteral("\"paused_at\":3"));
    check(show(pausedJson, 99 * 60) == slides[3], "slideshow, paused", show(pausedJson, 99 * 60));
    // No folder: the gallery (system wallpapers, then extra folders).
    const QString gallery = QStringLiteral("{\"interval_minutes\":1,\"shuffle\":false,\"folder\":null,\"offset\":0,\"paused_at\":null}");
    const QString extra = touch(t + QStringLiteral("/extra/z.webp"));
    w = resolve(settings({ { "wallpaper", QStringLiteral("slideshow:") + gallery } }), 4 * 60, 12,
                { t + QStringLiteral("/extra") });
    check(w.still == extra, "slideshow, gallery with an extra folder", w.still);
    // The first releases saved slideshow:30:ordered.
    check(QFileInfo(show(QStringLiteral("30:ordered"), 0)).absolutePath() == places.systemFolder,
          "old slideshow setting");

    if (failures == 0)
        std::printf("wallpaper: all checks passed\n");
    return failures == 0 ? 0 : 1;
}
