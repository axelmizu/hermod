import QtQuick
import QtQuick.Layouts
import Hermod

Flickable {
    id: view

    property var browser
    property bool isDefault: Backend.isDefaultBrowser()

    component Heading: Text {
        Layout.fillWidth: true
        Layout.topMargin: 6
        color: Theme.subtext
        font.pixelSize: Theme.px(11)
        font.weight: Font.DemiBold
        font.capitalization: Font.AllUppercase
        font.letterSpacing: 1
    }
    component Choice: ChoiceRow {}
    component Toggle: ToggleRow {}

    // Spell checking: the languages ticked (none ticked yet: the system's).
    readonly property var spellChosen: {
        SpellCheck.languages   // bestFor looks in it
        if (Prefs.values.spellCheckLanguages === "") {
            const best = SpellCheck.bestFor(SpellCheck.systemLanguage())
            return best !== "" ? [best] : []
        }
        return Prefs.values.spellCheckLanguages.split(",").filter(c => c !== "" && c !== "none")
    }
    function toggleSpellLanguage(code) {
        const list = spellChosen.slice()
        const i = list.indexOf(code)
        if (i >= 0)
            list.splice(i, 1)
        else
            list.push(code)
        Prefs.values.spellCheckLanguages = list.length > 0 ? list.join(",") : "none"
    }

    // Encrypted DNS: what's picked; one's own address only counts once it's right.
    property string dnsChoice: Prefs.values.secureDns
    property string dnsProblem: ""
    function pickDns(id) {
        dnsChoice = id
        dnsProblem = ""
        if (id !== "custom" || SecureDns.problem(Prefs.values.secureDnsCustom) === "")
            Prefs.values.secureDns = id
    }
    function useDnsAddress(text) {
        dnsProblem = SecureDns.problem(text)
        if (dnsProblem !== "")
            return
        Prefs.values.secureDnsCustom = text.trim()
        Prefs.values.secureDns = "custom"
    }

    // Dictionaries installed since Hermod started are found when Settings opens.
    Component.onCompleted: {
        SpellCheck.refresh()
        Speech.refresh()
        if (Prefs.values.secureDns !== "")
            browser.app.checkSecureDns()
        Qt.callLater(revealSection)
    }
    // BrowserWindow.openSettings(name): scrolled to the item of that objectName.
    function revealSection() {
        const name = browser.settingsSection
        if (name === "")
            return
        browser.settingsSection = ""
        const item = column.children.find(c => c.objectName === name)
        if (!item)
            return
        contentY = Math.max(0, Math.min(contentHeight - height, item.y - 8))
        const first = item.nextItemInFocusChain(true)
        if (first)
            first.forceActiveFocus(Qt.OtherFocusReason)
    }
    Connections {
        target: view.browser
        function onSettingsSectionChanged() { if (view.browser.settingsSection !== "") Qt.callLater(view.revealSection) }
    }

    clip: true
    contentHeight: column.implicitHeight
    boundsBehavior: Flickable.StopAtBounds

    ColumnLayout {
        id: column
        width: view.width
        spacing: 4

        Heading { text: "Search engine" }
        Repeater {
            model: Prefs.engines
            delegate: Choice {
                text: modelData.name
                selected: Prefs.values.searchEngine === modelData.id
                onPicked: Prefs.values.searchEngine = modelData.id
            }
        }

        Btn {
            Layout.leftMargin: 8
            text: "Search shortcuts"
            onClicked: view.browser.panelPage = "shortcuts"
        }

        Heading { text: "When Hermod starts" }
        Choice {
            text: "Open a new tab"
            selected: Prefs.values.startup !== "restore"
            onPicked: Prefs.values.startup = "newtab"
        }
        Choice {
            text: "Continue where you left off"
            selected: Prefs.values.startup === "restore"
            onPicked: Prefs.values.startup = "restore"
        }

        Heading { text: "Tabs" }
        Toggle {
            text: "Tabs down the side"
            checked: Prefs.values.verticalTabs
            onToggled: Prefs.values.verticalTabs = !Prefs.values.verticalTabs
        }
        Toggle {
            text: "Let tabs sleep"
            checked: Prefs.values.sleepTabs
            onToggled: Prefs.values.sleepTabs = !Prefs.values.sleepTabs
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            wrapMode: Text.WordWrap
            text: "A tab you haven't looked at for 5 minutes pauses, and after an hour it's unloaded to save memory and battery; it reloads when you open it. Tabs playing sound, and sites you've allowed to send notifications or use your camera, microphone or screen, stay awake; and a page with text you've typed but not sent is only paused, never unloaded."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }

        Heading { text: "Passwords" }
        Toggle {
            text: "Offer to save passwords"
            checked: Prefs.values.savePasswords
            onToggled: Prefs.values.savePasswords = !Prefs.values.savePasswords
        }
        Toggle {
            text: "Suggest strong passwords"
            enabled: Prefs.values.savePasswords
            checked: Prefs.values.suggestPasswords && Prefs.values.savePasswords
            onToggled: Prefs.values.suggestPasswords = !Prefs.values.suggestPasswords
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            wrapMode: Text.WordWrap
            text: "Passwords are encrypted, with the key in your desktop's keyring. Click a login field, or the key in the address bar, to fill one in: nothing is filled in by itself. A field for a new password offers a strong one. It's kept as soon as you take it."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }
        Btn {
            Layout.leftMargin: 8
            text: "Saved passwords"
            onClicked: view.browser.panelPage = "passwords"
        }

        Heading { text: "Downloads" }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            spacing: 8
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    text: "Save files in"
                    color: Theme.text
                    font.pixelSize: Theme.px(13)
                }
                Text {
                    id: downloadFolderText
                    Layout.fillWidth: true
                    text: Prefs.values.downloadFolder !== "" ? Backend.displayPath(Prefs.values.downloadFolder) : "Downloads"
                    elide: Text.ElideMiddle
                    color: Theme.subtext
                    font.pixelSize: Theme.px(12)
                }
            }
            Btn {
                text: "Change…"
                onClicked: downloadFolderPicker.open()
            }
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            visible: Prefs.values.downloadFolder !== "" && DownloadFiles.folderProblem(Prefs.values.downloadFolder) !== ""
            wrapMode: Text.WordWrap
            text: "This folder isn't there now, or can't be written to: files go to Downloads until it's back."
            color: Theme.danger
            font.pixelSize: Theme.px(12)
        }
        Btn {
            Layout.leftMargin: 8
            visible: Prefs.values.downloadFolder !== ""
            text: "Use Downloads again"
            onClicked: Prefs.values.downloadFolder = ""
        }
        Toggle {
            text: "Ask where to save each file"
            checked: Prefs.values.askWhereToSave
            onToggled: Prefs.values.askWhereToSave = !Prefs.values.askWhereToSave
        }
        FilePicker {
            id: downloadFolderPicker
            title: "Where downloads go"
            mode: "folder"
            currentFolder: "file://" + (Prefs.values.downloadFolder !== "" ? Prefs.values.downloadFolder : Backend.downloadsDir)
            onAccepted: Prefs.values.downloadFolder = Backend.localPath(selectedFolder.toString())
        }

        Heading { text: "Reading list" }
        Toggle {
            text: "Keep its pages to read offline"
            checked: Prefs.values.offlineReading
            onToggled: Prefs.values.offlineReading = !Prefs.values.offlineReading
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            wrapMode: Text.WordWrap
            text: Prefs.values.offlineReading
                  ? "Their text and pictures stay on this computer, to read without a connection. Copies of pages you've read go a month later, and first when the room is full. Nothing is kept from private windows."
                  : "Pages you add to the reading list need a connection to be read. Turning this off deleted the kept copies."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }
        Text {
            visible: Prefs.values.offlineReading
            Layout.leftMargin: 8
            text: "Room for them"
            color: Theme.text
            font.pixelSize: Theme.px(13)
        }
        Flow {
            visible: Prefs.values.offlineReading
            Layout.fillWidth: true
            Layout.leftMargin: 8
            spacing: 6
            Repeater {
                model: [100, 250, 500, 1000, 2000]
                delegate: Rectangle {
                    id: roomOption
                    required property int modelData
                    readonly property bool chosen: Prefs.values.offlineSpace === modelData
                    width: roomText.implicitWidth + 18
                    height: 26
                    radius: 13
                    color: chosen ? Theme.alpha(Theme.accent, 0.25) : roomArea.containsMouse ? Theme.alpha(Theme.text, 0.08) : "transparent"
                    border.width: 1
                    border.color: chosen ? Theme.accent : Theme.alpha(Theme.border, 0.9)
                    Text {
                        id: roomText
                        anchors.centerIn: parent
                        text: roomOption.modelData >= 1000 ? (roomOption.modelData / 1000) + " GB" : roomOption.modelData + " MB"
                        color: roomOption.chosen ? Theme.accent : Theme.text
                        font.pixelSize: Theme.px(12)
                    }
                    Pressable {
                        id: roomArea
                        role: Accessible.RadioButton
                        checkable: true
                        checked: roomOption.chosen
                        name: "Room for kept pages: " + roomText.text
                        onActivated: Prefs.values.offlineSpace = roomOption.modelData
                    }
                }
            }
        }
        Text {
            visible: Prefs.values.offlineReading
            Layout.fillWidth: true
            Layout.leftMargin: 8
            text: {
                Offline.version
                return "Kept now: " + view.browser.app.formatBytes(Offline.used)
            }
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }

        Heading { text: "Touchpad" }
        Toggle {
            text: "Swipe with two fingers to go back and forward"
            checked: Prefs.values.swipeToNavigate
            onToggled: Prefs.values.swipeToNavigate = !Prefs.values.swipeToNavigate
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            wrapMode: Text.WordWrap
            text: "Two fingers to the right go back, to the left forward (the other way round if your touchpad scrolls the other way). An arrow at the side of the page shows it's about to happen; lift your fingers to go, or move them back to stop. Pages and parts of them that scroll sideways keep the movement."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }

        Heading { text: "Keyboard shortcuts" }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            wrapMode: Text.WordWrap
            text: "All of Hermod's shortcuts, to change them, switch them off, or give one to something that has none."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }
        Btn {
            Layout.leftMargin: 8
            text: "Keyboard shortcuts"
            onClicked: view.browser.panelPage = "keys"
        }

        Heading { text: "Spelling" }
        Toggle {
            text: "Check spelling as you type"
            checked: Prefs.values.spellCheck
            onToggled: Prefs.values.spellCheck = !Prefs.values.spellCheck
        }
        Repeater {
            model: Prefs.values.spellCheck ? SpellCheck.languages : []
            delegate: Toggle {
                required property var modelData
                text: modelData.name
                checked: view.spellChosen.indexOf(modelData.code) >= 0
                onToggled: view.toggleSpellLanguage(modelData.code)
            }
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            wrapMode: Text.WordWrap
            text: SpellCheck.languages.length === 0
                  ? "No dictionaries are installed. Install the one for your language with the package manager (hunspell-en_us, hunspell-de, hunspell-fr, hunspell-es_any, …); Hermod finds it the next time Settings opens."
                  : "Right-click a word underlined in red to see what it may be, or to add it to your dictionary. More languages: install their hunspell package."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }
        // The words added, each with a button to take it back.
        Flow {
            visible: SpellCheck.personalWords.length > 0
            Layout.fillWidth: true
            Layout.leftMargin: 8
            Layout.topMargin: 4
            spacing: 6
            Text {
                height: 26
                verticalAlignment: Text.AlignVCenter
                text: "Your words:"
                color: Theme.subtext
                font.pixelSize: Theme.px(12)
            }
            Repeater {
                model: SpellCheck.personalWords
                delegate: Rectangle {
                    required property string modelData
                    width: wordRow.implicitWidth + 14
                    height: 26
                    radius: 13
                    color: Theme.alpha(Theme.text, 0.07)
                    Row {
                        id: wordRow
                        anchors.centerIn: parent
                        spacing: 4
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData
                            color: Theme.text
                            font.pixelSize: Theme.px(12)
                        }
                        IconButton {
                            anchors.verticalCenter: parent.verticalCenter
                            implicitWidth: 18
                            implicitHeight: 18
                            icon: "close"
                            iconSize: 9
                            tip: "Remove “" + modelData + "”"
                            onClicked: SpellCheck.removeWord(modelData)
                        }
                    }
                }
            }
        }

        Heading { text: "Translation" }
        Toggle {
            text: "Offer to translate pages in other languages"
            checked: Prefs.values.translateOffer
            onToggled: Prefs.values.translateOffer = !Prefs.values.translateOffer
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            Layout.rightMargin: 8
            spacing: 10
            Text {
                Layout.fillWidth: true
                text: "Translate into"
                color: Theme.text
                font.pixelSize: Theme.px(13)
            }
            LanguagePicker {
                implicitWidth: 190
                code: Prefs.values.translateTarget
                automatic: Translator.name(Translator.systemLanguage()) + " (the system's)"
                onPicked: code => Prefs.values.translateTarget = code
            }
        }
        // Languages always translated, or never offered, each with a button to take it back.
        Repeater {
            model: [{ list: "translateAlways", title: "Always translated:" }, { list: "translateNever", title: "Never offered:" }]
            delegate: Flow {
                id: choices
                required property var modelData
                readonly property var codes: Prefs.values[modelData.list].split(",").filter(c => c !== "")
                visible: codes.length > 0
                Layout.fillWidth: true
                Layout.leftMargin: 8
                spacing: 6
                Text {
                    height: 26
                    verticalAlignment: Text.AlignVCenter
                    text: choices.modelData.title
                    color: Theme.subtext
                    font.pixelSize: Theme.px(12)
                }
                Repeater {
                    model: choices.codes
                    delegate: Rectangle {
                        id: chip
                        required property string modelData
                        width: chipRow.implicitWidth + 14
                        height: 26
                        radius: 13
                        color: Theme.alpha(Theme.text, 0.07)
                        Row {
                            id: chipRow
                            anchors.centerIn: parent
                            spacing: 4
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: Translator.name(chip.modelData)
                                color: Theme.text
                                font.pixelSize: Theme.px(12)
                            }
                            IconButton {
                                anchors.verticalCenter: parent.verticalCenter
                                implicitWidth: 18
                                implicitHeight: 18
                                icon: "close"
                                iconSize: 9
                                tip: "Ask again for " + Translator.name(chip.modelData)
                                onClicked: Prefs.setListed(choices.modelData.list, chip.modelData, false)
                            }
                        }
                    }
                }
            }
        }
        // The languages fetched, and the room they take.
        Repeater {
            model: Translator.languages.filter(l => l.installed > 0)
            delegate: RowLayout {
                id: here
                required property var modelData
                Layout.fillWidth: true
                Layout.leftMargin: 8
                Layout.rightMargin: 8
                spacing: 10
                Text {
                    Layout.fillWidth: true
                    text: here.modelData.name
                    color: Theme.text
                    font.pixelSize: Theme.px(13)
                }
                Text {
                    text: Math.max(1, Math.round(here.modelData.installed / 1000000)) + " MB"
                    color: Theme.subtext
                    font.pixelSize: Theme.px(12)
                }
                IconButton {
                    implicitWidth: 26
                    implicitHeight: 26
                    icon: "trash"
                    iconSize: 13
                    tip: "Remove " + here.modelData.name
                    onClicked: Translator.remove(here.modelData.code)
                }
            }
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            wrapMode: Text.WordWrap
            text: "Pages are translated on this computer with Firefox's translator, and never sent anywhere. A language is fetched from Mozilla the first time you use it, and shared by your profiles."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }

        Heading { text: "Reading aloud" }
        Toggle {
            text: "Read pages aloud"
            checked: Prefs.values.readAloud
            onToggled: Prefs.values.readAloud = !Prefs.values.readAloud
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            wrapMode: Text.WordWrap
            text: !Prefs.values.readAloud ? "Adds “Read aloud” to the menu and to the right-click menu of a page. Nothing is ever read by itself."
                : !Speech.possible() ? "Reading aloud needs the program espeak-ng, which isn't installed."
                : "“Read aloud” is in the menu" + (KeyMap.label("readAloud") !== "" ? " (" + KeyMap.label("readAloud") + ")" : "") + ", and in the right-click menu of a page or selected text. The voices are from the Piper project: each is fetched once, and speaks on this computer, so the text isn't sent anywhere."
            color: Prefs.values.readAloud && !Speech.possible() ? Theme.danger : Theme.subtext
            font.pixelSize: Theme.px(12)
        }
        RowLayout {
            visible: Prefs.values.readAloud
            Layout.fillWidth: true
            Layout.leftMargin: 8
            Layout.rightMargin: 8
            spacing: 10
            Text {
                Layout.fillWidth: true
                text: "Voices for"
                color: Theme.text
                font.pixelSize: Theme.px(13)
            }
            LanguagePicker {
                id: voiceLanguage
                implicitWidth: 190
                languages: Speech.languages
                code: Speech.speaks(Translator.systemLanguage()) ? Translator.systemLanguage() : "en"
                onPicked: lang => code = lang
            }
        }
        VoiceList {
            visible: Prefs.values.readAloud
            Layout.fillWidth: true
            Layout.leftMargin: 4
            Layout.rightMargin: 8
            reader: browser.app.reader
            language: voiceLanguage.code
        }

        Heading { text: "Media keys" }
        Toggle {
            text: "Control the tab playing sound from the desktop"
            checked: Prefs.values.mediaControls
            onToggled: Prefs.values.mediaControls = !Prefs.values.mediaControls
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            wrapMode: Text.WordWrap
            text: "The play, pause, next and previous keys, and the media card in Quick Settings, work on the tab that last played sound, and show what it plays. Private windows are left out."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }

        Toggle {
            text: "Keep videos from starting by themselves"
            checked: Prefs.values.blockAutoplay
            onToggled: Prefs.values.blockAutoplay = !Prefs.values.blockAutoplay
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            wrapMode: Text.WordWrap
            text: "A video with sound waits until you press play. Silent ones still start. You can let a site's videos start with the button at the left of the address bar."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }
        Repeater {
            model: Prefs.values.blockAutoplay ? view.browser.app.autoplaySites : []
            delegate: RowLayout {
                id: autoplaySite
                required property string modelData
                Layout.fillWidth: true
                Layout.leftMargin: 8
                spacing: 8
                Icon { name: "play"; size: 13; color: Theme.subtext }
                Text {
                    Layout.fillWidth: true
                    text: autoplaySite.modelData + " may start them"
                    elide: Text.ElideMiddle
                    color: Theme.text
                    font.pixelSize: Theme.px(12)
                }
                IconButton {
                    icon: "close"
                    iconSize: 11
                    tip: "Don't let " + autoplaySite.modelData + " start videos"
                    onClicked: view.browser.app.setAutoplayAllowed(autoplaySite.modelData, false, false)
                }
            }
        }

        Heading { text: "Other browsers" }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            spacing: 10
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: "Bring bookmarks and history over from Firefox, Chrome and the others."
                color: Theme.text
                font.pixelSize: Theme.px(13)
            }
            Btn {
                text: "Import"
                onClicked: view.browser.panelPage = "import"
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            spacing: 10
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: "Save your bookmarks as a file, to keep or to import in another browser."
                color: Theme.text
                font.pixelSize: Theme.px(13)
            }
            Btn {
                text: "Export"
                onClicked: view.browser.exportBookmarks()
            }
        }

        Heading { text: "Your other computers" }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            spacing: 10
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: !Sync.on ? "Keep bookmarks, history, open tabs and, if you like, passwords the same on all of them, encrypted, through a folder or server you choose."
                    : Sync.info.state === "problem" ? "Sync is on, but not up to date." : "Sync is on."
                color: Theme.text
                font.pixelSize: Theme.px(13)
            }
            Btn {
                text: Sync.on ? "Sync" : "Set up"
                onClicked: view.browser.panelPage = "sync"
            }
        }

        Heading { text: "Appearance" }
        Toggle {
            text: "Show the bookmarks bar"
            checked: Prefs.values.bookmarksBar
            onToggled: Prefs.values.bookmarksBar = !Prefs.values.bookmarksBar
        }
        Toggle {
            text: "Show a preview when pointing at a tab"
            checked: Prefs.values.tabPreviews
            onToggled: Prefs.values.tabPreviews = !Prefs.values.tabPreviews
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            wrapMode: Text.WordWrap
            text: "Colours, accent and text size follow Frigg — Settings."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }

        Heading { text: "Dark mode for websites" }
        Choice {
            text: "Only on sites I choose"
            selected: Prefs.values.darkWebsites !== "all"
            onPicked: Prefs.values.darkWebsites = "off"
        }
        Choice {
            text: "On every site, except ones I turn it off for"
            selected: Prefs.values.darkWebsites === "all"
            onPicked: Prefs.values.darkWebsites = "all"
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            wrapMode: Text.WordWrap
            text: "Hermod darkens a site's colours. Turn it on or off for a site in the menu, or with the button at the left of the address bar."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }

        Heading { text: "Default browser" }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            visible: view.isDefault
            text: "Hermod opens your links."
            color: Theme.text
            font.pixelSize: Theme.px(13)
        }
        Btn {
            Layout.leftMargin: 8
            visible: !view.isDefault
            text: "Open links with Hermod"
            onClicked: {
                Backend.makeDefaultBrowser()
                defaultCheck.restart()
            }
            Timer { id: defaultCheck; interval: 1500; onTriggered: view.isDefault = Backend.isDefaultBrowser() }
        }

        Heading { text: "Ad blocking" }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            spacing: 10
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: AdBlock.enabled ? "On: Hermod blocks ads and trackers with AdGuard's filter lists." : "Off."
                color: Theme.text
                font.pixelSize: Theme.px(13)
            }
            Btn {
                text: "Lists and sites"
                onClicked: view.browser.panelPage = "adblock"
            }
        }

        Heading { text: "Privacy" }
        Toggle {
            text: "Always use secure connections"
            checked: Prefs.values.httpsOnly
            onToggled: Prefs.values.httpsOnly = !Prefs.values.httpsOnly
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            wrapMode: Text.WordWrap
            text: "Hermod asks every site for a secure (HTTPS) connection, and warns you before opening one that doesn't have it. Sites on your own network, like your router, are left as they are."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }
        Text {
            objectName: "dns"
            Layout.fillWidth: true
            Layout.leftMargin: 8
            Layout.topMargin: 6
            text: "Looking up site names (DNS)"
            color: Theme.text
            font.pixelSize: Theme.px(13)
        }
        Repeater {
            model: [{ id: "", name: "With your network", about: "Your network and your internet provider can see which sites you look up." }]
                .concat(SecureDns.providers)
                .concat([{ id: "custom", name: "With another provider, or your own server", about: "" }])
            delegate: ColumnLayout {
                id: dns
                required property var modelData
                readonly property bool chosen: view.dnsChoice === modelData.id
                Layout.fillWidth: true
                spacing: 2
                Choice {
                    text: dns.modelData.id === "" || dns.modelData.id === "custom" ? dns.modelData.name : "Encrypted, with " + dns.modelData.name
                    selected: dns.chosen
                    onPicked: view.pickDns(dns.modelData.id)
                }
                Text {
                    visible: dns.chosen && dns.modelData.about !== ""
                    Layout.fillWidth: true
                    Layout.leftMargin: 34
                    wrapMode: Text.WordWrap
                    text: dns.modelData.about
                    color: Theme.subtext
                    font.pixelSize: Theme.px(12)
                }
            }
        }
        RowLayout {
            visible: view.dnsChoice === "custom"
            Layout.fillWidth: true
            Layout.leftMargin: 34
            spacing: 8
            SearchField {
                id: dnsAddress
                Layout.fillWidth: true
                icon: "lock"
                placeholder: "https://dns.example.org/dns-query"
                text: Prefs.values.secureDnsCustom
                onAccepted: view.useDnsAddress(text)
                onEdited: view.dnsProblem = ""
            }
            Btn {
                text: Prefs.values.secureDns === "custom" && Prefs.values.secureDnsCustom === dnsAddress.text.trim() ? "In use" : "Use"
                enabled: text === "Use"
                onClicked: view.useDnsAddress(dnsAddress.text)
            }
        }
        Text {
            visible: view.dnsChoice === "custom" && view.dnsProblem !== ""
            Layout.fillWidth: true
            Layout.leftMargin: 34
            wrapMode: Text.WordWrap
            text: view.dnsProblem
            color: Theme.danger
            font.pixelSize: Theme.px(12)
        }
        // Whether it works, as far as Hermod can tell (SecureDns.check).
        Text {
            visible: Prefs.values.secureDns !== "" && SecureDns.state !== ""
            Layout.fillWidth: true
            Layout.leftMargin: 34
            wrapMode: Text.WordWrap
            text: {
                const strict = Prefs.values.secureDnsStrict
                const known = SecureDns.providers.find(p => p.id === Prefs.values.secureDns)
                const who = known ? known.name : "Your server"
                switch (SecureDns.state) {
                case "checking": return "Checking " + (known ? who : "your server") + "…"
                case "works": return who + " answers: it works."
                case "unusable": return strict ? who + " answers: it works."
                    : who + " answers, but not for www.gstatic.com, the name the web engine checks it with, so your network is asked instead. Let it answer for that name, or switch on the choice below."
                default: return who + " doesn't answer right now, so " + (strict ? "no site opens." : "your network is asked instead.")
                }
            }
            color: SecureDns.state === "silent" || SecureDns.state === "unusable" && !Prefs.values.secureDnsStrict ? Theme.danger : Theme.subtext
            font.pixelSize: Theme.px(12)
        }
        Toggle {
            visible: Prefs.values.secureDns !== ""
            text: "Never ask your network instead"
            checked: Prefs.values.secureDnsStrict
            onToggled: Prefs.values.secureDnsStrict = !Prefs.values.secureDnsStrict
        }
        Text {
            visible: Prefs.values.secureDns !== ""
            Layout.fillWidth: true
            Layout.leftMargin: 8
            wrapMode: Text.WordWrap
            text: Prefs.values.secureDnsStrict
                  ? "If the provider can't be reached, no site opens. Names that only your home network knows don't work. What Hermod fetches for itself, like ad blocking lists and the icon of a site you install as an app, is still looked up with your network."
                  : "The provider is asked first. Names it doesn't know, like those of your home network, and all names while it can't be reached, are looked up with your network."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }
        Toggle {
            text: "Warn about scam and malware sites"
            checked: Prefs.values.scamWarnings
            onToggled: Prefs.values.scamWarnings = !Prefs.values.scamWarnings
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            wrapMode: Text.WordWrap
            text: "Hermod downloads lists of known bad sites and checks them on this computer, so nobody is told which sites you open."
                  + (!Prefs.values.scamWarnings ? ""
                     : ScamCheck.sites > 0 ? " " + ScamCheck.sites.toLocaleString(Qt.locale(), "f", 0) + " sites, updated "
                                             + new Date(ScamCheck.updated).toLocaleString(Qt.locale(), Locale.ShortFormat) + "."
                     : ScamCheck.updating ? " Downloading them now…" : " There are no lists yet, so nothing is checked.")
                  + (Prefs.values.scamWarnings && ScamCheck.lastError !== "" ? " " + ScamCheck.lastError : "")
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }
        Toggle {
            text: "Block other sites' cookies"
            checked: Prefs.values.blockThirdPartyCookies
            onToggled: Prefs.values.blockThirdPartyCookies = !Prefs.values.blockThirdPartyCookies
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            wrapMode: Text.WordWrap
            text: "Other sites inside a page, mostly ads and trackers, can't keep cookies, so they can't follow you from site to site. If a sign-in or a video inside a page stops working, allow them for that site with the button at the left of the address bar."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }
        Toggle {
            text: "Take tracking out of links"
            checked: Prefs.values.cleanLinks
            onToggled: Prefs.values.cleanLinks = !Prefs.values.cleanLinks
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            wrapMode: Text.WordWrap
            text: "Parts of a link that only tell a site where you came from, like utm_source and fbclid, are taken out when you open or copy it. Hermod uses AdGuard's list of them"
                  + (!Prefs.values.cleanLinks ? "."
                     : AdBlock.linkRules > 0 ? " (" + AdBlock.linkRules.toLocaleString(Qt.locale(), "f", 0) + " rules, updated "
                                               + new Date(AdBlock.linksUpdated).toLocaleString(Qt.locale(), Locale.ShortFormat) + ")."
                     : AdBlock.updating ? ", downloading it now." : ", which isn't here yet.")
                  + " If a site doesn't work without them, switch it off there with the shield."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }
        Flow {
            id: keptLinks
            readonly property var sites: Prefs.values.keepLinksSites.split(",").filter(s => s !== "")
            visible: Prefs.values.cleanLinks && sites.length > 0
            Layout.fillWidth: true
            Layout.leftMargin: 8
            spacing: 6
            Text {
                text: "Links to these sites stay whole:"
                color: Theme.subtext
                font.pixelSize: Theme.px(12)
                height: 26
                verticalAlignment: Text.AlignVCenter
            }
            Repeater {
                model: keptLinks.sites
                delegate: Btn {
                    required property string modelData
                    text: modelData + "  ✕"
                    onClicked: view.browser.app.setKeepLinks(modelData, false)
                }
            }
        }
        Toggle {
            text: "Ask sites not to sell or share my data"
            checked: Prefs.values.gpc
            onToggled: Prefs.values.gpc = !Prefs.values.gpc
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            wrapMode: Text.WordWrap
            text: "Hermod sends Global Privacy Control with every visit. In some places, like California and Colorado, sites must follow it by law."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            Layout.topMargin: 6
            text: "Forget sites when you close them"
            color: Theme.text
            font.pixelSize: Theme.px(13)
        }
        Repeater {
            model: [{ id: "off", name: "Never" },
                    { id: "chosen", name: "Only the sites I choose" },
                    { id: "allBut", name: "Every site, except the ones I keep" }]
            delegate: Choice {
                required property var modelData
                text: modelData.name
                selected: Prefs.values.forgetSites === modelData.id
                onPicked: Prefs.values.forgetSites = modelData.id
            }
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            wrapMode: Text.WordWrap
            text: (Prefs.values.forgetSites === "off" ? "When you close the last tab of a site you chose, its cookies and what it stored on this computer go, so you're logged out of it."
                   : Prefs.values.forgetSites === "chosen" ? "When you close the last tab of one of these sites, its cookies and what it stored on this computer go, so you're logged out of it."
                   : "When you close the last tab of a site, its cookies and what it stored on this computer go, so you're logged out of it. Sites you've been to before go too, the next time you close a tab or start Hermod.")
                  + " Choose a site with the button at the left of the address bar. Also when Hermod closes, unless it opens the site's tabs again, and in private windows always."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }
        Flow {
            id: forgetList
            readonly property var sites: (Prefs.values.forgetSites === "allBut" ? Prefs.values.forgetKept : Prefs.values.forgetChosen)
                                         .split(",").filter(s => s !== "")
            visible: Prefs.values.forgetSites !== "off" && sites.length > 0
            Layout.fillWidth: true
            Layout.leftMargin: 8
            spacing: 6
            Text {
                text: Prefs.values.forgetSites === "allBut" ? "Kept:" : "Forgotten:"
                color: Theme.subtext
                font.pixelSize: Theme.px(12)
                height: 26
                verticalAlignment: Text.AlignVCenter
            }
            Repeater {
                model: forgetList.sites
                delegate: Btn {
                    required property string modelData
                    text: modelData + "  ✕"
                    onClicked: view.browser.app.setForgetsSite(modelData, Prefs.values.forgetSites === "allBut")
                }
            }
        }
        Flow {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            spacing: 8
            Btn {
                text: "Site permissions"
                onClicked: view.browser.panelPage = "permissions"
            }
            Btn {
                text: "Clear browsing data…"
                onClicked: view.browser.panelPage = "cleardata"
            }
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            wrapMode: Text.WordWrap
            text: "Sites must ask before they use your camera, microphone, location or notifications. Hermod remembers your answer for notifications, location and the clipboard (change it in Site permissions); the camera and microphone are asked for every time. Hermod's scam lists catch less than Firefox's check, so keep using Firefox for banking."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }

        Heading { text: "About" }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            Layout.bottomMargin: 4
            spacing: 14
            Text {
                text: "ᚼ"
                color: Theme.accent
                font.pixelSize: 40
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3
                Text {
                    text: "Hermod — Browser " + Backend.version
                    color: Theme.text
                    font.pixelSize: Theme.px(14)
                    font.weight: Font.DemiBold
                }
                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: "Named after the messenger of the gods, who rode between the nine worlds. Made for ValkyrieOS; the web engine is Qt WebEngine (Chromium)."
                    color: Theme.subtext
                    font.pixelSize: Theme.px(12)
                }
            }
        }
        RowLayout {
            Layout.leftMargin: 8
            Layout.bottomMargin: 12
            spacing: 8
            Btn {
                text: "Show the welcome again"
                visible: view.browser.ordinary
                onClicked: view.browser.app.showWelcome(view.browser)
            }
            Btn {
                text: "Report a problem…"
                onClicked: view.browser.panelPage = "report"
            }
        }
    }
}
