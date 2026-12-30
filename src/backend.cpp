#include "backend.h"
#include "siteagent.h"
#include "otherbrowsers.h"
#include "extensionpackage.h"
#include "https.h"
#include "reader.h"

#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QScreen>
#include <QTimer>
#include <QMimeData>
#include <QImage>
#include <QMouseEvent>

// Exported by Qt GUI for its test library (declared in qtestmouse.h).
Q_GUI_EXPORT void qt_handleMouseEvent(QWindow *window, const QPointF &local, const QPointF &global,
                                      Qt::MouseButtons state, Qt::MouseButton button,
                                      QEvent::Type type, Qt::KeyboardModifiers mods, int timestamp);
Q_GUI_EXPORT void qt_handleKeyEvent(QWindow *window, QEvent::Type type, int key, Qt::KeyboardModifiers modifiers,
                                    const QString &text, bool autoRepeat, ushort count);
#include <QWindow>
#include <QJsonDocument>
#include <QKeySequence>
#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSaveFile>
#include <QJsonObject>
#include <QtEndian>
#include <QProcess>
#include <QQuickItem>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStyleHints>
#include <QSysInfo>
#include <QUrl>
#include <QtWebEngineCore/QWebEngineCookieStore>
#include <QtWebEngineCore/qtwebenginecoreglobal.h>
#include <QtWebEngineQuick/QQuickWebEngineProfile>

static const char *const kDesktopId = "org.valkyrieos.Browser.desktop";

Backend::Backend(QObject *parent)
    : QObject(parent)
    , m_path(QDir::homePath() + QStringLiteral("/.config/valkyrie/settings.conf"))
{
    QCoreApplication::instance()->installEventFilter(this); // pagePressed
    // Watch the folder as well: settings are often saved by replacing the file.
    m_watcher.addPath(QFileInfo(m_path).absolutePath());
    if (QFile::exists(m_path))
        m_watcher.addPath(m_path);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, &Backend::reload);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this]() {
        if (QFile::exists(m_path) && !m_watcher.files().contains(m_path))
            m_watcher.addPath(m_path);
        reload();
    });
    reload();

    m_wallpaperTimer.setInterval(60 * 1000);
    connect(&m_wallpaperTimer, &QTimer::timeout, this, &Backend::updateWallpaper);
    m_wallpaperTimer.start();
    // A screen plugged in may have a wallpaper of its own.
    if (auto *gui = qobject_cast<QGuiApplication *>(QCoreApplication::instance())) {
        connect(gui, &QGuiApplication::screenAdded, this, &Backend::updateWallpaper);
        connect(gui, &QGuiApplication::screenRemoved, this, &Backend::updateWallpaper);
    }
    updateWallpaper();
}

void Backend::reload()
{
    QVariantMap os;
    QStringList folders;
    QFile f(m_path);
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        while (!f.atEnd()) {
            const QString line = QString::fromUtf8(f.readLine()).trimmed();
            const qsizetype eq = line.indexOf(QLatin1Char('='));
            if (line.isEmpty() || line.startsWith(QLatin1Char('#')) || eq <= 0)
                continue;
            const QString key = line.left(eq).trimmed();
            const QString value = line.mid(eq + 1).trimmed();
            if (key == QLatin1String("wallpaper_folder")) {
                if (!value.isEmpty())
                    folders << value;
                continue;
            }
            os.insert(key, value);
        }
    }
    if (os == m_os && folders == m_wallpaperFolders)
        return;
    const bool osChanged = os != m_os;
    m_os = os;
    m_wallpaperFolders = folders;
    updateWallpaper();
    if (!osChanged)
        return;

    // Sites that offer a dark look use it when the OS theme is dark.
    const bool light = os.value(QStringLiteral("theme")).toString() == QLatin1String("light");
    QGuiApplication::styleHints()->setColorScheme(light ? Qt::ColorScheme::Light
                                                        : Qt::ColorScheme::Dark);
    emit osSettingsChanged();
}

void Backend::updateWallpaper()
{
    const QDateTime now = QDateTime::currentDateTime();
    const WallpaperPlaces places = WallpaperPlaces::standard();
    const Wallpaper wallpaper = resolveWallpaper(m_os, m_wallpaperFolders, places,
                                                 now.toSecsSinceEpoch(), now.time().hour());
    // Every screen with a wallpaper of its own.
    QHash<QString, Wallpaper> screens;
    for (const QScreen *screen : QGuiApplication::screens()) {
        const QString name = screen->name();
        if (name.isEmpty() || !m_os.contains(QStringLiteral("wallpaper_screen_") + name))
            continue;
        const Wallpaper own = resolveWallpaper(m_os, m_wallpaperFolders, places, now.toSecsSinceEpoch(),
                                               now.time().hour(), name);
        if (own != wallpaper)
            screens.insert(name, own);
    }
    if (wallpaper == m_wallpaper && screens == m_screenWallpapers)
        return;
    m_wallpaper = wallpaper;
    m_screenWallpapers = screens;
    emit wallpaperChanged();
}

static QVariantMap wallpaperMap(const Wallpaper &w)
{
    const auto url = [](const QString &path) {
        return path.isEmpty() ? QString() : QUrl::fromLocalFile(path).toString();
    };
    return { { QStringLiteral("still"), url(w.still) },
             { QStringLiteral("animated"), w.still.endsWith(QLatin1String(".gif"), Qt::CaseInsensitive) },
             { QStringLiteral("video"), url(w.video) } };
}

QVariantMap Backend::wallpaper() const
{
    return wallpaperMap(m_wallpaper);
}

QVariantMap Backend::wallpaperFor(const QString &screen) const
{
    return wallpaperMap(m_screenWallpapers.value(screen, m_wallpaper));
}

QString Backend::version() const
{
    return QStringLiteral(HERMOD_VERSION);
}

QString Backend::problemDetails() const
{
    const QString platform = QGuiApplication::platformName();
    const QString session = platform.startsWith(QLatin1String("wayland")) ? QStringLiteral("Wayland")
            : platform == QLatin1String("xcb") ? QStringLiteral("X11") : platform;
    const QString desktop = qEnvironmentVariable("XDG_CURRENT_DESKTOP").replace(QLatin1Char(':'), QLatin1String(", "));
    return QStringLiteral("Hermod %1\nQt %2, Qt WebEngine %3 (Chromium %4)\n%5 (Linux %6, %7)\nDesktop: %8")
            .arg(version(), QString::fromLatin1(qVersion()), QString::fromLatin1(qWebEngineVersion()),
                 QString::fromLatin1(qWebEngineChromiumVersion()), QSysInfo::prettyProductName(),
                 QSysInfo::kernelVersion(), QSysInfo::currentCpuArchitecture(),
                 (desktop.isEmpty() ? QStringLiteral("unknown") : desktop) + QStringLiteral(", ") + session);
}

QString Backend::problemReportUrl() const
{
    QUrl url(QStringLiteral("https://github.com/axelmizu/hermod/issues/new"));
    url.setQuery(QStringLiteral("template=problem.yml&system=")
                         + QString::fromLatin1(QUrl::toPercentEncoding(problemDetails())),
                 QUrl::StrictMode);
    return url.toString(QUrl::FullyEncoded);
}

QString Backend::downloadsDir() const
{
    return QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
}

QString Backend::screenshotPath() const
{
    return qEnvironmentVariable("HERMOD_SCREENSHOT");
}

int Backend::screenshotDelay() const
{
    bool ok = false;
    const int ms = qEnvironmentVariableIntValue("HERMOD_SCREENSHOT_DELAY", &ok);
    return ok && ms > 0 ? ms : 2500;
}

bool Backend::debugConsole() const
{
    return qEnvironmentVariableIntValue("HERMOD_DEBUG_CONSOLE") == 1;
}

QString Backend::screenshotPanel() const
{
    return qEnvironmentVariable("HERMOD_SCREENSHOT_PANEL");
}

QString Backend::searchUrl(const QString &text, const QString &searchTemplate) const
{
    QString tmpl = searchTemplate.contains(QLatin1String("%s"))
            ? searchTemplate
            : QStringLiteral("https://duckduckgo.com/?q=%s");
    return tmpl.replace(QLatin1String("%s"),
                        QString::fromLatin1(QUrl::toPercentEncoding(text.trimmed())));
}

QString Backend::inputToUrl(const QString &text, const QString &searchTemplate) const
{
    const QString t = text.trimmed();
    if (t.isEmpty())
        return QString();

    // A full URL. javascript: is left out on purpose: pasted into the address
    // bar it runs code in the open page, a common trick of scammers.
    static const QRegularExpression scheme(
            QStringLiteral("^(https?|file|ftp|about|view-source|data):"),
            QRegularExpression::CaseInsensitiveOption);
    if (scheme.match(t).hasMatch())
        return QUrl::fromUserInput(t).toString(QUrl::FullyEncoded);

    if (t.startsWith(QLatin1Char('/')) || t.startsWith(QLatin1String("~/"))) {
        const QString path = t.startsWith(QLatin1Char('~')) ? QDir::homePath() + t.mid(1) : t;
        return QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded);
    }

    static const QRegularExpression space(QStringLiteral("\\s"));
    static const QRegularExpression hostLike(QStringLiteral(
            "^(localhost|\\d{1,3}(\\.\\d{1,3}){3}|\\[[0-9a-fA-F:]+\\]|"
            "([a-zA-Z0-9-]+\\.)+[a-zA-Z][a-zA-Z0-9-]+)(:\\d{1,5})?([/?#].*)?$"));
    if (!t.contains(space)) {
        const QRegularExpressionMatch m = hostLike.match(t);
        if (m.hasMatch()) {
            const QString h = m.captured(1);
            const bool local = h == QLatin1String("localhost") || h.at(0).isDigit()
                    || h.startsWith(QLatin1Char('['));
            return QUrl::fromUserInput(QString::fromLatin1(local ? "http://" : "https://") + t)
                    .toString(QUrl::FullyEncoded);
        }
    }
    return searchUrl(t, searchTemplate);
}

QString Backend::displayUrl(const QString &url) const
{
    const QUrl u(url);
    if (!u.isValid() || url.isEmpty())
        return QString();
    if (u.scheme() == QLatin1String("https") || u.scheme() == QLatin1String("http")) {
        QString s = u.toDisplayString(QUrl::RemoveScheme | QUrl::StripTrailingSlash);
        if (s.startsWith(QLatin1String("//")))
            s.remove(0, 2);
        // QUrl keeps the slash of a bare site ("example.com/").
        if (s.endsWith(QLatin1Char('/')) && u.path() == QLatin1String("/") && !u.hasQuery() && !u.hasFragment())
            s.chop(1);
        return s;
    }
    if (u.isLocalFile())
        return u.toLocalFile();
    return u.toDisplayString();
}

int Backend::screenshotTab() const
{
    bool ok = false;
    const int tab = qEnvironmentVariableIntValue("HERMOD_SCREENSHOT_TAB", &ok);
    return ok ? tab : -1;
}

QStringList Backend::testGrants() const
{
    return qEnvironmentVariable("HERMOD_TEST_GRANT").split(QLatin1Char(','), Qt::SkipEmptyParts);
}

QString Backend::testWelcome() const
{
    return qEnvironmentVariable("HERMOD_TEST_WELCOME");
}

QString Backend::importAtStartup() const
{
    return qEnvironmentVariable("HERMOD_IMPORT");
}

QVariantList Backend::testSteps() const
{
    QVariantList out;
    for (const QString &step : qEnvironmentVariable("HERMOD_TEST_STEPS").split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
        const QStringList parts = step.split(QLatin1Char(':'));
        if (parts.size() < 2)
            continue;
        out.append(QVariantMap { { QStringLiteral("at"), parts.at(0).toInt() },
                                 { QStringLiteral("action"), parts.at(1) },
                                 { QStringLiteral("argument"), parts.mid(2).join(QLatin1Char(':')) } });
    }
    return out;
}

void Backend::dragForTest(QObject *object, qreal x1, qreal y1, qreal x2, qreal y2) const
{
    auto *window = qobject_cast<QWindow *>(object);
    if (!window)
        return;
    // Through the window system's input path, as Qt's own tests do (events
    // sent straight to the window skip the press tracking, and moves are lost).
    static int timestamp = 1000;
    const auto send = [window](QEvent::Type type, const QPointF &p, Qt::MouseButton button, Qt::MouseButtons buttons) {
        timestamp += 16;
        qt_handleMouseEvent(window, p, window->mapToGlobal(p), buttons, button, type, Qt::NoModifier, timestamp);
    };
    send(QEvent::MouseButtonPress, { x1, y1 }, Qt::LeftButton, Qt::LeftButton);
    constexpr int steps = 24;
    // Qt Quick's drag and drop (bookmarks) sends its move events through the
    // event queue: each runs before the next move, as with a real mouse.
    for (int i = 1; i <= steps; ++i) {
        send(QEvent::MouseMove, { x1 + (x2 - x1) * i / steps, y1 + (y2 - y1) * i / steps }, Qt::NoButton, Qt::LeftButton);
        QCoreApplication::processEvents();
    }
    send(QEvent::MouseButtonRelease, { x2, y2 }, Qt::LeftButton, Qt::NoButton);
}

void Backend::setFullScreen(QObject *object, bool on) const
{
    if (auto *window = qobject_cast<QWindow *>(object))
        window->setWindowStates(window->windowStates().setFlag(Qt::WindowFullScreen, on));
}

void Backend::mouseForTest(QObject *object, const QString &kind, qreal x, qreal y) const
{
    auto *window = qobject_cast<QWindow *>(object);
    if (!window)
        return;
    static int timestamp = 800000;
    timestamp += 16;
    const QPointF p(x, y);
    if (kind == QLatin1String("down"))
        qt_handleMouseEvent(window, p, window->mapToGlobal(p), Qt::LeftButton, Qt::LeftButton, QEvent::MouseButtonPress, Qt::NoModifier, timestamp);
    else if (kind == QLatin1String("move"))
        qt_handleMouseEvent(window, p, window->mapToGlobal(p), Qt::LeftButton, Qt::NoButton, QEvent::MouseMove, Qt::NoModifier, timestamp);
    else if (kind == QLatin1String("up"))
        qt_handleMouseEvent(window, p, window->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, QEvent::MouseButtonRelease, Qt::NoModifier, timestamp);
    else if (kind == QLatin1String("right")) {
        qt_handleMouseEvent(window, p, window->mapToGlobal(p), Qt::RightButton, Qt::RightButton, QEvent::MouseButtonPress, Qt::NoModifier, timestamp);
        qt_handleMouseEvent(window, p, window->mapToGlobal(p), Qt::NoButton, Qt::RightButton, QEvent::MouseButtonRelease, Qt::NoModifier, timestamp);
    } else if (kind == QLatin1String("wheel")) {
        QWheelEvent wheel(p, window->mapToGlobal(p), QPoint(), QPoint(0, -120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(window, &wheel);
    }
}

void Backend::pressForPage(QObject *view) const
{
    // The engine's own item, inside the view, takes the page's keys.
    const auto *item = qobject_cast<QQuickItem *>(view);
    const auto children = item ? item->childItems() : QList<QQuickItem *>();
    for (QQuickItem *child : children) {
        if (!QByteArrayView(child->metaObject()->className()).contains("RenderWidgetHostView"))
            continue;
        for (const auto type : { QEvent::KeyPress, QEvent::KeyRelease }) {
            QKeyEvent key(type, Qt::Key_F24, Qt::NoModifier);
            QCoreApplication::sendEvent(child, &key);
        }
        return;
    }
}

bool Backend::eventFilter(QObject *object, QEvent *event)
{
    const auto type = event->type();
    if (type == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent *>(event)->key();
        if ((key == Qt::Key_Tab || key == Qt::Key_Backtab || key == Qt::Key_F6 || key == Qt::Key_Up || key == Qt::Key_Down)
            && !m_keyboardNavigation) {
            m_keyboardNavigation = true;
            emit keyboardNavigationChanged();
        }
    } else if ((type == QEvent::MouseButtonPress || type == QEvent::TouchBegin) && m_keyboardNavigation) {
        m_keyboardNavigation = false;
        emit keyboardNavigationChanged();
    }
    if (type == QEvent::MouseButtonPress || type == QEvent::KeyPress || type == QEvent::TouchEnd) {
        // The engine's own item inside the view, as in pressForPage.
        if (QByteArrayView(object->metaObject()->className()).contains("RenderWidgetHostView")) {
            if (const auto *item = qobject_cast<QQuickItem *>(object))
                emit pagePressed(item->parentItem());
        }
    }
    return false;
}

void Backend::hoverForTest(QObject *object, qreal x, qreal y) const
{
    auto *window = qobject_cast<QWindow *>(object);
    if (!window)
        return;
    static int timestamp = 500000;
    timestamp += 16;
    qt_handleMouseEvent(window, QPointF(x, y), window->mapToGlobal(QPointF(x, y)), Qt::NoButton, Qt::NoButton,
                        QEvent::MouseMove, Qt::NoModifier, timestamp);
}

void Backend::keyForTest(QObject *object, const QString &keys) const
{
    auto *window = qobject_cast<QWindow *>(object);
    const QKeySequence sequence(keys);
    if (!window || sequence.isEmpty())
        return;
    for (const auto type : { QEvent::KeyPress, QEvent::KeyRelease })
        qt_handleKeyEvent(window, type, sequence[0].key(), sequence[0].keyboardModifiers(), QString(), false, 1);
}

void Backend::typeForTest(QObject *object, const QString &text) const
{
    auto *window = qobject_cast<QWindow *>(object);
    if (!window)
        return;
    for (const QChar c : text) {
        const bool enter = c == QLatin1Char('\n');
        const int key = enter ? int(Qt::Key_Return) : int(c.toUpper().unicode());
        const QString typed = enter ? QString() : QString(c);
        QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier, typed);
        QGuiApplication::sendEvent(window, &press);
        QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier, typed);
        QGuiApplication::sendEvent(window, &release);
    }
}

QString Backend::origin(const QString &url) const
{
    return QUrl(url).adjusted(QUrl::RemovePath | QUrl::RemoveQuery | QUrl::RemoveFragment | QUrl::RemoveUserInfo)
            .toString();
}

bool Backend::isLocalHost(const QString &host) const
{
    return Https::isLocalHost(host);
}

QString Backend::httpsUrl(const QString &url) const
{
    return Https::upgradedUrl(url);
}

int Backend::tabSleepAfter(const QString &step) const
{
    const QStringList custom = qEnvironmentVariable("HERMOD_TAB_SLEEP").split(QLatin1Char(','));
    const bool unload = step == QLatin1String("unload");
    bool ok = false;
    const int seconds = custom.value(unload ? 1 : 0).toInt(&ok);
    if (ok && seconds > 0)
        return seconds;
    return unload ? 60 * 60 : 5 * 60;
}

QString Backend::host(const QString &url) const
{
    const QUrl u(url);
    QString h = u.host();
    if (h.startsWith(QLatin1String("www.")))
        h.remove(0, 4);
    return h.isEmpty() ? u.toDisplayString() : h;
}

QString Backend::localPath(const QString &url) const
{
    return QUrl(url).toLocalFile();
}

bool Backend::isDefaultBrowser() const
{
    QProcess p;
    p.start(QStringLiteral("xdg-settings"),
            { QStringLiteral("get"), QStringLiteral("default-web-browser") });
    if (!p.waitForFinished(2000))
        return false;
    return QString::fromUtf8(p.readAllStandardOutput()).trimmed() == QLatin1String(kDesktopId);
}

void Backend::makeDefaultBrowser() const
{
    QProcess::startDetached(QStringLiteral("xdg-settings"),
                            { QStringLiteral("set"), QStringLiteral("default-web-browser"),
                              QString::fromLatin1(kDesktopId) });
}

void Backend::showInFolder(const QString &filePath) const
{
    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(filePath).absolutePath()));
}

QString Backend::saveScreenshot(const QVariant &image, const QRectF &rect, const QString &host) const
{
    QImage picture = image.value<QImage>();
    if (picture.isNull())
        return QString();
    const QRect part = rect.toAlignedRect() & picture.rect();
    if (!part.isEmpty() && part != picture.rect())
        picture = picture.copy(part);
    const QString dir = downloadsDir();
    QDir().mkpath(dir);
    // "Screenshot 2026-12-18 15.04.05 example.com.png", never over another file.
    QString name = QStringLiteral("Screenshot ") + QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH.mm.ss"));
    QString site = host;
    site.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9.\\-]")), QStringLiteral("-"));
    if (!site.isEmpty())
        name += QLatin1Char(' ') + site.left(80);
    QString path = dir + QLatin1Char('/') + name + QStringLiteral(".png");
    for (int n = 2; QFileInfo::exists(path) && n < 1000; ++n)
        path = dir + QLatin1Char('/') + name + QStringLiteral(" (%1).png").arg(n);
    if (!picture.save(path, "PNG"))
        return QString();
    QGuiApplication::clipboard()->setImage(picture);
    return path;
}

bool Backend::fileExists(const QString &filePath) const
{
    return QFileInfo::exists(filePath);
}

QString Backend::argumentToUrl(const QString &arg)
{
    const QFileInfo fi(arg);
    if (!arg.contains(QLatin1String("://")) && fi.exists())
        return QUrl::fromLocalFile(fi.absoluteFilePath()).toString(QUrl::FullyEncoded);
    return QUrl::fromUserInput(arg).toString(QUrl::FullyEncoded);
}

// ---- extensions

QVariantMap Backend::prepareExtension(const QString &fileOrUrl) const
{
    const QString path = fileOrUrl.startsWith(QLatin1String("file:"))
            ? QUrl(fileOrUrl).toLocalFile() : fileOrUrl;
    const QFileInfo fi(path);
    if (!fi.exists())
        return { { QStringLiteral("error"), QStringLiteral("The file can't be found.") } };
    if (fi.isDir()) {
        if (!QFile::exists(path + QStringLiteral("/manifest.json")))
            return { { QStringLiteral("error"),
                       QStringLiteral("That folder isn't an extension: it has no manifest.json.") } };
        return { { QStringLiteral("path"), path } };
    }

    QFile in(path);
    if (!in.open(QIODevice::ReadOnly))
        return { { QStringLiteral("error"), QStringLiteral("The file can't be read.") } };
    const QByteArray head = in.read(16);
    if (head.startsWith("PK"))
        return { { QStringLiteral("path"), path } };
    if (!head.startsWith("Cr24") || head.size() < 16)
        return { { QStringLiteral("error"),
                   QStringLiteral("That isn't an extension file (.zip or .crx).") } };

    // A .crx file is a zip with a signature in front:
    // version 3: "Cr24", 3, header size, header;
    // version 2: "Cr24", 2, key size, signature size, key, signature.
    const auto u32 = [&head](int at) { return qFromLittleEndian<quint32>(head.constData() + at); };
    qint64 zipStart;
    if (u32(4) == 3)
        zipStart = 12 + qint64(u32(8));
    else if (u32(4) == 2)
        zipStart = 16 + qint64(u32(8)) + qint64(u32(12));
    else
        return { { QStringLiteral("error"), QStringLiteral("This .crx file version isn't supported.") } };
    if (zipStart >= in.size() || !in.seek(zipStart))
        return { { QStringLiteral("error"), QStringLiteral("The .crx file is damaged.") } };

    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    QDir().mkpath(dir);
    const QString out = dir + QLatin1Char('/') + fi.completeBaseName() + QStringLiteral(".zip");
    QFile zip(out);
    if (!zip.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return { { QStringLiteral("error"), QStringLiteral("Hermod couldn't unpack the .crx file.") } };
    while (!in.atEnd())
        zip.write(in.read(1 << 20));
    return { { QStringLiteral("path"), out } };
}

static QString localizedText(const QString &dir, const QJsonObject &manifest, const QString &text)
{
    if (!text.startsWith(QLatin1String("__MSG_")) || !text.endsWith(QLatin1String("__")))
        return text;
    const QString key = text.mid(6, text.size() - 8).toLower();
    QStringList locales;
    const QString lang = QLocale().name();                       // e.g. en_US
    locales << lang << lang.section(QLatin1Char('_'), 0, 0)
            << manifest.value(QStringLiteral("default_locale")).toString() << QStringLiteral("en");
    for (const QString &loc : std::as_const(locales)) {
        QFile f(dir + QStringLiteral("/_locales/") + loc + QStringLiteral("/messages.json"));
        if (loc.isEmpty() || !f.open(QIODevice::ReadOnly))
            continue;
        const QJsonObject messages = QJsonDocument::fromJson(f.readAll()).object();
        for (auto it = messages.begin(); it != messages.end(); ++it)
            if (it.key().toLower() == key)
                return it.value().toObject().value(QStringLiteral("message")).toString();
    }
    return text;
}

QVariantMap Backend::extensionManifest(const QString &dir) const
{
    QFile f(dir + QStringLiteral("/manifest.json"));
    if (dir.isEmpty() || !f.open(QIODevice::ReadOnly))
        return {};
    const QJsonObject m = QJsonDocument::fromJson(f.readAll()).object();

    // The toolbar icon: the biggest of action.default_icon, else of icons.
    QString icon;
    const QJsonValue actionIcon = m.value(QStringLiteral("action")).toObject().value(QStringLiteral("default_icon"));
    if (actionIcon.isString()) {
        icon = actionIcon.toString();
    } else {
        for (const QJsonObject &set : { actionIcon.toObject(), m.value(QStringLiteral("icons")).toObject() }) {
            int best = 0;
            for (auto it = set.begin(); it != set.end(); ++it)
                if (it.key().toInt() > best) {
                    best = it.key().toInt();
                    icon = it.value().toString();
                }
            if (!icon.isEmpty())
                break;
        }
    }
    QString options = m.value(QStringLiteral("options_page")).toString();
    if (options.isEmpty())
        options = m.value(QStringLiteral("options_ui")).toObject().value(QStringLiteral("page")).toString();

    return {
        { QStringLiteral("name"), localizedText(dir, m, m.value(QStringLiteral("name")).toString()) },
        { QStringLiteral("description"), localizedText(dir, m, m.value(QStringLiteral("description")).toString()) },
        { QStringLiteral("version"), m.value(QStringLiteral("version")).toString() },
        { QStringLiteral("manifestVersion"), m.value(QStringLiteral("manifest_version")).toInt() },
        { QStringLiteral("icon"), icon.isEmpty() ? QString()
                                                 : QUrl::fromLocalFile(dir + QLatin1Char('/') + icon).toString() },
        { QStringLiteral("optionsPage"), options },
        // Blocking rules (what ad blockers use). In Qt WebEngine 6.140 they
        // don't work: packaged lists never switch on, adding rules never
        // finishes, and session rules crash the browser.
        { QStringLiteral("usesBlockingRules"),
          m.value(QStringLiteral("permissions")).toArray().contains(QStringLiteral("declarativeNetRequest"))
                  || m.value(QStringLiteral("permissions")).toArray().contains(QStringLiteral("declarativeNetRequestWithHostAccess")) },
    };
}

QString Backend::installAtStartup() const
{
    return qEnvironmentVariable("HERMOD_INSTALL_EXTENSION");
}

void Backend::downloadStoreExtension(const QString &storeId)
{
    static const QRegularExpression idPattern(QStringLiteral("^[a-p]{32}$"));
    if (!idPattern.match(storeId).hasMatch()) {
        emit storeDownloadFinished(storeId, QString(), QStringLiteral("That isn't a Chrome Web Store extension."));
        return;
    }
    if (!m_network) {
        m_network = new QNetworkAccessManager(this);
        m_network->setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);
    }
    // The address Chrome uses to fetch an extension; prodversion is the
    // Chromium version of Hermod's web engine.
    QUrl url(QStringLiteral("https://clients2.google.com/service/update2/crx"));
    url.setQuery(QStringLiteral("response=redirect&prod=chromiumcrx&prodchannel=stable&acceptformat=crx3&prodversion=")
                 + QString::fromLatin1(qWebEngineChromiumVersion())
                 + QStringLiteral("&x=id%3D") + storeId + QStringLiteral("%26installsource%3Dondemand%26uc"));
    QNetworkRequest request(url);
    request.setTransferTimeout(120000);
    QNetworkReply *reply = m_network->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, storeId]() {
        reply->deleteLater();
        const QByteArray body = reply->readAll();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() != QNetworkReply::NoError) {
            emit storeDownloadFinished(storeId, QString(),
                                       QStringLiteral("The download failed: ") + reply->errorString());
            return;
        }
        if (status != 200 || !body.startsWith("Cr24")) {
            emit storeDownloadFinished(storeId, QString(),
                                       QStringLiteral("Google didn't offer this extension for download. It may have been taken off the store, or be available only in some countries."));
            return;
        }
        qint64 zipStart = 0;
        const QString wrong = ExtensionPackage::verify(body, storeId, &zipStart);
        if (!wrong.isEmpty()) {
            emit storeDownloadFinished(storeId, QString(), wrong);
            return;
        }
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
        QDir().mkpath(dir);
        const QString path = dir + QStringLiteral("/store-") + storeId + QStringLiteral(".crx");
        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(body) != body.size() || !f.commit()) {
            emit storeDownloadFinished(storeId, QString(), QStringLiteral("Hermod couldn't save the download."));
            return;
        }
        emit storeDownloadFinished(storeId, path, QString());
    });
}

QString Backend::readerScript(const QString &name) const
{
    static const auto load = [](const char *path) {
        QFile f(QString::fromLatin1(path));
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    };
    static const QString readerable = load(":/readability/Readability-readerable.js");
    static const QString readability = load(":/readability/Readability.js");
    return name == QLatin1String("readerable") ? readerable : name == QLatin1String("readability") ? readability : QString();
}

void Backend::copyText(const QString &text, bool secret) const
{
    auto *data = new QMimeData;
    data->setText(text);
    if (secret)
        data->setData(QStringLiteral("x-kde-passwordManagerHint"), QByteArrayLiteral("secret"));
    QClipboard *clipboard = QGuiApplication::clipboard();
    clipboard->setMimeData(data);
    if (!secret)
        return;
    QTimer::singleShot(60000, clipboard, [clipboard, text] {
        if (clipboard->ownsClipboard() && clipboard->text() == text)
            clipboard->clear();
    });
}

QString Backend::pickerScript() const
{
    static const QString script = [] {
        QFile f(QStringLiteral(":/picker/picker.js"));
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    }();
    return script;
}

QString Backend::passwordScript() const
{
    static const QString script = [] {
        QString out;
        for (const char *path : { ":/qtwebchannel/qwebchannel.js", ":/passwords/passwords.js" }) {
            QFile f(QString::fromLatin1(path));
            if (!f.open(QIODevice::ReadOnly)) {
                qWarning("Saved passwords: %s is missing", path);
                return QString();
            }
            out += QString::fromUtf8(f.readAll()) + QLatin1Char('\n');
        }
        return out;
    }();
    return script;
}

QString Backend::readerPage(const QVariantMap &article, const QVariantMap &look) const
{
    return Reader::page(article, look);
}

QString Backend::storeShim(const QString &installedJson) const
{
    static const QString source = []() {
        QFile f(QStringLiteral(":/store-shim.js"));
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    }();
    // Only a JSON object may go in.
    const QJsonDocument doc = QJsonDocument::fromJson(installedJson.toUtf8());
    const QString installed = doc.isObject() ? QString::fromUtf8(doc.toJson(QJsonDocument::Compact)) : QStringLiteral("{}");
    QString out = source;
    out.replace(QStringLiteral("@VERSION@"), QString::fromLatin1(qWebEngineChromiumVersion()));
    out.replace(QStringLiteral("@INSTALLED@"), installed);
    return out;
}

QString Backend::displayPath(const QString &path) const
{
    const QString home = QDir::homePath();
    if (path == home)
        return QStringLiteral("~");
    if (path.startsWith(home + QLatin1Char('/')))
        return QLatin1Char('~') + path.mid(home.size());
    return path;
}

QString Backend::keysText(const QString &keys) const
{
    return QKeySequence::fromString(keys, QKeySequence::PortableText).toString(QKeySequence::NativeText);
}

QString Backend::normalKeys(const QString &keys) const
{
    return QKeySequence::fromString(keys, QKeySequence::PortableText).toString(QKeySequence::PortableText);
}

QString Backend::keysFromPress(int key, int modifiers) const
{
    switch (key) {
    case Qt::Key_Control: case Qt::Key_Shift: case Qt::Key_Alt: case Qt::Key_Meta: case Qt::Key_Super_L:
    case Qt::Key_Super_R: case Qt::Key_AltGr: case Qt::Key_Hyper_L: case Qt::Key_Hyper_R: case Qt::Key_unknown: case 0:
        return QString();
    default:
        break;
    }
    // Keypad keys are the same keys as the others for a shortcut.
    const auto mods = Qt::KeyboardModifiers(modifiers) & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier | Qt::MetaModifier);
    if (key == Qt::Key_Backtab)
        return QKeySequence(QKeyCombination(mods | Qt::ShiftModifier, Qt::Key_Tab)).toString(QKeySequence::PortableText);
    return QKeySequence(QKeyCombination(mods, Qt::Key(key))).toString(QKeySequence::PortableText);
}

QString Backend::siteAgentScript() const
{
    return SiteAgent::script();
}

bool Backend::signInRefused(const QString &url) const { return SiteAgent::refused(QUrl(url)); }

QString Backend::signInAgainAt(const QString &refusedPage, const QString &cameFrom) const
{
    return QString::fromLatin1(SiteAgent::startAgainAt(QUrl(refusedPage), QUrl(cameFrom)).toEncoded());
}

QVariantList Backend::otherBrowsers() const { return OtherBrowsers::list(); }

bool Backend::openInOtherBrowser(const QString &id, const QString &url) const { return OtherBrowsers::open(id, url); }
