// Stands in for Qt's WebEngineWebAuthUxRequest, to see SecurityKeyDialog
// without a security key (HERMOD_TEST_STEPS "securityKey:<this file>,<state>").
import QtQuick
import QtWebEngine

QtObject {
    id: fake
    property string start: "touch"
    readonly property var steps: WebEngineWebAuthUxRequest.WebAuthUxState
    readonly property var reasons: WebEngineWebAuthUxRequest.RequestFailureReason
    property int state: start === "accounts" ? steps.SelectAccount : start === "pin" || start === "wrongpin" || start === "newpin" ? steps.CollectPin
                      : start === "failed" || start === "locked" ? steps.RequestFailed : steps.NotStarted
    property string relyingPartyId: "login.example"
    property var userNames: ["anna@login.example", "work@login.example", "<b>odd</b> name that goes on and on and on and on and on"]
    property int requestFailureReason: start === "locked" ? reasons.HardPinBlock : reasons.KeyNotRegistered
    property var pinRequest: ({
        reason: start === "newpin" ? WebEngineWebAuthUxRequest.PinEntryReason.Set : WebEngineWebAuthUxRequest.PinEntryReason.Challenge,
        error: start === "wrongpin" ? WebEngineWebAuthUxRequest.PinEntryError.WrongPin : WebEngineWebAuthUxRequest.PinEntryError.NoError,
        minPinLength: 4, remainingAttempts: 3
    })
    function say(what) { console.log("[fake key]", what) }
    function cancel() { say("cancelled"); state = steps.Cancelled }
    function retry() { say("again"); state = steps.NotStarted }
    function setSelectedAccount(name) { say("account " + name); state = steps.Completed }
    function setPin(pin) { say("pin of " + pin.length); state = pin === "1234" ? steps.FinishTokenCollection : steps.RequestFailed }
}
