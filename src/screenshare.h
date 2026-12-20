// Sharing the screen with a page (getDisplayMedia). Qt WebEngine lets Hermod
// choose between a screen and a window, but doesn't tell when the sharing
// ends, and can't end it. On Wayland the desktop's portal does the sharing
// (org.freedesktop.portal.ScreenCast), and the engine talks to it over GLib's
// connection to the session bus, which is the same one in all of Hermod. So
// that's where it's seen and ended. See DESIGN.md (0.3.1).
#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QMutex>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>

struct _GDBusConnection;
struct _GDBusMessage;

class ScreenShare : public QObject
{
    Q_OBJECT
    // The desktop itself asks which screen or window (Wayland). Otherwise
    // (X11) the engine has the list, and nobody says when it ends.
    Q_PROPERTY(bool desktopAsks READ desktopAsks CONSTANT)
public:
    explicit ScreenShare(QObject *parent = nullptr);
    ~ScreenShare() override;

    static bool desktopAsks();

    // What can be shared here? Answers with offered().
    Q_INVOKABLE void look();
    // A page was just allowed to share: the next sharing that begins is its.
    // Returns the number it goes by.
    Q_INVOKABLE int expect();
    Q_INVOKABLE void stop(int id);

signals:
    void offered(bool screens, bool windows);
    void started(int id);
    void ended(int id);
    // It was told to stop, but it's still on.
    void stuck(int id);

private:
    struct Share
    {
        int id = 0;
        QByteArray session;       // the portal's object for it
        QByteArray portal;        // who answered
        unsigned long socket = 0; // where the picture comes from
        int fd = -1;              // where that was last seen
        bool stopping = false;
    };
    struct Expected
    {
        int id = 0;
        qint64 at = 0;
    };

    static _GDBusMessage *passing(_GDBusConnection *, _GDBusMessage *message, int incoming, void *self);
    _GDBusMessage *sent(_GDBusMessage *message);
    _GDBusMessage *received(_GDBusMessage *message);
    void begun(Share share);
    void check();
    void close(const Share &share);

    _GDBusConnection *m_bus = nullptr;
    unsigned m_filter = 0;
    QTimer m_timer;
    QList<Share> m_shares;
    QElapsedTimer m_clock;

    // Also used by GLib's own thread (passing).
    QMutex m_mutex;
    int m_last = 0;
    QList<Expected> m_expected;
    QHash<QByteArray, int> m_sessions;      // the sessions asked for, by the end of their path
    QHash<unsigned, Share> m_opening;       // by the number of the question
    QHash<QByteArray, QByteArray> m_ending; // a session, and its portal
};
