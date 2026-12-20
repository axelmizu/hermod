// Saved passwords (Passwords, in C++): look one up, copy, change or delete
// it; bring them over from another browser or a file; save them to a file.
import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts
import Hermod

ColumnLayout {
    id: view

    property var browser
    property string page: "list"       // "list", "import" or "export"
    property int openId: 0             // the row that's open
    readonly property var rows: {
        Passwords.version
        const words = search.text.toLowerCase().split(/\s+/).filter(w => w !== "")
        return Passwords.all().filter(l => words.every(w => (l.site + " " + l.username).toLowerCase().indexOf(w) >= 0))
    }
    // Made up by Hermod and filled in, but never seen being sent.
    readonly property var suggested: {
        Passwords.version
        const words = search.text.toLowerCase().split(/\s+/).filter(w => w !== "")
        return Passwords.suggestions().filter(l => words.every(w => (l.site + " " + l.username).toLowerCase().indexOf(w) >= 0))
    }

    // Import
    property var sources: []
    property string lockedSource: ""   // the Firefox asking for its Primary Password
    property string result: ""
    property bool failed: false

    spacing: 10

    function openPage(name) {
        page = name
        result = ""
        lockedSource = ""
        if (name === "import")
            sources = Passwords.importSources()
    }
    function plural(n, one, many) { return n.toLocaleString(Qt.locale(), "f", 0) + " " + (n === 1 ? one : many) }

    Connections {
        target: Passwords
        function onImportFinished(r) {
            view.lockedSource = r.needsPassword ? r.source : ""
            view.failed = !!r.error
            if (r.error) {
                view.result = r.error
                return
            }
            const parts = []
            if (r.same > 0)
                parts.push(view.plural(r.same, "was", "were") + " saved here already")
            if (r.kept > 0)
                parts.push(view.plural(r.kept, "has", "have") + " another password here, which was kept")
            view.result = (r.added > 0 ? "Imported " + view.plural(r.added, "password", "passwords") : "Nothing new to import")
                          + " from " + r.name + "." + (parts.length ? " " + parts.join("; ") + "." : "") + (r.note ? " " + r.note : "")
        }
    }

    component Note: Text {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: Theme.subtext
        font.pixelSize: Theme.px(12)
    }
    component Field: Rectangle {
        property alias input: fieldInput
        property alias text: fieldInput.text
        property string placeholder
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
            Text {
                anchors.fill: parent
                verticalAlignment: Text.AlignVCenter
                visible: fieldInput.text === ""
                text: parent.parent.placeholder
                color: Theme.subtext
                font: fieldInput.font
            }
        }
    }

    // ---- the list

    SearchField {
        id: search
        visible: view.page === "list"
        Layout.fillWidth: true
        placeholder: "Search passwords"
    }
    RowLayout {
        visible: view.page === "list"
        Layout.fillWidth: true
        spacing: 8
        Note {
            text: view.plural(Passwords.count, "password", "passwords") + ", kept encrypted on this computer"
        }
        Btn { text: "Import"; onClicked: view.openPage("import") }
        Btn { text: "Export"; enabled: Passwords.count > 0; onClicked: view.openPage("export") }
    }
    Note {
        visible: Passwords.problem !== ""
        text: Passwords.problem
        color: Theme.warning
    }

    ListView {
        id: list
        visible: view.page === "list"
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        spacing: 2
        boundsBehavior: Flickable.StopAtBounds
        model: view.rows

        delegate: Rectangle {
            id: row
            required property var modelData
            readonly property bool opened: view.openId === modelData.id
            property bool revealed: false
            property string saved: ""   // the password, once it's been shown
            property bool deleting: false
            width: list.width
            height: rowColumn.implicitHeight + 14
            radius: 8
            color: opened || rowArea.containsMouse ? Theme.alpha(Theme.text, 0.06) : "transparent"

            onOpenedChanged: {
                revealed = false
                deleting = false
                saved = ""
                passwordField.text = ""
                nameField.text = modelData.username
            }

            MouseArea {
                id: rowArea
                width: parent.width
                height: 46
                hoverEnabled: true
                onClicked: view.openId = row.opened ? 0 : row.modelData.id
            }
            ColumnLayout {
                id: rowColumn
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 7
                spacing: 8
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    Icon { name: "key"; size: 15; color: Theme.accent }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: row.modelData.site + (row.modelData.origin.startsWith("http:") ? " (not secure)" : "")
                            elide: Text.ElideRight
                            color: Theme.text
                            font.pixelSize: Theme.px(13)
                        }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: row.modelData.username || "No username"
                            elide: Text.ElideRight
                            color: Theme.subtext
                            font.pixelSize: Theme.px(11)
                        }
                    }
                    Icon { name: row.opened ? "up" : "down"; size: 13; color: Theme.subtext }
                }
                RowLayout {
                    visible: row.opened
                    Layout.fillWidth: true
                    spacing: 6
                    Field {
                        id: nameField
                        text: row.modelData.username
                        placeholder: "Username"
                    }
                    IconButton {
                        implicitWidth: 30
                        implicitHeight: 30
                        icon: "copy"
                        iconSize: 14
                        tip: "Copy the username"
                        onClicked: {
                            Backend.copyText(row.modelData.username, false)
                            view.browser.showNotice("Username copied", "", null, true)
                        }
                    }
                }
                RowLayout {
                    visible: row.opened
                    Layout.fillWidth: true
                    spacing: 6
                    Field {
                        id: passwordField
                        placeholder: "••••••••"
                        input.echoMode: row.revealed ? TextInput.Normal : TextInput.Password
                    }
                    IconButton {
                        implicitWidth: 30
                        implicitHeight: 30
                        icon: row.revealed ? "eye-off" : "eye"
                        iconSize: 15
                        tip: row.revealed ? "Hide the password" : "Show the password"
                        onClicked: {
                            if (!row.revealed && passwordField.text === "") {
                                row.saved = Passwords.password(row.modelData.id)
                                passwordField.text = row.saved
                            }
                            row.revealed = !row.revealed
                        }
                    }
                    IconButton {
                        implicitWidth: 30
                        implicitHeight: 30
                        icon: "copy"
                        iconSize: 14
                        tip: "Copy the password"
                        onClicked: {
                            const password = Passwords.password(row.modelData.id)
                            if (password === "")
                                return
                            Backend.copyText(password, true)
                            view.browser.showNotice("Password copied. It leaves the clipboard in a minute.", "", null, true)
                        }
                    }
                }
                RowLayout {
                    visible: row.opened
                    Layout.fillWidth: true
                    spacing: 8
                    Btn {
                        text: "Open site"
                        onClicked: view.browser.openInNewTab(row.modelData.origin, false)
                    }
                    Btn {
                        text: row.deleting ? "Really delete?" : "Delete"
                        danger: row.deleting
                        onClicked: {
                            if (row.deleting)
                                Passwords.remove(row.modelData.id)
                            else
                                row.deleting = true
                        }
                    }
                    Item { Layout.fillWidth: true }
                    Btn {
                        text: "Save changes"
                        primary: true
                        // An untouched password field is empty: it stays as it is.
                        enabled: nameField.text !== row.modelData.username
                                 || (passwordField.text !== "" && passwordField.text !== row.saved)
                        onClicked: {
                            const ok = Passwords.edit(row.modelData.id, nameField.text.trim(), passwordField.text)
                            view.browser.showNotice(ok ? "Saved" : Passwords.problem || "Another login for this site has that username", "", null, true)
                            if (ok)
                                view.openId = 0
                        }
                    }
                }
            }
        }

        header: ColumnLayout {
            width: list.width
            visible: view.suggested.length > 0
            height: visible ? implicitHeight + 14 : 0
            spacing: 8
            Note {
                text: "Suggested by Hermod and filled in, but it didn't see them being sent. Save the ones you use."
            }
            Repeater {
                model: view.suggested
                delegate: Rectangle {
                    id: made
                    required property var modelData
                    property string shown: ""
                    property bool removing: false
                    Layout.fillWidth: true
                    implicitHeight: madeColumn.implicitHeight + 16
                    radius: 8
                    color: Theme.alpha(Theme.text, 0.05)
                    ColumnLayout {
                        id: madeColumn
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 8
                        spacing: 6
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 1
                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    text: made.modelData.site + (made.modelData.origin.startsWith("http:") ? " (not secure)" : "")
                                    elide: Text.ElideRight
                                    color: Theme.text
                                    font.pixelSize: Theme.px(13)
                                }
                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    text: (made.modelData.username || "No username") + " · " + new Date(made.modelData.created).toLocaleDateString(Qt.locale(), Locale.ShortFormat)
                                    elide: Text.ElideRight
                                    color: Theme.subtext
                                    font.pixelSize: Theme.px(11)
                                }
                            }
                            IconButton {
                                implicitWidth: 30
                                implicitHeight: 30
                                icon: made.shown !== "" ? "eye-off" : "eye"
                                iconSize: 15
                                tip: made.shown !== "" ? "Hide the password" : "Show the password"
                                onClicked: made.shown = made.shown !== "" ? "" : Passwords.suggestion(made.modelData.id)
                            }
                            IconButton {
                                implicitWidth: 30
                                implicitHeight: 30
                                icon: "copy"
                                iconSize: 14
                                tip: "Copy the password"
                                onClicked: {
                                    const password = Passwords.suggestion(made.modelData.id)
                                    if (password === "")
                                        return
                                    Backend.copyText(password, true)
                                    view.browser.showNotice("Password copied. It leaves the clipboard in a minute.", "", null, true)
                                }
                            }
                        }
                        Text {
                            visible: made.shown !== ""
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: made.shown
                            wrapMode: Text.WrapAnywhere
                            color: Theme.text
                            font.family: "monospace"
                            font.pixelSize: Theme.px(13)
                        }
                        Note {
                            visible: made.modelData.replaces
                            text: "Another password is saved for this name. Saving this one replaces it."
                        }
                        Flow {
                            Layout.fillWidth: true
                            spacing: 8
                            Btn {
                                text: made.modelData.replaces ? "Replace" : "Save"
                                primary: true
                                onClicked: view.browser.showNotice(Passwords.saveSuggestion(made.modelData.id) > 0 ? "Password saved" : "The password wasn't saved. " + Passwords.problem, "", null, true)
                            }
                            Btn {
                                text: made.removing ? "Really remove?" : "Remove"
                                danger: made.removing
                                onClicked: {
                                    if (made.removing)
                                        Passwords.dropSuggestion(made.modelData.id)
                                    else
                                        made.removing = true
                                }
                            }
                        }
                    }
                }
            }
        }

        // Sites whose passwords are never saved.
        footer: ColumnLayout {
            readonly property var sites: {
                Passwords.version
                return Passwords.neverSites()
            }
            width: list.width
            visible: sites.length > 0
            height: visible ? implicitHeight : 0
            spacing: 4
            Note {
                Layout.topMargin: 14
                text: "Never saved for:"
            }
            Repeater {
                model: parent.sites
                delegate: RowLayout {
                    required property string modelData
                    Layout.fillWidth: true
                    Text {
                        Layout.fillWidth: true
                        Layout.leftMargin: 8
                        textFormat: Text.PlainText
                        text: Backend.host(modelData)
                        elide: Text.ElideRight
                        color: Theme.text
                        font.pixelSize: Theme.px(12)
                    }
                    IconButton {
                        implicitWidth: 26
                        implicitHeight: 26
                        icon: "close"
                        iconSize: 11
                        tip: "Ask again on this site"
                        onClicked: Passwords.allowAgain(modelData)
                    }
                }
            }
        }

        Text {
            anchors.centerIn: parent
            width: list.width - 40
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            visible: list.count === 0 && view.suggested.length === 0
            text: search.text.trim() !== "" ? "Nothing found."
                  : "When you log in somewhere, Hermod offers to save the password. You can also import them from another browser."
            color: Theme.subtext
            font.pixelSize: Theme.px(13)
        }
    }

    // ---- import and export

    RowLayout {
        visible: view.page !== "list"
        Layout.fillWidth: true
        spacing: 4
        IconButton {
            implicitWidth: 28
            implicitHeight: 28
            icon: "back"
            iconSize: 14
            tip: "Back"
            onClicked: view.openPage("list")
        }
        Text {
            text: view.page === "import" ? "Import passwords" : "Export passwords"
            color: Theme.text
            font.pixelSize: Theme.px(14)
            font.weight: Font.DemiBold
        }
    }
    ColumnLayout {
        visible: view.page === "import"
        Layout.fillWidth: true
        spacing: 8
        Note {
            text: "Passwords are read from the other browser and kept here too; nothing changes there. A password you've already saved in Hermod is kept. The desktop may ask for your keyring's password."
        }
        Repeater {
            model: view.sources
            delegate: ColumnLayout {
                id: source
                required property var modelData
                readonly property bool locked: view.lockedSource === modelData.id
                Layout.fillWidth: true
                spacing: 6
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    Text {
                        Layout.fillWidth: true
                        Layout.leftMargin: 8
                        text: source.modelData.browser + (source.modelData.profile ? " — " + source.modelData.profile : "")
                        elide: Text.ElideRight
                        color: Theme.text
                        font.pixelSize: Theme.px(13)
                    }
                    Btn {
                        visible: !source.locked
                        text: "Import"
                        enabled: !Passwords.busy
                        onClicked: {
                            view.result = ""
                            Passwords.startImport(source.modelData.id, "")
                        }
                    }
                }
                RowLayout {
                    visible: source.locked
                    Layout.fillWidth: true
                    Layout.leftMargin: 8
                    spacing: 8
                    Field {
                        id: primary
                        placeholder: "Firefox's Primary Password"
                        input.echoMode: TextInput.Password
                        input.onAccepted: unlock.clicked()
                    }
                    Btn {
                        id: unlock
                        text: "Unlock"
                        primary: true
                        enabled: !Passwords.busy
                        onClicked: {
                            const typed = primary.text
                            primary.text = ""
                            Passwords.startImport(source.modelData.id, typed)
                        }
                    }
                }
            }
        }
        Note {
            visible: view.sources.length === 0
            text: "No other browser with saved passwords was found on this computer."
        }
        Note {
            Layout.topMargin: 6
            text: "Other browsers and password managers (Bitwarden, KeePassXC, 1Password…) can export their passwords as a CSV file. Delete that file afterwards: anyone can read it."
        }
        Btn {
            text: "Choose a password file…"
            enabled: !Passwords.busy
            onClicked: openDialog.open()
        }
    }
    ColumnLayout {
        visible: view.page === "export"
        Layout.fillWidth: true
        spacing: 8
        Note {
            text: "The file holds all your passwords as plain text: anyone who opens it can read them. Delete it as soon as you've used it. Other browsers and password managers can import it."
            color: Theme.warning
        }
        Btn {
            text: "Choose where to save it…"
            onClicked: saveDialog.open()
        }
    }
    RowLayout {
        visible: view.page !== "list" && (Passwords.busy || view.result !== "")
        Layout.fillWidth: true
        spacing: 8
        Icon {
            id: statusIcon
            name: Passwords.busy ? "spinner" : view.failed ? "warning" : "check"
            size: 15
            color: Passwords.busy ? Theme.accent : view.failed ? Theme.warning : Theme.success
            RotationAnimator on rotation {
                from: 0
                to: 360
                duration: 800
                loops: Animation.Infinite
                running: Passwords.busy
                // Else the tick keeps the angle the spinner stopped at.
                onStopped: statusIcon.rotation = 0
            }
        }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
            text: Passwords.busy ? "Importing…" : view.result
            color: view.failed ? Theme.warning : Theme.text
            font.pixelSize: Theme.px(12)
        }
    }
    Item {
        visible: view.page !== "list"
        Layout.fillHeight: true
    }

    FileDialog {
        id: openDialog
        title: "Import passwords from a file"
        nameFilters: ["Password files (*.csv)", "All files (*)"]
        onAccepted: {
            view.result = ""
            Passwords.startImportFile(selectedFile.toString())
        }
    }
    FileDialog {
        id: saveDialog
        title: "Export passwords"
        fileMode: FileDialog.SaveFile
        defaultSuffix: "csv"
        nameFilters: ["Password files (*.csv)"]
        onAccepted: {
            const r = Passwords.exportFile(selectedFile.toString())
            view.failed = !!r.error
            view.result = r.error || "Saved " + view.plural(r.count, "password", "passwords") + "." + (r.note ? " " + r.note : "")
        }
    }
}
