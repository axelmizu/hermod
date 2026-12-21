// An extension's popup (what opens from its toolbar button): the extension's
// own page, sized to fit its contents within Chrome's limits (800 × 600).
import QtQuick
import QtQuick.Controls
import QtWebEngine

Popup {
    id: pop
    property PopupFocus popupFocus: PopupFocus { popup: pop }

    property var ext
    property var browser
    property size pageSize: Qt.size(360, 240)

    function clamp(v, lo, hi) { return Math.max(lo, Math.min(hi, Math.ceil(v))) }

    padding: 1
    width: pageSize.width + 2
    height: pageSize.height + 2
    onAboutToShow: pageSize = Qt.size(360, 240)
    // It isn't updated while it's in use (Main.updateExtensions).
    property bool counted: false
    function count(open) {
        if (open === counted)
            return
        counted = open
        browser.app.extensionPopups += open ? 1 : -1
    }
    onOpened: count(true)
    onClosed: count(false)
    Component.onDestruction: if (browser) count(false)

    background: Rectangle {
        color: Theme.surface
        radius: 12
        border.color: Theme.border
    }

    contentItem: Item {
        clip: true

        Loader {
            id: loader
            anchors.fill: parent
            // A fresh page each time it opens, as in Chrome.
            active: pop.visible
            sourceComponent: WebEngineView {
                profile: pop.browser.app.persistentProfile
                url: pop.ext ? pop.ext.popupUrl : ""
                backgroundColor: "transparent"
                onContentsSizeChanged: {
                    if (contentsSize.width > 0 && contentsSize.height > 0)
                        pop.pageSize = Qt.size(pop.clamp(Math.max(pop.pageSize.width, contentsSize.width), 160, 800),
                                               pop.clamp(Math.max(pop.pageSize.height, contentsSize.height), 60, 600))
                }
                onWindowCloseRequested: pop.close()
                onNewWindowRequested: function (request) {
                    const t = pop.browser.newTab("", false, true, true)
                    request.openIn(t.view)
                    pop.close()
                }
                onContextMenuRequested: function (request) { request.accepted = true }
            }
        }
    }
}
