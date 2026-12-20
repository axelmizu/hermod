// Under the address bar of every window while a page sees the screen
// (Main.shares): who it is, and a button to stop it.
import QtQuick
import QtQuick.Layouts
import Hermod

ColumnLayout {
    id: strip

    property var browser
    visible: browser.app.shares.length > 0
    spacing: 0

    Repeater {
        model: strip.browser.app.shares
        delegate: Rectangle {
            id: row
            required property var modelData
            readonly property bool here: modelData.tab && modelData.tab.browser === strip.browser
            readonly property string site: modelData.hidden && !strip.browser.privateMode ? "A page in a private window" : modelData.site || "A page"
            Layout.fillWidth: true
            implicitHeight: 40
            color: Theme.alpha(Theme.danger, 0.16)
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 8
                spacing: 10
                Icon { name: "share-screen"; size: 17; color: Theme.danger }
                Text {
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                    text: row.site + (row.modelData.kind === "window" ? " sees one of your windows" : " sees your screen")
                          + (row.modelData.followed ? "" : ", until you leave it")
                    color: Theme.text
                    font.pixelSize: Theme.px(13)
                }
                Btn {
                    implicitHeight: 28
                    visible: !!row.modelData.tab && !(row.here && strip.browser.currentTab === row.modelData.tab)
                    text: "Show it"
                    onClicked: strip.browser.app.showTab(row.modelData.tab)
                }
                Btn {
                    implicitHeight: 28
                    text: row.modelData.followed ? "Stop sharing" : "Stop (reloads the page)"
                    onClicked: strip.browser.app.stopShare(row.modelData)
                }
            }
        }
    }
}
