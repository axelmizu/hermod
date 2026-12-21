// Put in a Popup (popupFocus: PopupFocus { popup: thePopup }): when it opens,
// its first control takes the keyboard focus, so Tab, Space and Escape work
// at once; when it closes, the focus goes back where it was.
import QtQuick

QtObject {
    id: pf

    property var popup
    property Item before: null
    // Called by a popup's action that moves the focus itself.
    function forget() { before = null }

    property Connections watch: Connections {
        target: pf.popup
        function onAboutToShow() {
            const w = pf.popup.contentItem ? pf.popup.contentItem.Window.window : null
            pf.before = w ? w.activeFocusItem : null
        }
        function onOpened() {
            const content = pf.popup.contentItem
            if (!content)
                return
            const f = content.nextItemInFocusChain(true)
            for (let p = f; p; p = p.parent) {
                if (p === content) {
                    f.forceActiveFocus(Qt.PopupFocusReason)
                    return
                }
            }
        }
        function onClosed() {
            if (pf.before && pf.before.visible)
                pf.before.forceActiveFocus(Qt.PopupFocusReason)
            pf.before = null
        }
    }
}
