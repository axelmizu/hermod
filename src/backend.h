// Hermod: the small native part of the browser. It reads the ValkyrieOS
// settings (theme, accent, text size) and follows their changes, turns what
// is typed in the address bar into a URL, and does the few things QML cannot.
#pragma once

#include "wallpaper.h"

#include <QHash>

#include <QFileSystemWatcher>
#include <QObject>
#include <QTimer>
#include <QStringList>
#include <QVariantMap>

class QNetworkAccessManager;

class Backend : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantMap osSettings READ osSettings NOTIFY osSettingsChanged)
    // The desktop wallpaper for the new-tab page: { still: file URL or "",
    // animated: the still is a GIF, video: file URL of a live video or "" }.
    Q_PROPERTY(QVariantMap wallpaper READ wallpaper NOTIFY wallpaperChanged)
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString downloadsDir READ downloadsDir CONSTANT)
    Q_PROPERTY(QString screenshotPath READ screenshotPath CONSTANT)
    Q_PROPERTY(QString screenshotPanel READ screenshotPanel CONSTANT)
    // True after Tab, F6, Up or Down is pressed, false after a click or
    // touch: focus rings show only for people moving around with the keyboard.
    Q_PROPERTY(bool keyboardNavigation READ keyboardNavigation NOTIFY keyboardNavigationChanged)

public:
    explicit Backend(QObject *parent = nullptr);

    QVariantMap osSettings() const { return m_os; }
    QVariantMap wallpaper() const;
    // The wallpaper of one screen, by its name (QScreen::name): its own, or
    // the one of every screen. Changes come with wallpaperChanged too.
    Q_INVOKABLE QVariantMap wallpaperFor(const QString &screen) const;
    QString version() const;
    QString downloadsDir() const;
    bool keyboardNavigation() const { return m_keyboardNavigation; }
    // For a problem report: Hermod's, Qt's and the engine's versions, the
    // system and the desktop, one per line. Nothing about the person.
    Q_INVOKABLE QString problemDetails() const;
    // GitHub's page for a new report on Hermod, with problemDetails filled in.
    Q_INVOKABLE QString problemReportUrl() const;
    // For checking the look without a screen: HERMOD_SCREENSHOT=file.png
    // saves the first window and quits; HERMOD_SCREENSHOT_PANEL opens a
    // panel (history, bookmarks, downloads, settings or menu) first, or
    // "devtools" opens the developer tools of the first tab.
    QString screenshotPath() const;
    QString screenshotPanel() const;
    Q_INVOKABLE int screenshotDelay() const;
    // HERMOD_DEBUG_CONSOLE=1: print pages' console messages to stderr.
    Q_INVOKABLE bool debugConsole() const;
    // For tests without a screen. HERMOD_SCREENSHOT_TAB=n shows tab n (from
    // 0) 3 s before the screenshot; HERMOD_TEST_GRANT=notifications allows
    // sites' notification requests without asking; HERMOD_IMPORT=browser
    // starts importing from it when the import page opens.
    Q_INVOKABLE int screenshotTab() const;
    Q_INVOKABLE QStringList testGrants() const;
    Q_INVOKABLE QString importAtStartup() const;
    // HERMOD_TEST_WELCOME=skip: no welcome on a new profile.
    Q_INVOKABLE QString testWelcome() const;
    // HERMOD_TEST_STEPS="ms:action:argument;...": things the first window
    // does that many ms after it opens (zoom:1, printPage, moveCurrentTab:1,
    // selectTab:2, click:x,y, drag:x1,y1,x2,y2, ...) as [{ at, action, argument }].
    Q_INVOKABLE QVariantList testSteps() const;
    // A mouse press at one point of window, moves to the other, release.
    Q_INVOKABLE void dragForTest(QObject *window, qreal x1, qreal y1, qreal x2, qreal y2) const;
    // For HERMOD_TEST_STEPS: the pointer moves to x, y, no button down.
    // A press in picture-in-picture's window, passed on to the page as a key
    // no page uses: only then may it play sound.
    Q_INVOKABLE void pressForPage(QObject *view) const;
    bool eventFilter(QObject *object, QEvent *event) override;
    Q_INVOKABLE void hoverForTest(QObject *window, qreal x, qreal y) const;
    // One step of a drag ("down", "move" or "up" with the left button), to
    // look at the window in the middle of it; or "wheel" one notch down.
    // Into full screen and out of it. A maximized window stays maximized
    // meanwhile: Qt's showFullScreen and showMaximized drop that and ask for
    // it again before leaving full screen, which Odin turns down, so the
    // window came back in another place and not maximized.
    Q_INVOKABLE void setFullScreen(QObject *window, bool on) const;
    Q_INVOKABLE void mouseForTest(QObject *window, const QString &kind, qreal x, qreal y) const;
    // Types text into window's focused item ("\n" is Return).
    Q_INVOKABLE void typeForTest(QObject *window, const QString &text) const;
    // Presses a shortcut like "Ctrl+Alt+S" in window, as the desktop would.
    Q_INVOKABLE void keyForTest(QObject *window, const QString &keys) const;

    // Address bar text to a URL: a web address, a local path, or a search
    // with searchTemplate (%s is replaced by the text).
    Q_INVOKABLE QString inputToUrl(const QString &text, const QString &searchTemplate) const;
    // A URL as shown in the address bar while it is not being edited.
    Q_INVOKABLE QString displayUrl(const QString &url) const;
    // The same but complete, for editing; and a site's name for messages
    // (Addresses). host is the name things are kept under.
    Q_INVOKABLE QString editableUrl(const QString &url) const;
    Q_INVOKABLE QString siteName(const QString &url) const;
    Q_INVOKABLE QString host(const QString &url) const;
    // scheme://host[:port], the part of a URL site permissions belong to.
    Q_INVOKABLE QString origin(const QString &url) const;
    // HTTPS-only mode's rules (https.h): is the host on this computer or the
    // local network, and the https:// address for an http:// one.
    Q_INVOKABLE bool isLocalHost(const QString &host) const;
    Q_INVOKABLE QString httpsUrl(const QString &url) const;
    // Tab sleeping: seconds out of sight before a tab is frozen ("freeze")
    // or unloaded ("unload"). HERMOD_TAB_SLEEP=freeze,unload changes them
    // (for tests).
    Q_INVOKABLE int tabSleepAfter(const QString &step) const;
    Q_INVOKABLE QString localPath(const QString &url) const;
    // Keyboard shortcuts (qml/KeyMap.qml): keys as people read them, written
    // one way however they came ("ctrl+t" -> "Ctrl+T"), and from a key press
    // ("" while only Ctrl, Shift, Alt or Super is down).
    Q_INVOKABLE QString keysText(const QString &keys) const;
    Q_INVOKABLE QString normalKeys(const QString &keys) const;
    Q_INVOKABLE QString keysFromPress(int key, int modifiers) const;
    // A folder or file as people read it: ~/Downloads for /home/name/Downloads.
    Q_INVOKABLE QString displayPath(const QString &path) const;
    Q_INVOKABLE QString searchUrl(const QString &text, const QString &searchTemplate) const;

    Q_INVOKABLE bool isDefaultBrowser() const;
    Q_INVOKABLE void makeDefaultBrowser() const;
    Q_INVOKABLE void showInFolder(const QString &filePath) const;
    // secret: marked as a password, which clipboard histories leave out, and
    // taken off the clipboard after a minute if it's still there.
    Q_INVOKABLE void copyText(const QString &text, bool secret) const;
    Q_INVOKABLE bool fileExists(const QString &filePath) const;
    // A screenshot (an ItemGrabResult's image): the part rect of it (in the
    // image's pixels; all of it if empty) saved as a PNG in Downloads and
    // copied. Returns the file, or "" if it couldn't be saved.
    Q_INVOKABLE QString saveScreenshot(const QVariant &image, const QRectF &rect, const QString &host) const;

    // Extensions. prepareExtension takes the file or folder the user picked
    // (a path or file:// URL) and returns { path, error }: a .crx file is
    // unpacked to a plain zip first, since Qt installs only zips and folders.
    Q_INVOKABLE QVariantMap prepareExtension(const QString &fileOrUrl) const;
    // From an extension folder's manifest.json: { name (translated), version,
    // icon (file:// URL, biggest toolbar icon), optionsPage, manifestVersion,
    // usesBlockingRules }.
    Q_INVOKABLE QVariantMap extensionManifest(const QString &dir) const;
    // Chrome Web Store: download extension storeId (the 32 letters at the end
    // of its store address) from Google's update server, as Chrome does.
    // Ends with storeDownloadFinished.
    Q_INVOKABLE void downloadStoreExtension(const QString &storeId);
    // The stand-in for Chrome's store API (data/store-shim.js), given the
    // installed store items as JSON.
    Q_INVOKABLE QString storeShim(const QString &installedJson) const;
    // The script giving Google's sign-in Firefox's user agent (SiteAgent).
    Q_INVOKABLE QString siteAgentScript() const;
    // Google's page saying it turned Hermod away, where to sign in instead
    // (SiteAgent), and the browsers to do it in (OtherBrowsers).
    Q_INVOKABLE bool signInRefused(const QString &url) const;
    Q_INVOKABLE QString signInAgainAt(const QString &refusedPage, const QString &cameFrom) const;
    Q_INVOKABLE QVariantList otherBrowsers() const;
    Q_INVOKABLE bool openInOtherBrowser(const QString &id, const QString &url) const;
    // Reader view: Mozilla Readability's scripts ("readerable", "readability")
    // and the page made of the article it found (Reader::page).
    Q_INVOKABLE QString readerScript(const QString &name) const;
    // The page's side of saved passwords (data/passwords.js), after Qt
    // WebChannel's client, which it uses.
    Q_INVOKABLE QString passwordScript() const;
    // Choosing a part of a page to hide (data/picker.js), for the page's
    // isolated world.
    Q_INVOKABLE QString pickerScript() const;
    Q_INVOKABLE QString readerPage(const QVariantMap &article, const QVariantMap &look) const;
    // For HERMOD_INSTALL_EXTENSION (tests and scripts): a file to install at startup.
    Q_INVOKABLE QString installAtStartup() const;

    // A command line argument (URL or file path) to a URL.
    static QString argumentToUrl(const QString &arg);

signals:
    // A mouse button or key goes to a page, or a finger has left it: view is
    // its WebEngineView, which gets it right after this.
    void pagePressed(QObject *view);
    void osSettingsChanged();
    void keyboardNavigationChanged();
    void wallpaperChanged();
    void storeDownloadFinished(const QString &storeId, const QString &path, const QString &error);
    // From a second start: open these URLs. mode is "tab",
    // "window" or "private".
    void openRequested(const QStringList &urls, const QString &mode);
    // SIGTERM, SIGINT or SIGHUP: Hermod should quit (Main.quit saves first).
    void quitRequested();

private:
    QNetworkAccessManager *m_network = nullptr;
    void reload();
    void updateWallpaper();

    QString m_path;
    bool m_keyboardNavigation = false;
    QFileSystemWatcher m_watcher;
    QVariantMap m_os;
    QStringList m_wallpaperFolders; // wallpaper_folder may repeat
    Wallpaper m_wallpaper;
    QHash<QString, Wallpaper> m_screenWallpapers;
    // Time of day, slideshows and thumbnails the desktop makes later change
    // the wallpaper without a settings change.
    QTimer m_wallpaperTimer;
};
