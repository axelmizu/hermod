// The right-click menu of a page. items: { text, icon, action, enabled } or
// { separator: true }.
import QtQuick
import QtQuick.Controls

Popup {
    id: menu

    property var items: []

    function openAt(px, py, list) {
        items = list
        x = Math.max(4, Math.min(px, parent.width - width - 4))
        y = Math.max(4, Math.min(py, parent.height - implicitHeight - 4))
        open()
    }

    parent: Overlay.overlay
    width: 270
    padding: 6

    background: Rectangle {
        color: Theme.surface
        radius: 12
        border.color: Theme.border
    }

    contentItem: Column {
        Repeater {
            model: menu.items
            delegate: Item {
                width: menu.availableWidth
                height: modelData.separator ? 9 : 32

                Rectangle {
                    visible: modelData.separator === true
                    anchors.centerIn: parent
                    width: parent.width - 12
                    height: 1
                    color: Theme.alpha(Theme.border, 0.9)
                }
                MenuRow {
                    visible: modelData.separator !== true
                    anchors.fill: parent
                    text: modelData.text || ""
                    icon: modelData.icon || ""
                    enabled: modelData.enabled !== false
                    onTriggered: {
                        menu.close()
                        modelData.action()
                    }
                }
            }
        }
    }
}
