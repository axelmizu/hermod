// Adding or changing a bookmark or a folder: its name, its address and the
// folder it's in. Opened by the star in the address bar (the bookmark is
// saved already, and Remove takes it back) and by the bookmarks panel.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Hermod

Popup {
    id: editor

    property var browser
    property string mode: "bookmark"   // "bookmark" or "folder"
    property bool isNew: false
    property bool fromStar: false
    property bool justMade: false      // a folder a drop has just made (BrowserWindow.dropBookmarkOn)
    property string url: ""            // the bookmark being changed
    property int folderId: 0           // the folder being changed (mode "folder")
    property int parentFolder: 0       // the folder it's in, or goes in
    property bool choosing: false      // the folder list is open
    property string problem: ""
    readonly property string heading: mode === "folder" ? (isNew ? "New folder" : justMade ? "Name the new folder" : "Rename folder")
                                    : fromStar && isNew ? "Bookmark added" : "Edit bookmark"
    // Folders it can go in: all, but a folder not into itself or one inside it.
    readonly property var choices: {
        Store.bookmarksVersion
        const all = Store.allFolders()
        let skip = []
        if (mode === "folder" && !isNew) {
            skip = [folderId]
            for (let i = 0; i < skip.length; i++)
                for (const f of all)
                    if (f.parent === skip[i] && skip.indexOf(f.id) < 0)
                        skip.push(f.id)
        }
        return [{ id: 0, name: "Bookmarks bar", depth: 0 }]
                .concat(all.filter(f => skip.indexOf(f.id) < 0).map(f => ({ id: f.id, name: f.name, depth: f.depth + 1 })))
    }

    // The bookmark of url; justAdded: the star has just saved it.
    function editBookmark(bookmarkUrl, star, justAdded, px, py) {
        const b = Store.bookmark(bookmarkUrl)
        if (!b)
            return
        justMade = false
        mode = "bookmark"
        url = b.url
        fromStar = star
        isNew = justAdded
        parentFolder = b.folder || 0
        nameField.text = b.title || ""
        urlField.text = b.url
        show(px, py)
    }
    function newFolder(parent, px, py) {
        justMade = false
        mode = "folder"
        isNew = true
        fromStar = false
        folderId = 0
        parentFolder = parent || 0
        nameField.text = "New folder"
        show(px, py)
    }
    function editFolder(id, px, py, made) {
        const f = Store.allFolders().find(x => x.id === id)
        if (!f)
            return
        justMade = !!made
        mode = "folder"
        isNew = false
        fromStar = false
        folderId = id
        parentFolder = f.parent
        nameField.text = f.name
        show(px, py)
    }
    function show(px, py) {
        problem = ""
        choosing = false
        newFolderField.text = ""
        // Over the page, below the star; or in the middle of the window.
        x = px === undefined ? Math.round((parent.width - width) / 2) : Math.max(8, Math.min(px - width + 20, parent.width - width - 8))
        y = py === undefined ? Math.round(parent.height / 5) : py
        open()
        nameField.input.forceActiveFocus()
        nameField.input.selectAll()
    }
    function save() {
        const name = nameField.text.trim()
        if (mode === "folder") {
            if (name === "") {
                problem = "A folder needs a name."
                return
            }
            if (isNew) {
                Store.addFolder(name, parentFolder)
            } else {
                Store.renameFolder(folderId, name)
                const f = Store.allFolders().find(x => x.id === folderId)
                if (f && f.parent !== parentFolder)
                    Store.moveFolder(folderId, parentFolder)
            }
        } else {
            const newUrl = Backend.inputToUrl(urlField.text.trim(), "")
            if (newUrl === "") {
                problem = "A bookmark needs an address."
                return
            }
            if (!Store.updateBookmark(url, newUrl, name, parentFolder)) {
                problem = "Another bookmark has this address already."
                return
            }
        }
        close()
    }

    parent: Overlay.overlay
    width: 360
    padding: 14
    modal: false
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    background: Rectangle {
        color: Theme.surface
        radius: 12
        border.color: Theme.border
    }

    component Field: Rectangle {
        property alias text: input.text
        property alias input: input
        property string label
        Layout.fillWidth: true
        implicitHeight: 34
        radius: 9
        color: input.activeFocus ? Theme.surface : Theme.alpha(Theme.text, 0.06)
        border.color: input.activeFocus ? Theme.accent : Theme.alpha(Theme.border, 0.8)
        TextInput {
            id: input
            anchors.fill: parent
            anchors.leftMargin: 11
            anchors.rightMargin: 11
            verticalAlignment: TextInput.AlignVCenter
            color: Theme.text
            selectionColor: Theme.alpha(Theme.accent, 0.4)
            font.pixelSize: Theme.px(13)
            clip: true
            Keys.onReturnPressed: editor.save()
            Keys.onEnterPressed: editor.save()
        }
    }
    component Label: Text {
        color: Theme.subtext
        font.pixelSize: Theme.px(11)
    }

    contentItem: ColumnLayout {
        spacing: 6

        Text {
            text: editor.heading
            color: Theme.text
            font.pixelSize: Theme.px(15)
            font.weight: Font.DemiBold
            Layout.bottomMargin: 4
        }
        Label { text: "Name" }
        Field { id: nameField }
        Label { text: "Address"; visible: editor.mode === "bookmark" }
        Field { id: urlField; visible: editor.mode === "bookmark" }
        Label { text: editor.mode === "folder" ? "Inside" : "Folder" }
        // The folder it's in; a click shows them all.
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 34
            radius: 9
            color: chooserArea.containsMouse ? Theme.alpha(Theme.text, 0.09) : Theme.alpha(Theme.text, 0.06)
            border.color: Theme.alpha(Theme.border, 0.8)
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 11
                anchors.rightMargin: 8
                spacing: 8
                Icon { name: "folder"; size: 14; color: Theme.subtext }
                Text {
                    Layout.fillWidth: true
                    text: {
                        Store.bookmarksVersion
                        return Store.folderName(editor.parentFolder)
                    }
                    elide: Text.ElideRight
                    color: Theme.text
                    font.pixelSize: Theme.px(13)
                }
                Icon { name: editor.choosing ? "up" : "down"; size: 14; color: Theme.subtext }
            }
            Pressable {
                name: "Folder"
                id: chooserArea
                anchors.fill: parent
                hoverEnabled: true
                onActivated: editor.choosing = !editor.choosing
            }
        }
        ListView {
            id: folderList
            visible: editor.choosing
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(count, 6) * 30
            clip: true
            model: editor.choices
            delegate: Rectangle {
                required property var modelData
                width: folderList.width
                height: 30
                radius: 7
                color: modelData.id === editor.parentFolder ? Theme.alpha(Theme.accent, 0.18)
                       : rowArea.containsMouse ? Theme.alpha(Theme.text, 0.06) : "transparent"
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    x: 10 + modelData.depth * 16
                    spacing: 8
                    Icon { name: "folder"; size: 13; color: Theme.subtext; anchors.verticalCenter: parent.verticalCenter }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.name
                        color: Theme.text
                        font.pixelSize: Theme.px(13)
                    }
                }
                Pressable {
                    name: modelData.name || "Bookmarks"
                    id: rowArea
                    anchors.fill: parent
                    hoverEnabled: true
                    onActivated: editor.parentFolder = modelData.id
                }
            }
        }
        // A new folder inside the one chosen, which becomes the choice.
        RowLayout {
            visible: editor.choosing
            Layout.fillWidth: true
            spacing: 6
            Field {
                id: newFolderField
                input.Keys.onReturnPressed: addFolderButton.clicked()
                input.Keys.onEnterPressed: addFolderButton.clicked()
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    x: 11
                    visible: newFolderField.text === "" && !newFolderField.input.activeFocus
                    text: "New folder in " + Store.folderName(editor.parentFolder)
                    color: Theme.subtext
                    font.pixelSize: Theme.px(12)
                }
            }
            Btn {
                id: addFolderButton
                text: "Add"
                enabled: newFolderField.text.trim() !== ""
                onClicked: {
                    editor.parentFolder = Store.addFolder(newFolderField.text.trim(), editor.parentFolder)
                    newFolderField.text = ""
                }
            }
        }
        Text {
            visible: editor.problem !== ""
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: editor.problem
            color: Theme.warning
            font.pixelSize: Theme.px(12)
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 6
            spacing: 8
            Btn {
                visible: editor.mode === "bookmark" && editor.fromStar
                danger: true
                text: "Remove"
                onClicked: {
                    Store.removeBookmark(editor.url)
                    editor.close()
                }
            }
            Item { Layout.fillWidth: true }
            Btn {
                visible: !editor.fromStar
                text: "Cancel"
                onClicked: editor.close()
            }
            Btn {
                primary: true
                text: editor.fromStar ? "Done" : editor.isNew ? "Add" : "Save"
                onClicked: editor.save()
            }
        }
    }
}
