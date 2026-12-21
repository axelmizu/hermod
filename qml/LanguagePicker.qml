// A language to choose: a button with its name, and a list to pick from that
// is searched by typing.
import QtQuick
import QtQuick.Controls as Controls   // it has a SearchField too
import QtQuick.Layouts
import Hermod

Rectangle {
    id: picker

    property string code
    property string placeholder: "Choose a language"
    property string automatic: ""   // what "" stands for, if it may be chosen
    property var languages: Translator.languages   // { code, name, installed }
    signal picked(string code)

    implicitHeight: 34
    implicitWidth: 150
    radius: 9
    color: area.containsMouse || list.opened ? Theme.alpha(Theme.text, 0.1) : Theme.alpha(Theme.text, 0.06)
    border.width: 1
    border.color: list.opened ? Theme.accent : Theme.alpha(Theme.border, 0.8)

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 8
        spacing: 4
        Text {
            id: chosenText
            Layout.fillWidth: true
            elide: Text.ElideRight
            text: picker.code !== "" ? (picker.languages.find(l => l.code === picker.code) || { name: Translator.name(picker.code) }).name : picker.automatic || picker.placeholder
            color: picker.code !== "" || picker.automatic !== "" ? Theme.text : Theme.subtext
            font.pixelSize: Theme.px(13)
        }
        Icon { name: "down"; size: 12; color: Theme.subtext }
    }
    Pressable {
        role: Accessible.ComboBox
        id: area
        name: chosenText.text
        description: "Language"
        anchors.fill: parent
        hoverEnabled: true
        onActivated: list.opened ? list.close() : list.open()
    }

    Controls.Popup {
        id: list
        readonly property var shown: {
            const wanted = search.text.trim().toLowerCase()
            const all = picker.languages.filter(l => wanted === "" || l.name.toLowerCase().indexOf(wanted) >= 0)
            return picker.automatic !== "" && wanted === "" ? [{ code: "", name: picker.automatic, installed: 0 }].concat(all) : all
        }
        function choose(code) {
            close()
            picker.picked(code)
        }
        y: picker.height + 4
        width: Math.max(picker.width, 210)
        height: 300
        margins: 8
        padding: 6
        onOpened: { search.text = ""; search.input.forceActiveFocus(); rows.positionViewAtBeginning() }
        background: Rectangle {
            color: Theme.surface
            radius: 12
            border.color: Theme.border
        }
        contentItem: ColumnLayout {
            spacing: 6
            SearchField {
                id: search
                Layout.fillWidth: true
                placeholder: "Search"
                onAccepted: if (list.shown.length > 0) list.choose(list.shown[0].code)
                onEscapePressed: list.close()
            }
            ListView {
                id: rows
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: list.shown
                Controls.ScrollBar.vertical: Controls.ScrollBar {}
                delegate: Rectangle {
                    id: row
                    required property var modelData
                    width: rows.width
                    height: 30
                    radius: 7
                    color: rowArea.containsMouse ? Theme.alpha(Theme.text, 0.08) : "transparent"
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 12
                        spacing: 6
                        Text {
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            text: row.modelData.name
                            color: row.modelData.code === picker.code ? Theme.accent : Theme.text
                            font.pixelSize: Theme.px(13)
                        }
                        // Already here: works without fetching anything.
                        Icon { visible: row.modelData.installed > 0; name: "check"; size: 12; color: Theme.subtext }
                    }
                    Pressable {
                        name: row.modelData.name
                        selected: row.modelData.code === picker.code
                        id: rowArea
                        anchors.fill: parent
                        hoverEnabled: true
                        onActivated: list.choose(row.modelData.code)
                    }
                }
            }
        }
    }
}
