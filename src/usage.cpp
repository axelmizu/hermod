#include "usage.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSet>

#include <unistd.h>

namespace {

QByteArray readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

} // namespace

Usage::Usage(QObject *parent)
    : QObject(parent)
    , m_top(QCoreApplication::applicationPid())
{
    m_clock.start();
    const long tck = sysconf(_SC_CLK_TCK);
    if (tck > 0)
        m_ticksPerSecond = tck;
    const long page = sysconf(_SC_PAGESIZE);
    if (page > 0)
        m_pageSize = page;
}

Usage::Stat Usage::parseStat(const QByteArray &text)
{
    Stat s;
    const int close = text.lastIndexOf(')');
    if (close < 0)
        return s;
    // After the name: state ppid pgrp session tty_nr tpgid flags minflt cminflt majflt cmajflt utime stime ...
    const QList<QByteArray> f = text.mid(close + 1).simplified().split(' ');
    if (f.size() < 13)
        return s;
    bool okParent = false, okUser = false, okSystem = false;
    const qint64 parent = f.at(1).toLongLong(&okParent);
    const qint64 user = f.at(11).toLongLong(&okUser);
    const qint64 system = f.at(12).toLongLong(&okSystem);
    if (okParent)
        s.parent = parent;
    if (okUser && okSystem)
        s.ticks = user + system;
    return s;
}

qint64 Usage::parsePss(const QByteArray &text)
{
    for (const QByteArray &line : text.split('\n')) {
        if (!line.startsWith("Pss:"))
            continue;
        const QList<QByteArray> f = line.mid(4).simplified().split(' ');
        bool ok = false;
        const qint64 kb = f.value(0).toLongLong(&ok);
        return ok ? kb : -1;
    }
    return -1;
}

QString Usage::kindOf(const QStringList &args, QString *detail)
{
    QString type, sub;
    bool extension = false;
    for (const QString &a : args) {
        if (a.startsWith(QLatin1String("--type=")))
            type = a.mid(7);
        else if (a.startsWith(QLatin1String("--utility-sub-type=")))
            sub = a.mid(19);
        else if (a == QLatin1String("--extension-process"))
            extension = true;
    }
    if (detail) {
        const QString s = sub.toLower();
        *detail = s.startsWith(QLatin1String("network.")) ? QStringLiteral("network")
                : s.startsWith(QLatin1String("audio.")) ? QStringLiteral("audio")
                : s.startsWith(QLatin1String("storage.")) ? QStringLiteral("storage")
                : QString();
    }
    if (type.isEmpty())
        return QStringLiteral("browser");
    if (type == QLatin1String("renderer"))
        return extension ? QStringLiteral("extension") : QStringLiteral("renderer");
    if (type == QLatin1String("gpu-process"))
        return QStringLiteral("gpu");
    if (type == QLatin1String("utility") || type == QLatin1String("zygote"))
        return type;
    return QStringLiteral("other");
}

QVariantList Usage::sample()
{
    // Every process, with its parent and processor time.
    QHash<qint64, Stat> stats;
    const QStringList entries = QDir(m_root).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &e : entries) {
        bool ok = false;
        const qint64 pid = e.toLongLong(&ok);
        if (!ok)
            continue;
        const Stat s = parseStat(readAll(m_root + QLatin1Char('/') + e + QLatin1String("/stat")));
        if (s.parent >= 0)
            stats.insert(pid, s);
    }
    // Hermod's and the ones under it.
    QList<qint64> mine;
    if (stats.contains(m_top)) {
        QHash<qint64, QList<qint64>> children;
        for (auto it = stats.cbegin(); it != stats.cend(); ++it)
            children[it.value().parent].append(it.key());
        QList<qint64> todo{ m_top };
        QSet<qint64> seen;
        while (!todo.isEmpty()) {
            const qint64 pid = todo.takeFirst();
            if (seen.contains(pid))
                continue;
            seen.insert(pid);
            mine.append(pid);
            todo.append(children.value(pid));
        }
    }

    const qint64 now = m_testClock >= 0 ? m_testClock : m_clock.elapsed();
    const double seconds = m_lastAt >= 0 && now > m_lastAt ? (now - m_lastAt) / 1000.0 : 0;
    QHash<qint64, qint64> ticksNow;
    QVariantList out;
    for (const qint64 pid : std::as_const(mine)) {
        const QString dir = m_root + QLatin1Char('/') + QString::number(pid);
        const Stat s = stats.value(pid);
        // Chromium rewrites its processes' command lines as one line with
        // spaces; the switches looked at never hold spaces, so split at both.
        QByteArray cmdline = readAll(dir + QLatin1String("/cmdline"));
        cmdline.replace('\0', ' ');
        QStringList args;
        for (const QByteArray &a : cmdline.split(' '))
            if (!a.isEmpty())
                args.append(QString::fromLocal8Bit(a));
        QString detail;
        const QString kind = pid == m_top ? QStringLiteral("browser") : kindOf(args, &detail);
        qint64 memory = -1;
        const qint64 pss = parsePss(readAll(dir + QLatin1String("/smaps_rollup")));
        if (pss >= 0) {
            memory = pss * 1024;
        } else {
            // Without smaps_rollup: what's in memory (shared pages counted in full).
            const QList<QByteArray> f = readAll(dir + QLatin1String("/statm")).simplified().split(' ');
            bool ok = false;
            const qint64 pages = f.value(1).toLongLong(&ok);
            if (ok)
                memory = pages * m_pageSize;
        }
        double cpu = -1;
        if (s.ticks >= 0) {
            ticksNow.insert(pid, s.ticks);
            if (seconds > 0 && m_lastTicks.contains(pid))
                cpu = qMax(0.0, (s.ticks - m_lastTicks.value(pid)) * 100.0 / m_ticksPerSecond / seconds);
        }
        out.append(QVariantMap{
            { QStringLiteral("pid"), pid }, { QStringLiteral("parent"), s.parent },
            { QStringLiteral("kind"), kind }, { QStringLiteral("detail"), detail },
            { QStringLiteral("memory"), memory }, { QStringLiteral("cpu"), cpu } });
    }
    m_lastTicks = ticksNow;
    m_lastAt = now;
    return out;
}

QVariantMap Usage::system() const
{
    qint64 total = -1, available = -1;
    for (const QByteArray &line : readAll(m_root + QLatin1String("/meminfo")).split('\n')) {
        const QList<QByteArray> f = line.simplified().split(' ');
        if (f.size() < 2)
            continue;
        if (f.at(0) == "MemTotal:")
            total = f.at(1).toLongLong() * 1024;
        else if (f.at(0) == "MemAvailable:")
            available = f.at(1).toLongLong() * 1024;
    }
    return { { QStringLiteral("memory"), total }, { QStringLiteral("available"), available },
             { QStringLiteral("cores"), int(sysconf(_SC_NPROCESSORS_ONLN)) } };
}
