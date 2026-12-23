#include "odinicon.h"

#include <QFile>
#include <QList>

QByteArray OdinIcon::disabledInterfaces(const QByteArray &current)
{
    const QByteArray name(interfaceName);
    const QList<QByteArray> names = current.split(',');
    for (const QByteArray &one : names) {
        if (one.trimmed() == name)
            return current;
    }
    const QByteArray kept = current.trimmed();
    if (kept.isEmpty())
        return name;
    return kept + (kept.endsWith(',') ? QByteArray() : QByteArray(",")) + name;
}

bool OdinIcon::onOdin(const QString &runtimeFolder)
{
    if (runtimeFolder.isEmpty())
        return false;
    return QFile::exists(runtimeFolder + QStringLiteral("/odin-version"))
        || QFile::exists(runtimeFolder + QStringLiteral("/odin.sock"));
}

bool OdinIcon::apply()
{
    if (!onOdin(qEnvironmentVariable("XDG_RUNTIME_DIR")))
        return false;
    const QByteArray before = qgetenv("QT_WAYLAND_DISABLED_INTERFACES");
    const QByteArray after = disabledInterfaces(before);
    if (after == before)
        return false;
    qputenv("QT_WAYLAND_DISABLED_INTERFACES", after);
    return true;
}
