// The ☰ menu: windows, zoom, panels, find, save as PDF, settings.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Hermod

Popup {
    id: menu

    property var browser
    readonly property var tab: browser ? browser.currentTab : null

    component Separator: Item {
        Layout.fillWidth: true
        implicitHeight: 9
        Rectangle {
            anchors.centerIn: parent
            width: parent.width - 12
            height: 1
            color: Theme.alpha(Theme.border, 0.9)
        }
    }

    function run(fn) {
        focusBefore = null
        close()
        fn()
    }

    width: 300
    padding: 6

    background: Rectangle {
        color: Theme.surface
        radius: 12
        border.color: Theme.border
    }

    height: Math.min(implicitHeight, (browser ? browser.height : 800) - 100)
    // Opened from the keyboard or not, the first line takes the focus, so
    // Up, Down, Enter and Escape work; closed, the focus goes back.
    focus: true
    property Item focusBefore: null
    onAboutToShow: focusBefore = browser ? browser.activeFocusItem : null
    onOpened: {
        rows.contentY = 0
        const first = column.children.find(c => c.visible && c.enabled && c.activeFocusOnTab)
        if (first)
            first.forceActiveFocus(Qt.PopupFocusReason)
    }
    // Closed with Escape or a click outside (run() forgets focusBefore).
    onClosed: {
        if (focusBefore && focusBefore.visible)
            focusBefore.forceActiveFocus(Qt.PopupFocusReason)
        focusBefore = null
    }

    // Up and Down past the edge scroll the menu along.
    Connections {
        target: menu.browser
        enabled: menu.opened
        function onActiveFocusItemChanged() {
            const item = menu.browser.activeFocusItem
            if (!item || item.parent !== column)
                return
            if (item.y < rows.contentY)
                rows.contentY = item.y
            else if (item.y + item.height > rows.contentY + rows.height)
                rows.contentY = Math.min(rows.contentHeight - rows.height, item.y + item.height - rows.height)
        }
    }

    contentItem: Flickable {
        id: rows
        Accessible.role: Accessible.PopupMenu
        Accessible.name: "Hermod menu"
        implicitHeight: column.implicitHeight
        contentHeight: column.implicitHeight
        clip: true
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { policy: rows.interactive ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff }

        ColumnLayout {
            id: column
            width: rows.width
            spacing: 0

            MenuRow { Layout.fillWidth: true; icon: "plus"; text: "New tab"; shortcut: KeyMap.label("newTab"); onTriggered: menu.run(() => menu.browser.newTab("")) }
            MenuRow { Layout.fillWidth: true; icon: "window"; text: "New window"; shortcut: KeyMap.label("newWindow"); onTriggered: menu.run(() => menu.browser.app.newWindow([], false)) }
            MenuRow {
                Layout.fillWidth: true
                visible: menu.browser.ordinary && menu.browser.app.closedWindows.length > 0
                icon: "history"
                text: "Reopen the closed window"
                onTriggered: menu.run(() => menu.browser.app.reopenWindow(menu.browser.app.closedWindows[menu.browser.app.closedWindows.length - 1], menu.browser))
            }
            MenuRow { Layout.fillWidth: true; icon: "private"; text: "New private window"; shortcut: KeyMap.label("newPrivateWindow"); onTriggered: menu.run(() => menu.browser.app.newWindow([], true)) }
            MenuRow { Layout.fillWidth: true; icon: "user"; text: "Profiles"; onTriggered: menu.run(() => menu.browser.togglePanel("profiles")) }
            MenuRow { Layout.fillWidth: true; visible: !menu.browser.privateMode && !menu.browser.siteApp; icon: "user"; tint: Theme.groupColor("amber"); text: "Tabs in colours"; onTriggered: menu.run(() => menu.browser.togglePanel("colours")) }
            MenuRow { Layout.fillWidth: true; icon: "search"; text: "Search tabs"; shortcut: KeyMap.label("searchTabs"); onTriggered: menu.run(() => menu.browser.showTabSearch()) }
            Separator {}

            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 10
                Layout.rightMargin: 4
                implicitHeight: 34
                spacing: 2
                Text {
                    Layout.fillWidth: true
                    text: "Zoom"
                    color: Theme.text
                    font.pixelSize: Theme.px(13)
                }
                IconButton { icon: "minus"; tip: KeyMap.tip("Zoom out", "zoomOut"); enabled: menu.tab && !menu.tab.isNewTab; onClicked: menu.browser.zoom(-1) }
                Text {
                    Layout.preferredWidth: 46
                    horizontalAlignment: Text.AlignHCenter
                    text: menu.tab ? Math.round(menu.tab.view.zoomFactor * 100) + "%" : "100%"
                    color: Theme.text
                    font.pixelSize: Theme.px(12)
                }
                IconButton { icon: "plus"; tip: KeyMap.tip("Zoom in", "zoomIn"); enabled: menu.tab && !menu.tab.isNewTab; onClicked: menu.browser.zoom(1) }
                Rectangle { implicitWidth: 1; implicitHeight: 18; color: Theme.alpha(Theme.border, 0.9) }
                IconButton { icon: "expand"; tip: KeyMap.tip("Full screen", "fullScreen"); onClicked: menu.run(() => menu.browser.toggleFullScreen()) }
            }
            // Dark mode for websites is the user's choice, site by site
            // (or every site, in Settings).
            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 10
                Layout.rightMargin: 10
                implicitHeight: 34
                spacing: 10
                visible: menu.tab ? !menu.tab.isNewTab : false
                Icon { name: "moon"; size: 16; color: Theme.subtext }
                Text {
                    Layout.fillWidth: true
                    text: "Dark mode on this site"
                    color: Theme.text
                    font.pixelSize: Theme.px(13)
                }
                ToggleSwitch {
                    name: "Dark mode on this site"
                    checked: menu.tab ? menu.tab.darkMode : false
                    onToggled: menu.browser.toggleSiteDark()
                }
            }
            Separator {}

            MenuRow { Layout.fillWidth: true; icon: "history"; text: "History"; shortcut: KeyMap.label("history"); onTriggered: menu.run(() => menu.browser.togglePanel("history")) }
            MenuRow { Layout.fillWidth: true; icon: "bookmark"; text: "Bookmarks"; shortcut: KeyMap.label("bookmarks"); onTriggered: menu.run(() => menu.browser.togglePanel("bookmarks")) }
            MenuRow { Layout.fillWidth: true; icon: "glasses"; text: "Reading list"; onTriggered: menu.run(() => menu.browser.togglePanel("readinglist")) }
            MenuRow { Layout.fillWidth: true; visible: menu.browser ? menu.browser.ordinary : false; icon: "phone"; text: Gna.title + ": your phone"; onTriggered: menu.run(() => menu.browser.togglePanel("gna")) }
            MenuRow { Layout.fillWidth: true; visible: Sync.on; icon: "computer"; text: "Your other computers"; onTriggered: menu.run(() => menu.browser.togglePanel("sync")) }
            MenuRow { Layout.fillWidth: true; icon: "download"; text: "Downloads"; shortcut: KeyMap.label("downloads"); onTriggered: menu.run(() => menu.browser.togglePanel("downloads")) }
            Separator {}

            MenuRow { Layout.fillWidth: true; icon: "book"; text: menu.tab && menu.tab.readerOpen ? "Close reader view" : "Reader view"; shortcut: KeyMap.label("reader"); enabled: menu.tab && (menu.tab.readerable || menu.tab.readerOpen); onTriggered: menu.run(() => menu.browser.toggleReader()) }
            MenuRow { Layout.fillWidth: true; icon: "pip"; text: menu.tab && menu.tab.inPip ? "Bring the video back" : "Picture-in-picture"; shortcut: KeyMap.label("pip"); enabled: menu.tab && !menu.tab.isNewTab; onTriggered: menu.run(() => menu.browser.togglePip()) }
            MenuRow { Layout.fillWidth: true; visible: menu.browser ? !menu.browser.siteApp : false; icon: "split"; text: menu.tab && menu.tab.partner ? "End the split view" : "Split view"; shortcut: KeyMap.label("splitView"); onTriggered: menu.run(() => menu.browser.toggleSplit()) }
            MenuRow { Layout.fillWidth: true; icon: "translate"; text: menu.tab && menu.tab.translation.active ? "Translated page" : "Translate page…"; enabled: menu.tab && menu.tab.translation.possible; onTriggered: menu.run(() => menu.browser.translatePage()) }
            MenuRow { Layout.fillWidth: true; visible: Prefs.values.readAloud; icon: "speaker"; text: menu.browser && menu.browser.app.reader.active ? "Stop reading aloud" : "Read aloud"; shortcut: KeyMap.label("readAloud"); enabled: menu.tab && !menu.tab.isNewTab || menu.browser && menu.browser.app.reader.active; onTriggered: menu.run(() => menu.browser.app.reader.active ? menu.browser.app.reader.stop() : menu.browser.readAloud()) }
            MenuRow { Layout.fillWidth: true; icon: "search"; text: "Find on page"; shortcut: KeyMap.label("find"); enabled: menu.tab && !menu.tab.isNewTab; onTriggered: menu.run(() => menu.browser.openFind()) }
            MenuRow { Layout.fillWidth: true; visible: menu.browser ? menu.browser.ordinary : false; icon: "apps"; text: "Site apps"; onTriggered: menu.run(() => menu.browser.togglePanel("siteapps")) }
            MenuRow { Layout.fillWidth: true; icon: "camera"; text: "Take a screenshot"; shortcut: KeyMap.label("screenshot"); enabled: !!menu.tab; onTriggered: menu.run(() => menu.browser.takeScreenshot()) }
            MenuRow { Layout.fillWidth: true; icon: "file"; text: "Print…"; shortcut: KeyMap.label("print"); enabled: menu.tab && !menu.tab.isNewTab; onTriggered: menu.run(() => menu.browser.printPage()) }
            MenuRow { Layout.fillWidth: true; icon: "download"; text: "Save page as PDF"; enabled: menu.tab && !menu.tab.isNewTab; onTriggered: menu.run(() => menu.browser.savePdf()) }
            Separator {}

            MenuRow { Layout.fillWidth: true; icon: "shield"; text: "Ad blocking"; onTriggered: menu.run(() => menu.browser.togglePanel("adblock")) }
            MenuRow { Layout.fillWidth: true; icon: "puzzle"; text: "Extensions"; shortcut: KeyMap.label("extensions"); onTriggered: menu.run(() => menu.browser.togglePanel("extensions")) }
            MenuRow { Layout.fillWidth: true; icon: "gauge"; text: "Memory and processor"; shortcut: KeyMap.label("usage"); onTriggered: menu.run(() => menu.browser.togglePanel("usage")) }
            MenuRow { Layout.fillWidth: true; visible: menu.browser ? !menu.browser.privateMode : false; icon: "external"; text: "Chrome Web Store"; onTriggered: menu.run(() => menu.browser.newTab(menu.browser.app.chromeWebStoreUrl)) }
            MenuRow { Layout.fillWidth: true; icon: "sliders"; text: "Settings"; shortcut: KeyMap.label("settings"); onTriggered: menu.run(() => menu.browser.togglePanel("settings")) }
            MenuRow { Layout.fillWidth: true; icon: "warning"; text: "Report a problem…"; onTriggered: menu.run(() => menu.browser.togglePanel("report")) }
        }
    }
}
