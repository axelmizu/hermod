// Reader view: the page's article alone (Mozilla Readability found it; see
// Tab.openReader and src/reader.cpp), over the page, in Hermod's colours.
// Nothing of the page runs in it: JavaScript is off and its policy lets
// only pictures and media load. A link clicked opens in the tab.
import QtQuick
import QtQuick.Layouts
import QtWebEngine
import Hermod

Rectangle {
    id: reader

    property var owner   // the Tab
    property string html
    property string baseUrl
    property bool loaded: false
    readonly property var view: web

    // Text size: the view's zoom, kept for every page.
    readonly property var sizes: [0.8, 0.9, 1.0, 1.1, 1.25, 1.4, 1.6, 1.8]
    function resize(step) {
        const i = sizes.indexOf(Prefs.values.readerZoom)
        const at = i >= 0 ? i : sizes.indexOf(1.0)
        Prefs.values.readerZoom = sizes[Math.max(0, Math.min(sizes.length - 1, at + step))]
    }
    // Our script runs, apart from the page (it has no JavaScript of its own).
    function setFont(font) {
        Prefs.values.readerFont = font
        web.runJavaScript("document.documentElement.dataset.font = " + JSON.stringify(font), WebEngineScript.ApplicationWorld)
    }

    color: Theme.bg

    WebEngineView {
        id: web
        anchors.fill: parent
        profile: reader.owner.profile
        zoomFactor: Prefs.values.readerZoom
        backgroundColor: Theme.bg
        settings.javascriptEnabled: false
        settings.pluginsEnabled: false
        settings.javascriptCanOpenWindows: false
        settings.localContentCanAccessFileUrls: false
        settings.localContentCanAccessRemoteUrls: false

        Component.onCompleted: loadHtml(reader.html, reader.baseUrl)
        onLoadingChanged: function (info) {
            if (info.status === WebEngineView.LoadSucceededStatus)
                reader.loaded = true
        }
        // The article loads once; after that a click opens its link in the
        // tab, and nothing else (a page's refresh, say) goes anywhere.
        onNavigationRequested: function (request) {
            if (!reader.loaded || !request.isMainFrame)
                return
            const u = request.url.toString()
            request.reject()
            if (request.navigationType === WebEngineNavigationRequest.LinkClickedNavigation && /^(https?|file|ftp):/i.test(u))
                reader.owner.leaveReader(u)
        }
        onNewWindowRequested: function (request) {
            const u = request.requestedUrl.toString()
            if (request.userInitiated && /^(https?|file|ftp):/i.test(u))
                reader.owner.browser.openInNewTab(u, request.destination === WebEngineNewWindowRequest.InNewBackgroundTab)
        }
        onContextMenuRequested: function (request) {
            request.accepted = true
            const link = request.linkUrl.toString()
            const items = []
            if (link !== "" && /^(https?|file|ftp):/i.test(link))
                items.push({ text: "Open link in new tab", icon: "plus", action: () => reader.owner.browser.openInNewTab(link, true) },
                           { text: "Copy link address", icon: "copy", action: () => web.triggerWebAction(WebEngineView.CopyLinkToClipboard) })
            if (request.mediaType === ContextMenuRequest.MediaTypeImage)
                items.push({ text: "Copy image", icon: "copy", action: () => web.triggerWebAction(WebEngineView.CopyImageToClipboard) },
                           { text: "Save image", icon: "download", action: () => web.triggerWebAction(WebEngineView.DownloadImageToDisk) })
            if (request.selectedText !== "")
                items.push({ text: "Copy", icon: "copy", action: () => web.triggerWebAction(WebEngineView.Copy) })
            if (Prefs.values.readAloud) {
                const read = reader.owner.browser.app.reader, text = request.selectedText, x = request.position.x / web.zoomFactor, y = request.position.y / web.zoomFactor
                items.push(text !== "" ? { text: "Read the selected text aloud", icon: "speaker", action: () => read.start(reader.owner, "selection", 0, 0, text) }
                                       : { text: "Read aloud from here", icon: "speaker", action: () => read.start(reader.owner, "point", x, y) })
            }
            if (items.length > 0)
                items.push({ separator: true })
            items.push({ text: "Close reader view", icon: "close", action: () => reader.owner.closeReader() })
            const p = web.mapToItem(reader.owner.browser.contentItem, request.position.x, request.position.y)
            reader.owner.browser.showMenu(p.x, p.y, items)
        }
    }

    component ToolButton: Rectangle {
        id: button
        property string label
        property string icon
        property string tip
        property bool on: false
        property alias font: labelText.font
        signal clicked()
        implicitWidth: 34
        implicitHeight: 30
        radius: 8
        color: on ? Theme.alpha(Theme.accent, 0.22) : area.containsMouse ? Theme.alpha(Theme.text, 0.09) : "transparent"
        Text {
            id: labelText
            anchors.centerIn: parent
            visible: button.label !== ""
            text: button.label
            color: Theme.text
            font.pixelSize: Theme.px(13)
        }
        Icon {
            anchors.centerIn: parent
            visible: button.icon !== ""
            name: button.icon
            size: 15
            color: Theme.text
        }
        Pressable {
            name: button.tip || button.label
            id: area
            anchors.fill: parent
            hoverEnabled: true
            onActivated: button.clicked()
        }
        Tip { text: button.tip; shown: area.containsMouse }
    }

    // The bar at the top right: text size, the font, and back to the page.
    Rectangle {
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.margins: 12
        width: tools.implicitWidth + 10
        height: 38
        radius: 11
        color: Theme.surface
        border.color: Theme.border
        Row {
            id: tools
            anchors.centerIn: parent
            spacing: 2
            ToolButton { icon: "minus"; tip: "Smaller text"; onClicked: reader.resize(-1) }
            ToolButton { icon: "plus"; tip: "Larger text"; onClicked: reader.resize(1) }
            ToolButton {
                label: "Aa"
                on: Prefs.values.readerFont === "serif"
                font.family: "serif"
                tip: on ? "Plain font" : "Serif font"
                onClicked: reader.setFont(on ? "sans" : "serif")
            }
            ToolButton { visible: Prefs.values.readAloud; icon: "speaker"; tip: KeyMap.tip("Read aloud", "readAloud"); onClicked: reader.owner.browser.readAloud() }
            Rectangle { width: 1; height: 20; color: Theme.border; anchors.verticalCenter: parent.verticalCenter }
            ToolButton { icon: "close"; tip: KeyMap.tip("Close reader view", "reader"); onClicked: reader.owner.closeReader() }
        }
    }
}
