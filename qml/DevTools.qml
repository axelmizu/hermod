// The developer tools (Chromium's inspector) for one tab, in a window of
// their own. F12 or Ctrl+Shift+I opens and closes them; "Inspect" in a
// page's right-click menu opens them at that element.
import QtQuick
import QtWebEngine
import Hermod

Window {
    id: tools

    required property var tab

    width: 1100
    height: 720
    minimumWidth: 480
    minimumHeight: 320
    visible: true
    color: Theme.surface
    title: "Developer tools — " + (tab ? tab.title : "")

    WebEngineView {
        id: inspector
        anchors.fill: parent
        // The tab's own profile: tools for a private tab keep nothing on disk.
        profile: tools.tab.profile
        inspectedView: tools.tab.view
        onLoadingChanged: function (info) {
            if (Backend.debugConsole())
                console.log("[devtools]", info.status === WebEngineView.LoadSucceededStatus ? "loaded" : info.status, info.url)
        }
        onTitleChanged: if (Backend.debugConsole()) console.log("[devtools] title", title)
    }

    Shortcut { sequences: ["F12", "Ctrl+Shift+I"]; onActivated: tools.close() }

    onClosing: {
        inspector.inspectedView = null
        if (tab && tab.devTools === tools)
            tab.devTools = null
        Qt.callLater(() => tools.destroy())
    }
}
