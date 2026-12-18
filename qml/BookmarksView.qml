import QtQuick
import QtQuick.Layouts
import Hermod

ColumnLayout {
    id: view

    property var browser
    readonly property var rows: {
        Store.bookmarksVersion
        const q = search.text.toLowerCase()
        return Store.bookmarks().filter(b => q === "" || b.url.toLowerCase().indexOf(q) >= 0
                                             || (b.title || "").toLowerCase().indexOf(q) >= 0)
    }

    spacing: 10

    SearchField {
        id: search
        Layout.fillWidth: true
        placeholder: "Search bookmarks"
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
                Icon { name: "star"; filled: true; size: 15; color: Theme.accent }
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
                        text: Backend.displayUrl(modelData.url)
                        elide: Text.ElideRight
                        color: Theme.subtext
                        font.pixelSize: Theme.px(11)
                    }
                }
                IconButton {
                    id: removeButton
                    implicitWidth: 26
                    implicitHeight: 26
                    icon: "trash"
                    iconSize: 13
                    opacity: rowArea.containsMouse || hovered ? 1 : 0
                    tip: "Remove the bookmark"
                    onClicked: Store.removeBookmark(modelData.url)
                }
            }
        }

        Text {
            anchors.centerIn: parent
            width: list.width - 40
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            visible: list.count === 0
            text: search.text !== "" ? "Nothing found." : "Click the star in the address bar to keep a page here."
            color: Theme.subtext
            font.pixelSize: Theme.px(13)
        }
    }
}
