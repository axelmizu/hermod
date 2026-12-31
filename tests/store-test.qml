// Moving bookmarks and folders (qml/Store.qml): beside another, into a
// folder, and a bookmark dropped on another making a folder; and saving the
// open tabs with their groups. Made-up pages.
import QtQuick
import StoreUnderTest

QtObject {
    property int failures: 0
    property bool finished: false
    property string report: ""   // printed by tests/store-test.cpp

    function check(ok, what, got) {
        report += (ok ? "ok    " : "FAIL  ") + what + (!ok && got !== undefined ? "  (" + got + ")" : "") + "\n"
        if (!ok)
            failures++
    }
    // What's in a folder, as "a b [Folder] c".
    function names(folder) {
        return Store.folderItems(folder).map(x => x.kind === "folder" ? "[" + x.name + "]" : x.title).join(" ")
    }
    function mark(name) { return { kind: "bookmark", url: "https://" + name + ".example/" } }
    function folder(id) { return { kind: "folder", id: id } }

    Component.onCompleted: {
        for (const n of ["a", "b", "c", "d"])
            Store.addBookmark("https://" + n + ".example/", n, 0)
        const news = Store.addFolder("News", 0)
        check(names(0) === "a b c d [News]", "the bar in the order things were added", names(0))

        let version = Store.bookmarksVersion
        check(Store.moveBeside(mark("d"), mark("a"), false) && names(0) === "d a b c [News]", "d before a", names(0))
        check(Store.bookmarksVersion > version, "views are told")
        check(Store.moveBeside(mark("d"), mark("b"), true) && names(0) === "a b d c [News]", "d after b", names(0))
        check(Store.moveBeside(folder(news), mark("a"), false) && names(0) === "[News] a b d c", "a folder before a", names(0))
        check(!Store.moveBeside(mark("a"), mark("a"), true) && names(0) === "[News] a b d c", "onto itself: nothing")

        check(Store.moveInto(mark("b"), news) && names(0) === "[News] a d c" && names(news) === "b", "b into News", names(0) + " / " + names(news))
        check(Store.moveBeside(mark("c"), mark("b"), true) && names(0) === "[News] a d" && names(news) === "b c",
              "c after b, so into News", names(0) + " / " + names(news))
        check(Store.bookmark("https://c.example/").folder === news, "and c's folder says so")
        check(Store.moveInto(mark("b"), news) && names(news) === "c b", "into its own folder: last there", names(news))
        check(Store.moveInto(mark("c"), 0) && names(0) === "[News] a d c", "back to the bar, last", names(0))
        check(!Store.moveInto(mark("a"), 9999) && names(0) === "[News] a d c", "into a folder that isn't there: nothing")
        check(!Store.moveInto(mark("nowhere"), 0), "a bookmark that isn't there: nothing")

        // Folders in folders.
        const inner = Store.addFolder("Inner", news)
        check(!Store.canGoInto(folder(news), news) && !Store.canGoInto(folder(news), inner) && Store.canGoInto(folder(inner), 0)
              && Store.canGoInto(mark("a"), inner), "a folder can't go into itself or a folder in it")
        check(!Store.moveInto(folder(news), inner) && !Store.moveBeside(folder(news), folder(inner), false),
              "and isn't moved there", names(news))
        check(Store.moveBeside(folder(inner), mark("a"), true) && names(0) === "[News] a [Inner] d c" && names(news) === "b",
              "a folder out of its folder", names(0) + " / " + names(news))

        // A bookmark dropped on another.
        version = Store.bookmarksVersion
        const made = Store.groupInFolder(mark("c"), mark("a"), "New folder")
        check(made > 0 && names(0) === "[News] [New folder] [Inner] d" && names(made) === "a c",
              "c onto a: a folder where a was, with a then c", names(0) + " / " + names(made))
        check(Store.bookmarksVersion > version, "views are told")
        check(Store.folderPath(made).length === 1 && Store.folderName(made) === "New folder", "it's a folder like any other")
        const deeper = Store.groupInFolder(mark("b"), mark("c"), "Two")
        check(deeper > 0 && names(news) === "" && names(made) === "a [Two]" && names(deeper) === "c b",
              "from another folder, inside a folder", names(news) + " / " + names(made) + " / " + names(deeper))
        check(Store.groupInFolder(folder(inner), mark("d"), "x") === 0 && Store.groupInFolder(mark("d"), folder(inner), "x") === 0
              && Store.groupInFolder(mark("d"), mark("d"), "x") === 0, "only a bookmark on another bookmark")
        check(Store.allFolders().length === 4, "no folder made by those", Store.allFolders().length)

        // Imported bookmarks have no place of their own (pos is NULL): they
        // come after the others, in the order they were added (a time in ms),
        // and moving one numbers the whole folder.
        Store.db().transaction(function (tx) {
            tx.executeSql("INSERT INTO bookmarks (url, title, added, folder, pos) VALUES (?, ?, ?, ?, NULL)", ["https://f.example/", "f", 1700000000001, deeper])
            tx.executeSql("INSERT INTO bookmarks (url, title, added, folder, pos) VALUES (?, ?, ?, ?, NULL)", ["https://e.example/", "e", 1700000000000, deeper])
        })
        check(names(deeper) === "c b e f", "imported ones after the others, oldest first", names(deeper))
        check(Store.moveBeside(mark("f"), mark("c"), false) && names(deeper) === "f c b e", "one moved among the others", names(deeper))
        check(Store.moveBeside(mark("b"), mark("e"), true) && names(deeper) === "f c e b", "and the rest keep their order", names(deeper))

        // All of it, as it's exported.
        const shape = items => items.map(i => i.items ? i.name + "(" + shape(i.items) + ")" : i.title).join(" ")
        const flat = id => Store.folderItems(id).map(i => i.kind === "folder" ? i.name + "(" + flat(i.id) + ")" : i.title).join(" ")
        check(shape(Store.bookmarkTree()) === flat(0) && shape(Store.bookmarkTree()).indexOf("f c e b") >= 0, "the whole tree, in order", shape(Store.bookmarkTree()))

        // The session: each window's tabs, with their groups, split views and colours.
        const work = { id: 3, name: "Wo\"rk", color: "green", collapsed: true }
        const tab = (name, group, pinned, split, container) => ({ url: "https://" + name + ".example/", title: name, pinned: !!pinned, active: name === "b", group: group,
                                                                  split: split || null, container: container || "" })
        const open = [[tab("p", null, true), tab("a", work, false, { id: 1, right: false, share: 0.375 }),
                       tab("b", work, false, { id: 1, right: true, share: 0.375 }, "work"), tab("c", null)], [tab("d", null, false, null, "personal")]]
        Store.saveSession(open)
        check(JSON.stringify(Store.loadSession()) === JSON.stringify(open), "the session comes back with its groups, split views and colours", JSON.stringify(Store.loadSession()))

        // History of the last hour, and all of it.
        const hour = 3600 * 1000
        for (const p of [["old", 3 * hour], ["edge", hour + 5000], ["new", hour - 5000], ["now", 0]]) {
            Store.addVisit("https://" + p[0] + ".example/", p[0])
            Store.db().transaction(tx => tx.executeSql("UPDATE history SET last = ? WHERE url = ?", [Date.now() - p[1], "https://" + p[0] + ".example/"]))
        }
        const pages = () => Store.history("", 50).map(h => h.title).sort().join(" ")
        check(Store.clearHistory(Date.now() - hour) === 2 && pages() === "edge old", "the last hour's pages go, older ones stay", pages())
        check(Store.inHistory("https://old.example/") && !Store.inHistory("https://new.example/"), "and it knows which are left")
        check(Store.loadSession().length === 2, "the open tabs stay saved")
        check(Store.clearHistory(0) === 2 && pages() === "" && Store.loadSession().length === 0, "everything: pages and saved tabs", pages())

        finished = true
    }
}
