// One tab: the web page, with the new-tab page, permission prompts, the
// certificate warning and the link preview drawn over it.
import QtQuick
import QtQuick.Layouts
import QtWebEngine
import Hermod

Item {
    id: tab

    property var browser
    property var profile
    property string initialUrl: ""
    property string hoveredLink: ""
    property bool crashed: false
    property alias view: web

    readonly property string url: web.url.toString()
    readonly property bool isNewTab: url === ""
    readonly property bool isPrivate: profile ? profile.offTheRecord : false
    readonly property string title: isNewTab ? (isPrivate ? "Private tab" : "New tab")
                                             : (web.title !== "" ? web.title : Backend.displayUrl(url))

    anchors.fill: parent
    visible: false

    // Ad blocking: the style sheet that hides ad boxes, given to the next
    // page as it is created (in an isolated world the page can't see).
    function applyCosmetics(pageUrl) {
        const scripts = web.userScripts
        for (const old of scripts.find("hermod-adblock"))
            scripts.remove(old)
        const source = AdBlock.cosmeticScript(pageUrl)
        if (Backend.debugConsole())
            console.log("[adblock] hiding script for", pageUrl, source.length, "chars, ready:", AdBlock.ready)
        if (source === "")
            return
        const script = WebEngine.script()
        script.name = "hermod-adblock"
        script.sourceCode = source
        script.injectionPoint = WebEngineScript.DocumentCreation
        script.worldId = WebEngineScript.ApplicationWorld
        script.runsOnSubFrames = false
        scripts.insert(script)
    }
    // Chrome Web Store: a stand-in for Chrome's private store API, so the
    // store's own "Add to Chrome" button works (see data/store-shim.js).
    readonly property bool onStore: Backend.host(url) === "chromewebstore.google.com"
    function applyStoreScript(pageUrl) {
        const scripts = web.userScripts
        for (const old of scripts.find("hermod-store"))
            scripts.remove(old)
        const app = tab.browser ? tab.browser.app : null
        if (Backend.host(pageUrl) !== "chromewebstore.google.com" || tab.isPrivate || !app || !app.extensionManager)
            return
        const script = WebEngine.script()
        script.name = "hermod-store"
        script.sourceCode = Backend.storeShim(JSON.stringify(app.storeInstalledMap()))
        script.injectionPoint = WebEngineScript.DocumentCreation
        script.worldId = WebEngineScript.MainWorld
        script.runsOnSubFrames = false
        scripts.insert(script)
    }
    function replyStore(call, ok, value) {
        const installed = JSON.stringify(tab.browser.app.storeInstalledMap())
        web.runJavaScript("window.__hermodStore && window.__hermodStore.reply(" + Number(call) + ", " + (ok ? "true" : "false")
                          + ", " + JSON.stringify(String(value)) + ", " + installed + ")")
    }
    function pushStoreInstalled() {
        if (tab.onStore)
            web.runJavaScript("window.__hermodStore && window.__hermodStore.setInstalled("
                              + JSON.stringify(tab.browser.app.storeInstalledMap()) + ")")
    }

    // In case the page was created before the script arrived.
    function ensureCosmetics() {
        web.runJavaScript("!!window.__hermodCosmetic", WebEngineScript.ApplicationWorld, function (applied) {
            if (Backend.debugConsole())
                console.log("[adblock] hiding script ran before load finished:", applied)
            if (applied)
                return
            const source = AdBlock.cosmeticScript(tab.url)
            if (Backend.debugConsole())
                console.log("[adblock] late hiding script", source.length, "chars")
            if (source !== "")
                web.runJavaScript(source, WebEngineScript.ApplicationWorld)
        })
    }

    function record() {
        if (!isPrivate && !isNewTab)
            Store.addVisit(url, web.title)
    }

    WebEngineView {
        id: web
        anchors.fill: parent
        visible: !tab.isNewTab
        profile: tab.profile

        settings.fullScreenSupportEnabled: true
        settings.pluginsEnabled: true
        settings.pdfViewerEnabled: true
        settings.scrollAnimatorEnabled: true
        settings.screenCaptureEnabled: true

        onLoadingChanged: function (info) {
            if (info.status === WebEngineView.LoadStartedStatus) {
                AdBlock.resetCount(info.url.toString())
                tab.applyCosmetics(info.url.toString())
                tab.applyStoreScript(info.url.toString())
                storeBar.pageStarted()
            } else if (info.status === WebEngineView.LoadSucceededStatus) {
                tab.crashed = false
                tab.record()
                tab.ensureCosmetics()
            }
        }
        // Pages that change their address without loading (most web apps).
        onUrlChanged: if (!loading) tab.record()
        onTitleChanged: if (!tab.isPrivate && title !== "") Store.setTitle(tab.url, title)
        onNewWindowRequested: function (request) { tab.browser.handleNewWindow(request, tab) }
        onFullScreenRequested: function (request) {
            request.accept()
            tab.browser.setPageFullScreen(request.toggleOn)
        }
        onPermissionRequested: function (permission) { permissionBar.enqueue(permission) }
        onCertificateError: function (error) {
            if (error.overridable && error.isMainFrame) {
                error.defer()
                certWarning.show(error)
            } else {
                error.rejectCertificate()
            }
        }
        onContextMenuRequested: function (request) {
            request.accepted = true
            tab.browser.showContextMenu(request, tab)
        }
        onJavaScriptConsoleMessage: function (level, message, line, source) {
            // Only our own script on the store's own pages can talk to Hermod.
            if (source === "userscript:hermod-store" && message.startsWith("hermod-store:") && tab.onStore) {
                try {
                    storeBar.handle(JSON.parse(message.substring(15)))
                } catch (e) {
                    console.warn("store message:", e)
                }
                return
            }
            if (Backend.debugConsole())
                console.log("[page]", message, "(" + source + ":" + line + ")")
        }
        onFindTextFinished: function (result) { tab.browser.findResult(result) }
        onLinkHovered: function (hovered) { tab.hoveredLink = hovered.toString() }
        onRenderProcessTerminated: function (status, code) {
            if (status !== WebEngineView.NormalTerminationStatus)
                tab.crashed = true
        }
        onPdfPrintingFinished: function (filePath, success) {
            tab.browser.showNotice(success ? "Saved as PDF in Downloads" : "The page could not be saved")
        }

        Component.onCompleted: {
            if (tab.initialUrl !== "") {
                tab.applyCosmetics(tab.initialUrl)
                tab.applyStoreScript(tab.initialUrl)
                url = tab.initialUrl
            }
        }
    }

    NewTabPage {
        anchors.fill: parent
        visible: tab.isNewTab
        browser: tab.browser
    }

    PermissionBar {
        id: permissionBar
    }


    // The lists finished loading (at startup, or after an update).
    Connections {
        target: AdBlock
        function onEngineChanged() {
            if (!web.loading && /^https?:/.test(tab.url))
                tab.ensureCosmetics()
        }
    }

    StoreBar {
        id: storeBar
        browser: tab.browser
        tab: tab
    }

    CertWarning {
        id: certWarning
        anchors.fill: parent
    }

    // The page's process died (out of memory, or a crash).
    Rectangle {
        anchors.fill: parent
        visible: tab.crashed
        color: Theme.surface
        MouseArea { anchors.fill: parent }
        ColumnLayout {
            anchors.centerIn: parent
            spacing: 12
            Icon { Layout.alignment: Qt.AlignHCenter; name: "warning"; size: 40; color: Theme.warning }
            Text {
                Layout.alignment: Qt.AlignHCenter
                text: "This page stopped working"
                color: Theme.text
                font.pixelSize: Theme.px(18)
            }
            Btn {
                Layout.alignment: Qt.AlignHCenter
                text: "Reload"
                primary: true
                onClicked: { tab.crashed = false; web.reload() }
            }
        }
    }

    // Where a link leads, while the pointer is on it.
    Rectangle {
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: 6
        visible: tab.hoveredLink !== "" && !tab.isNewTab
        width: Math.min(linkText.implicitWidth + 20, parent.width * 0.6)
        height: 26
        radius: 7
        color: Theme.raised
        border.color: Theme.border
        Text {
            id: linkText
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            verticalAlignment: Text.AlignVCenter
            text: tab.hoveredLink
            elide: Text.ElideMiddle
            color: Theme.subtext
            font.pixelSize: Theme.px(11)
        }
    }
}
