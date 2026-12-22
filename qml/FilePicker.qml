// A file to open or save, several files, or a folder: the desktop's own file
// chooser (FileChooser, through xdg-desktop-portal), or Qt's dialog where
// there is none. Used like FileDialog: set it up, open(), then accepted with
// selectedFile (selectedFiles for openMany) or rejected.
import QtQuick
import QtQuick.Dialogs
import Hermod

Item {
    id: picker

    property string title
    property string mode: "open"        // open, openMany, save or folder
    property var nameFilters: []         // Qt's way: "Password files (*.csv)"
    property string defaultSuffix: ""    // save: added when the name has none
    property string currentName: ""      // save: the name to start from
    property url currentFolder           // where to start
    property url selectedFile
    property var selectedFiles: []
    readonly property url selectedFolder: selectedFile

    signal accepted()
    signal rejected()

    visible: false
    property int request: 0

    function open() {
        if (FileChooser.usable()) {
            request = FileChooser.ask(Window.window, {
                mode: mode, title: title, filters: nameFilters, name: currentName,
                folder: currentFolder.toString()
            })
            return
        }
        showQtDialog()
    }
    function showQtDialog() {
        request = 0
        if (Backend.debugConsole())
            console.log("[files] Qt's dialog:", mode, title)
        if (mode === "folder") {
            folderDialog.currentFolder = currentFolder
            folderDialog.open()
            return
        }
        fileDialog.fileMode = mode === "save" ? FileDialog.SaveFile : mode === "openMany" ? FileDialog.OpenFiles : FileDialog.OpenFile
        fileDialog.currentFolder = currentFolder
        if (mode === "save" && currentName !== "" && currentFolder.toString() !== "")
            fileDialog.selectedFile = currentFolder.toString().replace(/\/?$/, "/") + encodeURIComponent(currentName)
        fileDialog.open()
    }
    // A saved file's name gets the suffix the picker didn't add.
    function withSuffix(u) {
        const s = u.toString()
        if (mode !== "save" || defaultSuffix === "" || /\.[^\/.]+$/.test(s.substring(s.lastIndexOf("/") + 1)))
            return s
        return s + "." + defaultSuffix
    }
    function finish(urls) {
        const list = urls.map(u => withSuffix(u))
        if (list.length === 0) {
            rejected()
            return
        }
        selectedFiles = list
        selectedFile = list[0]
        accepted()
    }

    Connections {
        target: FileChooser
        function onChosen(r, urls) {
            if (r === picker.request && r !== 0) {
                picker.request = 0
                picker.finish(urls)
            }
        }
        function onCancelled(r) {
            if (r === picker.request && r !== 0) {
                picker.request = 0
                picker.rejected()
            }
        }
        function onUnavailable(r) {
            if (r === picker.request && r !== 0)
                picker.showQtDialog()
        }
    }

    FileDialog {
        id: fileDialog
        title: picker.title
        nameFilters: picker.nameFilters
        defaultSuffix: picker.defaultSuffix
        onAccepted: picker.finish(fileMode === FileDialog.OpenFiles ? selectedFiles : [selectedFile])
        onRejected: picker.rejected()
    }
    FolderDialog {
        id: folderDialog
        title: picker.title
        onAccepted: picker.finish([selectedFolder])
        onRejected: picker.rejected()
    }
}
