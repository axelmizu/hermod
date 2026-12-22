// Line icons drawn as vector paths on a 24-unit grid, coloured like text.
import QtQuick
import QtQuick.Shapes

Item {
    id: icon

    property string name
    property color color: Theme.text
    property real size: 16
    property real strokeWidth: 1.9
    property bool filled: false

    implicitWidth: size
    implicitHeight: size

    readonly property var paths: ({
        "back": "M15 18L9 12L15 6",
        "forward": "M9 18L15 12L9 6",
        "up": "M6 15L12 9L18 15",
        "down": "M6 9L12 15L18 9",
        "reload": "M20.5 12A8.5 8.5 0 1 1 12 3.5C14.4 3.5 16.6 4.5 18.2 6.1L20.5 8.5M20.5 3.5V8.5H15.5",
        "close": "M6.5 6.5L17.5 17.5M17.5 6.5L6.5 17.5",
        "plus": "M12 5V19M5 12H19",
        "minus": "M5.5 12H18.5",
        "star": "M12 3.6L14.6 8.9L20.4 9.7L16.2 13.8L17.2 19.6L12 16.9L6.8 19.6L7.8 13.8L3.6 9.7L9.4 8.9Z",
        "download": "M12 4V15M7.5 10.5L12 15L16.5 10.5M5 19.5H19",
        "menu": "M4.5 7H19.5M4.5 12H19.5M4.5 17H19.5",
        "key": "M3.5 15.5A4.2 4.2 0 1 0 11.9 15.5A4.2 4.2 0 1 0 3.5 15.5ZM10.8 12.6L20 3.5M16.6 6.9L19.4 9.7M13.6 9.9L15.6 11.9",
        "eye": "M2.5 12C4.6 7.8 8 5.7 12 5.7C16 5.7 19.4 7.8 21.5 12C19.4 16.2 16 18.3 12 18.3C8 18.3 4.6 16.2 2.5 12ZM9.2 12A2.8 2.8 0 1 0 14.8 12A2.8 2.8 0 1 0 9.2 12Z",
        "eye-off": "M2.5 12C4.6 7.8 8 5.7 12 5.7C16 5.7 19.4 7.8 21.5 12C19.4 16.2 16 18.3 12 18.3C8 18.3 4.6 16.2 2.5 12ZM4.5 19.5L19.5 4.5",
        "lock": "M8 11V8A4 4 0 0 1 16 8V11M6.5 11H17.5V20H6.5Z",
        "warning": "M12 4L21 19.5H3ZM12 10V13.8M12 16.6V16.8",
        "search": "M10.5 4A6.5 6.5 0 1 0 10.5 17A6.5 6.5 0 1 0 10.5 4ZM15.4 15.4L20 20",
        "history": "M3.5 12A8.5 8.5 0 1 0 12 3.5C9.6 3.5 7.4 4.5 5.8 6.1L3.5 8.5M3.5 3.5V8.5H8.5M12 7.5V12L15 14",
        "bookmark": "M7 4H17V20L12 16L7 20Z",
        "sliders": "M4 7H13M17 7H20M15 5V9M4 17H7M11 17H20M9 15V19",
        "private": "M3.5 10.5H20.5M6.5 10.5L8.5 5H15.5L17.5 10.5M4 16A3 3 0 1 0 10 16A3 3 0 1 0 4 16ZM14 16A3 3 0 1 0 20 16A3 3 0 1 0 14 16ZM10 16H14",
        "window": "M4 5H20V19H4ZM4 9H20",
        "share-screen": "M3.5 5H20.5V16H3.5ZM9 20H15M12 16V20M12 13V8.2M9.6 10.4L12 8L14.4 10.4",
        "computer": "M3.5 5H20.5V16H3.5ZM9 20H15M12 16V20",
        "maximize": "M6.5 6.5H17.5V17.5H6.5Z",
        "restore": "M9 9H18V18H9ZM6 15V6H15",
        "expand": "M4 9V4H9M15 4H20V9M20 15V20H15M9 20H4V15",
        "globe": "M3 12A9 9 0 1 0 21 12A9 9 0 1 0 3 12ZM3.5 9H20.5M3.5 15H20.5M12 3C9.2 6 9.2 18 12 21C14.8 18 14.8 6 12 3",
        "folder": "M3.5 6.5H9.5L11.5 8.5H20.5V18.5H3.5Z",
        "file": "M14 3.5H6.5V20.5H17.5V7ZM14 3.5V7H17.5",
        "trash": "M4.5 7H19.5M9.5 7V4.5H14.5V7M6.5 7L7.5 19.5H16.5L17.5 7",
        "shield": "M12 3L19.5 6V11.5C19.5 16 16.3 19.4 12 21C7.7 19.4 4.5 16 4.5 11.5V6Z",
        "copy": "M8.5 8.5H19.5V19.5H8.5ZM15.5 8.5V4.5H4.5V15.5H8.5",
        "external": "M13.5 4.5H19.5V10.5M19.5 4.5L11 13M17.5 14V19.5H4.5V6.5H10",
        "check": "M5 12.5L10 17.5L19 7",
        "pause": "M9 6V18M15 6V18",
        "translate": "M3 6H13.5M8.2 4V6M11 6C10.2 9.6 7.4 12.6 3.6 14M5.8 6.2C6.6 9.2 8.6 11.4 11.4 12.8M12.4 20L16.6 10L20.8 20M13.9 16.6H19.3",
        "pip": "M20 10.5V5H4V18H10M13 13H21V19H13Z",
        "pipback": "M20 12V18.5H4V5.5H11M19.5 4.5L13 11M13 6.5V11H17.5",
        "skipback": "M5 4.5V9.5H10M5.4 9.5A8 8 0 1 1 4 13.5",
        "skipahead": "M19 4.5V9.5H14M18.6 9.5A8 8 0 1 0 20 13.5",
        "play": "M8 5.5L18.5 12L8 18.5Z",
        "previous": "M18 6L9.5 12L18 18ZM6.5 6V18",
        "next": "M6 6L14.5 12L6 18ZM17.5 6V18",
        "speaker": "M4 9.5H7.5L12 5.5V18.5L7.5 14.5H4ZM15.5 9A4 4 0 0 1 15.5 15M18 6.5A7.5 7.5 0 0 1 18 17.5",
        "mute": "M4 9.5H7.5L12 5.5V18.5L7.5 14.5H4ZM16 9.5L21 14.5M21 9.5L16 14.5",
        "spinner": "M12 3.5A8.5 8.5 0 0 1 20.5 12",
        "puzzle": "M5 8.5H9V7A2 2 0 0 1 13 7V8.5H17V12.5H18.5A2 2 0 0 1 18.5 16.5H17V20H13V18.5A2 2 0 0 0 9 18.5V20H5V16H6.5A2 2 0 0 0 6.5 12H5Z",
        "user": "M8 8.5A4 4 0 1 0 16 8.5A4 4 0 1 0 8 8.5ZM4.5 20C5 16 8 14.5 12 14.5C16 14.5 19 16 19.5 20",
        "apps": "M4 6H20V19H4ZM4 10H20M7 8H7.2M9.5 8H9.7M9 14.5H15M12 11.8V17.2",
        "phone": "M7.5 3H16.5V21H7.5ZM11 18H13",
        "send": "M4 11.5L20 4L14.5 20L11 13ZM11 13L20 4",
        "attach": "M19.5 11.5L12 19A4.6 4.6 0 0 1 5.5 12.5L13 5A3.1 3.1 0 0 1 17.4 9.4L10.2 16.6A1.5 1.5 0 0 1 8 14.4L14.5 8",
        "ungroup": "M4 4H11V11H4ZM13 13H20V20H13ZM14.5 4.5L19.5 9.5M19.5 4.5L14.5 9.5",
        "group": "M4 4H11V11H4ZM13 4H20V11H13ZM4 13H11V20H4ZM13 13H20V20H13Z",
        "split": "M4 5H20V19H4ZM12 5V19",
        "swap": "M4 9H19M15 5L19 9L15 13M20 16H5M9 12.5L5 16L9 19.5",
        "sidebar": "M4 5H20V19H4ZM9.5 5V19",
        "home": "M4 11L12 4.5L20 11M6.5 9V19.5H17.5V9",
        "pin": "M9 4H15M10 4V10L7 14H17L14 10V4M12 14V20",
        "gauge": "M4.2 17.5A8.5 8.5 0 1 1 19.8 17.5M12 14.5l3.8-4.6M12 14.5h.01",
        "moon": "M20 14.5A8 8 0 1 1 9.5 4A6.5 6.5 0 0 0 20 14.5Z",
        "book": "M12 6.5C10 5 7 4.6 3.5 5V18.5C7 18.1 10 18.5 12 20C14 18.5 17 18.1 20.5 18.5V5C17 4.6 14 5 12 6.5ZM12 6.5V20",
        "glasses": "M3 14A3.5 3.5 0 1 0 10 14A3.5 3.5 0 1 0 3 14ZM14 14A3.5 3.5 0 1 0 21 14A3.5 3.5 0 1 0 14 14ZM10 14C10.8 13 13.2 13 14 14M3.3 12.6L5.5 6.5M20.7 12.6L18.5 6.5",
        "camera": "M3.5 8H7.5L9 5.5H15L16.5 8H20.5V19H3.5ZM9 13.3A3 3 0 1 0 15 13.3A3 3 0 1 0 9 13.3Z"
    })

    Shape {
        width: 24
        height: 24
        anchors.centerIn: parent
        scale: icon.size / 24
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeColor: icon.color
            strokeWidth: icon.strokeWidth
            fillColor: icon.filled ? icon.color : "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg { path: icon.paths[icon.name] || "" }
        }
    }
}
