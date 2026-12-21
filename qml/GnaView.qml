// Gna (Gna, in C++): setting it up, what was sent to and from the phone, the
// code that connects one, and the phones and networks there are.
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Hermod

Item {
    id: view

    property var browser
    property string page: "chat"       // or "phones", "setup", or "code" (this page's address)
    property string problem: ""
    // Nothing works before the user chose the network it may work on.
    readonly property bool isSetUp: Gna.networks.length > 0
    readonly property bool settingUp: !isSetUp && (!started || page === "setup")
    readonly property string networkNames: Gna.networks.map(n => "“" + n.name + "”").join(", ")
    readonly property bool connected: Gna.devices.length > 0
    // What was sent stays readable when the last phone is gone.
    readonly property bool started: connected || list.count > 0
    readonly property bool online: Gna.devices.some(d => d.online)
    readonly property bool pairing: Gna.pairing.url !== undefined
    readonly property var tab: browser ? browser.currentTab : null
    readonly property string address: tab && browser.ordinary && /^https?:\/\//i.test(tab.url) ? tab.url : ""

    function seen() {
        if (view.visible && browser && browser.active)
            Gna.markSeen()
    }
    // The messages by their numbers; the list has only those, newest first,
    // so a change leaves it where it was scrolled to.
    property var byId: ({})
    readonly property var nothing: ({ id: 0, fromPhone: false, from: "", kind: "text", text: "", link: "", path: "", there: false, name: "", picture: false, size: 0, time: new Date(0) })
    function refresh() {
        const all = Gna.messages(), now = {}
        for (const m of all)
            now[m.id] = m
        for (let i = rows.count - 1; i >= 0; i--)
            if (!now[rows.get(i).messageId])
                rows.remove(i)
        byId = now
        const newest = rows.count > 0 ? rows.get(0).messageId : 0
        const more = all.filter(m => m.id > newest)
        for (const m of more)
            rows.insert(0, { messageId: m.id })
        if (more.length > 0)
            list.positionViewAtBeginning()   // which is at the bottom
    }
    Component.onCompleted: {
        Gna.look()
        refresh()
        Qt.callLater(seen)
    }
    Connections {
        target: Gna
        function onMessagesChanged() {
            view.refresh()
            Qt.callLater(view.seen)
        }
        function onPaired() { view.page = "chat" }
        function onPairingChanged() {
            if (Backend.debugConsole() && Gna.pairing.url)
                console.log("[gna] code", Gna.pairing.url)
        }
    }
    function sendFiles(urls) {
        problem = ""
        for (const url of urls)
            problem = Gna.sendFile(String(url)) || problem
    }
    function send() {
        if (Gna.sendText(input.text))
            input.text = ""
    }
    function sizeText(n) { return browser.app.formatBytes(n) }

    component Note: Text {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        textFormat: Text.PlainText      // networks have whatever names people give them
        color: Theme.subtext
        font.pixelSize: Theme.px(12)
    }
    // Why it's closed here.
    component Away: Note {
        visible: view.isSetUp && Gna.on && !Gna.working
        color: Theme.warning
        text: (Gna.here.allowed && Gna.here.open ? "Closed: this Wi-Fi has no password any more."
                                                 : "Closed: this isn't a network you allowed.") + " It works on " + view.networkNames + "."
    }
    component Code: Rectangle {
        property alias source: codeImage.source
        Layout.alignment: Qt.AlignHCenter
        implicitWidth: 250
        implicitHeight: 250
        radius: 14
        color: "white"
        Image {
            id: codeImage
            anchors.fill: parent
            anchors.margins: 6
            fillMode: Image.PreserveAspectFit
            mipmap: true
        }
    }

    // Files dropped on the panel go to the phone; so do links.
    DropArea {
        id: drop
        anchors.fill: parent
        onEntered: function (drag) { drag.accepted = view.connected && drag.hasUrls }
        onDropped: function (drop) {
            view.page = "chat"
            for (const url of drop.urls) {
                if (/^file:/i.test(url))
                    view.sendFiles([url])
                else
                    Gna.sendText(String(url))
            }
        }
    }

    // ---- setting it up
    ColumnLayout {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        visible: view.settingUp
        spacing: 12

        Note {
            text: "Send links, notes and files between Hermod and your phone. There's nothing to install: the phone opens a page from this computer, and everything stays on your own network."
        }
        Text {
            Layout.fillWidth: true
            Layout.topMargin: 6
            wrapMode: Text.WordWrap
            text: "Set it up at home"
            color: Theme.text
            font.pixelSize: Theme.px(16)
            font.weight: Font.DemiBold
        }
        Note {
            text: Gna.title + " is off until you choose the network it may work on. On every other network it stays closed, so it's safe to take this computer along."
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: thisNetwork.implicitHeight + 24
            radius: 10
            color: Theme.alpha(Theme.text, 0.05)
            ColumnLayout {
                id: thisNetwork
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 12
                spacing: 8
                Note {
                    text: Gna.here.id ? "You're on this network now:" : "Hermod can't see a network it would know again. Connect to your home network first."
                }
                Text {
                    visible: Gna.here.id !== undefined
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    text: Gna.here.name || ""
                    color: Theme.text
                    font.pixelSize: Theme.px(15)
                    font.weight: Font.Medium
                }
                Note {
                    visible: Gna.here.open === true
                    color: Theme.warning
                    text: "It has no password, so anyone nearby can be on it. " + Gna.title + " can't be used here."
                }
                Note {
                    visible: Gna.here.open === false
                    text: "Is it your own? Don't choose a network of a café, school, hotel or workplace."
                }
                Btn {
                    visible: Gna.here.open === false
                    text: "Yes, it's mine: use it here"
                    primary: true
                    onClicked: {
                        Gna.allowNetwork(Gna.here.id)
                        view.page = "chat"
                    }
                }
            }
        }
        Btn {
            visible: view.page === "setup"
            text: "Back"
            onClicked: view.page = "chat"
        }
        Btn {
            visible: view.page !== "setup" && view.address !== ""
            text: view.page === "code" ? "Hide the code" : "Only show a code for this page"
            onClicked: view.page = view.page === "code" ? "chat" : "code"
        }
        Code {
            visible: view.page === "code" && view.address !== ""
            source: visible ? Gna.qrCode(view.address) : ""
        }
    }

    // ---- connecting a phone
    ColumnLayout {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        visible: !view.settingUp && (view.pairing || (!view.started && view.page !== "phones"))
        spacing: 12

        Note {
            visible: !view.pairing && Gna.working
            text: "It's set up for " + view.networkNames + " and stays closed everywhere else. Now connect your phone, while it's on the same network."
        }
        Away { }
        Note {
            visible: !view.pairing && !Gna.on
            text: "It's switched off."
        }
        Row {
            visible: !view.pairing
            spacing: 8
            Btn {
                text: "Connect a phone"
                primary: true
                enabled: Gna.working
                onClicked: Gna.startPairing()
            }
            Btn {
                text: "Settings"
                onClicked: view.page = "phones"
            }
        }
        Code {
            visible: view.pairing
            source: Gna.pairing.code || ""
        }
        Text {
            visible: view.pairing
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: "Scan this with your phone's camera and open the page."
            color: Theme.text
            font.pixelSize: Theme.px(14)
        }
        Note {
            visible: view.pairing
            horizontalAlignment: Text.AlignHCenter
            text: "The phone has to be on the same network as this computer. The code works once, for five minutes."
        }
        Row {
            visible: view.pairing
            Layout.alignment: Qt.AlignHCenter
            spacing: 8
            Btn {
                visible: Gna.pairing.addresses > 1
                text: "The page doesn't open"
                onClicked: Gna.nextAddress()
            }
            Btn { text: "Cancel"; onClicked: Gna.stopPairing() }
        }
        Note {
            visible: Gna.problem !== ""
            color: Theme.warning
            text: Gna.problem
        }
        Btn {
            visible: !view.pairing && view.address !== ""
            text: view.page === "code" ? "Hide the code" : "Only show a code for this page"
            onClicked: view.page = view.page === "code" ? "chat" : "code"
        }
        Code {
            visible: !view.pairing && view.page === "code" && view.address !== ""
            source: visible ? Gna.qrCode(view.address) : ""
        }
    }

    // ---- what was sent
    ColumnLayout {
        anchors.fill: parent
        visible: !view.settingUp && !view.pairing && view.started && view.page === "chat"
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Rectangle {
                implicitWidth: 8
                implicitHeight: 8
                radius: 4
                color: view.online ? "#A3BE8C" : Theme.alpha(Theme.text, 0.3)
            }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                elide: Text.ElideRight
                text: !view.isSetUp ? "Not set up"
                              : !view.connected ? "No phone is connected"
                              : !Gna.on ? "Switched off"
                              : !Gna.working ? "Closed on this network"
                              : view.online ? Gna.devices.filter(d => d.online).map(d => d.name).join(", ") + " — connected"
                                            : "Your phone gets things when its page is open"
                color: Theme.subtext
                font.pixelSize: Theme.px(12)
            }
            IconButton {
                icon: "sliders"
                iconSize: 15
                tip: "Phones and settings"
                onClicked: view.page = "phones"
            }
        }
        Btn {
            visible: !view.isSetUp
            primary: true
            text: "Choose where it works"
            onClicked: view.page = "setup"
        }
        Away { }
        Note {
            visible: Gna.problem !== ""
            color: Theme.warning
            text: Gna.problem
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 10
            boundsBehavior: Flickable.StopAtBounds
            // From the bottom up: the newest stays in sight, whatever grows.
            verticalLayoutDirection: ListView.BottomToTop
            model: ListModel { id: rows }
            ScrollBar.vertical: ScrollBar { policy: list.contentHeight > list.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff }

            Note {
                anchors.centerIn: parent
                width: parent.width - 40
                visible: list.count === 0
                horizontalAlignment: Text.AlignHCenter
                text: "Write a note, or drop a file here. Right-click a link or a page to send that."
            }

            delegate: Item {
                id: row
                required property int messageId
                readonly property var modelData: view.byId[messageId] || view.nothing
                readonly property bool mine: !modelData.fromPhone
                readonly property bool file: modelData.kind === "file"
                width: list.width
                height: bubble.height + foot.height + 2

                Rectangle {
                    id: bubble
                    anchors.right: row.mine ? parent.right : undefined
                    width: Math.min(row.width * 0.88, Math.max(content.implicitWidth, 60) + 24)
                    height: content.implicitHeight + 18
                    radius: 12
                    color: row.mine ? Theme.alpha(Theme.accent, 0.18) : Theme.alpha(Theme.text, 0.07)
                    ColumnLayout {
                        id: content
                        x: 12
                        y: 9
                        width: parent.width - 24
                        spacing: 6
                        Image {
                            readonly property string picture: row.file && row.modelData.picture && row.modelData.there ? Gna.thumbnail(row.modelData.id) : ""
                            visible: picture !== ""
                            source: picture
                            Layout.maximumWidth: row.width * 0.88 - 24
                            Layout.preferredWidth: Math.min(implicitWidth, 220)
                            Layout.preferredHeight: implicitWidth > 0 ? Math.min(implicitWidth, 220) * implicitHeight / implicitWidth : 0
                            fillMode: Image.PreserveAspectFit
                        }
                        TextEdit {
                            Layout.fillWidth: true
                            Layout.maximumWidth: row.width * 0.88 - 24
                            readOnly: true
                            selectByMouse: true
                            textFormat: TextEdit.PlainText
                            wrapMode: TextEdit.Wrap
                            text: row.file ? row.modelData.name : row.modelData.text
                            color: Theme.text
                            selectionColor: Theme.alpha(Theme.accent, 0.45)
                            selectedTextColor: Theme.text
                            font.pixelSize: Theme.px(13)
                        }
                        Text {
                            visible: row.file
                            text: row.modelData.there ? view.sizeText(row.modelData.size) : "The file was moved or deleted"
                            color: Theme.subtext
                            font.pixelSize: Theme.px(11)
                        }
                        Row {
                            visible: row.file ? row.modelData.there : row.modelData.link !== ""
                            spacing: 6
                            Btn {
                                text: row.file ? "Open" : "Open link"
                                onClicked: {
                                    if (row.file) {
                                        Qt.openUrlExternally("file://" + encodeURI(row.modelData.path).replace(/[?#]/g, encodeURIComponent))
                                    } else {
                                        view.browser.openInNewTab(row.modelData.link, false)
                                        view.browser.panelPage = ""
                                    }
                                }
                            }
                            Btn {
                                visible: row.file
                                text: "Show in folder"
                                onClicked: Backend.showInFolder(row.modelData.path)
                            }
                        }
                    }
                }
                Row {
                    id: foot
                    anchors.top: bubble.bottom
                    anchors.right: row.mine ? parent.right : undefined
                    spacing: 2
                    height: 26
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        leftPadding: 4
                        rightPadding: 4
                        textFormat: Text.PlainText
                        readonly property date time: row.modelData.time
                        readonly property bool today: time.toDateString() === new Date().toDateString()
                        text: (row.mine ? "" : row.modelData.from + ", ") + (today ? "" : time.toLocaleDateString(Qt.locale(), Locale.ShortFormat) + " ")
                              + time.toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
                        color: Theme.subtext
                        font.pixelSize: Theme.px(11)
                    }
                    IconButton {
                        visible: !row.file
                        anchors.verticalCenter: parent.verticalCenter
                        width: 26
                        height: 26
                        icon: "copy"
                        iconSize: 12
                        iconColor: Theme.subtext
                        tip: "Copy"
                        onClicked: {
                            Backend.copyText(row.modelData.text, false)
                            view.browser.showNotice("Copied", "", null, true)
                        }
                    }
                    IconButton {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 26
                        height: 26
                        icon: "trash"
                        iconSize: 12
                        iconColor: Theme.subtext
                        tip: row.file ? "Delete from here (the file stays)" : "Delete"
                        onClicked: Gna.remove(row.modelData.id)
                    }
                }
            }
        }

        // Files on their way here.
        Repeater {
            model: Gna.arriving
            delegate: ColumnLayout {
                required property var modelData
                Layout.fillWidth: true
                spacing: 3
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    elide: Text.ElideMiddle
                    text: "Receiving " + modelData.name + ", " + view.sizeText(modelData.received) + " of " + view.sizeText(modelData.size)
                    color: Theme.subtext
                    font.pixelSize: Theme.px(11)
                }
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 3
                    radius: 1.5
                    color: Theme.alpha(Theme.text, 0.15)
                    Rectangle {
                        height: parent.height
                        radius: 1.5
                        width: modelData.size > 0 ? parent.width * modelData.received / modelData.size : 0
                        color: Theme.accent
                    }
                }
            }
        }
        Note {
            visible: view.problem !== ""
            color: Theme.warning
            text: view.problem
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            IconButton {
                Layout.alignment: Qt.AlignBottom
                icon: "attach"
                tip: "Send files"
                onClicked: fileDialog.open()
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: Math.min(input.implicitHeight + 14, 120)
                radius: 10
                color: Theme.alpha(Theme.text, 0.05)
                border.color: input.activeFocus ? Theme.accent : Theme.alpha(Theme.border, 0.8)
                Flickable {
                    id: inputFlick
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    anchors.topMargin: 7
                    anchors.bottomMargin: 7
                    contentHeight: input.implicitHeight
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    TextEdit {
                        id: input
                        width: inputFlick.width
                        height: Math.max(implicitHeight, inputFlick.height)
                        wrapMode: TextEdit.Wrap
                        textFormat: TextEdit.PlainText
                        selectByMouse: true
                        color: Theme.text
                        selectionColor: Theme.alpha(Theme.accent, 0.45)
                        selectedTextColor: Theme.text
                        font.pixelSize: Theme.px(13)
                        onCursorRectangleChanged: {
                            const r = cursorRectangle
                            if (r.y < inputFlick.contentY)
                                inputFlick.contentY = r.y
                            else if (r.y + r.height > inputFlick.contentY + inputFlick.height)
                                inputFlick.contentY = r.y + r.height - inputFlick.height
                        }
                        // Return sends; with Shift it's a new line.
                        Keys.onPressed: function (event) {
                            if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && !(event.modifiers & Qt.ShiftModifier)) {
                                event.accepted = true
                                view.send()
                            }
                        }
                        Text {
                            visible: input.text === ""
                            text: "Link or note"
                            color: Theme.subtext
                            font: input.font
                        }
                    }
                }
            }
            IconButton {
                Layout.alignment: Qt.AlignBottom
                icon: "send"
                enabled: input.text.trim() !== ""
                tip: "Send (Enter)"
                onClicked: view.send()
            }
        }
        Btn {
            visible: view.address !== ""
            Layout.fillWidth: true
            text: "Send this page"
            onClicked: Gna.sendText(view.address)
        }
    }

    // ---- the phones and the networks
    Flickable {
        anchors.fill: parent
        visible: !view.settingUp && !view.pairing && view.page !== "chat" && (view.started || view.page === "phones")
        contentHeight: phones.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ColumnLayout {
            id: phones
            width: parent.width
            spacing: 10
            Btn {
                text: "Back"
                onClicked: view.page = "chat"
            }
            RowLayout {
                Layout.fillWidth: true
                Text {
                    Layout.fillWidth: true
                    text: "Let phones connect"
                    color: Theme.text
                    font.pixelSize: Theme.px(13)
                }
                ToggleSwitch {
                    name: "Let phones connect"
                    checked: Gna.on
                    onToggled: Gna.on = !Gna.on
                }
            }
            Note { text: "While it's on and Hermod is open, this computer answers on the networks below, but only to phones you've connected." }
            Text {
                Layout.topMargin: 4
                text: "Where it works"
                color: Theme.text
                font.pixelSize: Theme.px(13)
                font.weight: Font.DemiBold
            }
            Repeater {
                model: Gna.networks
                delegate: RowLayout {
                    id: network
                    required property var modelData
                    property bool removing: false
                    Layout.fillWidth: true
                    spacing: 10
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        text: network.modelData.name + (network.modelData.here ? " (here)" : "")
                        color: Theme.text
                        font.pixelSize: Theme.px(13)
                    }
                    Btn {
                        text: network.removing ? "Really remove it?" : "Remove"
                        danger: network.removing
                        onClicked: {
                            if (network.removing)
                                Gna.removeNetwork(network.modelData.id)
                            else
                                network.removing = true
                        }
                    }
                }
            }
            Note { text: "Everywhere else it's closed. A new router, or Wi-Fi instead of a cable, counts as another network." }
            Note {
                visible: Gna.here.id !== undefined && !Gna.here.allowed && Gna.here.open === true
                color: Theme.warning
                text: "You're on “" + Gna.here.name + "”. It has no password, so it can't be added."
            }
            Btn {
                id: addButton
                // Asked again for another network.
                property string asked: ""
                visible: Gna.here.id !== undefined && !Gna.here.allowed && Gna.here.open === false
                Layout.maximumWidth: parent.width
                text: asked === Gna.here.id ? "It's my own network: add it" : "Add “" + (Gna.here.name || "") + "”"
                danger: asked === Gna.here.id
                onClicked: {
                    if (asked === Gna.here.id)
                        Gna.allowNetwork(asked)
                    asked = asked === Gna.here.id ? "" : Gna.here.id
                }
            }
            Text {
                visible: view.connected
                Layout.topMargin: 4
                text: "Phones"
                color: Theme.text
                font.pixelSize: Theme.px(13)
                font.weight: Font.DemiBold
            }
            Repeater {
                model: Gna.devices
                delegate: Rectangle {
                    id: phone
                    required property var modelData
                    property bool removing: false
                    Layout.fillWidth: true
                    implicitHeight: phoneColumn.implicitHeight + 20
                    radius: 10
                    color: Theme.alpha(Theme.text, 0.05)
                    ColumnLayout {
                        id: phoneColumn
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 10
                        spacing: 8
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            Icon { name: "phone"; size: 18; color: Theme.subtext }
                            Rectangle {
                                Layout.fillWidth: true
                                implicitHeight: 30
                                radius: 8
                                color: "transparent"
                                border.color: nameInput.activeFocus ? Theme.accent : "transparent"
                                TextInput {
                                    id: nameInput
                                    anchors.fill: parent
                                    anchors.leftMargin: 6
                                    anchors.rightMargin: 6
                                    verticalAlignment: TextInput.AlignVCenter
                                    clip: true
                                    selectByMouse: true
                                    maximumLength: 40
                                    text: phone.modelData.name
                                    color: Theme.text
                                    selectionColor: Theme.alpha(Theme.accent, 0.45)
                                    selectedTextColor: Theme.text
                                    font.pixelSize: Theme.px(13)
                                    onEditingFinished: {
                                        if (text.trim() !== "" && text !== phone.modelData.name)
                                            Gna.renameDevice(phone.modelData.id, text)
                                        else
                                            text = phone.modelData.name
                                    }
                                }
                            }
                            Text {
                                text: phone.modelData.online ? "Connected" : "Last here " + phone.modelData.seen.toLocaleDateString(Qt.locale(), Locale.ShortFormat)
                                color: Theme.subtext
                                font.pixelSize: Theme.px(11)
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Btn {
                                text: "New code"
                                enabled: Gna.working
                                onClicked: Gna.startPairing(phone.modelData.id)
                            }
                            Item { Layout.fillWidth: true }
                            Btn {
                                text: phone.removing ? "Really disconnect it?" : "Disconnect"
                                danger: phone.removing
                                onClicked: {
                                    if (phone.removing)
                                        Gna.removeDevice(phone.modelData.id)
                                    else
                                        phone.removing = true
                                }
                            }
                        }
                    }
                }
            }
            Note {
                visible: view.connected
                text: "If a phone can't find this computer at home, the computer's address probably changed. Choose New code and scan it with that phone."
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Btn { text: view.connected ? "Connect another phone" : "Connect a phone"; enabled: Gna.working; onClicked: Gna.startPairing() }
                Btn {
                    id: clearButton
                    property bool asked: false
                    text: asked ? "Really delete them?" : "Delete all messages"
                    danger: asked
                    enabled: list.count > 0
                    onClicked: {
                        if (asked)
                            Gna.clear()
                        asked = !asked
                    }
                }
            }
            Note { text: "Files the phone sent stay in Downloads." }
            Btn {
                visible: view.address !== ""
                text: view.page === "code" ? "Hide the code" : "Show a code for this page"
                onClicked: view.page = view.page === "code" ? "phones" : "code"
            }
            Code {
                visible: view.page === "code" && view.address !== ""
                source: visible ? Gna.qrCode(view.address) : ""
            }
        }
    }

    FileDialog {
        id: fileDialog
        title: "Send to your phone"
        fileMode: FileDialog.OpenFiles
        onAccepted: view.sendFiles(selectedFiles)
    }

    Rectangle {
        anchors.fill: parent
        visible: drop.containsDrag
        radius: 10
        color: Theme.alpha(Theme.accent, 0.15)
        border.color: Theme.accent
        border.width: 2
        Text {
            anchors.centerIn: parent
            text: "Send to your phone"
            color: Theme.text
            font.pixelSize: Theme.px(15)
            font.weight: Font.DemiBold
        }
    }
}
