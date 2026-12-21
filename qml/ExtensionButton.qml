// An extension's button in the toolbar. Click: its popup (or, without one,
// its options page). Right click: options, manage, switch off.
import QtQuick
import QtQuick.Controls
import Hermod

Rectangle {
    id: btn

    property var ext
    property var browser

    function openPopup() {
        if (ext.popupUrl !== "") {
            const p = btn.mapToItem(browser.contentItem, 0, 0)
            popup.x = Math.min(0, browser.width - 8 - p.x - popup.width)
            popup.open()
        } else if (ext.optionsUrl !== "") {
            browser.newTab(ext.optionsUrl)
        }
    }

    implicitWidth: 32
    implicitHeight: 32
    radius: 8
    color: area.pressed ? Theme.alpha(Theme.text, 0.16)
         : (area.containsMouse || popup.opened) ? Theme.alpha(Theme.text, 0.09) : "transparent"

    Image {
        anchors.centerIn: parent
        width: 18
        height: 18
        source: btn.ext ? btn.ext.icon : ""
        sourceSize: Qt.size(36, 36)
        smooth: true
        visible: status === Image.Ready
    }
    Icon {
        anchors.centerIn: parent
        name: "puzzle"
        visible: !btn.ext || btn.ext.icon === ""
    }

    function showMenu() {
        const p = btn.mapToItem(btn.browser.contentItem, 0, btn.height + 4)
        const items = []
        if (btn.ext.optionsUrl !== "")
            items.push({ text: "Options", icon: "sliders", action: () => btn.browser.newTab(btn.ext.optionsUrl) })
        items.push({ text: "Manage extensions", icon: "puzzle", action: () => btn.browser.panelPage = "extensions" },
                   { text: "Switch off " + btn.ext.name, icon: "close", action: () => btn.browser.app.setExtensionEnabled(btn.ext, false) })
        btn.browser.showMenu(p.x - 270 + btn.width, p.y, items)
    }
    Pressable {
        id: area
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        name: btn.ext ? btn.ext.name : ""
        description: "Extension"
        onClicked: function (mouse) {
            if (mouse.button === Qt.RightButton)
                btn.showMenu()
        }
        onActivated: popup.opened ? popup.close() : btn.openPopup()
        onMenuRequested: btn.showMenu()
    }

    Tip {
        text: btn.ext ? btn.ext.name : ""
        shown: area.containsMouse && !popup.opened
    }

    ExtensionPopup {
        id: popup
        ext: btn.ext
        browser: btn.browser
        y: btn.height + 6
    }
}
