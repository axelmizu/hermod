// What's asked of ValkyrieOS's window manager for picture-in-picture, with a
// made-up one in a throwaway runtime folder.
#include "../src/pip.h"

#include <QDeadlineTimer>
#include <QFile>
#include <QGuiApplication>
#include <QLocalServer>
#include <QLocalSocket>
#include <QTemporaryDir>

#include <cstdio>

static int failures = 0;

static void check(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    failures += !ok;
}

static QString str(const char *s) { return QString::fromLatin1(s); }

static void write(const QString &path, const char *text)
{
    QFile f(path);
    if (f.open(QIODevice::WriteOnly))
        f.write(text);
}

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QTemporaryDir folder;
    qputenv("XDG_RUNTIME_DIR", folder.path().toLocal8Bit());
    QGuiApplication app(argc, argv);

    const QString name = Pip::windowName();
    const auto commands = [&](const char *list, bool *found) { return Pip::commands(QString::fromUtf8(list), name, found); };
    bool found = true;
    check(commands("", &found).isEmpty() && !found, "an empty list");
    check(commands("current\t1\nwindow\t1\t4\tfocused\torg.valkyrieos.Browser\tPicture-in-picture\n", &found).isEmpty() && !found,
          "a browser window with that title isn't it");
    check(commands("current\t1\nwindow\t1\t4\topen\torg.valkyrieos.Browser\tA page\n"
                   "window\t1\t9\tfocused\torg.valkyrieos.Browser.Pip\tPicture-in-picture\n", &found)
              == QStringList({ str("above 9"), str("all-workspaces 9") }) && found, "a new little window");
    check(commands("window\t1\t9\tfocused\torg.valkyrieos.Browser.Pip\tPicture-in-picture\nabove\t9\n"
                   "window\t2\t9\topen\torg.valkyrieos.Browser.Pip\tPicture-in-picture\nabove\t9\nall\t9\n", &found).isEmpty() && found,
          "already above, and on every workspace: nothing is switched off");
    check(commands("window\t1\t9\tfocused\torg.valkyrieos.Browser.Pip\tPicture-in-picture\nabove\t9\nabove\t4\nall\t4\n", &found)
              == QStringList({ str("all-workspaces 9") }), "only what is off");
    check(commands("window\t1\t9; quit\tfocused\torg.valkyrieos.Browser.Pip\tx\n", &found).isEmpty() && !found, "an id that isn't a number");

    // No window manager: nothing to do, and no harm.
    Pip pip;
    pip.keepAbove();

    QLocalServer odin;
    QStringList said;
    QObject::connect(&odin, &QLocalServer::newConnection, &odin, [&] {
        while (QLocalSocket *s = odin.nextPendingConnection()) {
            QObject::connect(s, &QLocalSocket::readyRead, s, [&said, s] { said += QString::fromUtf8(s->readAll()); });
            if (s->bytesAvailable())
                said += QString::fromUtf8(s->readAll());
        }
    });
    check(odin.listen(folder.filePath(str("odin.sock"))), "a made-up window manager listens");
    const QString list = folder.filePath(str("odin-workspaces"));
    write(list, "current\t1\nwindow\t1\t4\tfocused\torg.valkyrieos.Browser\tA page\n");
    const auto wait = [&](int ms, int lines) {
        const QDeadlineTimer until(ms);
        while (!until.hasExpired() && said.size() < lines)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    };
    pip.keepAbove();
    wait(350, 1);
    check(said.isEmpty(), "waits until the window is there");
    write(list, "current\t1\nwindow\t1\t4\topen\torg.valkyrieos.Browser\tA page\n"
                "window\t1\t12\tfocused\torg.valkyrieos.Browser.Pip\tPicture-in-picture\n");
    wait(3000, 2);
    wait(300, 3);
    said.sort();
    check(said == QStringList({ str("above 12\n"), str("all-workspaces 12\n") }), "asked once for each, a line each");

    return failures ? 1 : 0;
}
