// Tab search (Ctrl+Shift+A, or the button beside the tabs): find an open
// tab of any window by typing part of its title or address, one closed
// lately in this window, or a window closed lately. Private windows list only private tabs, and normal
// windows only normal ones.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Hermod

Popup {
    id: search

    property var browser
    property var entries: []
    property int highlighted: 0
    // A screen reader hears the tab picked with Up and Down.
    onHighlightedChanged: {
        const e = matches[highlighted]
        if (e && opened)
            Accessible.announce(e.title + (e.url ? ", " + e.url : ""))
    }
    readonly property var matches: {
        const words = field.text.toLowerCase().split(/\s+/).filter(w => w !== "")
        return entries.filter(e => {
            const text = (e.title + " " + e.url + " " + (e.words || "")).toLowerCase()
            return words.every(w => text.indexOf(w) >= 0)
        })
    }

    function show() {
        const out = []
        for (const w of browser.app.windows) {
            if (w.privateMode !== browser.privateMode || w.siteApp)
                continue
            for (const t of w.tabs)
                out.push({ tab: t, window: w, title: t.title, url: t.isNewTab ? "" : Backend.displayUrl(t.url),
                           closedUrl: "", here: w === browser, current: t === w.currentTab })
        }
        // This window's tabs first, then the others; recently closed last.
        out.sort((a, b) => (b.here - a.here))
        for (const e of browser.closedTabs.slice().reverse())
            out.push({ tab: null, window: null, title: Backend.displayUrl(e.url), url: "Closed lately", closedUrl: e.url, closedContainer: e.container,
                       here: false, current: false })
        for (const w of browser.ordinary ? browser.app.closedWindows.slice().reverse() : []) {
            const first = w.tabs.find(t => t.active) || w.tabs[0], more = w.tabs.length - 1
            out.push({ tab: null, window: null, title: (first.title || Backend.displayUrl(first.url)) + (more > 0 ? " and " + more + " more" : ""),
                       url: "Window closed lately", words: w.tabs.map(t => t.title + " " + Backend.displayUrl(t.url)).join(" "),
                       closedWindow: w, closedUrl: "", here: false, current: false })
        }
        entries = out
        field.text = ""
        highlighted = 0
        x = Math.round((parent.width - width) / 2)
        y = 52
        open()
        field.forceActiveFocus()
    }
    function choose(i) {
        const e = matches[i]
        if (!e)
            return
        if (Backend.debugConsole())
            console.log("[tabs] search", JSON.stringify(field.text), "chose", e.tab ? e.tab.url : e.closedWindow ? "a closed window" : "closed " + e.closedUrl)
        close()
        if (e.tab) {
            e.window.activate(e.tab)
            if (e.window !== browser) {
                e.window.raise()
                e.window.requestActivate()
            }
        } else if (e.closedWindow) {
            browser.app.reopenWindow(e.closedWindow, browser)
        } else {
            browser.newTab(e.closedUrl, false, false, false, e.closedContainer || "")
        }
    }

    parent: Overlay.overlay
    width: Math.min(560, parent.width - 40)
    height: Math.min(440, 64 + Math.max(1, matches.length) * 46)
    padding: 8
    modal: true
    dim: false
    focus: true

    background: Rectangle {
        color: Theme.surface
        radius: 12
        border.color: Theme.border
    }

    contentItem: ColumnLayout {
        spacing: 6

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 38
            radius: 9
            color: Theme.alpha(Theme.text, 0.06)
            border.color: Theme.accent
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 11
                anchors.rightMargin: 11
                spacing: 9
                Icon { name: "search"; size: 14; color: Theme.subtext }
                TextInput {
                    id: field
                    Layout.fillWidth: true
                    color: Theme.text
                    selectionColor: Theme.alpha(Theme.accent, 0.4)
                    font.pixelSize: Theme.px(14)
                    clip: true
                    onTextChanged: search.highlighted = 0
                    Keys.onUpPressed: search.highlighted = Math.max(0, search.highlighted - 1)
                    Keys.onDownPressed: search.highlighted = Math.min(search.matches.length - 1, search.highlighted + 1)
                    Keys.onReturnPressed: search.choose(search.highlighted)
                    Keys.onEnterPressed: search.choose(search.highlighted)
                    Keys.onEscapePressed: search.close()
                    Text {
                        visible: field.text === ""
                        text: "Search open tabs"
                        color: Theme.subtext
                        font: field.font
                    }
                }
            }
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: search.matches
            currentIndex: search.highlighted
            onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)
            delegate: Rectangle {
                required property var modelData
                required property int index
                width: list.width
                height: 46
                radius: 8
                color: index === search.highlighted ? Theme.alpha(Theme.accent, 0.18)
                       : rowArea.containsMouse ? Theme.alpha(Theme.text, 0.06) : "transparent"
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 10
                    Item {
                        implicitWidth: 16
                        implicitHeight: 16
                        Image {
                            id: icon
                            anchors.fill: parent
                            source: modelData.tab && modelData.tab.view && modelData.tab.view.icon ? modelData.tab.view.icon : ""
                            sourceSize: Qt.size(32, 32)
                            visible: status === Image.Ready
                        }
                        Icon {
                            anchors.centerIn: parent
                            size: 15
                            name: modelData.tab ? (modelData.tab.isNewTab ? "search" : "globe") : modelData.closedWindow ? "window" : "history"
                            color: Theme.subtext
                            visible: !icon.visible
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1
                        Text {
                            Layout.fillWidth: true
                            text: modelData.title
                            elide: Text.ElideRight
                            color: Theme.text
                            font.pixelSize: Theme.px(13)
                        }
                        Text {
                            Layout.fillWidth: true
                            visible: text !== ""
                            text: modelData.url + (modelData.tab && !modelData.here ? " · another window" : "")
                            elide: Text.ElideMiddle
                            color: Theme.subtext
                            font.pixelSize: Theme.px(11)
                        }
                    }
                    Text {
                        visible: modelData.current && modelData.here
                        text: "Open"
                        color: Theme.subtext
                        font.pixelSize: Theme.px(11)
                    }
                }
                MouseArea {
                    id: rowArea
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: search.choose(index)
                }
            }
            Text {
                anchors.centerIn: parent
                visible: search.matches.length === 0
                text: "No open tab matches"
                color: Theme.subtext
                font.pixelSize: Theme.px(13)
            }
        }
    }
}
