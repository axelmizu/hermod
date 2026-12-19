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
    width: Math.min(parent.width - 24, row.implicitWidth + 32)
    height: 54
    radius: 12
    color: Theme.surface
    border.color: Theme.border

    MouseArea { anchors.fill: parent }

    RowLayout {
        id: row
        anchors.centerIn: parent
        width: Math.min(implicitWidth, bar.width - 32)
        spacing: 12

        Icon { name: "key"; size: 18; color: Theme.accent }
        Text {
            Layout.fillWidth: true
            // The name comes from the page: never read as formatting.
            textFormat: Text.PlainText
            text: !bar.login ? ""
                  : (bar.action === "update" ? "Update the saved password" : "Save the password")
                    + (bar.login.username !== "" ? " of " + bar.login.username : "") + " for " + Backend.host(bar.login.url) + "?"
            elide: Text.ElideRight
            color: Theme.text
            font.pixelSize: Theme.px(13)
        }
        Btn {
            visible: bar.action === "save"
            text: "Never here"
            onClicked: {
                Passwords.neverFor(bar.login.url)
                bar.dismiss()
            }
        }
        Btn { text: "Not now"; onClicked: bar.dismiss() }
        Btn { text: bar.action === "update" ? "Update" : "Save"; primary: true; onClicked: bar.save() }
    }
}
