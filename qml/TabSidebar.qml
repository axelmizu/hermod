// The tabs down the side (Prefs.values.verticalTabs), with or without
// their titles (Prefs.values.sidebarNarrow).
import QtQuick
import QtQuick.Layouts
import Hermod

Item {
    id: sidebar

    property var browser
    readonly property bool narrow: Prefs.values.sidebarNarrow
    function reveal(t) { strip.reveal(t) }

    width: narrow ? 46 : 232

    DragHandler {
        target: null
        onActiveChanged: if (active) sidebar.browser.startSystemMove()
    }

    GridLayout {
        id: buttons
        width: parent.width
        columns: sidebar.narrow ? 1 : 3
        columnSpacing: 2
        rowSpacing: 2

        Rectangle {
            visible: !sidebar.narrow
            Layout.fillWidth: true
            implicitHeight: 32
            radius: 9
            color: newTabArea.containsMouse ? Theme.alpha(Theme.text, 0.09) : "transparent"
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 9
                spacing: 9
                Icon { name: "plus"; size: 15; color: Theme.subtext }
                Text {
                    Layout.fillWidth: true
                    text: "New tab"
                    elide: Text.ElideRight
                    color: Theme.subtext
                    font.pixelSize: Theme.px(12)
                }
            }
            Pressable {
                name: "New tab"
                id: newTabArea
                anchors.fill: parent
                hoverEnabled: true
                onActivated: sidebar.browser.newTab("")
            }
        }
        IconButton {
            visible: sidebar.narrow
            Layout.alignment: Qt.AlignHCenter
            icon: "plus"
            tip: KeyMap.tip("New tab", "newTab")
            onClicked: sidebar.browser.newTab("")
        }
        IconButton {
            Layout.alignment: Qt.AlignHCenter
            icon: "search"
            iconSize: 14
            iconColor: Theme.subtext
            tip: KeyMap.tip("Search tabs", "searchTabs")
            onClicked: sidebar.browser.showTabSearch()
        }
        IconButton {
            Layout.alignment: Qt.AlignHCenter
            icon: "sidebar"
            iconSize: 15
            iconColor: Theme.subtext
            tip: sidebar.narrow ? "Show the tabs' titles" : "Show only the tabs' icons"
            onClicked: Prefs.values.sidebarNarrow = !Prefs.values.sidebarNarrow
        }
    }
    TabStrip {
        id: strip
        anchors.top: buttons.bottom
        anchors.topMargin: 6
        anchors.bottom: parent.bottom
        width: parent.width
        browser: sidebar.browser
        vertical: true
        narrow: sidebar.narrow
    }
}
