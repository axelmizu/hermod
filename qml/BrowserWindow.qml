// A Hermod window: tabs in the title bar, the toolbar with the address
// bar, an optional bookmarks bar, the pages, and the panels over them.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtWebEngine
import Hermod

Window {
    id: win

    required property var app
    property bool privateMode: false
    // A site app's window: { id, name, url, icon }; one page, without tabs,
    // address bar or session (Main.openSiteApp).
    property var siteApp: null
    readonly property bool ordinary: !privateMode && !siteApp
    // Given when the window is made: a private window keeps the session it
    // started in.
    required property var profile

    property var tabs: []
    property var currentTab: null
    property var closedTabs: []
    property string panelPage: ""
    // openSettings: the part of Settings to scroll to (SettingsView).
    property string settingsSection: ""
    function focusAddressBar() {
        if (!siteApp)
            addressBar.focusAndSelect()
    }
    function openSettings(section) {
        settingsSection = section
        panelPage = "settings"
    }
    property bool pageFullScreen: false
    // The tab whose page has the full screen: it ends when another one opens.
    property var fullScreenTab: null

    readonly property bool fullScreen: visibility === Window.FullScreen
    readonly property bool maximized: visibility === Window.Maximized
    readonly property bool showChrome: !fullScreen
    readonly property bool showTabs: showChrome && !siteApp
    readonly property bool verticalTabs: Prefs.values.verticalTabs && !siteApp
    // The tabs, along the title bar or down the side (TabStrip, TabSidebar).
    readonly property var tabStrip: (verticalTabs ? sideStrip.item : topStrip.item) || noStrip
    QtObject {
        id: noStrip
        function reveal(t) {}
    }
    readonly property int cornerRadius: (maximized || fullScreen) ? 0 : 12
    readonly property var view: currentTab ? currentTab.view : null

    width: 1280
    height: 840
    minimumWidth: 560
    minimumHeight: 400
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    readonly property var profileEntry: Profiles.current !== "" ? Profiles.list.find(p => p.current) || null : null
    title: siteApp ? (currentTab && !currentTab.isNewTab ? currentTab.title : siteApp.name)
           : (currentTab ? currentTab.title + " — " : "") + "Hermod"
           + (profileEntry ? " (" + profileEntry.name + ")" : "") + (privateMode ? " (private)" : "")

    onActiveChanged: if (active) app.windowActivated(win)
    // Its pages may have something unsaved: they're asked first (askAll).
    property bool mayClose: false
    onClosing: close => {
        if (!mayClose && !app.quitting && tabs.some(t => t.mayObject)) {
            close.accepted = false
            askAll(tabs, () => { win.mayClose = true; win.close() })
            return
        }
        app.windowClosing(win)
    }
    // The open tabs are saved as they change (Main.saveSessionSoon).
    onTabsChanged: {
        tidyGroups()
        if (ordinary)
            app.saveSessionSoon()
    }
    onCurrentTabChanged: if (ordinary) app.saveSessionSoon()

    // ---- tabs

    // container: the tab's colour (Main.containers), "" none; left out, a
    // link's tab (afterCurrent) has the colour of the tab it's from.
    function newTab(url, background, afterCurrent, forRequest, container) {
        // A site app has one page; others open in a normal window.
        if (siteApp && tabs.length > 0)
            return app.tabInBrowser(url || "", background, forRequest)
        let c = container !== undefined ? container : afterCurrent && currentTab ? currentTab.container : ""
        if (privateMode || siteApp || !app.containerOf(c))
            c = ""
        const t = tabComponent.createObject(content, { browser: win, profile: c !== "" ? app.containerProfile(c) : win.profile, container: c,
                                                       popup: !!forRequest, initialUrl: url || "" })
        const list = tabs.slice()
        // Never among the pinned tabs.
        let pos = Math.max(pinnedCount, afterCurrent && currentTab ? list.indexOf(currentTab) + 1 : list.length)
        // Nor between the two of a split view.
        if (afterCurrent && pos < list.length && list[pos].partner === currentTab)
            pos++
        // A link's tab joins the group of the tab it's from.
        if (afterCurrent && currentTab)
            t.group = currentTab.group
        list.splice(pos, 0, t)
        tabs = list
        if (!background || !currentTab)
            activate(t, forRequest)
        return t
    }
    function activate(t, keepFocus) {
        const before = currentTab
        if (pageFullScreen && t !== fullScreenTab)
            leavePageFullScreen()
        if (before !== t) {
            // While they still are about the tab before.
            if (findBar.visible)
                findBar.close()
            if (screenshotOverlay.visible)
                screenshotOverlay.cancel()
            if (before && before.partner !== t)
                tabBefore = before
            for (const x of before ? [before, before.partner] : [])
                if (x && x !== t && x.partner !== t)
                    hideTab(x)
        }
        currentTab = t
        if (!t)
            return
        // In a split view, both its tabs show.
        for (const x of t.partner ? [t.partner, t] : [t]) {
            // A sleeping tab wakes before it shows (an unloaded one reloads).
            if (x.asleep)
                x.view.lifecycleState = WebEngineView.LifecycleState.Active
            x.visible = true
        }
        if (isFolded(t))
            changeGroup(t.group, { collapsed: false })
        tabStrip.reveal(t)
        if (keepFocus)
            return
        if (t.isNewTab)
            addressBar.focusAndSelect()
        else
            t.view.forceActiveFocus()
    }
    function hideTab(t) {
        // Its last picture, for its card, before it stops being drawn.
        t.captureThumbnail()
        t.visible = false
    }

    // ---- split view: two tabs side by side (SplitFrame). Each is the other's
    // partner; opening either shows both, and the tab strip, the toolbar and
    // the shortcuts are about the side used last, which is currentTab.
    readonly property alias splitView: splitFrame
    // The tab that showed before the current one.
    property var tabBefore: null
    // Puts other beside t, at its right or left.
    function pair(t, other, right) {
        if (!t || !other || t === other || siteApp || tabs.indexOf(t) < 0 || tabs.indexOf(other) < 0)
            return
        unpair(t)
        unpair(other)
        // Next to each other among the tabs too, in the same group.
        if (!t.pinned && !other.pinned) {
            const list = tabs.filter(x => x !== other)
            list.splice(list.indexOf(t) + (right ? 1 : 0), 0, other)
            other.group = t.group
            tabs = list
        }
        t.onRight = !right
        other.onRight = right
        t.share = other.share = 0.5
        t.partner = other
        other.partner = t
        if (currentTab === t || currentTab === other)
            activate(currentTab, true)
        logTabs("side by side")
    }
    // As it was, in a window reopened or a group moved to its own.
    function pairAgain(left, right, share) {
        if (!left || !right)
            return
        pair(left, right, true)
        left.share = right.share = share
    }
    function unpair(t) {
        const other = t ? t.partner : null
        if (!other)
            return
        t.partner = null
        other.partner = null
        if (currentTab === t)
            hideTab(other)
        else if (currentTab === other)
            hideTab(t)
        logTabs("no longer side by side")
    }
    // The other side was pressed: it's the one in use now.
    function useSide(t) {
        const before = currentTab
        if (!before || before.partner !== t)
            return
        activate(t, true)
        // The page pressed takes the keyboard. Something else pressed there
        // may not, but then the other side must not keep it.
        Qt.callLater(() => {
            if (win.currentTab !== t)
                return
            let f = win.activeFocusItem
            while (f && f !== before)
                f = f.parent
            if (f)
                (t.isNewTab ? t : t.view).forceActiveFocus()
        })
    }
    // The menu and Ctrl+Alt+S: a new tab beside this one, or one page again.
    function toggleSplit() {
        const t = currentTab
        if (!t || siteApp)
            return
        if (t.partner) {
            unpair(t)
            return
        }
        const other = newTab("", true, true)
        pair(t, other, true)
        activate(other)
    }
    // Shows t beside the current tab, in place of its partner if it has one.
    function showBeside(t) {
        if (currentTab && t)
            pair(currentTab, t, currentTab.partner ? !currentTab.onRight : true)
    }
    // A link on the other side, or on a new one.
    function openBeside(url) {
        const t = currentTab
        if (!t)
            return
        if (t.partner)
            t.partner.view.url = url
        else
            pair(t, newTab(url, true, true), true)
    }
    function swapSides() {
        const t = currentTab, other = t ? t.partner : null
        if (!other)
            return
        t.onRight = !t.onRight
        other.onRight = !other.onRight
        const share = 1 - t.share
        t.share = other.share = share
        // In the order they show in, if they are next to each other.
        const left = t.onRight ? other : t, right = left.partner
        const i = tabs.indexOf(right)
        if (tabs[i + 1] === left && left.pinned === right.pinned && left.group === right.group) {
            const list = tabs.slice()
            list.splice(i, 2, left, right)
            tabs = list
        }
    }
    // For a tab dragged to the side of the page: the one that was open before
    // it was pressed, or the nearest.
    function tabToShowBeside(t) {
        if (siteApp || tabs.length < 2)
            return null
        if (currentTab && currentTab !== t)
            return currentTab
        if (t.partner)
            return t.partner
        return tabBefore && tabBefore !== t && tabs.indexOf(tabBefore) >= 0 ? tabBefore
             : tabBeside(tabs.filter(x => x !== t), tabs.indexOf(t))
    }

    // What the person closes: a page with something unsaved asks first
    // (Tab.askToLeave). then: called once it's closed.
    function askToClose(t, then) {
        if (tabs.indexOf(t) < 0)
            return
        t.askToLeave(() => {
            closeTab(t)
            if (then)
                then()
        })
    }
    // Asks the pages of list one after the other; done if all may go.
    function askAll(list, done) {
        const i = list.findIndex(t => t.mayObject)
        if (i < 0) {
            done()
            return
        }
        list[i].askToLeave(() => win.askAll(list.slice(i + 1).filter(t => win.tabs.indexOf(t) >= 0), done))
    }
    // The page closed itself (window.close(): a login that's finished). Back
    // to the tab that opened it.
    function closedItself(t) {
        if (currentTab === t && t.openerTab && tabs.indexOf(t.openerTab) >= 0)
            activate(t.openerTab)
        closeTab(t)
    }
    // quietly: not among the tabs closed lately (one that moved).
    function closeTab(t, quietly) {
        const i = tabs.indexOf(t)
        if (i < 0)
            return
        if (fullScreenTab === t)
            setPageFullScreen(false)
        const beside = leavePair(t)
        if (!t.isNewTab && !privateMode && !quietly)
            closedTabs = closedTabs.concat([{ url: t.url, title: t.title, container: t.container, when: Date.now() }]).slice(-25)
        app.pipTabGone(t)
        app.shareLeft(t, true)
        t.refuseShare()
        const list = tabs.slice()
        list.splice(i, 1)
        tabs = list
        if (currentTab === t)
            activate(beside || tabBeside(list, i))
        // The sites it showed may be left now (Main.forgetLeftSites).
        const p = t.profile
        if (list.length > 0)
            Qt.callLater(() => app.forgetLeftSites(p, false))
        t.destroy()
        if (list.length === 0)
            win.close()
    }
    // t goes, and the other side has the window to itself.
    function leavePair(t) {
        const other = t.partner
        if (other) {
            t.partner = null
            other.partner = null
        }
        if (tabBefore === t)
            tabBefore = null
        return other
    }
    // The tab to open when the one that was at i is gone from list: the next
    // or the nearest before it, not one folded away in its group if it can be.
    function tabBeside(list, i) {
        return list.slice(i).find(t => !isFolded(t)) || list.slice(0, i).reverse().find(t => !isFolded(t))
            || list[Math.min(i, list.length - 1)] || null
    }
    // ---- pinned tabs: small, at the left, reopened at every start.
    readonly property int pinnedCount: tabs.filter(t => t.pinned).length
    function pinTab(t, on) {
        if (!t || t.pinned === on || t.isNewTab && on)
            return
        const others = tabs.filter(x => x !== t)
        const pinned = others.filter(x => x.pinned)
        t.pinned = on
        t.group = 0
        // Last of the pinned ones, or first of the others.
        const list = others.slice()
        list.splice(pinned.length, 0, t)
        tabs = list
        tabStrip.reveal(t)
        logTabs((on ? "pinned " : "unpinned ") + t.url)
    }
    function togglePin() {
        if (currentTab)
            pinTab(currentTab, !currentTab.pinned)
    }
    // Right-click on a tab.
    function showTabMenu(t, x, y) {
        const items = []
        if (!t.isNewTab)
            items.push({ text: t.pinned ? "Unpin tab" : "Pin tab", icon: "pin", action: () => win.pinTab(t, !t.pinned) })
        if (t.view)
            items.push({ text: t.muted ? "Turn the sound on" : "Mute tab", icon: t.muted ? "speaker" : "mute",
                         action: () => { t.muted = !t.muted } })
        if (!t.pinned) {
            items.push({ text: "Add to a new group", icon: "group", action: () => win.editGroup(win.newGroup(t), x, y) })
            for (const g of groups.filter(g => g.id !== t.group))
                items.push({ text: "Add to " + (g.name !== "" ? "“" + g.name + "”" : "the " + (Theme.groupColorNames[g.color] || "unnamed") + " group"), icon: "group",
                             action: () => win.addToGroup(t, g.id) })
            if (t.group)
                items.push({ text: "Take out of its group", icon: "ungroup", action: () => win.leaveGroup(t) })
        }
        if (t.partner)
            items.push({ text: "Swap the sides", icon: "swap", enabled: t === currentTab || t.partner === currentTab, action: () => win.swapSides() },
                       { text: "End the split view", icon: "split", action: () => win.unpair(t) })
        else if (t !== currentTab)
            items.push({ text: "Show beside this page", icon: "split", action: () => win.showBeside(t) })
        else
            items.push({ text: "Split view with a new tab", icon: "split", action: () => win.toggleSplit() })
        items.push({ text: "Move to a new window", icon: "window", enabled: tabs.length > 1, action: () => win.app.moveTabToNewWindow(t, win) })
        if (!siteApp && !privateMode && !t.isNewTab) {
            for (const c of app.containers.filter(c => c.id !== t.container))
                items.push({ text: "Reopen as a " + c.name + " tab", icon: "user", tint: Theme.groupColor(c.color),
                             action: () => win.reopenInContainer(t, c.id, "", true) })
            if (t.container !== "")
                items.push({ text: "Reopen without a colour", icon: "user", action: () => win.reopenInContainer(t, "", "", true) })
        }
        if (!siteApp) {
            items.push({ text: "Duplicate tab", icon: "copy", enabled: !t.isNewTab, action: () => win.duplicateTab(t) })
            items.push({ text: "Bookmark all tabs…", icon: "star", enabled: tabs.some(x => !x.isNewTab), action: () => win.bookmarkAllTabs() })
        }
        items.push({ separator: true })
        items.push({ text: "Close tab", icon: "close", action: () => win.askToClose(t) })
        showMenu(x, y, items)
    }
    function showTabSearch() { tabSearch.show() }

    // ---- bookmarks, saved as a file other browsers can import
    function exportBookmarks() {
        if (Store.bookmarks().length === 0) {
            showNotice("There are no bookmarks to export yet", "", null, true)
            return
        }
        bookmarksFile.currentName = "Hermod bookmarks " + Qt.formatDate(new Date(), "yyyy-MM-dd") + ".html"
        bookmarksFile.open()
    }
    function saveBookmarks(file) {
        const r = Importer.exportBookmarks(file, Store.bookmarkTree())
        if (Backend.debugConsole())
            console.log("[bookmarks] exported", JSON.stringify(r))
        if (r.error)
            showNotice(r.error)
        else
            showNotice("Saved " + (r.count === 1 ? "1 bookmark" : r.count + " bookmarks"), "Show in folder",
                       () => Backend.showInFolder(decodeURIComponent(file.replace(/^file:\/\//, ""))), true)
    }
    // New tabs in the colours (the + button's right click, the main menu).
    function showNewTabMenu(x, y) {
        const items = [{ text: "New tab", icon: "plus", action: () => win.newTab("") }]
        if (!privateMode && !siteApp) {
            for (const c of app.containers)
                items.push({ text: "New " + c.name + " tab", icon: "user", tint: Theme.groupColor(c.color),
                             action: () => win.newTab("", false, false, false, c.id) })
            items.push({ separator: true },
                       { text: "Tabs in colours…", icon: "sliders", action: () => win.togglePanel("colours") })
        }
        showMenu(x, y, items)
    }

    // The same page again, beside it. A pinned tab's copy is pinned too; a
    // grouped one's joins the group. Without its back and forward history:
    // Qt restores a saved history only into its widgets' QWebEnginePage, and
    // crashes doing it into a Qt Quick view (6.12).
    function duplicateTab(t) {
        if (!t || siteApp)
            return null
        if (t.isNewTab)
            return newTab("")
        const d = tabComponent.createObject(content, { browser: win, profile: t.profile, container: t.container, initialUrl: t.url.toString() })
        d.pinned = t.pinned
        d.group = t.pinned ? 0 : t.group
        d.muted = t.muted
        const list = tabs.slice()
        let pos = list.indexOf(t) + 1
        // Not between the two of a split view.
        if (pos < list.length && list[pos].partner === t)
            pos++
        list.splice(pos, 0, d)
        tabs = list
        activate(d)
        if (Backend.debugConsole())
            console.log("[tabs] duplicated", t.url)
        return d
    }
    // Every page open in this window, in a new bookmark folder ("Tabs, 22
    // December"). A page bookmarked already stays where it is (one bookmark
    // per address). Returns the folder's id.
    function bookmarkAllTabs() {
        const pages = []
        for (const t of tabs)
            if (!t.isNewTab && pages.indexOf(t.url.toString()) < 0)
                pages.push(t.url.toString())
        if (pages.length === 0) {
            showNotice("There are no pages to bookmark in this window")
            return 0
        }
        let name = "Tabs, " + Qt.formatDate(new Date(), "d MMMM")
        if (Store.allFolders().some(f => f.name === name))
            name += " " + Qt.formatTime(new Date(), "hh:mm")
        const folder = Store.addFolder(name, 0)
        let added = 0
        for (const url of pages) {
            if (Store.isBookmarked(url))
                continue
            const t = tabs.find(x => x.url.toString() === url)
            Store.addBookmark(url, t ? t.title : url, folder)
            added++
        }
        const kept = pages.length - added
        showNotice((added === 1 ? "1 page" : added + " pages") + " bookmarked in “" + name + "”"
                   + (kept === 0 ? "" : kept === 1 ? ". 1 was bookmarked already and stays where it is"
                                                   : ". " + kept + " were bookmarked already and stay where they are"))
        if (Backend.debugConsole())
            console.log("[bookmarks] all tabs in", folder, name, "added:", added, "kept:", kept)
        return folder
    }

    // ---- the current site: dark mode, cookies and stored data
    function toggleSiteDark() {
        if (currentTab && !currentTab.isNewTab)
            currentTab.setDarkMode(!currentTab.darkMode)
    }
    // Deletes the site's cookies (example.com and its sub-sites) and this
    // page's stored data (local storage, databases, caches, service
    // workers), then reloads.
    function clearSiteData() {
        const t = currentTab
        if (!t || t.isNewTab)
            return
        const host = Backend.host(t.url)
        const cookies = SiteData.clearCookies(t.profile, host)
        t.view.runJavaScript("(async () => {"
            + " try { localStorage.clear(); sessionStorage.clear(); } catch (e) {}"
            + " try { if (indexedDB.databases) for (const d of await indexedDB.databases()) indexedDB.deleteDatabase(d.name); } catch (e) {}"
            + " try { for (const k of await caches.keys()) await caches.delete(k); } catch (e) {}"
            + " try { for (const r of await navigator.serviceWorker.getRegistrations()) await r.unregister(); } catch (e) {}"
            + " })()", WebEngineScript.ApplicationWorld)
        if (Backend.debugConsole())
            console.log("[sitedata] cleared", host, "cookies:", cookies)
        clearReload.tab = t
        clearReload.restart()
        showNotice("Cookies and site data of " + SiteData.siteOf(host) + " cleared")
    }
    Timer {
        id: clearReload
        property var tab: null
        interval: 600
        onTriggered: if (tab && tab.view) tab.view.reload()
    }

    // ---- tab groups: [{ id, name, color, collapsed }]. A group's tabs are
    // beside each other (Tab.group is its id); folded away, only its name shows.
    property var groups: []
    property int nextGroupId: 1
    // What the tab strip shows: { kind: "tab", tab, group } and, before the
    // first tab of each group, { kind: "group", group }.
    readonly property var stripItems: {
        const out = []
        let last = 0
        for (const t of tabs) {
            const g = t.group ? groups.find(x => x.id === t.group) || null : null
            if (g && g.id !== last)
                out.push({ kind: "group", group: g })
            last = g ? g.id : 0
            if (!g || !g.collapsed)
                out.push({ kind: "tab", tab: t, group: g })
        }
        return out
    }
    readonly property var shownTabs: stripItems.filter(i => i.kind === "tab").map(i => i.tab)
    function tabsIn(id) { return tabs.filter(t => t.group === id) }
    function isFolded(t) { return t.group !== 0 && groups.some(g => g.id === t.group && g.collapsed) }
    function changeGroup(id, change) {
        groups = groups.map(g => g.id === id ? Object.assign({}, g, change) : g)
        if (ordinary)
            app.saveSessionSoon()
    }
    // Groups without tabs go.
    function tidyGroups() {
        if (groups.some(g => !tabs.some(t => t.group === g.id)))
            groups = groups.filter(g => tabs.some(t => t.group === g.id))
    }
    function logTabs(what) {
        if (!Backend.debugConsole())
            return
        console.log("[tabs]", what, "order:", tabs.map(t => (t.pinned ? "*" : "") + (t.group ? "{" + t.group + "}" : "") + t.url).join(" | "))
    }
    function addGroup(name, color, collapsed) {
        const id = nextGroupId++
        const free = Object.keys(Theme.groupColors).filter(c => !groups.some(g => g.color === c))
        groups = groups.concat([{ id: id, name: name || "", color: color || free[0] || "blue", collapsed: !!collapsed }])
        return id
    }
    // A new group of t alone, where t is (after its old group).
    function newGroup(t) {
        leaveGroup(t)
        const id = addGroup("", "", false)
        t.group = id
        logTabs("new group")
        return id
    }
    function addToGroup(t, id) {
        if (t.pinned || t.group === id)
            return
        const list = tabs.filter(x => x !== t)
        const mates = list.filter(x => x.group === id)
        if (mates.length === 0)
            return
        list.splice(list.indexOf(mates[mates.length - 1]) + 1, 0, t)
        t.group = id
        tabs = list
        tidyGroups()
        if (t === currentTab && isFolded(t))
            changeGroup(id, { collapsed: false })
        logTabs("into a group")
    }
    function leaveGroup(t) {
        const mates = t.group ? tabsIn(t.group).filter(x => x !== t) : []
        if (mates.length > 0) {
            const list = tabs.filter(x => x !== t)
            list.splice(list.indexOf(mates[mates.length - 1]) + 1, 0, t)
            t.group = 0
            tabs = list
        } else {
            t.group = 0
            tidyGroups()
        }
    }
    // Folded with the open tab in it, the nearest tab outside opens (a new
    // one if there is none).
    function toggleGroup(id) {
        const g = groups.find(x => x.id === id)
        if (!g)
            return
        if (!g.collapsed && currentTab && currentTab.group === id) {
            const mates = tabsIn(id)
            const free = t => t && t.group !== id && !isFolded(t)
            const after = tabs.slice(tabs.indexOf(mates[mates.length - 1]) + 1).find(free)
            const before = tabs.slice(0, tabs.indexOf(mates[0])).reverse().find(free)
            if (after || before)
                activate(after || before)
            else
                newTab("")
        }
        changeGroup(id, { collapsed: !g.collapsed })
    }
    function ungroup(id) {
        for (const t of tabsIn(id))
            t.group = 0
        tidyGroups()
    }
    function closeGroup(id) {
        const list = tabsIn(id)
        askAll(list, () => list.forEach(t => win.closeTab(t)))
    }
    function newTabInGroup(id) { addToGroup(newTab(""), id) }
    function moveGroupToNewWindow(id) {
        win.app.moveTabsToNewWindow(tabsIn(id), win, groups.find(g => g.id === id))
    }
    function editGroup(id, x, y) { groupEditor.openFor(id, x, y) }
    // A tab of a saved session, or one that came from another window, goes
    // into its group; ids turns the group's id there into its id here.
    function restoreGroup(t, group, ids) {
        if (!ids[group.id])
            ids[group.id] = addGroup(group.name, Theme.groupColors[group.color] ? group.color : "", false)
        t.group = ids[group.id]
    }

    // Puts a strip item (a tab or a group) at place among the others of the
    // strip; on a group's name (onto), into that group. A tab put between two
    // tabs of a group joins it, and one past the last tab leaves its own.
    function placeItem(item, place, onto, past) {
        const moving = item.kind === "group" ? tabsIn(item.group.id) : [item.tab]
        const others = stripItems.filter(i => i.kind === "group" ? item.kind !== "group" || i.group.id !== item.group.id
                                                                 : moving.indexOf(i.tab) < 0)
        place = Math.max(0, Math.min(others.length, place))
        let group = 0
        if (item.kind === "group") {
            // Not among the pinned tabs, and not inside another group.
            while (place < others.length && others[place].kind === "tab" && (others[place].tab.pinned || others[place].group))
                place++
            group = item.group.id
        } else if (item.tab.pinned) {
            place = Math.min(place, others.filter(o => o.kind === "tab" && o.tab.pinned).length)
        } else {
            place = Math.max(place, others.filter(o => o.kind === "tab" && o.tab.pinned).length)
            if (onto) {
                group = onto.id
                place = others.findIndex(o => o.kind === "group" && o.group.id === onto.id) + 1
            } else if (!past && place > 0) {
                const previous = others[place - 1], next = others[place]
                const before = previous.group && !previous.group.collapsed ? previous.group.id : 0
                const after = next && next.kind === "tab" && next.group ? next.group.id : 0
                if (before && (before === after || before === item.tab.group))
                    group = before
            }
        }
        const list = []
        others.forEach((o, i) => {
            if (i === place)
                list.push(...moving)
            if (o.kind === "tab")
                list.push(o.tab)
            else if (o.group.collapsed)
                list.push(...tabsIn(o.group.id).filter(t => moving.indexOf(t) < 0))
        })
        if (place >= others.length)
            list.push(...moving)
        if (moving.every(t => t.group === group) && list.every((t, i) => t === tabs[i]))
            return
        for (const t of moving)
            t.group = group
        tabs = list
        tidyGroups()
        if (currentTab && isFolded(currentTab))
            changeGroup(currentTab.group, { collapsed: false })
        tabStrip.reveal(moving[0])
        logTabs("moved")
    }
    function moveCurrentTab(step) {
        const i = stripItems.findIndex(x => x.kind === "tab" && x.tab === currentTab)
        if (i >= 0)
            placeItem(stripItems[i], i + step, null, i + step > stripItems.length - 1)
    }
    // Dragged out of the strip.
    function itemTornOff(item) {
        if (item.kind === "group")
            moveGroupToNewWindow(item.group.id)
        else
            app.moveTabToNewWindow(item.tab, win)
    }
    // Takes t out of this window, without closing it (it is moving).
    function detachTab(t) {
        const i = tabs.indexOf(t)
        if (i < 0)
            return
        const beside = leavePair(t)
        const list = tabs.slice()
        list.splice(i, 1)
        tabs = list
        t.visible = false
        if (currentTab === t) {
            currentTab = null
            activate(beside || tabBeside(list, i))
        }
        t.group = 0
    }
    // Takes in a tab from another window.
    function adoptTab(t) {
        t.visible = false
        t.parent = content
        t.browser = win
        tabs = tabs.concat([t])
        activate(t)
    }
    // The tab this window closed last, or a window closed since then.
    function reopenClosedTab() {
        const last = closedTabs[closedTabs.length - 1]
        for (let w; ordinary && (w = app.closedWindows[app.closedWindows.length - 1]) && (!last || w.when >= last.when);)
            if (app.reopenWindow(w, win))
                return
        if (!last) {
            showNotice(privateMode ? "Private windows don't remember closed tabs" : "No closed tab or window to reopen", "", null, true)
            return
        }
        closedTabs = closedTabs.slice(0, -1)
        newTab(last.url, false, false, false, last.container)
    }
    // The page of tab t (or url) in a tab of colour c ("" none), in its
    // place. A tab that hasn't shown a page closes; one that has stays,
    // unless replace.
    function reopenInContainer(t, c, url, replace) {
        if (tabs.indexOf(t) < 0 || privateMode || siteApp)
            return null
        const n = newTab(url || t.url, false, false, false, c)
        n.group = t.pinned ? 0 : t.group
        n.muted = t.muted
        const list = tabs.filter(x => x !== n)
        let pos = list.indexOf(t) + 1
        if (pos < list.length && list[pos].partner === t)
            pos++
        list.splice(Math.max(pos, pinnedCount), 0, n)
        tabs = list
        if (Backend.debugConsole())
            console.log("[colours] opened", url || t.url, "in", c || "no colour", replace || !t.everLoaded ? "instead of its tab" : "beside its tab")
        if (replace || !t.everLoaded)
            closeTab(t, true)
        activate(n)
        return n
    }
    function selectTab(i) {
        if (i >= 0 && i < shownTabs.length)
            activate(shownTabs[i])
    }
    function cycleTab(step) {
        const list = shownTabs
        if (list.length > 1)
            activate(list[(list.indexOf(currentTab) + step + list.length) % list.length])
    }
    function sessionTabs() {
        return tabs.filter(t => !t.isNewTab).map(t => ({ url: t.url, title: t.title, pinned: t.pinned, active: t === currentTab, container: t.container,
                                                         group: groups.find(g => g.id === t.group) || null,
                                                         split: t.partner && !t.partner.isNewTab
                                                             ? { id: tabs.indexOf(t.onRight ? t.partner : t), right: t.onRight, share: t.share } : null }))
    }

    // ---- navigation

    function navigate(text) {
        const shortcut = Prefs.shortcutFor(text)
        const url = shortcut ? shortcut.url : Backend.inputToUrl(text, Prefs.searchTemplate())
        if (url !== "")
            openUrl(url)
    }
    function openUrl(url) {
        if (!currentTab || siteApp)
            newTab(url)
        else {
            currentTab.view.url = url
            currentTab.view.forceActiveFocus()
        }
    }
    function openInNewTab(url, background) { newTab(url, background, true) }

    function handleNewWindow(request, fromTab) {
        // Pop-ups a page opens on its own, without a click, are blocked.
        if (!request.userInitiated) {
            showNotice("Blocked a pop-up from " + Backend.siteName(fromTab.url))
            return
        }
        const url = request.requestedUrl.toString()
        // A site app's pop-ups (a login, a call) and its own pages are its windows.
        if (siteApp && (request.destination === WebEngineNewWindowRequest.InNewDialog
                        || request.destination === WebEngineNewWindowRequest.InNewTab && isOwnSite(url))) {
            const w = app.siteAppWindow(siteApp, "", true)
            rememberOpener(w.currentTab, fromTab, request)
            request.openIn(w.view)
            return
        }
        // In the same colour, its pop-up shares its logins.
        const t = newTab("", request.destination === WebEngineNewWindowRequest.InNewBackgroundTab, true, true, fromTab.container)
        rememberOpener(t, fromTab, request)
        request.openIn(t.view)
    }
    function rememberOpener(t, fromTab, request) {
        t.openedFrom = fromTab.signInFrom
        t.openerTab = fromTab
        t.dialog = request.destination === WebEngineNewWindowRequest.InNewDialog
    }
    // Is that address on the site app's own site?
    function isOwnSite(url) {
        const host = Backend.host(url), own = Backend.host(siteApp.url)
        const site = SiteData.siteOf(host)
        return host === own || site !== "" && site === SiteData.siteOf(own)
    }
    function showSiteAppMenu(x, y) {
        const t = currentTab
        showMenu(x, y, [
            { text: "Reload", icon: "reload", action: () => t.view.reload() },
            { text: "Find on page", icon: "search", action: () => win.openFind() },
            { text: "Print…", icon: "file", action: () => win.printPage() },
            { text: t.darkMode ? "Stop dark mode on this site" : "Dark mode on this site", icon: "moon", action: () => win.toggleSiteDark() },
            { separator: true },
            { text: "Copy the address", icon: "copy", action: () => Backend.copyText(t.url, false) },
            { text: "Open in a Hermod window", icon: "external", action: () => win.app.tabInBrowser(t.url, false, false) },
            { text: "Downloads", icon: "download", action: () => win.togglePanel("downloads") },
            { separator: true },
            { text: "Site apps", icon: "apps", action: () => win.togglePanel("siteapps") }
        ])
    }

    // The star or Ctrl+D: the page is bookmarked (on the bookmarks bar) and
    // the editor opens below the star to name it, move it or take it back.
    function bookmarkPage() {
        const t = currentTab
        if (!t || t.isNewTab)
            return
        const isNew = !Store.isBookmarked(t.url)
        if (isNew)
            Store.addBookmark(t.url, t.title, 0)
        const p = addressBar.starPoint()
        bookmarkEditor.editBookmark(t.url, true, isNew, p.x, p.y)
    }
    function toggleReader() {
        if (currentTab)
            currentTab.toggleReader()
    }
    // From the reading list: the page, then its reader view.
    function openInReader(url) {
        openUrl(url)
        if (currentTab)
            currentTab.readerWanted = true
    }
    // from: the tab it's added from (its page, or a link in it). A copy is
    // kept to read offline, but not from private windows.
    function addToReadingList(url, title, from) {
        const again = Store.inReadingList(url)
        Store.addToReadingList(url, title)
        const keeps = Prefs.values.offlineReading && /^https?:/i.test(url)
        if (keeps && !privateMode) {
            if (Offline.status(url).state === "kept")
                Offline.markRead(url, false, Date.now())
            else
                app.keepForOffline(url, from && from.url === url ? from : null, from ? from.profile : profile)
        }
        showNotice((again ? "It's in the reading list, as unread" : "Added to the reading list")
                   + (keeps && !privateMode ? ", to read offline too" : keeps ? ". Nothing is kept to read offline from private windows" : ""))
    }
    // The copy of url kept to read offline, in the open tab.
    function openKept(url) {
        openUrl(url)
        if (currentTab)
            currentTab.keptWanted = true
    }
    // A folder of the bookmarks bar: a menu of what's in it; a folder in it
    // opens its own menu in the same place.
    function showFolderMenu(folder, x, y) {
        const items = []
        const urls = []
        for (const item of Store.folderItems(folder)) {
            if (item.kind === "folder") {
                items.push({ text: item.name, icon: "folder", action: () => win.showFolderMenu(item.id, x, y) })
            } else {
                urls.push(item.url)
                items.push({ text: item.title || Backend.siteName(item.url), icon: "star", action: () => win.openUrl(item.url) })
            }
        }
        if (items.length === 0)
            items.push({ text: "This folder is empty", icon: "folder", enabled: false, action: () => {} })
        if (urls.length > 1) {
            items.push({ separator: true })
            items.push({ text: "Open all " + urls.length + " in new tabs", icon: "plus", enabled: urls.length <= 40,
                         action: () => urls.forEach((u, i) => win.openInNewTab(u, i > 0)) })
        }
        showMenu(x, y, items)
    }

    // ---- dragging bookmarks and folders, in the bookmarks bar and panel
    // (BookmarkDragArea starts it). The item's label follows the pointer;
    // the DropAreas under it show what letting go does (bookmarkDropZone)
    // and do it (dropBookmarkOn, dropBookmarkInto).

    property var draggedBookmark: null
    property var draggedTree: []       // a dragged folder and the folders in it
    function startBookmarkDrag(item, x, y) {
        draggedBookmark = item
        draggedTree = item.kind === "folder" ? Store.folderTree(item.id) : []
        bookmarkGhost.item = item
        bookmarkGhost.x = x + 14
        bookmarkGhost.y = y + 10
        bookmarkGhost.Drag.active = true
    }
    function moveBookmarkDrag(x, y) {
        bookmarkGhost.x = x + 14
        bookmarkGhost.y = y + 10
    }
    function dropBookmark() {
        if (bookmarkGhost.Drag.active)
            bookmarkGhost.Drag.drop()
        endBookmarkDrag()
    }
    function cancelBookmarkDrag() {
        if (bookmarkGhost.Drag.active)
            bookmarkGhost.Drag.cancel()
        endBookmarkDrag()
    }
    function endBookmarkDrag() {
        bookmarkGhost.Drag.active = false
        bookmarkGhost.item = null
        draggedBookmark = null
        draggedTree = []
    }
    // What letting go of the dragged item over target (in targetFolder) does,
    // at fraction (0 to 1) along it: "before" or "after" it; "onto" it (into a
    // folder, or a bookmark on a bookmark makes a folder of both); or "". Not
    // before or after when the list has no order of its own (search results).
    function bookmarkDropZone(target, targetFolder, fraction, ordered) {
        const dragged = draggedBookmark
        if (!dragged || !target || Store.sameItem(dragged, target))
            return ""
        const beside = ordered && draggedTree.indexOf(targetFolder) < 0
        const onto = target.kind === "folder" ? draggedTree.indexOf(target.id) < 0 : dragged.kind === "bookmark"
        if (onto && beside)
            return fraction < 0.25 ? "before" : fraction > 0.75 ? "after" : "onto"
        if (onto)
            return "onto"
        if (beside)
            return fraction < 0.5 ? "before" : "after"
        return ""
    }
    function dropBookmarkOn(target, zone) {
        const dragged = draggedBookmark
        if (Backend.debugConsole())
            console.log("[bookmarks] drop", JSON.stringify(dragged), zone, JSON.stringify(target))
        if (!dragged || zone === "")
            return
        if (zone === "onto" && target.kind === "folder") {
            if (Store.moveInto(dragged, target.id))
                showNotice("Moved into “" + target.name + "”", "", null, true)
        } else if (zone === "onto") {
            // The new folder's name is chosen at once (Enter keeps it).
            const id = Store.groupInFolder(dragged, target, "New folder")
            if (id)
                bookmarkEditor.editFolder(id, undefined, undefined, true)
        } else {
            Store.moveBeside(dragged, target, zone === "after")
        }
    }
    // Can the dragged item go into folder (at its end)?
    function canDropInto(folder) {
        return !!draggedBookmark && draggedTree.indexOf(folder) < 0
    }
    function dropBookmarkInto(folder, name) {
        const dragged = draggedBookmark
        if (Backend.debugConsole())
            console.log("[bookmarks] drop", JSON.stringify(dragged), "into", folder)
        if (dragged && canDropInto(folder) && Store.moveInto(dragged, folder) && name)
            showNotice("Moved to “" + name + "”", "", null, true)
    }

    function zoom(step) {
        if (!view || currentTab.isNewTab)
            return
        const levels = [0.25, 0.33, 0.5, 0.67, 0.75, 0.8, 0.9, 1, 1.1, 1.25, 1.5, 1.75, 2, 2.5, 3, 4, 5]
        if (step === 0) {
            currentTab.setZoom(1)
            return
        }
        const z = view.zoomFactor
        if (step > 0)
            currentTab.setZoom(levels.find(l => l > z + 0.001) || levels[levels.length - 1])
        else
            currentTab.setZoom(levels.slice().reverse().find(l => l < z - 0.001) || levels[0])
    }

    function savePdf() {
        if (!view || currentTab.isNewTab)
            return
        const name = (currentTab.title || "page").replace(/[\/\\:*?"<>|]/g, "_").substring(0, 80)
        view.printToPdf(Backend.downloadsDir + "/" + name + ".pdf")
    }

    // Printing: the desktop's print dialog first (Printer.prepare), then the
    // page as a PDF on the chosen paper (Tab's pdfPrintingFinished sends it).
    property var printJobs: ({})
    function printPage(t) {
        t = t || currentTab
        if (!t || t.isNewTab || t.printJob)
            return
        printJobs[Printer.prepare(t.title)] = t
    }
    Connections {
        target: Printer
        function onPrepared(job, pageSizeId, landscape) {
            const t = win.printJobs[job]
            if (!t)
                return
            if (Backend.debugConsole())
                console.log("[print] job", job, "paper", pageSizeId, landscape ? "landscape" : "portrait")
            t.printJob = job
            t.view.printToPdf(Printer.tempFile(job), pageSizeId,
                              landscape ? WebEngineView.Landscape : WebEngineView.Portrait)
        }
        function onDone(job, ok, message) {
            const t = win.printJobs[job]
            if (!t)
                return
            if (Backend.debugConsole())
                console.log("[print] job", job, ok ? "sent" : "not sent", message)
            delete win.printJobs[job]
            if (ok)
                win.showNotice("Sent to the printer")
            else if (message !== "")
                win.showNotice(message)
        }
    }

    function openFind() {
        if (currentTab && !currentTab.isNewTab && !currentTab.inPip)
            findBar.open()
    }
    function findResult(result) { findBar.result(result) }

    function togglePanel(page) {
        panelPage = panelPage === page ? "" : page
    }

    // ---- window

    function toggleMaximized() {
        if (maximized)
            showNormal()
        else
            showMaximized()
    }
    function setPageFullScreen(on, t) {
        // A page that lost it already has no say in another's.
        if (!on && fullScreenTab && t && t !== fullScreenTab)
            return
        fullScreenTab = on ? t : null
        if (on === pageFullScreen)
            return
        pageFullScreen = on
        if (on) {
            Backend.setFullScreen(win, true)
        } else {
            Backend.setFullScreen(win, false)
        }
    }
    // Out of a page's full screen, whether or not the page answers.
    function leavePageFullScreen() {
        const t = fullScreenTab
        setPageFullScreen(false)
        if (t)
            t.view.triggerWebAction(WebEngineView.ExitFullScreen)
    }
    function toggleFullScreen() {
        if (pageFullScreen) {
            leavePageFullScreen()
        } else if (fullScreen) {
            Backend.setFullScreen(win, false)
        } else {
            Backend.setFullScreen(win, true)
        }
    }

    function showMenu(x, y, items) { pageMenu.openAt(x, y, items) }

    // ---- developer tools

    function openDevTools(t, inspectElement) {
        if (!t || t.isNewTab)
            return
        if (!t.devTools) {
            t.devTools = devToolsComponent.createObject(null, { tab: t })
        } else {
            t.devTools.raise()
            t.devTools.requestActivate()
        }
        // The element under the right-click that opened them.
        if (inspectElement)
            Qt.callLater(() => t.view.triggerWebAction(WebEngineView.InspectElement))
    }
    function toggleDevTools() {
        const t = currentTab
        if (t && t.devTools)
            t.devTools.close()
        else
            openDevTools(t, false)
    }

    function showExtensionsMenu() {
        const p = extensionsButton.mapToItem(win.contentItem, 0, extensionsButton.height + 4)
        showMenu(p.x - 270 + extensionsButton.width, p.y, [
            { text: "Chrome Web Store", icon: "external", action: () => win.newTab(win.app.chromeWebStoreUrl) },
            { text: "Manage extensions", icon: "puzzle", action: () => win.togglePanel("extensions") }
        ])
    }

    // A short message; with actionText it has a button, and stays until it
    // is used or closed. A short message over one with a button hides it
    // only for a moment.
    // A notice with an action stays until it's closed, unless brief.
    // Choosing a part of the page to hide; at x, y (CSS pixels of the page),
    // the part there is chosen at once.
    function hidePart(at) {
        if (!currentTab)
            return
        const p = typeof at === "string" && at !== "" ? at.split(",").map(Number) : []
        if (p.length === 2)
            currentTab.startPicking(p[0], p[1])
        else
            currentTab.startPicking()
    }
    // A link copied from a page, without its tracking parameters
    // (Prefs.cleanLinks); as the engine copies it if there are none.
    function copyLink(link, v) {
        const clean = AdBlock.cleanLink(link)
        if (clean === link)
            v.triggerWebAction(WebEngineView.CopyLinkToClipboard)
        else
            Backend.copyText(clean, false)
        if (Backend.debugConsole())
            console.log("[links] copied", clean === link ? "as it is" : "without tracking:", clean)
    }
    // Something for the phone (Gna). It waits there until the phone's page is open.
    readonly property bool hasPhone: Gna.devices.length > 0 && !privateMode
    function sendToPhone(text) {
        const ok = Gna.sendText(text)
        showNotice(!ok ? "That's too long to send" : Gna.devices.some(d => d.online) ? "Sent to your phone"
                       : Gna.working ? "Your phone gets it when you open " + Gna.title + " there"
                       : "Your phone can get it when you're on your own network", "", null, true)
    }
    // second: another button, { text, action }, beside a brief notice's own.
    function showNotice(message, actionText, action, brief, second) {
        notice.second = second || null
        if (!action && notice.action && !notice.brief && notice.opacity > 0)
            notice.waiting = { message: noticeText.text, actionText: notice.actionText, action: notice.action }
        else if (action)
            notice.waiting = null
        noticeText.text = message
        Accessible.announce(message.replace(/<[^>]+>/g, "") + (actionText ? " " + actionText + "?" : ""))
        notice.actionText = actionText || ""
        notice.action = action || null
        notice.brief = !!brief
        notice.opacity = 1
        noticeTimer.interval = notice.action ? 7000 : 3200
        if (notice.action && !notice.brief)
            noticeTimer.stop()
        else
            noticeTimer.restart()
    }

    // ---- a tab's card (TabPreview), shown when the pointer rests on it; it
    // follows the pointer to the next tab at once.
    property var previewWanted: null   // { tab, chip }
    function tabHover(t, chip, on) {
        if (on) {
            previewWanted = { tab: t, chip: chip }
            previewHide.stop()
            if (tabPreview.tab)
                tabPreview.showFor(t, chip)
            else if (Prefs.values.tabPreviews)
                previewDelay.restart()
        } else if (previewWanted && previewWanted.tab === t) {
            previewWanted = null
            previewDelay.stop()
            previewHide.restart()
        }
    }
    Timer {
        id: previewDelay
        interval: 600
        onTriggered: if (win.previewWanted) tabPreview.showFor(win.previewWanted.tab, win.previewWanted.chip)
    }
    Timer {
        id: previewHide
        interval: 150
        onTriggered: if (!win.previewWanted) tabPreview.tab = null
    }

    // ---- picture-in-picture (Main.openPip): the tab's video in a little
    // window above the others. src: the video meant, if one was pointed at.
    function togglePip(src) {
        const t = currentTab
        if (!t || t.isNewTab)
            return
        if (t.inPip)
            app.closePip(false)
        else
            app.openPip(t, src || "")
    }

    // ---- reading aloud (ReadAloud), if it's switched on
    function readAloud() {
        const r = app.reader
        if (r.active && r.tab && r.tab.browser === win && !r.needsVoice)
            r.toggle()
        else
            r.start(currentTab, "screen")
    }

    // ---- translation (TranslatePage)
    function translatePage() { addressBar.translateButton.openPopup() }

    // ---- screenshots (ScreenshotOverlay)
    function takeScreenshot() {
        if (currentTab && !currentTab.inPip)
            screenshotOverlay.start(currentTab)
    }

    // ---- right-click menu of a page

    function showContextMenu(request, tab) {
        const v = tab.view
        const link = request.linkUrl.toString()
        const media = request.mediaUrl.toString()
        const selection = request.selectedText
        const items = []
        const sep = { separator: true }

        if (link !== "") {
            items.push({ text: "Open link in new tab", icon: "plus", action: () => openInNewTab(link, true) })
            if (!siteApp)
                items.push({ text: tab.partner ? "Open link on the other side" : "Open link beside this page", icon: "split", action: () => openBeside(link) })
            items.push(
                       { text: "Open link in new window", icon: "window", action: () => app.newWindow([link], false) },
                       { text: "Open link in private window", icon: "private", action: () => app.newWindow([link], true) })
            // In a tab of a colour, with that colour's logins.
            if (!siteApp && !privateMode && /^https?:/i.test(link))
                for (const c of app.containers.filter(c => c.id !== tab.container))
                    items.push({ text: "Open link in a " + c.name + " tab", icon: "user", tint: Theme.groupColor(c.color),
                                 action: () => newTab(link, true, true, false, c.id) })
            items.push({ text: "Copy link address", icon: "copy", action: () => copyLink(link, v) })
            if (hasPhone && /^https?:/i.test(link))
                items.push({ text: "Send link to phone", icon: "phone", action: () => sendToPhone(AdBlock.cleanLink(link)) })
            items.push(
                       { text: "Add link to reading list", icon: "glasses", enabled: Store.recordable(link),
                         action: () => addToReadingList(link, request.linkText.trim(), tab) },
                       { text: "Download link", icon: "download", action: () => {
                           // Asked before the site is: the engine doesn't for these.
                           if (!app.refuseDownload(link, link.split(/[?#]/)[0].split("/").pop() || Backend.host(link), tab.isPrivate ? app.privateSession : 0))
                               v.triggerWebAction(WebEngineView.DownloadLinkToDisk)
                       } },
                       sep)
        }
        if (request.mediaType === ContextMenuRequest.MediaTypeImage) {
            items.push({ text: "Open image in new tab", icon: "external", action: () => openInNewTab(media, true) },
                       { text: "Copy image", icon: "copy", action: () => v.triggerWebAction(WebEngineView.CopyImageToClipboard) },
                       { text: "Copy image address", icon: "copy", action: () => v.triggerWebAction(WebEngineView.CopyImageUrlToClipboard) },
                       { text: "Save image", icon: "download", action: () => v.triggerWebAction(WebEngineView.DownloadImageToDisk) },
                       sep)
        }
        if (request.mediaType === ContextMenuRequest.MediaTypeVideo)
            items.push({ text: "Picture-in-picture", icon: "pip", action: () => togglePip(media) }, sep)
        // A word the spell checker doesn't know: what it may be, or a word to keep.
        const misspelled = request.misspelledWord
        if (Backend.debugConsole() && request.isContentEditable)
            console.log("[spelling] menu for", JSON.stringify(misspelled), "suggestions", JSON.stringify(request.spellCheckerSuggestions))
        if (request.isContentEditable && misspelled !== "") {
            const suggestions = request.spellCheckerSuggestions.slice(0, 6)
            for (const word of suggestions)
                items.push({ text: word, icon: "check", action: () => v.replaceMisspelledWord(word) })
            if (suggestions.length === 0)
                items.push({ text: "No suggestions", icon: "", enabled: false, action: () => {} })
            const shown = misspelled.length > 24 ? misspelled.substring(0, 24) + "…" : misspelled
            items.push({ text: "Add “" + shown + "” to the dictionary", icon: "plus",
                         action: () => {
                             if (SpellCheck.addWord(misspelled)) {
                                 app.wordAdded(v, misspelled)
                                 showNotice("“" + shown + "” added to your dictionary")
                             }
                         } },
                       sep)
        }
        if (request.isContentEditable) {
            if (tab.inPassword)
                items.push({ text: "Suggest a strong password", icon: "key", action: () => tab.askForPassword() }, sep)
            const f = request.editFlags
            items.push({ text: "Undo", icon: "back", enabled: !!(f & ContextMenuRequest.CanUndo), action: () => v.triggerWebAction(WebEngineView.Undo) },
                       { text: "Redo", icon: "forward", enabled: !!(f & ContextMenuRequest.CanRedo), action: () => v.triggerWebAction(WebEngineView.Redo) },
                       sep,
                       { text: "Cut", icon: "", enabled: !!(f & ContextMenuRequest.CanCut), action: () => v.triggerWebAction(WebEngineView.Cut) },
                       { text: "Copy", icon: "copy", enabled: !!(f & ContextMenuRequest.CanCopy), action: () => v.triggerWebAction(WebEngineView.Copy) },
                       { text: "Paste", icon: "", enabled: !!(f & ContextMenuRequest.CanPaste), action: () => v.triggerWebAction(WebEngineView.Paste) },
                       { text: "Select all", icon: "", enabled: !!(f & ContextMenuRequest.CanSelectAll), action: () => v.triggerWebAction(WebEngineView.SelectAll) })
        } else if (selection !== "") {
            const shown = selection.length > 24 ? selection.substring(0, 24) + "…" : selection
            items.push({ text: "Copy", icon: "copy", action: () => v.triggerWebAction(WebEngineView.Copy) },
                       { text: "Search " + Prefs.engine().name + " for “" + shown + "”", icon: "search",
                         action: () => openInNewTab(Backend.searchUrl(selection, Prefs.searchTemplate()), false) })
            items.push({ text: "Translate “" + shown + "”", icon: "translate",
                         action: () => {
                             const at = v.mapToItem(win.contentItem, request.position.x, request.position.y)
                             translateCard.show(selection, tab.translation.language, at.x, at.y + 8)
                         } })
            if (Prefs.values.readAloud)
                items.push({ text: "Read “" + shown + "” aloud", icon: "speaker", action: () => app.reader.start(tab, "selection", 0, 0, selection) })
            if (hasPhone)
                items.push({ text: "Send “" + shown + "” to phone", icon: "phone", action: () => sendToPhone(selection) })
        }
        if (link === "" && media === "" && selection === "" && !request.isContentEditable) {
            items.push({ text: "Back", icon: "back", enabled: v.canGoBack, action: () => v.goBack() },
                       { text: "Forward", icon: "forward", enabled: v.canGoForward, action: () => v.goForward() },
                       { text: "Reload", icon: "reload", action: () => v.reload() },
                       sep,
                       { text: "Add page to reading list", icon: "glasses", enabled: Store.recordable(tab.url),
                         action: () => addToReadingList(tab.url, tab.title, tab) },
                       { text: "Send page to phone", icon: "phone", enabled: hasPhone && /^https?:/i.test(tab.url), action: () => sendToPhone(tab.url) },
                       { text: tab.translation.active ? "Show original" : "Translate page…", icon: "translate", enabled: tab.translation.active || tab.translation.possible && !siteApp,
                         action: () => tab.translation.active ? tab.translation.showOriginal() : translatePage() })
            if (Prefs.values.readAloud && !tab.isNewTab)
                items.push({ text: "Read aloud from here", icon: "speaker",
                             action: () => app.reader.start(tab, "point", request.position.x / v.zoomFactor, request.position.y / v.zoomFactor) })
            items.push(
                       { text: "Take a screenshot", icon: "camera", action: () => takeScreenshot() },
                       { text: "Print…", icon: "file", action: () => printPage(tab) },
                       { text: "Save page as PDF", icon: "file", action: () => savePdf() },
                       { text: "View page source", icon: "", action: () => openInNewTab("view-source:" + tab.url, false) })
        }
        // The part under the pointer, hidden for good on this site (HideBar).
        if (!tab.isNewTab && !tab.isPrivate && !request.isContentEditable && /^https?:/.test(tab.url))
            items.push(sep, { text: "Hide this part of the page…", icon: "eye-off",
                              action: () => tab.startPicking(request.position.x / v.zoomFactor, request.position.y / v.zoomFactor) })
        if (!tab.isNewTab)
            items.push(sep, { text: "Inspect", icon: "", action: () => openDevTools(tab, true) })
        while (items.length && (items[0].separator || items[items.length - 1].separator)) {
            if (items[0].separator)
                items.shift()
            else
                items.pop()
        }
        if (items.length === 0)
            return
        const p = v.mapToItem(win.contentItem, request.position.x, request.position.y)
        pageMenu.openAt(p.x, p.y, items)
    }

    // ---- layout

    Component {
        id: tabComponent
        Tab {}
    }
    Component {
        id: devToolsComponent
        DevTools {}
    }

    // Tabs out of sight go to sleep after a while (Tab.rest).
    Timer {
        interval: Math.min(60, Backend.tabSleepAfter("freeze")) * 1000
        repeat: true
        running: true
        onTriggered: {
            const now = Date.now()
            for (const t of win.tabs)
                t.rest(now)
        }
    }

    Rectangle {
        id: frame
        anchors.fill: parent
        radius: win.cornerRadius
        color: Theme.alpha(Theme.bg, Theme.windowOpacity)
        border.width: win.cornerRadius > 0 ? 1 : 0
        border.color: win.privateMode ? Theme.alpha(Theme.violet, 0.7) : Theme.alpha(Theme.border, 0.95)

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: frame.border.width
            spacing: 0

            // Title bar: Hermod's rune, the tabs, and the window buttons. With
            // the tabs down the side, the toolbar is the title bar too.
            Item {
                id: header
                Layout.fillWidth: true
                Layout.preferredHeight: 44
                visible: win.showTabs && !win.verticalTabs

                DragHandler {
                    target: null
                    onActiveChanged: if (active) win.startSystemMove()
                }
                TapHandler {
                    onDoubleTapped: win.toggleMaximized()
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 8
                    anchors.topMargin: 6
                    spacing: 6

                    WindowLabel { browser: win }

                    Loader {
                        id: topStrip
                        active: !win.verticalTabs && !win.siteApp
                        visible: active
                        Layout.fillHeight: true
                        Layout.leftMargin: 4
                        Layout.preferredWidth: item ? Math.min(item.contentWidth, header.width - 290) : 0
                        sourceComponent: TabStrip {
                            browser: win
                            room: header.width - 300
                        }
                    }
                    IconButton {
                        id: plusButton
                        icon: "plus"
                        tip: KeyMap.tip("New tab", "newTab")
                        onClicked: win.newTab("")
                        // A right click: a new tab in a colour.
                        onMenuRequested: function (x, y) { win.showNewTabMenu(x, y) }
                    }
                    IconButton {
                        icon: "search"
                        iconSize: 14
                        tip: KeyMap.tip("Search tabs", "searchTabs")
                        onClicked: win.showTabSearch()
                    }
                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                    }
                    WindowButtons { browser: win }
                }
            }

            Loader {
                Layout.fillWidth: true
                active: !!win.siteApp
                visible: active && win.showChrome
                sourceComponent: SiteAppBar { browser: win }
            }

            // Toolbar
            Item {
                id: toolbar
                Layout.fillWidth: true
                Layout.preferredHeight: 46
                visible: win.showTabs

                DragHandler {
                    enabled: win.verticalTabs
                    target: null
                    onActiveChanged: if (active) win.startSystemMove()
                }
                TapHandler {
                    enabled: win.verticalTabs
                    onDoubleTapped: win.toggleMaximized()
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: win.verticalTabs ? 14 : 8
                    anchors.rightMargin: 8
                    spacing: 2

                    WindowLabel {
                        visible: win.verticalTabs
                        Layout.rightMargin: 8
                        browser: win
                    }
                    IconButton {
                        icon: "back"
                        enabled: win.view ? win.view.canGoBack : false
                        tip: KeyMap.tip("Back", "back")
                        onClicked: win.view.goBack()
                    }
                    IconButton {
                        icon: "forward"
                        enabled: win.view ? win.view.canGoForward : false
                        tip: KeyMap.tip("Forward", "forward")
                        onClicked: win.view.goForward()
                    }
                    IconButton {
                        icon: win.view && win.view.loading ? "close" : "reload"
                        iconSize: win.view && win.view.loading ? 14 : 16
                        enabled: win.currentTab ? !win.currentTab.isNewTab : false
                        tip: win.view && win.view.loading ? "Stop" : KeyMap.tip("Reload", "reload")
                        onClicked: win.view.loading ? win.view.stop() : win.view.reload()
                    }
                    AddressBar {
                        id: addressBar
                        browser: win
                        Layout.fillWidth: true
                        Layout.leftMargin: 6
                        Layout.rightMargin: 6
                    }
                    ShieldButton {
                        id: shieldButton
                        browser: win
                        url: win.currentTab ? win.currentTab.url : ""
                    }
                    Repeater {
                        id: extensionButtons
                        model: win.privateMode ? [] : win.app.extensions.filter(e => e.enabled)
                        delegate: ExtensionButton {
                            ext: modelData
                            browser: win
                        }
                    }
                    IconButton {
                        id: extensionsButton
                        visible: !win.privateMode
                        icon: "puzzle"
                        checked: win.panelPage === "extensions"
                        tip: waiting ? "Extensions: a new version waits for your answer" : "Extensions"
                        onClicked: waiting ? win.togglePanel("extensions") : win.showExtensionsMenu()
                        readonly property bool waiting: win.app.extensionQuestions.length > 0
                        Rectangle {
                            visible: parent.waiting
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 5
                            width: 8
                            height: 8
                            radius: 4
                            color: Theme.accent
                        }
                    }
                    IconButton {
                        id: downloadsButton
                        icon: "download"
                        checked: win.panelPage === "downloads"
                        iconColor: win.app.activeDownloads > 0 ? Theme.accent : Theme.text
                        tip: KeyMap.tip("Downloads", "downloads")
                        onClicked: win.togglePanel("downloads")
                        Rectangle {
                            visible: win.app.activeDownloads > 0
                            anchors.bottom: parent.bottom
                            anchors.bottomMargin: 3
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: 18
                            height: 3
                            radius: 1.5
                            color: Theme.alpha(Theme.text, 0.15)
                            Rectangle {
                                height: parent.height
                                radius: 1.5
                                width: parent.width * win.app.downloadProgress
                                color: Theme.accent
                            }
                        }
                    }
                    IconButton {
                        visible: win.hasPhone
                        icon: "phone"
                        checked: win.panelPage === "gna"
                        tip: Gna.title + ": your phone"
                        onClicked: win.togglePanel("gna")
                        Rectangle {
                            visible: Gna.unread > 0
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 5
                            width: 8
                            height: 8
                            radius: 4
                            color: Theme.accent
                        }
                    }
                    IconButton {
                        id: menuButton
                        icon: "menu"
                        checked: mainMenu.opened
                        tip: "Menu"
                        onClicked: mainMenu.opened ? mainMenu.close() : mainMenu.open()
                        MainMenu {
                            id: mainMenu
                            browser: win
                            x: menuButton.width - width
                            y: menuButton.height + 6
                        }
                    }
                    // Room to take hold of the window by, then its buttons.
                    Item {
                        visible: win.verticalTabs
                        implicitWidth: 26
                    }
                    WindowButtons {
                        visible: win.verticalTabs
                        browser: win
                    }
                }

                // Loading progress
                Rectangle {
                    anchors.bottom: parent.bottom
                    anchors.left: parent.left
                    height: 2
                    radius: 1
                    color: Theme.accent
                    visible: win.view ? win.view.loading : false
                    width: win.view ? parent.width * win.view.loadProgress / 100 : 0
                    Behavior on width { NumberAnimation { duration: Theme.animMed } }
                }
            }

            // Bookmarks bar
            Item {
                id: bookmarksBar
                readonly property var items: {
                    Store.bookmarksVersion
                    return Store.folderItems(0)
                }
                Layout.fillWidth: true
                Layout.preferredHeight: 32
                visible: win.showTabs && Prefs.values.bookmarksBar && items.length > 0

                Flickable {
                    id: barFlick
                    anchors.fill: parent
                    anchors.leftMargin: 7
                    anchors.rightMargin: 7
                    // Room for the drop line before the first one.
                    leftMargin: 3
                    rightMargin: 3
                    flickableDirection: Flickable.HorizontalFlick
                    contentWidth: barRow.width
                    clip: true
                    interactive: contentWidth > width

                    // The empty end of the bar: dropped there, last on the bar.
                    DropArea {
                        id: barEndDrop
                        property bool ok: false
                        x: barRow.width
                        width: Math.max(barFlick.width - barRow.width, 0)
                        height: barFlick.height
                        keys: ["hermod-bookmark"]
                        onEntered: ok = win.canDropInto(0)
                        onExited: ok = false
                        onDropped: {
                            ok = false
                            win.dropBookmarkInto(0, "")
                        }
                        Rectangle {
                            x: 1
                            y: 5
                            width: 2
                            height: 22
                            radius: 1
                            color: Theme.accent
                            visible: barEndDrop.ok
                        }
                    }

                    Row {
                        id: barRow
                        height: barFlick.height
                        spacing: 2
                        Repeater {
                            model: bookmarksBar.items
                            delegate: Rectangle {
                                id: barItem
                                required property var modelData
                                y: 2
                                height: 26
                                width: Math.min(bookmarkRow.implicitWidth + 18, 200)
                                radius: 7
                                color: barDrop.zone === "onto" ? Theme.alpha(Theme.accent, 0.22)
                                       : bookmarkArea.containsMouse && !win.draggedBookmark ? Theme.alpha(Theme.text, 0.08) : "transparent"
                                border.color: barDrop.zone === "onto" ? Theme.accent : "transparent"
                                opacity: Store.sameItem(win.draggedBookmark, modelData) ? 0.4 : 1
                                Row {
                                    id: bookmarkRow
                                    anchors.verticalCenter: parent.verticalCenter
                                    x: 9
                                    spacing: 6
                                    Icon {
                                        anchors.verticalCenter: parent.verticalCenter
                                        name: modelData.kind === "folder" ? "folder" : "star"
                                        filled: modelData.kind !== "folder"
                                        size: 11
                                        color: modelData.kind === "folder" ? Theme.subtext : Theme.accent
                                    }
                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: Math.min(implicitWidth, 160)
                                        elide: Text.ElideRight
                                        text: modelData.kind === "folder" ? modelData.name : (modelData.title || Backend.siteName(modelData.url))
                                        color: Theme.text
                                        font.pixelSize: Theme.px(12)
                                    }
                                }
                                BookmarkDragArea {
                                    id: bookmarkArea
                                    anchors.fill: parent
                                    browser: win
                                    item: barItem.modelData
                                    acceptedButtons: Qt.LeftButton | Qt.MiddleButton
                                    onClicked: function (mouse) {
                                        if (dragged)
                                            return
                                        if (modelData.kind === "folder") {
                                            const p = parent.mapToItem(null, 0, parent.height + 4)
                                            win.showFolderMenu(modelData.id, p.x, p.y)
                                        } else if (mouse.button === Qt.MiddleButton) {
                                            win.openInNewTab(modelData.url, true)
                                        } else {
                                            win.openUrl(modelData.url)
                                        }
                                    }
                                    onActivated: {
                                        if (modelData.kind === "folder") {
                                            const p = parent.mapToItem(null, 0, parent.height + 4)
                                            win.showFolderMenu(modelData.id, p.x, p.y)
                                        } else {
                                            win.openUrl(modelData.url)
                                        }
                                    }
                                }
                                DropArea {
                                    id: barDrop
                                    property string zone: ""
                                    anchors.fill: parent
                                    keys: ["hermod-bookmark"]
                                    onEntered: function (drag) { zone = win.bookmarkDropZone(barItem.modelData, 0, drag.x / width, true) }
                                    onPositionChanged: function (drag) { zone = win.bookmarkDropZone(barItem.modelData, 0, drag.x / width, true) }
                                    onExited: zone = ""
                                    onDropped: {
                                        const z = zone
                                        zone = ""
                                        win.dropBookmarkOn(barItem.modelData, z)
                                    }
                                }
                                // Where it goes: before or after this one.
                                Rectangle {
                                    x: barDrop.zone === "before" ? -2 : parent.width
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 2
                                    height: 22
                                    radius: 1
                                    color: Theme.accent
                                    visible: barDrop.zone === "before" || barDrop.zone === "after"
                                }
                                Tip {
                                    text: modelData.kind === "folder" ? modelData.name : modelData.url
                                    shown: bookmarkArea.containsMouse && !win.draggedBookmark
                                }
                            }
                        }
                    }
                }
            }

            ShareStrip { Layout.fillWidth: true; browser: win }

            // Pages
            Item {
                id: contentArea
                Layout.fillWidth: true
                Layout.fillHeight: true

                Loader {
                    id: sideStrip
                    active: win.verticalTabs
                    visible: active && win.showChrome
                    x: 6
                    y: 2
                    height: parent.height - 8
                    sourceComponent: TabSidebar {
                        browser: win
                        height: sideStrip.height
                    }
                }

                Rectangle {
                    id: contentCard
                    anchors.fill: parent
                    anchors.margins: win.showChrome ? 6 : 0
                    anchors.leftMargin: !win.showChrome ? 0 : sideStrip.visible ? sideStrip.width + 12 : 6
                    anchors.topMargin: win.showChrome ? 2 : 0
                    radius: win.showChrome ? 8 : 0
                    color: Theme.surface
                    clip: true

                    Item {
                        id: content
                        anchors.fill: parent
                        SplitFrame {
                            id: splitFrame
                            anchors.fill: parent
                            z: splitFrame.drop || splitFrame.shown ? 2 : 0
                            browser: win
                        }
                    }
                    FindBar {
                        id: findBar
                        browser: win
                    }
                    FilePicker {
                        id: bookmarksFile
                        mode: "save"
                        title: "Export bookmarks"
                        nameFilters: ["Bookmarks files (*.html *.htm)"]
                        defaultSuffix: "html"
                        onAccepted: win.saveBookmarks(selectedFile.toString())
                    }
                    ScreenshotOverlay {
                        id: screenshotOverlay
                        x: tab ? tab.x : 0
                        y: tab ? tab.y : 0
                        width: tab ? tab.width : parent.width
                        height: tab ? tab.height : parent.height
                        browser: win
                    }
                }

                // Clicking beside an open panel closes it.
                Rectangle {
                    anchors.fill: contentCard
                    radius: contentCard.radius
                    color: Theme.alpha(Theme.bg, 0.3)
                    opacity: win.panelPage !== "" ? 1 : 0
                    visible: opacity > 0
                    Behavior on opacity { NumberAnimation { duration: Theme.animMed } }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: win.panelPage = ""
                    }
                }
                SidePanel {
                    id: sidePanel
                    browser: win
                    anchors.top: contentCard.top
                    anchors.bottom: contentCard.bottom
                    anchors.right: contentCard.right
                    anchors.margins: 8
                    width: Math.min(400, contentCard.width - 48)
                }
            }
        }
    }

    ReadAloudBar {
        id: readBar
        browser: win
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 20
        z: 19
    }

    // ---- swiping with two fingers on a touchpad to go back and forward
    // (src/swipe.cpp). The page has the wheel events too: the arrow shows only
    // when nothing under the pointer can scroll that way and the page didn't
    // take the movement itself (a map, a slider).
    readonly property string swipeCheck: "(function (x, y, back, since) {"
        + "const used = (window.__hermodWheelPrevented || -1) >= since;"
        + "const can = function (el) {"
        + "  const s = getComputedStyle(el), room = el.scrollWidth - el.clientWidth;"
        + "  if (room <= 1) return false;"
        + "  const page = el === document.scrollingElement || el === document.documentElement || el === document.body;"
        + "  if (!page && s.overflowX !== 'auto' && s.overflowX !== 'scroll') return false;"
        + "  if (page && s.overflowX === 'hidden') return false;"
        + "  const left = s.direction === 'rtl' ? room + el.scrollLeft : el.scrollLeft;"
        + "  return back ? left > 0.5 : left < room - 0.5; };"
        + "let el = document.elementFromPoint(x, y);"
        + "for (; el; el = el.parentElement) if (can(el)) return { scroll: true, used: used, at: el.tagName };"
        + "const d = document.scrollingElement;"
        + "return { scroll: !!d && can(d), used: used, at: '' }; })"
    property var swipeTab: null
    property bool swipeAllowed: false
    property real swipeProgress: 0
    property int swipeDirection: 0
    property real swipeSince: 0
    function swipeTabAt(x, y) {
        const list = [currentTab, currentTab ? currentTab.partner : null]
        for (const t of list) {
            if (!t || !t.visible || !t.view)
                continue
            const p = t.view.mapFromItem(null, x, y)
            if (p.x >= 0 && p.y >= 0 && p.x < t.view.width && p.y < t.view.height)
                return { tab: t, x: p.x, y: p.y }
        }
        return null
    }
    function swipeEnd() {
        swipeTab = null
        swipeAllowed = false
        swipeProgress = 0
        swipePoll.stop()
    }
    SwipeWatcher {
        id: swipe
        window: win
        enabled: Prefs.values.swipeToNavigate
        onStarted: (x, y, direction) => {
            win.swipeEnd()
            const at = win.swipeTabAt(x, y)
            const view = at ? at.tab.view : null
            if (!view || at.tab.crashed || (direction > 0 ? !view.canGoBack : !view.canGoForward)) {
                if (Backend.debugConsole())
                    console.log("[swipe] nowhere to go", direction > 0 ? "back" : "forward", "at", x, y, at ? at.tab.url : "no tab there",
                                view ? view.canGoBack + "/" + view.canGoForward : "")
                swipe.cancel()
                return
            }
            win.swipeTab = at.tab
            win.swipeDirection = direction
            const since = Date.now()
            win.swipeSince = since
            const zoom = view.zoomFactor || 1
            view.runJavaScript(win.swipeCheck + "(" + at.x / zoom + "," + at.y / zoom + "," + (direction > 0) + ",performance.now() - " + (Date.now() - since + 50) + ")",
                               WebEngineScript.ApplicationWorld, function (r) {
                if (win.swipeTab !== at.tab || win.swipeSince !== since)
                    return
                if (Backend.debugConsole())
                    console.log("[swipe] page:", JSON.stringify(r))
                if (!r || r.scroll || r.used) {
                    swipe.cancel()
                    return
                }
                win.swipeAllowed = true
                swipePoll.restart()
            })
        }
        onMoved: progress => win.swipeProgress = progress
        onCancelled: win.swipeEnd()
        onFinished: go => {
            const t = win.swipeTab, allowed = win.swipeAllowed, direction = win.swipeDirection
            const elapsed = Date.now() - win.swipeSince
            win.swipeEnd()
            if (!go || !allowed || !t || !t.view)
                return
            // A last look: did the page take the movement meanwhile?
            t.view.runJavaScript("(window.__hermodWheelPrevented || -1) >= performance.now() - " + (elapsed + 50), WebEngineScript.ApplicationWorld, function (used) {
                if (used === true) {
                    if (Backend.debugConsole())
                        console.log("[swipe] the page took it at the end")
                    return
                }
                if (Backend.debugConsole())
                    console.log("[swipe] going", direction > 0 ? "back" : "forward")
                swipeFlash.direction = direction
                swipeFlash.restart()
                direction > 0 ? t.view.goBack() : t.view.goForward()
            })
        }
    }
    // While swiping: the page may take the movement after it started.
    Timer {
        id: swipePoll
        interval: 150
        repeat: true
        onTriggered: {
            const t = win.swipeTab
            if (!t || !t.view)
                return stop()
            const since = win.swipeSince
            t.view.runJavaScript("(window.__hermodWheelPrevented || -1) >= performance.now() - " + (Date.now() - since + 50), WebEngineScript.ApplicationWorld, function (used) {
                if (used === true && win.swipeSince === since && win.swipeTab === t) {
                    if (Backend.debugConsole())
                        console.log("[swipe] the page took it")
                    swipe.cancel()
                }
            })
        }
    }
    // The arrow at the side of the page: it slides in with the fingers and
    // fills in when letting go would go back (or forward).
    Item {
        id: swipeArrow
        readonly property bool shown: win.swipeAllowed && win.swipeTab !== null && win.swipeProgress > 0.05
        readonly property bool ready: win.swipeProgress >= 1
        readonly property var area: win.swipeTab && win.swipeTab.view ? win.swipeTab.view.mapToItem(win.contentItem, 0, 0) : Qt.point(0, 0)
        parent: win.contentItem
        z: 60
        width: 48
        height: 48
        visible: shown || swipeFlash.running
        y: win.swipeTab && win.swipeTab.view ? area.y + win.swipeTab.view.height / 2 - height / 2 : parent.height / 2
        x: {
            const tabView = win.swipeTab ? win.swipeTab.view : null
            const left = tabView ? area.x : 0, right = tabView ? area.x + tabView.width : parent.width
            const travel = Math.min(1, win.swipeProgress) * (width + 24)
            return win.swipeDirection > 0 ? left - width + travel : right - travel
        }
        opacity: swipeFlash.running ? swipeFlash.fade : Math.min(1, win.swipeProgress * 2)
        Rectangle {
            anchors.fill: parent
            radius: width / 2
            color: swipeArrow.ready || swipeFlash.running ? Theme.accent : Theme.surface
            border.color: Theme.alpha(Theme.border, 0.9)
            scale: swipeArrow.ready ? 1.08 : 1
            Behavior on scale { NumberAnimation { duration: 120 } }
            Behavior on color { ColorAnimation { duration: 120 } }
            Icon {
                anchors.centerIn: parent
                name: win.swipeDirection > 0 ? "back" : "forward"
                size: 22
                color: swipeArrow.ready || swipeFlash.running ? Theme.accentInk : Theme.text
            }
        }
    }
    NumberAnimation {
        id: swipeFlash
        property int direction: 0
        property real fade: 1
        target: swipeFlash
        property: "fade"
        from: 1
        to: 0
        duration: 220
    }

    // Short messages at the bottom ("Bookmarked", downloads, …)
    Rectangle {
        id: notice
        property var second: null
        property string actionText: ""
        property var action: null
        property var waiting: null
        property bool brief: false
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: readBar.visible ? readBar.height + 30 : 26
        z: 20
        width: noticeRow.implicitWidth + (notice.action ? 16 : 32)
        height: notice.action ? 46 : 38
        radius: 10
        color: Theme.raised
        border.color: Theme.border
        opacity: 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: Theme.animMed } }
        Row {
            id: noticeRow
            anchors.centerIn: parent
            spacing: 10
            Text {
                id: noticeText
                textFormat: Text.PlainText
                anchors.verticalCenter: parent.verticalCenter
                color: Theme.text
                font.pixelSize: Theme.px(13)
            }
            Btn {
                visible: notice.action !== null && notice.second !== null
                anchors.verticalCenter: parent.verticalCenter
                text: notice.second ? notice.second.text : ""
                onClicked: {
                    const act = notice.second.action
                    notice.action = null
                    notice.opacity = 0
                    act()
                }
            }
            Btn {
                visible: notice.action !== null
                anchors.verticalCenter: parent.verticalCenter
                primary: true
                text: notice.actionText
                onClicked: {
                    const act = notice.action
                    notice.action = null
                    notice.opacity = 0
                    act()
                }
            }
            IconButton {
                visible: notice.action !== null
                anchors.verticalCenter: parent.verticalCenter
                icon: "close"
                iconSize: 12
                tip: "Close"
                onClicked: {
                    notice.action = null
                    notice.opacity = 0
                }
            }
        }
        Timer {
            id: noticeTimer
            interval: 3200
            onTriggered: {
                const w = notice.waiting
                notice.waiting = null
                if (w)
                    win.showNotice(w.message, w.actionText, w.action)
                else
                    notice.opacity = 0
            }
        }
    }

    PageMenu {
        id: pageMenu
    }

    TranslateSelection {
        id: translateCard
        browser: win
    }

    TabGroupEditor {
        id: groupEditor
        browser: win
    }

    BookmarkEditor {
        id: bookmarkEditor
        browser: win
    }

    TabPreview {
        id: tabPreview
        browser: win
    }

    // A dragged bookmark's or folder's label (startBookmarkDrag); the point
    // of the drag is the pointer, just above and left of it.
    Rectangle {
        id: bookmarkGhost
        property var item: null
        visible: item !== null
        z: 1000
        width: Math.min(ghostRow.implicitWidth + 20, 240)
        height: 28
        radius: 8
        color: Theme.surface
        border.color: Theme.accent
        opacity: 0.94
        Drag.keys: ["hermod-bookmark"]
        Drag.hotSpot.x: -14
        Drag.hotSpot.y: -10
        Row {
            id: ghostRow
            anchors.verticalCenter: parent.verticalCenter
            x: 10
            spacing: 6
            Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: bookmarkGhost.item && bookmarkGhost.item.kind === "folder" ? "folder" : "star"
                filled: !(bookmarkGhost.item && bookmarkGhost.item.kind === "folder")
                size: 12
                color: bookmarkGhost.item && bookmarkGhost.item.kind === "folder" ? Theme.subtext : Theme.accent
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, 200)
                elide: Text.ElideRight
                text: !bookmarkGhost.item ? "" : bookmarkGhost.item.kind === "folder" ? bookmarkGhost.item.name
                      : (bookmarkGhost.item.title || Backend.siteName(bookmarkGhost.item.url))
                color: Theme.text
                font.pixelSize: Theme.px(12)
            }
        }
    }

    TabSearch {
        id: tabSearch
        browser: win
    }

    // ---- resizing from the edges

    component Edge: MouseArea {
        property int edges: 0
        z: 50
        enabled: win.visibility === Window.Windowed
        onPressed: win.startSystemResize(edges)
    }
    Edge { edges: Qt.LeftEdge; cursorShape: Qt.SizeHorCursor; width: 5; anchors { left: parent.left; top: parent.top; bottom: parent.bottom; topMargin: 10; bottomMargin: 10 } }
    Edge { edges: Qt.RightEdge; cursorShape: Qt.SizeHorCursor; width: 5; anchors { right: parent.right; top: parent.top; bottom: parent.bottom; topMargin: 10; bottomMargin: 10 } }
    Edge { edges: Qt.TopEdge; cursorShape: Qt.SizeVerCursor; height: 4; anchors { top: parent.top; left: parent.left; right: parent.right; leftMargin: 10; rightMargin: 10 } }
    Edge { edges: Qt.BottomEdge; cursorShape: Qt.SizeVerCursor; height: 5; anchors { bottom: parent.bottom; left: parent.left; right: parent.right; leftMargin: 10; rightMargin: 10 } }
    Edge { edges: Qt.TopEdge | Qt.LeftEdge; cursorShape: Qt.SizeFDiagCursor; width: 10; height: 10; anchors { top: parent.top; left: parent.left } }
    Edge { edges: Qt.TopEdge | Qt.RightEdge; cursorShape: Qt.SizeBDiagCursor; width: 10; height: 10; anchors { top: parent.top; right: parent.right } }
    Edge { edges: Qt.BottomEdge | Qt.LeftEdge; cursorShape: Qt.SizeBDiagCursor; width: 10; height: 10; anchors { bottom: parent.bottom; left: parent.left } }
    Edge { edges: Qt.BottomEdge | Qt.RightEdge; cursorShape: Qt.SizeFDiagCursor; width: 10; height: 10; anchors { bottom: parent.bottom; right: parent.right } }

    // ---- keyboard shortcuts

    Shortcut { sequences: KeyMap.map.newTab; onActivated: win.newTab("") }
    Shortcut { sequences: KeyMap.map.closeTab; onActivated: if (win.currentTab) win.askToClose(win.currentTab) }
    Shortcut { sequences: KeyMap.map.reopenTab; enabled: !win.siteApp; onActivated: win.reopenClosedTab() }
    Shortcut { sequences: KeyMap.map.newWindow; onActivated: win.app.newWindow([], false) }
    Shortcut { sequences: KeyMap.map.newPrivateWindow; onActivated: win.app.newWindow([], true) }
    Shortcut { sequences: KeyMap.map.nextTab; onActivated: win.cycleTab(1) }
    Shortcut { sequences: KeyMap.map.previousTab; onActivated: win.cycleTab(-1) }
    Shortcut { sequences: KeyMap.map.tab1; onActivated: win.selectTab(0) }
    Shortcut { sequences: KeyMap.map.tab2; onActivated: win.selectTab(1) }
    Shortcut { sequences: KeyMap.map.tab3; onActivated: win.selectTab(2) }
    Shortcut { sequences: KeyMap.map.tab4; onActivated: win.selectTab(3) }
    Shortcut { sequences: KeyMap.map.tab5; onActivated: win.selectTab(4) }
    Shortcut { sequences: KeyMap.map.tab6; onActivated: win.selectTab(5) }
    Shortcut { sequences: KeyMap.map.tab7; onActivated: win.selectTab(6) }
    Shortcut { sequences: KeyMap.map.tab8; onActivated: win.selectTab(7) }
    Shortcut { sequences: KeyMap.map.lastTab; onActivated: win.selectTab(win.shownTabs.length - 1) }
    Shortcut { sequences: KeyMap.map.addressBar; enabled: !win.siteApp; onActivated: addressBar.focusAndSelect() }
    // F6: from the address bar to the page, from anywhere else to the address bar.
    Shortcut {
        sequences: KeyMap.map.switchFocus
        enabled: !win.siteApp
        onActivated: {
            if (addressBar.editing && win.currentTab && !win.currentTab.isNewTab)
                win.view.forceActiveFocus(Qt.TabFocusReason)
            else
                addressBar.focusAndSelect()
        }
    }
    Shortcut { sequences: KeyMap.map.back; onActivated: if (win.view) win.view.goBack() }
    Shortcut { sequences: KeyMap.map.forward; onActivated: if (win.view) win.view.goForward() }
    Shortcut { sequences: KeyMap.map.reload; onActivated: if (win.view) win.view.reload() }
    Shortcut { sequences: KeyMap.map.hardReload; onActivated: if (win.view) win.view.triggerWebAction(WebEngineView.ReloadAndBypassCache) }
    Shortcut { sequences: KeyMap.map.bookmark; enabled: !win.siteApp; onActivated: win.bookmarkPage() }
    Shortcut { sequences: KeyMap.map.reader; onActivated: win.toggleReader() }
    Shortcut { sequences: KeyMap.map.pip; onActivated: win.togglePip() }
    Shortcut { sequences: KeyMap.map.readAloud; enabled: Prefs.values.readAloud; onActivated: win.readAloud() }
    Shortcut { sequences: KeyMap.map.screenshot; onActivated: win.takeScreenshot() }
    Shortcut { sequences: KeyMap.map.splitView; enabled: !win.siteApp; onActivated: win.toggleSplit() }
    Shortcut { sequences: KeyMap.map.history; onActivated: win.togglePanel("history") }
    Shortcut { sequences: KeyMap.map.bookmarks; onActivated: win.togglePanel("bookmarks") }
    Shortcut { sequences: KeyMap.map.downloads; onActivated: win.togglePanel("downloads") }
    Shortcut { sequences: KeyMap.map.clearData; onActivated: win.togglePanel("cleardata") }
    Shortcut { sequences: KeyMap.map.settings; onActivated: win.togglePanel("settings") }
    Shortcut { sequences: KeyMap.map.extensions; onActivated: win.togglePanel("extensions") }
    Shortcut { sequences: KeyMap.map.usage; onActivated: win.togglePanel("usage") }
    Shortcut { sequences: KeyMap.map.bookmarksBar; enabled: !win.siteApp; onActivated: Prefs.values.bookmarksBar = !Prefs.values.bookmarksBar }
    Shortcut { sequences: KeyMap.map.find; onActivated: win.openFind() }
    Shortcut { sequences: KeyMap.map.findNext; onActivated: findBar.visible ? findBar.search(false) : win.openFind() }
    Shortcut { sequences: KeyMap.map.findPrevious; onActivated: if (findBar.visible) findBar.search(true) }
    Shortcut { sequences: KeyMap.map.zoomIn; onActivated: win.zoom(1) }
    Shortcut { sequences: KeyMap.map.zoomOut; onActivated: win.zoom(-1) }
    Shortcut { sequences: KeyMap.map.zoomReset; onActivated: win.zoom(0) }
    Shortcut { sequences: KeyMap.map.fullScreen; onActivated: win.toggleFullScreen() }
    Shortcut { sequences: KeyMap.map.print; onActivated: win.printPage() }
    Shortcut { sequences: KeyMap.map.moveTabLeft; onActivated: win.moveCurrentTab(-1) }
    Shortcut { sequences: KeyMap.map.moveTabRight; onActivated: win.moveCurrentTab(1) }
    Shortcut { sequences: KeyMap.map.searchTabs; enabled: !win.siteApp; onActivated: win.showTabSearch() }
    Shortcut { sequences: KeyMap.map.viewSource; onActivated: if (win.currentTab && !win.currentTab.isNewTab) win.openInNewTab("view-source:" + win.currentTab.url, false) }
    Shortcut { sequences: KeyMap.map.quit; onActivated: win.app.quit() }
    Shortcut { sequences: KeyMap.map.devTools; onActivated: win.toggleDevTools() }
    // Without keys at first: given some in Settings, they work.
    Shortcut { sequences: KeyMap.map.duplicateTab; enabled: !win.siteApp; onActivated: win.duplicateTab(win.currentTab) }
    Shortcut { sequences: KeyMap.map.pinTab; enabled: !win.siteApp; onActivated: win.togglePin() }
    Shortcut { sequences: KeyMap.map.muteTab; onActivated: if (win.currentTab) win.currentTab.muted = !win.currentTab.muted }
    Shortcut { sequences: KeyMap.map.bookmarkAllTabs; enabled: !win.siteApp; onActivated: win.bookmarkAllTabs() }
    // Esc leaves a page's full screen (a video, say); otherwise it belongs to the page.
    Shortcut { sequence: "Escape"; enabled: win.pageFullScreen; onActivated: win.leavePageFullScreen() }

    // HERMOD_SCREENSHOT: save this window as a picture and quit.
    Timer {
        id: extensionPopupTimer
        interval: screenshotTimer.interval / 2
        onTriggered: {
            if (Backend.screenshotPanel === "shield")
                shieldButton.openPopup()
            else if (Backend.screenshotPanel === "extmenu")
                win.showExtensionsMenu()
            else if (extensionButtons.count > 0)
                extensionButtons.itemAt(0).openPopup()
        }
    }
    Timer {
        interval: Math.max(0, screenshotTimer.interval - 3000)
        running: screenshotTimer.running && Backend.screenshotTab() >= 0
        onTriggered: win.selectTab(Backend.screenshotTab())
    }
    // HERMOD_TEST_STEPS: actions at set times, in the first window only.
    property var testSteps: []
    property real testStart: 0
    function runTestStep(step) {
        if (Backend.debugConsole())
            console.log("[test] step", step.action, step.argument)
        const n = Number(step.argument)
        // openPrivate:<url> and closePrivate act on private windows;
        // private.<action> runs an action in the newest private window.
        let target = win, action = step.action
        if (action.startsWith("private.")) {
            target = app.windows.filter(w => w.privateMode).pop()
            action = action.substring(8)
            if (!target)
                return
        }
        // pip.<action> acts on picture-in-picture's window; pipShot:<file>
        // saves what it shows.
        if (action.startsWith("pip.")) {
            target = app.pipWindow
            action = action.substring(4)
            if (!target)
                return
        }
        if (action === "shot") {
            target.contentItem.grabToImage(result => result.saveToFile(step.argument))
        } else if (action === "welcome") {
            if (step.argument === "again")
                app.showWelcome(target)
            if (step.argument === "prefs")
                console.log("[test] prefs", JSON.stringify({ search: Prefs.values.searchEngine, side: Prefs.values.verticalTabs, bar: Prefs.values.bookmarksBar,
                                                             dark: Prefs.values.darkWebsites, readAloud: Prefs.values.readAloud, panel: target.panelPage }))
            const chain = []
            for (let p = target.activeFocusItem; p && chain.length < 6; p = p.parent)
                chain.push(String(p).split("(")[0] + (p.objectName ? "#" + p.objectName : "") + (p.visible ? "" : "[hidden]"))
            console.log("[test] welcome", Store.welcomeStep(), "shown:", !!app.welcomeTab,
                        "focus:", target.activeFocusItem ? (target.activeFocusItem.Accessible.name || target.activeFocusItem.text || "") : "none", chain.join(" < "))
        } else if (action === "pipShot") {
            if (app.pipWindow)
                app.pipWindow.contentItem.grabToImage(result => result.saveToFile(step.argument))
        } else if (action === "openPrivate") {
            app.newWindow([step.argument], true)
        } else if (action === "openWindow") {
            app.newWindow(step.argument ? [step.argument] : [], false)
        } else if (action === "closeNormal") {
            app.windows.filter(w => !w.privateMode).forEach(w => w.close())
        } else if (action === "saveBookmarks") {
            target.saveBookmarks(step.argument)
        } else if (action === "closeOthers") {
            app.windows.filter(w => w !== win).forEach(w => w.close())
        } else if (action === "type") {
            Backend.typeForTest(target, step.argument.replace(/\\n/g, "\n"))
        } else if (action === "key") {
            Backend.keyForTest(target, step.argument)
        } else if (action === "colourTab") {
            // colourTab:<colour id>,<address>: a tab of that colour.
            const p = step.argument.split(",")
            target.newTab(p.slice(1).join(","), false, false, false, p[0])
        } else if (action === "colourSite") {
            // colourSite:<site>,<colour id or nothing>
            const p = step.argument.split(",")
            app.setContainerForHost(p[0], p[1] || "")
        } else if (action === "deleteColour") {
            app.deleteContainer(step.argument)
        } else if (action === "newColour") {
            console.log("[test] new colour:", app.addContainer(step.argument, "green"))
        } else if (action === "closeCurrent") {
            if (target.currentTab)
                target.askToClose(target.currentTab)
        } else if (action === "tabMenu") {
            const t = target.tabs[n]
            if (t)
                target.showTabMenu(t, 200, 40)
        } else if (action === "newGroup" || action === "toggleGroup" || action === "closeGroup" || action === "ungroup") {
            // newGroup:<tab> (0 is the first), the others by the group's id.
            target[action](action === "newGroup" ? target.tabs[n] : n)
        } else if (action === "addToGroup") {
            const p = step.argument.split(",").map(Number)   // tab, group
            target.addToGroup(target.tabs[p[0]], p[1])
        } else if (action === "nameGroup") {
            const p = step.argument.split(",")
            target.changeGroup(Number(p[0]), { name: p[1] })
        } else if (action === "gnaAllow") {
            Gna.look()
            console.log("[gna] allowed", Gna.allowNetwork(Gna.here.id || ""))
        } else if (action === "gnaPair") {
            Gna.startPairing()
            console.log("[gna] code", Gna.pairing.url)
        } else if (action === "gnaText") {
            Gna.sendText(step.argument)
        } else if (action === "gnaFile") {
            console.log("[gna] file", Gna.sendFile(step.argument) || "sent")
        } else if (action === "moveToNewWindow") {
            app.moveTabToNewWindow(target.currentTab, target)
        } else if (action === "openSiteApp") {
            app.openSiteApp(SiteApps.list[n] ? SiteApps.list[n].id : "")
        } else if (action === "appMenu") {
            target.showSiteAppMenu(target.width - 380, 44)
        } else if (action === "resize") {
            const p = step.argument.split(",").map(Number)
            target.width = p[0]
            target.height = p[1]
        } else if (action === "translate") {
            const p = step.argument.split(",")   // translate:de,en
            target.currentTab.translation.start(p[0], p[1])
        } else if (action === "showOriginal") {
            target.currentTab.translation.showOriginal()
        } else if (action === "read") {
            // read:screen, read:point,<x>,<y>, read:selection,<text> or a control: read:next
            const p = step.argument.split(","), r = app.reader
            if (p[0] === "screen" || p[0] === "point" || p[0] === "selection")
                r.start(target.currentTab, p[0], Number(p[1]), Number(p[2]), p.slice(1).join(","))
            else if (p[0] === "voices")
                readBar.choosing = !readBar.choosing
            else if (p[0] === "speed")
                r.setSpeed(Number(p[1]))
            else if (p[0] === "language")
                r.setLanguage(p[1])
            else if (p[0] === "listen")
                r.listen(p[1])
            else if (p[0] === "get")
                Speech.fetch(p[1])
            else if (p[0] === "choose")
                r.choose(p[1])
            else if (p[0] === "state")
                console.log("[test] reading:", JSON.stringify({ active: r.active, paused: r.paused, speaking: r.speaking, index: r.index, count: r.count, language: r.language,
                                                                voice: r.voice, problem: r.problem, needsVoice: r.needsVoice, listening: r.listening, engine: r.engine.loaded, bar: readBar.visible }))
            else
                r[p[0]]()
        } else if (action === "sync") {
            // sync:start,<folder> or sync:join,<folder>,<code>, or webdav,<address>,<user>,<password>[,<code>];
            // sync:state, or a function with one value: sync:stop,true
            const p = step.argument.split(",")
            const yes = v => v === "true" ? true : v === "false" ? false : v
            if (p[0] === "start" || p[0] === "join")
                Sync.start({ kind: "folder", address: p[1] }, p[2] || "")
            else if (p[0] === "webdav")
                Sync.start({ kind: "webdav", address: p[1], user: p[2], password: p[3] }, p[4] || "")
            else if (p[0] === "state")
                console.log("[test] sync:", JSON.stringify(Sync.info))
            else if (p[0] === "folder") {
                // sync:folder,<folder>: as if picked in the desktop's dialog.
                const find = item => item.folder !== undefined && item.codeShown !== undefined ? item
                                   : Array.from(item.children).reduce((found, c) => found || find(c), null)
                find(sidePanel).folder = p[1]
            } else
                Sync[p[0]](...p.slice(1).map(yes))
        } else if (action === "passwords") {
            // What's saved and what's suggested, without the passwords.
            console.log("[test] logins:", JSON.stringify(Passwords.all().map(l => l.site + "/" + l.username)),
                        "suggested:", JSON.stringify(Passwords.suggestions().map(l => l.site + "/" + l.username + (l.replaces ? " (replaces)" : ""))))
        } else if (action === "passwordCheck") {
            // passwordCheck:start,true; passwordCheck:state; passwordCheck:page shows it in the panel
            const p = step.argument.split(",")
            const find = item => item.findings !== undefined && item.openPage !== undefined ? item
                               : Array.from(item.children).reduce((found, c) => found || find(c), null)
            if (p[0] === "page")
                find(sidePanel).openPage("check")
            else if (p[0] === "state")
                console.log("[test] check:", JSON.stringify({ busy: PasswordCheck.busy, done: PasswordCheck.done, total: PasswordCheck.total, problem: PasswordCheck.problem, findings: PasswordCheck.findings }))
            else
                PasswordCheck[p[0]](p[1] === "true")
        } else if (action === "replaced") {
            // replaced, or replaced:bringBack (the newest one)
            if (step.argument !== "")
                Passwords[step.argument](Passwords.replaced()[0].id)
            console.log("[test] replaced:", JSON.stringify(Passwords.replaced().map(r => r.site + "/" + r.username + (r.gone ? " gone" : ""))))
        } else if (action === "saveLogin") {
            const p = step.argument.split(",")
            console.log("[test] saved:", Passwords.save(p[0], p[1], p[2]) > 0, Passwords.problem)
        } else if (action === "hasLogin") {
            // hasLogin:<site>,<username>,<password>: says only whether it's so
            const p = step.argument.split(",")
            const login = Passwords.all().find(l => l.site === p[0] && l.username === p[1])
            console.log("[test]", step.argument, login !== undefined && Passwords.password(login.id) === p[2])
        } else if (action === "offline") {
            // offline:<address>: what's kept of it.
            console.log("[test] offline", step.argument, JSON.stringify(Offline.status(step.argument)), "used:", Offline.used)
        } else if (action === "readerImages") {
            // The pictures reader view shows, and whether they loaded.
            const r = target.currentTab.readerView
            if (!r)
                console.log("[test] reader: none")
            else
                r.runJavaScript("Array.from(document.images).map(i => i.getAttribute('src') + ' ' + i.naturalWidth + 'x' + i.naturalHeight).join(', ') + ' | ' + document.title",
                                WebEngineScript.ApplicationWorld, x => console.log("[test] reader:", x))
        } else if (action === "openKept") {
            // openKept:<address>: "Read the kept copy" in the reading list.
            target.openKept(step.argument)
        } else if (action === "addToReadingList") {
            // addToReadingList:<address>, or the open page without one
            target.addToReadingList(step.argument || target.currentTab.url, step.argument ? "" : target.currentTab.title, target.currentTab)
        } else if (action === "fillLogin") {
            // The first login saved for the page, filled in as when it's picked.
            const first = Passwords.loginsFor(target.currentTab.url)[0]
            if (first)
                target.currentTab.fillLogin(first.id)
            else
                console.log("[test] no login for", target.currentTab.url)
        } else if (action === "removeLogin") {
            Passwords.all().filter(l => l.site === step.argument).forEach(l => Passwords.remove(l.id))
        } else if (action === "extensions") {
            // extensions:state, extensions:check, extensions:update or extensions:keep (the first that's waiting)
            const first = ExtensionUpdates.ready[0]
            if (step.argument === "check")
                app.checkExtensions()
            else if (step.argument === "update")
                app.updateExtension(first.storeId)
            else if (step.argument === "keep")
                app.keepExtensionVersion(first.storeId, first.version)
            else if (step.argument === "popup")
                extensionButtons.itemAt(0).openPopup()
            else if (step.argument === "options")
                win.newTab(app.extensions[0].optionsUrl)
            console.log("[test] extensions:", JSON.stringify({ all: app.extensions.map(e => e.name + " " + e.version + (e.enabled ? " on" : " off") + (e.loaded ? "" : " not loaded") + (e.error ? " " + e.error : "")),
                                                                ready: ExtensionUpdates.ready, problem: ExtensionUpdates.problem, went: app.extensionUpdateProblem,
                                                                updating: !!app.extensionUpdating, popups: app.extensionPopups, kept: Prefs.values.extensionVersionsKept,
                                                                pages: app.extensions.length > 0 ? app.extensionTabs(app.extensions[0].id).map(t => t.title) : [] }))
        } else if (action === "shares") {
            console.log("[test] shares:", JSON.stringify(app.shares.map(s => ({ id: s.id, tab: !!s.tab, site: s.site, kind: s.kind, hidden: s.hidden, followed: s.followed }))))
        } else if (action === "store") {
            // store:removeBookmark,<address> and Store's other functions
            const p = step.argument.split(",")
            Store[p[0]](...p.slice(1))
        } else if (action === "addBookmark") {
            const p = step.argument.split(",")
            Store.addBookmark(p[0], p[1], Number(p[2]) || 0)
        } else if (action === "translateText") {
            translateCard.show(step.argument, "", 300, 300)
        } else if (action === "scrollPanel") {
            // scrollPanel:<pixels>: the side panel's page, from its top.
            const find = item => {
                for (const c of item.children) {
                    if (c.visible && c.contentY !== undefined && c.flickableDirection !== undefined && c.contentHeight > c.height)
                        return c
                    const inside = c.visible ? find(c) : null
                    if (inside)
                        return inside
                }
                return null
            }
            const page = find(sidePanel)
            if (page)
                page.contentY = Number(step.argument)
        } else if (action === "pref") {
            // pref:<name>=<value>
            const at = step.argument.indexOf("="), name = step.argument.slice(0, at), value = step.argument.slice(at + 1)
            Prefs.values[name] = value === "true" ? true : value === "false" ? false : value
        } else if (action === "evalPage") {
            // In the page's own world; the answer goes to the console.
            target.currentTab.view.runJavaScript(step.argument, r => console.log("[test] page says", JSON.stringify(r)))
        } else if (action === "tabState") {
            // Where every tab is in its window, and which is in use.
            for (const w of app.windows)
                console.log("[test] tabs of", w.width + "x" + w.height + (w.privateMode ? " private" : "") + ":", w.tabs.map(t => {
                    const name = x => x.url.split("/").pop() || "new"
                    const at = t.mapToItem(null, 0, 0)
                    return (t === w.currentTab ? "*" : "") + name(t) + (t.visible ? " " + at.x + "," + at.y + " " + t.width + "x" + t.height : " hidden")
                        + (t.partner ? (t.onRight ? " right" : " left") + " of " + name(t.partner) + " " + t.share.toFixed(2) : "")
                        + (t.group ? " {" + t.group + "}" : "") + (t.container ? " [" + t.container + "]" : "") + (t.view.activeFocus ? " keys" : "")
                }).join(" | "))
        } else if (action === "pressInPage") {
            // pressInPage:<CSS selector>: a real click on that part of the page.
            const v = target.currentTab.view
            v.runJavaScript("(function () { const r = document.querySelector(" + JSON.stringify(step.argument) + ").getBoundingClientRect();"
                            + " return [r.x + r.width / 2, r.y + r.height / 2]; })()", function (at) {
                const p = v.mapToItem(null, at[0] * v.zoomFactor, at[1] * v.zoomFactor)
                Backend.dragForTest(target, p.x, p.y, p.x, p.y)
            })
        } else if (action === "press") {
            // press:<label>: a click on the button that says so.
            const find = function (item) {
                for (let i = item.children.length - 1; i >= 0; i--) {
                    const c = item.children[i]
                    if (!c.visible)
                        continue
                    if ((c.text === step.argument || c.tip === step.argument || c.name === step.argument) && (typeof c.clicked === "function" || typeof c.triggered === "function") && c.width > 0)
                        return c
                    const inside = find(c)
                    if (inside)
                        return inside
                }
                return null
            }
            // Menus and popups are in the window's overlay.
            const overlay = target.contentItem.Overlay.overlay
            const button = (overlay ? find(overlay) : null) || find(target.contentItem)
            console.log("[test] press", step.argument, button ? (button.enabled ? "" : "(disabled)") : "(not found)")
            if (button) {
                // In a list scrolled away from it: scroll it into sight first.
                for (let p = button.parent; p; p = p.parent) {
                    if (p.contentY !== undefined && p.contentHeight !== undefined && p.height > 0) {
                        const y = button.mapToItem(p.contentItem, 0, 0).y
                        if (y < p.contentY || y + button.height > p.contentY + p.height)
                            p.contentY = Math.max(0, Math.min(p.contentHeight - p.height, y - p.height / 2))
                        break
                    }
                }
                const at = button.mapToItem(null, button.width / 2, button.height / 2)
                Backend.dragForTest(target, at.x, at.y, at.x, at.y)
            }
        } else if (action === "swipe") {
            // swipe:dx,dy,steps,ms[,back[,stay]]: made-up touchpad movement over the
            // middle of the page; back: taken back that far at the end; stay: no lifting.
            const a = step.argument.split(",").map(Number)
            const v = target.currentTab ? target.currentTab.view : null
            const mid = v ? v.mapToItem(null, v.width / 2, v.height / 2) : Qt.point(target.width / 2, target.height / 2)
            swipe.swipeForTest(mid.x, mid.y, a[0], a[1], a[2], a[3], a[4] || 0, a[5] !== 1)
            console.log("[test] swipe", step.argument)
        } else if (action === "recordKeys") {
            // recordKeys:<action id>: Settings' keyboard shortcuts wait for new keys for it.
            // recordKeys:stop: it stops waiting.
            if (sidePanel.pageItem && sidePanel.pageItem.record)
                step.argument === "stop" ? sidePanel.pageItem.stop() : sidePanel.pageItem.record(step.argument)
            console.log("[test] keys", Prefs.values.keyboardShortcuts)
        } else if (action === "securityKey") {
            // securityKey:<file>,<state>: a made-up request (tests/security-key.qml).
            const p = step.argument.split(",")
            const made = Qt.createComponent("file://" + p[0])
            target.currentTab.securityKeyDialog.open(made.createObject(target, { start: p[1] }))
        } else if (action === "menu") {
            mainMenu.open()
        } else if (action === "closePrivate") {
            app.windows.filter(w => w.privateMode).forEach(w => w.close())
        } else if (action === "hover") {
            const p = step.argument.split(",").map(Number)
            Backend.hoverForTest(target, p[0], p[1])
        } else if (action === "mousedown" || action === "mousemove" || action === "mouseup" || action === "mousewheel" || action === "mouseright") {
            const p = step.argument.split(",").map(Number)
            Backend.mouseForTest(target, action.substring(5), p[0], p[1])
        } else if (action === "click" || action === "drag") {
            const p = step.argument.split(",").map(Number)
            Backend.dragForTest(target, p[0], p[1], p.length > 2 ? p[2] : p[0], p.length > 2 ? p[3] : p[1])
        } else if (["zoom", "printPage", "moveCurrentTab", "selectTab", "togglePanel", "navigate", "togglePin", "showTabSearch",
                    "toggleSiteDark", "clearSiteData", "bookmarkPage", "toggleReader", "takeScreenshot", "togglePip", "translatePage", "readAloud",
                    "openInNewTab", "toggleSplit", "swapSides", "openBeside", "reopenClosedTab", "cycleTab", "toggleFullScreen", "openFind", "moveGroupToNewWindow",
                    "hidePart"].indexOf(action) >= 0) {
            target[action](step.argument === "" || isNaN(n) ? (step.argument || undefined) : n)
        } else {
            console.warn("HERMOD_TEST_STEPS: unknown action", step.action)
        }
    }
    Timer {
        interval: 100
        repeat: true
        running: win.testSteps.length > 0
        onTriggered: {
            const elapsed = Date.now() - win.testStart
            while (win.testSteps.length > 0 && win.testSteps[0].at <= elapsed) {
                const step = win.testSteps[0]
                win.testSteps = win.testSteps.slice(1)
                win.runTestStep(step)
            }
        }
    }

    Timer {
        id: screenshotTimer
        interval: Backend.screenshotDelay()
        onTriggered: win.contentItem.grabToImage(function (result) {
            result.saveToFile(Backend.screenshotPath)
            app.quitNow()
        })
    }
    Component.onCompleted: {
        if (app.windows.length === 0) {
            testStart = Date.now()
            testSteps = Backend.testSteps().sort((a, b) => a.at - b.at)
        }
        if (Backend.screenshotPath !== "" && app.windows.length <= 1) {
            if (Backend.screenshotPanel === "menu")
                Qt.callLater(() => mainMenu.open())
            else if (Backend.screenshotPanel === "devtools")
                Qt.callLater(() => win.openDevTools(win.currentTab, false))
            else if (["extpopup", "shield", "extmenu"].indexOf(Backend.screenshotPanel) >= 0)
                extensionPopupTimer.start()
            else if (Backend.screenshotPanel !== "")
                panelPage = Backend.screenshotPanel
            screenshotTimer.start()
        }
    }
}
