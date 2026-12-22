#include "filechooser.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QUrl>
#include <QWindow>

namespace {

constexpr char portalName[] = "org.freedesktop.portal.Desktop";
constexpr char portalPath[] = "/org/freedesktop/portal/desktop";
constexpr char chooserInterface[] = "org.freedesktop.portal.FileChooser";
constexpr char requestInterface[] = "org.freedesktop.portal.Request";

bool debug() { return qEnvironmentVariableIntValue("HERMOD_DEBUG_CONSOLE") > 0; }

} // namespace

// The portal's filter: a name and patterns, each (0, glob) or (1, MIME type).
struct PortalPattern {
    uint kind = 0;
    QString pattern;
};
struct PortalFilter {
    QString name;
    QList<PortalPattern> patterns;
};
Q_DECLARE_METATYPE(PortalPattern)
Q_DECLARE_METATYPE(PortalFilter)

QDBusArgument &operator<<(QDBusArgument &argument, const PortalPattern &p)
{
    argument.beginStructure();
    argument << p.kind << p.pattern;
    argument.endStructure();
    return argument;
}
const QDBusArgument &operator>>(const QDBusArgument &argument, PortalPattern &p)
{
    argument.beginStructure();
    argument >> p.kind >> p.pattern;
    argument.endStructure();
    return argument;
}
QDBusArgument &operator<<(QDBusArgument &argument, const PortalFilter &f)
{
    argument.beginStructure();
    argument << f.name << f.patterns;
    argument.endStructure();
    return argument;
}
const QDBusArgument &operator>>(const QDBusArgument &argument, PortalFilter &f)
{
    argument.beginStructure();
    argument >> f.name >> f.patterns;
    argument.endStructure();
    return argument;
}

FileChooser::FileChooser(QObject *parent)
    : QObject(parent)
{
    qDBusRegisterMetaType<PortalPattern>();
    qDBusRegisterMetaType<QList<PortalPattern>>();
    qDBusRegisterMetaType<PortalFilter>();
    qDBusRegisterMetaType<QList<PortalFilter>>();
}

bool FileChooser::usable() const
{
    return !m_broken && qEnvironmentVariable("HERMOD_FILE_DIALOG") != QLatin1String("qt")
            && QDBusConnection::sessionBus().isConnected();
}

QList<FileChooser::Filter> FileChooser::parseFilters(const QStringList &qtFilters)
{
    static const QRegularExpression form(QStringLiteral("^(.*?)\\s*\\(([^()]*)\\)\\s*$"));
    QList<Filter> out;
    for (const QString &line : qtFilters) {
        const QRegularExpressionMatch m = form.match(line);
        Filter f;
        if (m.hasMatch()) {
            f.name = m.captured(1).trimmed();
            f.patterns = m.captured(2).split(QLatin1Char(' '), Qt::SkipEmptyParts);
        } else {
            f.patterns = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        }
        if (f.name.isEmpty())
            f.name = f.patterns.join(QLatin1String(", "));
        if (!f.patterns.isEmpty())
            out << f;
    }
    return out;
}

QString FileChooser::requestPath(const QString &uniqueName, const QString &token)
{
    QString sender = uniqueName;
    if (sender.startsWith(QLatin1Char(':')))
        sender.remove(0, 1);
    sender.replace(QLatin1Char('.'), QLatin1Char('_'));
    return QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token);
}

void FileChooser::listen(const QString &path, int request)
{
    m_pending.insert(path, request);
    QDBusConnection::sessionBus().connect(QString(), path, QLatin1String(requestInterface), QStringLiteral("Response"),
                                          this, SLOT(response(uint, QVariantMap)));
}

void FileChooser::forget(const QString &path)
{
    m_pending.remove(path);
    QDBusConnection::sessionBus().disconnect(QString(), path, QLatin1String(requestInterface), QStringLiteral("Response"),
                                             this, SLOT(response(uint, QVariantMap)));
}

int FileChooser::ask(QObject *window, const QVariantMap &options)
{
    const int request = m_next++;
    const QString mode = options.value(QStringLiteral("mode"), QStringLiteral("open")).toString();
    const bool save = mode == QLatin1String("save");
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!usable()) {
        QMetaObject::invokeMethod(this, [this, request] { emit unavailable(request); }, Qt::QueuedConnection);
        return request;
    }

    // Which window it belongs to; the portal has no way to know a Wayland
    // window from outside without xdg-foreign, which Qt keeps to itself.
    QString parent;
    if (auto *w = qobject_cast<QWindow *>(window); w && QGuiApplication::platformName() == QLatin1String("xcb"))
        parent = QStringLiteral("x11:%1").arg(w->winId(), 0, 16);

    const QString token = QStringLiteral("hermod%1").arg(QRandomGenerator::global()->generate());
    QVariantMap portalOptions { { QStringLiteral("handle_token"), token }, { QStringLiteral("modal"), true } };
    if (mode == QLatin1String("openMany"))
        portalOptions.insert(QStringLiteral("multiple"), true);
    if (mode == QLatin1String("folder"))
        portalOptions.insert(QStringLiteral("directory"), true);
    const QString name = options.value(QStringLiteral("name")).toString();
    if (save && !name.isEmpty())
        portalOptions.insert(QStringLiteral("current_name"), name);
    QString folder = options.value(QStringLiteral("folder")).toString();
    if (folder.startsWith(QLatin1String("file:")))
        folder = QUrl(folder).toLocalFile();
    if (QDir::isAbsolutePath(folder) && QDir(folder).exists())
        portalOptions.insert(QStringLiteral("current_folder"), QFile::encodeName(folder) + '\0');
    QList<PortalFilter> filters;
    for (const Filter &f : parseFilters(options.value(QStringLiteral("filters")).toStringList())) {
        PortalFilter pf { f.name, {} };
        for (const QString &p : f.patterns)
            pf.patterns << PortalPattern { 0, p };
        filters << pf;
    }
    if (!filters.isEmpty() && mode != QLatin1String("folder")) {
        portalOptions.insert(QStringLiteral("filters"), QVariant::fromValue(filters));
        portalOptions.insert(QStringLiteral("current_filter"), QVariant::fromValue(filters.first()));
    }

    // Listened to before asking, so a quick answer isn't missed.
    const QString expected = requestPath(bus.baseService(), token);
    listen(expected, request);
    QDBusMessage call = QDBusMessage::createMethodCall(QLatin1String(portalName), QLatin1String(portalPath),
                                                       QLatin1String(chooserInterface),
                                                       save ? QStringLiteral("SaveFile") : QStringLiteral("OpenFile"));
    call << parent << options.value(QStringLiteral("title")).toString() << portalOptions;
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, expected, request, mode] {
        watcher->deleteLater();
        const QDBusPendingReply<QDBusObjectPath> reply = *watcher;
        if (reply.isError()) {
            // No portal, or one without a file chooser: Qt's dialog from now on.
            if (debug())
                qInfo().noquote() << "[files] no portal file chooser:" << reply.error().name() << reply.error().message();
            forget(expected);
            m_broken = true;
            emit unavailable(request);
            return;
        }
        const QString handle = reply.value().path();
        if (debug())
            qInfo().noquote() << "[files] asked the portal:" << mode << handle;
        // Portals before 0.9 made up their own path.
        if (handle != expected && m_pending.contains(expected)) {
            forget(expected);
            listen(handle, request);
        }
    });
    return request;
}

void FileChooser::response(uint code, const QVariantMap &results)
{
    const QString path = message().path();
    if (!m_pending.contains(path))
        return;
    const int request = m_pending.value(path);
    forget(path);
    if (debug())
        qInfo().noquote() << "[files] portal answered" << code << results.value(QStringLiteral("uris")).toStringList();
    if (code == 0)
        emit chosen(request, results.value(QStringLiteral("uris")).toStringList());
    else if (code == 1)
        emit cancelled(request);
    else
        emit unavailable(request);
}
