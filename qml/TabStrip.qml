// The window's tabs and tab groups (BrowserWindow.stripItems): along the
// title bar, or down the sidebar (vertical; narrow: icons only). Tabs and
// groups are dragged to another place, into a group, or out of the strip
// for a window of their own.
import QtQuick
import Hermod

Flickable {
    id: strip

    property var browser
    property bool vertical: false
    property bool narrow: false
    // A tab chosen with the arrow keys takes the keyboard focus (TabChip).
    property bool keyMove: false
    // How far the tabs may spread, in the title bar.
    property real room: 0

    readonly property var items: browser.stripItems
    readonly property int gap: vertical ? 2 : 4
    readonly property real pinnedWidth: 40
    readonly property int tabCount: items.filter(i => i.kind === "tab" && !i.tab.pinned).length
    readonly property real fixedWidth: items.reduce((sum, i) => sum + (i.kind === "group" ? groupWidth(i.group) + gap
                                                                      : i.tab.pinned ? pinnedWidth + gap : 0), 0)
    readonly property real tabWidth: Math.max(120, Math.min(232, (room - fixedWidth) / Math.max(1, tabCount) - gap))

    function groupWidth(group) {
        return Math.max(26, Math.min(160, metrics.advanceWidth(groupLabel(group)) + 22))
    }
    // A group without a name shows its colour alone, or how many tabs it hides.
    function groupLabel(group) {
        const hidden = group.collapsed ? String(browser.tabsIn(group.id).length) : ""
        return group.name + (group.name !== "" && hidden !== "" ? " · " : "") + hidden
    }
    // Scrolls until t (or its collapsed group) shows.
    function reveal(t) {
        Qt.callLater(() => {
            const i = items.findIndex(x => x.kind === "tab" ? x.tab === t : x.group.collapsed && x.group.id === t.group)
            const cell = i >= 0 ? cells.itemAt(i) : null
            if (!cell)
                return
            if (vertical)
                contentY = Math.max(0, Math.min(cell.y, Math.max(contentY, cell.y + cell.height - height)))
            else
                contentX = Math.max(0, Math.min(cell.x, Math.max(contentX, cell.x + cell.width - width)))
        })
    }
    // The item at index was dragged dx, dy and let go. Well out of the strip
    // it gets a window of its own; else it goes where it is now, among the
    // others (BrowserWindow.placeItem).
    function dropped(index, dx, dy) {
        const item = items[index]
        if (item.kind === "tab" && browser.splitView.take(item.tab))
            return
        if (Math.abs(vertical ? dx : dy) > (vertical ? Math.max(60, width * 0.6) : 60)) {
            browser.itemTornOff(item)
            return
        }
        const cell = cells.itemAt(index)
        const middle = vertical ? cell.y + cell.height / 2 + dy : cell.x + cell.width / 2 + dx
        let place = 0, end = 0, onto = null
        for (let i = 0; i < items.length; i++) {
            if (i === index || (item.kind === "group" && items[i].kind === "tab" && items[i].tab.group === item.group.id))
                continue
            const other = cells.itemAt(i)
            const start = vertical ? other.y : other.x, size = vertical ? other.height : other.width
            if (items[i].kind === "group" && middle >= start && middle <= start + size)
                onto = items[i].group
            if (start + size / 2 < middle)
                place++
            end = start + size
        }
        // A tab let go beyond the last one leaves its group.
        const past = middle > end + (vertical ? cell.height : cell.width) / 2
        browser.placeItem(item, place, onto, past)
    }

    contentWidth: vertical ? width : grid.width
    contentHeight: vertical ? grid.height : height
    flickableDirection: vertical ? Flickable.VerticalFlick : Flickable.HorizontalFlick
    interactive: vertical ? contentHeight > height : contentWidth > width
    boundsBehavior: Flickable.StopAtBounds
    // A mouse drag moves tabs, never the strip; the wheel scrolls it.
    acceptedButtons: Qt.NoButton
    clip: true

    WheelHandler {
        enabled: !strip.vertical && strip.interactive
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        onWheel: function (event) {
            const by = Math.abs(event.angleDelta.x) > Math.abs(event.angleDelta.y) ? event.angleDelta.x : event.angleDelta.y
            strip.contentX = Math.max(0, Math.min(strip.contentWidth - strip.width, strip.contentX - by))
        }
    }

    FontMetrics {
        id: metrics
        font.pixelSize: Theme.px(12)
        font.weight: Font.DemiBold
    }

    Grid {
        id: grid
        rows: strip.vertical ? Math.max(1, strip.items.length) : 1
        columns: strip.vertical ? 1 : Math.max(1, strip.items.length)
        spacing: strip.gap
        Repeater {
            id: cells
            model: strip.items
            delegate: Item {
                id: cell
                required property var modelData
                required property int index
                readonly property bool isGroup: modelData.kind === "group"
                width: strip.vertical ? strip.width : isGroup ? strip.groupWidth(modelData.group)
                                                    : modelData.tab.pinned ? strip.pinnedWidth : strip.tabWidth
                height: strip.vertical ? (isGroup ? 30 : 34) : strip.height
                z: loader.item && loader.item.dragging ? 10 : 0
                Loader {
                    id: loader
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    sourceComponent: cell.isGroup ? groupChip : tabChip
                }
                Component {
                    id: tabChip
                    TabChip {
                        tab: cell.modelData.tab
                        current: cell.modelData.tab === strip.browser.currentTab
                        beside: cell.modelData.tab.partner !== null && cell.modelData.tab.partner === strip.browser.currentTab
                        onDraggedTo: function (x, y) { strip.browser.splitView.dragged(tab, x, y) }
                        vertical: strip.vertical
                        narrow: strip.narrow
                        groupColor: cell.modelData.group ? Theme.groupColor(cell.modelData.group.color) : "transparent"
                        onActivated: strip.browser.activate(tab)
                        onCloseRequested: strip.browser.askToClose(tab)
                        onDropped: function (dx, dy) { strip.dropped(cell.index, dx, dy) }
                        onMenuRequested: function (x, y) { strip.browser.showTabMenu(tab, x, y) }
                        onHoverChanged: function (on) { strip.browser.tabHover(tab, this, on) }
                        onStepRequested: function (by) {
                            strip.keyMove = true
                            strip.browser.cycleTab(by)
                        }
                        onCurrentChanged: {
                            if (current && strip.keyMove) {
                                strip.keyMove = false
                                forceActiveFocus(Qt.TabFocusReason)
                            }
                        }
                    }
                }
                Component {
                    id: groupChip
                    TabGroupChip {
                        group: cell.modelData.group
                        label: strip.groupLabel(cell.modelData.group)
                        count: strip.browser.tabsIn(cell.modelData.group.id).length
                        vertical: strip.vertical
                        narrow: strip.narrow
                        onToggled: strip.browser.toggleGroup(group.id)
                        onDropped: function (dx, dy) { strip.dropped(cell.index, dx, dy) }
                        onMenuRequested: function (x, y) { strip.browser.editGroup(group.id, x, y) }
                    }
                }
            }
        }
    }
}
