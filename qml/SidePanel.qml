// The panel that slides in on the right: history, bookmarks, downloads,
// settings and the pages they open.
import QtQuick
import QtQuick.Layouts
import Hermod

Rectangle {
    id: panel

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
        "siteapps": "Site apps",
        "sync": "Sync",
        "gna": Gna.title
    })

    onPageChanged: if (page !== "") shownPage = page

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
                icon: "close"
                iconSize: 13
                tip: "Close"
                onClicked: panel.browser.panelPage = ""
            }
        }

        Loader {
            Layout.fillWidth: true
            Layout.fillHeight: true
            active: panel.visible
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
                           : panel.shownPage === "siteapps" ? siteAppsView
                           : panel.shownPage === "sync" ? syncView
                           : panel.shownPage === "gna" ? gnaView : null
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
    Component { id: siteAppsView; SiteAppsView { browser: panel.browser } }
    Component { id: syncView; SyncView { browser: panel.browser } }
    Component { id: gnaView; GnaView { browser: panel.browser } }
}
