// One line of a menu: icon, label and keyboard shortcut. Up and Down move
// between lines, Space or Enter picks one.
import QtQuick
import QtQuick.Layouts
import Hermod

Rectangle {
    id: row

    property string text
    property string icon
    property string shortcut
    // The icon's colour (a tab colour's), if not the usual.
    property color tint: "transparent"
    signal triggered()

    implicitHeight: 32
    implicitWidth: 240
    radius: 8
    color: (area.containsMouse || (activeFocus && Backend.keyboardNavigation)) && enabled ? Theme.alpha(Theme.accent, 0.18) : "transparent"
    opacity: enabled ? 1 : 0.4
    activeFocusOnTab: true

    Accessible.role: Accessible.MenuItem
    Accessible.name: text
    Accessible.description: shortcut
    Accessible.onPressAction: if (enabled) triggered()
    Keys.onSpacePressed: if (enabled) triggered()
    Keys.onReturnPressed: if (enabled) triggered()
    Keys.onEnterPressed: if (enabled) triggered()
    Keys.onDownPressed: nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocusReason)
    Keys.onUpPressed: nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason)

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
                color: row.tint.a > 0 ? row.tint : Theme.subtext
            }
        }
        Text {
            Layout.fillWidth: true
            text: row.text
            Accessible.ignored: true
            elide: Text.ElideRight
            color: Theme.text
            font.pixelSize: Theme.px(13)
        }
        Text {
            visible: row.shortcut !== ""
            text: row.shortcut
            Accessible.ignored: true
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
