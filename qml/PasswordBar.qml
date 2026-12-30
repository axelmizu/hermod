// "Save the password of anna for shop.example?", after a login was sent
// (Tab.loginSent). Nothing is kept unless Save or Update is pressed.
import QtQuick
import QtQuick.Layouts
import Hermod

Rectangle {
    id: bar

    property var browser
    property var login: null      // { url, username, password }
    property string action: ""    // "save" or "update"
    readonly property bool active: login !== null

    function ask(newLogin, what) {
        action = what
        login = newLogin
    }
    function dismiss() { login = null }
    function save() {
        const l = login
        const updated = action === "update"
        login = null
        if (Passwords.save(l.url, l.username, l.password))
            browser.showNotice(updated ? "Password updated" : "Password saved", "", null, true)
        else
            browser.showNotice("The password wasn't saved. " + Passwords.problem)
    }

    visible: active
    z: 5
    anchors.horizontalCenter: parent.horizontalCenter
    anchors.top: parent.top
    anchors.topMargin: 10
    // One side of a split view may be narrow: the buttons go under the
    // question, which must always be there to read.
    readonly property bool narrow: parent.width < 620
    width: narrow ? parent.width - 24 : Math.min(parent.width - 24, row.implicitWidth + 32)
    height: Math.max(54, row.implicitHeight + 22)
    radius: 12
    color: Theme.surface
    border.color: Theme.border

    MouseArea { anchors.fill: parent }

    GridLayout {
        id: row
        anchors.centerIn: parent
        width: bar.width - 32
        columns: bar.narrow ? 2 : 3
        columnSpacing: 12
        rowSpacing: 10

        Icon { name: "key"; size: 18; color: Theme.accent }
        Text {
            id: spokenText
            Layout.fillWidth: true
            // The name comes from the page: never read as formatting.
            textFormat: Text.PlainText
            text: !bar.login ? ""
                  : (bar.action === "update" ? "Update the saved password" : "Save the password")
                    + (bar.login.username !== "" ? " of " + bar.login.username : "") + " for " + Backend.siteName(bar.login.url) + "?"
            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
            color: Theme.text
            font.pixelSize: Theme.px(13)
        }
        Flow {
            Layout.columnSpan: bar.narrow ? 2 : 1
            Layout.fillWidth: bar.narrow
            Layout.alignment: Qt.AlignRight
            layoutDirection: Qt.RightToLeft
            spacing: 10
            Btn { text: bar.action === "update" ? "Update" : "Save"; primary: true; onClicked: bar.save() }
            Btn { text: "Not now"; onClicked: bar.dismiss() }
            Btn {
                visible: bar.action === "save"
                text: "Never here"
                onClicked: {
                    Passwords.neverFor(bar.login.url)
                    bar.dismiss()
                }
            }
        }
    }

    Spoken { text: spokenText.text }
}
