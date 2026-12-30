// Keyboard shortcuts: every one Hermod has, the keys it starts with, and the
// ones chosen in Settings (KeysView), kept in Prefs keyboardShortcuts as JSON:
// { id: [keys] }, [] for one switched off. Shortcuts, the menu and buttons'
// tips all take their keys from here (map, label, tip).
pragma Singleton
import QtQuick
import Hermod

QtObject {
    id: keys

    readonly property var groups: ["Tabs", "Windows", "The page", "Finding and zoom", "Panels"]
    readonly property var actions: [
        { id: "newTab", group: "Tabs", label: "New tab", keys: ["Ctrl+T"] },
        { id: "closeTab", group: "Tabs", label: "Close the tab", keys: ["Ctrl+W", "Ctrl+F4"] },
        { id: "reopenTab", group: "Tabs", label: "Open the tab or window closed last", keys: ["Ctrl+Shift+T"] },
        { id: "nextTab", group: "Tabs", label: "Next tab", keys: ["Ctrl+Tab", "Ctrl+PgDown"] },
        { id: "previousTab", group: "Tabs", label: "Previous tab", keys: ["Ctrl+Shift+Tab", "Ctrl+Backtab", "Ctrl+PgUp"] },
        { id: "tab1", group: "Tabs", label: "First tab", keys: ["Ctrl+1"] },
        { id: "tab2", group: "Tabs", label: "Second tab", keys: ["Ctrl+2"] },
        { id: "tab3", group: "Tabs", label: "Third tab", keys: ["Ctrl+3"] },
        { id: "tab4", group: "Tabs", label: "Fourth tab", keys: ["Ctrl+4"] },
        { id: "tab5", group: "Tabs", label: "Fifth tab", keys: ["Ctrl+5"] },
        { id: "tab6", group: "Tabs", label: "Sixth tab", keys: ["Ctrl+6"] },
        { id: "tab7", group: "Tabs", label: "Seventh tab", keys: ["Ctrl+7"] },
        { id: "tab8", group: "Tabs", label: "Eighth tab", keys: ["Ctrl+8"] },
        { id: "lastTab", group: "Tabs", label: "Last tab", keys: ["Ctrl+9"] },
        { id: "moveTabLeft", group: "Tabs", label: "Move the tab left", keys: ["Ctrl+Shift+PgUp"] },
        { id: "moveTabRight", group: "Tabs", label: "Move the tab right", keys: ["Ctrl+Shift+PgDown"] },
        { id: "searchTabs", group: "Tabs", label: "Search tabs", keys: ["Ctrl+Shift+A"] },
        { id: "duplicateTab", group: "Tabs", label: "Duplicate the tab", keys: [] },
        { id: "pinTab", group: "Tabs", label: "Pin or unpin the tab", keys: [] },
        { id: "muteTab", group: "Tabs", label: "Mute the tab or turn its sound on", keys: [] },
        { id: "bookmarkAllTabs", group: "Tabs", label: "Bookmark all tabs", keys: [] },
        { id: "splitView", group: "Tabs", label: "Split view", keys: ["Ctrl+Alt+S"] },

        { id: "newWindow", group: "Windows", label: "New window", keys: ["Ctrl+N"] },
        { id: "newPrivateWindow", group: "Windows", label: "New private window", keys: ["Ctrl+Shift+N"] },
        { id: "fullScreen", group: "Windows", label: "Full screen", keys: ["F11"] },
        { id: "quit", group: "Windows", label: "Quit Hermod", keys: ["Ctrl+Q"] },

        { id: "addressBar", group: "The page", label: "Go to the address bar", keys: ["Ctrl+L", "Alt+D"] },
        { id: "switchFocus", group: "The page", label: "Between the address bar and the page", keys: ["F6"] },
        { id: "back", group: "The page", label: "Back", keys: ["Alt+Left", "Back"] },
        { id: "forward", group: "The page", label: "Forward", keys: ["Alt+Right", "Forward"] },
        { id: "reload", group: "The page", label: "Reload", keys: ["F5", "Ctrl+R"] },
        { id: "hardReload", group: "The page", label: "Reload, all of it again", keys: ["Ctrl+Shift+R", "Shift+F5"] },
        { id: "bookmark", group: "The page", label: "Bookmark the page", keys: ["Ctrl+D"] },
        { id: "reader", group: "The page", label: "Reader view", keys: ["F9", "Ctrl+Alt+R"] },
        { id: "pip", group: "The page", label: "Picture-in-picture", keys: ["Ctrl+Alt+P"] },
        { id: "readAloud", group: "The page", label: "Read aloud", keys: ["Ctrl+Alt+A"] },
        { id: "screenshot", group: "The page", label: "Take a screenshot", keys: ["Ctrl+Shift+S"] },
        { id: "print", group: "The page", label: "Print", keys: ["Ctrl+P"] },
        { id: "viewSource", group: "The page", label: "The page's source", keys: ["Ctrl+U"] },
        { id: "devTools", group: "The page", label: "Developer tools", keys: ["F12", "Ctrl+Shift+I"] },

        { id: "find", group: "Finding and zoom", label: "Find on page", keys: ["Ctrl+F"] },
        { id: "findNext", group: "Finding and zoom", label: "Find the next one", keys: ["F3", "Ctrl+G"] },
        { id: "findPrevious", group: "Finding and zoom", label: "Find the one before", keys: ["Shift+F3", "Ctrl+Shift+G"] },
        { id: "zoomIn", group: "Finding and zoom", label: "Zoom in", keys: ["Ctrl+=", "Ctrl++"] },
        { id: "zoomOut", group: "Finding and zoom", label: "Zoom out", keys: ["Ctrl+-"] },
        { id: "zoomReset", group: "Finding and zoom", label: "Actual size", keys: ["Ctrl+0"] },

        { id: "history", group: "Panels", label: "History", keys: ["Ctrl+H"] },
        { id: "bookmarks", group: "Panels", label: "Bookmarks", keys: ["Ctrl+Shift+O"] },
        { id: "downloads", group: "Panels", label: "Downloads", keys: ["Ctrl+J"] },
        { id: "clearData", group: "Panels", label: "Clear browsing data", keys: ["Ctrl+Shift+Del"] },
        { id: "settings", group: "Panels", label: "Settings", keys: ["Ctrl+,"] },
        { id: "extensions", group: "Panels", label: "Extensions", keys: ["Ctrl+Shift+E"] },
        { id: "usage", group: "Panels", label: "Memory and processor", keys: ["Shift+Esc"] },
        { id: "bookmarksBar", group: "Panels", label: "Show or hide the bookmarks bar", keys: ["Ctrl+Shift+B"] }
    ]

    // Keys that stay as they are: moving around and leaving things.
    readonly property var fixed: ["Tab", "Shift+Tab", "Backtab", "Shift+Backtab", "Esc", "Escape", "Return", "Enter", "Space",
                                  "Up", "Down", "Left", "Right", "Del", "Delete", "Menu", "Shift+F10", "Backspace"]

    function changes() {
        try {
            const o = JSON.parse(Prefs.values.keyboardShortcuts || "{}")
            return o && typeof o === "object" && !Array.isArray(o) ? o : {}
        } catch (e) {
            return {}
        }
    }
    // id -> the keys it has now.
    readonly property var map: {
        const changed = changes()
        const m = {}
        for (const a of actions)
            m[a.id] = Array.isArray(changed[a.id]) ? changed[a.id].filter(k => typeof k === "string") : a.keys
        return m
    }
    function action(id) { return actions.find(a => a.id === id) || null }
    function of(id) { return map[id] || [] }
    // The first of them as people write it, for menus and tips ("" if none).
    function label(id) {
        const k = of(id)
        return k.length > 0 ? Backend.keysText(k[0]) : ""
    }
    function tip(text, id) {
        const l = label(id)
        return l !== "" ? text + " (" + l + ")" : text
    }
    function isChanged(id) { return changes().hasOwnProperty(id) }
    function same(a, b) {
        return a.length === b.length && a.every((k, i) => Backend.normalKeys(k) === Backend.normalKeys(b[i]))
    }
    function set(id, list) {
        const c = changes()
        const a = action(id)
        if (a && same(list, a.keys))
            delete c[id]
        else
            c[id] = list
        Prefs.values.keyboardShortcuts = Object.keys(c).length > 0 ? JSON.stringify(c) : ""
    }
    // Back to its first keys, taken from any other action that has them now;
    // gives [{ keys, other }] for those.
    function reset(id) {
        const c = changes()
        delete c[id]
        const taken = []
        const a = action(id)
        for (const k of (a ? a.keys : [])) {
            const n = Backend.normalKeys(k)
            for (const b of actions) {
                if (b.id === id)
                    continue
                const now = Array.isArray(c[b.id]) ? c[b.id] : b.keys
                if (now.some(x => Backend.normalKeys(x) === n)) {
                    const left = now.filter(x => Backend.normalKeys(x) !== n)
                    if (same(left, b.keys))
                        delete c[b.id]
                    else
                        c[b.id] = left
                    taken.push({ keys: k, other: b.id })
                }
            }
        }
        Prefs.values.keyboardShortcuts = Object.keys(c).length > 0 ? JSON.stringify(c) : ""
        return taken
    }
    function resetAll() { Prefs.values.keyboardShortcuts = "" }
    // The action these keys belong to now ("" if none), however they're written.
    function owner(keysText, except) {
        const n = Backend.normalKeys(keysText)
        for (const a of actions)
            if (a.id !== except && of(a.id).some(k => Backend.normalKeys(k) === n))
                return a.id
        return ""
    }
    function isFixed(keysText) {
        const n = Backend.normalKeys(keysText)
        return fixed.some(k => Backend.normalKeys(k) === n)
    }
    // Keys pressed as a shortcut: with Ctrl, Alt or Super, or a function key.
    function usable(keysText) {
        return /(^|\+)(Ctrl|Alt|Meta)\+/.test(keysText) || /(^|\+)F([1-9]|1[0-9]|2[0-4])$/.test(keysText)
            || /^(Back|Forward|Media|Zoom|Search|Favorites|Home Page|Refresh)/.test(keysText)
    }
}
