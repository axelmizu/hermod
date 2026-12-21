// Signing in with a security key or a passkey on one: Qt WebEngine does the
// work and asks for what it needs (WebEngineWebAuthUxRequest): plug the key
// in and touch it, its PIN, which account, or why it failed. One for each
// tab, over its page.
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls as Controls
import QtWebEngine
import Hermod

Rectangle {
    id: dialog

    property var tab
    property QtObject request: null   // null again if the engine drops it
    property int step: -1
    property string account: ""
    property string pinProblem: ""

    readonly property var steps: WebEngineWebAuthUxRequest.WebAuthUxState
    readonly property var reasons: WebEngineWebAuthUxRequest.RequestFailureReason
    readonly property var pinErrors: WebEngineWebAuthUxRequest.PinEntryError
    readonly property bool collectingPin: step === steps.CollectPin
    readonly property bool choosing: step === steps.SelectAccount
    readonly property bool failed: step === steps.RequestFailed
    // A key without a PIN gets its first one, typed twice.
    readonly property bool newPin: collectingPin && request
            && request.pinRequest.reason !== WebEngineWebAuthUxRequest.PinEntryReason.Challenge

    function open(r) {
        if (request && request !== r)
            request.cancel()
        request = r
        follow()
    }
    function follow() {
        step = request ? request.state : -1
        if (Backend.debugConsole())
            console.log("[key] state", step, request ? request.relyingPartyId : "")
        if (step === steps.Completed || step === steps.Cancelled) {
            request = null
            step = -1
            return
        }
        pin.text = ""
        again.text = ""
        if (collectingPin) {
            pinProblem = problem(request.pinRequest)
            pin.forceActiveFocus()
        }
        if (choosing)
            account = request.userNames.length > 0 ? request.userNames[0] : ""
    }
    function cancel() {
        if (!request)
            return
        const r = request
        request = null
        step = -1
        r.cancel()
        if (tab)
            tab.view.forceActiveFocus()
    }
    function sendPin() {
        if (newPin && pin.text !== again.text) {
            pinProblem = "The two PINs aren't the same."
            return
        }
        if (pin.text.length < request.pinRequest.minPinLength) {
            pinProblem = "The PIN needs at least " + request.pinRequest.minPinLength + " characters."
            return
        }
        const typed = pin.text
        pin.text = ""
        again.text = ""
        request.setPin(typed)
    }

    function problem(p) {
        const left = p.remainingAttempts
        switch (p.error) {
        case pinErrors.WrongPin:
            return "That PIN is wrong." + (left > 0 ? " " + (left === 1 ? "One try" : left + " tries") + " left before the key locks itself." : "")
        case pinErrors.TooShort: return "The PIN needs at least " + p.minPinLength + " characters."
        case pinErrors.InvalidCharacters: return "The key doesn't take some of these characters."
        case pinErrors.SameAsCurrentPin: return "That's the PIN it already has. Choose another."
        case pinErrors.InternalUvLocked: return "The key's fingerprint reader is locked. Use the PIN instead."
        }
        return ""
    }
    function why(reason) {
        switch (reason) {
        case reasons.Timeout: return "It took too long."
        case reasons.KeyNotRegistered: return "This key isn't set up for this site. Try the one you added there."
        case reasons.KeyAlreadyRegistered: return "This key is already set up for this site."
        case reasons.SoftPinBlock: return "Too many wrong PINs. Unplug the key, plug it in again and try once more."
        case reasons.HardPinBlock: return "Too many wrong PINs: the key is locked. It has to be reset with its maker's tool, which deletes what's on it."
        case reasons.AuthenticatorRemovedDuringPinEntry: return "The key was unplugged."
        case reasons.AuthenticatorMissingResidentKeys: return "This key can't hold passkeys."
        case reasons.AuthenticatorMissingUserVerification: return "This key has no PIN or fingerprint, and the site asks for one."
        case reasons.AuthenticatorMissingLargeBlob: return "This key can't store what the site asks for."
        case reasons.NoCommonAlgorithms: return "This key and the site don't understand each other."
        case reasons.StorageFull: return "The key is full. Remove a passkey from it first."
        case reasons.UserConsentDenied: return "It was refused on the key."
        }
        return "The key couldn't be used."
    }
    readonly property bool canRetry: failed && request && [reasons.KeyAlreadyRegistered, reasons.HardPinBlock].indexOf(request.requestFailureReason) < 0

    visible: request !== null
    z: 6
    color: Theme.alpha("#000000", 0.45)

    MouseArea { anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.AllButtons; onWheel: wheel => wheel.accepted = true }
    Keys.onEscapePressed: cancel()

    Connections {
        target: dialog.request
        ignoreUnknownSignals: true
        function onStateChanged() { dialog.follow() }
    }

    component PinField: Controls.TextField {
        Layout.fillWidth: true
        echoMode: TextInput.Password
        maximumLength: 63
        color: Theme.text
        placeholderTextColor: Theme.subtext
        font.pixelSize: Theme.px(14)
        inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
        background: Rectangle {
            implicitHeight: 36
            radius: 8
            color: Theme.alpha(Theme.text, 0.06)
            border.color: parent.activeFocus ? Theme.accent : Theme.alpha(Theme.border, 0.9)
        }
        onAccepted: dialog.sendPin()
        Keys.onEscapePressed: dialog.cancel()
    }

    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: Math.min(80, parent.height * 0.1)
        width: Math.min(420, parent.width - 32)
        height: column.implicitHeight + 40
        radius: 14
        color: Theme.surface
        border.color: Theme.border

        ColumnLayout {
            id: column
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 20
            spacing: 12

            Icon { name: dialog.failed ? "warning" : "key"; size: 34; color: dialog.failed ? Theme.warning : Theme.accent }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: dialog.failed ? "That didn't work"
                    : dialog.choosing ? "Choose an account"
                    : dialog.newPin ? "Give your security key a PIN"
                    : dialog.collectingPin ? "Type your security key's PIN"
                    : dialog.step === dialog.steps.FinishTokenCollection ? "Touch your security key again"
                    : "Use your security key"
                color: Theme.text
                font.pixelSize: Theme.px(18)
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                textFormat: Text.StyledText
                readonly property string site: dialog.request ? "<b>" + dialog.request.relyingPartyId + "</b>" : ""
                text: !dialog.request ? ""
                    : dialog.failed ? dialog.why(dialog.request.requestFailureReason)
                    : dialog.choosing ? "Your key has more than one for " + site + "."
                    : dialog.collectingPin ? "It's the PIN of the key itself, not your password for " + site + ". The site doesn't get it."
                    : dialog.step === dialog.steps.FinishTokenCollection ? "To finish signing in to " + site + "."
                    : site + " asks for it. Plug the key in, then touch it when it blinks."
                color: Theme.subtext
                font.pixelSize: Theme.px(13)
            }

            ColumnLayout {
                Layout.fillWidth: true
                visible: dialog.choosing
                spacing: 4
                Repeater {
                    model: dialog.choosing ? dialog.request.userNames : []
                    delegate: Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: 38
                        radius: 8
                        color: modelData === dialog.account ? Theme.alpha(Theme.accent, 0.18)
                             : pick.containsMouse ? Theme.alpha(Theme.text, 0.08) : Theme.alpha(Theme.text, 0.04)
                        border.color: modelData === dialog.account ? Theme.accent : "transparent"
                        Text {
                            anchors.fill: parent
                            anchors.margins: 10
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                            text: modelData
                            color: Theme.text
                            font.pixelSize: Theme.px(13)
                        }
                        Pressable {
                            role: Accessible.RadioButton
                            checkable: true
                            checked: modelData === dialog.account
                            name: modelData
                            id: pick
                            anchors.fill: parent
                            hoverEnabled: true
                            onActivated: dialog.account = modelData
                        }
                    }
                }
            }

            PinField { id: pin; visible: dialog.collectingPin; placeholderText: dialog.newPin ? "New PIN" : "PIN" }
            PinField { id: again; visible: dialog.newPin; placeholderText: "The same PIN again" }
            Text {
                Layout.fillWidth: true
                visible: dialog.collectingPin && dialog.pinProblem !== ""
                wrapMode: Text.WordWrap
                text: dialog.pinProblem
                color: Theme.danger
                font.pixelSize: Theme.px(12)
            }

            RowLayout {
                Layout.topMargin: 4
                spacing: 8
                Item { Layout.fillWidth: true }
                Btn { text: dialog.failed ? "Close" : "Cancel"; onClicked: dialog.cancel() }
                Btn {
                    visible: dialog.canRetry
                    primary: true
                    text: "Try again"
                    onClicked: dialog.request.retry()
                }
                Btn {
                    visible: dialog.choosing
                    enabled: dialog.account !== ""
                    primary: true
                    text: "Sign in"
                    onClicked: dialog.request.setSelectedAccount(dialog.account)
                }
                Btn {
                    visible: dialog.collectingPin
                    enabled: pin.text !== ""
                    primary: true
                    text: "Continue"
                    onClicked: dialog.sendPin()
                }
            }
        }
    }
}
