// Swiping with two fingers on a touchpad to go back and forward. A touchpad's
// scrolling comes as wheel events with phases (begin, update, end when the
// fingers lift); a mouse wheel's has none and is never a swipe. The events go
// on to the page as always: the window (qml/BrowserWindow.qml) asks the page
// whether it uses the movement before it shows the arrow.
#pragma once

#include <QList>
#include <QObject>
#include <QPointF>
#include <QPointer>

class QWheelEvent;
class QWindow;

// What a gesture is, from its wheel events alone.
class SwipeTracker
{
public:
    enum class Step { Nothing, Started, Moved, Done, Dropped };

    // How far (pixels of scrolling) to go back or forward, and how fast a
    // short flick must be (pixels per ms) to count.
    static constexpr double distance = 240;
    static constexpr double flickSpeed = 1.0;
    static constexpr double flickShare = 0.3;

    // One wheel event; phase as Qt::ScrollPhase. A positive x scrolls left,
    // toward the start of the page: back.
    Step feed(int phase, QPointF pixels, qint64 msecs);
    // No events for a while without an end (a compositor that sends no stop).
    Step quiet();
    void drop();

    bool active() const { return m_state == State::Swiping; }
    int direction() const { return m_direction; }      // +1 back, -1 forward
    double progress() const { return m_progress; }     // 0 to 1 and on
    bool go() const { return m_go; }
    qint64 lastAt() const { return m_lastAt; }

private:
    enum class State { Idle, Deciding, Swiping, Ignoring };
    Step end(qint64 msecs);
    double speed() const;
    State m_state = State::Idle;
    QPointF m_sum;
    int m_direction = 0;
    double m_progress = 0;
    bool m_go = false;
    qint64 m_lastAt = 0;
    QList<QPair<qint64, double>> m_recent;     // when, x: for the speed at the end
};

// Watches one window's wheel events (a QML type: SwipeWatcher { window: win }).
class SwipeWatcher : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QObject *window READ window WRITE setWindow NOTIFY windowChanged)
    Q_PROPERTY(bool enabled MEMBER m_enabled NOTIFY enabledChanged)
public:
    explicit SwipeWatcher(QObject *parent = nullptr);
    ~SwipeWatcher() override;

    QObject *window() const;
    void setWindow(QObject *window);
    // The page uses the movement, or there's nowhere to go: no arrow this time.
    Q_INVOKABLE void cancel();
    // For tests: a made-up touchpad movement, in steps every ms milliseconds;
    // back is how far it goes back toward the start at the end (taken back).
    Q_INVOKABLE void swipeForTest(qreal x, qreal y, qreal dx, qreal dy, int steps, int ms, qreal back = 0, bool lift = true);

signals:
    void windowChanged();
    void enabledChanged();
    void started(qreal x, qreal y, int direction);
    void moved(qreal progress);
    void finished(bool go);
    void cancelled();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void timerEvent(QTimerEvent *event) override;

private:
    void wheel(QWheelEvent *e);
    void sendWheel(const QPointF &at, const QPointF &pixels, int phase);
    QPointer<QWindow> m_window;
    bool m_enabled = true;
    bool m_cancelled = false;
    SwipeTracker m_tracker;
    int m_quietTimer = 0;
    bool m_debug = false;
};
