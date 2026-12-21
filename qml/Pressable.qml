// A MouseArea that keyboards and screen readers can use too: Tab reaches it,
// Space or Enter presses it, and it has a name and a role. activated() is a
// left click, Space, Enter, or a screen reader's press; clicked() still comes
// for every button, for the middle and right ones.
import QtQuick
import Hermod

MouseArea {
    id: p

    property string name
    property string description
    property int role: Accessible.Button
    property bool checkable: false
    property bool checked: false
    property bool selected: false
    signal activated()
    // The context menu key or Shift+F10, for what a right click opens.
    signal menuRequested()

    anchors.fill: parent
    hoverEnabled: true
    activeFocusOnTab: enabled
    onClicked: function (mouse) {
        if (mouse.button === Qt.LeftButton)
            p.activated()
    }

    Accessible.role: role
    Accessible.name: name
    Accessible.description: description
    Accessible.checkable: checkable
    Accessible.checked: checked
    Accessible.selected: selected
    Accessible.focusable: true
    Accessible.onPressAction: p.activated()
    Accessible.onToggleAction: p.activated()
    Keys.onSpacePressed: p.activated()
    Keys.onReturnPressed: p.activated()
    Keys.onEnterPressed: p.activated()
    Keys.onMenuPressed: p.menuRequested()
    Keys.onPressed: function (event) {
        if (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier)) {
            p.menuRequested()
            event.accepted = true
        }
    }

    FocusRing {
        target: p
        cornerRadius: p.parent && p.parent.radius !== undefined ? p.parent.radius : 5
    }
}
