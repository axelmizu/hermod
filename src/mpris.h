// Media keys and the desktop's media controls: Hermod is an MPRIS2 player
// (org.mpris.MediaPlayer2.hermod on the session bus) while a tab plays or
// paused something. ValkyrieOS's window manager sends the media keys through
// playerctl, and Quick Settings' media card and the lock screen read players
// the same way. Main.qml finds the tab and reads its media (Tab's
// hermod-media script); this side only speaks D-Bus.
#pragma once

#include <QDBusAbstractAdaptor>
#include <QDBusObjectPath>
#include <QElapsedTimer>
#include <QObject>
#include <QStringList>
#include <QVariantMap>

class Mpris : public QObject
{
    Q_OBJECT

public:
    explicit Mpris(QObject *parent = nullptr);
    ~Mpris() override;

    // state: { active, playing, title, artist, album, art (https: or data:
    // only), url, position and duration (seconds), canNext, canPrevious }.
    // Not active: Hermod leaves the bus.
    Q_INVOKABLE void update(const QVariantMap &state);
    Q_INVOKABLE bool registered() const { return m_registered; }

    // What the adaptors read.
    QString playbackStatus() const;
    QVariantMap metadata() const;
    qlonglong position() const;
    bool flag(const char *key) const;
    bool canSeek() const;
    // From the bus: "play", "pause", "playpause", "stop", "next", "previous",
    // "seekto" (argument: seconds) or "raise".
    void request(const QString &name, double argument = 0);
    void seekBy(qlonglong offsetUs);
    void setPosition(const QDBusObjectPath &track, qlonglong positionUs);

signals:
    void action(const QString &name, double argument);
    // For the player adaptor.
    void seeked(qlonglong positionUs);

private:
    void join();
    void leave();
    void propertiesChanged(const QString &interface, const QVariantMap &changed);

    bool m_registered = false;
    QString m_service;
    QVariantMap m_state;
    qlonglong m_positionUs = 0;
    QElapsedTimer m_since;
    int m_track = 0;
    QString m_trackKey;
};

class MprisRoot : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2")
    Q_PROPERTY(bool CanQuit READ no)
    Q_PROPERTY(bool CanRaise READ yes)
    Q_PROPERTY(bool HasTrackList READ no)
    Q_PROPERTY(QString Identity READ identity)
    Q_PROPERTY(QString DesktopEntry READ desktopEntry)
    Q_PROPERTY(QStringList SupportedUriSchemes READ none)
    Q_PROPERTY(QStringList SupportedMimeTypes READ none)

public:
    explicit MprisRoot(Mpris *mpris);
    bool yes() const { return true; }
    bool no() const { return false; }
    QString identity() const { return QStringLiteral("Hermod"); }
    QString desktopEntry() const { return QStringLiteral("org.valkyrieos.Browser"); }
    QStringList none() const { return {}; }

public slots:
    void Raise();
    void Quit() {}

private:
    Mpris *m_mpris;
};

class MprisPlayer : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2.Player")
    Q_PROPERTY(QString PlaybackStatus READ playbackStatus)
    Q_PROPERTY(double Rate READ one WRITE ignore)
    Q_PROPERTY(QVariantMap Metadata READ metadata)
    Q_PROPERTY(double Volume READ one WRITE ignore)
    Q_PROPERTY(qlonglong Position READ position)
    Q_PROPERTY(double MinimumRate READ one)
    Q_PROPERTY(double MaximumRate READ one)
    Q_PROPERTY(bool CanGoNext READ canGoNext)
    Q_PROPERTY(bool CanGoPrevious READ canGoPrevious)
    Q_PROPERTY(bool CanPlay READ yes)
    Q_PROPERTY(bool CanPause READ yes)
    Q_PROPERTY(bool CanSeek READ canSeek)
    Q_PROPERTY(bool CanControl READ yes)

public:
    explicit MprisPlayer(Mpris *mpris);
    QString playbackStatus() const { return m_mpris->playbackStatus(); }
    QVariantMap metadata() const { return m_mpris->metadata(); }
    qlonglong position() const { return m_mpris->position(); }
    double one() const { return 1.0; }
    void ignore(double) {}
    bool yes() const { return true; }
    bool canGoNext() const { return m_mpris->flag("canNext"); }
    bool canGoPrevious() const { return m_mpris->flag("canPrevious"); }
    bool canSeek() const { return m_mpris->canSeek(); }

public slots:
    void Next() { m_mpris->request(QStringLiteral("next")); }
    void Previous() { m_mpris->request(QStringLiteral("previous")); }
    void Pause() { m_mpris->request(QStringLiteral("pause")); }
    void PlayPause() { m_mpris->request(QStringLiteral("playpause")); }
    void Stop() { m_mpris->request(QStringLiteral("stop")); }
    void Play() { m_mpris->request(QStringLiteral("play")); }
    void Seek(qlonglong offset) { m_mpris->seekBy(offset); }
    void SetPosition(const QDBusObjectPath &track, qlonglong position) { m_mpris->setPosition(track, position); }
    void OpenUri(const QString &) {}

signals:
    void Seeked(qlonglong Position);

private:
    Mpris *m_mpris;
};
