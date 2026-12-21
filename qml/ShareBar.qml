// "meet.example wants to see your screen": the whole screen, a window, or
// nothing. On Wayland the desktop then asks which one; on X11 they're listed
// here. Nothing is shared before it was chosen.
import QtQuick
import QtQuick.Layouts
import Hermod

Rectangle {
    id: bar

    property var request: null
    property string site
    property bool looked: false
    property bool screens: false
    property bool windows: false
    readonly property bool active: request !== null
    readonly property bool narrow: parent.width < 620
    // kind: "screen" or "window", and which one in the engine's list.
    signal chosen(var request, string kind, int row)

    function ask(newRequest, host) {
        // One question at a time.
        if (request) {
            newRequest.cancel()
            return
        }
        site = host
        looked = false
        request = newRequest
        ScreenShare.look()
    }
    function answer(kind, row) {
        const r = request
        request = null
        if (r)
            chosen(r, kind, row)
    }
    // No, or the page is going. A question must be answered while its page is
    // there: the engine does it itself when the request is deleted, and
    // crashes if that's later.
    function refuse() {
        const r = request
        request = null
        if (r)
            r.cancel()
    }

    Component.onDestruction: refuse()

    Connections {
        target: ScreenShare
        enabled: bar.active
        function onOffered(screens, windows) {
            bar.screens = screens
            bar.windows = windows
            bar.looked = true
        }
    }

    component Source: Rectangle {
        id: source
        property string text
        property string icon
        signal clicked()
        width: parent ? parent.width : 0
        height: 32
        radius: 7
        color: sourceArea.containsMouse ? Theme.alpha(Theme.text, 0.08) : "transparent"
        Icon { id: sourceIcon; x: 9; anchors.verticalCenter: parent.verticalCenter; name: source.icon; size: 15; color: Theme.subtext }
        Text {
            anchors.left: sourceIcon.right
            anchors.right: parent.right
            anchors.leftMargin: 9
            anchors.rightMargin: 9
            anchors.verticalCenter: parent.verticalCenter
            elide: Text.ElideRight
            textFormat: Text.PlainText
            text: source.text
            color: Theme.text
            font.pixelSize: Theme.px(13)
        }
        Pressable { id: sourceArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onActivated: source.clicked(); name: source.text }
    }

    visible: active
    z: 6
    anchors.horizontalCenter: parent.horizontalCenter
    anchors.top: parent.top
    anchors.topMargin: 10
    width: Math.min(parent.width - 24, 560)
    height: column.implicitHeight + 24
    radius: 12
    color: Theme.surface
    border.color: Theme.border

    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: wheel => wheel.accepted = true }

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
            Icon { Layout.alignment: Qt.AlignTop; name: "share-screen"; size: 20; color: Theme.accent }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3
                Text {
                    id: spokenText
                    Layout.fillWidth: true
                    text: "<b>" + bar.site + "</b> wants to see your screen"
                    textFormat: Text.StyledText
                    wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                    color: Theme.text
                    font.pixelSize: Theme.px(13)
                }
                Text {
                    Layout.fillWidth: true
                    visible: text !== ""
                    text: !bar.looked ? "" : !bar.screens && !bar.windows
                          ? "Your desktop doesn't offer that. It needs a screen-sharing portal (xdg-desktop-portal)."
                          : ScreenShare.desktopAsks ? "Your desktop then asks which one. The page sees everything on it, also messages that pop up."
                                                    : "The page sees everything on it, also messages that pop up."
                    wrapMode: Text.WordWrap
                    color: Theme.subtext
                    font.pixelSize: Theme.px(12)
                }
            }
        }

        // X11: the engine's own lists, which follow windows that come and go.
        Flickable {
            visible: bar.active && !ScreenShare.desktopAsks
            Layout.fillWidth: true
            implicitHeight: Math.min(sources.implicitHeight, 260)
            contentHeight: sources.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            Column {
                id: sources
                width: parent.width
                Repeater {
                    model: bar.active && !ScreenShare.desktopAsks ? bar.request.screensModel : null
                    delegate: Source {
                        required property int index
                        required property string display
                        icon: "computer"
                        text: display || "Screen " + (index + 1)
                        onClicked: bar.answer("screen", index)
                    }
                }
                Repeater {
                    model: bar.active && !ScreenShare.desktopAsks ? bar.request.windowsModel : null
                    delegate: Source {
                        required property int index
                        required property string display
                        icon: "window"
                        text: display || "A window without a name"
                        onClicked: bar.answer("window", index)
                    }
                }
            }
        }

        RowLayout {
            Layout.alignment: Qt.AlignRight
            spacing: 10
            Btn { text: bar.looked && !bar.screens && !bar.windows ? "Close" : "Block"; onClicked: bar.refuse() }
            Btn { visible: ScreenShare.desktopAsks && bar.looked && bar.windows; text: "A window"; onClicked: bar.answer("window", 0) }
            Btn { visible: ScreenShare.desktopAsks && bar.looked && bar.screens; text: bar.narrow ? "Screen" : "The whole screen"; onClicked: bar.answer("screen", 0) }
        }
    }

    Spoken { text: spokenText.text }
}
