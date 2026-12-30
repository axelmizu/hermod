// Shown instead of a page whose site is on one of the lists of known scam
// and malware sites (ScamCheck). Going back is the main choice; opening it
// anyway allows the site until Hermod closes (from a private window, until
// the last private window closes).
import QtQuick
import QtQuick.Layouts
import Hermod

Rectangle {
    id: warning

    property var tab
    property string kind: ""      // "scam" or "malware"; empty: not shown
    property string address: ""
    readonly property string host: Backend.siteName(address)

    function show(url, what) {
        address = url
        kind = what
        if (Backend.debugConsole())
            console.log("[scam] held back", what, host)
    }
    function hide() { kind = "" }

    visible: kind !== ""
    z: 7
    color: Theme.surface

    MouseArea { anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.AllButtons; onWheel: wheel => wheel.accepted = true }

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

            Icon { name: "warning"; size: 46; strokeWidth: 1.6; color: Theme.danger }
            Text {
                id: spokenText
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: warning.kind === "malware" ? "This site is known for harmful downloads" : "This site is known as a scam"
                color: Theme.text
                font.pixelSize: Theme.px(24)
                font.weight: Font.Light
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                textFormat: Text.StyledText
                text: "<b>" + warning.host + "</b> is on a list of "
                      + (warning.kind === "malware" ? "sites that hand out harmful programs. Hermod hasn't opened it. Don't run anything you got from it."
                                                    : "sites that pretend to be somebody else to get passwords, card details or money. Hermod hasn't opened it.")
                color: Theme.subtext
                font.pixelSize: Theme.px(14)
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: "Came here from a message or an email? Open the real site by typing its address yourself."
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
                    // The page the link was on is still there, under the warning.
                    text: warning.tab && !warning.tab.isNewTab ? "Back to safety" : "Close tab"
                    primary: true
                    onClicked: {
                        const empty = warning.tab.isNewTab
                        warning.hide()
                        if (empty)
                            warning.tab.browser.closeTab(warning.tab)
                    }
                }
                Item { visible: warning.width >= 480; Layout.fillWidth: true }
                Btn {
                    text: "Open it anyway"
                    danger: true
                    onClicked: {
                        const url = warning.address
                        warning.tab.browser.app.allowListed(Backend.host(url), warning.tab.isPrivate)
                        warning.hide()
                        warning.tab.view.url = url
                    }
                }
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: "The lists can be wrong. They are on this computer; Hermod doesn't tell anyone which sites you open. Settings → Privacy → Warn about scam and malware sites."
                color: Theme.subtext
                font.pixelSize: Theme.px(12)
            }
        }
    }

    Spoken { text: spokenText.text }
}
