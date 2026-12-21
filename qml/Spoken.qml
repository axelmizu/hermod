// Tells screen readers its text when it shows or changes: for bars,
// warnings and notices that appear without the keyboard focus going there.
import QtQuick

Item {
    property string text
    readonly property bool shown: parent ? parent.visible : false
    function speak() {
        if (shown && text !== "")
            Accessible.announce(text.replace(/<[^>]+>/g, ""))
    }
    onTextChanged: Qt.callLater(speak)
    onShownChanged: Qt.callLater(speak)
}
