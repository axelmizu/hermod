// What a page asks in a box of its own: a message (alert), a question
// (confirm), some text (prompt), whether it may be left with something
// unsaved, or a user name and password (a router, a protected page). It
// covers its own tab only, so the others and the toolbar still work.
import QtQuick
import QtQuick.Layouts
import QtWebEngine
import Hermod

Rectangle {
    id: dialog

    property var request: null
    property string kind: ""      // "alert", "confirm", "prompt", "leave", "login"
    readonly property bool active: request !== null
    readonly property string site: request ? Backend.siteName(String(kind === "login" ? request.url : request.securityOrigin)) : ""
    readonly property bool insecure: kind === "login" && request !== null && /^http:\/\/(?!localhost\b|127\.|\[::1\])/i.test(String(request.url))
    signal answered(string kind, bool yes)

    function ask(what, newRequest) {
        if (active)
            answer(false)
        kind = what
        first.text = what === "prompt" ? newRequest.defaultText : ""
        second.text = ""
        request = newRequest
        if (Backend.debugConsole())
            console.log("[dialog]", what, "from", site)
        Qt.callLater(takeFocus)
    }
    function takeFocus() {
        if (!active || !visible)
            return
        if (first.visible) {
            first.input.forceActiveFocus()
            first.input.selectAll()
        } else {
            yes.forceActiveFocus()
        }
    }
    function answer(ok) {
        const r = request, what = kind
        if (!r)
            return
        // Gone before the page goes on: it may ask again at once.
        request = null
        const text = first.text, password = second.text
        first.text = second.text = ""
        if (!ok)
            r.dialogReject()
        else if (what === "login")
            r.dialogAccept(text, password)
        else if (what === "prompt")
            r.dialogAccept(text)
        else
            r.dialogAccept()
        answered(what, ok)
    }
    // The page went away: nobody is waiting for the answer.
    function drop() { request = null }

    visible: active
    onVisibleChanged: if (visible) Qt.callLater(takeFocus)
    z: 8
    color: Theme.alpha("#000000", 0.45)
    Keys.onEscapePressed: answer(false)

    MouseArea { anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.AllButtons; onWheel: wheel => wheel.accepted = true }

    component Field: Rectangle {
        property alias text: input.text
        property alias input: input
        property string label
        Layout.fillWidth: true
        implicitHeight: 34
        radius: 9
        color: input.activeFocus ? Theme.surface : Theme.alpha(Theme.text, 0.06)
        border.color: input.activeFocus ? Theme.accent : Theme.alpha(Theme.border, 0.8)
        TextInput {
            id: input
            anchors.fill: parent
            anchors.leftMargin: 11
            anchors.rightMargin: 11
            verticalAlignment: TextInput.AlignVCenter
            color: Theme.text
            selectionColor: Theme.alpha(Theme.accent, 0.4)
            font.pixelSize: Theme.px(13)
            clip: true
            selectByMouse: true
            activeFocusOnTab: true
            Accessible.name: parent.label
            Keys.onReturnPressed: dialog.answer(true)
            Keys.onEnterPressed: dialog.answer(true)
        }
    }

    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.max(12, Math.min(90, (parent.height - height) / 2))
        width: Math.min(460, parent.width - 24)
        height: Math.min(column.implicitHeight + 36, parent.height - 24)
        radius: 14
        color: Theme.surface
        border.color: Theme.border

        ColumnLayout {
            id: column
            anchors.fill: parent
            anchors.margins: 18
            spacing: 10

            Text {
                id: heading
                Layout.fillWidth: true
                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                textFormat: Text.PlainText
                text: dialog.kind === "leave" ? "Leave this page?"
                    : dialog.kind === "login" ? "Sign in to " + dialog.site
                    : dialog.site !== "" ? dialog.site + " says" : "This page says"
                color: Theme.text
                font.pixelSize: Theme.px(15)
                font.weight: Font.DemiBold
            }
            // The page's own words: any length, never read as formatting.
            Flickable {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: Math.min(message.implicitHeight, 260)
                visible: message.text !== ""
                contentHeight: message.implicitHeight
                interactive: contentHeight > height
                boundsBehavior: Flickable.StopAtBounds
                clip: true
                Text {
                    id: message
                    width: parent.width
                    wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                    textFormat: Text.PlainText
                    text: !dialog.request ? ""
                        : dialog.kind === "leave" ? "What you typed or changed on it may not be saved."
                        : dialog.kind === "login" ? (dialog.request.type === AuthenticationDialogRequest.AuthenticationTypeProxy ? "The proxy " + dialog.request.proxyHost + " asks for a user name and password."
                                                     : dialog.request.realm !== "" ? "The site calls this “" + dialog.request.realm.substring(0, 120) + "”." : "")
                        : dialog.request.message.substring(0, 5000)
                    color: Theme.subtext
                    font.pixelSize: Theme.px(13)
                }
            }
            Text {
                visible: dialog.insecure
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: "The connection isn't secure: others on the network could read the password."
                color: Theme.warning
                font.pixelSize: Theme.px(12)
            }
            Text { visible: dialog.kind === "login"; text: "User name"; color: Theme.subtext; font.pixelSize: Theme.px(11) }
            Field { id: first; visible: dialog.kind === "login" || dialog.kind === "prompt"; label: dialog.kind === "login" ? "User name" : message.text }
            Text { visible: dialog.kind === "login"; text: "Password"; color: Theme.subtext; font.pixelSize: Theme.px(11) }
            Field { id: second; visible: dialog.kind === "login"; label: "Password"; input.echoMode: TextInput.Password }
            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 6
                spacing: 10
                Item { Layout.fillWidth: true }
                Btn {
                    visible: dialog.kind !== "alert"
                    text: dialog.kind === "leave" ? "Stay" : "Cancel"
                    onClicked: dialog.answer(false)
                }
                Btn {
                    id: yes
                    primary: true
                    text: dialog.kind === "leave" ? "Leave" : dialog.kind === "login" ? "Sign in" : "OK"
                    onClicked: dialog.answer(true)
                }
            }
        }
    }

    Spoken { text: heading.text + ". " + message.text }
}
