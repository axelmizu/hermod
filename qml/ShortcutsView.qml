// Search shortcuts: a short word typed before what you look for, in the
// address bar ("w bridges" searches Wikipedia). Prefs keeps them.
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls as Controls
import Hermod

Flickable {
    id: view

    property var browser
    property string problem: ""

    contentHeight: column.implicitHeight + 8
    clip: true

    function add() {
        problem = Prefs.addShortcut(key.text, name.text, address.text)
        if (problem === "") {
            key.text = ""
            name.text = ""
            address.text = ""
        }
    }

    component Field: Controls.TextField {
        Layout.fillWidth: true
        color: Theme.text
        placeholderTextColor: Theme.subtext
        font.pixelSize: Theme.px(13)
        background: Rectangle {
            implicitHeight: 34
            radius: 8
            color: Theme.alpha(Theme.text, 0.06)
            border.color: parent.activeFocus ? Theme.accent : Theme.alpha(Theme.border, 0.9)
        }
        onAccepted: view.add()
    }

    ColumnLayout {
        id: column
        width: view.width
        spacing: 8

        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: "Type a shortcut, a space and what you're looking for in the address bar. “w bridges” searches Wikipedia for bridges."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }
        Repeater {
            model: Prefs.shortcuts
            delegate: Rectangle {
                Layout.fillWidth: true
                implicitHeight: 44
                radius: 8
                color: Theme.alpha(Theme.text, 0.05)
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 6
                    spacing: 12
                    Text {
                        Layout.preferredWidth: 52
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                        text: modelData.key
                        color: Theme.accent
                        font.pixelSize: Theme.px(13)
                        font.weight: Font.DemiBold
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1
                        Text {
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                            text: modelData.name
                            color: Theme.text
                            font.pixelSize: Theme.px(13)
                        }
                        Text {
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                            text: Backend.siteName(modelData.url)
                            color: Theme.subtext
                            font.pixelSize: Theme.px(11)
                        }
                    }
                    IconButton {
                        icon: "close"
                        iconSize: 11
                        tip: "Remove “" + modelData.key + "”"
                        onClicked: Prefs.removeShortcut(modelData.key)
                    }
                }
            }
        }

        Text {
            Layout.topMargin: 8
            text: "Add one"
            color: Theme.text
            font.pixelSize: Theme.px(13)
            font.weight: Font.DemiBold
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Field { id: key; Layout.fillWidth: false; Layout.preferredWidth: 92; placeholderText: "Shortcut"; maximumLength: 12 }
            Field { id: name; placeholderText: "Name" }
        }
        Field { id: address; placeholderText: "https://example.com/search?q=%s" }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: view.problem !== "" ? view.problem
                : "For the address, search for anything on the site, copy the address of the results and put %s where your words are."
            color: view.problem !== "" ? Theme.danger : Theme.subtext
            font.pixelSize: Theme.px(12)
        }
        RowLayout {
            spacing: 8
            Btn { text: "Add"; primary: true; onClicked: view.add() }
            Btn {
                visible: Prefs.values.searchShortcuts !== ""
                text: "Back to the first ones"
                onClicked: { Prefs.values.searchShortcuts = ""; view.problem = "" }
            }
        }
    }
}
