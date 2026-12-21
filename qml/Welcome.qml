// The welcome on a profile's first start, shown on the new-tab page: bring
// things over from another browser, open links with Hermod, the search
// engine and the looks, and what's there but off until chosen. Every step
// can be skipped. Main keeps the step reached (welcomeAt), so a welcome left
// halfway, by quitting or opening a page, comes back at the next start;
// closing it ends it (closeWelcome). Settings can open it again.
import QtQuick
import QtQuick.Layouts
import Hermod

Item {
    id: welcome

    property var browser
    readonly property var app: browser ? browser.app : null
    property var steps: []
    property int index: 0
    readonly property string step: steps[index] || ""
    readonly property bool last: index === steps.length - 1

    // Import: the browsers found, which of them have passwords, and how far
    // each one got ("busy", "done" or "failed").
    property var sources: []
    property var unopened: []
    property var withPasswords: ({})
    property var progress: ({})
    property string importing: ""
    property string importName: ""
    property var counts: ({})
    property string importResult: ""
    readonly property bool importedSome: Object.keys(progress).some(id => progress[id] === "done")

    property bool isDefault: false

    readonly property var titles: ({
        "hello": "Welcome to Hermod",
        "import": "Bring your things over",
        "default": "Open your links with Hermod",
        "search": "Choose a search engine",
        "looks": "How Hermod looks",
        "extras": "Good to know"
    })

    function begin(from) {
        isDefault = Backend.isDefaultBrowser()
        sources = Importer.sources()
        unopened = Importer.unopened()
        const have = {}
        for (const s of Passwords.importSources())
            have[s.id] = true
        withPasswords = have
        const list = ["hello", "import"]
        if (!isDefault)
            list.push("default")
        list.push("search", "looks", "extras")
        steps = list
        go(Math.max(0, list.indexOf(from)))
    }
    function go(i) {
        index = i
        app.welcomeAt(step)
        card.contentY = 0
        Accessible.announce(titles[step] + ". Step " + (index + 1) + " of " + steps.length)
        Qt.callLater(() => {
            if (primary.visible)
                primary.forceActiveFocus(Qt.OtherFocusReason)
        })
    }
    function next() {
        if (last)
            leave()
        else
            go(index + 1)
    }
    // Closed or finished: the address bar takes the keyboard focus.
    function leave() {
        const b = browser
        app.closeWelcome()
        b.focusAddressBar()
    }
    function finishAnd(action) {
        app.closeWelcome()
        action()
    }

    function plural(n, one, many) { return n.toLocaleString(Qt.locale(), "f", 0) + " " + (n === 1 ? one : many) }
    function list(parts) { return parts.length < 2 ? parts.join("") : parts.slice(0, -1).join(", ") + " and " + parts[parts.length - 1] }
    function what(source) {
        const parts = []
        if (source.bookmarks)
            parts.push("bookmarks")
        if (source.history)
            parts.push("history")
        if (withPasswords[source.id])
            parts.push("passwords")
        const text = list(parts)
        return text.charAt(0).toUpperCase() + text.slice(1)
    }
    function setProgress(id, state) {
        const p = Object.assign({}, progress)
        p[id] = state
        progress = p
    }
    function startImport(source) {
        importing = source.id
        importName = source.browser + (source.profile ? " (" + source.profile + ")" : "")
        counts = { bookmarks: 0, history: 0, passwords: 0 }
        importResult = ""
        setProgress(source.id, "busy")
        if (source.bookmarks || source.history)
            Importer.start(source.id, true, true)
        else
            startPasswords([])
    }
    function startPasswords(notes) {
        if (withPasswords[importing]) {
            counts.notes = notes
            Passwords.startImport(importing, "")
        } else {
            importDone(notes)
        }
    }
    function importDone(notes) {
        const parts = []
        if (counts.bookmarks > 0)
            parts.push(plural(counts.bookmarks, "bookmark", "bookmarks"))
        if (counts.history > 0)
            parts.push(plural(counts.history, "page", "pages") + " of history")
        if (counts.passwords > 0)
            parts.push(plural(counts.passwords, "password", "passwords"))
        const failed = parts.length === 0 && notes.some(n => n.failed)
        importResult = (parts.length > 0 ? "Brought over from " + importName + ": " + list(parts) + "."
                                         : failed ? "Nothing was brought over from " + importName + "."
                                                  : "Hermod already has everything from " + importName + ".")
                       + notes.map(n => " " + n.text).join("")
        setProgress(importing, failed ? "failed" : "done")
        importing = ""
        Accessible.announce(importResult)
        if (Backend.debugConsole())
            console.log("[welcome] import:", importResult)
    }

    Connections {
        target: Importer
        enabled: welcome.importing !== ""
        function onFinished(r) {
            welcome.counts.bookmarks = r.bookmarks || 0
            welcome.counts.history = r.history || 0
            const notes = []
            if (r.error && !r.bookmarks && !r.history)
                notes.push({ failed: true, text: "Bookmarks and history: " + r.error })
            else if (r.note)
                notes.push({ failed: false, text: r.note })
            Store.bookmarksVersion++
            Store.historyVersion++
            welcome.startPasswords(notes)
        }
    }
    Connections {
        target: Passwords
        enabled: welcome.importing !== ""
        function onImportFinished(r) {
            const notes = welcome.counts.notes || []
            welcome.counts.passwords = r.added || 0
            if (r.needsPassword)
                notes.push({ failed: false, text: "Its passwords are locked with a Primary Password: bring them over in Settings → Passwords → Import." })
            else if (r.error)
                notes.push({ failed: true, text: "Passwords: " + r.error })
            welcome.importDone(notes)
        }
    }

    // Looked for again when Hermod comes back to the front: a browser opened
    // for the first time meanwhile is listed.
    readonly property bool windowActive: Window.active
    onWindowActiveChanged: {
        if (windowActive && step === "import" && importing === "" && !Importer.busy) {
            sources = Importer.sources()
            unopened = Importer.unopened()
        }
        if (windowActive && step === "default")
            isDefault = Backend.isDefaultBrowser()
    }

    Keys.onEscapePressed: leave()

    // A small drawing of the window, for the tab placement choice.
    component Look: Rectangle {
        id: look
        property string text
        property bool side: false
        property bool selected: false
        signal picked()
        Layout.fillWidth: true
        implicitHeight: 118
        radius: 10
        color: lookArea.containsMouse ? Theme.alpha(Theme.text, 0.06) : "transparent"
        border.width: selected ? 2 : 1
        border.color: selected ? Theme.accent : Theme.border
        activeFocusOnTab: true
        Accessible.role: Accessible.RadioButton
        Accessible.name: text
        Accessible.checkable: true
        Accessible.checked: selected
        Accessible.onPressAction: picked()
        Accessible.onToggleAction: picked()
        Keys.onSpacePressed: picked()
        Keys.onReturnPressed: picked()
        Keys.onEnterPressed: picked()
        Rectangle {
            id: frame
            anchors.horizontalCenter: parent.horizontalCenter
            y: 12
            width: 120
            height: 68
            radius: 6
            color: Theme.bg
            border.color: Theme.border
            Repeater {
                model: 3
                Rectangle {
                    required property int index
                    x: look.side ? 5 : 6 + index * 24
                    y: look.side ? 6 + index * 12 : 5
                    width: look.side ? 24 : 21
                    height: look.side ? 8 : 7
                    radius: 3
                    color: index === 0 ? Theme.accent : Theme.alpha(Theme.text, 0.25)
                }
            }
            Rectangle {
                x: look.side ? 34 : 6
                y: look.side ? 6 : 16
                width: frame.width - x - 6
                height: frame.height - y - 6
                radius: 4
                color: Theme.alpha(Theme.text, 0.08)
            }
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: frame.bottom
            anchors.topMargin: 9
            text: look.text
            color: Theme.text
            font.pixelSize: Theme.px(13)
            Accessible.ignored: true
        }
        MouseArea { id: lookArea; anchors.fill: parent; hoverEnabled: true; onClicked: look.picked() }
        FocusRing {}
    }
    // One of the things that are off until chosen.
    component Extra: RowLayout {
        id: extra
        property string icon
        property string title
        property string text
        default property alias control: holder.data
        Layout.fillWidth: true
        spacing: 12
        Rectangle {
            Layout.alignment: Qt.AlignTop
            implicitWidth: 34
            implicitHeight: 34
            radius: 10
            color: Theme.alpha(Theme.accent, 0.14)
            Icon { anchors.centerIn: parent; name: extra.icon; size: 17; color: Theme.accent }
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Text { Layout.fillWidth: true; text: extra.title; color: Theme.text; font.pixelSize: Theme.px(13); font.weight: Font.DemiBold; wrapMode: Text.WordWrap }
            Text { Layout.fillWidth: true; text: extra.text; color: Theme.subtext; font.pixelSize: Theme.px(12); wrapMode: Text.WordWrap }
        }
        Item {
            id: holder
            Layout.alignment: Qt.AlignVCenter
            implicitWidth: childrenRect.width
            implicitHeight: childrenRect.height
        }
    }
    component Para: Text {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: Theme.text
        font.pixelSize: Theme.px(13)
        lineHeight: 1.15
    }
    component Small: Text {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: Theme.subtext
        font.pixelSize: Theme.px(12)
    }
    component Heading: Text {
        Layout.fillWidth: true
        Layout.topMargin: 6
        color: Theme.subtext
        font.pixelSize: Theme.px(11)
        font.weight: Font.DemiBold
        font.capitalization: Font.AllUppercase
        font.letterSpacing: 1
    }

    Rectangle {
        id: box
        anchors.centerIn: parent
        width: Math.min(600, parent.width - 32)
        height: Math.min(layout.implicitHeight + 40, parent.height - 32)
        radius: 16
        color: Theme.alpha(Theme.surface, 0.97)
        border.color: Theme.border
        Accessible.role: Accessible.Dialog
        Accessible.name: welcome.titles.hello + ", step " + (welcome.index + 1) + " of " + welcome.steps.length

        // Clicks and the wheel stay on the welcome, not the page behind it.
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            onWheel: function (wheel) { wheel.accepted = true }
        }

        ColumnLayout {
            id: layout
            anchors.fill: parent
            anchors.margins: 20
            spacing: 14

            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Repeater {
                    model: welcome.steps.length
                    Rectangle {
                        required property int index
                        implicitWidth: index === welcome.index ? 18 : 7
                        implicitHeight: 7
                        radius: 4
                        color: index <= welcome.index ? Theme.accent : Theme.alpha(Theme.text, 0.2)
                        Behavior on implicitWidth { NumberAnimation { duration: Theme.animFast } }
                    }
                }
                Item { Layout.fillWidth: true }
                IconButton {
                    icon: "close"
                    iconSize: 12
                    tip: "Close the welcome"
                    onClicked: welcome.leave()
                }
            }

            Text {
                Layout.fillWidth: true
                text: welcome.titles[welcome.step] || ""
                color: Theme.text
                font.pixelSize: Theme.px(22)
                font.weight: Font.Light
                wrapMode: Text.WordWrap
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }

            Flickable {
                id: card
                Layout.fillWidth: true
                Layout.fillHeight: true
                implicitHeight: pages.implicitHeight
                contentHeight: pages.implicitHeight
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                // Keyboard focus moving below the edge scrolls it into view.
                function reveal(item) {
                    const y = item.mapToItem(pages, 0, 0).y
                    if (y < contentY)
                        contentY = Math.max(0, y - 8)
                    else if (y + item.height > contentY + height)
                        contentY = Math.min(contentHeight - height, y + item.height - height + 8)
                }
                Connections {
                    target: welcome.Window.window
                    function onActiveFocusItemChanged() {
                        const item = welcome.Window.activeFocusItem
                        let p = item
                        while (p && p !== pages)
                            p = p.parent
                        if (p === pages)
                            card.reveal(item)
                    }
                }

                ColumnLayout {
                    id: pages
                    width: card.width
                    spacing: 10

                    // ---- hello
                    ColumnLayout {
                        visible: welcome.step === "hello"
                        Layout.fillWidth: true
                        spacing: 10
                        Text {
                            text: "ᚼ"
                            color: Theme.accent
                            font.pixelSize: 54
                            Accessible.ignored: true
                        }
                        Para {
                            text: "A few quick choices and Hermod is ready: bring over your bookmarks and passwords, choose a search engine and how Hermod looks."
                        }
                        Small {
                            text: "Every step can be skipped. All of it is in Settings later too, where you can also open this welcome again."
                        }
                    }

                    // ---- import
                    ColumnLayout {
                        visible: welcome.step === "import"
                        Layout.fillWidth: true
                        spacing: 8
                        Para {
                            text: "Bookmarks, history and passwords from the other browsers on this computer. Nothing changes in the other browser, and nothing is added twice."
                        }
                        Repeater {
                            model: welcome.sources
                            delegate: RowLayout {
                                id: row
                                required property var modelData
                                readonly property string state: welcome.progress[modelData.id] || ""
                                Layout.fillWidth: true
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
                                        Layout.fillWidth: true
                                        text: welcome.what(row.modelData)
                                        elide: Text.ElideRight
                                        color: Theme.subtext
                                        font.pixelSize: Theme.px(11)
                                    }
                                }
                                Icon {
                                    visible: row.state === "done"
                                    name: "check"
                                    size: 15
                                    color: Theme.success
                                }
                                Btn {
                                    text: row.state === "busy" ? "Bringing over…" : row.state === "done" ? "Again" : "Bring over"
                                    enabled: welcome.importing === "" && !Importer.busy && !Passwords.busy
                                    Accessible.name: text + " from " + row.modelData.browser + (row.modelData.profile ? " " + row.modelData.profile : "")
                                    onClicked: welcome.startImport(row.modelData)
                                }
                            }
                        }
                        Small {
                            visible: welcome.importResult !== ""
                            color: Theme.text
                            text: welcome.importResult
                        }
                        Small {
                            visible: welcome.withPasswords && Object.keys(welcome.withPasswords).length > 0
                            text: "For passwords, the desktop may ask for your keyring's password."
                        }
                        Small {
                            visible: welcome.unopened.length > 0
                            text: welcome.list(welcome.unopened)
                                  + (welcome.unopened.length === 1 ? " is installed but has never been opened, so it has nothing to bring over yet."
                                                                   : " are installed but have never been opened, so they have nothing to bring over yet.")
                        }
                        Small {
                            visible: welcome.sources.length === 0
                            text: "No other browser with bookmarks, history or passwords was found on this computer. A bookmarks file from another computer can be imported later in Settings → Other browsers."
                        }
                    }

                    // ---- default browser
                    ColumnLayout {
                        visible: welcome.step === "default"
                        Layout.fillWidth: true
                        spacing: 10
                        Para {
                            text: "Make Hermod your default browser, so links you open in other apps, like mail or chat, open here."
                        }
                        RowLayout {
                            spacing: 8
                            visible: welcome.isDefault
                            Icon { name: "check"; size: 15; color: Theme.success }
                            Para { Layout.fillWidth: false; text: "Hermod opens your links." }
                        }
                        Btn {
                            visible: !welcome.isDefault
                            text: "Open links with Hermod"
                            onClicked: {
                                Backend.makeDefaultBrowser()
                                defaultCheck.restart()
                            }
                            Timer {
                                id: defaultCheck
                                interval: 1500
                                onTriggered: {
                                    welcome.isDefault = Backend.isDefaultBrowser()
                                    if (welcome.isDefault) {
                                        Accessible.announce("Hermod opens your links.")
                                        primary.forceActiveFocus(Qt.OtherFocusReason)
                                    }
                                }
                            }
                        }
                    }

                    // ---- search engine
                    ColumnLayout {
                        visible: welcome.step === "search"
                        Layout.fillWidth: true
                        spacing: 4
                        Para {
                            Layout.bottomMargin: 4
                            text: "What you type in the address bar that isn't a web address is looked up with it."
                        }
                        Repeater {
                            model: Prefs.engines
                            delegate: ChoiceRow {
                                required property var modelData
                                text: modelData.name
                                selected: Prefs.values.searchEngine === modelData.id
                                onPicked: Prefs.values.searchEngine = modelData.id
                            }
                        }
                        Small {
                            Layout.topMargin: 4
                            text: "Search shortcuts work too: type “w bridges” to look up bridges on Wikipedia. Add your own in Settings → Search shortcuts."
                        }
                    }

                    // ---- looks
                    ColumnLayout {
                        visible: welcome.step === "looks"
                        Layout.fillWidth: true
                        spacing: 6
                        Heading { Layout.topMargin: 0; text: "Tabs" }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            Look {
                                text: "At the top"
                                selected: !Prefs.values.verticalTabs
                                onPicked: Prefs.values.verticalTabs = false
                            }
                            Look {
                                text: "Down the side"
                                side: true
                                selected: Prefs.values.verticalTabs
                                onPicked: Prefs.values.verticalTabs = true
                            }
                        }
                        ToggleRow {
                            text: "Show the bookmarks bar"
                            checked: Prefs.values.bookmarksBar
                            onToggled: Prefs.values.bookmarksBar = !Prefs.values.bookmarksBar
                        }
                        Heading { text: "Dark mode for websites" }
                        ChoiceRow {
                            text: "Only on sites I choose"
                            selected: Prefs.values.darkWebsites !== "all"
                            onPicked: Prefs.values.darkWebsites = "off"
                        }
                        ChoiceRow {
                            text: "On every site, except ones I turn it off for"
                            selected: Prefs.values.darkWebsites === "all"
                            onPicked: Prefs.values.darkWebsites = "all"
                        }
                        Small {
                            Layout.topMargin: 4
                            text: "Colours, accent and text size follow Frigg — Settings."
                        }
                    }

                    // ---- off until chosen
                    ColumnLayout {
                        visible: welcome.step === "extras"
                        Layout.fillWidth: true
                        spacing: 14
                        Para { text: "Some things in Hermod are off until you choose them:" }
                        Extra {
                            icon: "lock"
                            title: "Encrypted DNS"
                            text: "Site names are looked up over an encrypted connection, with a provider you choose, so your network can't see which sites you open."
                            Btn {
                                text: "Choose…"
                                Accessible.name: "Choose encrypted DNS"
                                onClicked: welcome.finishAnd(() => welcome.browser.openSettings("dns"))
                            }
                        }
                        Extra {
                            icon: "speaker"
                            title: "Reading aloud"
                            text: "Hermod reads a page to you, with voices on this computer."
                            ToggleSwitch {
                                name: "Reading aloud"
                                checked: Prefs.values.readAloud
                                onToggled: Prefs.values.readAloud = !Prefs.values.readAloud
                            }
                        }
                        Extra {
                            icon: "computer"
                            title: "Your other computers"
                            text: "The same bookmarks, history, open tabs and passwords on all of them, encrypted, through a folder or server you choose."
                            Btn {
                                text: "Set up…"
                                Accessible.name: "Set up sync with your other computers"
                                onClicked: welcome.finishAnd(() => welcome.browser.panelPage = "sync")
                            }
                        }
                        Extra {
                            icon: "phone"
                            title: Gna.title + ": your phone"
                            text: "Send pages, text and files between Hermod and your phone, on your home network."
                            Btn {
                                text: "Set up…"
                                Accessible.name: "Set up " + Gna.title + " for your phone"
                                onClicked: welcome.finishAnd(() => welcome.browser.panelPage = "gna")
                            }
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Btn {
                    visible: welcome.index > 0
                    text: "Back"
                    onClicked: welcome.go(welcome.index - 1)
                }
                Item { Layout.fillWidth: true }
                Btn {
                    visible: welcome.step === "hello"
                    text: "Not now"
                    onClicked: welcome.leave()
                }
                Btn {
                    id: primary
                    primary: true
                    text: welcome.step === "hello" ? "Let's start"
                        : welcome.last ? "Start browsing"
                        : (welcome.step === "import" && !welcome.importedSome) || (welcome.step === "default" && !welcome.isDefault) ? "Skip"
                        : "Next"
                    enabled: welcome.importing === ""
                    onClicked: welcome.next()
                }
            }
        }
    }
}
