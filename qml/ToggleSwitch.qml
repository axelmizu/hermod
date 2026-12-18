import QtQuick

Rectangle {
    id: sw

    property bool checked: false
    signal toggled()

    implicitWidth: 36
    implicitHeight: 20
    radius: 10
    color: checked ? Theme.accent : Theme.alpha(Theme.text, 0.18)
    Behavior on color { ColorAnimation { duration: Theme.animFast } }

    Rectangle {
        width: 16
        height: 16
        radius: 8
        y: 2
        x: sw.checked ? sw.width - width - 2 : 2
        color: sw.checked ? Theme.accentInk : Theme.text
        Behavior on x { NumberAnimation { duration: Theme.animFast } }
    }
    MouseArea {
        anchors.fill: parent
        anchors.margins: -4
        cursorShape: Qt.PointingHandCursor
        onClicked: sw.toggled()
    }
}
