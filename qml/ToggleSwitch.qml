// A switch. On its own it takes the keyboard focus and needs a name for
// screen readers; inside a ToggleRow the row does both (focusable: false).
import QtQuick
import Hermod

Rectangle {
    id: sw

    property bool checked: false
    property string name
    property bool focusable: true
    signal toggled()

    implicitWidth: 36
    implicitHeight: 20
    radius: 10
    color: checked ? Theme.accent : Theme.alpha(Theme.text, 0.18)
    Behavior on color { ColorAnimation { duration: Theme.animFast } }
    activeFocusOnTab: focusable

    Accessible.ignored: !focusable
    Accessible.role: Accessible.CheckBox
    Accessible.name: name
    Accessible.checkable: true
    Accessible.checked: checked
    Accessible.onPressAction: toggled()
    Accessible.onToggleAction: toggled()
    Keys.onSpacePressed: toggled()
    Keys.onReturnPressed: toggled()
    Keys.onEnterPressed: toggled()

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
    FocusRing {}
}
