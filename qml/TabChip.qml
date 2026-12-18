// One tab in the tab strip: site icon (or a spinner while loading), title,
// sound button and close button. Middle click closes it.
import QtQuick
import QtQuick.Layouts

Rectangle {
    id: chip

    property var tab
    property bool current: false
    signal activated()
    signal closeRequested()

    readonly property var view: tab ? tab.view : null

    height: 32
    radius: 9
    color: current ? Theme.raised : area.containsMouse ? Theme.alpha(Theme.text, 0.06) : "transparent"
    border.width: current ? 1 : 0
    border.color: Theme.alpha(Theme.border, 0.9)
    Behavior on color { ColorAnimation { duration: Theme.animFast } }

    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.MiddleButton
        onPressed: function (mouse) {
            if (mouse.button === Qt.LeftButton)
                chip.activated()
        }
        onClicked: function (mouse) {
            if (mouse.button === Qt.MiddleButton)
                chip.closeRequested()
        }
    }

    Tip {
        text: chip.tab ? chip.tab.title + (chip.tab.asleep ? " (sleeping)" : "") : ""
        shown: area.containsMouse
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 10
        // A sleeping tab (Tab.rest) fades; it wakes when opened.
        opacity: chip.tab && chip.tab.asleep && !chip.current ? 0.55 : 1
        anchors.rightMargin: 4
        spacing: 7

        Item {
            implicitWidth: 16
            implicitHeight: 16

            Image {
                id: favicon
                anchors.fill: parent
                source: chip.view && chip.view.icon ? chip.view.icon : ""
                sourceSize: Qt.size(32, 32)
                smooth: true
                visible: status === Image.Ready && !spinner.visible
            }
            Icon {
                anchors.centerIn: parent
                size: 15
                name: chip.tab && chip.tab.isNewTab ? "search" : "globe"
                color: Theme.subtext
                visible: !favicon.visible && !spinner.visible
            }
            Icon {
                id: spinner
                anchors.centerIn: parent
                name: "spinner"
                size: 16
                strokeWidth: 2.4
                color: Theme.accent
                visible: chip.view ? chip.view.loading : false
                RotationAnimator on rotation {
                    from: 0
                    to: 360
                    duration: 800
                    loops: Animation.Infinite
                    running: spinner.visible
                }
            }
        }

        Text {
            Layout.fillWidth: true
            text: chip.tab ? chip.tab.title : ""
            elide: Text.ElideRight
            color: chip.current ? Theme.text : Theme.subtext
            font.pixelSize: Theme.px(12)
        }

        IconButton {
            visible: chip.view ? (chip.view.recentlyAudible || chip.view.audioMuted) : false
            implicitWidth: 22
            implicitHeight: 22
            radius: 6
            icon: chip.view && chip.view.audioMuted ? "mute" : "speaker"
            iconSize: 13
            iconColor: Theme.subtext
            tip: chip.view && chip.view.audioMuted ? "Turn the sound on" : "Mute this tab"
            onClicked: chip.view.audioMuted = !chip.view.audioMuted
        }

        IconButton {
            implicitWidth: 22
            implicitHeight: 22
            radius: 6
            icon: "close"
            iconSize: 11
            iconColor: Theme.subtext
            opacity: chip.current || area.containsMouse || hovered ? 1 : 0
            tip: "Close tab (Ctrl+W)"
            onClicked: chip.closeRequested()
        }
    }
}
