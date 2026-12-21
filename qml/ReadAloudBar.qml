// The controls while a page is read aloud (ReadAloud), at the bottom of the
// window it's in, also when another tab is open.
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import Hermod

Rectangle {
    id: bar

    property var browser
    readonly property var reader: browser.app.reader
    readonly property bool shown: reader.active && reader.tab && reader.tab.browser === browser
    // The voices, asked for or needed.
    property bool choosing: false
    readonly property bool open: choosing || reader.needsVoice

    onShownChanged: if (!shown) choosing = false

    visible: shown
    width: Math.min(open ? 400 : 480, parent.width - 24)
    height: column.implicitHeight + 16
    radius: 12
    color: Theme.surface
    border.color: Theme.border

    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: wheel => wheel.accepted = true }

    ColumnLayout {
        id: column
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.leftMargin: 8
        anchors.rightMargin: 8
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 2
            IconButton { visible: !bar.reader.needsVoice; icon: "previous"; tip: "Previous sentence"; enabled: bar.reader.index > 0; onClicked: bar.reader.previous() }
            IconButton {
                visible: !bar.reader.needsVoice
                icon: bar.reader.paused || bar.reader.problem !== "" ? "play" : "pause"
                tip: bar.reader.problem !== "" ? "Try again" : bar.reader.paused ? "Go on (Ctrl+Alt+A)" : "Pause (Ctrl+Alt+A)"
                onClicked: bar.reader.toggle()
            }
            IconButton { visible: !bar.reader.needsVoice; icon: "next"; tip: "Next sentence"; onClicked: bar.reader.next() }
            Text {
                Layout.fillWidth: true
                Layout.leftMargin: 8
                elide: Text.ElideRight
                textFormat: Text.PlainText
                text: bar.reader.problem !== "" ? bar.reader.problem
                    : bar.reader.needsVoice ? "Choose a voice"
                    : !bar.reader.speaking && !bar.reader.paused ? "Getting ready…"
                    : bar.reader.tab ? bar.reader.tab.title : ""
                color: bar.reader.problem !== "" ? Theme.danger : Theme.text
                font.pixelSize: Theme.px(13)
                // To the page that's read.
                Pressable {
                    name: "Go to the tab being read"
                    anchors.fill: parent
                    enabled: bar.reader.tab !== bar.browser.currentTab
                    cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onActivated: bar.browser.activate(bar.reader.tab)
                }
            }
            Btn {
                visible: !bar.reader.needsVoice
                implicitWidth: 58
                text: bar.reader.speed + "×"
                onClicked: {
                    const s = bar.reader.speeds
                    bar.reader.setSpeed(s[(s.indexOf(bar.reader.speed) + 1) % s.length])
                }
            }
            Btn {
                visible: !bar.reader.needsVoice
                Layout.leftMargin: 4
                Layout.maximumWidth: 110
                text: Speech.voice(bar.reader.voice).name || ""
                onClicked: bar.choosing = !bar.choosing
            }
            IconButton { icon: "close"; iconSize: 12; tip: "Stop reading"; onClicked: bar.reader.stop() }
        }
        RowLayout {
            visible: bar.open
            Layout.fillWidth: true
            Layout.leftMargin: 8
            spacing: 10
            Text {
                Layout.fillWidth: true
                text: "This page is in"
                color: Theme.subtext
                font.pixelSize: Theme.px(12)
            }
            LanguagePicker {
                implicitWidth: 190
                languages: Speech.languages
                code: bar.reader.language
                onPicked: code => bar.reader.setLanguage(code)
            }
        }
        Flickable {
            visible: bar.open
            Layout.fillWidth: true
            implicitHeight: Math.min(voices.implicitHeight, Math.max(120, bar.browser.height - 320), 260)
            contentHeight: voices.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            Controls.ScrollBar.vertical: Controls.ScrollBar {}
            VoiceList {
                id: voices
                width: parent.width - 8
                reader: bar.reader
                language: bar.reader.language
            }
        }
        Text {
            visible: bar.open
            Layout.fillWidth: true
            Layout.leftMargin: 8
            Layout.bottomMargin: 4
            wrapMode: Text.WordWrap
            text: "A voice is fetched once, and then speaks on this computer: the text isn't sent anywhere."
            color: Theme.subtext
            font.pixelSize: Theme.px(11)
        }
    }
}
