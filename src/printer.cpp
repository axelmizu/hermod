#include "printer.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusUnixFileDescriptor>
#include <QDir>
#include <QFile>
#include <QPageSize>
#include <QSizeF>
#include <QStandardPaths>

namespace {

const QString portal = QStringLiteral("org.freedesktop.portal.Desktop");
const QString portalPath = QStringLiteral("/org/freedesktop/portal/desktop");

// A dictionary inside a D-Bus reply arrives still marshalled.
QVariantMap toMap(const QVariant &v)
{
    if (v.canConvert<QDBusArgument>())
        return qdbus_cast<QVariantMap>(v.value<QDBusArgument>());
    return v.toMap();
}

} // namespace

void PortalResponse::response(uint code, const QVariantMap &results)
{
    auto f = std::move(then);
    deleteLater();
    if (f)
        f(code, results);
}

Printer::Printer(QObject *parent)
    : QObject(parent)
{
    m_dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/print");
    QDir(m_dir).removeRecursively();
}

Printer::~Printer()
{
    QDir(m_dir).removeRecursively();
}

int Printer::pageSizeId(const QVariantMap &setup)
{
    const double width = setup.value(QStringLiteral("Width")).toDouble();
    const double height = setup.value(QStringLiteral("Height")).toDouble();
    if (width > 0 && height > 0) {
        const QPageSize size(QSizeF(width, height), QPageSize::Millimeter, QString(), QPageSize::FuzzyMatch);
        if (size.id() != QPageSize::Custom)
            return size.id();
    }
    const QString ppd = setup.value(QStringLiteral("PPDName")).toString();
    for (int id = 0; id < QPageSize::LastPageSize && !ppd.isEmpty(); ++id)
        if (QPageSize::key(QPageSize::PageSizeId(id)).compare(ppd, Qt::CaseInsensitive) == 0)
            return id;
    return QPageSize::A4;
}

bool Printer::landscape(const QVariantMap &setup)
{
    return setup.value(QStringLiteral("Orientation")).toString().endsWith(QLatin1String("landscape"));
}

void Printer::request(const QString &method, const QVariantList &arguments, QVariantMap options,
                      std::function<void(uint, const QVariantMap &)> then)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    // The answer comes on a request object whose path is known in advance:
    // listen there before asking, so it can't be missed.
    const QString token = QStringLiteral("hermod%1").arg(++m_lastRequest);
    const QString sender = bus.baseService().mid(1).replace(QLatin1Char('.'), QLatin1Char('_'));
    const QString requestPath = QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token);
    auto *response = new PortalResponse;
    response->setParent(this);
    response->then = then;
    bus.connect(portal, requestPath, QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"),
                response, SLOT(response(uint, QVariantMap)));

    options.insert(QStringLiteral("handle_token"), token);
    QDBusMessage call = QDBusMessage::createMethodCall(portal, portalPath, QStringLiteral("org.freedesktop.portal.Print"), method);
    QVariantList args = arguments;
    args.append(options);
    call.setArguments(args);
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(call, 30000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [watcher, response] {
        watcher->deleteLater();
        const QDBusPendingReply<QDBusObjectPath> reply = *watcher;
        if (reply.isError()) {
            // The desktop has no print service (or it failed): said plainly,
            // with the details for whoever reads the log.
            qWarning("Hermod: the print service didn't answer: %s", qPrintable(reply.error().message()));
            response->response(2, { { QStringLiteral("error"), QStringLiteral("the desktop's print service isn't running") } });
        }
    });
}

int Printer::prepare(const QString &title)
{
    const int job = ++m_lastJob;
    m_jobs.insert(job, { title, 0 });
    QDir().mkpath(m_dir);
    request(QStringLiteral("PreparePrint"), { QString(), title, m_settings, m_pageSetup },
            { { QStringLiteral("modal"), true }, { QStringLiteral("accept_label"), QStringLiteral("Print") } },
            [this, job](uint code, const QVariantMap &results) {
        if (!m_jobs.contains(job))
            return;
        if (code != 0) {
            finish(job, false, code == 1 ? QString()
                    : QStringLiteral("Printing isn't available: %1")
                              .arg(results.value(QStringLiteral("error"), QStringLiteral("the print dialog failed")).toString()));
            return;
        }
        m_settings = toMap(results.value(QStringLiteral("settings")));
        m_pageSetup = toMap(results.value(QStringLiteral("page-setup")));
        m_jobs[job].token = results.value(QStringLiteral("token")).toUInt();
        emit prepared(job, pageSizeId(m_pageSetup), landscape(m_pageSetup));
    });
    return job;
}

QString Printer::tempFile(int job) const
{
    return m_jobs.contains(job) ? m_dir + QStringLiteral("/%1.pdf").arg(job) : QString();
}

void Printer::print(int job)
{
    if (!m_jobs.contains(job))
        return;
    QFile file(tempFile(job));
    if (!file.open(QIODevice::ReadOnly)) {
        finish(job, false, QStringLiteral("The page couldn't be prepared for printing."));
        return;
    }
    // The portal gets its own copy of the descriptor; the file can go after.
    const QDBusUnixFileDescriptor fd(file.handle());
    request(QStringLiteral("Print"), { QString(), m_jobs.value(job).title, QVariant::fromValue(fd) },
            { { QStringLiteral("modal"), false }, { QStringLiteral("token"), m_jobs.value(job).token } },
            [this, job](uint code, const QVariantMap &results) {
        finish(job, code == 0, code == 0 || code == 1 ? QString()
                : QStringLiteral("The page couldn't be printed: %1")
                          .arg(results.value(QStringLiteral("error"), QStringLiteral("the printer service failed")).toString()));
    });
}

void Printer::cancel(int job)
{
    finish(job, false, QStringLiteral("The page couldn't be prepared for printing."));
}

void Printer::finish(int job, bool ok, const QString &message)
{
    if (!m_jobs.contains(job))
        return;
    m_jobs.remove(job);
    QFile::remove(m_dir + QStringLiteral("/%1.pdf").arg(job));
    emit done(job, ok, message);
}

