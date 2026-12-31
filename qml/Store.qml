// History, bookmarks and their folders, the reading list, the open tabs, and
// each site's zoom and dark mode choice, in a small SQLite database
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
    property int readingVersion: 0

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
            // Since 0.1.9: the tab's group, { id, name, color, collapsed } as JSON.
            if (columns.indexOf("tabgroup") < 0)
                tx.executeSql("ALTER TABLE session ADD COLUMN tabgroup TEXT DEFAULT ''")
            // Since 0.2.5: its side of a split view, { id, right, share } as JSON.
            if (columns.indexOf("split") < 0)
                tx.executeSql("ALTER TABLE session ADD COLUMN split TEXT DEFAULT ''")
            // Since 0.3.8: its colour (Main.containers), or ''.
            if (columns.indexOf("container") < 0)
                tx.executeSql("ALTER TABLE session ADD COLUMN container TEXT DEFAULT ''")
            tx.executeSql("CREATE TABLE IF NOT EXISTS zoom (host TEXT PRIMARY KEY, factor REAL)")
            // Since 0.1.6: bookmarks are in folders (0: the top, shown on the
            // bookmarks bar), in the order of pos (folders and bookmarks of
            // one folder share it). The importer (src/importer.cpp) writes
            // these too.
            const bookmarkColumns = []
            const bookmarkInfo = tx.executeSql("PRAGMA table_info(bookmarks)")
            for (let i = 0; i < bookmarkInfo.rows.length; i++)
                bookmarkColumns.push(bookmarkInfo.rows.item(i).name)
            if (bookmarkColumns.indexOf("folder") < 0)
                tx.executeSql("ALTER TABLE bookmarks ADD COLUMN folder INTEGER DEFAULT 0")
            if (bookmarkColumns.indexOf("pos") < 0)
                tx.executeSql("ALTER TABLE bookmarks ADD COLUMN pos REAL")
            tx.executeSql("CREATE TABLE IF NOT EXISTS folders (id INTEGER PRIMARY KEY, name TEXT, parent INTEGER DEFAULT 0, pos REAL)")
            tx.executeSql("CREATE TABLE IF NOT EXISTS reading (url TEXT PRIMARY KEY, title TEXT, added INTEGER, read INTEGER DEFAULT 0)")
            tx.executeSql("CREATE TABLE IF NOT EXISTS dark (host TEXT PRIMARY KEY, dark INTEGER)")
            tx.executeSql("CREATE TABLE IF NOT EXISTS state (key TEXT PRIMARY KEY, value TEXT)")
            // Downloads that haven't ended, so they can be continued after a
            // restart (DownloadFiles); never those of private windows.
            tx.executeSql("CREATE TABLE IF NOT EXISTS unfinished (path TEXT PRIMARY KEY, url TEXT, total INTEGER, received INTEGER, started INTEGER, referrer TEXT)")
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

    // ---- downloads that haven't ended (Main.startDownload, keepUnfinishedDownloads)
    function noteUnfinished(path, url, total, referrer) {
        db().transaction(function (tx) {
            tx.executeSql("INSERT OR REPLACE INTO unfinished (path, url, total, received, started, referrer) VALUES (?, ?, ?, 0, ?, ?)",
                          [path, url, total || 0, Date.now(), referrer || ""])
        })
    }
    function updateUnfinished(path, received, total) {
        db().transaction(function (tx) {
            tx.executeSql("UPDATE unfinished SET received = ?, total = ? WHERE path = ?", [received, total || 0, path])
        })
    }
    function forgetUnfinished(path) {
        db().transaction(function (tx) { tx.executeSql("DELETE FROM unfinished WHERE path = ?", [path]) })
    }
    function unfinished() {
        const out = []
        db().readTransaction(function (tx) {
            const rs = tx.executeSql("SELECT * FROM unfinished ORDER BY started DESC")
            for (let i = 0; i < rs.rows.length; i++)
                out.push(rs.rows.item(i))
        })
        return out
    }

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
    // Forgetting sites (Main.forgetLeftSites): what's still to be cleared, as JSON.
    function forgetState() { return _state("forget") }
    function setForgetState(json) { _setState("forget", json) }
    // Colours deleted (Main.deleteContainer) whose data goes at the next start.
    function goneContainers() {
        try {
            const list = JSON.parse(_state("goneContainers") || "[]")
            return Array.isArray(list) ? list : []
        } catch (e) {
            return []
        }
    }
    function setGoneContainers(list) { _setState("goneContainers", JSON.stringify(list)) }
    // The welcome (Welcome.qml): "" on a profile that's never been started,
    // the step it was left at, or "done". Called before startRun.
    function welcomeStep() {
        const step = _state("welcome")
        if (step !== "")
            return step
        // A profile in use before the welcome existed doesn't get it.
        return _state("running") === "" ? "hello" : "done"
    }
    function setWelcomeStep(step) { _setState("welcome", step) }

    function db() { return _db }

    function _rows(rs) {
        const out = []
        for (let i = 0; i < rs.rows.length; i++)
            out.push(rs.rows.item(i))
        return out
    }
    // For LIKE ? ESCAPE '\\': % and _ in the text are only themselves.
    function _like(text) { return "%" + (text || "").replace(/[\\%_]/g, "\\$&") + "%" }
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
            rows = _rows(tx.executeSql("SELECT url, title, last FROM history WHERE (url LIKE ? ESCAPE '\\' OR title LIKE ? ESCAPE '\\') "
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
    // since: pages last opened at or after it (ms since 1970); 0 for all of
    // them, and the saved session. Returns how many pages were forgotten.
    function clearHistory(since) {
        let count = 0
        db().transaction(function (tx) {
            if (since > 0) {
                count = tx.executeSql("DELETE FROM history WHERE last >= ?", [since]).rowsAffected
            } else {
                count = tx.executeSql("DELETE FROM history").rowsAffected
                tx.executeSql("DELETE FROM session")
            }
        })
        historyVersion++
        return count
    }
    function inHistory(url) {
        let found = false
        db().readTransaction(function (tx) { found = tx.executeSql("SELECT 1 FROM history WHERE url = ?", [url]).rows.length > 0 })
        return found
    }

    // ---- bookmarks, in folders. Folder 0 is the top: what's in it is on
    // the bookmarks bar. Folders and bookmarks of a folder are in the order
    // of pos (imported or old bookmarks without one: when they were added).

    // Every bookmark, with its folder (for searching).
    function bookmarks() {
        let rows = []
        db().readTransaction(function (tx) {
            rows = _rows(tx.executeSql("SELECT url, title, folder FROM bookmarks ORDER BY COALESCE(pos, added)"))
        })
        return rows
    }
    // All of it, for an exported file: { name, items } and { url, title,
    // added }, in order.
    function bookmarkTree() {
        let folders = [], marks = []
        db().readTransaction(function (tx) {
            folders = _rows(tx.executeSql("SELECT id, name, parent, COALESCE(pos, 0) AS p FROM folders"))
            marks = _rows(tx.executeSql("SELECT url, title, added, folder, COALESCE(pos, added) AS p FROM bookmarks"))
        })
        const inside = (id, depth) => folders.filter(f => f.parent === id && depth < 30)
                .map(f => ({ p: f.p, item: { name: f.name, items: inside(f.id, depth + 1) } }))
                .concat(marks.filter(m => (m.folder || 0) === id).map(m => ({ p: m.p, item: { url: m.url, title: m.title || "", added: m.added || 0 } })))
                .sort((a, b) => a.p - b.p).map(x => x.item)
        return inside(0, 0)
    }
    // What's in a folder: { kind: "folder", id, name } and
    // { kind: "bookmark", url, title }, in order.
    function folderItems(folder) {
        let rows = []
        db().readTransaction(function (tx) { rows = _itemsIn(tx, folder) })
        return rows
    }
    function _itemsIn(tx, folder) {
        const rows = _rows(tx.executeSql(
            "SELECT 'folder' AS kind, id, name, NULL AS url, NULL AS title, COALESCE(pos, 0) AS p FROM folders WHERE parent = ? "
            + "UNION ALL SELECT 'bookmark', NULL, NULL, url, title, COALESCE(pos, added) FROM bookmarks WHERE folder = ? "
            + "ORDER BY p", [folder, folder]))
        return rows.map(r => r.kind === "folder" ? { kind: "folder", id: r.id, name: r.name }
                                                  : { kind: "bookmark", url: r.url, title: r.title })
    }
    // Every folder as { id, name, parent, depth }, each under its parent, in
    // order (for choosing one). Folder 0 isn't in it.
    function allFolders() {
        let rows = []
        db().readTransaction(function (tx) {
            rows = _rows(tx.executeSql("SELECT id, name, parent FROM folders ORDER BY COALESCE(pos, 0)"))
        })
        const out = []
        const walk = (parent, depth) => {
            for (const f of rows.filter(r => r.parent === parent)) {
                out.push({ id: f.id, name: f.name, parent: f.parent, depth: depth })
                if (depth < 30)
                    walk(f.id, depth + 1)
            }
        }
        walk(0, 0)
        return out
    }
    function folderName(id) {
        if (!id)
            return "Bookmarks bar"
        let name = ""
        db().readTransaction(function (tx) {
            const rs = tx.executeSql("SELECT name FROM folders WHERE id = ?", [id])
            if (rs.rows.length > 0)
                name = rs.rows.item(0).name
        })
        return name
    }
    // [{ id, name }] from the top down to id (the top itself not included).
    function folderPath(id) {
        const out = []
        const folders = allFolders()
        let f = folders.find(x => x.id === id)
        while (f && out.length < 32) {
            out.unshift({ id: f.id, name: f.name })
            f = folders.find(x => x.id === f.parent)
        }
        return out
    }
    // id and every folder inside it.
    function folderTree(id) {
        return _folderTree(id)
    }
    function _folderTree(id) {
        const folders = allFolders()
        const out = [id]
        for (let i = 0; i < out.length; i++)
            for (const f of folders)
                if (f.parent === out[i] && out.indexOf(f.id) < 0)
                    out.push(f.id)
        return out
    }
    // How many bookmarks and folders are inside a folder, at any depth.
    function folderCounts(id) {
        const tree = _folderTree(id)
        let bookmarks = 0
        db().readTransaction(function (tx) {
            bookmarks = tx.executeSql("SELECT COUNT(*) AS n FROM bookmarks WHERE folder IN (" + tree.map(() => "?").join(",") + ")",
                                      tree).rows.item(0).n
        })
        return { bookmarks: bookmarks, folders: tree.length - 1 }
    }
    function _nextPos(tx, folder) {
        const rs = tx.executeSql("SELECT MAX(p) AS m FROM (SELECT COALESCE(pos, 0) AS p FROM folders WHERE parent = ? "
                                 + "UNION ALL SELECT COALESCE(pos, added) FROM bookmarks WHERE folder = ?)", [folder, folder])
        const max = rs.rows.length > 0 ? rs.rows.item(0).m : null
        return max === null || max === undefined ? 1 : max + 1
    }

    // The bookmark of url ({ url, title, folder }), or null.
    function bookmark(url) {
        let found = null
        db().readTransaction(function (tx) {
            const rs = tx.executeSql("SELECT url, title, folder FROM bookmarks WHERE url = ?", [url])
            if (rs.rows.length > 0)
                found = rs.rows.item(0)
        })
        return found
    }
    function isBookmarked(url) {
        return bookmark(url) !== null
    }
    // A new bookmark goes last in its folder; an existing one keeps its place.
    function addBookmark(url, title, folder) {
        db().transaction(function (tx) {
            const f = folder || 0
            if (tx.executeSql("SELECT 1 FROM bookmarks WHERE url = ?", [url]).rows.length > 0)
                tx.executeSql("UPDATE bookmarks SET title = ? WHERE url = ?", [title || url, url])
            else
                tx.executeSql("INSERT INTO bookmarks (url, title, added, folder, pos) VALUES (?, ?, ?, ?, ?)",
                              [url, title || url, Date.now(), f, _nextPos(tx, f)])
        })
        bookmarksVersion++
    }
    // A new address or name; a changed folder puts it last there. Returns
    // false if another bookmark has the new address already.
    function updateBookmark(url, newUrl, title, folder) {
        let ok = true
        db().transaction(function (tx) {
            const rs = tx.executeSql("SELECT folder FROM bookmarks WHERE url = ?", [url])
            if (rs.rows.length === 0) {
                ok = false
                return
            }
            if (newUrl !== url && tx.executeSql("SELECT 1 FROM bookmarks WHERE url = ?", [newUrl]).rows.length > 0) {
                ok = false
                return
            }
            const moved = rs.rows.item(0).folder !== folder
            tx.executeSql("UPDATE bookmarks SET url = ?, title = ? WHERE url = ?", [newUrl, title || newUrl, url])
            if (moved)
                tx.executeSql("UPDATE bookmarks SET folder = ?, pos = ? WHERE url = ?", [folder, _nextPos(tx, folder), newUrl])
        })
        bookmarksVersion++
        return ok
    }
    function removeBookmark(url) {
        db().transaction(function (tx) { tx.executeSql("DELETE FROM bookmarks WHERE url = ?", [url]) })
        bookmarksVersion++
    }
    function addFolder(name, parent) {
        let id = 0
        db().transaction(function (tx) {
            const p = parent || 0
            id = Number(tx.executeSql("INSERT INTO folders (name, parent, pos) VALUES (?, ?, ?)",
                                      [name, p, _nextPos(tx, p)]).insertId)
        })
        bookmarksVersion++
        return id
    }
    function renameFolder(id, name) {
        db().transaction(function (tx) { tx.executeSql("UPDATE folders SET name = ? WHERE id = ?", [name, id]) })
        bookmarksVersion++
    }
    // Into parent, last; never into itself or a folder inside it.
    function moveFolder(id, parent) {
        if (_folderTree(id).indexOf(parent) >= 0)
            return false
        db().transaction(function (tx) {
            tx.executeSql("UPDATE folders SET parent = ?, pos = ? WHERE id = ?", [parent, _nextPos(tx, parent), id])
        })
        bookmarksVersion++
        return true
    }
    // The folder and everything in it.
    function removeFolder(id) {
        const tree = _folderTree(id)
        const marks = tree.map(() => "?").join(",")
        db().transaction(function (tx) {
            tx.executeSql("DELETE FROM bookmarks WHERE folder IN (" + marks + ")", tree)
            tx.executeSql("DELETE FROM folders WHERE id IN (" + marks + ")", tree)
        })
        bookmarksVersion++
    }

    // ---- moving (dragging in the bookmarks bar and panel). An item is a
    // folder ({ kind: "folder", id }) or a bookmark ({ kind: "bookmark", url }).

    function sameItem(a, b) {
        return !!a && !!b && a.kind === b.kind && (a.kind === "folder" ? a.id === b.id : a.url === b.url)
    }
    // Can item go into folder: not a folder into itself or one inside it.
    function canGoInto(item, folder) {
        return !!item && (item.kind !== "folder" || _folderTree(item.id).indexOf(folder) < 0)
    }
    // The folder item is in, or null if it's gone.
    function _folderOf(tx, item) {
        const rs = item.kind === "folder" ? tx.executeSql("SELECT parent AS f FROM folders WHERE id = ?", [item.id])
                                          : tx.executeSql("SELECT folder AS f FROM bookmarks WHERE url = ?", [item.url])
        return rs.rows.length > 0 ? (rs.rows.item(0).f || 0) : null
    }
    // These items are what's in folder, in this order: 1, 2, 3...
    function _writeOrder(tx, folder, items) {
        items.forEach((x, n) => {
            if (x.kind === "folder")
                tx.executeSql("UPDATE folders SET parent = ?, pos = ? WHERE id = ?", [folder, n + 1, x.id])
            else
                tx.executeSql("UPDATE bookmarks SET folder = ?, pos = ? WHERE url = ?", [folder, n + 1, x.url])
        })
    }
    // Moves item just before target (after: just after it), into target's
    // folder if it's in another. False if it can't go there.
    function moveBeside(item, target, after) {
        if (!item || !target || sameItem(item, target))
            return false
        const inside = item.kind === "folder" ? _folderTree(item.id) : []
        let ok = false
        db().transaction(function (tx) {
            const folder = _folderOf(tx, target)
            if (folder === null || inside.indexOf(folder) >= 0 || _folderOf(tx, item) === null)
                return
            const items = _itemsIn(tx, folder).filter(x => !sameItem(x, item))
            const i = items.findIndex(x => sameItem(x, target))
            if (i < 0)
                return
            items.splice(after ? i + 1 : i, 0, item)
            _writeOrder(tx, folder, items)
            ok = true
        })
        if (ok)
            bookmarksVersion++
        return ok
    }
    // Moves item into folder, last. False if it can't go there.
    function moveInto(item, folder) {
        if (!canGoInto(item, folder))
            return false
        let ok = false
        db().transaction(function (tx) {
            if (_folderOf(tx, item) === null || (folder !== 0 && tx.executeSql("SELECT 1 FROM folders WHERE id = ?", [folder]).rows.length === 0))
                return
            const items = _itemsIn(tx, folder).filter(x => !sameItem(x, item))
            items.push(item)
            _writeOrder(tx, folder, items)
            ok = true
        })
        if (ok)
            bookmarksVersion++
        return ok
    }
    // A bookmark dropped on another: a new folder takes the other's place,
    // with the other and then this one in it. Its id, or 0.
    function groupInFolder(item, target, name) {
        if (!item || !target || item.kind !== "bookmark" || target.kind !== "bookmark" || sameItem(item, target))
            return 0
        let id = 0
        db().transaction(function (tx) {
            const folder = _folderOf(tx, target)
            if (folder === null || _folderOf(tx, item) === null)
                return
            const items = _itemsIn(tx, folder).filter(x => !sameItem(x, item))
            const i = items.findIndex(x => sameItem(x, target))
            id = Number(tx.executeSql("INSERT INTO folders (name, parent, pos) VALUES (?, ?, ?)", [name, folder, i + 1]).insertId)
            items[i] = { kind: "folder", id: id }
            _writeOrder(tx, folder, items)
            _writeOrder(tx, id, [target, item])
        })
        if (id)
            bookmarksVersion++
        return id
    }

    // Moves a folder ({ kind: "folder", id }) or bookmark ({ kind:
    // "bookmark", url }) one place up (step -1) or down (1) in its folder.
    function shiftItem(item, step) {
        let folder = 0
        db().readTransaction(function (tx) {
            const rs = item.kind === "folder" ? tx.executeSql("SELECT parent AS f FROM folders WHERE id = ?", [item.id])
                                              : tx.executeSql("SELECT folder AS f FROM bookmarks WHERE url = ?", [item.url])
            if (rs.rows.length > 0)
                folder = rs.rows.item(0).f
        })
        const items = folderItems(folder)
        const i = items.findIndex(x => x.kind === item.kind && (x.kind === "folder" ? x.id === item.id : x.url === item.url))
        const j = i + step
        if (i < 0 || j < 0 || j >= items.length)
            return
        const t = items[i]
        items[i] = items[j]
        items[j] = t
        // Every item of the folder gets a new place: 1, 2, 3...
        db().transaction(function (tx) {
            items.forEach((x, n) => {
                if (x.kind === "folder")
                    tx.executeSql("UPDATE folders SET pos = ? WHERE id = ?", [n + 1, x.id])
                else
                    tx.executeSql("UPDATE bookmarks SET pos = ? WHERE url = ?", [n + 1, x.url])
            })
        })
        bookmarksVersion++
    }

    // ---- the reading list: pages to read later, unread first

    function readingList() {
        let rows = []
        db().readTransaction(function (tx) {
            rows = _rows(tx.executeSql("SELECT url, title, added, read FROM reading ORDER BY read, added DESC"))
        })
        return rows.map(r => ({ url: r.url, title: r.title, added: r.added, read: r.read === 1 }))
    }
    function inReadingList(url) {
        let found = false
        db().readTransaction(function (tx) {
            found = tx.executeSql("SELECT 1 FROM reading WHERE url = ?", [url]).rows.length > 0
        })
        return found
    }
    function addToReadingList(url, title) {
        if (!recordable(url))
            return
        db().transaction(function (tx) {
            tx.executeSql("INSERT INTO reading (url, title, added, read) VALUES (?, ?, ?, 0) "
                          + "ON CONFLICT(url) DO UPDATE SET read = 0, title = excluded.title", [url, title || url, Date.now()])
        })
        readingVersion++
    }
    function setRead(url, read) {
        db().transaction(function (tx) { tx.executeSql("UPDATE reading SET read = ? WHERE url = ?", [read ? 1 : 0, url]) })
        readingVersion++
    }
    function removeFromReadingList(url) {
        db().transaction(function (tx) { tx.executeSql("DELETE FROM reading WHERE url = ?", [url]) })
        readingVersion++
    }

    // ---- address bar suggestions: bookmarks first, then pages visited often

    function suggestions(text, limit) {
        const out = []
        const seen = {}
        db().readTransaction(function (tx) {
            const q = _like(text)
            const marks = _rows(tx.executeSql("SELECT url, title FROM bookmarks WHERE (url LIKE ? ESCAPE '\\' OR title LIKE ? ESCAPE '\\') LIMIT 3", [q, q]))
            const visited = _rows(tx.executeSql("SELECT url, title FROM history WHERE (url LIKE ? ESCAPE '\\' OR title LIKE ? ESCAPE '\\') "
                                                + "ORDER BY visits DESC, last DESC LIMIT ?", [q, q, limit]))
            for (const r of marks) { seen[r.url] = true; out.push({ url: r.url, title: r.title, bookmark: true }) }
            for (const r of visited) if (!seen[r.url]) { seen[r.url] = true; out.push({ url: r.url, title: r.title, bookmark: false }) }
        })
        return out.slice(0, limit)
    }

    // ---- the tabs of the last window, for "continue where you left off"

    // The open tabs of each normal window: [[{ url, title, pinned, active, group }]],
    // group being { id, name, color, collapsed } or null.
    function saveSession(windows) {
        db().transaction(function (tx) {
            tx.executeSql("DELETE FROM session")
            let pos = 0
            windows.forEach(function (tabs, win) {
                for (const t of tabs)
                    tx.executeSql("INSERT INTO session (pos, url, title, win, pinned, active, tabgroup, split, container) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)",
                                  [pos++, t.url, t.title, win, t.pinned ? 1 : 0, t.active ? 1 : 0, t.group ? JSON.stringify(t.group) : "",
                                   t.split ? JSON.stringify(t.split) : "", t.container || ""])
            })
        })
    }
    function loadSession() {
        const windows = []
        const parsed = function (json) {
            try {
                return json ? JSON.parse(json) : null
            } catch (e) {
                return null
            }
        }
        db().readTransaction(function (tx) {
            for (const r of _rows(tx.executeSql("SELECT url, title, win, pinned, active, tabgroup, split, container FROM session ORDER BY pos"))) {
                const win = Number(r.win) || 0
                while (windows.length <= win)
                    windows.push([])
                windows[win].push({ url: r.url, title: r.title, pinned: Number(r.pinned) === 1, active: Number(r.active) === 1,
                                    group: parsed(r.tabgroup), split: parsed(r.split), container: r.container || "" })
            }
        })
        return windows.filter(tabs => tabs.length > 0)
    }
}
