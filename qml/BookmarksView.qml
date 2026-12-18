// The bookmarks panel: the folders and bookmarks of one folder (the top one
// is what the bookmarks bar shows), or every bookmark that matches a search.
// Each row has a menu to open, change, move or delete it.
import QtQuick
import QtQuick.Layouts
import Hermod

ColumnLayout {
    id: view

    property var browser
    property int folder: 0
    readonly property bool searching: search.text.trim() !== ""
    readonly property var path: {
        Store.bookmarksVersion
        return Store.folderPath(folder)
    }
    readonly property var rows: {
        Store.bookmarksVersion
        if (!searching)
            return Store.folderItems(folder)
        const words = search.text.toLowerCase().split(/\s+/).filter(w => w !== "")
        const matches = text => words.every(w => text.toLowerCase().indexOf(w) >= 0)
        const folders = Store.allFolders().filter(f => matches(f.name)).map(f => ({ kind: "folder", id: f.id, name: f.name }))
        const marks = Store.bookmarks().filter(b => matches((b.title || "") + " " + b.url))
                .map(b => ({ kind: "bookmark", url: b.url, title: b.title, folder: b.folder }))
        return folders.concat(marks)
    }

    // A folder that's gone (deleted from a menu) leaves for the top.
    onPathChanged: if (folder !== 0 && path.length === 0) folder = 0

    function openFolder(id) {
        search.text = ""
        folder = id
    }
    function urlsIn(id) {
        const out = []
        const walk = (f, depth) => {
            for (const item of Store.folderItems(f)) {
                if (item.kind === "bookmark")
                    out.push(item.url)
                else if (depth < 30)
                    walk(item.id, depth + 1)
            }
        }
        walk(id, 0)
        return out
    }
    function showItemMenu(item, px, py) {
        const items = []
        if (item.kind === "bookmark") {
            items.push({ text: "Open in a new tab", icon: "plus", action: () => view.browser.openInNewTab(item.url, false) })
            items.push({ text: "Open in a private window", icon: "private", action: () => view.browser.app.newWindow([item.url], true) })
            items.push({ text: "Edit or move", icon: "folder", action: () => editor.editBookmark(item.url, false, false) })
        } else {
            const urls = urlsIn(item.id)
            items.push({ text: urls.length === 1 ? "Open its bookmark in a new tab" : "Open its " + urls.length + " bookmarks in new tabs",
                         icon: "plus", enabled: urls.length > 0 && urls.length <= 40,
                         action: () => urls.forEach((u, i) => view.browser.openInNewTab(u, i > 0)) })
            items.push({ text: "Rename or move", icon: "folder", action: () => editor.editFolder(item.id) })
        }
        if (!searching) {
            const i = rows.findIndex(r => r.kind === item.kind && (r.kind === "folder" ? r.id === item.id : r.url === item.url))
            items.push({ text: "Move up", icon: "up", enabled: i > 0, action: () => Store.shiftItem(item, -1) })
            items.push({ text: "Move down", icon: "down", enabled: i >= 0 && i < rows.length - 1, action: () => Store.shiftItem(item, 1) })
        }
        items.push({ separator: true })
        if (item.kind === "bookmark") {
            items.push({ text: "Delete", icon: "trash", action: () => Store.removeBookmark(item.url) })
        } else {
            // The menu says what goes with it: that's the confirmation.
            const n = Store.folderCounts(item.id)
            const inside = []
            if (n.bookmarks > 0)
                inside.push(n.bookmarks === 1 ? "1 bookmark" : n.bookmarks + " bookmarks")
            if (n.folders > 0)
                inside.push(n.folders === 1 ? "1 folder" : n.folders + " folders")
            items.push({ text: inside.length ? "Delete it and the " + inside.join(" and ") + " in it" : "Delete the folder",
                         icon: "trash", action: () => Store.removeFolder(item.id) })
        }
        view.browser.showMenu(px, py, items)
    }

    spacing: 10

    SearchField {
        id: search
        Layout.fillWidth: true
        placeholder: "Search bookmarks"
    }

    // Where we are: Bookmarks bar › folder › folder, and a new folder here.
    RowLayout {
        visible: !view.searching
        Layout.fillWidth: true
        spacing: 4
        IconButton {
            visible: view.folder !== 0
            implicitWidth: 28
            implicitHeight: 28
            icon: "back"
            iconSize: 14
            tip: "Back"
            onClicked: view.openFolder(view.path.length > 1 ? view.path[view.path.length - 2].id : 0)
        }
        Flickable {
            Layout.fillWidth: true
            implicitHeight: 28
            contentWidth: crumbs.implicitWidth
            clip: true
            interactive: contentWidth > width
            Row {
                id: crumbs
                height: parent.height
                spacing: 2
                Repeater {
                    model: [{ id: 0, name: "Bookmarks bar" }].concat(view.path)
                    delegate: Row {
                        required property var modelData
                        required property int index
                        height: crumbs.height
                        spacing: 2
                        Text {
                            visible: index > 0
                            anchors.verticalCenter: parent.verticalCenter
                            text: "›"
                            color: Theme.subtext
                            font.pixelSize: Theme.px(13)
                        }
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: crumbText.implicitWidth + 12
                            height: 24
                            radius: 6
                            color: crumbArea.containsMouse ? Theme.alpha(Theme.text, 0.08) : "transparent"
                            Text {
                                id: crumbText
                                anchors.centerIn: parent
                                text: modelData.name
                                color: modelData.id === view.folder ? Theme.text : Theme.subtext
                                font.pixelSize: Theme.px(13)
                                font.weight: modelData.id === view.folder ? Font.DemiBold : Font.Normal
                            }
                            MouseArea {
                                id: crumbArea
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: view.openFolder(modelData.id)
                            }
                        }
                    }
                }
            }
        }
        IconButton {
            implicitWidth: 28
            implicitHeight: 28
            icon: "plus"
            iconSize: 14
            tip: "New folder here"
            onClicked: editor.newFolder(view.folder)
        }
    }

    ListView {
        id: list
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        spacing: 2
        model: view.rows

        delegate: Rectangle {
            id: row
            required property var modelData
            readonly property bool isFolder: modelData.kind === "folder"
            width: list.width
            height: 46
            radius: 8
            color: rowArea.containsMouse || moreButton.hovered ? Theme.alpha(Theme.text, 0.06) : "transparent"

            MouseArea {
                id: rowArea
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton
                onClicked: function (mouse) {
                    if (mouse.button === Qt.RightButton) {
                        const p = mapToItem(null, mouse.x, mouse.y)
                        view.showItemMenu(row.modelData, p.x, p.y)
                    } else if (row.isFolder) {
                        view.openFolder(row.modelData.id)
                    } else if (mouse.button === Qt.MiddleButton) {
                        view.browser.openInNewTab(row.modelData.url, true)
                    } else {
                        view.browser.openUrl(row.modelData.url)
                    }
                }
            }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 4
                spacing: 10
                Icon {
                    name: row.isFolder ? "folder" : "star"
                    filled: !row.isFolder
                    size: 15
                    color: row.isFolder ? Theme.subtext : Theme.accent
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    Text {
                        Layout.fillWidth: true
                        text: row.isFolder ? row.modelData.name : (row.modelData.title || row.modelData.url)
                        elide: Text.ElideRight
                        color: Theme.text
                        font.pixelSize: Theme.px(13)
                    }
                    Text {
                        Layout.fillWidth: true
                        text: {
                            if (row.isFolder) {
                                Store.bookmarksVersion
                                const n = Store.folderCounts(row.modelData.id)
                                return n.bookmarks === 0 && n.folders === 0 ? "Empty"
                                       : n.bookmarks === 1 ? "1 bookmark" : n.bookmarks + " bookmarks"
                            }
                            const where = view.searching && row.modelData.folder ? Store.folderName(row.modelData.folder) + " · " : ""
                            return where + Backend.displayUrl(row.modelData.url)
                        }
                        elide: Text.ElideRight
                        color: Theme.subtext
                        font.pixelSize: Theme.px(11)
                    }
                }
                IconButton {
                    id: moreButton
                    implicitWidth: 26
                    implicitHeight: 26
                    icon: "menu"
                    iconSize: 13
                    opacity: rowArea.containsMouse || hovered ? 1 : 0
                    tip: "More"
                    onClicked: {
                        const p = mapToItem(null, 0, height + 2)
                        view.showItemMenu(row.modelData, p.x - 240, p.y)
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
            text: view.searching ? "Nothing found."
                  : view.folder !== 0 ? "This folder is empty."
                  : "Click the star in the address bar to keep a page here."
            color: Theme.subtext
            font.pixelSize: Theme.px(13)
        }
    }

    BookmarkEditor {
        id: editor
        browser: view.browser
    }
}
