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
    signal granting(var permission)

    function enqueue(permission) { queue = queue.concat([permission]) }
    function answer(allow) {
        const p = queue[0]
        queue = queue.slice(1)
        if (allow) {
            granting(p)
            p.grant()
        }
        else {
            p.deny()
        }
    }
    function what(p) {
        switch (p.permissionType) {
        case WebEnginePermission.PermissionType.MediaAudioCapture: return "use your microphone"
        case WebEnginePermission.PermissionType.MediaVideoCapture: return "use your camera"
        case WebEnginePermission.PermissionType.MediaAudioVideoCapture: return "use your camera and microphone"
        case WebEnginePermission.PermissionType.DesktopVideoCapture:
        case WebEnginePermission.PermissionType.DesktopAudioVideoCapture: return "see your screen"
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
    // One side of a split view may be narrow: the buttons go under the
    // question, which must always be there to read.
    readonly property bool narrow: parent.width < 620
    width: narrow ? parent.width - 24 : Math.min(parent.width - 24, row.implicitWidth + 32)
    height: Math.max(54, row.implicitHeight + 22)
    radius: 12
    color: Theme.surface
    border.color: Theme.border

    GridLayout {
        id: row
        anchors.centerIn: parent
        width: bar.width - 32
        columns: bar.narrow ? 2 : 3
        columnSpacing: 12
        rowSpacing: 10

        Icon { name: "shield"; size: 18; color: Theme.accent }
        Text {
            id: spokenText
            Layout.fillWidth: true
            text: bar.active ? "<b>" + Backend.siteName(bar.queue[0].origin.toString()) + "</b> wants to " + bar.what(bar.queue[0]) : ""
            textFormat: Text.StyledText
            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
            color: Theme.text
            font.pixelSize: Theme.px(13)
        }
        RowLayout {
            Layout.columnSpan: bar.narrow ? 2 : 1
            Layout.alignment: Qt.AlignRight
            spacing: 12
            Btn { text: "Block"; onClicked: bar.answer(false) }
            Btn { text: "Allow"; primary: true; onClicked: bar.answer(true) }
        }
    }

    Spoken { text: spokenText.text }
}
