// Hermod's root: the browser profiles, the windows, and the downloads
// shared by all windows.
import QtQuick
import QtWebEngine
import Hermod

QtObject {
    id: app

    property var startupUrls: []
    property string startupMode: "tab"

    property var windows: []
    property var lastActiveWindow: null
    property var lastNormalWindow: null

    property ListModel downloads: ListModel {}
    property var downloadObjects: ({})
    property int nextDownloadId: 1
    property int activeDownloads: 0
    property real downloadProgress: 0

    // Cookies, cache and site data on disk, in
    // ~/.local/share/valkyrieos/hermod/QtWebEngine/hermod.
    property WebEngineProfilePrototype persistentPrototype: WebEngineProfilePrototype {
        storageName: "hermod"
        httpCacheType: WebEngineProfile.DiskHttpCache
        persistentCookiesPolicy: WebEngineProfile.AllowPersistentCookies
        persistentPermissionsPolicy: WebEngineProfile.PersistentPermissionsPolicy.StoreInMemory
    }
    // Private windows: no storage name, so it is kept in memory only and
    // gone when Hermod closes.
    property WebEngineProfilePrototype privatePrototype: WebEngineProfilePrototype {
        persistentPermissionsPolicy: WebEngineProfile.PersistentPermissionsPolicy.StoreInMemory
    }
    property var persistentProfile: null
    property var privateProfile: null

    // ---- extensions (normal windows only: Qt has none for private profiles)

    property var extensionManager: null
    // [{ info, id, name, description, version, icon, enabled, error, popupUrl, optionsUrl }]
    property var extensions: []
    property bool extensionInstalling: false
    readonly property string chromeWebStoreUrl: "https://chromewebstore.google.com/category/extensions"
    // Chrome Web Store installs: the one in progress, and the last failure.
    property string storeBusyId: ""
    property string storeErrorId: ""
    property string storeError: ""
    property string pendingStoreId: ""
    readonly property var enabledExtensionIds: Prefs.values.enabledExtensions.split(",").filter(x => x !== "")

    function setEnabledExtensionIds(ids) {
        Prefs.values.enabledExtensions = ids.filter((x, i) => x !== "" && ids.indexOf(x) === i).join(",")
    }
    function refreshExtensions() {
        if (!extensionManager) {
            extensions = []
            return
        }
        const out = []
        for (const info of extensionManager.extensions) {
            // Only what the user installed (not Chromium's own PDF viewer and such).
            if (!info.isInstalled)
                continue
            const m = Backend.extensionManifest(info.path)
            out.push({
                info: info, id: info.id,
                name: info.name && info.name.indexOf("__MSG_") !== 0 ? info.name : (m.name || "Extension"),
                description: m.description || info.description || "",
                version: m.version || "", icon: m.icon || "",
                enabled: info.isEnabled, loaded: info.isLoaded, error: info.error || "",
                popupUrl: info.actionPopupUrl.toString(),
                optionsUrl: m.optionsPage ? "chrome-extension://" + info.id + "/" + m.optionsPage : "",
                usesBlockingRules: m.usesBlockingRules === true
            })
        }
        out.sort((a, b) => a.name.localeCompare(b.name))
        extensions = out
    }
    function setUpExtensions() {
        const manager = persistentProfile.extensionManager
        if (!manager)
            return
        extensionManager = manager
        manager.loadFinished.connect(extensionLoaded)
        manager.installFinished.connect(extensionInstalled)
        manager.uninstallFinished.connect(function (info) {
            setEnabledExtensionIds(enabledExtensionIds.filter(x => x !== info.id))
            refreshExtensions()
        })
        manager.unloadFinished.connect(refreshExtensions)
        for (const info of manager.extensions)
            extensionLoaded(info)
        const startupInstall = Backend.installAtStartup()
        if (/^[a-p]{32}$/.test(startupInstall))
            addFromStore(startupInstall)
        else if (startupInstall !== "")
            installExtension(startupInstall)
    }
    function extensionLoaded(info) {
        if (info.isLoaded && !info.isEnabled && enabledExtensionIds.indexOf(info.id) >= 0)
            extensionManager.setExtensionEnabled(info, true)
        refreshExtensions()
    }
    function installExtension(fileOrUrl, storeId) {
        const r = Backend.prepareExtension(fileOrUrl)
        if (r.error) {
            storeFailed(storeId || "", r.error)
            notify(r.error)
            return
        }
        pendingStoreId = storeId || ""
        extensionInstalling = true
        extensionManager.installExtension(r.path)
    }
    function extensionInstalled(info) {
        extensionInstalling = false
        const storeId = pendingStoreId
        pendingStoreId = ""
        if (!info.isInstalled) {
            const e = info.error || ""
            const message = /manifest.?version/i.test(e)
                    ? "This extension is made for Chrome's older system (Manifest V2). Hermod needs a Manifest V3 version."
                    : "The extension couldn't be installed" + (e ? ": " + e : ".")
            storeFailed(storeId, message)
            notify(message)
            return
        }
        if (storeId !== "") {
            storeBusyId = ""
            const pairs = Prefs.values.storeExtensions.split(",").filter(x => x !== "" && x.split(":")[0] !== storeId)
            Prefs.values.storeExtensions = pairs.concat([storeId + ":" + info.id]).join(",")
        }
        setEnabledExtensionIds(enabledExtensionIds.concat([info.id]))
        if (info.isLoaded && !info.isEnabled)
            extensionManager.setExtensionEnabled(info, true)
        refreshExtensions()
        const added = extensions.find(x => x.id === info.id)
        notify((added ? added.name : "The extension") + " is installed")
    }
    function setExtensionEnabled(ext, on) {
        extensionManager.setExtensionEnabled(ext.info, on)
        setEnabledExtensionIds(on ? enabledExtensionIds.concat([ext.id])
                                  : enabledExtensionIds.filter(x => x !== ext.id))
        refreshExtensions()
    }
    function removeExtension(ext) {
        Prefs.values.storeExtensions = Prefs.values.storeExtensions.split(",")
                .filter(x => x !== "" && x.split(":")[1] !== ext.id).join(",")
        extensionManager.uninstallExtension(ext.info)
    }

    // ---- Chrome Web Store

    // The installed extension that came from this store item, or null.
    function storeExtension(storeId) {
        for (const pair of Prefs.values.storeExtensions.split(",")) {
            const [sid, eid] = pair.split(":")
            if (sid === storeId)
                return extensions.find(x => x.id === eid) || null
        }
        return null
    }
    // What the store page is told is installed: { storeId: { name, enabled, version } }.
    function storeInstalledMap() {
        const map = {}
        for (const pair of Prefs.values.storeExtensions.split(",")) {
            const [sid, eid] = pair.split(":")
            const ext = extensions.find(x => x.id === eid)
            if (sid && ext)
                map[sid] = { name: ext.name, enabled: ext.enabled, version: ext.version || "" }
        }
        return map
    }
    function addFromStore(storeId) {
        if (!extensionManager || storeBusyId !== "")
            return
        storeBusyId = storeId
        storeErrorId = ""
        storeError = ""
        Backend.downloadStoreExtension(storeId)
    }
    function storeFailed(storeId, message) {
        if (storeId === "")
            return
        storeBusyId = ""
        storeErrorId = storeId
        storeError = message
    }
    property Connections storeConnections: Connections {
        target: Backend
        function onStoreDownloadFinished(storeId, path, error) {
            if (error !== "")
                app.storeFailed(storeId, error)
            else
                app.installExtension(path, storeId)
        }
    }
    function notify(message) {
        if (lastActiveWindow)
            lastActiveWindow.showNotice(message)
    }

    property Component windowComponent: Component {
        BrowserWindow {}
    }

    // Some sites (Google sign-in among them) turn away browsers that name
    // the Qt web engine in their user agent; the rest of it is Chrome's.
    function setUpProfile(profile) {
        profile.httpUserAgent = profile.httpUserAgent.replace(/ QtWebEngine\/\S+/, "")
        profile.downloadRequested.connect(app.startDownload)
        // Sites' notifications go to the desktop's notification service.
        profile.presentNotification.connect(notification => Notifier.present(notification))
        return profile
    }

    // A site's notification was clicked: show a tab of that site, in the
    // window used last if it has one.
    function showSite(origin) {
        const host = Backend.host(origin)
        const order = windows.slice().sort((a, b) => (b === lastActiveWindow) - (a === lastActiveWindow))
        for (const w of order) {
            const t = w.tabs.find(t => !t.isNewTab && Backend.host(t.url) === host)
            if (t) {
                w.activate(t)
                w.raise()
                w.requestActivate()
                return
            }
        }
        if (lastActiveWindow) {
            lastActiveWindow.raise()
            lastActiveWindow.requestActivate()
        }
    }
    property Connections notifierConnections: Connections {
        target: Notifier
        function onClicked(origin) { app.showSite(origin) }
    }

    // ---- windows

    function newWindow(urls, isPrivate) {
        const w = windowComponent.createObject(null, { app: app, privateMode: isPrivate })
        windows = windows.concat([w])
        if (urls && urls.length > 0)
            for (let i = 0; i < urls.length; i++)
                w.newTab(urls[i], i > 0)
        else
            w.newTab("")
        windowActivated(w)
        return w
    }
    function windowActivated(w) {
        lastActiveWindow = w
        if (!w.privateMode)
            lastNormalWindow = w
    }
    function windowClosing(w) {
        if (!w.privateMode && windows.filter(x => x !== w && !x.privateMode).length === 0)
            Store.saveSession(w.sessionTabs())
        windows = windows.filter(x => x !== w)
        if (lastActiveWindow === w)
            lastActiveWindow = windows.length ? windows[windows.length - 1] : null
        if (lastNormalWindow === w)
            lastNormalWindow = windows.filter(x => !x.privateMode).pop() || null
        Qt.callLater(() => w.destroy())
    }
    function quit() {
        const w = lastNormalWindow
        if (w)
            Store.saveSession(w.sessionTabs())
        Qt.quit()
    }

    // ---- downloads (saved to ~/Downloads)

    function downloadIndex(id) {
        for (let i = 0; i < downloads.count; i++)
            if (downloads.get(i).did === id)
                return i
        return -1
    }
    function downloadStatus(d) {
        switch (d.state) {
        case WebEngineDownloadRequest.DownloadCompleted: return "done"
        case WebEngineDownloadRequest.DownloadCancelled: return "cancelled"
        case WebEngineDownloadRequest.DownloadInterrupted: return "failed"
        }
        return d.isPaused ? "paused" : "progress"
    }
    function refreshDownloadStats() {
        let active = 0, received = 0, total = 0
        for (let i = 0; i < downloads.count; i++) {
            const e = downloads.get(i)
            if (e.status === "progress" || e.status === "paused") {
                active++
                received += e.received
                total += e.total > 0 ? e.total : e.received
            }
        }
        activeDownloads = active
        downloadProgress = total > 0 ? received / total : 0
    }
    function startDownload(d) {
        const id = nextDownloadId++
        d.accept()
        downloadObjects[id] = d
        downloads.insert(0, {
            did: id, fileName: d.downloadFileName, dir: d.downloadDirectory,
            received: Number(d.receivedBytes), total: Number(d.totalBytes),
            status: "progress", reason: ""
        })
        const update = function () {
            const i = downloadIndex(id)
            if (i < 0)
                return
            downloads.set(i, {
                fileName: d.downloadFileName, dir: d.downloadDirectory,
                received: Number(d.receivedBytes), total: Number(d.totalBytes),
                status: downloadStatus(d), reason: d.interruptReasonString || ""
            })
            refreshDownloadStats()
        }
        d.receivedBytesChanged.connect(update)
        d.totalBytesChanged.connect(update)
        d.stateChanged.connect(update)
        d.isPausedChanged.connect(update)
        d.isFinishedChanged.connect(function () {
            update()
            if (d.state === WebEngineDownloadRequest.DownloadCompleted && lastActiveWindow)
                lastActiveWindow.showNotice("Downloaded " + d.downloadFileName)
        })
        refreshDownloadStats()
        if (lastActiveWindow)
            lastActiveWindow.showNotice("Downloading " + d.downloadFileName)
    }
    function pauseDownload(id) { if (downloadObjects[id]) downloadObjects[id].pause() }
    function resumeDownload(id) { if (downloadObjects[id]) downloadObjects[id].resume() }
    function cancelDownload(id) { if (downloadObjects[id]) downloadObjects[id].cancel() }
    function clearFinishedDownloads() {
        for (let i = downloads.count - 1; i >= 0; i--) {
            const e = downloads.get(i)
            if (e.status !== "progress" && e.status !== "paused") {
                delete downloadObjects[e.did]
                downloads.remove(i)
            }
        }
        refreshDownloadStats()
    }
    function formatBytes(n) {
        if (n < 1024) return n + " B"
        if (n < 1024 * 1024) return (n / 1024).toFixed(0) + " KB"
        if (n < 1024 * 1024 * 1024) return (n / 1024 / 1024).toFixed(1) + " MB"
        return (n / 1024 / 1024 / 1024).toFixed(2) + " GB"
    }

    // ---- links from outside ("valkyrie-browser URL" while Hermod is open)

    property Connections backendConnections: Connections {
        target: Backend
        function onOpenRequested(urls, mode) {
            if (mode === "private") {
                app.newWindow(urls, true)
                return
            }
            const w = mode === "window" ? null : app.lastNormalWindow
            if (!w) {
                app.newWindow(urls, false)
                return
            }
            if (urls.length > 0)
                for (let i = 0; i < urls.length; i++)
                    w.newTab(urls[i], i > 0)
            else
                w.newTab("")
            w.raise()
            w.requestActivate()
        }
    }

    Component.onCompleted: {
        persistentProfile = setUpProfile(persistentPrototype.instance())
        privateProfile = setUpProfile(privatePrototype.instance())
        AdBlock.attach(persistentProfile)
        AdBlock.attach(privateProfile)
        setUpExtensions()
        if (startupMode === "private")
            newWindow(startupUrls, true)
        else if (startupUrls.length > 0)
            newWindow(startupUrls, false)
        else if (Prefs.values.startup === "restore")
            newWindow(Store.loadSession().map(t => t.url), false)
        else
            newWindow([], false)
    }
}
