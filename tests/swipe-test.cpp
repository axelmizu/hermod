// Swiping to go back and forward (src/swipe.cpp): made-up touchpad movements,
// slow and fast, taken back, up and down, and a mouse wheel.

#include "../src/swipe.h"

#include <QCoreApplication>
#include <cstdio>

static int failures = 0;

static void check(bool ok, const char *what)
{
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok)
        ++failures;
}

struct Run {
    bool started = false;
    bool done = false;
    bool go = false;
    int direction = 0;
    double most = 0;
};

// A movement: begin, steps of (dx, dy) every ms, then an end (or not).
static Run move(SwipeTracker &t, double dx, double dy, int steps, int ms, double backBy = 0, int backSteps = 0, bool lift = true)
{
    Run r;
    qint64 now = 1000;
    auto take = [&](SwipeTracker::Step s) {
        if (s == SwipeTracker::Step::Started) {
            r.started = true;
            r.direction = t.direction();
        }
        if (s == SwipeTracker::Step::Done) {
            r.done = true;
            r.go = t.go();
        }
        r.most = std::max(r.most, t.progress());
    };
    take(t.feed(Qt::ScrollBegin, QPointF(), now));
    for (int i = 0; i < steps; ++i)
        take(t.feed(Qt::ScrollUpdate, QPointF(dx, dy), now += ms));
    for (int i = 0; i < backSteps; ++i)
        take(t.feed(Qt::ScrollUpdate, QPointF(-backBy / backSteps, 0), now += ms));
    if (lift)
        take(t.feed(Qt::ScrollEnd, QPointF(), now += ms));
    return r;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    SwipeTracker t;

    Run r = move(t, 10, 0.5, 30, 16);
    check(r.started && r.direction == 1, "slow, sideways to the right (scrolling left): back");
    check(r.done && r.go, "300 px: far enough, it goes back");

    r = move(t, -10, 0, 30, 16);
    check(r.started && r.direction == -1 && r.go, "the other way: forward");

    r = move(t, 25, 0, 4, 8);
    check(r.started && r.go, "a quick flick of 100 px in 32 ms goes");

    r = move(t, 4, 0, 25, 40);
    check(r.started && !r.go, "100 px slowly, over a second: not far enough, nothing");

    r = move(t, 12, 0, 25, 16, 260, 13);
    check(r.started && r.most >= 1 && !r.go, "far enough, then taken back before lifting: nothing");

    r = move(t, 12, 0, 25, 16, 50, 3);
    check(r.go, "taken back a little (300 px, then 50 back) but still past the line: it goes");

    r = move(t, 0.5, 12, 30, 16);
    check(!r.started && !r.done, "scrolling down is never a swipe");

    r = move(t, 1, 3, 4, 16);
    r = move(t, 8, 8, 20, 16);
    check(!r.started, "diagonal, as much down as sideways: not a swipe");

    // Down first, then sideways in the same gesture: it stays a scroll.
    {
        SwipeTracker s;
        s.feed(Qt::ScrollBegin, QPointF(), 0);
        for (int i = 1; i <= 5; ++i)
            s.feed(Qt::ScrollUpdate, QPointF(0, 10), i * 16);
        bool started = false;
        for (int i = 6; i <= 40; ++i)
            started = (s.feed(Qt::ScrollUpdate, QPointF(15, 0), i * 16) == SwipeTracker::Step::Started) || started;
        check(!started && s.feed(Qt::ScrollEnd, QPointF(), 700) == SwipeTracker::Step::Nothing, "a scroll down that turns sideways stays a scroll");
    }

    // A mouse wheel (no phases) and the system's gliding on (momentum) are never swipes.
    check(t.feed(Qt::NoScrollPhase, QPointF(120, 0), 10) == SwipeTracker::Step::Nothing && !t.active(), "a mouse wheel tilted sideways: nothing");
    t.feed(Qt::ScrollBegin, QPointF(), 0);
    t.feed(Qt::ScrollUpdate, QPointF(20, 0), 16);
    check(t.feed(Qt::ScrollMomentum, QPointF(50, 0), 32) == SwipeTracker::Step::Nothing, "momentum after lifting is left alone");
    t.feed(Qt::ScrollEnd, QPointF(), 48);

    // The page keeps it (it scrolls sideways itself): dropped, no going anywhere.
    t.feed(Qt::ScrollBegin, QPointF(), 0);
    check(t.feed(Qt::ScrollUpdate, QPointF(20, 0), 16) == SwipeTracker::Step::Started, "started");
    t.drop();
    bool any = false;
    for (int i = 2; i < 30; ++i)
        any = (t.feed(Qt::ScrollUpdate, QPointF(20, 0), i * 16) != SwipeTracker::Step::Nothing) || any;
    check(!any && t.feed(Qt::ScrollEnd, QPointF(), 500) == SwipeTracker::Step::Nothing, "dropped for the page: nothing more, no going back");
    r = move(t, 10, 0, 30, 16);
    check(r.started && r.go, "and the next swipe works again");

    // No end ever comes (a compositor that doesn't say the fingers lifted).
    r = move(t, 10, 0, 30, 16, 0, 0, false);
    check(r.started && !r.done && t.active(), "no end yet: still swiping");
    check(t.quiet() == SwipeTracker::Step::Done && t.go() && !t.active(), "quiet for a while: done, and it goes");
    r = move(t, 3, 0, 30, 16, 0, 0, false);
    check(t.quiet() == SwipeTracker::Step::Done && !t.go(), "quiet, not far enough: nothing");

    // Without a begin (some drivers start with updates): it still works.
    {
        SwipeTracker s;
        bool started = false;
        for (int i = 1; i <= 30; ++i)
            started = (s.feed(Qt::ScrollUpdate, QPointF(10, 0), i * 16) == SwipeTracker::Step::Started) || started;
        check(started && s.feed(Qt::ScrollEnd, QPointF(), 600) == SwipeTracker::Step::Done && s.go(), "updates with no begin");
    }

    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
