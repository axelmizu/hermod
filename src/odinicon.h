#pragma once

#include <QByteArray>
#include <QString>

// Odin, ValkyrieOS's desktop, cuts a program off as it opens its first window
// if the program sets a window icon the way Qt 6.12 does (the icon object
// first, then its picture), a fault in the toolkit Odin is made with. Hermod
// tells Qt to leave that part of Wayland (xdg_toplevel_icon_manager_v1) out
// there; the icon still comes from Hermod's desktop file.
namespace OdinIcon {

inline constexpr const char *interfaceName = "xdg_toplevel_icon_manager_v1";

// QT_WAYLAND_DISABLED_INTERFACES (names split by commas) with the window icon's
// added, keeping what was in it.
QByteArray disabledInterfaces(const QByteArray &current);

// Whether Odin is the desktop: the file it writes its version to, or its
// control socket, is in the runtime folder. Odin writes the version as it
// opens its display, before any program can connect, nested or not; only
// a session of its own has the socket (src/pip.cpp looks for that).
bool onOdin(const QString &runtimeFolder);

// Both, before the QGuiApplication is made. True if it changed the variable.
bool apply();

} // namespace OdinIcon
