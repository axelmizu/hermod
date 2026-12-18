import QtQuick
import QtQuick.Controls

ToolTip {
    id: tip

    property bool shown: false

    visible: shown && text !== ""
    delay: 700
    padding: 6
    leftPadding: 9
    rightPadding: 9

    contentItem: Text {
        text: tip.text
        color: Theme.text
        font.pixelSize: Theme.px(12)
    }
    background: Rectangle {
        color: Theme.raised
        border.color: Theme.border
        radius: 6
    }
}
