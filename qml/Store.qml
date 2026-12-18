// History, bookmarks and the last session, in a small SQLite database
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

    readonly property var _db: {
        // The name is from before the browser was renamed (it was Heimdall):
        // a new name would start an empty database.
        const d = LocalStorage.openDatabaseSync("heimdall", "", "Hermod history and bookmarks", 50000000)
        d.transaction(function (tx) {
            tx.executeSql("CREATE TABLE IF NOT EXISTS history (url TEXT PRIMARY KEY, title TEXT, visits INTEGER, last INTEGER)")
            tx.executeSql("CREATE INDEX IF NOT EXISTS history_last ON history(last)")
            tx.executeSql("CREATE TABLE IF NOT EXISTS bookmarks (url TEXT PRIMARY KEY, title TEXT, added INTEGER)")
            tx.executeSql("CREATE TABLE IF NOT EXISTS session (pos INTEGER, url TEXT, title TEXT)")
            tx.executeSql("CREATE TABLE IF NOT EXISTS zoom (host TEXT PRIMARY KEY, factor REAL)")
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
    function forgetPrivateZooms() {
        _privateZooms = ({})
        zoomVersion++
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

    function saveSession(tabs) {
        db().transaction(function (tx) {
            tx.executeSql("DELETE FROM session")
            for (let i = 0; i < tabs.length; i++)
                tx.executeSql("INSERT INTO session (pos, url, title) VALUES (?, ?, ?)", [i, tabs[i].url, tabs[i].title])
        })
    }
    function loadSession() {
        let rows = []
        db().readTransaction(function (tx) {
            rows = _rows(tx.executeSql("SELECT url, title FROM session ORDER BY pos"))
        })
        return rows
    }
}
