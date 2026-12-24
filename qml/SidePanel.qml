// The panel that slides in on the right: history, bookmarks, downloads,
// settings and the pages they open.
import QtQuick
import QtQuick.Layouts
import Hermod

Rectangle {
    id: panel
    readonly property alias pageItem: pageLoader.item

    property var browser
    readonly property string page: browser ? browser.panelPage : ""
    readonly property bool shown: page !== ""
    property string shownPage: ""
    readonly property var titles: ({
        "history": "History", "bookmarks": "Bookmarks", "readinglist": "Reading list",
        "downloads": "Downloads", "extensions": "Extensions", "adblock": "Ad blocking", "settings": "Settings",
        "import": "Import from another browser", "permissions": "Site permissions",
        "cleardata": "Clear browsing data", "shortcuts": "Search shortcuts",
        "passwords": "Passwords",
        "profiles": "Profiles",
        "colours": "Tabs in colours",
        "siteapps": "Site apps",
        "sync": "Sync",
        "report": "Report a problem",
        "keys": "Keyboard shortcuts",
        "usage": "Memory and processor",
        "gna": Gna.title
    })

    onPageChanged: {
        if (page !== "")
            shownPage = page
    }

    // Opened, its first control takes the keyboard focus, and Escape closes
    // it; closed, the focus goes back where it was.
    property Item focusBefore: null
    onShownChanged: {
        if (shown) {
            const f = browser.activeFocusItem
            focusBefore = f && !within(f) ? f : null
        } else {
            if (within(browser.activeFocusItem) || !browser.activeFocusItem || browser.activeFocusItem === browser.contentItem) {
                if (focusBefore)
                    focusBefore.forceActiveFocus(Qt.OtherFocusReason)
                else if (browser.view)
                    browser.view.forceActiveFocus()
            }
            focusBefore = null
        }
    }
    function within(item) {
        for (let p = item; p; p = p.parent)
            if (p === panel)
                return true
        return false
    }
    function focusInside() {
        if (!shown || !pageLoader.item || within(browser.activeFocusItem))
            return
        const f = pageLoader.item.nextItemInFocusChain(true)
        let inside = false
        for (let p = f; p; p = p.parent)
            if (p === pageLoader.item)
                inside = true
        if (inside)
            f.forceActiveFocus(Qt.OtherFocusReason)
        else
            closeButton.forceActiveFocus(Qt.OtherFocusReason)
        Accessible.announce(titles[shownPage] || "")
    }
    Keys.onEscapePressed: browser.panelPage = ""

    // The control with the keyboard focus is scrolled into view, in whatever
    // list or page of the panel it is.
    Connections {
        target: panel.browser
        function onActiveFocusItemChanged() {
            const item = panel.browser.activeFocusItem
            if (!item || !panel.within(item))
                return
            for (let p = item.parent; p && p !== panel; p = p.parent) {
                if (p.contentItem !== undefined && p.contentY !== undefined && p.flickableDirection !== undefined) {
                    const y = item.mapToItem(p.contentItem, 0, 0).y
                    const top = p.originY, bottom = p.originY + Math.max(0, p.contentHeight - p.height)
                    if (y < p.contentY + 4)
                        p.contentY = Math.max(top, y - 12)
                    else if (y + item.height > p.contentY + p.height - 4)
                        p.contentY = Math.min(bottom, y + item.height - p.height + 12)
                    return
                }
            }
        }
    }
    Accessible.role: Accessible.Pane
    Accessible.name: titles[shownPage] || ""

    color: Theme.surface
    border.color: Theme.border
    radius: 12
    opacity: shown ? 1 : 0
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: Theme.animMed } }
    transform: Translate {
        x: panel.shown ? 0 : 28
        Behavior on x { NumberAnimation { duration: Theme.animMed; easing.type: Easing.OutCubic } }
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onWheel: function (wheel) { wheel.accepted = true }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 14
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            Text {
                Layout.fillWidth: true
                text: panel.titles[panel.shownPage] || ""
                color: Theme.text
                font.pixelSize: Theme.px(17)
                font.weight: Font.DemiBold
            }
            IconButton {
                id: closeButton
                icon: "close"
                iconSize: 13
                tip: "Close"
                name: "Close " + (panel.titles[panel.shownPage] || "")
                onClicked: panel.browser.panelPage = ""
            }
        }

        Loader {
            id: pageLoader
            Layout.fillWidth: true
            Layout.fillHeight: true
            active: panel.visible
            onLoaded: Qt.callLater(panel.focusInside)
            sourceComponent: panel.shownPage === "history" ? historyView
                           : panel.shownPage === "bookmarks" ? bookmarksView
                           : panel.shownPage === "readinglist" ? readingListView
                           : panel.shownPage === "downloads" ? downloadsView
                           : panel.shownPage === "extensions" ? extensionsView
                           : panel.shownPage === "adblock" ? adblockView
                           : panel.shownPage === "settings" ? settingsView
                           : panel.shownPage === "import" ? importView
                           : panel.shownPage === "permissions" ? permissionsView
                           : panel.shownPage === "cleardata" ? clearDataView
                           : panel.shownPage === "shortcuts" ? shortcutsView
                           : panel.shownPage === "passwords" ? passwordsView
                           : panel.shownPage === "profiles" ? profilesView
                           : panel.shownPage === "colours" ? coloursView
                           : panel.shownPage === "siteapps" ? siteAppsView
                           : panel.shownPage === "sync" ? syncView
                           : panel.shownPage === "gna" ? gnaView
                           : panel.shownPage === "report" ? reportView
                           : panel.shownPage === "keys" ? keysView
                           : panel.shownPage === "usage" ? usageView : null
        }
    }

    Component { id: historyView; HistoryView { browser: panel.browser } }
    Component { id: bookmarksView; BookmarksView { browser: panel.browser } }
    Component { id: readingListView; ReadingListView { browser: panel.browser } }
    Component { id: downloadsView; DownloadsView { browser: panel.browser } }
    Component { id: extensionsView; ExtensionsView { browser: panel.browser } }
    Component { id: adblockView; AdBlockView { browser: panel.browser } }
    Component { id: settingsView; SettingsView { browser: panel.browser } }
    Component { id: importView; ImportView { browser: panel.browser } }
    Component { id: permissionsView; PermissionsView { browser: panel.browser } }
    Component { id: clearDataView; ClearDataView { browser: panel.browser } }
    Component { id: shortcutsView; ShortcutsView { browser: panel.browser } }
    Component { id: passwordsView; PasswordsView { browser: panel.browser } }
    Component { id: profilesView; ProfilesView { browser: panel.browser } }
    Component { id: coloursView; ColoursView { browser: panel.browser } }
    Component { id: siteAppsView; SiteAppsView { browser: panel.browser } }
    Component { id: syncView; SyncView { browser: panel.browser } }
    Component { id: gnaView; GnaView { browser: panel.browser } }
    Component { id: reportView; ReportView { browser: panel.browser } }
    Component { id: keysView; KeysView { browser: panel.browser } }
    Component { id: usageView; UsageView { browser: panel.browser } }
}
