// The address bar: connection security, the address (or a search), a
// bookmark star, the zoom level, and suggestions from bookmarks and history.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Hermod

Rectangle {
    id: bar

    property var browser
    readonly property var tab: browser ? browser.currentTab : null
    // While HTTPS-only mode holds a page back, the http:// address asked for
    // (what loaded underneath is only an error page).
    readonly property string url: tab ? (tab.blockedUrl || tab.url) : ""
    readonly property string scheme: url.indexOf(":") > 0 ? url.substring(0, url.indexOf(":")) : ""
    readonly property string display: Backend.displayUrl(url)
    // Below the star, in the window: where the bookmark editor opens.
    function starPoint() {
        return starButton.mapToItem(null, starButton.width, starButton.height + 6)
    }
    readonly property bool bookmarked: {
        Store.bookmarksVersion
        return url !== "" && Store.isBookmarked(url)
    }
    readonly property string securityIcon: scheme === "https" ? "lock"
                                         : scheme === "http" ? "warning"
                                         : scheme === "file" ? "file"
                                         : "search"
    readonly property color securityColor: scheme === "http" ? Theme.warning : Theme.subtext
    property var suggestions: []
    property int highlighted: -1
    // A screen reader hears the suggestion picked with Up and Down.
    onHighlightedChanged: {
        const s = suggestions[highlighted]
        if (s)
            Accessible.announce((s.kind === "go" ? Backend.displayUrl(s.url) : s.text) + (s.kind === "bookmark" ? ", bookmark" : s.kind === "history" ? ", visited" : ""))
    }

    readonly property alias translateButton: translate

    readonly property bool editing: input.activeFocus
    function focusAndSelect() {
        input.forceActiveFocus()
        input.selectAll()
    }

    onDisplayChanged: if (!input.activeFocus) input.text = display
    onTabChanged: input.text = input.activeFocus ? Backend.editableUrl(url) : display

    function updateSuggestions(text) {
        const t = text.trim()
        if (t === "" || (tab && tab.isPrivate)) {
            suggestions = []
            popup.close()
            return
        }
        // A search shortcut comes first; the same words as an ordinary search
        // are right below it.
        const out = [{ kind: "go", text: t, url: Backend.inputToUrl(t, Prefs.searchTemplate()) }]
        const shortcut = Prefs.shortcutFor(t)
        if (shortcut)
            out.unshift({ kind: "shortcut", text: shortcut.query, url: shortcut.url, name: shortcut.name })
        for (const r of Store.suggestions(t, 6))
            out.push({ kind: r.bookmark ? "bookmark" : "history", text: r.title || r.url, url: r.url })
        suggestions = out
        highlighted = -1
        popup.open()
    }
    function accept() {
        if (highlighted >= 0 && highlighted < suggestions.length)
            browser.openUrl(suggestions[highlighted].url)
        else
            browser.navigate(input.text)
        popup.close()
    }

    implicitHeight: 34
    radius: 10
    color: input.activeFocus ? Theme.surface : Theme.alpha(Theme.text, 0.06)
    border.width: 1
    border.color: input.activeFocus ? Theme.accent : Theme.alpha(Theme.border, 0.8)
    Behavior on border.color { ColorAnimation { duration: Theme.animFast } }

    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.IBeamCursor
        onClicked: bar.focusAndSelect()
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 5
        anchors.rightMargin: 3
        spacing: 6

        Rectangle {
            implicitHeight: 26
            implicitWidth: securityRow.implicitWidth + 12
            radius: 7
            color: securityArea.containsMouse ? Theme.alpha(Theme.text, 0.09) : "transparent"
            Row {
                id: securityRow
                anchors.centerIn: parent
                spacing: 5
                Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    name: bar.securityIcon
                    size: 14
                    color: bar.securityColor
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: bar.scheme === "http"
                    text: "Not secure"
                    color: Theme.warning
                    font.pixelSize: Theme.px(12)
                }
            }
            Pressable {
                id: securityArea
                enabled: bar.url !== ""
                name: (bar.scheme === "http" ? "Not secure, " : "") + "Site information and permissions"
                onActivated: siteInfo.open()
            }
        }

        TextInput {
            id: input
            Layout.fillWidth: true
            Layout.fillHeight: true
            verticalAlignment: TextInput.AlignVCenter
            clip: true
            color: Theme.text
            selectionColor: Theme.alpha(Theme.accent, 0.45)
            selectedTextColor: Theme.text
            selectByMouse: true
            font.pixelSize: Theme.px(13)
            activeFocusOnTab: true
            Accessible.name: "Address and search"
            Accessible.description: "Search with " + Prefs.engine().name + " or type a web address"

            Text {
                anchors.fill: parent
                verticalAlignment: Text.AlignVCenter
                Accessible.ignored: true
                visible: input.text === ""
                text: "Search with " + Prefs.engine().name + " or type a web address"
                color: Theme.subtext
                elide: Text.ElideRight
                font: input.font
            }

            onActiveFocusChanged: {
                if (activeFocus) {
                    text = Backend.editableUrl(bar.url)
                    selectAll()
                } else {
                    popup.close()
                    text = bar.display
                }
            }
            onTextEdited: bar.updateSuggestions(text)
            onAccepted: bar.accept()
            Keys.onEscapePressed: {
                if (popup.opened) {
                    popup.close()
                } else {
                    text = Backend.editableUrl(bar.url)
                    selectAll()
                    if (bar.tab && !bar.tab.isNewTab)
                        bar.tab.view.forceActiveFocus()
                }
            }
            Keys.onDownPressed: if (popup.opened) bar.highlighted = Math.min(bar.highlighted + 1, bar.suggestions.length - 1)
            Keys.onUpPressed: if (popup.opened) bar.highlighted = Math.max(bar.highlighted - 1, -1)
        }

        // The tab's colour, whose logins it has; a click: another one.
        Rectangle {
            id: colourPill
            readonly property var info: bar.tab ? bar.tab.containerInfo : null
            readonly property color tint: Theme.groupColor(info ? info.color : "")
            visible: !!info
            implicitHeight: 22
            implicitWidth: Math.min(colourText.implicitWidth, 120) + 16
            radius: 11
            color: Theme.alpha(tint, colourArea.containsMouse ? 0.32 : 0.22)
            Text {
                id: colourText
                anchors.centerIn: parent
                width: Math.min(implicitWidth, 120)
                elide: Text.ElideRight
                textFormat: Text.PlainText
                text: colourPill.info ? colourPill.info.name : ""
                color: colourPill.tint
                font.pixelSize: Theme.px(11)
                font.weight: Font.DemiBold
            }
            Pressable {
                id: colourArea
                name: colourText.text + " tab, with logins of its own"
                description: "Reopen it in another colour"
                onActivated: {
                    const at = colourPill.mapToItem(null, 0, colourPill.height + 4)
                    bar.browser.showTabMenu(bar.tab, at.x, at.y)
                }
            }
            Tip { text: "A " + colourText.text + " tab: its logins are its own"; shown: colourArea.containsMouse }
        }

        Rectangle {
            visible: bar.tab ? Math.abs(bar.tab.view.zoomFactor - 1) > 0.01 : false
            implicitHeight: 24
            implicitWidth: zoomText.implicitWidth + 14
            radius: 7
            color: zoomArea.containsMouse ? Theme.alpha(Theme.text, 0.12) : Theme.alpha(Theme.text, 0.07)
            Text {
                id: zoomText
                anchors.centerIn: parent
                text: bar.tab ? Math.round(bar.tab.view.zoomFactor * 100) + "%" : ""
                color: Theme.subtext
                font.pixelSize: Theme.px(11)
            }
            Pressable {
                id: zoomArea
                name: "Zoomed to " + zoomText.text + ", back to 100%"
                onActivated: bar.browser.zoom(0)
            }
            Tip { text: KeyMap.tip("Back to 100%", "zoomReset"); shown: zoomArea.containsMouse }
        }

        IconButton {
            visible: bar.tab ? bar.tab.readerable || bar.tab.readerOpen : false
            implicitWidth: 28
            implicitHeight: 28
            icon: "book"
            iconColor: bar.tab && bar.tab.readerOpen ? Theme.accent : Theme.subtext
            tip: KeyMap.tip(bar.tab && bar.tab.readerOpen ? "Close reader view" : "Reader view", "reader")
            onClicked: bar.tab.toggleReader()
        }

        TranslateButton {
            id: translate
            browser: bar.browser
            implicitWidth: 28
            implicitHeight: 28
        }

        IconButton {
            visible: bar.tab ? bar.tab.hasVideo || bar.tab.inPip : false
            implicitWidth: 28
            implicitHeight: 28
            icon: "pip"
            iconColor: bar.tab && bar.tab.inPip ? Theme.accent : Theme.subtext
            tip: KeyMap.tip(bar.tab && bar.tab.inPip ? "Bring the video back" : "Picture-in-picture", "pip")
            onClicked: bar.browser.togglePip()
        }

        // A page with a login form Hermod has logins for, or a field for a new password.
        IconButton {
            id: keyButton
            visible: bar.tab ? bar.tab.hasPasswords && (bar.width > 240 || bar.tab.logins.length > 0) : false
            implicitWidth: 28
            implicitHeight: 28
            icon: "key"
            iconColor: Theme.accent
            tip: bar.tab && (bar.tab.logins.length > 0 || bar.tab.suggestions.length > 0) ? "Fill in a saved password" : "Passwords for this page"
            onClicked: {
                const p = mapToItem(null, 0, height + 6)
                bar.tab.showLogins(p.x - 200, p.y)
            }
        }

        IconButton {
            id: starButton
            visible: bar.tab ? !bar.tab.isNewTab : false
            implicitWidth: 28
            implicitHeight: 28
            icon: "star"
            filled: bar.bookmarked
            iconColor: bar.bookmarked ? Theme.accent : Theme.subtext
            tip: KeyMap.tip(bar.bookmarked ? "Edit the bookmark" : "Bookmark this page", "bookmark")
            onClicked: bar.browser.bookmarkPage()
        }
    }

    Popup {
        id: popup
        y: bar.height + 6
        width: bar.width
        padding: 6
        focus: false
        closePolicy: Popup.CloseOnPressOutsideParent

        background: Rectangle {
            color: Theme.surface
            radius: 12
            border.color: Theme.border
        }
        contentItem: Column {
            spacing: 2
            Repeater {
                model: bar.suggestions
                delegate: Rectangle {
                    readonly property bool isSearch: modelData.kind === "go" && Prefs.isSearchUrl(modelData.url)
                    width: popup.availableWidth
                    height: 34
                    radius: 8
                    color: index === bar.highlighted ? Theme.alpha(Theme.accent, 0.22)
                         : rowArea.containsMouse ? Theme.alpha(Theme.text, 0.07) : "transparent"

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 10
                        Icon {
                            name: modelData.kind === "bookmark" ? "star" : modelData.kind === "history" ? "history"
                                : parent.parent.isSearch || modelData.kind === "shortcut" ? "search" : "globe"
                            filled: modelData.kind === "bookmark"
                            size: 14
                            color: modelData.kind === "bookmark" ? Theme.accent : Theme.subtext
                        }
                        Text {
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            text: modelData.kind !== "go" ? modelData.text
                                : parent.parent.isSearch ? modelData.text : Backend.displayUrl(modelData.url)
                            color: Theme.text
                            font.pixelSize: Theme.px(13)
                        }
                        Text {
                            Layout.maximumWidth: popup.availableWidth * 0.45
                            elide: Text.ElideRight
                            text: modelData.kind === "shortcut" ? "Search " + modelData.name
                                : modelData.kind !== "go" ? Backend.displayUrl(modelData.url)
                                : parent.parent.isSearch ? "Search with " + Prefs.engine().name : "Go to the site"
                            color: Theme.subtext
                            font.pixelSize: Theme.px(11)
                        }
                    }
                    MouseArea {
                        id: rowArea
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: {
                            bar.browser.openUrl(modelData.url)
                            popup.close()
                        }
                    }
                }
            }
        }
    }

    Popup {
        id: siteInfo
        property PopupFocus popupFocus: PopupFocus { popup: siteInfo }
        y: bar.height + 6
        width: 340
        padding: 16

        background: Rectangle {
            color: Theme.surface
            radius: 12
            border.color: Theme.border
        }
        contentItem: ColumnLayout {
            spacing: 8
            RowLayout {
                spacing: 8
                Icon { name: bar.securityIcon; size: 16; color: bar.securityColor }
                Text {
                    Layout.fillWidth: true
                    text: bar.scheme === "https" ? "The connection is secure"
                        : bar.scheme === "http" ? "The connection is not secure"
                        : bar.scheme === "file" ? "A file on this computer"
                        : "A page of Hermod"
                    color: Theme.text
                    font.pixelSize: Theme.px(14)
                    font.weight: Font.DemiBold
                }
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: Theme.subtext
                font.pixelSize: Theme.px(12)
                text: bar.scheme === "https"
                      ? "What you send to " + Backend.siteName(bar.url) + " is encrypted on its way, so others on the network can't read it."
                      : bar.scheme === "http"
                        ? "Don't type passwords or card numbers here: others on the network could read or change what you send to " + Backend.siteName(bar.url) + "."
                        : Backend.displayUrl(bar.url)
            }

            // ---- this site: dark mode, other sites' cookies, its data
            readonly property bool isWeb: bar.scheme === "https" || bar.scheme === "http"
            Rectangle {
                visible: parent.isWeb
                Layout.fillWidth: true
                Layout.topMargin: 4
                implicitHeight: 1
                color: Theme.alpha(Theme.border, 0.9)
            }
            RowLayout {
                visible: parent.isWeb
                Layout.fillWidth: true
                spacing: 10
                Icon { name: "moon"; size: 15; color: Theme.subtext }
                Text {
                    Layout.fillWidth: true
                    text: "Dark mode on this site"
                    color: Theme.text
                    font.pixelSize: Theme.px(13)
                }
                ToggleSwitch {
                    name: "Dark mode on this site"
                    checked: bar.tab ? bar.tab.darkMode : false
                    onToggled: bar.browser.toggleSiteDark()
                }
            }
            RowLayout {
                id: autoplayRow
                readonly property bool allowedHere: bar.browser && bar.tab
                    ? bar.browser.app.autoplayAllowed(Backend.host(bar.url), bar.tab.isPrivate) : false
                visible: parent.isWeb && Prefs.values.blockAutoplay
                Layout.fillWidth: true
                spacing: 10
                Icon { name: "play"; size: 15; color: Theme.subtext }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    Text {
                        Layout.fillWidth: true
                        text: "Let videos start by themselves"
                        color: Theme.text
                        font.pixelSize: Theme.px(13)
                    }
                    Text {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: "With sound, on " + Backend.siteName(SiteData.siteOf(Backend.host(bar.url)))
                        color: Theme.subtext
                        font.pixelSize: Theme.px(11)
                    }
                }
                ToggleSwitch {
                    name: "Let videos start with sound on " + Backend.siteName(SiteData.siteOf(Backend.host(bar.url)))
                    checked: autoplayRow.allowedHere
                    onToggled: {
                        const t = bar.tab, on = !autoplayRow.allowedHere
                        bar.browser.app.setAutoplayAllowed(Backend.host(bar.url), on, t.isPrivate)
                        if (on)
                            bar.browser.showNotice("Videos can start by themselves from the next page on", "Reload this one",
                                                   () => t.view.reload())
                    }
                }
            }
            RowLayout {
                id: cookieRow
                readonly property bool allowedHere: {
                    Prefs.values.thirdPartyCookieSites
                    return bar.browser ? bar.browser.app.thirdPartyAllowed(Backend.host(bar.url)) : false
                }
                visible: parent.isWeb && Prefs.values.blockThirdPartyCookies
                Layout.fillWidth: true
                spacing: 10
                Icon { name: "shield"; size: 15; color: Theme.subtext }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    Text {
                        Layout.fillWidth: true
                        text: "Block other sites' cookies here"
                        color: Theme.text
                        font.pixelSize: Theme.px(13)
                    }
                    Text {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: cookieRow.allowedHere ? "Allowed on " + Backend.siteName(SiteData.siteOf(Backend.host(bar.url))) + ": turn it back on if you don't need it"
                                                    : "If a sign-in or a video inside this page doesn't work, turn this off"
                        color: Theme.subtext
                        font.pixelSize: Theme.px(11)
                    }
                }
                ToggleSwitch {
                    name: "Block other sites' cookies on " + Backend.siteName(SiteData.siteOf(Backend.host(bar.url)))
                    checked: !cookieRow.allowedHere
                    onToggled: bar.browser.app.setThirdPartyAllowed(Backend.host(bar.url), !cookieRow.allowedHere)
                }
            }
            RowLayout {
                id: forgetRow
                readonly property string site: SiteData.siteOf(Backend.host(bar.url))
                readonly property bool on: {
                    Prefs.values.forgetSites
                    Prefs.values.forgetChosen
                    Prefs.values.forgetKept
                    return bar.browser ? bar.browser.app.forgetsSite(Backend.host(bar.url)) : false
                }
                visible: parent.isWeb && bar.tab && !bar.tab.isPrivate
                Layout.fillWidth: true
                spacing: 10
                Icon { name: "history"; size: 15; color: Theme.subtext }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    Text {
                        Layout.fillWidth: true
                        text: "Forget this site when I close it"
                        color: Theme.text
                        font.pixelSize: Theme.px(13)
                    }
                    Text {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: forgetRow.on ? "When its last tab closes, the cookies and data of " + forgetRow.site + " go, and you're logged out"
                                           : "Logins and data of " + forgetRow.site + " stay, as usual"
                        color: Theme.subtext
                        font.pixelSize: Theme.px(11)
                    }
                }
                ToggleSwitch {
                    name: "Forget " + forgetRow.site + " when I close it"
                    checked: forgetRow.on
                    onToggled: bar.browser.app.setForgetsSite(Backend.host(bar.url), !forgetRow.on)
                }
            }
            // Sites that always open in a colour (Main.containerSites).
            ColumnLayout {
                id: colourChoice
                readonly property string site: SiteData.siteOf(Backend.host(bar.url))
                readonly property string chosen: {
                    Prefs.values.containerSites
                    return bar.browser ? bar.browser.app.containerForHost(Backend.host(bar.url)) : ""
                }
                visible: parent.isWeb && bar.tab && !bar.tab.isPrivate && !bar.browser.siteApp && site !== ""
                         && bar.browser.app.containers.length > 0
                Layout.fillWidth: true
                spacing: 6
                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: "Always open " + colourChoice.site + " in"
                    color: Theme.text
                    font.pixelSize: Theme.px(13)
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: 6
                    Repeater {
                        model: [{ id: "", name: "Any tab", color: "" }].concat(bar.browser ? bar.browser.app.containers : [])
                        delegate: Rectangle {
                            id: colourOption
                            required property var modelData
                            readonly property bool chosen: colourChoice.chosen === modelData.id
                            readonly property color tint: modelData.id === "" ? Theme.subtext : Theme.groupColor(modelData.color)
                            width: optionText.implicitWidth + 18
                            height: 26
                            radius: 13
                            color: chosen ? Theme.alpha(tint, 0.28) : optionArea.containsMouse ? Theme.alpha(Theme.text, 0.08) : "transparent"
                            border.width: 1
                            border.color: chosen ? tint : Theme.alpha(Theme.border, 0.9)
                            Text {
                                id: optionText
                                anchors.centerIn: parent
                                textFormat: Text.PlainText
                                text: colourOption.modelData.name
                                color: colourOption.chosen ? colourOption.tint : Theme.text
                                font.pixelSize: Theme.px(12)
                            }
                            Pressable {
                                id: optionArea
                                role: Accessible.RadioButton
                                checkable: true
                                checked: colourOption.chosen
                                name: colourOption.modelData.id === "" ? "Any tab" : colourOption.modelData.name + " tabs"
                                onActivated: {
                                    const app = bar.browser.app
                                    app.setContainerForHost(bar.url, colourOption.modelData.id)
                                    // This tab too, if it isn't in that colour.
                                    if (colourOption.modelData.id !== "" && bar.tab.container !== colourOption.modelData.id)
                                        bar.browser.reopenInContainer(bar.tab, colourOption.modelData.id, "", true)
                                }
                            }
                        }
                    }
                }
                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: colourChoice.chosen === "" ? "Opened in a tab without a colour, it stays there."
                          : "Opened in a tab without a colour, it moves to a " + (bar.browser.app.containerOf(colourChoice.chosen) || { name: "" }).name + " tab, with that colour's logins."
                    color: Theme.subtext
                    font.pixelSize: Theme.px(11)
                }
            }
            Btn {
                visible: parent.isWeb
                Layout.topMargin: 2
                danger: true
                text: "Clear cookies and site data"
                onClicked: {
                    siteInfo.close()
                    bar.browser.clearSiteData()
                }
            }
        }
    }
}
