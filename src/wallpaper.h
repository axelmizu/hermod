// The desktop wallpaper for the new-tab page, chosen the way ValkyrieOS
// chooses it (valkyrie-core/src/wallpaper.rs, which the lock screen also
// uses): a picture, the time-of-day picture, the slideshow's current picture,
// a Wallpaper Engine project, or a video.
#pragma once

#include <QString>
#include <QStringList>
#include <QVariantMap>

struct Wallpaper
{
    // A picture to show: the wallpaper itself, or a still for a live one
    // (a Wallpaper Engine preview, which may be an animated GIF, or the
    // desktop's thumbnail of the video). Empty when there is nothing at all.
    QString still;
    // A video to play muted on top of the still, or empty.
    QString video;

    bool operator==(const Wallpaper &other) const
    {
        return still == other.still && video == other.video;
    }
    bool operator!=(const Wallpaper &other) const { return !(*this == other); }
};

struct WallpaperPlaces
{
    QString systemFolder;   // /usr/share/backgrounds/valkyrieos
    QString defaultPicture; // the ValkyrieOS default wallpaper in it
    QString ownFolder;      // ~/Pictures/Wallpapers
    QString thumbnails;     // ~/.cache/thumbnails/large

    static WallpaperPlaces standard();
};

// settings: the key=value pairs of ~/.config/valkyrie/settings.conf.
// folders: every wallpaper_folder line (the key may repeat).
// screen: the screen's name ("eDP-1", "HDMI-A-1"): its own wallpaper
// (wallpaper_screen_<name>) when it has one (wallpaper.rs own_on).
Wallpaper resolveWallpaper(const QVariantMap &settings, const QStringList &folders,
                           const WallpaperPlaces &places, qint64 unixSeconds, int hour,
                           const QString &screen = QString());

// Where the desktop keeps a video's thumbnail: the freedesktop "large"
// thumbnail, named after the MD5 of the file's URI.
QString thumbnailPlace(const QString &path, const QString &thumbnails);
