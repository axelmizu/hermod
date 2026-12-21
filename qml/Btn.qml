// A text button: primary (accent colour), plain, or danger. Tab reaches
// it, and Space or Enter presses it.
import QtQuick
import Hermod

Rectangle {
    id: b

    property string text
    property bool primary: false
    property bool danger: false
    signal clicked()

    implicitWidth: label.implicitWidth + 28
    implicitHeight: 32
    radius: 8
    color: primary
           ? (area.pressed ? Qt.darker(Theme.accent, 1.15) : area.containsMouse ? Qt.lighter(Theme.accent, 1.08) : Theme.accent)
           : (area.pressed ? Theme.alpha(Theme.text, 0.16) : area.containsMouse ? Theme.alpha(Theme.text, 0.12) : Theme.alpha(Theme.text, 0.07))
    border.width: primary ? 0 : 1
    border.color: danger && area.containsMouse ? Theme.danger : Theme.alpha(Theme.border, 0.9)
    opacity: enabled ? 1 : 0.4
    Behavior on color { ColorAnimation { duration: Theme.animFast } }
    activeFocusOnTab: true

    Accessible.role: Accessible.Button
    Accessible.name: text
    Accessible.onPressAction: if (enabled) clicked()
    Keys.onSpacePressed: if (enabled) clicked()
    Keys.onReturnPressed: if (enabled) clicked()
    Keys.onEnterPressed: if (enabled) clicked()

    Text {
        id: label
        anchors.centerIn: parent
        width: Math.min(implicitWidth, b.width - 16)
        elide: Text.ElideRight
        text: b.text
        Accessible.ignored: true
        color: b.primary ? Theme.accentInk : b.danger ? Theme.danger : Theme.text
        font.pixelSize: Theme.px(13)
        font.weight: Font.Medium
    }

    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: b.clicked()
    }
    FocusRing {}
}
