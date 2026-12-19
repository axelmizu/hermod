// Hermod's rune, and what kind of window this is.
import QtQuick
import Hermod

Row {
    id: label

    property var browser
    spacing: 6

    component Pill: Rectangle {
        property string text
        property color tint
        anchors.verticalCenter: parent.verticalCenter
        height: 22
        width: pillText.width + 16
        radius: 11
        color: Theme.alpha(tint, 0.22)
        Text {
            id: pillText
            anchors.centerIn: parent
            width: Math.min(implicitWidth, 140)
            elide: Text.ElideRight
            textFormat: Text.PlainText
            text: parent.text
            color: parent.tint
            font.pixelSize: Theme.px(11)
            font.weight: Font.DemiBold
        }
    }

    Text {
        anchors.verticalCenter: parent.verticalCenter
        text: "ᚼ"
        color: label.browser.privateMode ? Theme.violet : Theme.accent
        font.pixelSize: 20
    }
    Pill {
        visible: label.browser.privateMode
        text: "Private"
        tint: Theme.violet
    }
}
