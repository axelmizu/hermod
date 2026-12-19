// What's around the two pages of a split view (BrowserWindow.pair): a frame
// for each, in the accent colour on the side in use, and the handle between
// them. Also shows where a dragged tab would go. The tabs place themselves
// (Tab.qml) with the numbers from here.
import QtQuick
import Hermod

Item {
    id: split

    property var browser
    readonly property var tab: browser ? browser.currentTab : null
    readonly property var other: tab ? tab.partner : null
    readonly property bool shown: !!other && !browser.pageFullScreen

    // The gap between the sides, and the width of the frames.
    readonly property int gap: 8
    readonly property int frame: 2
    // The left side's width, for its share of the room; neither side gets
    // too narrow to use.
    function leftWidth(share) {
        const room = width - gap
        const least = Math.min(240, Math.round(room * 0.4))
        return Math.max(least, Math.min(room - least, Math.round(room * share)))
    }
    function setShare(share) {
        const s = Math.max(0.1, Math.min(0.9, share))
        tab.share = s
        other.share = s
    }

    Repeater {
        model: split.shown ? [split.tab, split.other] : []
        delegate: Rectangle {
            required property var modelData
            x: modelData.x - split.frame
            y: modelData.y - split.frame
            width: modelData.width + 2 * split.frame
            height: modelData.height + 2 * split.frame
            radius: 3
            color: "transparent"
            border.width: split.frame
            border.color: modelData === split.tab ? Theme.accent : Theme.alpha(Theme.border, 0.9)
        }
    }

    Item {
        visible: split.shown
        z: 2
        x: split.shown ? split.leftWidth(split.tab.share) : 0
        width: split.gap
        height: parent.height
        Rectangle {
            anchors.centerIn: parent
            width: 4
            height: 44
            radius: 2
            color: handle.pressed ? Theme.accent : Theme.alpha(Theme.text, handle.containsMouse ? 0.5 : 0.25)
        }
        MouseArea {
            id: handle
            property real grabbed: 0
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.SplitHCursor
            preventStealing: true
            onPressed: mouse => grabbed = mouse.x
            onPositionChanged: function (mouse) {
                if (pressed)
                    split.setShare((mapToItem(split, mouse.x, 0).x - grabbed) / (split.width - split.gap))
            }
            onDoubleClicked: split.setShare(0.5)
        }
    }

    // ---- a tab dragged over the left or right edge goes there, beside the
    // page that showed before it was pressed. { tab, other, right }, or null.
    property var drop: null
    function dragged(t, x, y) {
        const p = mapFromItem(null, x, y)
        const right = p.x > width * 0.7
        const on = p.x >= 0 && p.x <= width && p.y >= 20 && p.y <= height && (right || p.x < width * 0.3)
        const beside = on ? browser.tabToShowBeside(t) : null
        if (!beside)
            drop = null
        else if (!drop || drop.tab !== t || drop.right !== right)
            drop = { tab: t, other: beside, right: right }
    }
    function take(t) {
        const d = drop
        drop = null
        if (!d || d.tab !== t)
            return false
        browser.pair(d.other, d.tab, d.right)
        browser.activate(d.tab)
        return true
    }
    Rectangle {
        z: 3
        visible: !!split.drop
        x: split.drop && split.drop.right ? parent.width / 2 : 0
        width: parent.width / 2
        height: parent.height
        radius: 8
        color: Theme.alpha(Theme.accent, 0.22)
        border.width: 2
        border.color: Theme.accent
        Rectangle {
            anchors.centerIn: parent
            width: Math.min(dropText.implicitWidth + 28, parent.width - 20)
            height: 38
            radius: 10
            color: Theme.raised
            border.color: Theme.border
            Text {
                id: dropText
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 14
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                textFormat: Text.PlainText
                text: split.drop ? "Show beside “" + split.drop.other.title + "”" : ""
                color: Theme.text
                font.pixelSize: Theme.px(13)
            }
        }
    }
}
