// One of several choices (a radio button), with an optional line under it.
// Space or Enter picks it when it has the keyboard focus.
import QtQuick
import QtQuick.Layouts
import Hermod

Rectangle {
    id: choice

    property string text
    property string about
    property bool selected: false
    signal picked()

    Layout.fillWidth: true
    implicitHeight: Math.max(34, words.implicitHeight + 16)
    radius: 8
    color: area.containsMouse ? Theme.alpha(Theme.text, 0.06) : "transparent"
    opacity: enabled ? 1 : 0.5
    activeFocusOnTab: true

    Accessible.role: Accessible.RadioButton
    Accessible.name: text
    Accessible.description: about
    Accessible.checkable: true
    Accessible.checked: selected
    Accessible.onPressAction: picked()
    Accessible.onToggleAction: picked()
    Keys.onSpacePressed: picked()
    Keys.onReturnPressed: picked()
    Keys.onEnterPressed: picked()

    Rectangle {
        id: mark
        x: 8
        y: (choice.about !== "" ? 9 : (choice.height - height) / 2)
        width: 16
        height: 16
        radius: 8
        color: "transparent"
        border.width: 2
        border.color: choice.selected ? Theme.accent : Theme.subtext
        Rectangle { anchors.centerIn: parent; width: 8; height: 8; radius: 4; color: Theme.accent; visible: choice.selected }
    }
    ColumnLayout {
        id: words
        anchors.left: mark.right
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.leftMargin: 10
        anchors.rightMargin: 8
        spacing: 2
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: choice.text
            color: Theme.text
            font.pixelSize: Theme.px(13)
            Accessible.ignored: true
        }
        Text {
            Layout.fillWidth: true
            visible: choice.about !== ""
            wrapMode: Text.WordWrap
            text: choice.about
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
            Accessible.ignored: true
        }
    }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        onClicked: choice.picked()
    }
    FocusRing {}
}
