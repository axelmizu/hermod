// Profiles (src/profiles.cpp) in a throwaway home: names and ids, which
// folders are whose, and that deleting one touches only its own.
#include "../src/profiles.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QLocalServer>
#include <QTemporaryDir>
#include <QTextStream>

static int failures = 0;

static QString s(const char *text) { return QString::fromUtf8(text); }

static void check(bool ok, const char *what, const QString &got = QString())
{
    QTextStream out(stdout);
    out << (ok ? "ok    " : "FAIL  ") << what;
    if (!ok && !got.isEmpty())
        out << "  (" << got << ")";
    out << Qt::endl;
    if (!ok)
        ++failures;
}

static void write(const QString &path)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    if (f.open(QIODevice::WriteOnly))
        f.write("made up");
}

int main(int argc, char **argv)
{
    QTemporaryDir home;
    const QString data = home.path() + s("/data"), config = home.path() + s("/config"), cache = home.path() + s("/cache");
    qputenv("HOME", home.path().toUtf8());
    qputenv("XDG_DATA_HOME", data.toUtf8());
    qputenv("XDG_CONFIG_HOME", config.toUtf8());
    qputenv("XDG_CACHE_HOME", cache.toUtf8());
    qputenv("TMPDIR", home.path().toUtf8()); // the sockets'
    QCoreApplication app(argc, argv);

    Profiles p;
    const auto ids = [&p] {
        QStringList out;
        for (const QVariant &v : p.list())
            out << v.toMap().value(s("id")).toString() + QLatin1Char('=') + v.toMap().value(s("name")).toString();
        return out.join(QLatin1Char(' '));
    };
    check(ids() == s("=Personal") && p.list().first().toMap().value(s("current")).toBool(), "one profile to begin with", ids());

    const QString work = p.add(s("  Work\n"), s("green")).value(s("id")).toString();
    check(work == s("work") && ids() == s("=Personal work=Work"), "a new one, its name tidied", ids());
    check(p.add(s("WORK"), s("")).contains(s("error")) && p.add(s("personal"), s("")).contains(s("error")), "no two with the same name");
    check(p.add(s(" \t "), s("")).contains(s("error")), "nor one without a name");
    const QString school = p.add(s("École & Uni"), s("")).value(s("id")).toString();
    check(Profiles::validId(school) && school.contains(s("uni")), "an id of plain letters", school);
    const QString greek = p.add(s("Δουλειά"), s("")).value(s("id")).toString();
    check(greek == s("profile"), "a name without Latin letters", greek);
    const QString sneaky = p.add(s("../../etc"), s("")).value(s("id")).toString();
    check(sneaky == s("etc"), "a name like a path stays a plain id", sneaky);
    const QString reserved = p.add(s("Default"), s("")).value(s("id")).toString();
    check(Profiles::validId(reserved) && reserved != s("default"), "\"default\" is the first one's word", reserved);
    for (const char *bad : { "", "..", "a/b", "-a", "a-", "A", "a b", "default" })
        check(!Profiles::validId(s(bad)), "not an id", s(bad));

    bool ok = false;
    check(Profiles::find(s("wOrK"), &ok) == work && ok, "found by name");
    check(Profiles::find(s("default"), &ok).isEmpty() && ok && Profiles::find(s("Personal"), &ok).isEmpty() && ok, "and the first one");
    Profiles::find(s("nobody"), &ok);
    check(!ok, "one that isn't there isn't");

    check(p.change(work, s("Job"), s("")).isEmpty() && ids().contains(s("work=Job")), "renamed, with the same id", ids());
    check(!p.change(work, s("Personal"), s("")).isEmpty(), "not to a name that's taken");
    check(p.change(work, s("Job"), s("amber")).isEmpty(), "its own name is no clash");
    check(p.change(QString(), s("Home"), s("")).isEmpty() && ids().startsWith(s("=Home")), "the first one can be renamed", ids());

    // Another process sees the same list.
    Profiles q(work);
    check(q.list().at(1).toMap().value(s("current")).toBool() && !q.list().first().toMap().value(s("current")).toBool(), "each knows which it is");

    // Links go to the one used last, while it runs.
    check(Profiles::forLinks().isEmpty(), "links: the first one");
    q.used();
    check(Profiles::forLinks().isEmpty(), "used last but closed: still the first one");
    {
        QLocalServer server;
        server.listen(Profiles::serverName(work));
        check(Profiles::isRunning(work) && Profiles::forLinks() == work, "used last and open: that one");
        check(!p.remove(work).isEmpty() && ids().contains(s("work=")), "an open one isn't deleted");
    }

    // Deleting takes its own folders and nothing else.
    const QStringList its { data + s("/valkyrieos/hermod-profile-work/passwords.sqlite"), cache + s("/valkyrieos/hermod-profile-work/x/y"),
                            config + s("/valkyrieos/hermod-profile-work.conf") };
    const QStringList notIts { data + s("/valkyrieos/hermod/passwords.sqlite"), config + s("/valkyrieos/hermod.conf"),
                               data + s("/valkyrieos/hermod-profile-etc/passwords.sqlite"), data + s("/valkyrieos/hermod-profile-work-2/x"),
                               home.path() + s("/elsewhere/file") };
    for (const QString &f : its + notIts)
        write(f);
    QFile::link(home.path() + s("/elsewhere"), data + s("/valkyrieos/hermod-profile-work/link"));
    const QString error = p.remove(work);
    check(error.isEmpty() && !ids().contains(s("work=")), "deleted", error);
    bool gone = true, kept = true;
    for (const QString &f : its)
        gone = gone && !QFile::exists(f);
    for (const QString &f : notIts)
        kept = kept && QFile::exists(f);
    check(gone, "with everything it kept");
    check(kept, "and nothing of the others, nor what a link in it points to");
    check(!p.remove(QString()).isEmpty() && !p.remove(s("../hermod")).isEmpty() && !p.remove(s("nobody")).isEmpty()
                  && QFile::exists(notIts.first()), "never the first one, a path, or one that isn't listed");
    check(p.add(s("Work 2"), s("")).value(s("id")).toString() != s("work-2"), "a new one never gets folders that are there already");

    QTextStream(stdout) << (failures ? "FAILED" : "all passed") << Qt::endl;
    return failures ? 1 : 0;
}
