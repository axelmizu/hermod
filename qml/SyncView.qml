// Sync (Sync, in C++): choosing a place, starting or joining with a code,
// what's kept the same, and the other computers with their open tabs.
import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts
import Hermod

Flickable {
    id: view

    property var browser
    readonly property var info: Sync.info
    readonly property var computers: info.computers || []

    // Setting it up: where, then starting ("new") or joining ("join").
    property string kind: "folder"
    property string folder: ""
    property string step: "where"
    property bool waiting: false
    property string problem: ""
    // The code is shown once after starting, and later when asked for.
    property bool codeShown: false
    property bool codeNew: false
    property bool copied: false
    property string stopping: ""     // "", "asking"
    property bool askPasswords: false
    property string openId: ""       // the computer whose row is open
    property string restoredText: ""
    property real clock: Date.now()

    readonly property var place: kind === "folder" ? { kind: "folder", address: folder, user: "", password: "" }
                                                   : { kind: "webdav", address: server.text, user: user.text, password: password.text }
    readonly property bool placeGiven: kind === "folder" ? folder !== "" : server.text.trim() !== ""

    function next() {
        if (waiting || !placeGiven)
            return
        waiting = true
        problem = ""
        Sync.look(place)
    }
    function start(code) {
        if (waiting)
            return
        waiting = true
        problem = ""
        Sync.start(place, code)
    }
    function ago(ms) {
        const minutes = Math.floor(Math.max(0, clock - ms) / 60000)
        if (minutes < 1)
            return "a moment ago"
        if (minutes < 60)
            return minutes === 1 ? "a minute ago" : minutes + " minutes ago"
        if (minutes < 24 * 60)
            return minutes < 120 ? "an hour ago" : Math.floor(minutes / 60) + " hours ago"
        return minutes < 48 * 60 ? "yesterday" : "on " + new Date(ms).toLocaleDateString(Qt.locale(), Locale.ShortFormat)
    }

    Connections {
        target: Sync
        function onLooked(result) {
            view.waiting = false
            view.problem = result.problem
            if (result.problem !== "")
                return
            view.step = result.found ? "join" : "new"
            if (result.found)
                code.input.forceActiveFocus()
        }
        function onBegun(problem) {
            view.waiting = false
            view.problem = problem
            if (problem !== "")
                return
            view.codeNew = view.step === "new"
            view.codeShown = view.codeNew
            view.step = "where"
            password.text = ""
            code.text = ""
        }
        function onRestored(count) {
            view.restoredText = count < 0 ? "That copy couldn't be read." : count === 0 ? "All of them are there already."
                              : count === 1 ? "1 bookmark is back." : count + " bookmarks are back."
        }
    }
    Timer {
        interval: 20000
        running: view.visible
        repeat: true
        onTriggered: view.clock = Date.now()
    }
    onInfoChanged: clock = Date.now()

    component Heading: Text {
        Layout.fillWidth: true
        Layout.topMargin: 10
        color: Theme.subtext
        font.pixelSize: Theme.px(11)
        font.weight: Font.DemiBold
        font.capitalization: Font.AllUppercase
        font.letterSpacing: 1
    }
    component Note: Text {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        textFormat: Text.PlainText
        color: Theme.subtext
        font.pixelSize: Theme.px(12)
    }
    component Trouble: Note { color: Theme.warning; visible: text !== "" }
    component Field: Rectangle {
        property alias input: fieldInput
        property alias text: fieldInput.text
        property string placeholder
        property var after: null     // where Tab goes
        signal accepted()
        Layout.fillWidth: true
        implicitHeight: 32
        radius: 8
        color: Theme.alpha(Theme.text, 0.05)
        border.color: fieldInput.activeFocus ? Theme.accent : Theme.alpha(Theme.border, 0.8)
        TextInput {
            id: fieldInput
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            verticalAlignment: TextInput.AlignVCenter
            clip: true
            selectByMouse: true
            color: Theme.text
            selectionColor: Theme.alpha(Theme.accent, 0.45)
            selectedTextColor: Theme.text
            font.pixelSize: Theme.px(13)
            onAccepted: parent.accepted()
            KeyNavigation.tab: parent.after ? parent.after.input : null
            Text {
                anchors.fill: parent
                verticalAlignment: Text.AlignVCenter
                visible: fieldInput.text === ""
                text: parent.parent.placeholder
                elide: Text.ElideRight
                color: Theme.subtext
                font.pixelSize: Theme.px(13)
            }
        }
    }
    component Choice: Rectangle {
        id: choice
        property string text
        property string about
        property bool selected: false
        signal picked()
        Layout.fillWidth: true
        implicitHeight: choiceWords.implicitHeight + 16
        radius: 8
        color: choiceArea.containsMouse ? Theme.alpha(Theme.text, 0.06) : "transparent"
        Rectangle {
            id: mark
            x: 8
            y: 9
            width: 16
            height: 16
            radius: 8
            color: "transparent"
            border.width: 2
            border.color: choice.selected ? Theme.accent : Theme.subtext
            Rectangle { anchors.centerIn: parent; width: 8; height: 8; radius: 4; color: Theme.accent; visible: choice.selected }
        }
        ColumnLayout {
            id: choiceWords
            anchors.left: mark.right
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.leftMargin: 10
            anchors.rightMargin: 8
            spacing: 2
            Text { Layout.fillWidth: true; text: choice.text; color: Theme.text; font.pixelSize: Theme.px(13) }
            Note { text: choice.about }
        }
        MouseArea { id: choiceArea; anchors.fill: parent; hoverEnabled: true; onClicked: choice.picked() }
    }
    component Toggle: Rectangle {
        id: toggle
        property string what
        property string text
        Layout.fillWidth: true
        implicitHeight: 34
        radius: 8
        color: toggleArea.containsMouse ? Theme.alpha(Theme.text, 0.06) : "transparent"
        Text {
            anchors.left: parent.left
            anchors.leftMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            text: toggle.text
            color: Theme.text
            font.pixelSize: Theme.px(13)
        }
        MouseArea { id: toggleArea; anchors.fill: parent; hoverEnabled: true; onClicked: Sync.want(toggle.what, !view.info[toggle.what]) }
        ToggleSwitch {
            anchors.right: parent.right
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            checked: view.info[toggle.what] === true
            onToggled: Sync.want(toggle.what, !view.info[toggle.what])
        }
    }

    clip: true
    contentHeight: column.implicitHeight + 8
    boundsBehavior: Flickable.StopAtBounds

    ColumnLayout {
        id: column
        width: view.width
        spacing: 8

        // ---- off: setting it up

        Note {
            visible: !Sync.on && view.step === "where"
            text: "The same bookmarks, reading list, history and open tabs on every computer you use Hermod on. Hermod has no server of its own: it keeps them in a place you choose, and encrypts them first, so nobody can read them there."
        }
        Trouble { visible: !Sync.on && text !== ""; text: view.info.left || "" }

        Heading { visible: whereStep.visible; text: "Where to keep it" }
        ColumnLayout {
            id: whereStep
            visible: !Sync.on && view.step === "where"
            Layout.fillWidth: true
            spacing: 6
            Choice {
                text: "A folder"
                about: "One that another program keeps the same on your computers, like Syncthing, Nextcloud or Dropbox, or a network drive."
                selected: view.kind === "folder"
                onPicked: { view.kind = "folder"; view.problem = "" }
            }
            RowLayout {
                visible: view.kind === "folder"
                Layout.fillWidth: true
                Layout.leftMargin: 34
                spacing: 8
                Text {
                    visible: view.folder !== ""
                    Layout.fillWidth: true
                    elide: Text.ElideMiddle
                    textFormat: Text.PlainText
                    text: view.folder
                    color: Theme.text
                    font.pixelSize: Theme.px(12)
                }
                Btn { text: view.folder === "" ? "Choose a folder…" : "Change…"; onClicked: folderDialog.open() }
            }
            Choice {
                text: "A WebDAV server"
                about: "Nextcloud, ownCloud, many NAS boxes, or a server of your own."
                selected: view.kind === "webdav"
                onPicked: { view.kind = "webdav"; view.problem = ""; server.input.forceActiveFocus() }
            }
            ColumnLayout {
                visible: view.kind === "webdav"
                Layout.fillWidth: true
                Layout.leftMargin: 34
                spacing: 6
                Field { id: server; after: user; placeholder: "https://cloud.example.com"; onAccepted: view.next() }
                Field { id: user; after: password; placeholder: "Username"; onAccepted: view.next() }
                Field { id: password; after: server; placeholder: "Password"; input.echoMode: TextInput.Password; onAccepted: view.next() }
                Note { text: "If your server offers app passwords, make one for Hermod. It's kept in your desktop's keyring." }
            }
            Trouble { text: view.problem }
            Btn {
                Layout.topMargin: 4
                primary: true
                enabled: view.placeGiven && !view.waiting
                text: view.waiting ? "Looking…" : "Continue"
                onClicked: view.next()
            }
        }

        ColumnLayout {
            visible: !Sync.on && view.step === "new"
            Layout.fillWidth: true
            spacing: 10
            Note {
                color: Theme.text
                font.pixelSize: Theme.px(13)
                text: "There's no sync in that place yet. Start one with what's on this computer?"
            }
            Note { text: "You get a code. Your other computers join with it, and without it nobody can read what's there. Nothing is deleted here or there when a computer joins." }
            Trouble { text: view.problem }
            RowLayout {
                Btn { text: "Back"; enabled: !view.waiting; onClicked: { view.step = "where"; view.problem = "" } }
                Btn { text: view.waiting ? "Starting…" : "Start syncing"; primary: true; enabled: !view.waiting; onClicked: view.start("") }
            }
        }

        ColumnLayout {
            visible: !Sync.on && view.step === "join"
            Layout.fillWidth: true
            spacing: 10
            Note {
                color: Theme.text
                font.pixelSize: Theme.px(13)
                text: "There's a sync in that place. Type its code to join it."
            }
            Note { text: "You find the code on a computer that's in it: Settings, Sync, Show the code." }
            Field { id: code; placeholder: "ABCD-EFGH-…"; input.font.family: "monospace"; onAccepted: if (Sync.codeFits(text)) view.start(text) }
            Note { text: "What's on this computer is kept, and added to what's there. A copy of your bookmarks is made first." }
            Trouble { text: view.problem !== "" ? view.problem : code.text.replace(/[^0-9a-z]/gi, "").length >= 32 && !Sync.codeFits(code.text) ? "There's a typing mistake in the code." : "" }
            RowLayout {
                Btn { text: "Back"; enabled: !view.waiting; onClicked: { view.step = "where"; view.problem = "" } }
                Btn { text: view.waiting ? "Joining…" : "Join"; primary: true; enabled: !view.waiting && Sync.codeFits(code.text); onClicked: view.start(code.text) }
            }
        }

        // ---- on

        Rectangle {
            visible: Sync.on && view.codeShown
            Layout.fillWidth: true
            implicitHeight: codeColumn.implicitHeight + 24
            radius: 10
            color: Theme.alpha(Theme.accent, 0.12)
            border.color: Theme.alpha(Theme.accent, 0.5)
            ColumnLayout {
                id: codeColumn
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 12
                spacing: 8
                Text { text: "Your code"; color: Theme.text; font.pixelSize: Theme.px(13); font.weight: Font.DemiBold }
                TextEdit {
                    Layout.fillWidth: true
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.WrapAnywhere
                    text: (view.info.code || "").replace(/^(.{19})-/, "$1\n")
                    color: Theme.text
                    selectionColor: Theme.alpha(Theme.accent, 0.45)
                    selectedTextColor: Theme.text
                    font.family: "monospace"
                    font.pixelSize: Theme.px(15)
                }
                Note { text: "On another computer, choose the same place in Hermod's settings and type this code. Keep it safe: whoever has it and can reach the place can read your bookmarks and history" + (view.info.passwords ? ", and your passwords" : "") + ", and nobody can get it back for you if every computer in the sync is lost." }
                RowLayout {
                    Btn { text: view.copied ? "Copied" : "Copy"; onClicked: { Backend.copyText(view.info.code, true); view.copied = true } }
                    Btn { text: view.codeNew ? "I've written it down" : "Hide"; primary: view.codeNew; onClicked: { view.codeShown = false; view.codeNew = false; view.copied = false } }
                }
            }
        }

        RowLayout {
            visible: Sync.on
            Layout.fillWidth: true
            spacing: 10
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    Layout.fillWidth: true
                    text: view.info.state === "busy" ? "Syncing…" : view.info.state === "problem" ? "Not up to date" : view.info.last ? "Up to date" : "Starting…"
                    color: Theme.text
                    font.pixelSize: Theme.px(14)
                    font.weight: Font.Medium
                }
                Note { visible: !!view.info.last; text: "Last synced " + view.ago(view.info.last) }
            }
            Btn { text: "Sync now"; enabled: view.info.state !== "busy"; onClicked: Sync.syncNow() }
        }
        Trouble { visible: Sync.on && text !== ""; text: view.info.problem || "" }
        Trouble { visible: Sync.on && view.info.newer === true; text: "Another computer has a newer Hermod, and this one can't read what it writes. Update Hermod here." }

        Heading { visible: Sync.on; text: "Computers" }
        Repeater {
            model: Sync.on ? view.computers : []
            delegate: Rectangle {
                id: row
                required property var modelData
                readonly property bool opened: view.openId === modelData.id
                property bool removing: false
                onOpenedChanged: removing = false
                Layout.fillWidth: true
                implicitHeight: rowColumn.implicitHeight + 14
                radius: 8
                color: opened || rowArea.containsMouse ? Theme.alpha(Theme.text, 0.06) : "transparent"
                MouseArea {
                    id: rowArea
                    width: parent.width
                    height: rowHead.height + 14
                    hoverEnabled: true
                    onClicked: view.openId = row.opened ? "" : row.modelData.id
                }
                ColumnLayout {
                    id: rowColumn
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 7
                    spacing: 6
                    RowLayout {
                        id: rowHead
                        Layout.fillWidth: true
                        spacing: 10
                        Icon { name: "computer"; size: 18; color: row.modelData.me ? Theme.accent : Theme.subtext }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                text: row.modelData.name
                                color: Theme.text
                                font.pixelSize: Theme.px(13)
                            }
                            Text {
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                                text: row.modelData.me ? "This computer"
                                    : "Synced " + view.ago(row.modelData.seen) + (row.modelData.tabs.length > 0 ? " · " + (row.modelData.tabs.length === 1 ? "1 open tab" : row.modelData.tabs.length + " open tabs") : "")
                                color: Theme.subtext
                                font.pixelSize: Theme.px(11)
                            }
                        }
                        Icon { name: row.opened ? "up" : "down"; size: 14; color: Theme.subtext }
                    }
                    // Its open tabs, each opens here.
                    Repeater {
                        model: row.opened ? row.modelData.tabs : []
                        delegate: Rectangle {
                            id: tabRow
                            required property var modelData
                            Layout.fillWidth: true
                            implicitHeight: 28
                            radius: 6
                            color: tabArea.containsMouse ? Theme.alpha(Theme.text, 0.08) : "transparent"
                            Text {
                                anchors.fill: parent
                                anchors.leftMargin: 28
                                anchors.rightMargin: 8
                                verticalAlignment: Text.AlignVCenter
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                text: tabRow.modelData.title || tabRow.modelData.url
                                color: Theme.text
                                font.pixelSize: Theme.px(12)
                            }
                            MouseArea {
                                id: tabArea
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: view.browser.openInNewTab(tabRow.modelData.url)
                            }
                            Tip { shown: tabArea.containsMouse; text: tabRow.modelData.url }
                        }
                    }
                    RowLayout {
                        visible: row.opened && row.modelData.me
                        Layout.fillWidth: true
                        Field { id: nameField; text: row.modelData.name; input.maximumLength: 60; onAccepted: Sync.rename(text) }
                        Btn { text: "Rename"; enabled: nameField.text.trim() !== "" && nameField.text.trim() !== row.modelData.name; onClicked: Sync.rename(nameField.text) }
                    }
                    Note {
                        visible: row.removing
                        color: Theme.warning
                        text: "It stops syncing, and keeps the bookmarks and history" + (view.info.passwords ? " (and passwords)" : "") + " it has. It could join again with the code: if it was lost or stolen, change the password of the place too, or start a new sync with a new code." + (view.info.passwords ? " And change your passwords on their sites, since they're on that computer." : "")
                    }
                    Btn {
                        visible: row.opened && !row.modelData.me
                        text: row.removing ? "Really take it out?" : "Take it out of the sync"
                        danger: row.removing
                        onClicked: {
                            if (row.removing)
                                Sync.removeComputer(row.modelData.id)
                            else
                                row.removing = true
                        }
                    }
                }
            }
        }
        Note { visible: Sync.on && view.computers.length === 1 && view.info.state === "ok" && !view.codeNew; text: "No other computer has joined yet." }

        Heading { visible: Sync.on; text: "What to sync" }
        Toggle { visible: Sync.on; what: "bookmarks"; text: "Bookmarks and reading list" }
        Toggle { visible: Sync.on; what: "history"; text: "History of the last 90 days" }
        Toggle { visible: Sync.on; what: "tabs"; text: "Open tabs" }
        Rectangle {
            visible: Sync.on
            Layout.fillWidth: true
            implicitHeight: 34
            radius: 8
            color: passwordsArea.containsMouse ? Theme.alpha(Theme.text, 0.06) : "transparent"
            // Switching it on says first what it means.
            function pick() {
                if (view.info.passwords)
                    Sync.want("passwords", false)
                else
                    view.askPasswords = !view.askPasswords
            }
            Text {
                anchors.left: parent.left
                anchors.leftMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                text: "Saved passwords"
                color: Theme.text
                font.pixelSize: Theme.px(13)
            }
            MouseArea { id: passwordsArea; anchors.fill: parent; hoverEnabled: true; onClicked: parent.pick() }
            ToggleSwitch {
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                checked: view.info.passwords === true
                onToggled: parent.pick()
            }
        }
        Rectangle {
            id: askCard
            visible: Sync.on && view.askPasswords && !view.info.passwords
            // Its buttons shouldn't stay below the edge.
            function reveal() {
                if (visible)
                    view.contentY = Math.max(view.contentY, Math.min(y + height + 8, view.contentHeight) - view.height)
            }
            onVisibleChanged: Qt.callLater(reveal)
            onHeightChanged: Qt.callLater(reveal)
            Layout.fillWidth: true
            implicitHeight: askColumn.implicitHeight + 24
            radius: 10
            color: Theme.alpha(Theme.accent, 0.12)
            border.color: Theme.alpha(Theme.accent, 0.5)
            ColumnLayout {
                id: askColumn
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 12
                spacing: 8
                Text { text: "Sync your passwords too?"; color: Theme.text; font.pixelSize: Theme.px(13); font.weight: Font.DemiBold }
                Note { color: Theme.text; text: "They're encrypted with the sync's code before they leave this computer, and each computer keeps them with a key in its own keyring." }
                Note { color: Theme.text; text: "Whoever has the code and can reach the place can read them. Switch this on only if your code is somewhere safe." }
                Note { text: "Switch it on on each computer that should have them. If two computers have another password for the same login, the one changed last is kept." }
                RowLayout {
                    Btn { text: "Sync passwords"; primary: true; onClicked: { view.askPasswords = false; Sync.want("passwords", true) } }
                    Btn { text: "Not now"; onClicked: view.askPasswords = false }
                }
            }
        }
        Note { visible: Sync.on && view.info.passwords === true; text: "What your other computers replace or delete stays in Passwords for 30 days, so you can bring it back." }
        Note { visible: Sync.on; text: "Settings and private windows are never synced. What you delete here is deleted on your other computers too." }

        Heading { visible: Sync.on; text: "The place" }
        Note { visible: Sync.on; wrapMode: Text.WrapAnywhere; text: view.info.address || "" }
        RowLayout {
            visible: Sync.on && view.stopping === ""
            Btn { text: "Show the code"; enabled: !!view.info.code && !view.codeShown; onClicked: { view.codeShown = true; view.contentY = 0 } }
            Btn { text: "Stop syncing…"; onClicked: view.stopping = "asking" }
        }
        ColumnLayout {
            visible: Sync.on && view.stopping !== ""
            Layout.fillWidth: true
            spacing: 8
            Note { color: Theme.text; text: "Your bookmarks, history" + (view.info.passwords ? ", passwords" : "") + " and reading list stay on this computer, and on the others." }
            Btn { Layout.fillWidth: true; text: "Stop on this computer"; onClicked: { view.stopping = ""; view.codeShown = false; Sync.stop(false) } }
            Btn { Layout.fillWidth: true; danger: true; text: "End it for all, and delete what's in the place"; onClicked: { view.stopping = ""; view.codeShown = false; Sync.stop(true) } }
            Btn { Layout.fillWidth: true; text: "Go on syncing"; onClicked: view.stopping = "" }
        }

        // ---- copies

        Heading { visible: copies.count > 0; text: "Copies of your bookmarks" }
        Note { visible: copies.count > 0; text: "Made before joining, and before another computer's changes took away 10 or more. Bringing one back only adds what's missing." }
        Repeater {
            id: copies
            model: view.info.backups || []
            delegate: RowLayout {
                id: copy
                required property var modelData
                Layout.fillWidth: true
                Layout.leftMargin: 8
                Text {
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    text: new Date(copy.modelData.time).toLocaleString(Qt.locale(), Locale.ShortFormat) + " · " + (copy.modelData.count === 1 ? "1 bookmark" : copy.modelData.count + " bookmarks")
                    color: Theme.text
                    font.pixelSize: Theme.px(12)
                }
                Btn { text: "Bring back"; onClicked: { view.restoredText = ""; Sync.restore(copy.modelData.file) } }
            }
        }
        Note { visible: view.restoredText !== ""; color: Theme.success; text: view.restoredText }
    }

    FolderDialog {
        id: folderDialog
        title: "Where to keep the sync"
        onAccepted: {
            view.folder = Backend.localPath(selectedFolder.toString())
            view.problem = ""
        }
    }
}
