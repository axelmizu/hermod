// Picture-in-picture, the desktop's side: the little window's own name, and
// staying above the other windows. The page's side is data/pip.js (through
// PipPage.qml), the window itself PipWindow.qml.
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>

class Pip : public QObject
{
    Q_OBJECT

public:
    explicit Pip(QObject *parent = nullptr);

    // The page's side, data/pip.js.
    Q_INVOKABLE QString script() const;
    // Windows made from now on are little windows (true) or Hermod's own.
    // They go by another name because desktops keep sizes, icons and rules
    // for each name: a new browser window must not open as small as a video.
    Q_INVOKABLE void nameWindows(bool little) const;
    // Keeps the little window above the others and on every workspace.
    // Wayland has no way for a program to ask for that, so this asks
    // ValkyrieOS's window manager over its own control socket; elsewhere it
    // is the window's StaysOnTop flag (X11) or the desktop's own menu.
    Q_INVOKABLE void keepAbove();

    static QString windowName();
    // What to tell the window manager, given its list of windows ("" : the
    // window isn't there yet). Its commands switch, so only what is off.
    static QStringList commands(const QString &windows, const QString &name, bool *found);

private:
    void ask();

    QTimer m_again;
    int m_tries = 0;
};
