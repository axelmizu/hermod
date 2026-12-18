import QtQuick
import QtQuick.Layouts
import Hermod

ColumnLayout {
    id: view

    property var browser
    property bool confirmClear: false
    readonly property var rows: {
        Store.historyVersion
        return Store.history(search.text, 500)
    }

    function when(ms) {
        const d = new Date(ms)
        const now = new Date()
        if (d.toDateString() === now.toDateString())
            return Qt.formatTime(d, Theme.clock24h ? "HH:mm" : "h:mm AP")
        return Qt.formatDate(d, d.getFullYear() === now.getFullYear() ? "MMM d" : "MMM d, yyyy")
    }

    spacing: 10

    SearchField {
        id: search
        Layout.fillWidth: true
        placeholder: "Search history"
    }

    ListView {
        id: list
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        spacing: 2
        model: view.rows

        delegate: Rectangle {
            width: list.width
            height: 46
            radius: 8
            color: rowArea.containsMouse || removeButton.hovered ? Theme.alpha(Theme.text, 0.06) : "transparent"

            MouseArea {
                id: rowArea
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.MiddleButton
                onClicked: function (mouse) {
                    if (mouse.button === Qt.MiddleButton)
                        view.browser.openInNewTab(modelData.url, true)
                    else
                        view.browser.openUrl(modelData.url)
                }
            }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 4
                spacing: 10
                Icon { name: "globe"; size: 16; color: Theme.subtext }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    Text {
                        Layout.fillWidth: true
                        text: modelData.title || modelData.url
                        elide: Text.ElideRight
                        color: Theme.text
                        font.pixelSize: Theme.px(13)
                    }
                    Text {
                        Layout.fillWidth: true
                        text: Backend.host(modelData.url)
                        elide: Text.ElideRight
                        color: Theme.subtext
                        font.pixelSize: Theme.px(11)
                    }
                }
                Text {
                    text: view.when(modelData.last)
                    color: Theme.subtext
                    font.pixelSize: Theme.px(11)
                }
                IconButton {
                    id: removeButton
                    implicitWidth: 26
                    implicitHeight: 26
                    icon: "close"
                    iconSize: 11
                    opacity: rowArea.containsMouse || hovered ? 1 : 0
                    tip: "Remove from history"
                    onClicked: Store.removeHistory(modelData.url)
                }
            }
        }

        Text {
            anchors.centerIn: parent
            visible: list.count === 0
            text: search.text !== "" ? "Nothing found." : "Pages you visit appear here."
            color: Theme.subtext
            font.pixelSize: Theme.px(13)
        }
    }

    Btn {
        Layout.fillWidth: true
        danger: true
        enabled: list.count > 0 || view.confirmClear
        text: view.confirmClear ? "Click again to clear all history" : "Clear all history"
        onClicked: {
            if (view.confirmClear) {
                Store.clearHistory()
                view.confirmClear = false
            } else {
                view.confirmClear = true
            }
        }
    }
}
