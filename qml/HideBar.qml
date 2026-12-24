// Hiding a part of a page (Tab.startPicking, data/picker.js): while the user
// points at the page, this says what to do; once a part is chosen, it says
// what it is and how many parts go, and nothing is hidden before "Hide".
import QtQuick
import QtQuick.Layouts
import Hermod

Rectangle {
    id: bar

    property bool active: false
    property string site
    // From the page: { phase, selector, count, label, bigger, smaller }
    property var status: null
    readonly property bool chosen: active && status !== null && status.phase === "chosen"
    readonly property bool narrow: parent.width < 620
    // Out of the way: while pointing, the bar goes to the other edge of the
    // page when the pointer comes to it, so nothing is out of reach.
    property real topMargin: 10
    property bool atBottom: false
    onActiveChanged: atBottom = false
    signal hideIt()
    signal cancel()
    signal bigger()
    signal smaller()

    visible: active
    z: 6
    anchors.horizontalCenter: parent.horizontalCenter
    y: atBottom ? parent.height - height - 12 : topMargin
    width: Math.min(parent.width - 24, 560)
    height: column.implicitHeight + 24
    radius: 12
    color: Theme.surface
    border.color: Theme.border

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        hoverEnabled: true
        onWheel: wheel => wheel.accepted = true
        onEntered: if (bar.active && !bar.chosen) bar.atBottom = !bar.atBottom
    }

    ColumnLayout {
        id: column
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 12
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Icon { Layout.alignment: Qt.AlignTop; name: "eye-off"; size: 20; color: Theme.accent }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3
                Text {
                    id: spokenText
                    Layout.fillWidth: true
                    text: !bar.chosen ? "Point at the part of the page you want to hide, and click it."
                        : bar.status.count > 1 ? "Hide these " + bar.status.count + " parts on " + bar.site + "?"
                        : "Hide this part on " + bar.site + "?"
                    wrapMode: Text.WordWrap
                    color: Theme.text
                    font.pixelSize: Theme.px(13)
                }
                Text {
                    Layout.fillWidth: true
                    text: !bar.chosen ? "Press Esc to stop."
                        : bar.status.label + ". What's marked red goes, now and every time you open " + bar.site + "."
                    textFormat: Text.PlainText
                    wrapMode: Text.WordWrap
                    maximumLineCount: 3
                    elide: Text.ElideRight
                    color: Theme.subtext
                    font.pixelSize: Theme.px(12)
                }
            }
        }

        RowLayout {
            Layout.alignment: Qt.AlignRight
            spacing: 10
            Btn {
                visible: bar.chosen
                enabled: bar.chosen && bar.status.smaller
                text: "Smaller"
                onClicked: bar.smaller()
            }
            Btn {
                visible: bar.chosen
                enabled: bar.chosen && bar.status.bigger
                text: "Bigger"
                onClicked: bar.bigger()
            }
            Btn { text: "Cancel"; onClicked: bar.cancel() }
            Btn {
                visible: bar.chosen
                primary: true
                text: "Hide"
                onClicked: bar.hideIt()
            }
        }
    }

    Spoken { text: spokenText.text }
}
