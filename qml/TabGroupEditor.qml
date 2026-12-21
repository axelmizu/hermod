// A tab group's name, colour and what can be done with it, beside the group
// (a new group, or a right-click on one).
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Hermod

Popup {
    id: editor

    property var browser
    property int groupId: 0
    readonly property var group: browser.groups.find(g => g.id === groupId) || null

    function openFor(id, px, py) {
        groupId = id
        name.text = group ? group.name : ""
        x = Math.max(6, Math.min(px, parent.width - width - 6))
        y = Math.max(6, Math.min(py, parent.height - implicitHeight - 6))
        open()
        name.forceActiveFocus()
        name.selectAll()
    }
    function run(fn) {
        const id = groupId
        close()
        fn(id)
    }

    parent: Overlay.overlay
    width: 250
    padding: 8
    focus: true
    // The name counts as it's typed; a click elsewhere or Enter is enough.
    onClosed: if (browser.currentTab && browser.currentTab.view && !browser.currentTab.isNewTab) browser.currentTab.view.forceActiveFocus()

    background: Rectangle {
        color: Theme.surface
        radius: 12
        border.color: Theme.border
    }

    contentItem: ColumnLayout {
        spacing: 2

        Rectangle {
            Layout.fillWidth: true
            Layout.margins: 4
            implicitHeight: 32
            radius: 8
            color: Theme.alpha(Theme.text, 0.05)
            border.color: name.activeFocus ? Theme.accent : Theme.border
            TextInput {
                id: name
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
                onTextEdited: editor.browser.changeGroup(editor.groupId, { name: text })
                onAccepted: editor.close()
                Text {
                    anchors.fill: parent
                    verticalAlignment: Text.AlignVCenter
                    visible: name.text === ""
                    text: "Name this group"
                    color: Theme.subtext
                    font: name.font
                }
            }
        }
        Row {
            Layout.alignment: Qt.AlignHCenter
            Layout.margins: 4
            spacing: 6
            Repeater {
                model: Object.keys(Theme.groupColors)
                delegate: Rectangle {
                    required property string modelData
                    readonly property bool chosen: !!editor.group && editor.group.color === modelData
                    width: 22
                    height: 22
                    radius: 11
                    color: "transparent"
                    border.width: chosen ? 2 : 0
                    border.color: Theme.text
                    Rectangle {
                        anchors.centerIn: parent
                        width: 14
                        height: 14
                        radius: 7
                        color: Theme.groupColor(modelData)
                    }
                    Pressable {
                        role: Accessible.RadioButton
                        checkable: true
                        checked: !!editor.group && editor.group.color === modelData
                        name: modelData
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onActivated: editor.browser.changeGroup(editor.groupId, { color: modelData })
                    }
                }
            }
        }
        MenuRow { Layout.fillWidth: true; icon: "plus"; text: "New tab in the group"; onTriggered: editor.run(id => editor.browser.newTabInGroup(id)) }
        MenuRow { Layout.fillWidth: true; icon: "window"; text: "Move to a new window"; onTriggered: editor.run(id => editor.browser.moveGroupToNewWindow(id)) }
        MenuRow { Layout.fillWidth: true; icon: "ungroup"; text: "Ungroup"; onTriggered: editor.run(id => editor.browser.ungroup(id)) }
        MenuRow { Layout.fillWidth: true; icon: "close"; text: "Close the group's tabs"; onTriggered: editor.run(id => editor.browser.closeGroup(id)) }
    }
}
