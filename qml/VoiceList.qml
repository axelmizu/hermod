// A language's voices for reading aloud: hear one, get it, use it, remove it.
import QtQuick
import QtQuick.Layouts
import Hermod

ColumnLayout {
    id: list

    property var reader             // ReadAloud
    property string language
    property string problem: ""
    readonly property string used: {
        Speech.voices
        Prefs.values.readVoices
        return reader ? reader.voiceOf(language) : ""
    }
    function megabytes(bytes) { return Math.max(1, Math.round(bytes / 1000000)) }

    spacing: 4
    onLanguageChanged: problem = ""

    Connections {
        target: Speech
        function onFailed(id, message) { if (Speech.voice(id).lang === list.language) list.problem = message }
        function onSampled(id, problem) { if (Speech.voice(id).lang === list.language) list.problem = problem }
        function onFetched(id) { list.problem = "" }
    }

    Repeater {
        model: Speech.voices.filter(v => v.lang === list.language)
        delegate: RowLayout {
            id: row
            required property var modelData
            readonly property bool fetching: !!Speech.download.active && Speech.download.voice === modelData.id
            Layout.fillWidth: true
            spacing: 8
            IconButton {
                icon: list.reader && list.reader.listening === row.modelData.id ? "pause" : "speaker"
                tip: list.reader && list.reader.listening === row.modelData.id ? "Stop" : "Hear " + row.modelData.name
                iconSize: 15
                onClicked: { list.problem = ""; list.reader.listen(row.modelData.id) }
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0
                Text {
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    text: row.modelData.name
                    color: Theme.text
                    font.pixelSize: Theme.px(13)
                }
                Text {
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    text: row.fetching ? list.megabytes(Speech.download.received) + " of " + list.megabytes(Speech.download.total) + " MB"
                                       : [row.modelData.about, row.modelData.licence].filter(s => s !== "").join(" · ")
                    color: Theme.subtext
                    font.pixelSize: Theme.px(11)
                }
            }
            Btn {
                visible: !row.fetching
                text: !row.modelData.installed ? "Get, " + list.megabytes(row.modelData.size) + " MB" : list.used === row.modelData.id ? "In use" : "Use"
                enabled: row.modelData.installed ? list.used !== row.modelData.id : !Speech.download.active
                onClicked: {
                    list.problem = ""
                    if (row.modelData.installed)
                        list.reader.choose(row.modelData.id)
                    else
                        Speech.fetch(row.modelData.id)
                }
            }
            IconButton {
                visible: row.fetching || row.modelData.installed
                implicitWidth: 28
                implicitHeight: 28
                iconSize: 13
                icon: row.fetching ? "close" : "trash"
                tip: row.fetching ? "Cancel" : "Remove " + row.modelData.name
                onClicked: row.fetching ? Speech.cancel() : Speech.remove(row.modelData.id)
            }
        }
    }
    Text {
        visible: !Speech.speaks(list.language)
        Layout.fillWidth: true
        Layout.leftMargin: 8
        wrapMode: Text.WordWrap
        text: "There's no voice for " + Translator.name(list.language) + " yet."
        color: Theme.subtext
        font.pixelSize: Theme.px(12)
    }
    Text {
        visible: list.problem !== ""
        Layout.fillWidth: true
        Layout.leftMargin: 8
        wrapMode: Text.WordWrap
        text: list.problem
        color: Theme.danger
        font.pixelSize: Theme.px(12)
    }
}
