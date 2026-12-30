// Google's sign-in turned Hermod away (SiteAgent::refused): says that it's
// Google's doing, and opens the site the person was signing in to in another
// browser. That site, not Google's page: a login only counts in the browser
// where its button was pressed.
import QtQuick
import QtQuick.Layouts
import Hermod

Rectangle {
    id: bar

    property var browser
    property var tab
    readonly property bool refused: tab !== null && Backend.signInRefused(tab.url)
    property bool dismissed: false
    // Where to start again, and the browsers it could be in: looked up when
    // the bar shows (one may have been installed since).
    property string address: ""
    property var others: []
    readonly property string site: Backend.siteName(address).replace(/^www\./, "")

    onRefusedChanged: {
        dismissed = false
        if (!refused)
            return
        address = Backend.signInAgainAt(tab.url, tab.signInFrom)
        others = Backend.otherBrowsers()
        if (Backend.debugConsole())
            console.log("[signin] refused; start again at", address, "in", others.map(o => o.id).join(" ") || "(no other browser)")
    }
    function openIn(other) {
        if (Backend.openInOtherBrowser(other.id, address))
            browser.showNotice("Opened " + site + " in " + other.name, "", null, true)
        else
            browser.showNotice(other.name + " couldn't be opened")
    }

    visible: refused && !dismissed
    z: 5
    anchors.horizontalCenter: parent.horizontalCenter
    anchors.top: parent.top
    anchors.topMargin: 10
    readonly property bool narrow: parent.width < 620
    width: Math.min(parent.width - 24, 640)
    height: column.implicitHeight + 28
    radius: 12
    color: Theme.surface
    border.color: Theme.alpha(Theme.accent, 0.55)

    MouseArea { anchors.fill: parent }

    ColumnLayout {
        id: column
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.margins: 16
        spacing: 10

        Text {
            id: heading
            Layout.fillWidth: true
            text: "Google isn't letting Hermod sign in"
            wrapMode: Text.WordWrap
            color: Theme.text
            font.pixelSize: Theme.px(14)
            font.weight: Font.DemiBold
        }
        Text {
            id: explanation
            Layout.fillWidth: true
            // The site's name comes from an address: never read as formatting.
            textFormat: Text.PlainText
            text: "You did nothing wrong, and it isn't about your account: Google only accepts some browsers here. "
                  + (bar.others.length > 0
                     ? "Open " + bar.site + " in another browser and sign in there. You'll be signed in there, not in Hermod."
                       + (bar.tab.isPrivate ? " It won't be a private window." : "")
                     : "Sign in to " + bar.site + " with another browser, such as Firefox (none is installed). Some sites also let you sign in with a password instead of Google.")
            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
            color: Theme.subtext
            font.pixelSize: Theme.px(13)
        }
        Flow {
            Layout.fillWidth: true
            layoutDirection: Qt.RightToLeft
            spacing: 10
            Btn {
                visible: bar.others.length > 0
                text: visible ? "Open in " + bar.others[0].name : ""
                primary: true
                onClicked: bar.openIn(bar.others[0])
            }
            Btn {
                id: more
                visible: bar.others.length > 1
                text: "Another browser…"
                onClicked: {
                    const at = more.mapToItem(null, 0, more.height + 4)
                    bar.browser.showMenu(at.x, at.y, bar.others.slice(1).map(o => ({ text: o.name, icon: "external", action: () => bar.openIn(o) })))
                }
            }
            Btn { text: "Close"; onClicked: bar.dismissed = true }
        }
    }

    Spoken { text: heading.text + ". " + explanation.text }
}
