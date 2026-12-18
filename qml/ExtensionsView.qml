// The Extensions panel: install from a file, switch on and off, options,
// remove.
import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts
import Hermod

ColumnLayout {
    id: view

    property var browser
    readonly property var app: browser ? browser.app : null
    property string confirmRemove: ""

    spacing: 10

    Text {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        text: "Extensions can see and change every page you visit. Only install ones you trust. Many Chrome extensions only partly work in Hermod."
        color: Theme.subtext
        font.pixelSize: Theme.px(12)
    }

    Btn {
        Layout.fillWidth: true
        primary: true
        text: "Get extensions from the Chrome Web Store"
        onClicked: view.browser.newTab(view.app.chromeWebStoreUrl)
    }
    Text {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        text: "On an extension's page in the store, use the \u201cAdd to Hermod\u201d bar at the bottom."
        color: Theme.subtext
        font.pixelSize: Theme.px(11)
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Btn {
            Layout.fillWidth: true
            enabled: view.app && view.app.extensionManager !== null && !view.app.extensionInstalling
            text: view.app && view.app.extensionInstalling ? "Installing…" : "Install from a file…"
            onClicked: fileDialog.open()
        }
        Btn {
            text: "From a folder…"
            enabled: view.app && view.app.extensionManager !== null && !view.app.extensionInstalling
            onClicked: folderDialog.open()
        }
    }

    ListView {
        id: list
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        spacing: 8
        model: view.app ? view.app.extensions : []

        delegate: Rectangle {
            width: list.width
            height: column.implicitHeight + 24
            radius: 10
            color: Theme.alpha(Theme.text, 0.05)

            ColumnLayout {
                id: column
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 12
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    Item {
                        implicitWidth: 28
                        implicitHeight: 28
                        Image {
                            anchors.fill: parent
                            source: modelData.icon
                            sourceSize: Qt.size(56, 56)
                            smooth: true
                            opacity: modelData.enabled ? 1 : 0.45
                            visible: status === Image.Ready
                        }
                        Icon {
                            anchors.centerIn: parent
                            name: "puzzle"
                            size: 20
                            visible: modelData.icon === ""
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1
                        Text {
                            Layout.fillWidth: true
                            text: modelData.name
                            elide: Text.ElideRight
                            color: Theme.text
                            font.pixelSize: Theme.px(13)
                            font.weight: Font.DemiBold
                        }
                        Text {
                            Layout.fillWidth: true
                            text: (modelData.version ? "Version " + modelData.version + " · " : "") + (modelData.enabled ? "On" : "Off")
                            color: modelData.enabled ? Theme.success : Theme.subtext
                            font.pixelSize: Theme.px(11)
                        }
                    }
                    ToggleSwitch {
                        checked: modelData.enabled
                        onToggled: view.app.setExtensionEnabled(modelData, !modelData.enabled)
                    }
                }
                Text {
                    Layout.fillWidth: true
                    visible: text !== ""
                    text: modelData.description
                    wrapMode: Text.WordWrap
                    maximumLineCount: 3
                    elide: Text.ElideRight
                    color: Theme.subtext
                    font.pixelSize: Theme.px(12)
                }
                Rectangle {
                    Layout.fillWidth: true
                    visible: modelData.usesBlockingRules
                    implicitHeight: warnRow.implicitHeight + 16
                    radius: 8
                    color: Theme.alpha(Theme.warning, 0.12)
                    border.color: Theme.alpha(Theme.warning, 0.45)
                    RowLayout {
                        id: warnRow
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 8
                        Icon {
                            Layout.alignment: Qt.AlignTop
                            name: "warning"
                            size: 15
                            color: Theme.warning
                        }
                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: "This extension blocks ads with a Chrome feature that Hermod's web engine can't run yet, so it won't block anything here, and it may make Hermod close unexpectedly."
                            color: Theme.text
                            font.pixelSize: Theme.px(12)
                        }
                    }
                }
                Text {
                    Layout.fillWidth: true
                    visible: modelData.error !== ""
                    text: modelData.error
                    wrapMode: Text.WordWrap
                    color: Theme.danger
                    font.pixelSize: Theme.px(12)
                }
                RowLayout {
                    spacing: 8
                    Btn {
                        visible: modelData.optionsUrl !== ""
                        enabled: modelData.enabled
                        text: "Options"
                        onClicked: view.browser.newTab(modelData.optionsUrl)
                    }
                    Btn {
                        danger: true
                        text: view.confirmRemove === modelData.id ? "Click again to remove" : "Remove"
                        onClicked: {
                            if (view.confirmRemove === modelData.id) {
                                view.confirmRemove = ""
                                view.app.removeExtension(modelData)
                            } else {
                                view.confirmRemove = modelData.id
                            }
                        }
                    }
                }
            }
        }

        Text {
            anchors.centerIn: parent
            width: list.width - 40
            visible: list.count === 0
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: view.app && view.app.extensionManager === null
                  ? "Extensions aren't available in this version of the web engine."
                  : "No extensions yet. Download a Chrome extension as a .zip or .crx file from its maker, then install it here."
            color: Theme.subtext
            font.pixelSize: Theme.px(13)
        }
    }

    Text {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        text: "Extensions made for Chrome (Manifest V3) work, but some Chrome features they may use aren't in Hermod, like tab lists and right-click items, so parts of some extensions may not work. Extensions don't run in private windows."
        color: Theme.subtext
        font.pixelSize: Theme.px(11)
    }

    FileDialog {
        id: fileDialog
        title: "Install an extension"
        nameFilters: ["Chrome extensions (*.zip *.crx)", "All files (*)"]
        onAccepted: view.app.installExtension(selectedFile.toString())
    }
    FolderDialog {
        id: folderDialog
        title: "Install an unpacked extension"
        onAccepted: view.app.installExtension(selectedFolder.toString())
    }
}
