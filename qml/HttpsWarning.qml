// HTTPS-only mode: shown when a site asked for over http:// doesn't offer a
// secure (https://) connection. Going back is the main choice; continuing
// allows the site unsecured until Hermod closes (from a private window,
// until the last private window closes).
import QtQuick
import QtQuick.Layouts
import Hermod

Rectangle {
    id: warning

    property var tab
    property string host: ""
    property string insecureUrl: ""

    function show(url, siteHost) {
        insecureUrl = url
        host = siteHost
    }
    function hide() { host = "" }

    visible: host !== ""
    z: 6
    color: Theme.surface

    MouseArea { anchors.fill: parent }

    // Scrolls where there isn't room for all of it.
    Flickable {
        anchors.fill: parent
        contentWidth: width
        contentHeight: Math.max(height, column.implicitHeight + 48)
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        ColumnLayout {
            id: column
            anchors.centerIn: parent
            width: Math.min(580, parent.width - 48)
            spacing: 14

            Icon { name: "lock"; size: 46; strokeWidth: 1.6; color: Theme.warning }
            Text {
                id: spokenText
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: "This site doesn't offer a secure connection"
                color: Theme.text
                font.pixelSize: Theme.px(24)
                font.weight: Font.Light
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                textFormat: Text.StyledText
                text: "Hermod asked <b>" + warning.host + "</b> for a secure (HTTPS) connection, and it doesn't have one. "
                      + "Over an unsecured connection, others on your network can see what you send and read, "
                      + "and can change the page. Don't type passwords or card details on it."
                color: Theme.subtext
                font.pixelSize: Theme.px(14)
            }
            GridLayout {
                Layout.topMargin: 8
                // One above the other in a narrow side of a split view.
                columns: warning.width < 480 ? 1 : 3
                columnSpacing: 10
                rowSpacing: 10
                Btn {
                    text: warning.tab && warning.tab.view.canGoBack ? "Go back" : "Close tab"
                    primary: true
                    onClicked: {
                        warning.hide()
                        if (warning.tab.view.canGoBack)
                            warning.tab.view.goBack()
                        else
                            warning.tab.browser.closeTab(warning.tab)
                    }
                }
                Item { visible: warning.width >= 480; Layout.fillWidth: true }
                Btn {
                    Layout.maximumWidth: warning.width - 48
                    text: "Continue to the unsecured site"
                    onClicked: {
                        const url = warning.insecureUrl
                        warning.tab.browser.app.allowHttp(warning.host, warning.tab.isPrivate)
                        warning.hide()
                        warning.tab.view.url = url
                    }
                }
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: "Turn this off in Settings → Privacy → Always use secure connections."
                color: Theme.subtext
                font.pixelSize: Theme.px(12)
            }
        }
    }

    Spoken { text: spokenText.text }
}
