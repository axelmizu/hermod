// The Ad blocking panel: on/off, AdGuard's filter lists, sites where it's off.
import QtQuick
import QtQuick.Layouts
import Hermod

Flickable {
    id: view

    property var browser

    component Heading: Text {
        Layout.fillWidth: true
        Layout.topMargin: 10
        color: Theme.subtext
        font.pixelSize: Theme.px(11)
        font.weight: Font.DemiBold
        font.capitalization: Font.AllUppercase
        font.letterSpacing: 1
    }

    function when(ms) {
        if (!ms)
            return "never"
        const d = new Date(ms)
        const now = new Date()
        const time = Qt.formatTime(d, Theme.clock24h ? "HH:mm" : "h:mm AP")
        if (d.toDateString() === now.toDateString())
            return "today at " + time
        return Qt.formatDate(d, "MMM d") + " at " + time
    }
    readonly property real lastUpdated: {
        let latest = 0
        for (const l of AdBlock.lists)
            if (l.enabled && l.updated > latest)
                latest = l.updated
        return latest
    }

    clip: true
    contentHeight: column.implicitHeight
    boundsBehavior: Flickable.StopAtBounds

    ColumnLayout {
        id: column
        width: view.width
        spacing: 6

        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Icon { name: "shield"; size: 26; filled: AdBlock.enabled; color: AdBlock.enabled ? Theme.accent : Theme.subtext }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    text: "Block ads and trackers"
                    color: Theme.text
                    font.pixelSize: Theme.px(14)
                    font.weight: Font.DemiBold
                }
                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    color: AdBlock.lastError !== "" ? Theme.danger : Theme.subtext
                    font.pixelSize: Theme.px(12)
                    text: AdBlock.updating ? "Downloading AdGuard's filter lists…"
                        : AdBlock.lastError !== "" ? AdBlock.lastError
                        : AdBlock.ready ? (AdBlock.networkRules + AdBlock.hidingRules).toLocaleString(Qt.locale(), "f", 0) + " rules · updated " + view.when(view.lastUpdated)
                        : "No filter lists yet."
                }
            }
            ToggleSwitch {
                name: "Ad blocking"
                checked: AdBlock.enabled
                onToggled: AdBlock.enabled = !AdBlock.enabled
            }
        }
        Btn {
            Layout.topMargin: 4
            text: AdBlock.updating ? "Updating…" : "Update the lists now"
            enabled: !AdBlock.updating
            onClicked: AdBlock.updateNow()
        }

        Heading { text: "Filter lists" }
        Repeater {
            model: AdBlock.lists
            delegate: Rectangle {
                Layout.fillWidth: true
                implicitHeight: listRow.implicitHeight + 16
                radius: 8
                color: listArea.containsMouse ? Theme.alpha(Theme.text, 0.05) : "transparent"
                Pressable {
                    id: listArea
                    role: Accessible.CheckBox
                    checkable: true
                    checked: modelData.enabled
                    name: modelData.name || modelData.id
                    onActivated: AdBlock.setListEnabled(modelData.id, !modelData.enabled)
                }
                RowLayout {
                    id: listRow
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    spacing: 10
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1
                        Text {
                            Layout.fillWidth: true
                            text: modelData.name
                            color: Theme.text
                            font.pixelSize: Theme.px(13)
                        }
                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: modelData.description
                                  + (modelData.enabled && modelData.rules > 0 ? " " + modelData.rules.toLocaleString(Qt.locale(), "f", 0) + " rules." : "")
                            color: Theme.subtext
                            font.pixelSize: Theme.px(11)
                        }
                    }
                    ToggleSwitch {
                        focusable: false
                        checked: modelData.enabled
                        onToggled: AdBlock.setListEnabled(modelData.id, !modelData.enabled)
                    }
                }
            }
        }

        Heading { text: "Sites where ad blocking is off" }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            visible: AdBlock.allowedSites.length === 0
            wrapMode: Text.WordWrap
            text: "None. To switch it off for a site, use the shield in the address bar."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }
        Repeater {
            model: AdBlock.allowedSites
            delegate: RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 8
                spacing: 8
                Icon { name: "globe"; size: 15; color: Theme.subtext }
                Text {
                    Layout.fillWidth: true
                    text: modelData
                    elide: Text.ElideRight
                    color: Theme.text
                    font.pixelSize: Theme.px(13)
                }
                IconButton {
                    implicitWidth: 26
                    implicitHeight: 26
                    icon: "close"
                    iconSize: 11
                    tip: "Block ads on " + modelData + " again"
                    onClicked: AdBlock.setSiteAllowed(modelData, false)
                }
            }
        }

        Heading { text: "Parts of pages you hid" }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            visible: AdBlock.hidden.length === 0
            wrapMode: Text.WordWrap
            text: "None. To hide something on a page, right-click it and choose “Hide this part of the page”, or use the shield in the address bar."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }
        Repeater {
            model: AdBlock.hidden
            delegate: RowLayout {
                id: hiddenRow
                required property var modelData
                Layout.fillWidth: true
                Layout.leftMargin: 8
                spacing: 8
                Icon { name: "eye-off"; size: 15; color: Theme.subtext }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    Text {
                        Layout.fillWidth: true
                        text: hiddenRow.modelData.label || hiddenRow.modelData.selector
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: Theme.text
                        font.pixelSize: Theme.px(13)
                    }
                    Text {
                        Layout.fillWidth: true
                        text: hiddenRow.modelData.site + " · " + hiddenRow.modelData.selector
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: Theme.subtext
                        font.pixelSize: Theme.px(11)
                    }
                }
                Btn {
                    text: "Show again"
                    onClicked: AdBlock.unhide(hiddenRow.modelData.site, hiddenRow.modelData.selector)
                }
            }
        }

        Text {
            Layout.fillWidth: true
            Layout.topMargin: 14
            Layout.bottomMargin: 12
            wrapMode: Text.WordWrap
            text: "Filter lists by AdGuard (adguard.com), under the GPL-3.0 licence, updated every few days. Hermod uses their blocking and hiding rules, but not the scripts some rules need, so it can't stop ads inside YouTube videos."
            color: Theme.subtext
            font.pixelSize: Theme.px(11)
        }
    }
}
