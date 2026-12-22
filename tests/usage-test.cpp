// Reading what Hermod's processes use (src/usage.cpp), from a made-up /proc:
// which processes are Hermod's, what kind each is, memory and processor.

#include "../src/usage.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <cstdio>
#include <unistd.h>

static int failures = 0;

static void check(bool ok, const char *what)
{
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok)
        ++failures;
}

static void write(const QString &path, const QByteArray &data)
{
    QDir().mkpath(path.left(path.lastIndexOf(QLatin1Char('/'))));
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        check(false, "the made-up /proc can be written");
        return;
    }
    f.write(data);
}

// A process: its stat line, command line and memory.
static void process(const QString &root, qint64 pid, const QByteArray &name, qint64 parent, qint64 user, qint64 system,
                    const QStringList &args, qint64 pssKb)
{
    const QString dir = root + QLatin1Char('/') + QString::number(pid);
    write(dir + QStringLiteral("/stat"), QByteArray::number(pid) + " (" + name + ") S " + QByteArray::number(parent)
          + " 1 1 0 -1 4194304 100 0 0 0 " + QByteArray::number(user) + ' ' + QByteArray::number(system) + " 0 0 20 0 1 0\n");
    QByteArray cmd;
    for (const QString &a : args)
        cmd += a.toLocal8Bit() + '\0';
    write(dir + QStringLiteral("/cmdline"), cmd);
    if (pssKb >= 0)
        write(dir + QStringLiteral("/smaps_rollup"), "55d0c0000000-7ffd00000000 ---p 00000000 00:00 0 [rollup]\nRss:  999 kB\nPss:  "
              + QByteArray::number(pssKb) + " kB\nPss_Anon:  1 kB\n");
    else
        write(dir + QStringLiteral("/statm"), "50000 2500 300 10 0 900 0\n");
}

static QVariantMap find(const QVariantList &list, qint64 pid)
{
    for (const QVariant &v : list)
        if (v.toMap().value(QStringLiteral("pid")).toLongLong() == pid)
            return v.toMap();
    return {};
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    // The pieces.
    Usage::Stat s = Usage::parseStat("1234 (Web Content (x) 2) S 77 1 1 0 -1 0 0 0 0 0 150 50 0 0\n");
    check(s.parent == 77 && s.ticks == 200, "a stat line whose name holds spaces and brackets");
    s = Usage::parseStat("garbage");
    check(s.parent == -1 && s.ticks == -1, "a stat line that makes no sense gives nothing");
    check(Usage::parsePss("Rss: 10 kB\nPss:   2048 kB\n") == 2048, "Pss from smaps_rollup");
    check(Usage::parsePss("Rss: 10 kB\n") == -1, "no Pss line");
    QString detail;
    check(Usage::kindOf({ QStringLiteral("/usr/lib/qt6/QtWebEngineProcess"), QStringLiteral("--type=renderer") }) == QLatin1String("renderer"), "a page's process");
    check(Usage::kindOf({ QStringLiteral("x"), QStringLiteral("--type=renderer"), QStringLiteral("--extension-process") }) == QLatin1String("extension"), "an extension's process");
    check(Usage::kindOf({ QStringLiteral("x"), QStringLiteral("--type=gpu-process") }) == QLatin1String("gpu"), "graphics");
    check(Usage::kindOf({ QStringLiteral("x"), QStringLiteral("--type=utility"), QStringLiteral("--utility-sub-type=network.mojom.NetworkService") }, &detail)
          == QLatin1String("utility") && detail == QLatin1String("network"), "the network service");
    check(Usage::kindOf({ QStringLiteral("x"), QStringLiteral("--type=utility"), QStringLiteral("--utility-sub-type=audio.mojom.AudioService") }, &detail)
          == QLatin1String("utility") && detail == QLatin1String("audio"), "the sound service");
    check(Usage::kindOf({ QStringLiteral("x"), QStringLiteral("--type=zygote") }) == QLatin1String("zygote"), "the zygote");
    check(Usage::kindOf({ QStringLiteral("hermod") }) == QLatin1String("browser"), "no --type: the browser itself");
    check(Usage::kindOf({ QStringLiteral("x"), QStringLiteral("--type=ppapi") }) == QLatin1String("other"), "a kind not known");

    // A made-up /proc: Hermod (100) with graphics, network, a zygote and two
    // pages and an extension under the zygote; some other program (900) with
    // a child that has a renderer-looking command line; and junk.
    QTemporaryDir tmp;
    const QString root = tmp.path();
    const QStringList engine{ QStringLiteral("/usr/lib/qt6/libexec/QtWebEngineProcess") };
    process(root, 1, "systemd", 0, 10, 10, { QStringLiteral("/sbin/init") }, 4000);
    process(root, 100, "hermod", 1, 500, 100, { QStringLiteral("hermod") }, 200000);
    process(root, 101, "QtWebEnginePro", 100, 100, 20, engine + QStringList{ QStringLiteral("--type=gpu-process") }, 90000);
    process(root, 102, "QtWebEnginePro", 100, 10, 5, engine + QStringList{ QStringLiteral("--type=utility"), QStringLiteral("--utility-sub-type=network.mojom.NetworkService") }, 30000);
    process(root, 103, "QtWebEnginePro", 100, 1, 1, engine + QStringList{ QStringLiteral("--type=zygote") }, 8000);
    process(root, 110, "QtWebEnginePro", 103, 300, 30, engine + QStringList{ QStringLiteral("--type=renderer") }, 150000);
    process(root, 111, "QtWebEnginePro", 103, 0, 0, engine + QStringList{ QStringLiteral("--type=renderer") }, -1);
    process(root, 112, "QtWebEnginePro", 103, 20, 2, engine + QStringList{ QStringLiteral("--type=renderer"), QStringLiteral("--extension-process") }, 40000);
    // As Chromium leaves it: the whole command line as one string with spaces.
    process(root, 114, "QtWebEnginePro", 103, 3, 0, { QStringLiteral("/usr/lib/qt6/libexec/QtWebEngineProcess --type=renderer --extension-process --lang=en-US") }, 2000);
    process(root, 115, "QtWebEnginePro", 103, 3, 0, { QStringLiteral("/usr/lib/qt6/libexec/QtWebEngineProcess --type=renderer --lang=en-US") }, 2000);
    process(root, 900, "other", 1, 5, 5, { QStringLiteral("other") }, 1000);
    process(root, 901, "other child", 900, 5, 5, engine + QStringList{ QStringLiteral("--type=renderer") }, 1000);
    QDir().mkpath(root + QStringLiteral("/self"));
    QDir().mkpath(root + QStringLiteral("/sys"));
    write(root + QStringLiteral("/meminfo"), "MemTotal:       16000000 kB\nMemFree:         1000000 kB\nMemAvailable:    8000000 kB\n");

    Usage usage;
    usage.setProcRoot(root);
    usage.setTop(100);
    usage.setClockForTest(1000);
    QVariantList first = usage.sample();
    check(first.size() == 9, "Hermod's 9 processes, none of the others");
    check(find(first, 114).value(QStringLiteral("kind")) == QLatin1String("extension") && find(first, 115).value(QStringLiteral("kind")) == QLatin1String("renderer"),
          "command lines rewritten as one string with spaces");
    check(find(first, 900).isEmpty() && find(first, 901).isEmpty() && find(first, 1).isEmpty(), "another program's processes aren't counted");
    check(find(first, 100).value(QStringLiteral("kind")) == QLatin1String("browser"), "Hermod itself");
    check(find(first, 101).value(QStringLiteral("kind")) == QLatin1String("gpu"), "graphics found");
    check(find(first, 102).value(QStringLiteral("detail")) == QLatin1String("network"), "network found");
    check(find(first, 110).value(QStringLiteral("kind")) == QLatin1String("renderer") && find(first, 110).value(QStringLiteral("parent")).toLongLong() == 103,
          "a page under the zygote");
    check(find(first, 112).value(QStringLiteral("kind")) == QLatin1String("extension"), "the extension under the zygote");
    check(find(first, 110).value(QStringLiteral("memory")).toLongLong() == 150000LL * 1024, "memory from Pss");
    check(find(first, 111).value(QStringLiteral("memory")).toLongLong() == 2500LL * sysconf(_SC_PAGESIZE), "without smaps_rollup: resident pages from statm");
    check(find(first, 110).value(QStringLiteral("cpu")).toDouble() < 0, "the first sample has no processor share yet");

    // Two seconds on: the page used 1 second of processor time, graphics half.
    const long hz = sysconf(_SC_CLK_TCK);
    process(root, 110, "QtWebEnginePro", 103, 300 + hz, 30, engine + QStringList{ QStringLiteral("--type=renderer") }, 150000);
    process(root, 101, "QtWebEnginePro", 100, 100 + hz / 2, 20, engine + QStringList{ QStringLiteral("--type=gpu-process") }, 90000);
    // A page that went away, and a new one.
    QDir(root + QStringLiteral("/111")).removeRecursively();
    process(root, 113, "QtWebEnginePro", 103, 7, 0, engine + QStringList{ QStringLiteral("--type=renderer") }, 1000);
    usage.setClockForTest(3000);
    QVariantList second = usage.sample();
    const double page = find(second, 110).value(QStringLiteral("cpu")).toDouble();
    const double gpu = find(second, 101).value(QStringLiteral("cpu")).toDouble();
    check(page > 49.9 && page < 50.1, "1 second in 2: 50% of a core");
    check(gpu > 24.9 && gpu < 25.1, "half a second in 2: 25%");
    check(find(second, 102).value(QStringLiteral("cpu")).toDouble() == 0, "no time used: 0%");
    check(find(second, 111).isEmpty(), "a process that ended is gone");
    check(find(second, 113).value(QStringLiteral("cpu")).toDouble() < 0, "a new process has no share in its first sample");

    // Hermod not there (a wrong pid): nothing, and no crash.
    usage.setTop(4242);
    check(usage.sample().isEmpty(), "no Hermod process: an empty list");

    const QVariantMap sys = usage.system();
    check(sys.value(QStringLiteral("memory")).toLongLong() == 16000000LL * 1024 && sys.value(QStringLiteral("available")).toLongLong() == 8000000LL * 1024,
          "the computer's memory from meminfo");

    // And the real /proc: this test's own process is found, with memory.
    Usage real;
    const QVariantList mine = real.sample();
    const QVariantMap self = find(mine, QCoreApplication::applicationPid());
    check(!self.isEmpty() && self.value(QStringLiteral("memory")).toLongLong() > 0, "the real /proc: this process, with its memory");

    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
