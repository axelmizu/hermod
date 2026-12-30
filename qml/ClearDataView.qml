// Clearing browsing data: what (history, cookies, downloads, cached files)
// and how far back (Main.clearData).
import QtQuick
import QtQuick.Layouts
import Hermod

Flickable {
    id: view

    property var browser
    property real hours: 1          // 0: everything
    property var chosen: ({ history: true, downloads: true, cookies: false, cache: false })
    property string result: ""
    readonly property bool nothing: !chosen.history && !chosen.downloads && !chosen.cookies && !chosen.cache

    contentHeight: column.implicitHeight + 8
    clip: true

    function toggle(what) {
        const c = Object.assign({}, chosen)
        c[what] = !c[what]
        chosen = c
        result = ""
    }

    component Kind: Rectangle {
        id: kind
        property string what
        property string text
        property string about
        signal clicked()
        Layout.fillWidth: true
        implicitHeight: words.implicitHeight + 16
        radius: 8
        color: kindArea.containsMouse ? Theme.alpha(Theme.text, 0.06) : "transparent"
        onClicked: view.toggle(what)
        ColumnLayout {
            id: words
            anchors.left: parent.left
            anchors.right: mark.left
            anchors.verticalCenter: parent.verticalCenter
            anchors.leftMargin: 8
            anchors.rightMargin: 12
            spacing: 2
            Text { Layout.fillWidth: true; text: kind.text; color: Theme.text; font.pixelSize: Theme.px(13) }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: kind.about
                color: Theme.subtext
                font.pixelSize: Theme.px(11)
            }
        }
        Pressable {
            id: kindArea
            cursorShape: Qt.PointingHandCursor
            role: Accessible.CheckBox
            checkable: true
            checked: view.chosen[kind.what] === true
            name: kind.text
            description: kind.about
            onActivated: kind.clicked()
        }
        ToggleSwitch {
            id: mark
            focusable: false
            anchors.right: parent.right
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            checked: view.chosen[kind.what] === true
            onToggled: kind.clicked()
        }
    }

    ColumnLayout {
        id: column
        width: view.width
        spacing: 6

        Text {
            text: "How far back"
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }
        Flow {
            Layout.fillWidth: true
            Layout.bottomMargin: 8
            spacing: 6
            Repeater {
                model: [{ text: "Hour", hours: 1 }, { text: "Day", hours: 24 }, { text: "Week", hours: 24 * 7 },
                        { text: "4 weeks", hours: 24 * 28 }, { text: "Everything", hours: 0 }]
                delegate: Btn {
                    text: modelData.text
                    primary: view.hours === modelData.hours
                    onClicked: { view.hours = modelData.hours; view.result = "" }
                }
            }
        }

        Kind {
            what: "history"
            text: "History"
            about: "Pages you opened, and closed tabs and windows." + (view.hours > 0 ? " A page you also opened before that is forgotten too: Hermod keeps only the last visit." : "")
                   + (Sync.on && Sync.info.history ? " Your other computers forget them too." : "")
        }
        Kind { what: "downloads"; text: "List of downloads"; about: "The files stay in your Downloads folder." }
        Kind {
            what: "cookies"
            text: "Cookies"
            about: (view.hours > 0 ? "You'll be signed out of sites you signed in to in that time." : "You'll be signed out of every site.")
                   + " Some sites keep more than cookies: clear that with the lock in the address bar."
        }
        Kind { what: "cache"; text: "Cached files"; about: "Copies of pages and pictures that make sites open faster. Always all of them, whatever the time above." }

        Btn {
            Layout.fillWidth: true
            Layout.topMargin: 8
            danger: true
            enabled: !view.nothing
            text: "Clear now"
            onClicked: view.result = view.browser.app.clearData(view.hours > 0 ? Date.now() - view.hours * 3600 * 1000 : 0, view.chosen)
        }
        Text {
            Layout.fillWidth: true
            visible: view.result !== ""
            wrapMode: Text.WordWrap
            text: view.result
            color: Theme.success
            font.pixelSize: Theme.px(12)
        }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: "Bookmarks, passwords and settings stay. Private windows keep nothing, so there's nothing to clear for them."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }
    }
}
