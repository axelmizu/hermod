import QtQuick
import QtQuick.Layouts

Rectangle {
    id: field

    property alias text: input.text
    property alias input: input
    property string placeholder
    property real fontSize: 13
    property string icon: "search"
    // When set, Enter emits returnPressed(modifiers) instead of accepted().
    property bool handleReturn: false
    signal accepted()
    signal edited()
    signal escapePressed()
    signal returnPressed(int modifiers)

    implicitHeight: 34
    radius: 9
    color: input.activeFocus ? Theme.surface : Theme.alpha(Theme.text, 0.06)
    border.width: 1
    border.color: input.activeFocus ? Theme.accent : Theme.alpha(Theme.border, 0.8)

    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.IBeamCursor
        onClicked: input.forceActiveFocus()
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 11
        anchors.rightMargin: 11
        spacing: 9

        Icon {
            name: field.icon
            size: 14
            color: Theme.subtext
        }
        TextInput {
            id: input
            Layout.fillWidth: true
            Layout.fillHeight: true
            verticalAlignment: TextInput.AlignVCenter
            clip: true
            color: Theme.text
            selectionColor: Theme.alpha(Theme.accent, 0.45)
            selectedTextColor: Theme.text
            selectByMouse: true
            font.pixelSize: Theme.px(field.fontSize)
            activeFocusOnTab: true
            Accessible.name: field.placeholder
            onAccepted: field.accepted()
            onTextEdited: field.edited()
            Keys.onEscapePressed: function (event) {
                event.accepted = false
                field.escapePressed()
            }
            Keys.onReturnPressed: function (event) {
                if (field.handleReturn)
                    field.returnPressed(event.modifiers)
                else
                    event.accepted = false
            }
            Keys.onEnterPressed: function (event) {
                if (field.handleReturn)
                    field.returnPressed(event.modifiers)
                else
                    event.accepted = false
            }

            Text {
                anchors.fill: parent
                verticalAlignment: Text.AlignVCenter
                visible: input.text === ""
                text: field.placeholder
                Accessible.ignored: true
                color: Theme.subtext
                elide: Text.ElideRight
                font: input.font
            }
        }
    }
}
