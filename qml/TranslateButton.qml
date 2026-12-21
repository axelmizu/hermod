// The address bar's translation button, for a page in another language: from
// what to what, what it takes, and whether to do it always or never again.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Hermod

IconButton {
    id: button

    property var browser
    readonly property var tab: browser ? browser.currentTab : null
    readonly property var page: tab ? tab.translation : null
    readonly property bool active: page ? page.active : false
    readonly property bool fetching: page ? page.stage === "fetching" : false
    property string from: ""
    property string to: ""

    function openPopup() {
        if (!page || !page.possible)
            return
        const into = Prefs.translateInto()
        from = page.active || fetching ? page.from : page.language === into ? "" : page.language
        to = page.active || fetching ? page.to : into
        popup.open()
    }

    visible: page ? page.offer || popup.opened : false
    icon: "translate"
    iconColor: active ? Theme.accent : Theme.subtext
    checked: popup.opened
    tip: popup.opened ? "" : fetching ? "Getting a language…" : active ? "Translated from " + Translator.name(page.from)
        : page && page.language !== "" ? "Translate from " + Translator.name(page.language) : "Translate this page"
    onClicked: popup.opened ? popup.close() : openPopup()
    onTabChanged: popup.close()

    Connections {
        target: button.page
        // Found out, or fetched, while it's open.
        function onLanguageChanged() { if (popup.opened && button.from === "") button.from = button.page.language }
        function onActiveChanged() { if (button.page.active && popup.opened) popup.close() }
    }

    Popup {
        id: popup
        property PopupFocus popupFocus: PopupFocus { popup: popup }
        y: button.height + 6
        x: button.width - width
        width: 330
        padding: 16
        background: Rectangle {
            color: Theme.surface
            radius: 12
            border.color: Theme.border
        }
        contentItem: ColumnLayout {
            spacing: 12

            RowLayout {
                spacing: 10
                Icon { name: "translate"; size: 20; color: Theme.accent }
                Text {
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    text: button.active ? "This page is translated" : "Translate this page"
                    color: Theme.text
                    font.pixelSize: Theme.px(15)
                    font.weight: Font.DemiBold
                }
            }
            RowLayout {
                enabled: !button.fetching
                opacity: enabled ? 1 : 0.5
                spacing: 8
                LanguagePicker {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    placeholder: "From…"
                    code: button.from
                    onPicked: code => button.from = code
                }
                Icon { name: "forward"; size: 13; color: Theme.subtext }
                LanguagePicker {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    code: button.to
                    onPicked: code => button.to = code
                }
            }
            Text {
                visible: !!button.page && button.page.problem !== ""
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: button.page ? button.page.problem : ""
                color: Theme.danger
                font.pixelSize: Theme.px(12)
            }
            TranslateNeeds {
                Layout.fillWidth: true
                from: button.from
                to: button.to
                fetching: button.fetching
            }
            RowLayout {
                spacing: 8
                Btn {
                    // Translated already, unless other languages were picked.
                    readonly property bool same: button.active && button.page.from === button.from && button.page.to === button.to
                    visible: !button.fetching && !same
                    Layout.fillWidth: true
                    primary: true
                    text: "Translate"
                    enabled: button.from !== "" && button.from !== button.to
                    onClicked: button.page.start(button.from, button.to)
                }
                Btn {
                    visible: button.active || button.fetching
                    Layout.fillWidth: true
                    text: button.fetching ? "Cancel" : "Show original"
                    onClicked: {
                        button.page.showOriginal()
                        if (!button.fetching)
                            popup.close()
                    }
                }
            }

            ColumnLayout {
                id: choices
                readonly property string language: button.page ? button.page.active ? button.page.from : button.page.language : ""
                visible: language !== "" && Translator.knows(language) && language !== Prefs.translateInto()
                spacing: 10
                Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.alpha(Theme.border, 0.9) }
                Repeater {
                    model: [
                        { list: "translateAlways", other: "translateNever", text: "Always translate " },
                        { list: "translateNever", other: "translateAlways", text: "Don't offer it for " }
                    ]
                    delegate: RowLayout {
                        id: choice
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 10
                        Text {
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            text: choice.modelData.text + Translator.name(choices.language)
                            color: Theme.text
                            font.pixelSize: Theme.px(13)
                        }
                        ToggleSwitch {
                            name: choice.modelData.text + Translator.name(choices.language)
                            checked: Prefs.listed(choice.modelData.list, choices.language)
                            onToggled: {
                                const on = !checked
                                Prefs.setListed(choice.modelData.list, choices.language, on)
                                if (on)
                                    Prefs.setListed(choice.modelData.other, choices.language, false)
                            }
                        }
                    }
                }
            }
        }
    }
}
