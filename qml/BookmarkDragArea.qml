// The mouse area of a bookmark or folder in the bookmarks bar or panel. It
// also drags it to move it: pressed and pulled a few pixels, the item's
// label follows the pointer (BrowserWindow.startBookmarkDrag) until it's let
// go over a place (the DropAreas there move it). A drag is no click: the
// owner's onClicked looks at dragged.
import QtQuick
import Hermod

MouseArea {
    id: area

    property var browser
    property var item              // { kind: "folder", id, name } or { kind: "bookmark", url, title }
    property point pressedAt
    property bool dragged: false   // this press became a drag

    hoverEnabled: true
    // The bar and panel scroll with the wheel; a pull moves the item.
    preventStealing: true

    // From the keyboard or a screen reader: what a left click does, and what
    // a right click opens (the context menu key or Shift+F10).
    signal activated()
    signal menuRequested()
    activeFocusOnTab: true
    Accessible.role: Accessible.Button
    Accessible.name: !item ? "" : item.kind === "folder" ? "Folder " + item.name : (item.title || Backend.siteName(item.url))
    Accessible.description: item && item.kind !== "folder" ? Backend.displayUrl(item.url) : ""
    Accessible.onPressAction: activated()
    Keys.onSpacePressed: activated()
    Keys.onReturnPressed: activated()
    Keys.onEnterPressed: activated()
    Keys.onMenuPressed: menuRequested()
    Keys.onPressed: function (event) {
        if (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier)) {
            menuRequested()
            event.accepted = true
        }
    }
    FocusRing {
        target: area
        cornerRadius: area.parent && area.parent.radius !== undefined ? area.parent.radius : 5
    }

    onPressed: function (mouse) {
        pressedAt = Qt.point(mouse.x, mouse.y)
        dragged = false
    }
    onPositionChanged: function (mouse) {
        if (!(mouse.buttons & Qt.LeftButton) || !browser || !item)
            return
        const p = mapToItem(null, mouse.x, mouse.y)
        if (!dragged) {
            if (Math.abs(mouse.x - pressedAt.x) + Math.abs(mouse.y - pressedAt.y) < Qt.styleHints.startDragDistance)
                return
            dragged = true
            browser.startBookmarkDrag(item, p.x, p.y)
        } else {
            browser.moveBookmarkDrag(p.x, p.y)
        }
    }
    onReleased: if (dragged) browser.dropBookmark()
    onCanceled: if (dragged) browser.cancelBookmarkDrag()
    // Gone in the middle of a drag (its list changed): the drag ends.
    Component.onDestruction: {
        if (dragged && browser && Store.sameItem(browser.draggedBookmark, item))
            browser.cancelBookmarkDrag()
    }
}
