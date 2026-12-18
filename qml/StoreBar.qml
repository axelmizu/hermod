// Chrome Web Store pages. The store's own "Add to Chrome" button works
// through Hermod's stand-in for Chrome's store API (data/store-shim.js);
// this bar is where Hermod asks before installing or removing, and shows
// progress. If the store doesn't use the stand-in (Google changed the store),
// the bar offers "Add to Hermod" itself.
import QtQuick
import QtQuick.Layouts
import Hermod

Rectangle {
    id: bar

    property var browser
    property var tab
    readonly property var app: browser ? browser.app : null

    // The store item whose page this is (from the address).
    readonly property string pageId: {
        const m = /^https:\/\/chromewebstore\.google\.com\/detail\/(?:[^\/?#]+\/)?([a-p]{32})(?:[\/?#]|$)/.exec(tab ? tab.url : "")
        return m ? m[1] : ""
    }
    readonly property string pageName: {
        const t = tab ? tab.title : ""
        const n = t.replace(/\s*[-–—]\s*Chrome Web Store\s*$/i, "")
        return n !== "" && n !== t ? n : "this extension"
    }
    // The store's page for an item it no longer offers.
    readonly property bool removedItem: /\/error(?:[?#]|$)/.test(tab ? tab.url : "")

    // Requests from the store (each has the call to answer).
    property var asking: null      // { call, id, name }: "Add to Chrome" was clicked
    property var removing: null    // { call, id, name }: "Remove from Chrome" was clicked
    property var completing: null  // { call, id }: approved, now installing
    property string approvedId: ""
    property string flowId: ""     // the item being added, for progress and errors
    property string flowName: ""
    property string doneId: ""     // just added: say so
    property bool storeButtonWorks: false // the store is using the stand-in
    property bool graceOver: false
    property bool confirming: false // fallback "Add to Hermod" asked to confirm

    readonly property var installedPage: {
        if (!app || pageId === "")
            return null
        app.extensions
        Prefs.values.storeExtensions
        return app.storeExtension(pageId)
    }
    readonly property var installedDone: {
        if (!app || doneId === "")
            return null
        app.extensions
        Prefs.values.storeExtensions
        return app.storeExtension(doneId)
    }
    readonly property bool busy: app !== null && flowId !== "" && app.storeBusyId === flowId
    readonly property bool failed: app !== null && flowId !== "" && app.storeErrorId === flowId && !busy
    readonly property bool fallback: !storeButtonWorks && graceOver && pageId !== "" && !removedItem

    readonly property string mode: asking ? "ask"
        : removing ? "remove"
        : busy ? "busy"
        : failed ? "failed"
        : installedDone ? "done"
        : fallback && confirming ? "confirm"
        : fallback && installedPage ? "installed"
        : fallback ? "offer"
        : ""

    function pageStarted() {
        // A new page: requests from the old one can't be answered any more.
        asking = null
        removing = null
        completing = null
        approvedId = ""
        doneId = ""
        confirming = false
        storeButtonWorks = false
        graceOver = false
        graceTimer.restart()
        if (!busy)
            flowId = ""
    }

    // A message from the store page's stand-in.
    function handle(msg) {
        if (!app || typeof msg !== "object" || msg === null)
            return
        const id = /^[a-p]{32}$/.test(msg.id || "") ? msg.id : ""
        switch (msg.op) {
        case "ready":
            storeButtonWorks = true
            break
        case "begin":
            if (id === "" || asking || completing || app.storeBusyId !== "") {
                tab.replyStore(msg.call, false, "Hermod is busy installing another extension.")
                return
            }
            asking = { call: msg.call, id: id, name: String(msg.name || "").substring(0, 80) || "this extension" }
            doneId = ""
            break
        case "complete":
            if (id === "" || id !== approvedId) {
                tab.replyStore(msg.call, false, "This install wasn't approved in Hermod.")
                return
            }
            approvedId = ""
            if (app.storeBusyId !== "") {
                tab.replyStore(msg.call, false, "Hermod is busy installing another extension.")
                return
            }
            completing = { call: msg.call, id: id }
            app.addFromStore(id)
            break
        case "uninstall": {
            const ext = id !== "" ? app.storeExtension(id) : null
            if (!ext || removing) {
                tab.replyStore(msg.call, false, "That extension isn't installed.")
                return
            }
            removing = { call: msg.call, id: id, name: ext.name }
            break
        }
        default:
            if (msg.call !== undefined)
                tab.replyStore(msg.call, false, "Hermod can't do that.")
        }
    }

    function approve() {
        approvedId = asking.id
        flowId = asking.id
        flowName = asking.name
        tab.replyStore(asking.call, true, "")
        asking = null
    }
    function decline() {
        tab.replyStore(asking.call, false, "User cancelled install")
        asking = null
    }
    function approveRemove() {
        const ext = app.storeExtension(removing.id)
        if (ext)
            app.removeExtension(ext) // also forgets the store id at once
        tab.replyStore(removing.call, true, "")
        removing = null
    }
    function declineRemove() {
        tab.replyStore(removing.call, false, "User cancelled")
        removing = null
    }


    // Is the install the store is waiting for finished?
    Timer {
        running: bar.completing !== null
        interval: 300
        repeat: true
        onTriggered: {
            const c = bar.completing
            if (bar.app.storeBusyId === c.id)
                return
            if (bar.app.storeExtension(c.id)) {
                bar.completing = null
                bar.doneId = c.id
                bar.tab.replyStore(c.call, true, "")
            } else if (bar.app.storeErrorId === c.id) {
                bar.completing = null
                bar.tab.replyStore(c.call, false, bar.app.storeError)
            }
        }
    }
    // Give the store a moment to start using the stand-in before offering
    // the fallback button.
    Timer {
        id: graceTimer
        interval: 4000
        onTriggered: bar.graceOver = true
    }
    // Keep the store's idea of what's installed up to date.
    Connections {
        target: bar.app
        function onExtensionsChanged() { bar.tab.pushStoreInstalled() }
    }

    onPageIdChanged: confirming = false

    visible: mode !== "" && tab && !tab.isPrivate && app && app.extensionManager !== null
    z: 5
    anchors.horizontalCenter: parent.horizontalCenter
    anchors.bottom: parent.bottom
    anchors.bottomMargin: 18
    width: Math.min(parent.width - 24, 640)
    height: column.implicitHeight + 24
    radius: 14
    color: Theme.surface
    border.color: mode === "failed" ? Theme.alpha(Theme.danger, 0.7) : Theme.alpha(Theme.accent, 0.55)

    ColumnLayout {
        id: column
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.margins: 14
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            Text {
                text: "ᚼ"
                color: Theme.accent
                font.pixelSize: 22
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    color: Theme.text
                    font.pixelSize: Theme.px(13)
                    font.weight: Font.DemiBold
                    text: {
                        switch (bar.mode) {
                        case "ask": return "Add " + bar.asking.name + " to Hermod?"
                        case "remove": return "Remove " + bar.removing.name + " from Hermod?"
                        case "busy": return (bar.app.extensionInstalling ? "Installing " : "Downloading ") + bar.flowName + "…"
                        case "failed": return bar.flowName + " couldn't be added"
                        case "done": return bar.installedDone.name + " is in Hermod"
                        case "confirm": return "Add " + bar.pageName + " to Hermod?"
                        case "installed": return bar.installedPage.name + " is in Hermod"
                        case "offer": return "Hermod can install " + bar.pageName
                        }
                        return ""
                    }
                }
                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    color: bar.mode === "failed" ? Theme.danger : Theme.subtext
                    font.pixelSize: Theme.px(12)
                    text: {
                        switch (bar.mode) {
                        case "ask":
                        case "confirm": return "It will be able to see and change the pages you visit. Many Chrome extensions only partly work in Hermod."
                        case "remove": return "Its settings will be deleted."
                        case "busy": return "From the Chrome Web Store."
                        case "failed": return bar.app.storeError
                        case "done": return "It's switched on. Its button is on the toolbar; manage it in Extensions."
                        case "installed": return (bar.installedPage.enabled ? "It's switched on." : "It's switched off.") + " Manage it in Extensions."
                        case "offer": return "The store's button doesn't work here at the moment: use this one."
                        }
                        return ""
                    }
                }
            }
            Btn {
                visible: ["ask", "remove", "confirm"].indexOf(bar.mode) >= 0
                text: "Cancel"
                onClicked: {
                    if (bar.mode === "ask")
                        bar.decline()
                    else if (bar.mode === "remove")
                        bar.declineRemove()
                    else
                        bar.confirming = false
                }
            }
            Btn {
                visible: bar.mode !== "busy"
                primary: ["ask", "confirm", "offer"].indexOf(bar.mode) >= 0
                danger: bar.mode === "remove"
                text: {
                    switch (bar.mode) {
                    case "ask":
                    case "confirm": return "Add"
                    case "remove": return "Remove"
                    case "failed": return "OK"
                    case "offer": return "Add to Hermod"
                    }
                    return "Manage"
                }
                onClicked: {
                    switch (bar.mode) {
                    case "ask": bar.approve(); break
                    case "remove": bar.approveRemove(); break
                    case "failed": bar.flowId = ""; break
                    case "offer": bar.confirming = true; break
                    case "confirm":
                        bar.confirming = false
                        bar.flowId = bar.pageId
                        bar.flowName = bar.pageName
                        bar.app.addFromStore(bar.pageId)
                        break
                    default:
                        bar.browser.panelPage = "extensions"
                    }
                }
            }
            IconButton {
                visible: bar.mode === "done" || bar.mode === "installed"
                implicitWidth: 28
                implicitHeight: 28
                icon: "close"
                iconSize: 11
                tip: "Close"
                onClicked: {
                    bar.doneId = ""
                    bar.graceOver = false
                }
            }
        }

        // Extensions that use blocking rules can't work here (see ExtensionsView).
        Text {
            readonly property var ext: bar.mode === "done" ? bar.installedDone : bar.mode === "installed" ? bar.installedPage : null
            Layout.fillWidth: true
            visible: ext !== null && ext.usesBlockingRules
            wrapMode: Text.WordWrap
            color: Theme.warning
            font.pixelSize: Theme.px(12)
            text: "This extension blocks content with a Chrome feature Hermod's web engine can't run yet, so it won't block anything. Hermod's own ad blocking (the shield on the toolbar) does that job."
        }
    }
}
