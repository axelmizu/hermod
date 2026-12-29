// Hermod — Browser, for ValkyrieOS.
//
// One process serves every window: a second start hands its URLs
// to the running one over a local socket and exits, so that two processes
// never share the same browser profile on disk.

#include "adblock.h"
#include "backend.h"
#include "desktopapps.h"
#include "extensionupdates.h"
#include "firefoxlogins.h"
#include "gna.h"
#include "importer.h"
#include "mpris.h"
#include "notifier.h"
#include "passwordcheck.h"
#include "passwords.h"
#include "pip.h"
#include "printer.h"
#include "profiles.h"
#include "safestorage.h"
#include "siteapps.h"
#include "sitedata.h"
#include "offline.h"
#include "spellcheck.h"
#include "scamcheck.h"
#include "securedns.h"
#include "speech.h"
#include "sync.h"
#include "screenshare.h"
#include "filechooser.h"
#include "downloadfiles.h"
#include "usage.h"
#include "swipe.h"
#include "odinicon.h"
#include "translator.h"

#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QIcon>
#include <QLocalServer>
#include <QLocalSocket>
#include <QPointer>
#include <QWindow>
#include <QQmlApplicationEngine>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QtWebEngineQuick/qtwebenginequickglobal.h>

#include <csignal>
#include <cstdio>
#include <sys/socket.h>
#include <unistd.h>

// SIGTERM, SIGINT or SIGHUP (a shutdown, a logout, Ctrl+C) quit Hermod the
// normal way, so it saves the open tabs and doesn't take it for a crash.
// The handler only writes a byte; the quitting happens in the event loop.
static int signalSockets[2] = { -1, -1 };

static void onQuitSignal(int)
{
    const char byte = 1;
    [[maybe_unused]] const ssize_t written = ::write(signalSockets[1], &byte, 1);
}

static void quitOnSignals(QGuiApplication &app, Backend &backend)
{
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, signalSockets) != 0)
        return;
    auto *notifier = new QSocketNotifier(signalSockets[0], QSocketNotifier::Read, &app);
    QObject::connect(notifier, &QSocketNotifier::activated, &app, [&backend] {
        char byte;
        [[maybe_unused]] const ssize_t got = ::read(signalSockets[0], &byte, 1);
        emit backend.quitRequested();
    });
    struct sigaction action {};
    action.sa_handler = onQuitSignal;
    sigemptyset(&action.sa_mask);
    action.sa_flags = SA_RESTART;
    for (const int sig : { SIGTERM, SIGINT, SIGHUP })
        sigaction(sig, &action, nullptr);
}

// The browser was called Heimdall before 0.1.0, which is also the name of
// the ValkyrieOS lock screen. Its settings, cookies, extensions, history and
// bookmarks move once to the new name. Returns false while a Heimdall is
// still open, since two browsers must never use the same profile.
static bool moveFromHeimdall()
{
    const QString config = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
            + QStringLiteral("/valkyrieos/");
    const QString oldConfig = config + QStringLiteral("heimdall.conf");
    const QString newConfig = config + QStringLiteral("hermod.conf");
    const QString oldData = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
            + QStringLiteral("/valkyrieos/heimdall");
    const QString newData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);

    const bool moveConfig = QFileInfo::exists(oldConfig) && !QFileInfo::exists(newConfig);
    const bool moveData = QFileInfo::exists(oldData) && !QFileInfo::exists(newData);
    if (!moveConfig && !moveData)
        return true;

    QLocalSocket heimdall;
    heimdall.connectToServer(QStringLiteral("heimdall-%1").arg(getuid()));
    if (heimdall.waitForConnected(500))
        return false;

    if (moveConfig && !QFile::rename(oldConfig, newConfig))
        qWarning("Couldn't move %s to %s", qPrintable(oldConfig), qPrintable(newConfig));
    if (moveData) {
        if (!QDir().rename(oldData, newData)) {
            qWarning("Couldn't move %s to %s", qPrintable(oldData), qPrintable(newData));
        } else {
            // The web profile's folder is named after its storage name.
            const QString oldProfile = newData + QStringLiteral("/QtWebEngine/heimdall");
            const QString newProfile = newData + QStringLiteral("/QtWebEngine/hermod");
            if (QFileInfo::exists(oldProfile) && !QFileInfo::exists(newProfile)
                && !QDir().rename(oldProfile, newProfile))
                qWarning("Couldn't move %s to %s", qPrintable(oldProfile), qPrintable(newProfile));
        }
    }
    return true;
}

// Ends every page while the QML engine is still there. A page that ends
// answers what it was last asked (runJavaScript), and an answer that comes
// once the engine is going crashes Hermod as it quits.
static void endPages(const QQmlApplicationEngine &engine)
{
    QList<QPointer<QObject>> ending;
    const auto windows = QGuiApplication::topLevelWindows();
    for (QWindow *window : windows)
        ending.append(window);
    // Translation's, which is in no window.
    const auto roots = engine.rootObjects();
    for (const QObject *root : roots) {
        const auto children = root->findChildren<QObject *>();
        for (QObject *child : children) {
            if (child->inherits("QQuickWebEngineView"))
                ending.append(child);
        }
    }
    for (const auto &object : std::as_const(ending))
        delete object.data();
}

int main(int argc, char *argv[])
{
    QCoreApplication::setOrganizationName(QStringLiteral("valkyrieos"));
    QCoreApplication::setApplicationName(QStringLiteral("hermod"));

    // Started by Hermod itself, to read Firefox's saved passwords in a
    // process without Chromium (src/firefoxlogins.h).
    if (argc == 3 && qstrcmp(argv[1], FirefoxLogins::argument) == 0) {
        QCoreApplication helper(argc, argv);
        return FirefoxLogins::run(QString::fromLocal8Bit(argv[2]));
    }
    QCoreApplication::setApplicationVersion(QStringLiteral(HERMOD_VERSION));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Hermod — Browser"));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption newWindow(QStringLiteral("new-window"),
                                       QStringLiteral("Open a new window."));
    const QCommandLineOption privateWindow(QStringLiteral("private"),
                                           QStringLiteral("Open a new private window."));
    const QCommandLineOption profileOption(QStringLiteral("profile"),
                                           QStringLiteral("Use this profile (\"default\" is the first one)."),
                                           QStringLiteral("name"));
    parser.addOption(newWindow);
    parser.addOption(privateWindow);
    const QCommandLineOption siteAppOption(QStringLiteral("site-app"),
                                           QStringLiteral("Open this site app, as its menu entry does."),
                                           QStringLiteral("id"));
    parser.addOption(profileOption);
    parser.addOption(siteAppOption);
    parser.addPositionalArgument(QStringLiteral("urls"), QStringLiteral("Pages to open."),
                                 QStringLiteral("[url...]"));

    // The profile comes first: every folder is named after it.
    QString profile;
    SiteApp siteApp;
    {
        QStringList arguments;
        for (int i = 0; i < argc; ++i)
            arguments << QString::fromLocal8Bit(argv[i]);
        parser.parse(arguments); // what's wrong in them is told by process() below
        if (parser.isSet(siteAppOption)) {
            siteApp = DesktopApps::find(parser.value(siteAppOption));
            if (siteApp.id.isEmpty()) {
                fprintf(stderr, "There's no site app called \"%s\".\n", qPrintable(parser.value(siteAppOption)));
                return 1;
            }
            // The profile it was installed from, whatever else is asked for.
            if (!siteApp.profile.isEmpty() && !Profiles::validId(siteApp.profile))
                return 1;
            profile = siteApp.profile;
        } else if (parser.isSet(profileOption)) {
            bool known = false;
            profile = Profiles::find(parser.value(profileOption), &known);
            if (!known) {
                fprintf(stderr, "There's no profile called \"%s\".\n", qPrintable(parser.value(profileOption)));
                return 1;
            }
        } else if (!parser.positionalArguments().isEmpty()) {
            profile = Profiles::forLinks();
        }
        QCoreApplication::setApplicationName(Profiles::applicationName(profile));
    }
    // Every control is drawn by Hermod itself; the Basic style is the one
    // made for that.
    qputenv("QT_QUICK_CONTROLS_STYLE", "Basic");
    // Chromium reads its spelling dictionaries from Hermod's folder (SpellCheck).
    SpellCheck::prepareEnvironment();
    // Chromium's own media player on the bus (MPRIS) is off: it calls itself
    // "hermod", can't show the window, and plays private windows' media to
    // the desktop too. Hermod's own (Mpris) does it instead.
    {
        QByteArray flags = qgetenv("QTWEBENGINE_CHROMIUM_FLAGS");
        static const QByteArray disable = "--disable-features=";
        if (!flags.contains("HardwareMediaKeyHandling")) {
            const qsizetype at = flags.indexOf(disable);
            if (at >= 0)
                flags.insert(at + disable.size(), "HardwareMediaKeyHandling,");
            else
                flags += (flags.isEmpty() ? QByteArray() : QByteArray(" ")) + disable + "HardwareMediaKeyHandling";
            qputenv("QTWEBENGINE_CHROMIUM_FLAGS", flags);
        }
    }

    // Odin cuts off a window that sets its icon the way Qt does (src/odinicon.h).
    OdinIcon::apply();

    Translator::registerScheme();
    Speech::registerScheme();
    Offline::registerScheme();
    QtWebEngineQuick::initialize();
    QGuiApplication app(argc, argv);
    QGuiApplication::setDesktopFileName(QStringLiteral("org.valkyrieos.Browser"));
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/org.valkyrieos.Browser.svg")));

    // The ValkyrieOS font: Inter when it is installed, Noto Sans otherwise.
    QFont font = QGuiApplication::font();
    font.setFamily(QFontDatabase::families().contains(QStringLiteral("Inter"))
                           ? QStringLiteral("Inter")
                           : QStringLiteral("Noto Sans"));
    QGuiApplication::setFont(font);

    parser.process(app);

    QStringList urls;
    for (const QString &arg : parser.positionalArguments())
        urls << Backend::argumentToUrl(arg);
    if (!siteApp.id.isEmpty())
        urls = { siteApp.id };
    const QString mode = !siteApp.id.isEmpty()       ? QStringLiteral("app")
            : parser.isSet(privateWindow)            ? QStringLiteral("private")
            : parser.isSet(newWindow)                ? QStringLiteral("window")
                                                     : QStringLiteral("tab");

    const QString serverName = Profiles::serverName(profile);
    {
        QLocalSocket socket;
        socket.connectToServer(serverName);
        if (socket.waitForConnected(500)) {
            QByteArray message = mode.toUtf8();
            for (const QString &url : std::as_const(urls))
                message += '\n' + url.toUtf8();
            socket.write(message);
            socket.waitForBytesWritten(2000);
            socket.disconnectFromServer();
            return 0;
        }
    }

    if (profile.isEmpty() && !moveFromHeimdall()) {
        qCritical("Heimdall is still open. Close it, then start Hermod again: "
                  "Hermod takes over its settings, history and bookmarks.");
        return 1;
    }

    Backend backend;

    QLocalServer::removeServer(serverName);
    QLocalServer server;
    server.setSocketOptions(QLocalServer::UserAccessOption);
    server.listen(serverName);
    QObject::connect(&server, &QLocalServer::newConnection, &server, [&server, &backend]() {
        while (QLocalSocket *client = server.nextPendingConnection()) {
            QObject::connect(client, &QLocalSocket::disconnected, client, [client, &backend]() {
                const QString message = QString::fromUtf8(client->readAll());
                client->deleteLater();
                // Only asking whether this profile runs (Profiles::isRunning).
                if (message.isEmpty())
                    return;
                const QStringList lines = message.split(QLatin1Char('\n'));
                QStringList requested;
                for (qsizetype i = 1; i < lines.size(); ++i)
                    if (!lines.at(i).isEmpty())
                        requested << lines.at(i);
                emit backend.openRequested(requested, lines.value(0, QStringLiteral("tab")));
            });
        }
    });

    Profiles profiles(profile);
    SiteApps siteApps(profile);
    Networks networks;
    Gna gna(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation), backend.downloadsDir(), &networks);
    AdBlocker adblock;
    Notifier notifier;
    Printer printer;
    Importer importer;
    SiteData siteData;
    Offline offline;
    SpellCheck spellCheck;
    Mpris mpris;
    Pip pip;
    // The languages fetched are every profile's: kept with the first one.
    Translator translator(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/valkyrieos/")
                          + Profiles::applicationName(QString()) + QStringLiteral("/translation"));
    Speech speech(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/valkyrieos/")
                  + Profiles::applicationName(QString()) + QStringLiteral("/speech"));
    // The lists of scam and malware sites are every profile's too.
    ScamCheck scamCheck(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/valkyrieos/")
                        + Profiles::applicationName(QString()) + QStringLiteral("/scamlists"));
    SecureDns secureDns;
    const QString passwordsFile = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/passwords.sqlite");
    Passwords passwords(passwordsFile, SafeStorage::hermodSecret);
    PasswordCheck passwordCheck(&passwords);
    ExtensionUpdates extensionUpdates(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/extension-updates"));

    ScreenShare screenShare;
    FileChooser fileChooser;
    DownloadFiles downloadFiles;
    Usage usage;
    Sync sync(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/bookmark-copies"),
              SafeStorage::hermodSecret);

    qmlRegisterSingletonInstance("Hermod", 1, 0, "Backend", &backend);
    qmlRegisterSingletonInstance("Hermod", 1, 0, "Pip", &pip);
    qmlRegisterSingletonInstance("Hermod", 1, 0, "Profiles", &profiles);
    qmlRegisterSingletonInstance("Hermod", 1, 0, "SiteApps", &siteApps);
    qmlRegisterSingletonInstance("Hermod", 1, 0, "Gna", &gna);
    qmlRegisterSingletonInstance("Hermod", 1, 0, "AdBlock", &adblock);
    qmlRegisterSingletonInstance("Hermod", 1, 0, "Notifier", &notifier);
    qmlRegisterSingletonInstance("Hermod", 1, 0, "Printer", &printer);
    qmlRegisterSingletonInstance("Hermod", 1, 0, "Importer", &importer);
    qmlRegisterSingletonInstance("Hermod", 1, 0, "SiteData", &siteData);
    qmlRegisterSingletonInstance("Hermod", 1, 0, "Offline", &offline);
    qmlRegisterSingletonInstance("Hermod", 1, 0, "SpellCheck", &spellCheck);
    qmlRegisterSingletonInstance("Hermod", 1, 0, "Mpris", &mpris);
    qmlRegisterSingletonInstance("Hermod", 1, 0, "Passwords", &passwords);
    qmlRegisterSingletonInstance("Hermod", 1, 0, "PasswordCheck", &passwordCheck);
    qmlRegisterSingletonInstance("Hermod", 1, 0, "ExtensionUpdates", &extensionUpdates);
    qmlRegisterSingletonInstance("Hermod", 1, 0, "Translator", &translator);
    qmlRegisterSingletonInstance("Hermod", 1, 0, "Speech", &speech);
    qmlRegisterSingletonInstance("Hermod", 1, 0, "ScamCheck", &scamCheck);
    qmlRegisterSingletonInstance("Hermod", 1, 0, "SecureDns", &secureDns);
    qmlRegisterSingletonInstance("Hermod", 1, 0, "Sync", &sync);
    qmlRegisterSingletonInstance("Hermod", 1, 0, "ScreenShare", &screenShare);
    qmlRegisterSingletonInstance("Hermod", 1, 0, "FileChooser", &fileChooser);
    qmlRegisterSingletonInstance("Hermod", 1, 0, "DownloadFiles", &downloadFiles);
    qmlRegisterSingletonInstance("Hermod", 1, 0, "Usage", &usage);
    qmlRegisterType<SwipeWatcher>("Hermod", 1, 0, "SwipeWatcher");

    QQmlApplicationEngine engine;
    // Store.qml's database (QtQuick.LocalStorage names its file after the
    // MD5 of the database name).
    const QString database = engine.offlineStorageDatabaseFilePath(QStringLiteral("heimdall")) + QStringLiteral(".sqlite");
    importer.setDatabaseFile(database);
    sync.setDatabaseFile(database);
    sync.setPasswordsFile(passwordsFile);
    engine.setInitialProperties({ { QStringLiteral("startupUrls"), urls },
                                  { QStringLiteral("startupMode"), mode } });
    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
    if (engine.rootObjects().isEmpty())
        return 1;
    // From here Main.qml answers Backend.quitRequested; before, a signal
    // ends Hermod the default way.
    quitOnSignals(app, backend);
    const int code = app.exec();
    endPages(engine);
    return code;
}
