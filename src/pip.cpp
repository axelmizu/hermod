#include "pip.h"

#include <QFile>
#include <QGuiApplication>
#include <QLocalSocket>

namespace {

QString str(const char *s) { return QString::fromLatin1(s); }

// Where odin-wm, ValkyrieOS's window manager, lists its windows and listens
// (valkyrie-core/src/odin.rs). The folder is the user's alone.
QString runtimeFile(const char *name)
{
    const QString folder = qEnvironmentVariable("XDG_RUNTIME_DIR");
    return folder.isEmpty() ? QString() : folder + QLatin1Char('/') + str(name);
}

} // namespace

Pip::Pip(QObject *parent) : QObject(parent)
{
    m_again.setInterval(100);
    connect(&m_again, &QTimer::timeout, this, &Pip::ask);
}

QString Pip::windowName() { return str("org.valkyrieos.Browser.Pip"); }

QString Pip::script() const
{
    static const QString script = [] {
        QFile f(str(":/pip/pip.js"));
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    }();
    return script;
}

void Pip::nameWindows(bool little) const
{
    QGuiApplication::setDesktopFileName(little ? windowName() : str("org.valkyrieos.Browser"));
}

// The list has a line "window, workspace, id, state, name, title" for each
// window (several for one on every workspace), then "above, id" and "all, id"
// for what is switched on, all between tabs.
QStringList Pip::commands(const QString &windows, const QString &name, bool *found)
{
    QStringList ids, above, all;
    for (const QString &line : windows.split(QLatin1Char('\n'))) {
        const QStringList parts = line.split(QLatin1Char('\t'));
        if (parts.size() >= 5 && parts[0] == str("window") && parts[4] == name) {
            bool number = false;
            parts[2].toUInt(&number);
            if (number && !ids.contains(parts[2]))
                ids += parts[2];
        } else if (parts.size() == 2 && parts[0] == str("above")) {
            above += parts[1];
        } else if (parts.size() == 2 && parts[0] == str("all")) {
            all += parts[1];
        }
    }
    *found = !ids.isEmpty();
    QStringList out;
    for (const QString &id : std::as_const(ids)) {
        if (!above.contains(id))
            out += str("above ") + id;
        if (!all.contains(id))
            out += str("all-workspaces ") + id;
    }
    return out;
}

void Pip::keepAbove()
{
    m_tries = 0;
    if (QFile::exists(runtimeFile("odin.sock")))
        m_again.start();
}

// The window is listed once it has drawn something, so a few tries.
void Pip::ask()
{
    if (++m_tries > 50) {
        m_again.stop();
        return;
    }
    QFile list(runtimeFile("odin-workspaces"));
    if (!list.open(QIODevice::ReadOnly))
        return;
    bool found = false;
    const QStringList wanted = commands(QString::fromUtf8(list.readAll()), windowName(), &found);
    if (!found)
        return;
    m_again.stop();
    // One command a connection, as the desktop's own programs do.
    for (const QString &command : wanted) {
        auto *socket = new QLocalSocket(this);
        connect(socket, &QLocalSocket::connected, socket, [socket, command] {
            socket->write(command.toLatin1() + '\n');
            socket->disconnectFromServer();
        });
        connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
        connect(socket, &QLocalSocket::errorOccurred, socket, &QObject::deleteLater);
        socket->connectToServer(runtimeFile("odin.sock"), QIODevice::WriteOnly);
    }
}
