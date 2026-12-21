// The ring around the item with the keyboard focus. It shows only after Tab
// was pressed (Backend.keyboardNavigation), never after a click.
import QtQuick
import Hermod

Rectangle {
    property Item target: parent
    property Item focusItem: target
    property real cornerRadius: target && target.radius !== undefined ? target.radius : 5
    anchors.fill: target
    anchors.margins: -3
    radius: cornerRadius + 3
    color: "transparent"
    border.width: 2
    border.color: Theme.accent
    visible: !!focusItem && focusItem.activeFocus && Backend.keyboardNavigation
    z: 100
}
