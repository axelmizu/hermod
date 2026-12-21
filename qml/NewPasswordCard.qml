// A strong password for the field that was clicked (Tab.offerPassword). It's
// only offered: nothing is filled in unless "Use it" is pressed, and then
// it's kept first, so that it can't be lost (Passwords.keepSuggestion).
import QtQuick
import QtQuick.Layouts
import Hermod

Rectangle {
    id: card

    property var field: null       // its place, rules and username
    property string password: ""
    // Why it won't be kept ("" if it will): then it's the user's to note.
    property string unkept: ""
    readonly property bool active: password !== ""

    signal another()
    signal used()
    signal declined()
    signal copied()

    function show(newPassword, newField, why) {
        unkept = why
        field = newField
        password = newPassword
    }
    function close() { password = "" }

    visible: active
    z: 5
    width: Math.min(parent.width - 16, 372)
    height: content.implicitHeight + 24
    // Under the field; above it if there's no room.
    readonly property real below: field ? field.y + field.height + 6 : 0
    readonly property real above: field ? field.y - height - 6 : 0
    x: field ? Math.max(8, Math.min(field.x, parent.width - width - 8)) : 8
    y: Math.max(8, below + height > parent.height - 8 && above >= 8 ? above : Math.min(below, parent.height - height - 8))
    radius: 12
    color: Theme.surface
    border.color: Theme.border

    MouseArea { anchors.fill: parent }

    ColumnLayout {
        id: content
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 12
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Icon { name: "key"; size: 16; color: Theme.accent }
            Text {
                id: spokenText
                Layout.fillWidth: true
                text: "A strong password"
                elide: Text.ElideRight
                color: Theme.text
                font.pixelSize: Theme.px(13)
                font.weight: Font.DemiBold
            }
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: Math.max(36, shownPassword.implicitHeight + 16)
            radius: 8
            color: Theme.alpha(Theme.text, 0.06)
            Text {
                id: shownPassword
                anchors.left: parent.left
                anchors.right: anotherButton.left
                anchors.leftMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: card.password
                wrapMode: Text.WrapAnywhere
                color: Theme.text
                font.family: "monospace"
                font.pixelSize: Theme.px(14)
            }
            IconButton {
                id: anotherButton
                anchors.right: parent.right
                anchors.rightMargin: 4
                anchors.verticalCenter: parent.verticalCenter
                implicitWidth: 28
                implicitHeight: 28
                icon: "reload"
                iconSize: 13
                tip: "Another one"
                onClicked: card.another()
            }
        }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: card.unkept !== "" ? card.unkept + " Copy it and keep it somewhere safe."
                                     : "Hermod keeps it with your saved passwords, so you don't have to remember it."
            color: card.unkept !== "" ? Theme.warning : Theme.subtext
            font.pixelSize: Theme.px(12)
        }
        Flow {
            Layout.fillWidth: true
            layoutDirection: Qt.RightToLeft
            spacing: 8
            Btn { text: "Use it"; primary: true; onClicked: card.used() }
            Btn { visible: card.unkept !== ""; text: "Copy"; onClicked: card.copied() }
            Btn { text: "Choose my own"; onClicked: card.declined() }
        }
    }

    Spoken { text: spokenText.text }
}
