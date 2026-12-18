// History, bookmarks, the open tabs, and each site's zoom and dark mode
// choice, in a small SQLite database
// (~/.local/share/valkyrieos/hermod/QML/OfflineStorage). Private windows
// never write here.
pragma Singleton
import QtQuick
import QtQuick.LocalStorage

QtObject {
    id: store

    // Raised after each change, so that views can read again.
    property int historyVersion: 0
    property int bookmarksVersion: 0
    property int zoomVersion: 0
    property int darkVersion: 0

    readonly property var _db: {
        // The name is from before the browser was renamed (it was Heimdall):
        // a new name would start an empty database.
        const d = LocalStorage.openDatabaseSync("heimdall", "", "Hermod history and bookmarks", 50000000)
        d.transaction(function (tx) {
            tx.executeSql("CREATE TABLE IF NOT EXISTS history (url TEXT PRIMARY KEY, title TEXT, visits INTEGER, last INTEGER)")
            tx.executeSql("CREATE INDEX IF NOT EXISTS history_last ON history(last)")
            tx.executeSql("CREATE TABLE IF NOT EXISTS bookmarks (url TEXT PRIMARY KEY, title TEXT, added INTEGER)")
            tx.executeSql("CREATE TABLE IF NOT EXISTS session (pos INTEGER, url TEXT, title TEXT)")
            // Since 0.1.4: the tab's window, whether it's pinned, and whether
            // it was the window's open tab.
            const columns = []
            const info = tx.executeSql("PRAGMA table_info(session)")
            for (let i = 0; i < info.rows.length; i++)
                columns.push(info.rows.item(i).name)
            for (const column of ["win", "pinned", "active"])
                if (columns.indexOf(column) < 0)
                    tx.executeSql("ALTER TABLE session ADD COLUMN " + column + " INTEGER DEFAULT 0")
            tx.executeSql("CREATE TABLE IF NOT EXISTS zoom (host TEXT PRIMARY KEY, factor REAL)")
            tx.executeSql("CREATE TABLE IF NOT EXISTS dark (host TEXT PRIMARY KEY, dark INTEGER)")
            tx.executeSql("CREATE TABLE IF NOT EXISTS state (key TEXT PRIMARY KEY, value TEXT)")
        })
        return d
    }

    // ---- zoom, remembered for each site (host): { host: factor }, kept in
    // memory too since every page load asks.

    property var _zooms: {
        const out = {}
        _db.readTransaction(function (tx) {
            const rs = tx.executeSql("SELECT host, factor FROM zoom")
            for (let i = 0; i < rs.rows.length; i++)
                out[rs.rows.item(i).host] = rs.rows.item(i).factor
        })
        return out
    }
    // Private windows start from the saved level; their own changes are
    // kept in memory only, for every private tab, until the private session
    // ends (Main.endPrivateSession).
    property var _privateZooms: ({})
    function zoomFor(host, isPrivate) {
        return (isPrivate && _privateZooms[host]) || _zooms[host] || 1
    }
    // The private session ended: its zoom levels and dark mode choices go.
    function forgetPrivateSiteChoices() {
        _privateZooms = ({})
        _privateDark = ({})
        zoomVersion++
        darkVersion++
    }
    function setPrivateZoom(host, factor) {
        const zooms = Object.assign({}, _privateZooms)
        zooms[host] = factor
        _privateZooms = zooms
        zoomVersion++
    }
    function setZoom(host, factor) {
        const normal = Math.abs(factor - 1) < 0.001
        db().transaction(function (tx) {
            if (normal)
                tx.executeSql("DELETE FROM zoom WHERE host = ?", [host])
            else
                tx.executeSql("INSERT OR REPLACE INTO zoom (host, factor) VALUES (?, ?)", [host, factor])
        })
        const zooms = Object.assign({}, _zooms)
        if (normal)
            delete zooms[host]
        else
            zooms[host] = factor
        _zooms = zooms
        zoomVersion++
    }

    // ---- dark mode for websites: a site the user chose to darken (true) or
    // not (false) against Prefs.values.darkWebsites ("off" or "all").
    // Private windows' choices are kept in memory, like their zoom.

    property var _dark: {
        const out = {}
        _db.readTransaction(function (tx) {
            const rs = tx.executeSql("SELECT host, dark FROM dark")
            for (let i = 0; i < rs.rows.length; i++)
                out[rs.rows.item(i).host] = rs.rows.item(i).dark === 1
        })
        return out
    }
    property var _privateDark: ({})
    function isDark(host, isPrivate, allSites) {
        if (isPrivate && host in _privateDark)
            return _privateDark[host]
        return host in _dark ? _dark[host] : allSites
    }
    // A choice that is the default anyway is forgotten.
    function setDark(host, dark, isPrivate, allSites) {
        const choices = Object.assign({}, isPrivate ? _privateDark : _dark)
        if (dark === allSites && !isPrivate)
            delete choices[host]
        else
            choices[host] = dark
        if (isPrivate) {
            _privateDark = choices
        } else {
            _dark = choices
            db().transaction(function (tx) {
                if (host in choices)
                    tx.executeSql("INSERT OR REPLACE INTO dark (host, dark) VALUES (?, ?)", [host, dark ? 1 : 0])
                else
                    tx.executeSql("DELETE FROM dark WHERE host = ?", [host])
            })
        }
        darkVersion++
    }

    // ---- whether Hermod closed properly last time

    function _state(key) {
        let value = ""
        db().readTransaction(function (tx) {
            const rs = tx.executeSql("SELECT value FROM state WHERE key = ?", [key])
            if (rs.rows.length > 0)
                value = rs.rows.item(0).value
        })
        return value
    }
    function _setState(key, value) {
        db().transaction(function (tx) {
            tx.executeSql("INSERT OR REPLACE INTO state (key, value) VALUES (?, ?)", [key, String(value)])
        })
    }
    // At start: true if the last run didn't end properly (a crash or a power
    // cut); this run is then marked as running until endRun.
    function startRun() {
        const crashed = _state("running") === "1"
        _setState("running", "1")
        return crashed
    }
    function endRun() { _setState("running", "0") }

    function db() { return _db }

    function _rows(rs) {
        const out = []
        for (let i = 0; i < rs.rows.length; i++)
            out.push(rs.rows.item(i))
        return out
    }
    function _like(text) { return "%" + (text || "").replace(/[%_]/g, "") + "%" }
    function recordable(url) { return /^(https?|file):/.test(url) }

    // ---- history

    function addVisit(url, title) {
        if (!recordable(url))
            return
        db().transaction(function (tx) {
            tx.executeSql("INSERT INTO history (url, title, visits, last) VALUES (?, ?, 1, ?) "
                          + "ON CONFLICT(url) DO UPDATE SET visits = visits + 1, last = excluded.last, "
                          + "title = CASE WHEN excluded.title <> '' THEN excluded.title ELSE history.title END",
                          [url, title || "", Date.now()])
        })
        historyVersion++
    }
    function setTitle(url, title) {
        if (!recordable(url) || !title)
            return
        db().transaction(function (tx) {
            tx.executeSql("UPDATE history SET title = ? WHERE url = ?", [title, url])
        })
        historyVersion++
    }
    function history(query, limit) {
        let rows = []
        db().readTransaction(function (tx) {
            const q = _like(query)
            rows = _rows(tx.executeSql("SELECT url, title, last FROM history WHERE url LIKE ? OR title LIKE ? "
                                       + "ORDER BY last DESC LIMIT ?", [q, q, limit || 300]))
        })
        return rows
    }
    function topSites(limit) {
        let rows = []
        db().readTransaction(function (tx) {
            rows = _rows(tx.executeSql("SELECT url, title FROM history WHERE url LIKE 'http%' "
                                       + "ORDER BY visits DESC, last DESC LIMIT ?", [limit || 8]))
        })
        return rows
    }
    function removeHistory(url) {
        db().transaction(function (tx) { tx.executeSql("DELETE FROM history WHERE url = ?", [url]) })
        historyVersion++
    }
    function clearHistory() {
        db().transaction(function (tx) {
            tx.executeSql("DELETE FROM history")
            tx.executeSql("DELETE FROM session")
        })
        historyVersion++
    }

    // ---- bookmarks

    function bookmarks() {
        let rows = []
        db().readTransaction(function (tx) {
            rows = _rows(tx.executeSql("SELECT url, title FROM bookmarks ORDER BY added"))
        })
        return rows
    }
    function isBookmarked(url) {
        let found = false
        db().readTransaction(function (tx) {
            found = tx.executeSql("SELECT 1 FROM bookmarks WHERE url = ?", [url]).rows.length > 0
        })
        return found
    }
    function addBookmark(url, title) {
        db().transaction(function (tx) {
            tx.executeSql("INSERT OR REPLACE INTO bookmarks (url, title, added) VALUES (?, ?, ?)",
                          [url, title || url, Date.now()])
        })
        bookmarksVersion++
    }
    function removeBookmark(url) {
        db().transaction(function (tx) { tx.executeSql("DELETE FROM bookmarks WHERE url = ?", [url]) })
        bookmarksVersion++
    }

    // ---- address bar suggestions: bookmarks first, then pages visited often

    function suggestions(text, limit) {
        const out = []
        const seen = {}
        db().readTransaction(function (tx) {
            const q = _like(text)
            const marks = _rows(tx.executeSql("SELECT url, title FROM bookmarks WHERE url LIKE ? OR title LIKE ? LIMIT 3", [q, q]))
            const visited = _rows(tx.executeSql("SELECT url, title FROM history WHERE url LIKE ? OR title LIKE ? "
                                                + "ORDER BY visits DESC, last DESC LIMIT ?", [q, q, limit]))
            for (const r of marks) { seen[r.url] = true; out.push({ url: r.url, title: r.title, bookmark: true }) }
            for (const r of visited) if (!seen[r.url]) { seen[r.url] = true; out.push({ url: r.url, title: r.title, bookmark: false }) }
        })
        return out.slice(0, limit)
    }

    // ---- the tabs of the last window, for "continue where you left off"

    // The open tabs of each normal window: [[{ url, title, pinned, active }]].
    function saveSession(windows) {
        db().transaction(function (tx) {
            tx.executeSql("DELETE FROM session")
            let pos = 0
            windows.forEach(function (tabs, win) {
                for (const t of tabs)
                    tx.executeSql("INSERT INTO session (pos, url, title, win, pinned, active) VALUES (?, ?, ?, ?, ?, ?)",
                                  [pos++, t.url, t.title, win, t.pinned ? 1 : 0, t.active ? 1 : 0])
            })
        })
    }
    function loadSession() {
        const windows = []
        db().readTransaction(function (tx) {
            for (const r of _rows(tx.executeSql("SELECT url, title, win, pinned, active FROM session ORDER BY pos"))) {
                const win = Number(r.win) || 0
                while (windows.length <= win)
                    windows.push([])
                windows[win].push({ url: r.url, title: r.title, pinned: Number(r.pinned) === 1, active: Number(r.active) === 1 })
            }
        })
        return windows.filter(tabs => tabs.length > 0)
    }
}
