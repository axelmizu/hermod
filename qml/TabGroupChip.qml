// The name of a tab group, before its tabs: a click folds them away or
// shows them again, a right-click opens the group's editor (TabGroupEditor).
import QtQuick
import QtQuick.Layouts
import Hermod

Rectangle {
    id: chip

    property var group
    property string label
    property int count: 0
    property bool vertical: false
    property bool narrow: false
    readonly property color tint: Theme.groupColor(group ? group.color : "")
    signal toggled()
    signal dropped(real dx, real dy)
    signal menuRequested(real x, real y)

    property point dragOffset: Qt.point(0, 0)
    property point pressedAt: Qt.point(0, 0)
    readonly property bool dragging: dragHandler.active
    readonly property bool tearing: dragging && Math.abs(vertical ? dragOffset.x : dragOffset.y) > 36
    opacity: tearing ? 0.8 : 1
    transform: Translate {
        x: chip.dragging && (!chip.vertical || chip.tearing) ? chip.dragOffset.x : 0
        y: chip.dragging && (chip.vertical || chip.tearing) ? chip.dragOffset.y : 0
    }

    height: vertical ? 28 : 24
    radius: 8
    activeFocusOnTab: true
    Accessible.role: Accessible.Button
    Accessible.name: "Tab group " + (group && group.name !== "" ? group.name : label) + ", " + count + (count === 1 ? " tab" : " tabs")
                     + (group && group.collapsed ? ", folded" : "")
    Accessible.onPressAction: toggled()
    Keys.onSpacePressed: toggled()
    Keys.onReturnPressed: toggled()
    Keys.onEnterPressed: toggled()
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
    color: vertical ? (area.containsMouse ? Theme.alpha(Theme.text, 0.06) : "transparent")
                    : Theme.alpha(tint, area.containsMouse ? 0.95 : 0.8)

    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onPressed: function (mouse) {
            chip.pressedAt = mapToItem(null, mouse.x, mouse.y)
            if (mouse.button === Qt.RightButton)
                chip.menuRequested(chip.pressedAt.x, chip.pressedAt.y)
        }
        onClicked: function (mouse) {
            if (mouse.button === Qt.LeftButton)
                chip.toggled()
        }
        DragHandler {
            id: dragHandler
            target: null
            acceptedButtons: Qt.LeftButton
            onCentroidChanged: {
                if (active)
                    chip.dragOffset = Qt.point(centroid.scenePosition.x - chip.pressedAt.x,
                                               centroid.scenePosition.y - chip.pressedAt.y)
            }
            onActiveChanged: {
                if (active)
                    return
                const dx = chip.dragOffset.x, dy = chip.dragOffset.y
                chip.dragOffset = Qt.point(0, 0)
                chip.dropped(dx, dy)
            }
        }
    }
    Tip {
        text: (chip.group && chip.group.name !== "" ? chip.group.name + ", " : "") + chip.count + (chip.count === 1 ? " tab" : " tabs")
        shown: area.containsMouse && !chip.dragging
    }

    // In the title bar: the name on the group's colour.
    Text {
        visible: !chip.vertical
        anchors.centerIn: parent
        width: Math.min(implicitWidth, chip.width - 14)
        elide: Text.ElideRight
        textFormat: Text.PlainText
        text: chip.label
        color: Theme.accentInk
        font.pixelSize: Theme.px(12)
        font.weight: Font.DemiBold
    }
    // In the sidebar: an arrow, a dot of the colour, the name and the count.
    RowLayout {
        visible: chip.vertical
        anchors.fill: parent
        anchors.leftMargin: chip.narrow ? 0 : 8
        anchors.rightMargin: chip.narrow ? 0 : 10
        spacing: 7
        Rectangle {
            Layout.alignment: Qt.AlignCenter
            implicitWidth: chip.narrow ? 22 : 10
            implicitHeight: chip.narrow ? 18 : 10
            radius: chip.narrow ? 6 : 5
            color: chip.tint
            Text {
                visible: chip.narrow
                anchors.centerIn: parent
                text: chip.group && chip.group.collapsed ? chip.count : chip.group ? chip.group.name.substring(0, 1).toUpperCase() : ""
                color: Theme.accentInk
                font.pixelSize: Theme.px(11)
                font.weight: Font.DemiBold
            }
        }
        Text {
            visible: !chip.narrow
            Layout.fillWidth: true
            elide: Text.ElideRight
            textFormat: Text.PlainText
            text: chip.group && chip.group.name !== "" ? chip.group.name : "Group"
            color: Theme.text
            font.pixelSize: Theme.px(12)
            font.weight: Font.DemiBold
        }
        Text {
            visible: !chip.narrow && !!chip.group && chip.group.collapsed
            text: chip.count
            color: Theme.subtext
            font.pixelSize: Theme.px(11)
        }
        Icon {
            visible: !chip.narrow
            name: chip.group && chip.group.collapsed ? "forward" : "down"
            size: 12
            color: Theme.subtext
        }
    }
    FocusRing {}
}
