// What a translation needs before it can start, or how far fetching it is.
import QtQuick
import QtQuick.Layouts
import Hermod

ColumnLayout {
    id: needs

    property string from
    property string to
    property bool fetching: false
    readonly property var way: {
        Translator.version
        return Translator.route(from, to)
    }
    readonly property real received: Translator.download.received || 0
    readonly property real total: Translator.download.total || 1

    function megabytes(bytes) { return Math.max(1, Math.round(bytes / 1000000)) + " MB" }

    spacing: 8

    Text {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: Theme.subtext
        font.pixelSize: Theme.px(11)
        text: needs.fetching ? "Getting " + Translator.name(Translator.download.language || needs.from) + " from Mozilla: "
                               + needs.megabytes(needs.received) + " of " + needs.megabytes(needs.total)
            : !needs.way.possible || needs.way.ready ? "Translated on this computer: the text isn't sent anywhere."
            : "Needs " + needs.megabytes(needs.way.missing) + " from Mozilla, once. Then it's translated on this computer: the text isn't sent anywhere."
    }
    Rectangle {
        visible: needs.fetching
        Layout.fillWidth: true
        implicitHeight: 6
        radius: 3
        color: Theme.alpha(Theme.text, 0.12)
        Rectangle {
            width: parent.width * Math.min(1, needs.received / needs.total)
            height: parent.height
            radius: 3
            color: Theme.accent
            Behavior on width { NumberAnimation { duration: Theme.animFast } }
        }
    }
}
