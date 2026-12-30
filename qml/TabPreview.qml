// A tab's card, below it while the pointer rests on it: its title, its site,
// and the last picture of the page (Tab.captureThumbnail) for a tab out of
// sight. Prefs.values.tabPreviews turns it off.
import QtQuick
import QtQuick.Layouts
import Hermod

Rectangle {
    id: card

    property var browser
    property var tab: null
    readonly property bool showsPicture: !!tab && tab !== browser.currentTab && tab.partner !== browser.currentTab && tab.thumbnailUrl.toString() !== ""

    function showFor(t, chip) {
        if (!Prefs.values.tabPreviews || !t || !chip)
            return
        // Beside a tab of the sidebar, under one of the title bar.
        const side = browser.verticalTabs
        const p = chip.mapToItem(parent, side ? chip.width : 0, side ? 0 : chip.height)
        tab = t
        x = Math.max(8, Math.min(p.x + (side ? 12 : 0), parent.width - width - 8))
        y = Math.max(8, Math.min(p.y + (side ? 0 : 6), parent.height - height - 8))
    }

    parent: browser ? browser.contentItem : null
    z: 30
    width: 280
    height: column.implicitHeight + 20
    radius: 10
    color: Theme.raised
    border.color: Theme.border
    opacity: tab ? 1 : 0
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: Theme.animFast } }

    ColumnLayout {
        id: column
        anchors.fill: parent
        anchors.margins: 10
        spacing: 3

        Text {
            Layout.fillWidth: true
            text: card.tab ? card.tab.title : ""
            maximumLineCount: 2
            wrapMode: Text.Wrap
            elide: Text.ElideRight
            color: Theme.text
            font.pixelSize: Theme.px(13)
            font.weight: Font.DemiBold
        }
        Text {
            Layout.fillWidth: true
            visible: text !== ""
            text: !card.tab || card.tab.isNewTab ? ""
                  : (Backend.siteName(card.tab.url) || Backend.displayUrl(card.tab.url))
                    + (card.tab.asleep && card.tab !== card.browser.currentTab ? " · sleeping" : "")
                    + (card.tab.partner ? " · beside " + card.tab.partner.title : "")
            elide: Text.ElideRight
            color: Theme.subtext
            font.pixelSize: Theme.px(11)
        }
        Rectangle {
            visible: card.showsPicture
            Layout.fillWidth: true
            Layout.topMargin: 6
            Layout.preferredHeight: Math.round(width * 9 / 16)
            radius: 6
            color: Theme.surface
            clip: true
            Image {
                anchors.fill: parent
                source: card.showsPicture ? card.tab.thumbnailUrl : ""
                fillMode: Image.PreserveAspectCrop
                verticalAlignment: Image.AlignTop
                smooth: true
                asynchronous: false
                cache: false
            }
        }
    }
}
