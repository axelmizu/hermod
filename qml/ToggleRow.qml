// A line of text with a switch at its end; the whole line flips it, and so
// do Space and Enter when it has the keyboard focus.
import QtQuick
import QtQuick.Layouts
import Hermod

Rectangle {
    id: toggle

    property string text
    property bool checked: false
    signal toggled()

    Layout.fillWidth: true
    implicitHeight: Math.max(36, label.implicitHeight + 14)
    radius: 8
    color: area.containsMouse ? Theme.alpha(Theme.text, 0.06) : "transparent"
    opacity: enabled ? 1 : 0.5
    activeFocusOnTab: true

    Accessible.role: Accessible.CheckBox
    Accessible.name: text
    Accessible.checkable: true
    Accessible.checked: checked
    Accessible.onPressAction: toggled()
    Accessible.onToggleAction: toggled()
    Keys.onSpacePressed: toggled()
    Keys.onReturnPressed: toggled()
    Keys.onEnterPressed: toggled()

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 8
        anchors.rightMargin: 8
        spacing: 10
        Text {
            id: label
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: toggle.text
            color: Theme.text
            font.pixelSize: Theme.px(13)
            Accessible.ignored: true
        }
        ToggleSwitch {
            checked: toggle.checked
            focusable: false
            onToggled: toggle.toggled()
        }
    }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        onClicked: toggle.toggled()
    }
    FocusRing {}
}
