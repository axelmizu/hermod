// Find on page (Ctrl+F): Enter for the next match, Shift+Enter for the
// previous one, Esc to close.
import QtQuick
import QtQuick.Layouts
import QtWebEngine

Rectangle {
    id: find

    property var browser
    property int matches: 0
    property int activeMatch: 0
    readonly property var view: browser && browser.currentTab ? browser.currentTab.view : null

    function open() {
        visible = true
        field.input.forceActiveFocus()
        field.input.selectAll()
        if (field.text !== "")
            search(false)
    }
    function close() {
        visible = false
        matches = 0
        if (view) {
            view.findText("")
            view.forceActiveFocus()
        }
    }
    function search(backward) {
        if (view)
            view.findText(field.text, backward ? WebEngineView.FindBackward : 0)
    }
    function result(r) {
        matches = r.numberOfMatches
        activeMatch = r.activeMatch
    }

    visible: false
    z: 7
    // At the top right of its page, also when that is one side of two.
    readonly property var tab: browser ? browser.currentTab : null
    x: tab ? tab.x + tab.width - width - 10 : 0
    y: tab ? tab.y + 10 : 10
    width: Math.min(400, tab ? tab.width - 20 : 400)
    height: 46
    radius: 12
    color: Theme.surface
    border.color: Theme.border

    RowLayout {
        anchors.fill: parent
        anchors.margins: 6
        spacing: 4

        SearchField {
            id: field
            Layout.fillWidth: true
            placeholder: "Find on page"
            handleReturn: true
            onEdited: find.search(false)
            onEscapePressed: find.close()
            onReturnPressed: function (modifiers) { find.search(modifiers & Qt.ShiftModifier) }
        }
        Text {
            Layout.leftMargin: 4
            Layout.rightMargin: 2
            text: field.text === "" ? "" : find.matches === 0 ? "No results" : find.activeMatch + " of " + find.matches
            color: field.text !== "" && find.matches === 0 ? Theme.danger : Theme.subtext
            font.pixelSize: Theme.px(12)
        }
        IconButton { icon: "up"; tip: "Previous (Shift+Enter)"; enabled: find.matches > 0; onClicked: find.search(true) }
        IconButton { icon: "down"; tip: "Next (Enter)"; enabled: find.matches > 0; onClicked: find.search(false) }
        IconButton { icon: "close"; iconSize: 13; tip: "Close (Esc)"; onClicked: find.close() }
    }
}
