// Import: bookmarks and history from the other browsers on this computer,
// or from a bookmarks file any browser can export (Importer, in C++).
import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts
import Hermod

Flickable {
    id: view

    property var browser
    property var sources: []
    property var unopened: []
    property bool withBookmarks: true
    property bool withHistory: true
    property string result: ""
    property bool failed: false

    component Heading: Text {
        Layout.fillWidth: true
        Layout.topMargin: 6
        color: Theme.subtext
        font.pixelSize: Theme.px(11)
        font.weight: Font.DemiBold
        font.capitalization: Font.AllUppercase
        font.letterSpacing: 1
    }
    component Note: Text {
        Layout.fillWidth: true
        Layout.leftMargin: 8
        wrapMode: Text.WordWrap
        color: Theme.subtext
        font.pixelSize: Theme.px(12)
    }
    component Option: RowLayout {
        id: option
        property string text
        property bool checked
        signal toggled()
        Layout.fillWidth: true
        Layout.leftMargin: 8
        spacing: 10
        Text {
            Layout.fillWidth: true
            text: option.text
            color: Theme.text
            font.pixelSize: Theme.px(13)
        }
        ToggleSwitch {
            name: option.text
            checked: option.checked
            onToggled: option.toggled()
        }
    }

    function what(source) {
        return source.bookmarks && source.history ? "Bookmarks and history"
             : source.bookmarks ? "Bookmarks" : "History"
    }
    function plural(n, one, many) { return n.toLocaleString(Qt.locale(), "f", 0) + " " + (n === 1 ? one : many) }
    function names(list) {
        return list.length < 2 ? list.join("") : list.slice(0, -1).join(", ") + " and " + list[list.length - 1]
    }

    // Looked for again when Hermod comes back to the front: someone who has
    // just opened a browser for the first time finds it listed.
    function refresh() {
        if (Importer.busy)
            return
        sources = Importer.sources()
        unopened = Importer.unopened()
    }
    readonly property bool windowActive: Window.active
    onWindowActiveChanged: if (windowActive) refresh()

    Component.onCompleted: {
        refresh()
        const wanted = Backend.importAtStartup()
        const source = wanted ? sources.find(s => s.browser === wanted) : null
        if (source)
            Importer.start(source.id, withBookmarks, withHistory)
    }

    clip: true
    contentHeight: column.implicitHeight
    boundsBehavior: Flickable.StopAtBounds

    Connections {
        target: Importer
        function onFinished(r) {
            view.failed = !!r.error && !r.bookmarks && !r.history
            if (view.failed) {
                view.result = "Nothing was imported from " + (r.name || "there") + ": " + r.error
                return
            }
            const parts = []
            if (r.bookmarks > 0)
                parts.push(view.plural(r.bookmarks, "new bookmark", "new bookmarks"))
            if (r.history > 0)
                parts.push(view.plural(r.history, "page", "pages") + " of history")
            view.result = (parts.length ? "Imported " + parts.join(" and ") + " from " + r.name + "."
                                        : "Nothing new to import from " + r.name + ": Hermod already has it.")
                          + (r.note ? " " + r.note : "")
            Store.bookmarksVersion++
            Store.historyVersion++
        }
    }

    ColumnLayout {
        id: column
        width: view.width
        spacing: 6

        Note {
            text: "Bring your bookmarks and history over from the other browsers on this computer. Nothing changes in the other browser. Bookmarks go in a folder named after it, in their own folders, and bookmarks Hermod already has aren't added twice."
        }

        Heading { text: "What to bring" }
        Option {
            text: "Bookmarks"
            checked: view.withBookmarks
            onToggled: view.withBookmarks = !view.withBookmarks
        }
        Option {
            text: "History"
            checked: view.withHistory
            onToggled: view.withHistory = !view.withHistory
        }

        Heading { text: "Browsers on this computer" }
        Repeater {
            model: view.sources
            delegate: RowLayout {
                id: row
                required property var modelData
                readonly property bool usable: (view.withBookmarks && modelData.bookmarks) || (view.withHistory && modelData.history)
                Layout.fillWidth: true
                Layout.leftMargin: 8
                spacing: 10
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    Text {
                        Layout.fillWidth: true
                        text: row.modelData.browser + (row.modelData.profile ? " — " + row.modelData.profile : "")
                        elide: Text.ElideRight
                        color: Theme.text
                        font.pixelSize: Theme.px(13)
                    }
                    Text {
                        text: view.what(row.modelData)
                        color: Theme.subtext
                        font.pixelSize: Theme.px(11)
                    }
                }
                Btn {
                    text: "Import"
                    enabled: row.usable && !Importer.busy
                    onClicked: {
                        view.result = ""
                        Importer.start(row.modelData.id, view.withBookmarks, view.withHistory)
                    }
                }
            }
        }
        Note {
            visible: view.unopened.length > 0
            text: view.names(view.unopened)
                  + (view.unopened.length === 1 ? " is installed but hasn't been opened yet, so there's nothing to bring over from it."
                                                : " are installed but haven't been opened yet, so there's nothing to bring over from them.")
                  + " A browser saves bookmarks and history only once it's been opened: open "
                  + (view.unopened.length === 1 ? "it" : "them") + ", then come back here."
        }
        Note {
            visible: view.sources.length === 0 && view.unopened.length === 0
            text: "No other browser's bookmarks or history were found. Hermod looks for Firefox, LibreWolf, Floorp, Waterfox, Zen, Chrome, Chromium, Brave, Vivaldi, Edge, Opera, Falkon, qutebrowser, GNOME Web and Konqueror, including Flatpak and Snap installs."
        }

        Heading { text: "From a file" }
        Note {
            text: "Every browser can export its bookmarks as an HTML file (GNOME Web too, whose bookmarks Hermod can't read directly)."
        }
        Btn {
            Layout.leftMargin: 8
            text: "Choose a bookmarks file…"
            enabled: !Importer.busy
            onClicked: fileDialog.open()
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            Layout.topMargin: 6
            visible: Importer.busy || view.result !== ""
            spacing: 8
            Icon {
                id: statusIcon
                name: Importer.busy ? "spinner" : view.failed ? "warning" : "check"
                size: 15
                color: Importer.busy ? Theme.accent : view.failed ? Theme.warning : Theme.success
                RotationAnimator on rotation {
                    from: 0
                    to: 360
                    duration: 800
                    loops: Animation.Infinite
                    running: Importer.busy
                    // Else the tick keeps the angle the spinner stopped at.
                    onStopped: statusIcon.rotation = 0
                }
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: Importer.busy ? "Importing…" : view.result
                color: view.failed ? Theme.warning : Theme.text
                font.pixelSize: Theme.px(12)
            }
        }
    }

    FileDialog {
        id: fileDialog
        title: "Import bookmarks from a file"
        nameFilters: ["Bookmarks files (*.html *.htm *.xbel *.xml)", "All files (*)"]
        onAccepted: {
            view.result = ""
            Importer.startFile(selectedFile.toString())
        }
    }
}
