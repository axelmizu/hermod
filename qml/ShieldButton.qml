// The ad blocking button on the toolbar: a shield with how many ads and
// trackers were blocked on this page; click for the on/off switches.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Hermod

IconButton {
    id: shield

    property var browser
    property string url
    readonly property bool isWeb: /^https?:/.test(url)
    readonly property string host: Backend.host(url)
    readonly property bool siteAllowed: {
        AdBlock.allowedSites
        return isWeb && AdBlock.isSiteAllowed(url)
    }
    readonly property bool active: AdBlock.enabled && !siteAllowed
    readonly property int count: {
        AdBlock.countsVersion
        return isWeb ? AdBlock.blockedCount(url) : 0
    }

    function openPopup() { popup.open() }
    // "a", "a and b", "a, b and c"
    function inWords(list) {
        return list.length < 2 ? list.join("") : list.slice(0, -1).join(", ") + " and " + list[list.length - 1]
    }

    icon: "shield"
    filled: shield.active
    iconColor: shield.active ? Theme.accent : Theme.subtext
    checked: popup.opened
    tip: popup.opened ? "" : !AdBlock.enabled ? "Ad blocking is off"
        : shield.siteAllowed ? "Ad blocking is off on this site"
        : !shield.isWeb ? "Ad blocking is on"
        : shield.count + (shield.count === 1 ? " ad or tracker blocked" : " ads and trackers blocked")
    onClicked: popup.opened ? popup.close() : popup.open()

    // How many were blocked on this page
    Rectangle {
        visible: shield.active && shield.count > 0
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.rightMargin: -1
        anchors.bottomMargin: 1
        height: 14
        width: Math.max(14, badgeText.implicitWidth + 7)
        radius: 7
        color: Theme.accent
        Text {
            id: badgeText
            anchors.centerIn: parent
            text: shield.count > 99 ? "99+" : shield.count
            color: Theme.accentInk
            font.pixelSize: 9
            font.weight: Font.Bold
        }
    }

    Popup {
        id: popup
        property PopupFocus popupFocus: PopupFocus { popup: popup }
        y: shield.height + 6
        x: shield.width - width // right edge lined up with the button
        width: 320
        padding: 16

        background: Rectangle {
            color: Theme.surface
            radius: 12
            border.color: Theme.border
        }

        contentItem: ColumnLayout {
            spacing: 12

            // The main switch: every site
            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                Icon { name: "shield"; size: 20; filled: AdBlock.enabled; color: AdBlock.enabled ? Theme.accent : Theme.subtext }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    Text {
                        Layout.fillWidth: true
                        text: "Ad blocking"
                        color: Theme.text
                        font.pixelSize: Theme.px(15)
                        font.weight: Font.DemiBold
                    }
                    Text {
                        text: AdBlock.enabled ? "On for every site" : "Off for every site"
                        color: Theme.subtext
                        font.pixelSize: Theme.px(11)
                    }
                }
                ToggleSwitch {
                    name: "Ad blocking on every site"
                    checked: AdBlock.enabled
                    onToggled: {
                        AdBlock.enabled = !AdBlock.enabled
                        if (shield.isWeb && shield.browser && shield.browser.view)
                            shield.browser.view.reload()
                    }
                }
            }

            // This page
            ColumnLayout {
                visible: AdBlock.enabled && shield.isWeb
                spacing: 12

                Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.alpha(Theme.border, 0.9) }

                RowLayout {
                    spacing: 10
                    Text {
                        text: shield.siteAllowed ? "–" : shield.count
                        color: shield.siteAllowed ? Theme.subtext : Theme.accent
                        font.pixelSize: 30
                        font.weight: Font.Light
                    }
                    Text {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        color: Theme.subtext
                        font.pixelSize: Theme.px(12)
                        text: shield.siteAllowed ? "Nothing is blocked on this site, as you asked."
                            : !AdBlock.ready ? (AdBlock.updating ? "Getting AdGuard's filter lists…" : "The filter lists aren't ready yet.")
                            : (shield.count === 1 ? "ad or tracker" : "ads and trackers") + " blocked on this page"
                    }
                }

                RowLayout {
                    spacing: 10
                    Text {
                        Layout.fillWidth: true
                        elide: Text.ElideMiddle
                        text: "Block ads on " + shield.host
                        color: Theme.text
                        font.pixelSize: Theme.px(13)
                    }
                    ToggleSwitch {
                        name: "Block ads on " + shield.host
                        checked: !shield.siteAllowed
                        onToggled: {
                            AdBlock.setSiteAllowed(shield.url, !shield.siteAllowed)
                            if (shield.browser && shield.browser.view)
                                shield.browser.view.reload()
                        }
                    }
                }
                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: "Switch it off if this site doesn't work properly or asks you to turn off your ad blocker."
                    color: Theme.subtext
                    font.pixelSize: Theme.px(11)
                }
            }

            // Tracking taken out of links (Prefs.cleanLinks, AdBlock.cleanLink):
            // links to this site can be left whole, if it needs them.
            ColumnLayout {
                id: linksPart
                visible: Prefs.values.cleanLinks && shield.isWeb
                spacing: 8
                readonly property string site: SiteData.siteOf(shield.host)
                readonly property bool kept: {
                    Prefs.values.keepLinksSites
                    return shield.browser ? shield.browser.app.keepsLinks(shield.host) : false
                }
                readonly property var removed: {
                    popup.opened
                    return AdBlock.removedFrom(shield.url)
                }

                Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.alpha(Theme.border, 0.9) }

                RowLayout {
                    spacing: 10
                    Text {
                        Layout.fillWidth: true
                        elide: Text.ElideMiddle
                        text: "Take tracking out of links to " + linksPart.site
                        color: Theme.text
                        font.pixelSize: Theme.px(13)
                    }
                    ToggleSwitch {
                        name: "Take tracking out of links to " + linksPart.site
                        checked: !linksPart.kept
                        onToggled: {
                            const keep = !linksPart.kept
                            const original = AdBlock.originalOf(shield.url)
                            shield.browser.app.setKeepLinks(shield.host, keep)
                            if (Backend.debugConsole())
                                console.log("[links] links to", linksPart.site, keep ? "kept whole" : "cleaned", "original:", original)
                            // The page again, as the link had it, or without its tracking.
                            if (!shield.browser || !shield.browser.view)
                                return
                            if (keep && original !== "")
                                shield.browser.view.url = original
                            else if (!keep)
                                shield.browser.view.reload()
                        }
                    }
                }
                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: linksPart.kept ? "Links to " + linksPart.site + " open with their whole address, as you asked."
                        : linksPart.removed.length > 0 ? "Took " + shield.inWords(linksPart.removed) + " out of this page's address. If the page doesn't work without " + (linksPart.removed.length > 1 ? "them" : "it") + ", switch this off."
                        : "Parts of a link that only tell a site where you came from, like utm_source, are taken out when you open or copy it."
                    color: Theme.subtext
                    font.pixelSize: Theme.px(11)
                }
            }

            // Parts of this site the user hid (AdBlock.hide, HideBar).
            ColumnLayout {
                id: hiddenPart
                visible: shield.isWeb
                spacing: 8
                readonly property var here: {
                    AdBlock.hidden
                    popup.opened
                    return AdBlock.hiddenOn(shield.url)
                }
                readonly property bool canPick: shield.browser && shield.browser.currentTab && !shield.browser.currentTab.isPrivate

                Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.alpha(Theme.border, 0.9) }

                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: hiddenPart.here.length === 0 ? "Something annoying on this page? Hide it yourself, and it stays hidden on this site."
                        : "You hid " + (hiddenPart.here.length === 1 ? "one part" : hiddenPart.here.length + " parts") + " of this site:"
                    color: Theme.subtext
                    font.pixelSize: Theme.px(11)
                }
                Repeater {
                    model: hiddenPart.here
                    delegate: RowLayout {
                        id: hiddenRow
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 8
                        Text {
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                            text: hiddenRow.modelData.label || hiddenRow.modelData.selector
                            color: Theme.text
                            font.pixelSize: Theme.px(12)
                        }
                        Btn {
                            text: "Show"
                            onClicked: AdBlock.unhide(hiddenRow.modelData.site, hiddenRow.modelData.selector)
                        }
                    }
                }
                Btn {
                    visible: hiddenPart.canPick
                    Layout.fillWidth: true
                    text: "Hide part of this page…"
                    onClicked: {
                        popup.close()
                        shield.browser.hidePart("")
                    }
                }
            }

            Btn {
                Layout.fillWidth: true
                text: "Ad blocking settings"
                onClicked: {
                    popup.close()
                    shield.browser.panelPage = "adblock"
                }
            }
        }
    }
}
