#include "mpris.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QUrl>

namespace {

const QString objectPath = QStringLiteral("/org/mpris/MediaPlayer2");
const QString rootInterface = QStringLiteral("org.mpris.MediaPlayer2");
const QString playerInterface = QStringLiteral("org.mpris.MediaPlayer2.Player");

QString str(const char *text) { return QString::fromUtf8(text); }

qlonglong micro(double seconds) { return qlonglong(qMax(0.0, seconds) * 1e6); }

// Pictures the desktop may load: on the web over https, or in the address.
QString artOf(const QString &url)
{
    const QString u = url.trimmed();
    return u.startsWith(str("https://")) || u.startsWith(str("data:image/")) ? u : QString();
}

} // namespace

Mpris::Mpris(QObject *parent) : QObject(parent)
{
    new MprisRoot(this);
    new MprisPlayer(this);
}

Mpris::~Mpris()
{
    leave();
}

void Mpris::join()
{
    if (m_registered)
        return;
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
        return;
    if (!bus.registerObject(objectPath, this, QDBusConnection::ExportAdaptors)) {
        qWarning("mpris: can't register %s", qPrintable(objectPath));
        return;
    }
    // Another Hermod (a second user's, or one with another HOME) may have the name.
    m_service = str("org.mpris.MediaPlayer2.hermod");
    if (!bus.registerService(m_service)) {
        m_service = str("org.mpris.MediaPlayer2.hermod.instance%1").arg(QCoreApplication::applicationPid());
        if (!bus.registerService(m_service)) {
            bus.unregisterObject(objectPath);
            qWarning("mpris: can't take a name on the session bus");
            return;
        }
    }
    m_registered = true;
}

void Mpris::leave()
{
    if (!m_registered)
        return;
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.unregisterService(m_service);
    bus.unregisterObject(objectPath);
    m_registered = false;
}

void Mpris::update(const QVariantMap &state)
{
    if (!state.value(str("active")).toBool()) {
        m_state.clear();
        leave();
        return;
    }
    const QVariantMap old = m_state;
    const QString oldStatus = playbackStatus();
    const QVariantMap oldMetadata = metadata();
    const qlonglong expected = position();
    m_state = state;
    m_positionUs = micro(state.value(str("position")).toDouble());
    m_since.restart();
    // A new track: a new title or page.
    const QString trackKey = state.value(str("url")).toString() + QLatin1Char('\n') + state.value(str("title")).toString();
    if (trackKey != m_trackKey) {
        m_trackKey = trackKey;
        ++m_track;
    }
    const bool wasRegistered = m_registered;
    join();
    if (!m_registered || !wasRegistered)
        return;

    QVariantMap changed;
    if (playbackStatus() != oldStatus)
        changed.insert(str("PlaybackStatus"), playbackStatus());
    if (metadata() != oldMetadata)
        changed.insert(str("Metadata"), metadata());
    for (const auto &[key, name] : { std::pair { "canNext", "CanGoNext" }, std::pair { "canPrevious", "CanGoPrevious" } })
        if (old.value(QString::fromLatin1(key)).toBool() != state.value(QString::fromLatin1(key)).toBool())
            changed.insert(QString::fromLatin1(name), state.value(QString::fromLatin1(key)).toBool());
    if ((old.value(str("duration")).toDouble() > 0) != (state.value(str("duration")).toDouble() > 0))
        changed.insert(str("CanSeek"), canSeek());
    if (!changed.isEmpty())
        propertiesChanged(playerInterface, changed);
    // Position isn't sent as it changes; a jump is (Seeked).
    if (qAbs(m_positionUs - expected) > 1500000 && oldStatus != str("Stopped"))
        emit seeked(m_positionUs);
}

QString Mpris::playbackStatus() const
{
    if (m_state.isEmpty())
        return str("Stopped");
    return m_state.value(str("playing")).toBool() ? str("Playing") : str("Paused");
}

QVariantMap Mpris::metadata() const
{
    if (m_state.isEmpty())
        return {};
    QVariantMap out;
    out.insert(str("mpris:trackid"), QVariant::fromValue(QDBusObjectPath(str("/org/valkyrieos/hermod/track/%1").arg(m_track))));
    const auto text = [this](const char *key) { return m_state.value(QString::fromLatin1(key)).toString().simplified().left(500); };
    out.insert(str("xesam:title"), text("title"));
    if (!text("artist").isEmpty())
        out.insert(str("xesam:artist"), QStringList { text("artist") });
    if (!text("album").isEmpty())
        out.insert(str("xesam:album"), text("album"));
    const QString art = artOf(m_state.value(str("art")).toString());
    if (!art.isEmpty())
        out.insert(str("mpris:artUrl"), art);
    const QUrl url(m_state.value(str("url")).toString());
    if (url.scheme() == str("https") || url.scheme() == str("http"))
        out.insert(str("xesam:url"), url.toString());
    const double duration = m_state.value(str("duration")).toDouble();
    if (duration > 0)
        out.insert(str("mpris:length"), micro(duration));
    return out;
}

qlonglong Mpris::position() const
{
    qlonglong p = m_positionUs;
    if (m_state.value(str("playing")).toBool() && m_since.isValid())
        p += m_since.elapsed() * 1000;
    const double duration = m_state.value(str("duration")).toDouble();
    return duration > 0 ? qMin(p, micro(duration)) : p;
}

bool Mpris::flag(const char *key) const
{
    return m_state.value(QString::fromLatin1(key)).toBool();
}

bool Mpris::canSeek() const
{
    return m_state.value(str("duration")).toDouble() > 0;
}

void Mpris::request(const QString &name, double argument)
{
    if (!m_state.isEmpty())
        emit action(name, argument);
}

void Mpris::seekBy(qlonglong offsetUs)
{
    if (!canSeek())
        return;
    request(str("seekto"), qMax(0.0, (position() + offsetUs) / 1e6));
}

void Mpris::setPosition(const QDBusObjectPath &track, qlonglong positionUs)
{
    // Only for the track playing now, as the spec says.
    if (!canSeek() || track.path() != str("/org/valkyrieos/hermod/track/%1").arg(m_track) || positionUs < 0
            || positionUs > micro(m_state.value(str("duration")).toDouble()))
        return;
    request(str("seekto"), positionUs / 1e6);
}

void Mpris::propertiesChanged(const QString &interface, const QVariantMap &changed)
{
    QDBusMessage signal = QDBusMessage::createSignal(objectPath, str("org.freedesktop.DBus.Properties"), str("PropertiesChanged"));
    signal << interface << changed << QStringList();
    QDBusConnection::sessionBus().send(signal);
}

MprisRoot::MprisRoot(Mpris *mpris) : QDBusAbstractAdaptor(mpris), m_mpris(mpris)
{
}

void MprisRoot::Raise()
{
    m_mpris->request(QStringLiteral("raise"));
}

MprisPlayer::MprisPlayer(Mpris *mpris) : QDBusAbstractAdaptor(mpris), m_mpris(mpris)
{
    connect(mpris, &Mpris::seeked, this, &MprisPlayer::Seeked);
}
