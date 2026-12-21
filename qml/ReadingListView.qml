// The reading list: pages kept to read later, unread first. Opening one
// marks it read; it stays in the list, under Read, until it's removed.
import QtQuick
import QtQuick.Layouts
import Hermod

ColumnLayout {
    id: view

    property var browser
    readonly property var tab: browser ? browser.currentTab : null
    readonly property var rows: {
        Store.readingVersion
        return Store.readingList()
    }
    readonly property int unread: rows.filter(r => !r.read).length
    readonly property bool canAdd: {
        Store.readingVersion
        return !!tab && !tab.isNewTab && Store.recordable(tab.url) && !Store.inReadingList(tab.url)
    }

    function open(item, newTab) {
        Store.setRead(item.url, true)
        if (newTab)
            browser.openInNewTab(item.url, true)
        else
            browser.openUrl(item.url)
    }
    function showItemMenu(item, px, py) {
        browser.showMenu(px, py, [
            { text: "Open in a new tab", icon: "plus", action: () => view.open(item, true) },
            { text: "Open in reader view", icon: "book", action: () => { Store.setRead(item.url, true); view.browser.openInReader(item.url) } },
            { text: item.read ? "Mark as unread" : "Mark as read", icon: "check", action: () => Store.setRead(item.url, !item.read) },
            { separator: true },
            { text: "Remove", icon: "trash", action: () => Store.removeFromReadingList(item.url) }
        ])
    }

    spacing: 10

    Btn {
        Layout.fillWidth: true
        primary: view.canAdd
        enabled: view.canAdd
        text: view.canAdd ? "Add this page" : view.tab && Store.inReadingList(view.tab.url) ? "This page is in the list" : "Add this page"
        onClicked: view.browser.addToReadingList(view.tab.url, view.tab.title)
    }

    ListView {
        id: list
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        spacing: 2
        model: view.rows
        section.property: "read"
        section.delegate: Text {
            required property string section
            width: list.width
            topPadding: section === "true" && view.unread > 0 ? 14 : 4
            bottomPadding: 6
            leftPadding: 8
            text: section === "true" ? "Read" : "Unread · " + view.unread
            color: Theme.subtext
            font.pixelSize: Theme.px(11)
            font.weight: Font.DemiBold
        }

        delegate: Rectangle {
            id: row
            required property var modelData
            width: list.width
            height: 46
            radius: 8
            color: rowArea.containsMouse || readButton.hovered || moreButton.hovered ? Theme.alpha(Theme.text, 0.06) : "transparent"

            Pressable {
                id: rowArea
                acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton
                name: row.modelData.title || row.modelData.url
                description: Backend.displayUrl(row.modelData.url)
                onClicked: function (mouse) {
                    if (mouse.button === Qt.RightButton) {
                        const p = mapToItem(null, mouse.x, mouse.y)
                        view.showItemMenu(row.modelData, p.x, p.y)
                    } else if (mouse.button === Qt.MiddleButton) {
                        view.open(row.modelData, true)
                    }
                }
                onActivated: view.open(row.modelData, false)
                onMenuRequested: {
                    const p = mapToItem(null, 24, height)
                    view.showItemMenu(row.modelData, p.x, p.y)
                }
            }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 4
                spacing: 10
                // A dot for unread.
                Rectangle {
                    Layout.preferredWidth: 8
                    Layout.preferredHeight: 8
                    radius: 4
                    color: row.modelData.read ? "transparent" : Theme.accent
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    Text {
                        Layout.fillWidth: true
                        text: row.modelData.title || row.modelData.url
                        elide: Text.ElideRight
                        color: row.modelData.read ? Theme.subtext : Theme.text
                        font.pixelSize: Theme.px(13)
                    }
                    Text {
                        Layout.fillWidth: true
                        text: Backend.host(row.modelData.url)
                        elide: Text.ElideRight
                        color: Theme.subtext
                        font.pixelSize: Theme.px(11)
                    }
                }
                IconButton {
                    id: readButton
                    implicitWidth: 26
                    implicitHeight: 26
                    icon: "check"
                    iconSize: 13
                    opacity: rowArea.containsMouse || hovered || moreButton.hovered ? 1 : 0
                    tip: row.modelData.read ? "Mark as unread" : "Mark as read"
                    onClicked: Store.setRead(row.modelData.url, !row.modelData.read)
                }
                IconButton {
                    id: moreButton
                    implicitWidth: 26
                    implicitHeight: 26
                    icon: "menu"
                    iconSize: 13
                    opacity: rowArea.containsMouse || hovered || readButton.hovered ? 1 : 0
                    tip: "More"
                    onClicked: {
                        const p = mapToItem(null, 0, height + 2)
                        view.showItemMenu(row.modelData, p.x - 220, p.y)
                    }
                }
            }
        }

        Text {
            anchors.centerIn: parent
            width: list.width - 40
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            visible: list.count === 0
            text: "Keep pages here to read later: add this page, or right-click a link."
            color: Theme.subtext
            font.pixelSize: Theme.px(13)
        }
    }
}
