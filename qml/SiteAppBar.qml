// A site app's title bar: back, its icon and title, where it is when that's
// another site, its menu and the window buttons.
import QtQuick
import QtQuick.Layouts
import Hermod

Item {
    id: bar

    property var browser
    readonly property var siteApp: browser.siteApp
    readonly property var tab: browser.currentTab
    readonly property string url: tab ? tab.blockedUrl || tab.url : ""
    readonly property bool away: url !== "" && url !== "about:blank" && !browser.isOwnSite(url)
    readonly property bool insecure: /^http:/i.test(url)

    implicitHeight: 42

    DragHandler {
        target: null
        onActiveChanged: if (active) bar.browser.startSystemMove()
    }
    TapHandler { onDoubleTapped: bar.browser.toggleMaximized() }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 8
        anchors.rightMargin: 8
        spacing: 6

        IconButton {
            icon: "back"
            enabled: bar.browser.view ? bar.browser.view.canGoBack : false
            tip: KeyMap.tip("Back", "back")
            onClicked: bar.browser.view.goBack()
        }
        Image {
            Layout.leftMargin: 2
            source: bar.siteApp ? "file://" + encodeURI(bar.siteApp.icon) : ""
            sourceSize: Qt.size(40, 40)
            Layout.preferredWidth: 20
            Layout.preferredHeight: 20
            fillMode: Image.PreserveAspectFit
        }
        Text {
            Layout.fillWidth: !chip.visible
            Layout.maximumWidth: implicitWidth + 1
            Layout.leftMargin: 4
            textFormat: Text.PlainText
            text: bar.tab && !bar.tab.isNewTab ? bar.tab.title : bar.siteApp ? bar.siteApp.name : ""
            elide: Text.ElideRight
            color: Theme.text
            font.pixelSize: Theme.px(13)
            font.weight: Font.DemiBold
        }
        // Another site's pages (a login, a link) say whose they are.
        Rectangle {
            id: chip
            visible: bar.away || bar.insecure
            implicitWidth: Math.min(chipRow.implicitWidth + 18, 320)
            implicitHeight: 24
            radius: 12
            color: Theme.alpha(bar.insecure ? Theme.warning : Theme.text, 0.12)
            Row {
                id: chipRow
                anchors.centerIn: parent
                spacing: 6
                Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: bar.insecure
                    name: "warning"
                    size: 12
                    color: Theme.warning
                }
                Text {
                    width: Math.min(implicitWidth, 270)
                    elide: Text.ElideLeft
                    textFormat: Text.PlainText
                    text: bar.away ? Backend.siteName(bar.url) : "Not secure"
                    color: bar.insecure ? Theme.warning : Theme.text
                    font.pixelSize: Theme.px(11)
                }
            }
        }
        IconButton {
            visible: bar.away
            icon: "external"
            iconSize: 14
            tip: "Open in a Hermod window"
            onClicked: bar.browser.app.tabInBrowser(bar.url, false, false)
        }
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
        }
        IconButton {
            id: menuButton
            icon: "menu"
            tip: "Menu"
            onClicked: {
                const p = menuButton.mapToItem(null, menuButton.width - 270, menuButton.height + 4)
                bar.browser.showSiteAppMenu(p.x, p.y)
            }
        }
        WindowButtons { browser: bar.browser }
    }

    Rectangle {
        anchors.bottom: parent.bottom
        height: 2
        radius: 1
        color: Theme.accent
        visible: bar.browser.view ? bar.browser.view.loading : false
        width: bar.browser.view ? parent.width * bar.browser.view.loadProgress / 100 : 0
    }
}
