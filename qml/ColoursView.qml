// Tabs in colours (Main.containers): the tabs of a colour have logins and
// site data of their own, in any window. Name, colour or delete one, make one,
// and see the sites that always open in one.
import QtQuick
import QtQuick.Layouts
import Hermod

Flickable {
    id: view

    property var browser
    readonly property var app: browser ? browser.app : null
    property string openId: ""         // the row that's open
    property bool adding: false
    property string newColor: "green"

    function create() {
        const id = app.addContainer(newName.text, newColor)
        if (id === "")
            return
        adding = false
        newName.text = ""
    }
    function tabsOf(id) {
        let n = 0
        for (const w of app.windows)
            n += w.tabs.filter(t => t.container === id).length
        return n
    }

    component Field: Rectangle {
        property alias input: fieldInput
        property alias text: fieldInput.text
        property string placeholder
        Layout.fillWidth: true
        implicitHeight: 32
        radius: 8
        color: Theme.alpha(Theme.text, 0.05)
        border.color: fieldInput.activeFocus ? Theme.accent : Theme.alpha(Theme.border, 0.8)
        TextInput {
            id: fieldInput
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            verticalAlignment: TextInput.AlignVCenter
            clip: true
            selectByMouse: true
            maximumLength: 40
            color: Theme.text
            selectionColor: Theme.alpha(Theme.accent, 0.45)
            selectedTextColor: Theme.text
            font.pixelSize: Theme.px(13)
            Accessible.name: parent.placeholder
            Text {
                anchors.fill: parent
                verticalAlignment: Text.AlignVCenter
                visible: fieldInput.text === ""
                text: parent.parent.placeholder
                color: Theme.subtext
                font: fieldInput.font
            }
        }
    }
    component Colors: Row {
        id: colors
        property string chosen
        signal picked(string color)
        spacing: 4
        Repeater {
            model: Object.keys(Theme.groupColors)
            delegate: Rectangle {
                required property string modelData
                width: 24
                height: 24
                radius: 12
                color: "transparent"
                border.width: colors.chosen === modelData ? 2 : 0
                border.color: Theme.text
                Rectangle {
                    anchors.centerIn: parent
                    width: 15
                    height: 15
                    radius: 8
                    color: Theme.groupColor(modelData)
                }
                Pressable {
                    role: Accessible.RadioButton
                    checkable: true
                    checked: colors.chosen === modelData
                    name: Theme.groupColorNames[modelData] || modelData
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onActivated: colors.picked(modelData)
                }
            }
        }
    }

    contentHeight: column.implicitHeight
    clip: true
    boundsBehavior: Flickable.StopAtBounds

    ColumnLayout {
        id: column
        width: view.width
        spacing: 6

        Text {
            Layout.fillWidth: true
            Layout.bottomMargin: 6
            wrapMode: Text.WordWrap
            text: "The tabs of a colour have logins and site data of their own, so your work account and your own can be open side by side in one window. Open one with a right click on the + button, on a link or on a tab. History, bookmarks, passwords and settings are the same in all of them. Extensions work in tabs without a colour."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }

        Repeater {
            model: view.app ? view.app.containers : []
            delegate: Rectangle {
                id: row
                required property var modelData
                readonly property bool opened: view.openId === modelData.id
                property bool deleting: false
                onOpenedChanged: {
                    deleting = false
                    nameField.text = modelData.name
                }
                Layout.fillWidth: true
                implicitHeight: rowColumn.implicitHeight + 14
                radius: 8
                color: opened || rowArea.containsMouse ? Theme.alpha(Theme.text, 0.06) : "transparent"
                Pressable {
                    name: row.modelData.name
                    description: row.opened ? "Open" : "Closed"
                    id: rowArea
                    width: parent.width
                    height: 46
                    hoverEnabled: true
                    onActivated: view.openId = row.opened ? "" : row.modelData.id
                }
                ColumnLayout {
                    id: rowColumn
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 7
                    spacing: 8
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        Rectangle {
                            implicitWidth: 30
                            implicitHeight: 30
                            radius: 15
                            color: Theme.groupColor(row.modelData.color)
                            Icon {
                                anchors.centerIn: parent
                                name: "user"
                                size: 15
                                color: Theme.accentInk
                            }
                        }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: row.modelData.name
                            elide: Text.ElideRight
                            color: Theme.text
                            font.pixelSize: Theme.px(13)
                        }
                        Btn {
                            text: "New tab"
                            onClicked: view.browser.newTab("", false, false, false, row.modelData.id)
                        }
                    }
                    Field {
                        id: nameField
                        visible: row.opened
                        placeholder: "Name"
                        text: row.modelData.name
                        input.onAccepted: view.app.changeContainer(row.modelData.id, text, "")
                    }
                    Colors {
                        visible: row.opened
                        chosen: row.modelData.color || "blue"
                        onPicked: function (color) { view.app.changeContainer(row.modelData.id, "", color) }
                    }
                    Text {
                        visible: row.deleting
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: {
                            const n = view.tabsOf(row.modelData.id)
                            return (n === 0 ? "" : n === 1 ? "Its tab closes. " : "Its " + n + " tabs close. ")
                                + "Its logins, cookies and what sites stored in it are deleted. It can't be undone."
                        }
                        color: Theme.warning
                        font.pixelSize: Theme.px(12)
                    }
                    RowLayout {
                        visible: row.opened
                        Layout.fillWidth: true
                        Btn {
                            text: row.deleting ? "Really delete it?" : "Delete"
                            danger: row.deleting
                            onClicked: {
                                if (row.deleting)
                                    view.app.deleteContainer(row.modelData.id)
                                else
                                    row.deleting = true
                            }
                        }
                        Item { Layout.fillWidth: true }
                        Btn {
                            text: "Rename"
                            primary: true
                            enabled: nameField.text.trim() !== "" && nameField.text.trim() !== row.modelData.name
                            onClicked: view.app.changeContainer(row.modelData.id, nameField.text, "")
                        }
                    }
                }
            }
        }

        Btn {
            visible: !view.adding
            Layout.topMargin: 6
            text: "New colour"
            onClicked: {
                view.adding = true
                newName.input.forceActiveFocus()
            }
        }
        ColumnLayout {
            visible: view.adding
            Layout.fillWidth: true
            Layout.topMargin: 6
            spacing: 8
            Field {
                id: newName
                placeholder: "Name, like Shopping"
                input.onAccepted: view.create()
            }
            Colors {
                chosen: view.newColor
                onPicked: function (color) { view.newColor = color }
            }
            RowLayout {
                Layout.fillWidth: true
                Btn {
                    text: "Cancel"
                    onClicked: {
                        view.adding = false
                        newName.text = ""
                    }
                }
                Item { Layout.fillWidth: true }
                Btn {
                    text: "Make it"
                    primary: true
                    enabled: newName.text.trim() !== ""
                    onClicked: view.create()
                }
            }
        }

        // Sites that always open in a colour (chosen in the site's popup, at
        // the left of the address).
        Text {
            readonly property var sites: view.app ? Object.keys(view.app.containerSites).filter(s => view.app.containerOf(view.app.containerSites[s])) : []
            id: sitesHeading
            Layout.fillWidth: true
            Layout.topMargin: 14
            wrapMode: Text.WordWrap
            text: sites.length > 0 ? "Sites that always open in a colour" : "A site can always open in a colour: choose it with the button at the left of its address."
            color: sites.length > 0 ? Theme.text : Theme.subtext
            font.pixelSize: Theme.px(sites.length > 0 ? 13 : 12)
        }
        Repeater {
            model: sitesHeading.sites.slice().sort()
            delegate: RowLayout {
                id: siteRow
                required property string modelData
                readonly property var info: view.app.containerOf(view.app.containerSites[modelData])
                Layout.fillWidth: true
                spacing: 8
                Rectangle {
                    implicitWidth: 10
                    implicitHeight: 10
                    radius: 5
                    color: Theme.groupColor(siteRow.info ? siteRow.info.color : "")
                }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: siteRow.modelData + " — " + (siteRow.info ? siteRow.info.name : "")
                    elide: Text.ElideRight
                    color: Theme.text
                    font.pixelSize: Theme.px(12)
                }
                Btn {
                    text: "Any tab"
                    onClicked: view.app.setContainerForHost(siteRow.modelData, "")
                }
            }
        }
    }
}
