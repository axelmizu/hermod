// One line of a menu: icon, label and keyboard shortcut.
import QtQuick
import QtQuick.Layouts

Rectangle {
    id: row

    property string text
    property string icon
    property string shortcut
    signal triggered()

    implicitHeight: 32
    implicitWidth: 240
    radius: 8
    color: area.containsMouse && enabled ? Theme.alpha(Theme.accent, 0.18) : "transparent"
    opacity: enabled ? 1 : 0.4

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        spacing: 10

        Item {
            implicitWidth: 15
            implicitHeight: 15
            Icon {
                anchors.centerIn: parent
                name: row.icon
                size: 15
                color: Theme.subtext
            }
        }
        Text {
            Layout.fillWidth: true
            text: row.text
            elide: Text.ElideRight
            color: Theme.text
            font.pixelSize: Theme.px(13)
        }
        Text {
            visible: row.shortcut !== ""
            text: row.shortcut
            color: Theme.subtext
            font.pixelSize: Theme.px(11)
        }
    }

    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        onClicked: row.triggered()
    }
}
