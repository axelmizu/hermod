#include "desktopapps.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

namespace {

QString str(const char *text) { return QString::fromUtf8(text); }

const char prefix[] = "org.valkyrieos.Browser.";
const char suffix[] = ".desktop";

QString folder() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + str("/applications"); }
QString fileOf(const QString &id) { return folder() + QLatin1Char('/') + DesktopApps::appId(id) + str(suffix); }

// A desktop file's string value.
QString escaped(QString value) { return value.replace(QLatin1Char('\\'), str("\\\\")); }
QString unescaped(const QString &value)
{
    QString out;
    for (qsizetype i = 0; i < value.size(); ++i) {
        if (value.at(i) == QLatin1Char('\\') && i + 1 < value.size())
            ++i;
        out += value.at(i);
    }
    return out;
}

// The program, as Exec= wants it: by name where that finds this very file.
QString program()
{
    const QString path = QCoreApplication::applicationFilePath();
    const QString name = QFileInfo(path).fileName();
    if (QStandardPaths::findExecutable(name) == path)
        return name;
    QString out = path;
    for (const char c : { '\\', '"', '`', '$' })
        out.replace(QLatin1Char(c), QLatin1Char('\\') + QString(QLatin1Char(c)));
    return QLatin1Char('"') + out.replace(QLatin1Char('%'), str("%%")) + QLatin1Char('"');
}

bool isWebAddress(const QString &url)
{
    const QUrl u(url, QUrl::StrictMode);
    return u.isValid() && !u.host().isEmpty() && (u.scheme() == str("https") || u.scheme() == str("http"));
}

SiteApp read(const QString &path)
{
    QFile f(path);
    if (f.size() > 64 * 1024 || !f.open(QIODevice::ReadOnly))
        return {};
    QHash<QString, QString> values;
    bool entry = false;
    for (const QString &line : QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'))) {
        if (line.startsWith(QLatin1Char('[')))
            entry = line.trimmed() == str("[Desktop Entry]");
        else if (const qsizetype at = line.indexOf(QLatin1Char('=')); entry && at > 0)
            values.insert(line.left(at).trimmed(), unescaped(line.mid(at + 1).trimmed()));
    }
    const QString profile = values.value(str("X-Hermod-Profile"));
    const SiteApp app { values.value(str("X-Hermod-App")), values.value(str("Name")), values.value(str("X-Hermod-Url")),
                        profile == str("default") ? QString() : profile, values.value(str("Icon")) };
    // Only what Hermod wrote, under its own name.
    const bool own = DesktopApps::validId(app.id) && QFileInfo(path).fileName() == DesktopApps::appId(app.id) + str(suffix);
    return own && isWebAddress(app.url) ? app : SiteApp();
}

} // namespace

QString DesktopApps::plainName(const QString &name, int max)
{
    QString out;
    for (const QChar c : name)
        out += c.category() == QChar::Other_Control || c.category() == QChar::Other_Format ? QLatin1Char(' ') : c;
    return out.simplified().left(max).trimmed();
}

QString DesktopApps::appId(const QString &id) { return str(prefix) + id; }

bool DesktopApps::validId(const QString &id)
{
    static const QRegularExpression pattern(str("^([a-z0-9]+-)+[0-9a-f]{6}$"));
    return id.size() <= 40 && pattern.match(id).hasMatch();
}

QString DesktopApps::makeId(const QString &name, const QString &url, const QString &profile)
{
    static const QRegularExpression other(str("[^a-z0-9]+"));
    const QStringList words = name.normalized(QString::NormalizationForm_KD).toLower().left(24)
                                      .split(other, Qt::SkipEmptyParts);
    const QByteArray hash = QCryptographicHash::hash((profile + QLatin1Char('\n') + url).toUtf8(), QCryptographicHash::Sha256);
    // The address alone decides which app it is; a new name keeps the file.
    for (const SiteApp &app : list())
        if (app.url == url && app.profile == profile)
            return app.id;
    return (words.isEmpty() ? str("site") : words.join(QLatin1Char('-'))) + QLatin1Char('-')
            + QString::fromLatin1(hash.toHex().left(6));
}

QList<SiteApp> DesktopApps::list()
{
    QList<SiteApp> out;
    const QDir dir(folder());
    for (const QString &name : dir.entryList({ str(prefix) + QLatin1Char('*') + str(suffix) }, QDir::Files, QDir::Name)) {
        const SiteApp app = read(dir.filePath(name));
        if (!app.id.isEmpty())
            out.append(app);
    }
    std::sort(out.begin(), out.end(), [](const SiteApp &a, const SiteApp &b) { return a.name.localeAwareCompare(b.name) < 0; });
    return out;
}

SiteApp DesktopApps::find(const QString &id) { return validId(id) ? read(fileOf(id)) : SiteApp(); }

QString DesktopApps::write(const SiteApp &app)
{
    const QString name = plainName(app.name, 60);
    if (name.isEmpty())
        return str("Give the app a name.");
    const QString url = QString::fromLatin1(QUrl(app.url).toEncoded());
    if (!validId(app.id) || !isWebAddress(url))
        return str("This page can't be an app.");
    const QString profile = app.profile.isEmpty() ? str("default") : app.profile;
    const QStringList lines {
        str("[Desktop Entry]"),
        str("Type=Application"),
        str("Version=1.0"),
        str("Name=") + escaped(name),
        str("Comment=") + escaped(QUrl(url).host()) + str(", in a window of its own"),
        // Ids are plain letters, digits and dashes: nothing to quote.
        str("Exec=") + escaped(program()) + str(" --profile ") + profile + str(" --site-app ") + app.id,
        str("Icon=") + escaped(app.icon),
        str("Terminal=false"),
        str("Categories=Network;"),
        str("StartupNotify=true"),
        str("StartupWMClass=") + appId(app.id),
        str("X-Hermod-App=") + app.id,
        str("X-Hermod-Url=") + escaped(url),
        str("X-Hermod-Profile=") + profile,
    };
    QDir().mkpath(folder());
    QSaveFile f(fileOf(app.id));
    if (!f.open(QIODevice::WriteOnly) || f.write(lines.join(QLatin1Char('\n')).toUtf8() + '\n') < 0 || !f.commit())
        return str("The app couldn't be added to the app menu.");
    return {};
}

bool DesktopApps::remove(const QString &id)
{
    const SiteApp app = find(id);
    return !app.id.isEmpty() && QFile::remove(fileOf(app.id));
}

void DesktopApps::removeAllOf(const QString &profile)
{
    for (const SiteApp &app : list())
        if (app.profile == profile)
            remove(app.id);
}
