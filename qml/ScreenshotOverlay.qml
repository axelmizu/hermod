// Taking a screenshot of the page: drag to choose a part of it, or take all
// that shows. Saved as a PNG in Downloads and copied (Backend.saveScreenshot).
import QtQuick
import QtQuick.Layouts
import QtQuick.Window
import Hermod

Item {
    id: shot

    property var browser
    property var tab: null
    property point from: Qt.point(0, 0)
    property rect area: Qt.rect(0, 0, 0, 0)
    property bool dragging: false
    readonly property bool hasArea: area.width >= 8 && area.height >= 8

    function start(t) {
        if (!t)
            return
        tab = t
        area = Qt.rect(0, 0, 0, 0)
        dragging = false
        visible = true
        forceActiveFocus()
    }
    function cancel() {
        visible = false
        tab = null
        if (browser && browser.currentTab)
            browser.currentTab.view.forceActiveFocus()
    }
    // r: the part of the tab, in its own coordinates (all of it if empty).
    function capture(r) {
        const t = tab
        visible = false
        tab = null
        if (!t)
            return
        const dpr = Screen.devicePixelRatio || 1
        const whole = r.width < 1 || r.height < 1
        const part = whole ? Qt.rect(0, 0, t.width, t.height) : r
        // The page at the screen's own resolution, then the part is cut out.
        const grabbing = t.grabToImage(function (result) {
            const path = Backend.saveScreenshot(result.image, Qt.rect(part.x * dpr, part.y * dpr, part.width * dpr, part.height * dpr),
                                                t.isNewTab ? "" : Backend.host(t.url))
            if (path !== "")
                browser.showNotice("Screenshot saved in Downloads and copied", "Show in folder", () => Backend.showInFolder(path), true,
                                   !browser.hasPhone ? null : { text: "Send to phone", action: () => {
                                       const problem = Gna.sendFile(path)
                                       browser.showNotice(problem || "Sent to your phone", "", null, true)
                                   } })
            else
                browser.showNotice("The screenshot could not be saved")
        }, Qt.size(Math.round(t.width * dpr), Math.round(t.height * dpr)))
        if (!grabbing)
            browser.showNotice("The screenshot could not be taken")
        t.view.forceActiveFocus()
    }

    visible: false
    focus: visible
    Keys.onEscapePressed: shot.cancel()
    Keys.onReturnPressed: shot.capture(shot.area)
    Keys.onEnterPressed: shot.capture(shot.area)

    // The page darkened, but for the part chosen.
    readonly property color shade: Qt.rgba(0, 0, 0, 0.45)
    Rectangle { x: 0; y: 0; width: parent.width; height: shot.hasArea ? shot.area.y : parent.height; color: shot.shade }
    Rectangle {
        visible: shot.hasArea
        x: 0; y: shot.area.y + shot.area.height
        width: parent.width; height: parent.height - y
        color: shot.shade
    }
    Rectangle {
        visible: shot.hasArea
        x: 0; y: shot.area.y
        width: shot.area.x; height: shot.area.height
        color: shot.shade
    }
    Rectangle {
        visible: shot.hasArea
        x: shot.area.x + shot.area.width; y: shot.area.y
        width: parent.width - x; height: shot.area.height
        color: shot.shade
    }
    Rectangle {
        visible: shot.hasArea
        x: shot.area.x - 1; y: shot.area.y - 1
        width: shot.area.width + 2; height: shot.area.height + 2
        color: "transparent"
        border.color: Theme.accent
        border.width: 2
    }
    // Its size, in the screen's pixels.
    Rectangle {
        visible: shot.hasArea
        x: Math.min(shot.area.x, parent.width - width - 6)
        y: shot.area.y + shot.area.height + 6 + height < parent.height ? shot.area.y + shot.area.height + 6 : shot.area.y - height - 6
        width: sizeText.implicitWidth + 14
        height: 22
        radius: 6
        color: Theme.raised
        Text {
            id: sizeText
            anchors.centerIn: parent
            text: Math.round(shot.area.width * (Screen.devicePixelRatio || 1)) + " × " + Math.round(shot.area.height * (Screen.devicePixelRatio || 1))
            color: Theme.text
            font.pixelSize: Theme.px(11)
        }
    }

    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.CrossCursor
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onPressed: function (mouse) {
            if (mouse.button === Qt.RightButton) {
                shot.cancel()
                return
            }
            shot.from = Qt.point(mouse.x, mouse.y)
            shot.area = Qt.rect(mouse.x, mouse.y, 0, 0)
            shot.dragging = true
        }
        onPositionChanged: function (mouse) {
            if (!shot.dragging)
                return
            const x = Math.max(0, Math.min(mouse.x, width)), y = Math.max(0, Math.min(mouse.y, height))
            shot.area = Qt.rect(Math.min(x, shot.from.x), Math.min(y, shot.from.y), Math.abs(x - shot.from.x), Math.abs(y - shot.from.y))
        }
        onReleased: {
            shot.dragging = false
            if (shot.hasArea)
                shot.capture(shot.area)
        }
    }

    // What to do, at the top.
    Rectangle {
        visible: !shot.dragging
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: 14
        width: bar.implicitWidth + 24
        height: 46
        radius: 12
        color: Theme.surface
        border.color: Theme.border
        RowLayout {
            id: bar
            anchors.centerIn: parent
            spacing: 10
            Icon { name: "camera"; size: 16; color: Theme.subtext }
            Text {
                text: "Drag to choose a part of the page, or"
                color: Theme.text
                font.pixelSize: Theme.px(13)
            }
            Btn {
                primary: true
                text: "Take all that shows"
                onClicked: shot.capture(Qt.rect(0, 0, 0, 0))
            }
            Btn {
                text: "Cancel"
                onClicked: shot.cancel()
            }
        }
        MouseArea {
            anchors.fill: parent
            z: -1
        }
    }
}
