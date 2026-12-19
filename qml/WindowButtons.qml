// Minimize, maximize and close, for a window's title bar.
import QtQuick
import Hermod

Row {
    id: buttons

    property var browser
    spacing: 6

    IconButton {
        icon: "minus"
        iconSize: 14
        tip: "Minimize"
        onClicked: buttons.browser.showMinimized()
    }
    IconButton {
        icon: buttons.browser.maximized ? "restore" : "maximize"
        iconSize: 13
        tip: buttons.browser.maximized ? "Restore" : "Maximize"
        onClicked: buttons.browser.toggleMaximized()
    }
    IconButton {
        icon: "close"
        iconSize: 14
        danger: true
        tip: "Close window"
        onClicked: buttons.browser.close()
    }
}
