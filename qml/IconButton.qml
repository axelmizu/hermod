// A button with an icon. Its tip is also what screen readers call it,
// unless name says otherwise; Tab reaches it, Space or Enter presses it.
import QtQuick
import Hermod

Rectangle {
    id: btn

    property string icon
    property string tip
    property string name: tip
    // A panel or mode it opens: screen readers say pressed when checked.
    property bool toggles: false
    property bool checked: false
    property bool danger: false
    property bool filled: false
    property real iconSize: 16
    property color iconColor: Theme.text
    readonly property alias hovered: area.containsMouse
    signal clicked()

    implicitWidth: 32
    implicitHeight: 32
    radius: 8
    color: !enabled ? "transparent"
         : danger && area.containsMouse ? Theme.danger
         : area.pressed ? Theme.alpha(Theme.text, 0.16)
         : (area.containsMouse || checked) ? Theme.alpha(Theme.text, 0.09)
         : "transparent"
    opacity: enabled ? 1 : 0.35
    Behavior on color { ColorAnimation { duration: Theme.animFast } }
    activeFocusOnTab: true

    Accessible.role: Accessible.Button
    Accessible.name: name
    Accessible.checkable: toggles
    Accessible.checked: toggles && checked
    Accessible.onPressAction: if (enabled) clicked()
    Keys.onSpacePressed: if (enabled) clicked()
    Keys.onReturnPressed: if (enabled) clicked()
    Keys.onEnterPressed: if (enabled) clicked()

    Icon {
        anchors.centerIn: parent
        name: btn.icon
        size: btn.iconSize
        filled: btn.filled
        color: btn.danger && area.containsMouse ? "#FFFFFF" : btn.iconColor
    }

    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        onClicked: btn.clicked()
    }

    Tip {
        text: btn.tip
        shown: area.containsMouse || (btn.activeFocus && Backend.keyboardNavigation)
    }
    FocusRing {}
}
