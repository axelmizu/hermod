// What Hermod's processes use: memory and processor, for the "Memory and
// processor" page (qml/UsageView.qml). Reads /proc: Hermod's own process and
// every process under it (Chromium's pages, graphics, network and the rest).
#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QVariantList>

class Usage : public QObject
{
    Q_OBJECT
public:
    explicit Usage(QObject *parent = nullptr);

    // One map per process: pid, parent, kind ("browser", "renderer",
    // "extension", "gpu", "utility", "zygote" or "other"), detail (for a
    // utility: "network", "audio", "storage" or ""), memory in bytes
    // (proportional: memory shared between processes is split between them)
    // and cpu, the share of one processor core since the last sample, in
    // percent (-1 the first time a process is seen).
    Q_INVOKABLE QVariantList sample();
    // The computer's memory in bytes, and how much of it is free to use.
    Q_INVOKABLE QVariantMap system() const;

    // For tests: another /proc and another process to start from.
    void setProcRoot(const QString &root) { m_root = root; }
    void setTop(qint64 pid) { m_top = pid; }
    void setClockForTest(qint64 msecs) { m_testClock = msecs; }

    struct Stat {
        qint64 parent = -1;
        qint64 ticks = -1;      // processor time used, user and system together
    };
    // /proc/<pid>/stat; the name between the brackets may hold spaces and brackets.
    static Stat parseStat(const QByteArray &text);
    // kB of "Pss:" in /proc/<pid>/smaps_rollup, -1 if it's not there.
    static qint64 parsePss(const QByteArray &text);
    // From /proc/<pid>/cmdline, split at the NULs.
    static QString kindOf(const QStringList &args, QString *detail = nullptr);

private:
    QString m_root = QStringLiteral("/proc");
    qint64 m_top = 0;
    qint64 m_testClock = -1;
    QElapsedTimer m_clock;
    qint64 m_lastAt = -1;
    QHash<qint64, qint64> m_lastTicks;
    long m_ticksPerSecond = 100;
    long m_pageSize = 4096;
};
