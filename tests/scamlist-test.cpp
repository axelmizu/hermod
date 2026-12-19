// Looking hosts up in the lists of scam and malware sites, with made-up
// lists, and the file of well-known sites as it's shipped.
#include "../src/scamlist.h"

#include <QCoreApplication>
#include <QFile>

#include <cstdio>

static int failures = 0;
static void is(ScamList::Kind got, ScamList::Kind want, const char *what)
{
    if (got != want) {
        ++failures;
        std::printf("FAIL %s: %d, not %d\n", what, got, want);
    }
}
#define FIND(list, host, want) is(list.find(QStringLiteral(host)), ScamList::want, host)
static void check(bool ok, const char *what)
{
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what);
    }
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    ScamList list;
    list.setWellKnown("# a comment\nhosting.example  # pages of others\n*.bigshop.example\n");
    check(list.add("# Title: made up\n\n  Evil.Example \r\nwww.fake-bank.co.uk\nscam.hosting.example\nhosting.example\n"
                   "help.bigshop.example\nbigshop.example\n10.20.30.40\nxn--bcher-kva.example\nsomebody.github.io\n"
                   "www.github.io\n<html>\nnot a host\nnodots\n..\nhttp://evil2.example/x\n", ScamList::Scam) == 10,
          "10 hosts in the scam list");
    list.add("files.loader.example\nevil.example", ScamList::Malware);
    list.finish();

    FIND(list, "evil.example", Malware); // in both: the worse one
    FIND(list, "login.evil.example", Malware);
    FIND(list, "EVIL.example.", Malware);
    FIND(list, "notevil.example", None);
    FIND(list, "evil.example.org", None);
    FIND(list, "fake-bank.co.uk", Scam);
    FIND(list, "www.fake-bank.co.uk", Scam);
    FIND(list, "secure.fake-bank.co.uk", Scam);
    FIND(list, "bank.co.uk", None);
    FIND(list, "co.uk", None);
    FIND(list, "files.loader.example", Malware);
    FIND(list, "loader.example", None);
    // A hosting service isn't flagged, its customer's page is.
    FIND(list, "hosting.example", None);
    FIND(list, "www.hosting.example", None);
    FIND(list, "fine.hosting.example", None);
    FIND(list, "scam.hosting.example", Scam);
    FIND(list, "a.scam.hosting.example", Scam);
    // A company's own site, with everything under it.
    FIND(list, "bigshop.example", None);
    FIND(list, "help.bigshop.example", None);
    FIND(list, "notbigshop.example", None);
    // Addresses match whole; names in other alphabets in either spelling.
    FIND(list, "10.20.30.40", Scam);
    FIND(list, "30.40", None);
    FIND(list, "11.20.30.40", None);
    FIND(list, "xn--bcher-kva.example", Scam);
    FIND(list, "shop.xn--bcher-kva.example", Scam);
    // Everybody's own site under a shared name.
    FIND(list, "somebody.github.io", Scam);
    FIND(list, "else.github.io", None);
    FIND(list, "github.io", None);
    FIND(list, "www.github.io", Scam);
    FIND(list, "", None);
    FIND(list, "localhost", None);

    // The file that's shipped: every line a host, and what it's there for.
    QFile known(QStringLiteral(":/scam/wellknown.txt"));
    check(known.open(QIODevice::ReadOnly), "wellknown.txt is built in");
    const QByteArray text = known.readAll();
    int lines = 0;
    for (QByteArray line : text.split('\n')) {
        line = line.left(line.indexOf('#') < 0 ? line.size() : line.indexOf('#')).trimmed();
        if (line.isEmpty())
            continue;
        ++lines;
        const QString host = QString::fromLatin1(line.startsWith("*.") ? line.mid(2) : line);
        check(ScamList::normal(host) == host, line.constData());
    }
    check(lines > 100, "more than 100 well-known sites");
    ScamList real;
    real.setWellKnown(text);
    real.add("google.com\nsites.google.com\nweebly.com\nbank-login.weebly.com\ngravatar.com\n", ScamList::Scam);
    real.finish();
    FIND(real, "sites.google.com", None);
    FIND(real, "www.google.com", None);
    FIND(real, "weebly.com", None);
    FIND(real, "www.weebly.com", None);
    FIND(real, "bank-login.weebly.com", Scam);
    FIND(real, "gravatar.com", None);

    // The real lists, when their folder is given: how long reading takes.
    if (argc > 1) {
        ScamList big;
        big.setWellKnown(text);
        for (const char *name : { "phishing", "malware" }) {
            QFile f(QString::fromLocal8Bit(argv[1]) + QLatin1Char('/') + QLatin1String(name) + QStringLiteral(".txt"));
            check(f.open(QIODevice::ReadOnly), "the real list opens");
            big.add(f.readAll(), qstrcmp(name, "malware") == 0 ? ScamList::Malware : ScamList::Scam);
        }
        big.finish();
        std::printf("%d hosts\n", big.size());
        QFile hosts(QString::fromLocal8Bit(argv[1]) + QStringLiteral("/visit.txt"));
        if (hosts.open(QIODevice::ReadOnly)) {
            const QList<QByteArray> all = hosts.readAll().split('\n');
            for (const QByteArray &h : all)
                if (!h.isEmpty() && big.find(QString::fromLatin1(h)) != ScamList::None)
                    std::printf("flagged %s\n", h.constData());
        }
    }
    std::printf(failures ? "%d failed\n" : "all good\n", failures);
    return failures ? 1 : 0;
}
