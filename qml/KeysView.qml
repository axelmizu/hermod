// Keyboard shortcuts (Settings): every one, with its keys; each can be
// changed, switched off or put back. KeyMap keeps them.
import QtQuick
import QtQuick.Layouts
import Hermod

Flickable {
    id: view

    property var browser
    property string recording: ""        // the action whose new keys are awaited
    property string problem: ""          // why the keys pressed can't be used
    property var clash: null             // { keys, other }: keys another action has
    property string note: ""             // what changed besides the one asked for
    property string noteFor: ""          // the action it's shown under

    contentHeight: column.implicitHeight + 8
    clip: true

    function record(id) {
        recording = id
        problem = ""
        clash = null
        catcher.forceActiveFocus()
    }
    function stop() {
        recording = ""
        problem = ""
        clash = null
    }
    // Scrolls so the item is in sight.
    function show(item) {
        const p = item.mapToItem(column, 0, 0)
        if (p.y < contentY)
            contentY = Math.max(0, p.y - 8)
        else if (p.y + item.height > contentY + height)
            contentY = Math.min(contentHeight - height, p.y + item.height - height + 8)
    }
    function labelOf(id) {
        const a = KeyMap.action(id)
        return a ? a.label : id
    }
    // Keys pressed while recording.
    function pressed(k) {
        if (Backend.debugConsole())
            console.log("[keys] pressed", k, "for", recording)
        const plain = k === "Esc" || k === "Escape"
        if (plain) {
            stop()
            return
        }
        clash = null
        if (KeyMap.isFixed(k)) {
            problem = Backend.keysText(k) + " stays as it is: it moves around Hermod"
            return
        }
        if (!KeyMap.usable(k)) {
            problem = "Press it with Ctrl, Alt or Super, or use a function key (F1 to F12)"
            return
        }
        const other = KeyMap.owner(k, recording)
        if (other !== "") {
            problem = ""
            clash = { keys: k, other: other }
            if (Backend.debugConsole())
                console.log("[keys]", k, "is used for", other)
            return
        }
        KeyMap.set(recording, [k])
        if (Backend.debugConsole())
            console.log("[keys]", recording, "now", k)
        const done = recording
        stop()
        note = ""
        Accessible.announce(labelOf(done) + ": " + Backend.keysText(k))
    }
    function putBack(id) {
        stop()
        const taken = KeyMap.reset(id)
        note = taken.map(t => "“" + labelOf(t.other) + "” has no " + Backend.keysText(t.keys) + " now").join(". ")
        noteFor = id
        if (Backend.debugConsole())
            console.log("[keys]", id, "put back", JSON.stringify(taken))
    }
    function useHere() {
        const n = Backend.normalKeys(clash.keys)
        KeyMap.set(clash.other, KeyMap.of(clash.other).filter(x => Backend.normalKeys(x) !== n))
        KeyMap.set(recording, [clash.keys])
        if (Backend.debugConsole())
            console.log("[keys]", recording, "now", clash.keys, "taken from", clash.other)
        note = "“" + labelOf(clash.other) + "” has no " + Backend.keysText(clash.keys) + " now"
        noteFor = recording
        stop()
    }

    component Heading: Text {
        Layout.topMargin: 10
        color: Theme.subtext
        font.pixelSize: Theme.px(11)
        font.capitalization: Font.AllUppercase
        font.letterSpacing: 0.6
    }
    component Cap: Rectangle {
        property string keys
        implicitWidth: capText.implicitWidth + 12
        implicitHeight: 22
        radius: 5
        color: Theme.alpha(Theme.text, 0.07)
        border.color: Theme.alpha(Theme.border, 0.9)
        Text {
            id: capText
            anchors.centerIn: parent
            text: Backend.keysText(parent.keys)
            color: Theme.text
            font.pixelSize: Theme.px(11)
        }
    }

    // Takes the keys while recording, before the window's shortcuts.
    Item {
        id: catcher
        focus: view.recording !== ""
        Accessible.role: Accessible.EditableText
        Accessible.name: view.recording !== "" ? "Press the new keys for " + view.labelOf(view.recording) : ""
        Keys.onShortcutOverride: event => { event.accepted = view.recording !== "" }
        Keys.onPressed: event => {
            if (view.recording === "")
                return
            const k = Backend.keysFromPress(event.key, event.modifiers)
            event.accepted = true
            if (k !== "")
                view.pressed(k)
        }
    }

    ColumnLayout {
        id: column
        width: view.width
        spacing: 6

        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            wrapMode: Text.WordWrap
            text: "Change a shortcut, switch it off, or give one to something that has none. Tab, Escape, the arrow keys and Delete stay as they are."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }
        Btn {
            Layout.leftMargin: 8
            text: "Put them all back as they were"
            enabled: Prefs.values.keyboardShortcuts !== ""
            onClicked: {
                view.stop()
                view.note = ""
                KeyMap.resetAll()
            }
        }
        Spoken { text: view.note }

        Repeater {
            model: KeyMap.groups
            delegate: ColumnLayout {
                id: group
                required property string modelData
                Layout.fillWidth: true
                spacing: 4

                Heading { Layout.leftMargin: 8; text: group.modelData }
                Repeater {
                    model: KeyMap.actions.filter(a => a.group === group.modelData)
                    delegate: Rectangle {
                        id: row
                        required property var modelData
                        readonly property string actionId: modelData.id
                        readonly property bool asking: view.recording === actionId
                        readonly property var current: KeyMap.map[actionId] || []
                        onAskingChanged: if (asking) Qt.callLater(() => view.show(row))
                        onHeightChanged: if (asking) Qt.callLater(() => view.show(row))
                        Layout.fillWidth: true
                        implicitHeight: rowColumn.implicitHeight + 12
                        radius: 8
                        color: asking ? Theme.alpha(Theme.accent, 0.12) : "transparent"

                        ColumnLayout {
                            id: rowColumn
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.leftMargin: 8
                            anchors.rightMargin: 4
                            spacing: 6

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 4
                                    Text {
                                        Layout.fillWidth: true
                                        text: row.modelData.label
                                        wrapMode: Text.WordWrap
                                        color: Theme.text
                                        font.pixelSize: Theme.px(13)
                                    }
                                    Flow {
                                        Layout.fillWidth: true
                                        spacing: 4
                                        Repeater {
                                            model: row.asking ? [] : row.current
                                            delegate: Cap { required property string modelData; keys: modelData }
                                        }
                                        Text {
                                            visible: !row.asking && row.current.length === 0
                                            height: 22
                                            verticalAlignment: Text.AlignVCenter
                                            text: row.modelData.keys.length === 0 ? "None" : "Off"
                                            color: Theme.subtext
                                            font.pixelSize: Theme.px(12)
                                        }
                                        Text {
                                            visible: row.asking
                                            height: 22
                                            verticalAlignment: Text.AlignVCenter
                                            text: "Press the keys… (Esc: stop)"
                                            color: Theme.accent
                                            font.pixelSize: Theme.px(12)
                                        }
                                    }
                                }
                                Btn {
                                    text: row.asking ? "Stop" : "Change"
                                    Accessible.name: (row.asking ? "Stop changing " : "Change the shortcut for ") + row.modelData.label
                                    onClicked: row.asking ? view.stop() : view.record(row.actionId)
                                }
                                IconButton {
                                    visible: !row.asking && row.current.length > 0
                                    icon: "close"
                                    iconSize: 12
                                    tip: "Switch off"
                                    name: "Switch off the shortcut for " + row.modelData.label
                                    onClicked: KeyMap.set(row.actionId, [])
                                }
                                IconButton {
                                    visible: !row.asking && KeyMap.isChanged(row.actionId)
                                    icon: "reload"
                                    iconSize: 13
                                    tip: "Back to how it was"
                                    name: "Put back the shortcut for " + row.modelData.label
                                    onClicked: view.putBack(row.actionId)
                                }
                            }
                            Text {
                                Layout.fillWidth: true
                                visible: row.asking && view.problem !== ""
                                wrapMode: Text.WordWrap
                                text: view.problem
                                color: Theme.danger
                                font.pixelSize: Theme.px(12)
                            }
                            Spoken {
                                text: row.asking ? view.problem : ""
                            }
                            Text {
                                Layout.fillWidth: true
                                visible: !row.asking && view.note !== "" && view.noteFor === row.actionId
                                wrapMode: Text.WordWrap
                                text: view.note
                                color: Theme.subtext
                                font.pixelSize: Theme.px(12)
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                visible: row.asking && view.clash !== null
                                spacing: 6
                                Text {
                                    id: clashText
                                    Layout.fillWidth: true
                                    wrapMode: Text.WordWrap
                                    text: view.clash ? Backend.keysText(view.clash.keys) + " is used for “" + view.labelOf(view.clash.other) + "”." : ""
                                    color: Theme.text
                                    font.pixelSize: Theme.px(12)
                                }
                                Spoken { text: row.asking ? clashText.text : "" }
                                RowLayout {
                                    spacing: 6
                                    Btn {
                                        text: "Use it here"
                                        primary: true
                                        onClicked: view.useHere()
                                    }
                                    Btn {
                                        text: "Keep it there"
                                        onClicked: {
                                            view.clash = null
                                            catcher.forceActiveFocus()
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
