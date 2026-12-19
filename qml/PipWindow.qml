// The little window of picture-in-picture: the tab's own page, with its
// video lifted over it (PipPage), and buttons over that while the pointer is
// on it. Main.openPip makes it; there is one at a time.
import QtQuick
import QtQuick.Window
import Hermod

Window {
    id: pip

    property var app
    property var tab
    // The video's picture, and what it's doing (data/pip.js).
    property size shape: Qt.size(16, 9)
    property var now: ({ playing: true, ended: false, time: 0, duration: 0, muted: false })
    property int misses: 0

    readonly property real aspect: shape.width > 0 && shape.height > 0 ? shape.width / shape.height : 16 / 9
    // With the pointer on it, or after a tap; gone again while it plays.
    readonly property bool showButtons: (hover.hovered || cover.tapped) && (!idle.done || !now.playing) || seeking.pressed
    readonly property alias holder: holder
    // The keyboard is for this window's buttons, not the page in it.
    function takeKeys() { cover.forceActiveFocus() }

    // The window's size for a longer side that long: the video's shape, room
    // for the buttons, and not larger than most of the screen.
    function sizeFor(side) {
        const least = aspect >= 1 ? Math.max(minimumWidth, minimumHeight * aspect) : Math.max(minimumHeight, minimumWidth / aspect)
        const most = Math.min(aspect >= 1 ? Screen.width * 0.8 : Screen.height * 0.8, Screen.height * 0.8 * Math.max(1, aspect))
        const long = Math.min(most, Math.max(least, side))
        return aspect >= 1 ? Qt.size(Math.round(long), Math.round(long / aspect)) : Qt.size(Math.round(long * aspect), Math.round(long))
    }

    title: "Picture-in-picture"
    color: "#000000"
    flags: Qt.Window | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
    minimumWidth: 150
    minimumHeight: 112
    onClosing: app.closePip(true)

    // Resized to another shape than the video's: no black edges for long.
    Timer {
        id: settle
        interval: 450
        onTriggered: {
            if (pip.visibility !== Window.Windowed)
                return
            const side = Math.max(pip.width, pip.height)
            const wanted = pip.sizeFor(side)
            if (Math.abs(wanted.width - pip.width) > 2 || Math.abs(wanted.height - pip.height) > 2) {
                pip.width = wanted.width
                pip.height = wanted.height
            }
            Prefs.values.pipSize = side
        }
    }
    onWidthChanged: resized()
    onHeightChanged: resized()
    onShapeChanged: settle.restart()
    readonly property real pageZoom: tab ? tab.view.zoomFactor : 1
    onPageZoomChanged: resized()
    function resized() {
        if (!tab)
            return
        tab.pip.resize(width, height)
        settle.restart()
    }

    function refresh() {
        if (!tab)
            return
        tab.pip.state(function (s) {
            if (!pip.tab)
                return
            if (!s) {
                // Gone for a moment (the player puts in another), or for good.
                if (++pip.misses >= 4)
                    pip.app.closePip(false)
                return
            }
            pip.misses = 0
            if (!seeking.pressed)
                pip.now = s
            if (s.width > 0 && s.height > 0 && (s.width !== pip.shape.width || s.height !== pip.shape.height))
                pip.shape = Qt.size(s.width, s.height)
        })
    }
    function act(name, value) {
        // For the page, this is the user pressing something (data/pip.js).
        if (!now.pressed && (name === "play" || name === "mute" && value === 0))
            Backend.pressForPage(tab.view)
        tab.pip.act(name, value)
        soon.restart()
    }
    function togglePlaying() { act(now.playing ? "pause" : "play") }
    function toggleSound() { act("mute", now.muted ? 0 : 1) }
    Timer { interval: 500; repeat: true; running: pip.visible; onTriggered: pip.refresh() }
    Timer { id: soon; interval: 60; onTriggered: pip.refresh() }

    // The page keeps the size it had in its tab; the window shows its top
    // left, where the video is.
    Item {
        id: holder
        width: Math.max(pip.tab ? pip.tab.width : 0, pip.width)
        height: Math.max(pip.tab ? pip.tab.height : 0, pip.height)
    }

    // Between two videos, or after the last, not the page.
    Rectangle {
        anchors.fill: parent
        color: "#000000"
        visible: pip.misses > 0
    }

    Item {
        id: cover
        property bool tapped: false
        anchors.fill: parent
        focus: true
        Keys.onPressed: function (event) {
            event.accepted = true
            if (event.key === Qt.Key_Space || event.key === Qt.Key_K)
                pip.togglePlaying()
            else if (event.key === Qt.Key_Left)
                pip.act("skip", -5)
            else if (event.key === Qt.Key_Right)
                pip.act("skip", 5)
            else if (event.key === Qt.Key_M)
                pip.toggleSound()
            else if (event.key === Qt.Key_Escape)
                pip.app.closePip(false)
            else
                event.accepted = false
        }

        // Nothing reaches the page: pressing anywhere moves the window.
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            onPressed: {
                cover.tapped = true
                idle.wake()
            }
            onWheel: function (wheel) { wheel.accepted = true }
        }
        DragHandler {
            target: null
            onActiveChanged: if (active) pip.startSystemMove()
        }
        HoverHandler {
            id: hover
            onPointChanged: idle.wake()
        }
        Timer {
            id: idle
            property bool done: false
            function wake() {
                done = false
                restart()
            }
            interval: 2500
            onTriggered: {
                done = true
                cover.tapped = false
            }
        }

        Item {
            anchors.fill: parent
            opacity: pip.showButtons ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: Theme.animFast } }

            Rectangle {
                anchors.fill: parent
                gradient: Gradient {
                    GradientStop { position: 0; color: "#99000000" }
                    GradientStop { position: 0.35; color: "#33000000" }
                    GradientStop { position: 0.6; color: "#33000000" }
                    GradientStop { position: 1; color: "#B3000000" }
                }
            }

            component PipButton: Rectangle {
                id: button
                property string icon
                property string tip
                property real iconSize: 16
                property bool filled: false
                signal clicked()
                width: 30
                height: 30
                radius: width / 2
                color: area.pressed ? "#59FFFFFF" : area.containsMouse ? "#33FFFFFF" : "transparent"
                Accessible.role: Accessible.Button
                Accessible.name: tip
                Icon {
                    anchors.centerIn: parent
                    name: button.icon
                    size: button.iconSize
                    filled: button.filled
                    color: "#FFFFFF"
                }
                MouseArea {
                    id: area
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: button.clicked()
                }
            }

            PipButton {
                id: backButton
                anchors { left: parent.left; top: parent.top; margins: 6 }
                icon: "pipback"
                tip: "Back to its tab"
                onClicked: pip.app.closePip(false, true)
            }
            PipButton {
                id: closeButton
                anchors { right: parent.right; top: parent.top; margins: 6 }
                icon: "close"
                tip: "Close and pause"
                onClicked: pip.app.closePip(true)
            }

            Row {
                anchors.centerIn: parent
                spacing: 10
                PipButton {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: pip.now.duration > 0
                    icon: "skipback"
                    iconSize: 18
                    tip: "Back 10 seconds"
                    onClicked: pip.act("skip", -10)
                }
                PipButton {
                    width: 44
                    height: 44
                    icon: pip.now.playing ? "pause" : "play"
                    filled: !pip.now.playing
                    iconSize: 26
                    tip: pip.now.playing ? "Pause" : "Play"
                    onClicked: pip.togglePlaying()
                }
                PipButton {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: pip.now.duration > 0
                    icon: "skipahead"
                    iconSize: 18
                    tip: "Ahead 10 seconds"
                    onClicked: pip.act("skip", 10)
                }
            }

            PipButton {
                id: soundButton
                anchors { right: parent.right; bottom: parent.bottom; rightMargin: 6; bottomMargin: pip.now.duration > 0 ? 14 : 6 }
                icon: pip.now.muted ? "mute" : "speaker"
                tip: pip.now.muted ? "Turn the sound on" : "Mute"
                onClicked: pip.toggleSound()
            }
            Text {
                anchors { left: parent.left; leftMargin: 12; verticalCenter: soundButton.verticalCenter }
                visible: pip.now.duration > 0
                text: pip.clock(pip.now.time) + " / " + pip.clock(pip.now.duration)
                color: "#FFFFFF"
                font.pixelSize: Theme.px(11)
            }
            // Where it is; pressed or dragged, it goes there.
            MouseArea {
                id: seeking
                anchors { left: parent.left; right: parent.right; bottom: parent.bottom; leftMargin: 12; rightMargin: 12; bottomMargin: 2 }
                height: 14
                visible: pip.now.duration > 0
                hoverEnabled: true
                preventStealing: true
                function go() {
                    const to = Math.max(0, Math.min(1, mouseX / width)) * pip.now.duration
                    pip.now = Object.assign({}, pip.now, { time: to })
                    pip.act("seek", to)
                }
                onPressed: go()
                onPositionChanged: if (pressed) go()
                Rectangle {
                    anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter }
                    height: seeking.containsMouse || seeking.pressed ? 5 : 3
                    radius: height / 2
                    color: "#66FFFFFF"
                    Rectangle {
                        width: pip.now.duration > 0 ? parent.width * Math.min(1, pip.now.time / pip.now.duration) : 0
                        height: parent.height
                        radius: height / 2
                        color: Theme.accent
                    }
                }
            }
        }
    }
    function clock(seconds) {
        const s = Math.floor(seconds || 0), two = n => String(n).padStart(2, "0")
        return s >= 3600 ? Math.floor(s / 3600) + ":" + two(Math.floor(s / 60) % 60) + ":" + two(s % 60)
                         : Math.floor(s / 60) + ":" + two(s % 60)
    }

    component Edge: MouseArea {
        property int edges: 0
        onPressed: pip.startSystemResize(edges)
    }
    Edge { edges: Qt.LeftEdge; cursorShape: Qt.SizeHorCursor; width: 5; anchors { left: parent.left; top: parent.top; bottom: parent.bottom } }
    Edge { edges: Qt.RightEdge; cursorShape: Qt.SizeHorCursor; width: 5; anchors { right: parent.right; top: parent.top; bottom: parent.bottom } }
    Edge { edges: Qt.TopEdge; cursorShape: Qt.SizeVerCursor; height: 5; anchors { top: parent.top; left: parent.left; right: parent.right } }
    Edge { edges: Qt.BottomEdge; cursorShape: Qt.SizeVerCursor; height: 4; anchors { bottom: parent.bottom; left: parent.left; right: parent.right } }
    Edge { edges: Qt.TopEdge | Qt.LeftEdge; cursorShape: Qt.SizeFDiagCursor; width: 11; height: 11; anchors { top: parent.top; left: parent.left } }
    Edge { edges: Qt.TopEdge | Qt.RightEdge; cursorShape: Qt.SizeBDiagCursor; width: 11; height: 11; anchors { top: parent.top; right: parent.right } }
    Edge { edges: Qt.BottomEdge | Qt.LeftEdge; cursorShape: Qt.SizeBDiagCursor; width: 11; height: 11; anchors { bottom: parent.bottom; left: parent.left } }
    Edge { edges: Qt.BottomEdge | Qt.RightEdge; cursorShape: Qt.SizeFDiagCursor; width: 11; height: 11; anchors { bottom: parent.bottom; right: parent.right } }
}
