// "example.com wants to use your camera": Allow or Block. A site gets
// nothing unless you allow it. Qt remembers the answer for notifications,
// location, the clipboard and fonts (in private windows until the last one
// closes); camera, microphone, screen and mouse lock are asked every time.
import QtQuick
import QtQuick.Layouts
import QtWebEngine
import Hermod

Rectangle {
    id: bar

    property var queue: []
    readonly property bool active: queue.length > 0

    function enqueue(permission) { queue = queue.concat([permission]) }
    function answer(allow) {
        const p = queue[0]
        queue = queue.slice(1)
        if (allow)
            p.grant()
        else
            p.deny()
    }
    function what(p) {
        switch (p.permissionType) {
        case WebEnginePermission.PermissionType.MediaAudioCapture: return "use your microphone"
        case WebEnginePermission.PermissionType.MediaVideoCapture: return "use your camera"
        case WebEnginePermission.PermissionType.MediaAudioVideoCapture: return "use your camera and microphone"
        case WebEnginePermission.PermissionType.DesktopVideoCapture: return "see your screen"
        case WebEnginePermission.PermissionType.DesktopAudioVideoCapture: return "see your screen and hear its sound"
        case WebEnginePermission.PermissionType.MouseLock: return "hide and lock your mouse pointer"
        case WebEnginePermission.PermissionType.Notifications: return "show notifications"
        case WebEnginePermission.PermissionType.Geolocation: return "know your location"
        case WebEnginePermission.PermissionType.ClipboardReadWrite: return "read what you copied"
        case WebEnginePermission.PermissionType.LocalFontsAccess: return "see the fonts on this computer"
        }
        return "use a feature of this computer"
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

    RowLayout {
        id: row
        anchors.centerIn: parent
        width: Math.min(implicitWidth, bar.width - 32)
        spacing: 12

        Icon { name: "shield"; size: 18; color: Theme.accent }
        Text {
            Layout.fillWidth: true
            text: bar.active ? "<b>" + Backend.host(bar.queue[0].origin.toString()) + "</b> wants to " + bar.what(bar.queue[0]) : ""
            textFormat: Text.StyledText
            elide: Text.ElideRight
            color: Theme.text
            font.pixelSize: Theme.px(13)
        }
        Btn { text: "Block"; onClicked: bar.answer(false) }
        Btn { text: "Allow"; primary: true; onClicked: bar.answer(true) }
    }
}
