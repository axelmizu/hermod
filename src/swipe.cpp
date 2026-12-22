#include "swipe.h"

#include <QDebug>
#include <QPointingDevice>
#include <QTimer>
#include <QTimerEvent>
#include <QWheelEvent>
#include <QWindow>
#include <QElapsedTimer>
#include <QGuiApplication>

#include <cmath>

SwipeTracker::Step SwipeTracker::feed(int phase, QPointF pixels, qint64 msecs)
{
    const auto p = Qt::ScrollPhase(phase);
    if (p == Qt::NoScrollPhase || p == Qt::ScrollMomentum)
        return Step::Nothing;      // a mouse wheel, or the system's own gliding on
    if (p == Qt::ScrollEnd)
        return end(msecs);
    if (p == Qt::ScrollBegin || m_state == State::Idle) {
        m_state = State::Deciding;
        m_sum = QPointF();
        m_direction = 0;
        m_progress = 0;
        m_go = false;
        m_recent.clear();
    }
    m_lastAt = msecs;
    m_sum += pixels;
    if (m_state == State::Ignoring)
        return Step::Nothing;
    if (m_state == State::Deciding) {
        const double x = std::abs(m_sum.x()), y = std::abs(m_sum.y());
        if (x + y < 12)
            return Step::Nothing;
        // Sideways it is when it goes clearly more sideways than up or down.
        if (x < 2 * y) {
            m_state = State::Ignoring;
            return Step::Nothing;
        }
        m_state = State::Swiping;
        m_direction = m_sum.x() > 0 ? 1 : -1;
    }
    m_progress = std::max(0.0, m_sum.x() * m_direction / distance);
    m_recent.append({ msecs, m_sum.x() });
    while (m_recent.size() > 2 && msecs - m_recent.first().first > 100)
        m_recent.removeFirst();
    return m_state == State::Swiping && m_recent.size() == 1 ? Step::Started : Step::Moved;
}

double SwipeTracker::speed() const
{
    if (m_recent.size() < 2)
        return 0;
    const auto &a = m_recent.first(), &b = m_recent.last();
    const qint64 ms = b.first - a.first;
    return ms > 0 ? (b.second - a.second) * m_direction / ms : 0;
}

SwipeTracker::Step SwipeTracker::end(qint64 msecs)
{
    Q_UNUSED(msecs)
    const bool was = m_state == State::Swiping;
    m_state = State::Idle;
    if (!was)
        return Step::Nothing;
    // Far enough, or a quick flick most of the way there.
    m_go = m_progress >= 1 || (m_progress >= flickShare && speed() >= flickSpeed);
    return Step::Done;
}

SwipeTracker::Step SwipeTracker::quiet()
{
    return end(m_lastAt);
}

void SwipeTracker::drop()
{
    if (m_state == State::Swiping || m_state == State::Deciding)
        m_state = State::Ignoring;
}

SwipeWatcher::SwipeWatcher(QObject *parent)
    : QObject(parent)
    , m_debug(qEnvironmentVariableIntValue("HERMOD_DEBUG_CONSOLE") == 1)
{
}

SwipeWatcher::~SwipeWatcher()
{
    if (m_window)
        m_window->removeEventFilter(this);
}

QObject *SwipeWatcher::window() const
{
    return m_window;
}

void SwipeWatcher::setWindow(QObject *window)
{
    auto *w = qobject_cast<QWindow *>(window);
    if (w == m_window)
        return;
    if (m_window)
        m_window->removeEventFilter(this);
    m_window = w;
    if (m_window)
        m_window->installEventFilter(this);
    emit windowChanged();
}

void SwipeWatcher::cancel()
{
    if (!m_tracker.active())
        return;
    m_tracker.drop();
    if (m_debug)
        qDebug().noquote() << "[swipe] the page keeps it";
    emit cancelled();
}

bool SwipeWatcher::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::Wheel && watched == m_window)
        wheel(static_cast<QWheelEvent *>(event));
    return false;      // the page has it too, always
}

void SwipeWatcher::wheel(QWheelEvent *e)
{
    if (m_debug && e->phase() != Qt::NoScrollPhase)
        qDebug().noquote() << "[swipe] wheel phase" << int(e->phase()) << "pixels" << e->pixelDelta() << "angle" << e->angleDelta()
                           << "inverted" << e->inverted() << "device" << (e->pointingDevice() ? e->pointingDevice()->name() : QString())
                           << int(e->pointingDevice() ? e->pointingDevice()->type() : QInputDevice::DeviceType::Unknown);
    if (!m_enabled || e->modifiers() != Qt::NoModifier)
        return;
    // Without pixels (an old touchpad driver), the angle in eighths of a degree.
    const QPointF pixels = !e->pixelDelta().isNull() ? QPointF(e->pixelDelta()) : QPointF(e->angleDelta()) / 8.0 * 2.0;
    const bool wasActive = m_tracker.active();
    const auto step = m_tracker.feed(int(e->phase()), pixels, e->timestamp());
    switch (step) {
    case SwipeTracker::Step::Started:
        if (m_debug)
            qDebug().noquote() << "[swipe] started" << (m_tracker.direction() > 0 ? "back" : "forward");
        emit started(e->position().x(), e->position().y(), m_tracker.direction());
        emit moved(m_tracker.progress());
        break;
    case SwipeTracker::Step::Moved:
        emit moved(m_tracker.progress());
        break;
    case SwipeTracker::Step::Done:
        if (m_debug)
            qDebug().noquote() << "[swipe] done at" << QString::number(m_tracker.progress(), 'f', 2) << (m_tracker.go() ? "go" : "no");
        emit finished(m_tracker.go());
        break;
    default:
        if (wasActive && !m_tracker.active())
            emit cancelled();
        break;
    }
    // A compositor that never says the fingers lifted: 400 ms of nothing ends it.
    if (m_tracker.active()) {
        if (m_quietTimer)
            killTimer(m_quietTimer);
        m_quietTimer = startTimer(400);
    }
}

void SwipeWatcher::timerEvent(QTimerEvent *event)
{
    if (event->timerId() != m_quietTimer)
        return;
    killTimer(m_quietTimer);
    m_quietTimer = 0;
    if (m_tracker.active() && m_tracker.quiet() == SwipeTracker::Step::Done) {
        if (m_debug)
            qDebug().noquote() << "[swipe] no end came; done at" << QString::number(m_tracker.progress(), 'f', 2);
        emit finished(m_tracker.go());
    }
}

void SwipeWatcher::sendWheel(const QPointF &at, const QPointF &pixels, int phase)
{
    static const QPointingDevice pad(QStringLiteral("made-up touchpad"), 4242, QInputDevice::DeviceType::TouchPad,
                                     QPointingDevice::PointerType::Finger,
                                     QInputDevice::Capability::Position | QInputDevice::Capability::Scroll | QInputDevice::Capability::PixelScroll,
                                     2, 0);
    static QElapsedTimer clock;
    if (!clock.isValid())
        clock.start();
    if (!m_window)
        return;
    QWheelEvent e(at, m_window->mapToGlobal(at), pixels.toPoint(), (pixels * 4).toPoint(), Qt::NoButton, Qt::NoModifier,
                  Qt::ScrollPhase(phase), false, Qt::MouseEventNotSynthesized, &pad);
    e.setTimestamp(ulong(clock.elapsed()));
    QGuiApplication::sendEvent(m_window, &e);
}

void SwipeWatcher::swipeForTest(qreal x, qreal y, qreal dx, qreal dy, int steps, int ms, qreal back, bool lift)
{
    // Steps on a timer, as a real touchpad's come: begin, the moves, the end.
    const QPointF at(x, y);
    const QPointF step = steps > 0 ? QPointF(dx, dy) / steps : QPointF();
    const int backSteps = back > 0 ? std::max(1, steps / 2) : 0;
    auto *timer = new QTimer(this);
    auto n = std::make_shared<int>(0);
    timer->setInterval(ms);
    connect(timer, &QTimer::timeout, this, [=]() {
        const int i = (*n)++;
        if (i == 0) {
            sendWheel(at, QPointF(), Qt::ScrollBegin);
        } else if (i <= steps) {
            sendWheel(at, step, Qt::ScrollUpdate);
        } else if (i <= steps + backSteps) {
            const QPointF dir = QPointF(dx, dy) / std::max(1e-9, std::hypot(dx, dy));
            sendWheel(at, -dir * (back / backSteps), Qt::ScrollUpdate);
        } else {
            if (lift)
                sendWheel(at, QPointF(), Qt::ScrollEnd);
            timer->stop();
            timer->deleteLater();
        }
    });
    timer->start();
}
