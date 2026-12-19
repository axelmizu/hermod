#include "profiles.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QLockFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

#include <unistd.h>

namespace {

QString str(const char *text) { return QString::fromUtf8(text); }

QString folder(QStandardPaths::StandardLocation location, const QString &id)
{
    return QStandardPaths::writableLocation(location) + str("/valkyrieos/") + Profiles::applicationName(id);
}

QString listFile() { return folder(QStandardPaths::GenericDataLocation, QString()) + str("/profiles.json"); }

QJsonObject load()
{
    QFile f(listFile());
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
}

// The profiles after the first one, without anything odd in the file.
QJsonArray others(const QJsonObject &all)
{
    QJsonArray out;
    for (const QJsonValue &v : all.value(str("profiles")).toArray())
        if (Profiles::validId(v.toObject().value(str("id")).toString()))
            out.append(v);
    return out;
}

// Reads, changes and writes the list, one process at a time.
template<typename Change>
QString edit(Change change)
{
    QDir().mkpath(QFileInfo(listFile()).path());
    QLockFile lock(listFile() + str(".lock"));
    if (!lock.tryLock(3000))
        return str("Another Hermod is changing the profiles. Try again.");
    QJsonObject all = load();
    const QString error = change(all);
    if (!error.isEmpty())
        return error;
    QSaveFile f(listFile());
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(all).toJson()) < 0 || !f.commit())
        return str("The list of profiles can't be written.");
    return {};
}

QString firstName(const QJsonObject &all)
{
    const QString name = all.value(str("first")).toObject().value(str("name")).toString();
    return name.isEmpty() ? str("Personal") : name;
}

QString cleanName(const QString &name)
{
    QString out;
    for (const QChar c : name)
        out += c.category() == QChar::Other_Control || c.category() == QChar::Other_Format ? QLatin1Char(' ') : c;
    return out.simplified().left(40).trimmed();
}

// Why a profile can't have that name ("" if it can).
QString nameProblem(const QJsonObject &all, const QString &name, const QString &exceptId, bool exceptFirst)
{
    if (name.isEmpty())
        return str("Give the profile a name.");
    bool taken = !exceptFirst && name.compare(firstName(all), Qt::CaseInsensitive) == 0;
    for (const QJsonValue &v : others(all)) {
        const QJsonObject p = v.toObject();
        if (p.value(str("id")).toString() != exceptId && name.compare(p.value(str("name")).toString(), Qt::CaseInsensitive) == 0)
            taken = true;
    }
    return taken ? str("There's a profile with that name already.") : QString();
}

} // namespace

QString Profiles::applicationName(const QString &id)
{
    return id.isEmpty() ? str("hermod") : str("hermod-profile-") + id;
}

QString Profiles::serverName(const QString &id)
{
    const QString first = str("hermod-%1").arg(getuid());
    return id.isEmpty() ? first : first + QLatin1Char('-') + id;
}

bool Profiles::validId(const QString &id)
{
    static const QRegularExpression pattern(str("^[a-z0-9]+(-[a-z0-9]+)*$"));
    return id.size() <= 40 && id != str("default") && pattern.match(id).hasMatch();
}

bool Profiles::isRunning(const QString &id)
{
    QLocalSocket socket;
    socket.connectToServer(serverName(id));
    return socket.waitForConnected(500);
}

QString Profiles::find(const QString &idOrName, bool *ok)
{
    *ok = true;
    const QJsonObject all = load();
    const QString wanted = idOrName.trimmed();
    for (const QJsonValue &v : others(all))
        if (v.toObject().value(str("id")).toString() == wanted)
            return wanted;
    if (wanted.compare(str("default"), Qt::CaseInsensitive) == 0 || wanted.compare(firstName(all), Qt::CaseInsensitive) == 0)
        return {};
    for (const QJsonValue &v : others(all))
        if (v.toObject().value(str("name")).toString().compare(wanted, Qt::CaseInsensitive) == 0)
            return v.toObject().value(str("id")).toString();
    *ok = false;
    return {};
}

QString Profiles::forLinks()
{
    const QJsonObject all = load();
    const QString last = all.value(str("last")).toString();
    bool known = false;
    for (const QJsonValue &v : others(all))
        known = known || v.toObject().value(str("id")).toString() == last;
    return known && isRunning(last) ? last : QString();
}

Profiles::Profiles(const QString &current, QObject *parent)
    : QObject(parent)
    , m_current(current)
{
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] {
        watch();
        emit changed();
    });
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] {
        // The file was made, or replaced (which ends watching it).
        if (!m_watcher.files().contains(listFile()) && QFileInfo::exists(listFile())) {
            watch();
            emit changed();
        }
    });
    watch();
}

void Profiles::watch()
{
    QDir().mkpath(QFileInfo(listFile()).path());
    if (!m_watcher.directories().contains(QFileInfo(listFile()).path()))
        m_watcher.addPath(QFileInfo(listFile()).path());
    if (QFileInfo::exists(listFile()) && !m_watcher.files().contains(listFile()))
        m_watcher.addPath(listFile());
}

QVariantList Profiles::list() const
{
    const QJsonObject all = load();
    const auto entry = [this](const QString &id, const QString &name, const QString &color) {
        return QVariantMap { { str("id"), id }, { str("name"), name }, { str("color"), color }, { str("current"), id == m_current } };
    };
    QVariantList out { entry({}, firstName(all), all.value(str("first")).toObject().value(str("color")).toString()) };
    for (const QJsonValue &v : others(all)) {
        const QJsonObject p = v.toObject();
        out.append(entry(p.value(str("id")).toString(), p.value(str("name")).toString(), p.value(str("color")).toString()));
    }
    return out;
}

QVariantMap Profiles::add(const QString &wantedName, const QString &color)
{
    const QString name = cleanName(wantedName);
    QString id;
    const QString error = edit([&](QJsonObject &all) {
        const QString problem = nameProblem(all, name, QString(), false);
        if (!problem.isEmpty())
            return problem;
        // "Work & more" is work-more; a name without Latin letters, "profile".
        static const QRegularExpression other(str("[^a-z0-9]+"));
        QString base = name.normalized(QString::NormalizationForm_KD).toLower().replace(other, str("-")).left(24);
        while (base.startsWith(QLatin1Char('-')))
            base.remove(0, 1);
        while (base.endsWith(QLatin1Char('-')))
            base.chop(1);
        if (!validId(base))
            base = str("profile");
        // Never one in use, nor one whose folders are still there.
        QStringList taken;
        QJsonArray profiles = others(all);
        for (const QJsonValue &v : std::as_const(profiles))
            taken << v.toObject().value(str("id")).toString();
        id = base;
        for (int i = 2; taken.contains(id) || QFileInfo::exists(folder(QStandardPaths::GenericDataLocation, id))
                        || QFileInfo::exists(folder(QStandardPaths::GenericConfigLocation, id) + str(".conf")); ++i)
            id = base + QLatin1Char('-') + QString::number(i);
        profiles.append(QJsonObject { { str("id"), id }, { str("name"), name }, { str("color"), color } });
        all.insert(str("profiles"), profiles);
        return QString();
    });
    if (!error.isEmpty())
        return { { str("error"), error } };
    watch();
    emit changed();
    return { { str("id"), id } };
}

QString Profiles::change(const QString &id, const QString &wantedName, const QString &color)
{
    const QString name = cleanName(wantedName);
    const QString error = edit([&](QJsonObject &all) {
        if (!name.isEmpty()) {
            const QString problem = nameProblem(all, name, id, id.isEmpty());
            if (!problem.isEmpty())
                return problem;
        }
        const auto apply = [&](QJsonObject p) {
            if (!name.isEmpty())
                p.insert(str("name"), name);
            if (!color.isEmpty())
                p.insert(str("color"), color);
            return p;
        };
        if (id.isEmpty()) {
            all.insert(str("first"), apply(all.value(str("first")).toObject()));
            return QString();
        }
        QJsonArray profiles = others(all);
        bool found = false;
        for (int i = 0; i < profiles.size(); ++i) {
            if (profiles.at(i).toObject().value(str("id")).toString() != id)
                continue;
            profiles.replace(i, apply(profiles.at(i).toObject()));
            found = true;
        }
        all.insert(str("profiles"), profiles);
        return found ? QString() : str("That profile isn't there any more.");
    });
    if (error.isEmpty()) {
        watch();
        emit changed();
    }
    return error;
}

QString Profiles::remove(const QString &id)
{
    // Its folders are deleted: only ever a listed profile's own.
    if (!validId(id))
        return str("The first profile can't be deleted.");
    if (id == m_current || isRunning(id))
        return str("Close that profile's windows first.");
    const QString error = edit([&](QJsonObject &all) {
        QJsonArray left;
        bool found = false;
        for (const QJsonValue &v : others(all)) {
            if (v.toObject().value(str("id")).toString() == id)
                found = true;
            else
                left.append(v);
        }
        if (!found)
            return str("That profile isn't there any more.");
        bool gone = true;
        for (const auto location : { QStandardPaths::GenericDataLocation, QStandardPaths::GenericCacheLocation }) {
            const QString path = folder(location, id);
            if (QFileInfo::exists(path) && !QDir(path).removeRecursively())
                gone = false;
        }
        const QString settings = folder(QStandardPaths::GenericConfigLocation, id) + str(".conf");
        if (QFileInfo::exists(settings) && !QFile::remove(settings))
            gone = false;
        if (!gone)
            return str("Some of that profile's files couldn't be deleted. Try again.");
        all.insert(str("profiles"), left);
        if (all.value(str("last")).toString() == id)
            all.remove(str("last"));
        return QString();
    });
    if (error.isEmpty()) {
        watch();
        emit changed();
    }
    return error;
}

void Profiles::open(const QString &id) const
{
    if (!id.isEmpty() && !validId(id))
        return;
    QProcess process;
    process.setProgram(QCoreApplication::applicationFilePath());
    process.setArguments({ str("--profile"), id.isEmpty() ? str("default") : id, str("--new-window") });
    // What tests ask of this process isn't for that one.
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    for (const QString &name : environment.keys())
        if (name.startsWith(str("HERMOD_")))
            environment.remove(name);
    process.setProcessEnvironment(environment);
    process.setWorkingDirectory(QDir::homePath());
    process.startDetached();
}

void Profiles::used()
{
    const QJsonObject all = load();
    // Nothing to remember with one profile.
    if (others(all).isEmpty() || (m_noted && all.value(str("last")).toString() == m_current))
        return;
    m_noted = edit([this](QJsonObject &list) {
        list.insert(str("last"), m_current);
        return QString();
    }).isEmpty();
}
