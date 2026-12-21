// Profiles (Profiles, in C++): open one in a window, make, rename, colour
// or delete one. Each keeps its own history, bookmarks, logins and settings.
import QtQuick
import QtQuick.Layouts
import Hermod

Flickable {
    id: view

    property var browser
    property string openId: "none"     // the row that's open
    property bool adding: false
    property string newColor: "green"
    property string problem: ""

    function create() {
        const r = Profiles.add(newName.text, newColor)
        problem = r.error || ""
        if (r.error)
            return
        adding = false
        newName.text = ""
        Profiles.open(r.id)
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
                    name: modelData
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onActivated: colors.picked(modelData)
                }
            }
        }
    }

    clip: true
    contentHeight: column.implicitHeight
    boundsBehavior: Flickable.StopAtBounds

    ColumnLayout {
        id: column
        width: view.width
        spacing: 6

        Text {
            Layout.fillWidth: true
            Layout.bottomMargin: 6
            wrapMode: Text.WordWrap
            text: "Each profile has its own history, bookmarks, logins, passwords, extensions and settings, in windows of its own. Use one for work and one for yourself, or one for each person."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }

        Repeater {
            model: Profiles.list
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
                    onActivated: {
                        view.problem = ""
                        view.openId = row.opened ? "none" : row.modelData.id
                    }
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
                            Text {
                                anchors.centerIn: parent
                                text: row.modelData.name.substring(0, 1).toUpperCase()
                                color: Theme.accentInk
                                font.pixelSize: Theme.px(14)
                                font.weight: Font.DemiBold
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: row.modelData.name
                                elide: Text.ElideRight
                                color: Theme.text
                                font.pixelSize: Theme.px(13)
                            }
                            Text {
                                visible: row.modelData.current
                                text: "This window"
                                color: Theme.subtext
                                font.pixelSize: Theme.px(11)
                            }
                        }
                        Btn {
                            visible: !row.modelData.current
                            text: "Open"
                            onClicked: Profiles.open(row.modelData.id)
                        }
                    }
                    Field {
                        id: nameField
                        visible: row.opened
                        placeholder: "Name"
                        text: row.modelData.name
                    }
                    Colors {
                        visible: row.opened
                        chosen: row.modelData.color || "blue"
                        onPicked: function (color) { view.problem = Profiles.change(row.modelData.id, "", color) }
                    }
                    Text {
                        visible: row.deleting
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: "This deletes everything the profile keeps: its history, bookmarks, logins, saved passwords and settings. It can't be undone."
                        color: Theme.warning
                        font.pixelSize: Theme.px(12)
                    }
                    RowLayout {
                        visible: row.opened
                        Layout.fillWidth: true
                        Btn {
                            // The first profile stays, and one can't delete itself.
                            visible: row.modelData.id !== "" && !row.modelData.current
                            text: row.deleting ? "Really delete it?" : "Delete"
                            danger: row.deleting
                            onClicked: {
                                if (row.deleting)
                                    view.problem = Profiles.remove(row.modelData.id)
                                else
                                    row.deleting = true
                            }
                        }
                        Item { Layout.fillWidth: true }
                        Btn {
                            text: "Rename"
                            primary: true
                            enabled: nameField.text.trim() !== "" && nameField.text.trim() !== row.modelData.name
                            onClicked: view.problem = Profiles.change(row.modelData.id, nameField.text, "")
                        }
                    }
                }
            }
        }

        Text {
            Layout.fillWidth: true
            visible: view.problem !== ""
            wrapMode: Text.WordWrap
            text: view.problem
            color: Theme.warning
            font.pixelSize: Theme.px(12)
        }

        Btn {
            visible: !view.adding
            Layout.topMargin: 6
            text: "New profile"
            onClicked: {
                view.adding = true
                view.problem = ""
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
                placeholder: "Name, like Work"
                input.onAccepted: view.create()
            }
            Colors {
                chosen: view.newColor
                onPicked: function (color) { view.newColor = color }
            }
            RowLayout {
                Btn { text: "Cancel"; onClicked: view.adding = false }
                Btn { text: "Create and open"; primary: true; enabled: newName.text.trim() !== ""; onClicked: view.create() }
            }
        }
    }
}
