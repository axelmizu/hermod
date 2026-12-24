// One tab in the tab strip: site icon (or a spinner while loading), title,
// sound button and close button. Middle click closes it.
import QtQuick
import QtQuick.Layouts
import Hermod

Rectangle {
    id: chip

    property var tab
    property bool current: false
    // Shown as well, on the other side of a split view.
    property bool beside: false
    // The pointer rests on it (not since a click): the window shows its card.
    property bool pressedSinceEnter: false
    readonly property bool hovering: area.containsMouse && !pressedSinceEnter && !dragging
    signal hoverChanged(bool on)
    onHoveringChanged: hoverChanged(hovering)
    signal activated()
    signal closeRequested()
    // Dragged and let go dx, dy away from where it was (TabStrip.dropped).
    signal dropped(real dx, real dy)
    // On its way, with the pointer at x, y in the window.
    signal draggedTo(real x, real y)
    // Right-click, at x, y in the window.
    signal menuRequested(real x, real y)
    // Left or Right (Up or Down down the side) with the keyboard focus on it.
    signal stepRequested(int by)
    // A pinned tab shows only the site's icon.
    readonly property bool pinned: tab ? tab.pinned : false
    // Down the sidebar (narrow: icons only), and its group's colour.
    property bool vertical: false
    property bool narrow: false
    property color groupColor: "transparent"
    readonly property bool iconOnly: vertical ? narrow : pinned

    // Where the drag is now; a chip pulled well out of the strip follows the
    // pointer down too, to show it will leave the window.
    property point dragOffset: Qt.point(0, 0)
    // Where the press was, in the window.
    property point pressedAt: Qt.point(0, 0)
    readonly property bool dragging: dragHandler.active
    readonly property bool tearing: dragging && Math.abs(vertical ? dragOffset.x : dragOffset.y) > 36
    opacity: tearing ? 0.8 : 1
    transform: Translate {
        x: chip.dragging && (!chip.vertical || chip.tearing) ? chip.dragOffset.x : 0
        y: chip.dragging && (chip.vertical || chip.tearing) ? chip.dragOffset.y : 0
    }

    readonly property var view: tab ? tab.view : null

    height: 32
    radius: 9

    // Only the open tab is a Tab stop; the arrow keys go to the others.
    activeFocusOnTab: current
    Accessible.role: Accessible.PageTab
    Accessible.name: !tab ? "" : (tab.isNewTab ? "New tab" : tab.title || Backend.displayUrl(tab.url))
                                 + (tab.containerInfo ? ", " + tab.containerInfo.name + " tab" : "")
                     + (pinned ? ", pinned" : "") + (tab.asleep ? ", sleeping" : "")
                     + (tab.sharing ? ", sharing your screen" : "") + (tab.muted ? ", muted" : view && view.recentlyAudible ? ", playing sound" : "")
    Accessible.selected: current
    Accessible.selectable: true
    Accessible.onPressAction: activated()
    Keys.onSpacePressed: activated()
    Keys.onReturnPressed: activated()
    Keys.onEnterPressed: activated()
    Keys.onDeletePressed: if (!pinned) closeRequested()
    Keys.onLeftPressed: if (!vertical) stepRequested(-1)
    Keys.onRightPressed: if (!vertical) stepRequested(1)
    Keys.onUpPressed: if (vertical) stepRequested(-1)
    Keys.onDownPressed: if (vertical) stepRequested(1)
    Keys.onMenuPressed: openMenuHere()
    Keys.onPressed: function (event) {
        if (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier)) {
            openMenuHere()
            event.accepted = true
        }
    }
    function openMenuHere() {
        const at = mapToItem(null, width / 2, height)
        menuRequested(at.x, at.y)
    }
    color: current ? Theme.raised : beside ? Theme.alpha(Theme.raised, 0.6) : area.containsMouse ? Theme.alpha(Theme.text, 0.06) : "transparent"
    border.width: current || beside ? 1 : 0
    border.color: Theme.alpha(Theme.border, 0.9)
    Behavior on color { ColorAnimation { duration: Theme.animFast } }

    readonly property bool grouped: groupColor.a > 0
    // Its colour (Main.containers): a line along the top, or down the right
    // in the sidebar.
    Rectangle {
        visible: !!chip.tab && !!chip.tab.containerInfo
        x: chip.vertical ? parent.width - 5 : 6
        y: chip.vertical ? 6 : 1
        width: chip.vertical ? 3 : parent.width - 12
        height: chip.vertical ? parent.height - 12 : 3
        radius: 1.5
        color: Theme.groupColor(chip.tab && chip.tab.containerInfo ? chip.tab.containerInfo.color : "")
    }
    Rectangle {
        visible: chip.grouped
        x: chip.vertical ? 3 : 8
        y: chip.vertical ? 5 : parent.height - 2
        width: chip.vertical ? 3 : parent.width - 16
        height: chip.vertical ? parent.height - 10 : 2
        radius: 1
        color: chip.groupColor
    }

    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton
        onContainsMouseChanged: if (!containsMouse) chip.pressedSinceEnter = false
        onPressed: function (mouse) {
            chip.pressedSinceEnter = true
            chip.pressedAt = mapToItem(null, mouse.x, mouse.y)
            if (mouse.button === Qt.LeftButton)
                chip.activated()
            else if (mouse.button === Qt.RightButton)
                chip.menuRequested(chip.pressedAt.x, chip.pressedAt.y)
        }
        onClicked: function (mouse) {
            if (mouse.button === Qt.MiddleButton)
                chip.closeRequested()
        }
        // In the MouseArea, so it sees the press too; it takes over once the
        // pointer has moved a little.
        DragHandler {
            id: dragHandler
            target: null
            acceptedButtons: Qt.LeftButton
            onCentroidChanged: {
                if (active) {
                    chip.dragOffset = Qt.point(centroid.scenePosition.x - chip.pressedAt.x,
                                               centroid.scenePosition.y - chip.pressedAt.y)
                    chip.draggedTo(centroid.scenePosition.x, centroid.scenePosition.y)
                }
            }
            onActiveChanged: {
                if (active)
                    return
                if (Backend.debugConsole())
                    console.log("[tabs] dropped", chip.tab ? chip.tab.url : "", "moved", chip.dragOffset.x, chip.dragOffset.y)
                // Numbers, not the point: a point read from a property follows
                // the property, and it's reset next.
                const dx = chip.dragOffset.x, dy = chip.dragOffset.y
                chip.dragOffset = Qt.point(0, 0)
                chip.dropped(dx, dy)
            }
        }
    }

    Tip {
        text: chip.tab ? chip.tab.title + (chip.tab.asleep ? " (sleeping)" : "") : ""
        shown: area.containsMouse && !Prefs.values.tabPreviews
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: chip.iconOnly ? (chip.width - 16) / 2 : chip.vertical && chip.grouped ? 16 : 10
        // A sleeping tab (Tab.rest) fades; it wakes when opened.
        opacity: chip.tab && chip.tab.asleep && !chip.current ? 0.55 : 1
        anchors.rightMargin: chip.iconOnly ? 0 : 4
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
            visible: !chip.iconOnly
            text: chip.tab ? chip.tab.title : ""
            elide: Text.ElideRight
            color: chip.current ? Theme.text : Theme.subtext
            font.pixelSize: Theme.px(12)
        }

        Icon {
            visible: !chip.iconOnly && chip.tab ? chip.tab.sharing : false
            name: "share-screen"
            size: 14
            color: Theme.danger
        }
        IconButton {
            visible: !chip.iconOnly && (chip.tab ? chip.tab.muted || (chip.view.recentlyAudible && !chip.view.audioMuted) : false)
            implicitWidth: 22
            implicitHeight: 22
            radius: 6
            icon: chip.tab && chip.tab.muted ? "mute" : "speaker"
            iconSize: 13
            iconColor: Theme.subtext
            tip: chip.tab && chip.tab.muted ? "Turn the sound on" : "Mute this tab"
            activeFocusOnTab: chip.current
            onClicked: chip.tab.muted = !chip.tab.muted
        }

        Icon {
            visible: !chip.iconOnly && chip.tab ? chip.tab.partner !== null : false
            name: "split"
            size: 13
            color: chip.current || chip.beside ? Theme.accent : Theme.subtext
        }
        Icon {
            visible: chip.pinned && !chip.iconOnly
            Layout.rightMargin: 6
            name: "pin"
            size: 12
            color: Theme.subtext
        }
        IconButton {
            visible: !chip.pinned && !chip.iconOnly
            implicitWidth: 22
            implicitHeight: 22
            radius: 6
            icon: "close"
            iconSize: 11
            iconColor: Theme.subtext
            opacity: chip.current || area.containsMouse || hovered ? 1 : 0
            tip: KeyMap.tip("Close tab", "closeTab")
            activeFocusOnTab: chip.current
            onClicked: chip.closeRequested()
        }
    }
    FocusRing {}
}
