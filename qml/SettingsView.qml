import QtQuick
import QtQuick.Layouts
import Hermod

Flickable {
    id: view

    property var browser
    property bool isDefault: Backend.isDefaultBrowser()
    property string cleared: ""

    component Heading: Text {
        Layout.fillWidth: true
        Layout.topMargin: 6
        color: Theme.subtext
        font.pixelSize: Theme.px(11)
        font.weight: Font.DemiBold
        font.capitalization: Font.AllUppercase
        font.letterSpacing: 1
    }
    component Choice: Rectangle {
        id: choice
        property string text
        property bool selected: false
        signal picked()
        Layout.fillWidth: true
        implicitHeight: 34
        radius: 8
        color: choiceArea.containsMouse ? Theme.alpha(Theme.text, 0.06) : "transparent"
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 8
            spacing: 10
            Rectangle {
                implicitWidth: 16
                implicitHeight: 16
                radius: 8
                color: "transparent"
                border.width: 2
                border.color: choice.selected ? Theme.accent : Theme.subtext
                Rectangle {
                    anchors.centerIn: parent
                    width: 8
                    height: 8
                    radius: 4
                    color: Theme.accent
                    visible: choice.selected
                }
            }
            Text {
                Layout.fillWidth: true
                text: choice.text
                color: Theme.text
                font.pixelSize: Theme.px(13)
            }
        }
        MouseArea {
            id: choiceArea
            anchors.fill: parent
            hoverEnabled: true
            onClicked: choice.picked()
        }
    }
    component Toggle: Rectangle {
        id: toggle
        property string text
        property bool checked: false
        signal toggled()
        Layout.fillWidth: true
        implicitHeight: 36
        radius: 8
        color: toggleArea.containsMouse ? Theme.alpha(Theme.text, 0.06) : "transparent"
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 8
            anchors.rightMargin: 8
            Text {
                Layout.fillWidth: true
                text: toggle.text
                color: Theme.text
                font.pixelSize: Theme.px(13)
            }
            Rectangle {
                implicitWidth: 36
                implicitHeight: 20
                radius: 10
                color: toggle.checked ? Theme.accent : Theme.alpha(Theme.text, 0.18)
                Rectangle {
                    width: 16
                    height: 16
                    radius: 8
                    y: 2
                    x: toggle.checked ? parent.width - width - 2 : 2
                    color: toggle.checked ? Theme.accentInk : Theme.text
                    Behavior on x { NumberAnimation { duration: Theme.animFast } }
                }
            }
        }
        MouseArea {
            id: toggleArea
            anchors.fill: parent
            hoverEnabled: true
            onClicked: toggle.toggled()
        }
    }

    function done(what) {
        cleared = what
        clearedTimer.restart()
    }

    clip: true
    contentHeight: column.implicitHeight
    boundsBehavior: Flickable.StopAtBounds

    Timer { id: clearedTimer; interval: 3000; onTriggered: view.cleared = "" }

    ColumnLayout {
        id: column
        width: view.width
        spacing: 4

        Heading { text: "Search engine" }
        Repeater {
            model: Prefs.engines
            delegate: Choice {
                text: modelData.name
                selected: Prefs.values.searchEngine === modelData.id
                onPicked: Prefs.values.searchEngine = modelData.id
            }
        }

        Heading { text: "When Hermod starts" }
        Choice {
            text: "Open a new tab"
            selected: Prefs.values.startup !== "restore"
            onPicked: Prefs.values.startup = "newtab"
        }
        Choice {
            text: "Continue where you left off"
            selected: Prefs.values.startup === "restore"
            onPicked: Prefs.values.startup = "restore"
        }

        Heading { text: "Tabs" }
        Toggle {
            text: "Let tabs sleep"
            checked: Prefs.values.sleepTabs
            onToggled: Prefs.values.sleepTabs = !Prefs.values.sleepTabs
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            wrapMode: Text.WordWrap
            text: "A tab you haven't looked at for 5 minutes pauses, and after an hour it's unloaded to save memory and battery; it reloads when you open it. Tabs playing sound, and sites you've allowed to send notifications or use your camera, microphone or screen, stay awake; and a page with text you've typed but not sent is only paused, never unloaded."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }

        Heading { text: "Other browsers" }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            spacing: 10
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: "Bring bookmarks and history over from Firefox, Chrome and the others."
                color: Theme.text
                font.pixelSize: Theme.px(13)
            }
            Btn {
                text: "Import"
                onClicked: view.browser.panelPage = "import"
            }
        }

        Heading { text: "Appearance" }
        Toggle {
            text: "Show the bookmarks bar"
            checked: Prefs.values.bookmarksBar
            onToggled: Prefs.values.bookmarksBar = !Prefs.values.bookmarksBar
        }
        Toggle {
            text: "Show a preview when pointing at a tab"
            checked: Prefs.values.tabPreviews
            onToggled: Prefs.values.tabPreviews = !Prefs.values.tabPreviews
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            wrapMode: Text.WordWrap
            text: "Colours, accent and text size follow Frigg — Settings."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }

        Heading { text: "Dark mode for websites" }
        Choice {
            text: "Only on sites I choose"
            selected: Prefs.values.darkWebsites !== "all"
            onPicked: Prefs.values.darkWebsites = "off"
        }
        Choice {
            text: "On every site, except ones I turn it off for"
            selected: Prefs.values.darkWebsites === "all"
            onPicked: Prefs.values.darkWebsites = "all"
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            wrapMode: Text.WordWrap
            text: "Hermod darkens a site's colours. Turn it on or off for a site in the menu, or with the button at the left of the address bar."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }

        Heading { text: "Default browser" }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            visible: view.isDefault
            text: "Hermod opens your links."
            color: Theme.text
            font.pixelSize: Theme.px(13)
        }
        Btn {
            Layout.leftMargin: 8
            visible: !view.isDefault
            text: "Open links with Hermod"
            onClicked: {
                Backend.makeDefaultBrowser()
                defaultCheck.restart()
            }
            Timer { id: defaultCheck; interval: 1500; onTriggered: view.isDefault = Backend.isDefaultBrowser() }
        }

        Heading { text: "Ad blocking" }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            spacing: 10
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: AdBlock.enabled ? "On: Hermod blocks ads and trackers with AdGuard's filter lists." : "Off."
                color: Theme.text
                font.pixelSize: Theme.px(13)
            }
            Btn {
                text: "Lists and sites"
                onClicked: view.browser.panelPage = "adblock"
            }
        }

        Heading { text: "Privacy" }
        Toggle {
            text: "Always use secure connections"
            checked: Prefs.values.httpsOnly
            onToggled: Prefs.values.httpsOnly = !Prefs.values.httpsOnly
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            wrapMode: Text.WordWrap
            text: "Hermod asks every site for a secure (HTTPS) connection, and warns you before opening one that doesn't have it. Sites on your own network, like your router, are left as they are."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }
        Toggle {
            text: "Block other sites' cookies"
            checked: Prefs.values.blockThirdPartyCookies
            onToggled: Prefs.values.blockThirdPartyCookies = !Prefs.values.blockThirdPartyCookies
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            wrapMode: Text.WordWrap
            text: "Other sites inside a page, mostly ads and trackers, can't keep cookies, so they can't follow you from site to site. If a sign-in or a video inside a page stops working, allow them for that site with the button at the left of the address bar."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }
        Toggle {
            text: "Ask sites not to sell or share my data"
            checked: Prefs.values.gpc
            onToggled: Prefs.values.gpc = !Prefs.values.gpc
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            wrapMode: Text.WordWrap
            text: "Hermod sends Global Privacy Control with every visit. In some places, like California and Colorado, sites must follow it by law."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }
        Flow {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            spacing: 8
            Btn {
                text: "Site permissions"
                onClicked: view.browser.panelPage = "permissions"
            }
            Btn {
                text: "Clear history"
                onClicked: { Store.clearHistory(); view.done("History cleared.") }
            }
            Btn {
                text: "Clear cookies"
                onClicked: { Backend.clearCookies(view.browser.app.persistentProfile); view.done("Cookies cleared: you are signed out of websites.") }
            }
            Btn {
                text: "Clear cached files"
                onClicked: { view.browser.app.persistentProfile.clearHttpCache(); view.done("Cached files cleared.") }
            }
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            visible: view.cleared !== ""
            wrapMode: Text.WordWrap
            text: view.cleared
            color: Theme.success
            font.pixelSize: Theme.px(12)
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            wrapMode: Text.WordWrap
            text: "Sites must ask before they use your camera, microphone, location or notifications. Hermod remembers your answer for notifications, location and the clipboard (change it in Site permissions); the camera and microphone are asked for every time. Hermod has no scam-site check like Firefox's, so use Firefox for banking."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }

        Heading { text: "About" }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            Layout.bottomMargin: 12
            spacing: 14
            Text {
                text: "ᚼ"
                color: Theme.accent
                font.pixelSize: 40
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3
                Text {
                    text: "Hermod — Browser " + Backend.version
                    color: Theme.text
                    font.pixelSize: Theme.px(14)
                    font.weight: Font.DemiBold
                }
                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: "Named after the messenger of the gods, who rode between the nine worlds. Made for ValkyrieOS; the web engine is Qt WebEngine (Chromium)."
                    color: Theme.subtext
                    font.pixelSize: Theme.px(12)
                }
            }
        }
    }
}
