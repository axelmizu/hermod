// Hermod's root: the browser profiles, the windows, and the downloads
// shared by all windows.
import QtQuick
import QtWebEngine
import Hermod

QtObject {
    id: app

    property var startupUrls: []
    property string startupMode: "tab"

    property var windows: []
    property var lastActiveWindow: null
    property var lastNormalWindow: null

    property ListModel downloads: ListModel {}
    property var downloadObjects: ({})
    property int nextDownloadId: 1
    property int activeDownloads: 0
    property real downloadProgress: 0

    // Cookies, cache, site data and what sites were allowed or blocked, on
    // disk in ~/.local/share/valkyrieos/hermod/QtWebEngine/hermod.
    property WebEngineProfilePrototype persistentPrototype: WebEngineProfilePrototype {
        storageName: "hermod"
        httpCacheType: WebEngineProfile.DiskHttpCache
        persistentCookiesPolicy: WebEngineProfile.AllowPersistentCookies
        persistentPermissionsPolicy: WebEngineProfile.PersistentPermissionsPolicy.StoreOnDisk
    }
    property var persistentProfile: null

    // ---- private windows: one session for all of them, kept in memory only
    // (an off-the-record profile, made by a prototype of its own, as Qt
    // wants since 6.9). When the last private window closes the
    // session ends: its cookies, site storage, cache, permissions and zoom
    // go with its profile, and the next private window starts a new one.
    property var privateProfile: null
    property var privatePrototype: null
    property int privateSession: 0
    property Component privatePrototypeComponent: Component {
        WebEngineProfilePrototype {
            persistentPermissionsPolicy: WebEngineProfile.PersistentPermissionsPolicy.StoreInMemory
        }
    }
    // Ended sessions whose profile is still to be thrown away: [{ session, prototype }].
    // A download still running (or paused) keeps its profile until it ends.
    property var endedPrivateSessions: []
    function startPrivateSession() {
        if (!privateProfile) {
            privateSession++
            const prototype = privatePrototypeComponent.createObject(app)
            privateProfile = setUpProfile(prototype.instance())
            privatePrototype = prototype
            AdBlock.attach(privateProfile)
        }
        return privateProfile
    }
    function endPrivateSession() {
        if (!privateProfile)
            return
        endedPrivateSessions = endedPrivateSessions.concat([{ session: privateSession, prototype: privatePrototype }])
        privateProfile = null
        privatePrototype = null
        privateHttpAllowed = ({})
        privateListedAllowed = ({})
        privateAutoplay = ({})
        Store.forgetPrivateSiteChoices()
        Notifier.closePrivate()
        if (Backend.debugConsole())
            console.log("[private] session", privateSession, "ended")
        disposeTimer.restart()
    }
    // After the windows and their developer tools are gone (they go on the
    // next turn of the event loop).
    property Timer disposeTimer: Timer {
        interval: 1000
        onTriggered: app.disposeEndedPrivateSessions()
    }
    function disposeEndedPrivateSessions() {
        const running = s => {
            for (let i = 0; i < downloads.count; i++) {
                const e = downloads.get(i)
                if (e.session === s.session && (e.status === "progress" || e.status === "paused"))
                    return true
            }
            return false
        }
        endedPrivateSessions = endedPrivateSessions.filter(s => {
            if (running(s))
                return true
            // Its downloads leave the list (the files stay in Downloads).
            for (let i = downloads.count - 1; i >= 0; i--) {
                if (downloads.get(i).session === s.session) {
                    delete downloadObjects[downloads.get(i).did]
                    downloads.remove(i)
                }
            }
            s.prototype.destroy() // and with it its profile
            if (Backend.debugConsole())
                console.log("[private] session", s.session, "thrown away")
            return false
        })
        refreshDownloadStats()
    }

    // Translates for every tab, on this computer.
    readonly property TranslateEngine translator: TranslateEngine {}
    // Reads a page aloud, one at a time.
    readonly property ReadAloud reader: ReadAloud {}

    // ---- cookies of other sites inside a page (Prefs.blockThirdPartyCookies),
    // refused by SiteData except on the sites listed; and Global Privacy
    // Control (Prefs.gpc; the header is AdBlock's, the script each Tab's).
    function thirdPartySites() {
        return Prefs.values.thirdPartyCookieSites.split(",").filter(s => s !== "")
    }
    function thirdPartyAllowed(host) {
        return thirdPartySites().indexOf(SiteData.siteOf(host)) >= 0
    }
    function setThirdPartyAllowed(host, allowed) {
        const site = SiteData.siteOf(host)
        const sites = thirdPartySites().filter(s => s !== site)
        if (allowed)
            sites.push(site)
        Prefs.values.thirdPartyCookieSites = sites.join(",")
    }
    // Links to these sites keep their tracking parameters (Prefs.cleanLinks).
    function keepLinksSites() {
        return Prefs.values.keepLinksSites.split(",").filter(s => s !== "")
    }
    function keepsLinks(host) {
        return keepLinksSites().indexOf(SiteData.siteOf(host)) >= 0
    }
    function setKeepLinks(host, keep) {
        const site = SiteData.siteOf(host)
        const sites = keepLinksSites().filter(s => s !== site)
        if (keep)
            sites.push(site)
        Prefs.values.keepLinksSites = sites.sort().join(",")
    }
    // ---- reader view's article (data/readability, in a world of our own,
    // apart from the page's scripts) and its colours.
    readonly property string readerCall: ";(function () {"
        + "const article = new Readability(document.cloneNode(true)).parse();"
        + "if (!article || !article.content) return null;"
        + "const text = (article.textContent || '').trim();"
        + "return { title: article.title || document.title, byline: article.byline || '', siteName: article.siteName || '',"
        + "  content: article.content, words: text ? text.split(/\\s+/).length : 0,"
        + "  lang: article.lang || document.documentElement.lang || '', dir: article.dir || '' }; })()"
    function readerLook() {
        return { bg: "" + Theme.bg, surface: "" + Theme.surface, text: "" + Theme.text, subtext: "" + Theme.subtext,
                 accent: "" + Theme.accent, border: "" + Theme.border, light: Theme.isLight, font: Prefs.values.readerFont }
    }

    // ---- reading offline: the reading list's pages kept on the computer
    // (Offline), their article as reader view finds it and its pictures. An
    // open page's article comes from its tab, a link's from a hidden page
    // with the same profile. Each picture is opened on its own in a hidden
    // page and read from there (where it's of that page's own site), so it
    // comes through the engine as pages do: the profile's cookies, ad
    // blocking, encrypted DNS and the cache. Nothing is kept from private
    // windows. A tab that can't reach a page shows its copy (Tab.openKept).
    readonly property real offlineLimit: Prefs.values.offlineSpace * 1024 * 1024
    // Chromium's errors for no connection, the name not found, the server
    // not answering.
    readonly property var offlineErrors: [-7, -15, -21, -100, -101, -102, -103, -104, -105, -106, -109, -118, -130, -137]
    property var keepQueue: []      // [{ url, tab, profile }]
    property var keeping: null      // { url, profile, view, step, article, pictures, i }
    function keepForOffline(url, tab, profile) {
        if (!Prefs.values.offlineReading || !profile || profile.offTheRecord || !/^https?:\/\//i.test(url))
            return
        if ((keeping && keeping.url === url) || keepQueue.some(k => k.url === url))
            return
        keepQueue = keepQueue.concat([{ url: url, tab: tab && tab.url === url ? tab : null, profile: profile }])
        Qt.callLater(keepNext)
    }
    function isKeeping(url) { return (!!keeping && keeping.url === url) || keepQueue.some(k => k.url === url) }
    readonly property string pictureScript: "(function () { window.__hermodPicture = null;"
        + " fetch(location.href, { cache: 'force-cache' }).then(r => r.ok ? r.blob() : null).then(b => {"
        + "  if (!b || !/^image\\//.test(b.type) || b.size > 12000000) { window.__hermodPicture = { skip: true }; return; }"
        + "  const f = new FileReader();"
        + "  f.onload = () => { window.__hermodPicture = { data: f.result }; };"
        + "  f.onerror = () => { window.__hermodPicture = { skip: true }; };"
        + "  f.readAsDataURL(b);"
        + " }).catch(() => { window.__hermodPicture = { skip: true }; }); })()"
    property Component keeperComponent: Component {
        WebEngineView {
            readonly property bool keeper: true
            signal loaded(bool ok)
            visible: false
            width: 1280
            height: 900
            audioMuted: true
            settings.javascriptCanOpenWindows: false
            settings.playbackRequiresUserGesture: true
            onLoadingChanged: function (info) {
                if (info.status === WebEngineView.LoadSucceededStatus)
                    loaded(true)
                else if (info.status === WebEngineView.LoadFailedStatus)
                    loaded(false)
            }
            // Nothing a page asks for while it's kept.
            onNavigationRequested: function (request) {
                if (request.isMainFrame && app.listedAs(request.url.toString(), false) !== "")
                    request.reject()
            }
            onNewWindowRequested: function (request) {}
            onPermissionRequested: function (permission) { permission.deny() }
            onJavaScriptDialogRequested: function (request) {
                request.accepted = true
                request.dialogReject()
            }
            onFileDialogRequested: function (request) {
                request.accepted = true
                request.dialogReject()
            }
            onFullScreenRequested: function (request) { request.reject() }
            onCertificateError: function (error) { error.rejectCertificate() }
            onRegisterProtocolHandlerRequested: function (request) { request.reject() }
        }
    }
    function keepNext() {
        if (keeping || keepQueue.length === 0)
            return
        const job = keepQueue[0]
        keepQueue = keepQueue.slice(1)
        if (!Offline.begin(job.url, offlineLimit)) {
            if (Backend.debugConsole())
                console.log("[offline] not kept:", job.url, Offline.status(job.url).state)
            Qt.callLater(keepNext)
            return
        }
        keeping = { url: job.url, profile: job.profile, view: null, step: "", article: null, pictures: [], i: -1 }
        keepTimeout.restart()
        if (job.tab && job.tab.url === job.url && !job.tab.view.loading) {
            readArticle(job.tab.view)
        } else {
            keeping.step = "page"
            keeperView().url = job.url
        }
    }
    function keeperView() {
        if (!keeping.view) {
            keeping.view = keeperComponent.createObject(forgetterHost.contentItem, { profile: keeping.profile })
            keeping.view.loaded.connect(ok => app.keeperLoaded(ok))
        }
        return keeping.view
    }
    function keeperLoaded(ok) {
        const k = keeping
        if (!k)
            return
        if (k.step === "page") {
            if (!ok)
                return keepEnd("failed", false)
            // Pages that make their article with JavaScript.
            k.step = "settling"
            keepSettle.restart()
        } else if (k.step === "picture") {
            pictureTimeout.stop()
            if (!ok)
                return nextPicture()
            k.step = "reading"
            k.view.runJavaScript(pictureScript, WebEngineScript.ApplicationWorld)
            pictureTimeout.restart()
            pollPicture.start()
        }
    }
    property Timer keepSettle: Timer {
        interval: 1500
        onTriggered: if (app.keeping && app.keeping.step === "settling") app.readArticle(app.keeping.view)
    }
    property Timer pollPicture: Timer {
        interval: 100
        repeat: true
        onTriggered: {
            const k = app.keeping
            if (!k || k.step !== "reading") {
                stop()
                return
            }
            k.view.runJavaScript("window.__hermodPicture", WebEngineScript.ApplicationWorld, function (r) {
                if (!r || app.keeping !== k || k.step !== "reading")
                    return
                app.pollPicture.stop()
                app.pictureTimeout.stop()
                k.step = "picture"
                if (r.data) {
                    const why = Offline.addPicture(k.url, k.i, r.data, app.offlineLimit)
                    if (why === "limit" || why === "disk" || why === "failed")
                        return app.keepEnd(why, false)
                }
                app.nextPicture()
            })
        }
    }
    // A picture that doesn't come: the next one.
    property Timer pictureTimeout: Timer {
        interval: 20000
        onTriggered: {
            app.pollPicture.stop()
            if (app.keeping)
                app.nextPicture()
        }
    }
    property Timer keepTimeout: Timer {
        interval: 180000
        onTriggered: app.keepEnd("failed", false)
    }
    function readArticle(view) {
        const k = keeping
        k.step = "article"
        view.runJavaScript(Backend.readerScript("readability") + readerCall, WebEngineScript.ApplicationWorld, function (article) {
            if (keeping !== k)
                return
            if (!article)
                return keepEnd("none", false)
            article.url = k.url
            k.article = article
            k.pictures = Offline.picturesIn(article.content, k.url)
            if (Backend.debugConsole())
                console.log("[offline] keeping", k.url, article.words, "words,", k.pictures.length, "pictures")
            nextPicture()
        })
    }
    function nextPicture() {
        const k = keeping
        k.i++
        if (k.i >= k.pictures.length) {
            const st = Offline.finish(k.url, k.article, offlineLimit)
            return keepEnd(st.state, true)
        }
        k.step = "picture"
        pictureTimeout.restart()
        keeperView().url = k.pictures[k.i]
    }
    function keepEnd(state, finished) {
        const k = keeping
        if (!k)
            return
        keeping = null
        keepTimeout.stop()
        keepSettle.stop()
        pollPicture.stop()
        pictureTimeout.stop()
        if (!finished)
            Offline.fail(k.url, state)
        if (Backend.debugConsole()) {
            const st = Offline.status(k.url)
            console.log("[offline]", st.state === "kept" ? "kept" : "not kept:", k.url, st.state === "kept" ? st.pictures + " pictures, " + st.bytes + " bytes" : st.state)
        }
        if (k.view)
            k.view.destroy()
        Qt.callLater(keepNext)
    }
    function cleanOffline() {
        const gone = Offline.cleanup(Date.now(), offlineLimit, 30)
        if (Backend.debugConsole() && gone.length > 0)
            console.log("[offline] copies gone:", JSON.stringify(gone))
    }
    property Timer offlineCleanup: Timer {
        interval: 6 * 3600 * 1000
        repeat: true
        running: true
        onTriggered: app.cleanOffline()
    }
    property Connections offlineConnections: Connections {
        target: Prefs.values
        function onOfflineSpaceChanged() { app.cleanOffline() }
        function onOfflineReadingChanged() {
            if (!Prefs.values.offlineReading) {
                app.keepQueue = []
                if (app.keeping)
                    app.keepEnd("failed", false)
                Offline.forgetAll()
            }
        }
    }

    // ---- tabs in colours: the tabs of a colour have logins and site data of
    // their own (a profile each, made when it's first needed, with its data
    // in QtWebEngine/hermod-c-<id>), beside the others in any window. A link's
    // tab has the colour of the tab it's from. Prefs.containers: [{ id, name,
    // color }]; Prefs.containerSites: { site: id }, sites that always open in
    // a colour (when they're opened in a tab without one).
    readonly property var containers: {
        let list = []
        try {
            list = JSON.parse(Prefs.values.containers || "[]")
        } catch (e) {}
        return Array.isArray(list) ? list.filter(c => c && /^[a-z0-9]{1,24}$/.test(c.id) && typeof c.name === "string") : []
    }
    function containerOf(id) { return id ? containers.find(c => c.id === id) || null : null }
    function saveContainers(list) {
        Prefs.values.containers = JSON.stringify(list.map(c => ({ id: c.id, name: c.name, color: c.color })))
    }
    function addContainer(name, color) {
        const n = name.trim().substring(0, 40)
        if (n === "")
            return ""
        const gone = Store.goneContainers()
        let id = ""
        while (id.length < 6 || containerOf(id) || gone.indexOf("hermod-c-" + id) >= 0)
            id = Math.random().toString(36).substring(2, 10)
        saveContainers(containers.concat([{ id: id, name: n, color: Theme.groupColors[color] ? color : "blue" }]))
        return id
    }
    function changeContainer(id, name, color) {
        saveContainers(containers.map(c => c.id !== id ? c : { id: c.id, name: name.trim() !== "" ? name.trim().substring(0, 40) : c.name,
                                                                color: Theme.groupColors[color] ? color : c.color }))
    }
    readonly property var containerSites: {
        let o = {}
        try {
            o = JSON.parse(Prefs.values.containerSites || "{}")
        } catch (e) {}
        return o && typeof o === "object" && !Array.isArray(o) ? o : {}
    }
    function containerForHost(host) {
        const id = containerSites[SiteData.siteOf(host)]
        return id && containerOf(id) ? id : ""
    }
    function setContainerForHost(host, id) {
        const site = SiteData.siteOf(host)
        if (site === "")
            return
        const o = Object.assign({}, containerSites)
        if (id && containerOf(id))
            o[site] = id
        else
            delete o[site]
        Prefs.values.containerSites = JSON.stringify(o)
    }
    property var containerProfiles: ({})    // id: { prototype, profile }
    property Component containerPrototypeComponent: Component {
        WebEngineProfilePrototype {
            httpCacheType: WebEngineProfile.DiskHttpCache
            persistentCookiesPolicy: WebEngineProfile.AllowPersistentCookies
            persistentPermissionsPolicy: WebEngineProfile.PersistentPermissionsPolicy.StoreOnDisk
        }
    }
    function containerProfile(id) {
        if (!containerOf(id))
            return persistentProfile
        const known = containerProfiles[id]
        if (known)
            return known.profile
        const prototype = containerPrototypeComponent.createObject(app, { storageName: "hermod-c-" + id })
        const profile = setUpProfile(prototype.instance())
        AdBlock.attach(profile)
        containerProfiles[id] = { prototype: prototype, profile: profile }
        if (Backend.debugConsole())
            console.log("[colours] made the profile of", id, "in", profile.persistentStoragePath)
        return profile
    }
    // The profiles in use, but private ones.
    function liveProfiles() {
        return [persistentProfile].concat(Object.keys(containerProfiles).map(id => containerProfiles[id].profile))
    }
    // Its tabs close and its logins and site data go: its cookies and cache
    // now, and the rest of what it keeps on disk at the next start (till then
    // its profile stays, as pages closing still use it).
    property var goneContainerProfiles: []
    function deleteContainer(id) {
        if (!containerOf(id))
            return
        const key = "hermod-c-" + id
        Store.setGoneContainers(Store.goneContainers().filter(x => x !== key).concat([key]))
        for (const w of windows.slice())
            for (const t of w.tabs.filter(t => t.container === id))
                w.closeTab(t, true)
        const entry = containerProfiles[id]
        if (entry) {
            SiteData.clearCookiesSince(entry.profile, 0)
            entry.profile.clearHttpCache()
            goneContainerProfiles = goneContainerProfiles.concat([entry])
            delete containerProfiles[id]
        }
        const sites = Object.assign({}, containerSites)
        for (const s of Object.keys(sites))
            if (sites[s] === id)
                delete sites[s]
        Prefs.values.containerSites = JSON.stringify(sites)
        delete forgetState.visited[key]
        delete forgetState.wipe[key]
        saveForgetState()
        saveContainers(containers.filter(c => c.id !== id))
        if (Backend.debugConsole())
            console.log("[colours] deleted", id)
    }
    function removeGoneContainers() {
        const gone = Store.goneContainers()
        for (const key of gone) {
            const ok = SiteData.removeStorage(persistentProfile, key)
            if (Backend.debugConsole())
                console.log("[colours] removed what", key, "kept:", ok ? "done" : "couldn't")
        }
        if (gone.length > 0)
            Store.setGoneContainers([])
    }

    // ---- forgetting sites when their last tab closes (Prefs.forgetSites).
    // Their cookies go (SiteData.forgetSites), and what the origins of the
    // site that were opened stored on this computer (local storage,
    // databases, caches, service workers) is cleared from a hidden page that
    // has the origin's address but asks nothing of the site (forgetter). At
    // the start nothing is open, so whatever a quit or a crash left goes.
    function forgetListed() {
        const mode = Prefs.values.forgetSites
        const list = mode === "chosen" ? Prefs.values.forgetChosen : mode === "allBut" ? Prefs.values.forgetKept : ""
        return list.split(",").filter(s => s !== "")
    }
    function forgetsSite(host) {
        const site = SiteData.siteOf(host), mode = Prefs.values.forgetSites
        if (site === "" || (mode !== "chosen" && mode !== "allBut"))
            return false
        const listed = forgetListed().indexOf(site) >= 0
        return mode === "chosen" ? listed : !listed
    }
    // From the site's popup: with forgetting off, choosing one site starts it.
    function setForgetsSite(host, on) {
        const site = SiteData.siteOf(host)
        const edit = (text, add) => {
            const list = text.split(",").filter(s => s !== "" && s !== site)
            if (add)
                list.push(site)
            return list.sort().join(",")
        }
        if (Prefs.values.forgetSites === "allBut") {
            Prefs.values.forgetKept = edit(Prefs.values.forgetKept, !on)
        } else {
            Prefs.values.forgetChosen = edit(Prefs.values.forgetChosen, on)
            if (on)
                Prefs.values.forgetSites = "chosen"
        }
    }
    // { visited: { profile: { site: [origins] } }, wipe: { profile: [origins] } },
    // kept in Store so a crash leaves nothing behind; profiles by storageName.
    property var forgetState: ({ visited: {}, wipe: {} })
    // Profiles whose older cookies (in the engine's file) were gone through
    // since the start or since the choice changed.
    property var forgetFull: ({})
    function loadForgetState() {
        try {
            const s = JSON.parse(Store.forgetState() || "{}")
            forgetState = { visited: s.visited || {}, wipe: s.wipe || {} }
        } catch (e) {
            forgetState = { visited: {}, wipe: {} }
        }
    }
    function saveForgetState() { Store.setForgetState(JSON.stringify(forgetState)) }
    property Connections forgetConnections: Connections {
        target: Prefs.values
        function onForgetSitesChanged() { app.forgetFull = ({}) }
        function onForgetChosenChanged() { app.forgetFull = ({}) }
        function onForgetKeptChanged() { app.forgetFull = ({}) }
    }
    function profileForKey(key) {
        if (persistentProfile && persistentProfile.storageName === key)
            return persistentProfile
        const m = /^hermod-c-([a-z0-9]+)$/.exec(key)
        return m && containerOf(m[1]) ? containerProfile(m[1]) : null
    }
    // The sites the tabs of profile show (a sleeping tab's too).
    function openSites(profile) {
        const out = []
        for (const w of windows)
            for (const t of w.tabs) {
                if (t.profile !== profile || t.isNewTab)
                    continue
                const site = SiteData.siteOf(Backend.host(t.url))
                if (site !== "" && out.indexOf(site) < 0)
                    out.push(site)
            }
        return out
    }
    // A page of a site that's forgotten opened in tab: its origin is cleared with it.
    function siteOpened(tab) {
        const p = tab.profile
        if (!p || p.offTheRecord || !forgetsSite(Backend.host(tab.url)))
            return
        const m = tab.url.match(/^(https?):\/\/(?:[^@\/?#]*@)?([^\/?#]+)/i)
        if (!m)
            return
        const origin = m[1].toLowerCase() + "://" + m[2].toLowerCase()
        const site = SiteData.siteOf(Backend.host(tab.url))
        const visited = forgetState.visited[p.storageName] || {}
        const origins = visited[site] || []
        if (origins.indexOf(origin) >= 0)
            return
        visited[site] = origins.concat([origin])
        forgetState.visited[p.storageName] = visited
        saveForgetState()
    }
    // After a tab closed (leaving: Hermod is closing, or starting): the sites
    // no tab of profile shows any more are forgotten.
    function forgetLeftSites(profile, leaving) {
        if (!profile || profile.offTheRecord)
            return
        const key = profile.storageName
        const open = leaving ? [] : openSites(profile)
        const mode = Prefs.values.forgetSites
        const gone = mode === "off" ? [] : SiteData.forgetSites(profile, mode, forgetListed(), open, !forgetFull[key])
        forgetFull[key] = true
        const visited = forgetState.visited[key] || {}
        const wipe = forgetState.wipe[key] || []
        let changed = false
        for (const site of Object.keys(visited)) {
            if (open.indexOf(site) >= 0)
                continue
            // Not forgotten any more (the choice changed): left as it is.
            if (forgetsSite(site))
                for (const o of visited[site])
                    if (wipe.indexOf(o) < 0)
                        wipe.push(o)
            delete visited[site]
            changed = true
        }
        if (changed) {
            forgetState.visited[key] = visited
            forgetState.wipe[key] = wipe
            saveForgetState()
        }
        if (Backend.debugConsole() && (gone.length > 0 || changed))
            console.log("[forget]", leaving ? "all left:" : "left:", "cookies of", JSON.stringify(gone), "storage of", JSON.stringify(wipe))
        runWipes()
    }
    // The forgetter: a hidden page with an origin's address, made of a few
    // words of HTML (no request to the site), which clears what's stored.
    property var wiping: null      // { key, origin, view }
    readonly property string wipeScript: "(async () => {"
        + " try { localStorage.clear(); sessionStorage.clear(); } catch (e) {}"
        + " try { for (const d of await indexedDB.databases()) await new Promise(ok => { const q = indexedDB.deleteDatabase(d.name); q.onsuccess = q.onerror = q.onblocked = ok }); } catch (e) {}"
        + " try { for (const k of await caches.keys()) await caches.delete(k); } catch (e) {}"
        + " try { for (const r of await navigator.serviceWorker.getRegistrations()) await r.unregister(); } catch (e) {}"
        + " document.title = 'hermod-forgotten';"
        + " })()"
    property Component forgetterComponent: Component {
        WebEngineView {
            visible: false
            width: 1
            height: 1
            signal done(bool ok)
            onLoadingChanged: function (info) {
                if (info.status === WebEngineView.LoadSucceededStatus)
                    runJavaScript(app.wipeScript)
                else if (info.status === WebEngineView.LoadFailedStatus)
                    done(false)
            }
            onTitleChanged: if (title === "hermod-forgotten") done(true)
        }
    }
    property Timer wipeTimeout: Timer {
        interval: 5000
        onTriggered: app.wipeDone(false)
    }
    // Where the forgetter's pages are: a window that's never shown, so it
    // works before the first window opens and after the last one closed.
    property Window forgetterHost: Window {
        visible: false
        width: 16
        height: 16
    }
    // At the start the windows wait (at most 3 s) until what a quit or a
    // crash left is cleared: tabs opened again would see it otherwise.
    property bool startAfterWipes: false
    property Timer startWait: Timer {
        interval: 3000
        onTriggered: app.startWindows()
    }
    function runWipes() {
        if (wiping)
            return
        for (const key of Object.keys(forgetState.wipe)) {
            const list = forgetState.wipe[key]
            const profile = profileForKey(key)
            if (list && list.length > 0 && !profile) {
                delete forgetState.wipe[key]   // a colour deleted since
                saveForgetState()
            }
            if (!list || list.length === 0 || !profile)
                continue
            const view = forgetterComponent.createObject(forgetterHost.contentItem, { profile: profile })
            wiping = { key: key, origin: list[0], view: view }
            view.done.connect(ok => app.wipeDone(ok))
            view.loadHtml("<!doctype html><link rel=icon href=\"data:,\"><title>forgetting</title>", list[0] + "/")
            wipeTimeout.restart()
            return
        }
        if (startAfterWipes)
            startWindows()
    }
    function wipeDone(ok) {
        const w = wiping
        if (!w)
            return
        wiping = null
        wipeTimeout.stop()
        forgetState.wipe[w.key] = (forgetState.wipe[w.key] || []).filter(o => o !== w.origin)
        saveForgetState()
        if (Backend.debugConsole())
            console.log("[forget] cleared what", w.origin, "stored", ok ? "" : "(no answer)")
        w.view.destroy()
        Qt.callLater(app.runWipes)
    }

    function applyPrivacySettings() {
        SiteData.setThirdPartyBlocked(Prefs.values.blockThirdPartyCookies, thirdPartySites())
        AdBlock.setGpc(Prefs.values.gpc)
        AdBlock.setCleanLinks(Prefs.values.cleanLinks, keepLinksSites())
        ScamCheck.enabled = Prefs.values.scamWarnings
    }
    property Connections privacyConnections: Connections {
        target: Prefs.values
        function onBlockThirdPartyCookiesChanged() { app.applyPrivacySettings() }
        function onScamWarningsChanged() { app.applyPrivacySettings() }
        function onThirdPartyCookieSitesChanged() { app.applyPrivacySettings() }
        function onGpcChanged() { app.applyPrivacySettings() }
        function onCleanLinksChanged() { app.applyPrivacySettings() }
        function onKeepLinksSitesChanged() { app.applyPrivacySettings() }
    }

    // HTTPS-only mode: sites the user chose to open unsecured anyway
    // ({ host: true }), until Hermod closes; from a private window, until
    // its session ends.
    property var httpAllowed: ({})
    property var privateHttpAllowed: ({})
    function allowHttp(host, isPrivate) {
        const allowed = Object.assign({}, isPrivate ? privateHttpAllowed : httpAllowed)
        allowed[host] = true
        if (isPrivate)
            privateHttpAllowed = allowed
        else
            httpAllowed = allowed
    }
    function isHttpAllowed(host, isPrivate) {
        return httpAllowed[host] === true || (isPrivate && privateHttpAllowed[host] === true)
    }

    // Sites whose videos may start by themselves (AutoplayGuard). What's
    // chosen in a private window goes before that, and isn't saved.
    readonly property var autoplaySites: Prefs.values.autoplaySites.split(",").filter(s => s !== "")
    property var privateAutoplay: ({})
    function autoplayAllowed(host, isPrivate) {
        if (host === "")
            return false
        const site = SiteData.siteOf(host)
        return isPrivate && site in privateAutoplay ? privateAutoplay[site] : autoplaySites.indexOf(site) >= 0
    }
    function setAutoplayAllowed(host, allowed, isPrivate) {
        const site = SiteData.siteOf(host)
        if (isPrivate) {
            const choices = Object.assign({}, privateAutoplay)
            choices[site] = allowed
            privateAutoplay = choices
        } else {
            Prefs.values.autoplaySites = autoplaySites.filter(s => s !== site).concat(allowed ? [site] : []).join(",")
        }
    }

    // Sites on the scam lists opened anyway, kept the same way.
    property var listedAllowed: ({})
    property var privateListedAllowed: ({})
    function allowListed(host, isPrivate) {
        const allowed = Object.assign({}, isPrivate ? privateListedAllowed : listedAllowed)
        allowed[host] = true
        if (isPrivate)
            privateListedAllowed = allowed
        else
            listedAllowed = allowed
    }
    // "scam", "malware", or empty when url may be opened.
    function listedAs(url, isPrivate) {
        const kind = ScamCheck.check(url)
        if (kind === "")
            return ""
        const host = Backend.host(url)
        return listedAllowed[host] === true || (isPrivate && privateListedAllowed[host] === true) ? "" : kind
    }

    // ---- extensions (normal windows only: Qt has none for private profiles)

    property var extensionManager: null
    // [{ info, id, name, description, version, icon, enabled, error, popupUrl, optionsUrl }]
    property var extensions: []
    property bool extensionInstalling: false
    readonly property string chromeWebStoreUrl: "https://chromewebstore.google.com/category/extensions"
    // Chrome Web Store installs: the one in progress, and the last failure.
    property string storeBusyId: ""
    property string storeErrorId: ""
    property string storeError: ""
    property string pendingStoreId: ""
    readonly property var enabledExtensionIds: Prefs.values.enabledExtensions.split(",").filter(x => x !== "")

    function setEnabledExtensionIds(ids) {
        Prefs.values.enabledExtensions = ids.filter((x, i) => x !== "" && ids.indexOf(x) === i).join(",")
    }
    function refreshExtensions() {
        if (extensionUpdating)
            return      // out for a moment; it's done when it's back
        if (!extensionManager) {
            extensions = []
            return
        }
        const out = []
        for (const info of extensionManager.extensions) {
            // Only what the user installed (not Chromium's own PDF viewer and such).
            if (!info.isInstalled)
                continue
            const m = Backend.extensionManifest(info.path)
            out.push({
                info: info, id: info.id,
                name: info.name && info.name.indexOf("__MSG_") !== 0 ? info.name : (m.name || "Extension"),
                description: m.description || info.description || "",
                version: m.version || "", icon: m.icon || "",
                enabled: info.isEnabled, loaded: info.isLoaded, error: info.error || "",
                popupUrl: info.actionPopupUrl.toString(),
                optionsUrl: m.optionsPage ? "chrome-extension://" + info.id + "/" + m.optionsPage : "",
                usesBlockingRules: m.usesBlockingRules === true
            })
        }
        out.sort((a, b) => a.name.localeCompare(b.name))
        extensions = out
        tellExtensionUpdates()
    }
    function setUpExtensions() {
        const manager = persistentProfile.extensionManager
        if (!manager)
            return
        extensionManager = manager
        manager.loadFinished.connect(extensionLoaded)
        manager.installFinished.connect(extensionInstalled)
        manager.uninstallFinished.connect(function (info) {
            setEnabledExtensionIds(enabledExtensionIds.filter(x => x !== info.id))
            refreshExtensions()
        })
        manager.unloadFinished.connect(function (info) {
            if (extensionUpdating && extensionUpdating.step === "unload" && info.path === extensionUpdating.path)
                putExtensionUpdate()
            else
                refreshExtensions()
        })
        for (const info of manager.extensions)
            extensionLoaded(info)
        const startupInstall = Backend.installAtStartup()
        if (/^[a-p]{32}$/.test(startupInstall))
            addFromStore(startupInstall)
        else if (startupInstall !== "")
            installExtension(startupInstall)
    }
    function extensionLoaded(info) {
        if (info.isLoaded && !info.isEnabled && enabledExtensionIds.indexOf(info.id) >= 0)
            extensionManager.setExtensionEnabled(info, true)
        if (extensionUpdating && info.path === extensionUpdating.path)
            extensionUpdateLoaded(info)
        else
            refreshExtensions()
    }
    function installExtension(fileOrUrl, storeId) {
        const r = Backend.prepareExtension(fileOrUrl)
        if (r.error) {
            storeFailed(storeId || "", r.error)
            notify(r.error)
            return
        }
        pendingStoreId = storeId || ""
        extensionInstalling = true
        extensionManager.installExtension(r.path)
    }
    function extensionInstalled(info) {
        extensionInstalling = false
        const storeId = pendingStoreId
        pendingStoreId = ""
        if (!info.isInstalled) {
            const e = info.error || ""
            const message = /manifest.?version/i.test(e)
                    ? "This extension is made for Chrome's older system (Manifest V2). Hermod needs a Manifest V3 version."
                    : "The extension couldn't be installed" + (e ? ": " + e : ".")
            storeFailed(storeId, message)
            notify(message)
            return
        }
        if (storeId !== "") {
            storeBusyId = ""
            const pairs = Prefs.values.storeExtensions.split(",").filter(x => x !== "" && x.split(":")[0] !== storeId)
            Prefs.values.storeExtensions = pairs.concat([storeId + ":" + info.id]).join(",")
        }
        setEnabledExtensionIds(enabledExtensionIds.concat([info.id]))
        if (info.isLoaded && !info.isEnabled)
            extensionManager.setExtensionEnabled(info, true)
        refreshExtensions()
        const added = extensions.find(x => x.id === info.id)
        notify((added ? added.name : "The extension") + " is installed")
    }
    function setExtensionEnabled(ext, on) {
        extensionManager.setExtensionEnabled(ext.info, on)
        setEnabledExtensionIds(on ? enabledExtensionIds.concat([ext.id])
                                  : enabledExtensionIds.filter(x => x !== ext.id))
        refreshExtensions()
    }
    function removeExtension(ext) {
        Prefs.values.storeExtensions = Prefs.values.storeExtensions.split(",")
                .filter(x => x !== "" && x.split(":")[1] !== ext.id).join(",")
        extensionManager.uninstallExtension(ext.info)
    }

    // ---- new versions of the extensions from the Chrome Web Store
    // (ExtensionUpdates fetches them). One goes in while Hermod runs: the web
    // engine lets go of the old version, the folders change places, and it
    // loads the new one, which keeps the id and so the extension's settings.
    // (Changed between two starts, the old background script would run on.)

    // The one being put in place: { storeId, id, path, name, version, step, tabs }.
    // step: "unload", "load", or "back" if the old one has to come back.
    property var extensionUpdating: null
    property string extensionUpdateProblem: ""
    property int extensionPopups: 0         // open ones (ExtensionPopup)
    property bool extensionsSettled: false  // all that are installed are known
    // Updates that want more rights wait for the user.
    readonly property var extensionQuestions: ExtensionUpdates.ready.filter(u => u.rights.length > 0)

    function storeItems() {
        return Prefs.values.storeExtensions.split(",").filter(x => x !== "").map(x => x.split(":"))
    }
    function tellExtensionUpdates() {
        if (!extensionsSettled || extensionUpdating)
            return
        const kept = {}
        for (const one of Prefs.values.extensionVersionsKept.split(","))
            kept[one.split(":")[0]] = one.split(":")[1] || ""
        const list = []
        for (const [storeId, id] of storeItems()) {
            const ext = extensions.find(x => x.id === id)
            if (ext)
                list.push({ storeId: storeId, name: ext.name, version: ext.version, path: ext.info.path, skip: kept[storeId] || "" })
        }
        ExtensionUpdates.setInstalled(list)
    }
    function checkExtensions() {
        extensionsSettled = true
        extensionUpdateProblem = ""
        tellExtensionUpdates()
        ExtensionUpdates.check()
    }
    // The version that's waiting isn't wanted; the next one is offered again.
    function keepExtensionVersion(storeId, version) {
        Prefs.values.extensionVersionsKept = Prefs.values.extensionVersionsKept.split(",")
                .filter(x => x !== "" && x.split(":")[0] !== storeId).concat([storeId + ":" + version]).join(",")
        tellExtensionUpdates()
    }
    function extensionTabs(id) {
        const start = "chrome-extension://" + id + "/"
        return [].concat(...windows.map(w => w.tabs.filter(t => t.url.toString().startsWith(start))))
    }
    // The ones that want nothing new go in by themselves, one after the
    // other, but not while somebody's looking at them.
    function updateExtensions() {
        if (extensionUpdating || !Prefs.values.updateExtensions)
            return
        for (const u of ExtensionUpdates.ready) {
            const ext = storeExtension(u.storeId)
            if (u.rights.length === 0 && ext && extensionPopups === 0 && !extensionInstalling && extensionTabs(ext.id).length === 0)
                return updateExtension(u.storeId)
        }
    }
    function updateExtension(storeId) {
        const u = ExtensionUpdates.ready.find(x => x.storeId === storeId)
        const ext = storeExtension(storeId)
        if (!u || !ext || extensionUpdating || extensionInstalling)
            return
        extensionUpdateProblem = ""
        extensionUpdating = { storeId: storeId, id: ext.id, path: ext.info.path, name: ext.name, version: u.version, step: "unload", tabs: extensionTabs(ext.id) }
        if (Backend.debugConsole())
            console.log("[extensions] updating", ext.name, u.from, "to", u.version)
        extensionUpdateTimer.restart()
        if (ext.loaded)
            extensionManager.unloadExtension(ext.info)
        else
            putExtensionUpdate()
    }
    function putExtensionUpdate() {
        const u = extensionUpdating
        u.step = ExtensionUpdates.swap(u.storeId) ? "load" : "back"
        if (u.step === "back")
            extensionUpdateProblem = u.name + " couldn't be updated: its files can't be replaced."
        extensionUpdateTimer.restart()
        extensionManager.loadExtension(u.path)
    }
    function extensionUpdateLoaded(info) {
        const u = extensionUpdating
        // With another id its settings would be gone.
        if (u.step === "load" && (!info.isLoaded || info.id !== u.id))
            return extensionUpdateFailed(info)
        extensionUpdateTimer.stop()
        if (Backend.debugConsole())
            console.log("[extensions]", u.name, u.step === "load" ? "is now " + u.version : "is back to the version before", info.error || "")
        extensionUpdating = null
        ExtensionUpdates.drop(u.storeId)
        refreshExtensions()
        u.tabs.forEach(t => { if (t && t.view) t.view.reload() })
        Qt.callLater(updateExtensions)
    }
    function extensionUpdateFailed(info) {
        const u = extensionUpdating
        if (Backend.debugConsole())
            console.log("[extensions]", u.name, u.version, "didn't load:", info ? info.error : "no answer", "at", u.step)
        extensionUpdateProblem = "Version " + u.version + " of " + u.name + " doesn't work here, so Hermod went back to the one before."
        keepExtensionVersion(u.storeId, u.version)
        if (info && info.isLoaded)
            extensionManager.unloadExtension(info)
        ExtensionUpdates.swap(u.storeId)
        u.step = "back"
        extensionUpdateTimer.restart()
        extensionManager.loadExtension(u.path)
    }
    // Nothing came back from the web engine.
    property Timer extensionUpdateTimer: Timer {
        interval: 20000
        onTriggered: {
            if (app.extensionUpdating && app.extensionUpdating.step === "load")
                return app.extensionUpdateFailed(null)
            app.extensionUpdating = null
            app.refreshExtensions()
        }
    }
    // Once a day. Soon after the start those that wait from the last time go in.
    property Timer extensionCheckTimer: Timer {
        interval: 20000
        repeat: true
        running: app.extensionManager !== null && Prefs.values.updateExtensions
        onTriggered: {
            interval = 60000
            app.extensionsSettled = true
            app.tellExtensionUpdates()
            const since = Date.now() - Prefs.values.extensionsChecked
            if (app.storeItems().length > 0 && !ExtensionUpdates.busy && (since > 24 * 3600 * 1000 || since < 0))
                app.checkExtensions()
            else
                app.updateExtensions()
        }
    }
    property Connections extensionUpdatesDone: Connections {
        target: ExtensionUpdates
        function onChecked(worked) {
            // After a failure it's tried again in an hour.
            const now = Date.now()
            Prefs.values.extensionsChecked = worked ? now : now - 23 * 3600 * 1000
            if (Backend.debugConsole())
                console.log("[extensions] checked:", ExtensionUpdates.problem || "fine", JSON.stringify(ExtensionUpdates.ready))
            const asks = app.extensionQuestions.find(u => !app.askedExtensions[u.storeId + u.version])
            if (asks && app.lastNormalWindow) {
                app.askedExtensions[asks.storeId + asks.version] = true
                app.lastNormalWindow.showNotice("The new version of " + asks.name + " wants to do more", "Look",
                                                () => app.lastNormalWindow.panelPage = "extensions")
            }
            app.updateExtensions()
        }
    }
    property var askedExtensions: ({})

    // ---- Chrome Web Store

    // The installed extension that came from this store item, or null.
    function storeExtension(storeId) {
        for (const [sid, eid] of storeItems()) {
            if (sid === storeId)
                return extensions.find(x => x.id === eid) || null
        }
        return null
    }
    // What the store page is told is installed: { storeId: { name, enabled, version } }.
    function storeInstalledMap() {
        const map = {}
        for (const pair of Prefs.values.storeExtensions.split(",")) {
            const [sid, eid] = pair.split(":")
            const ext = extensions.find(x => x.id === eid)
            if (sid && ext)
                map[sid] = { name: ext.name, enabled: ext.enabled, version: ext.version || "" }
        }
        return map
    }
    function addFromStore(storeId) {
        if (!extensionManager || storeBusyId !== "")
            return
        storeBusyId = storeId
        storeErrorId = ""
        storeError = ""
        Backend.downloadStoreExtension(storeId)
    }
    function storeFailed(storeId, message) {
        if (storeId === "")
            return
        storeBusyId = ""
        storeErrorId = storeId
        storeError = message
    }
    property Connections storeConnections: Connections {
        target: Backend
        function onStoreDownloadFinished(storeId, path, error) {
            if (error !== "")
                app.storeFailed(storeId, error)
            else
                app.installExtension(path, storeId)
        }
    }
    function notify(message) {
        if (lastActiveWindow)
            lastActiveWindow.showNotice(message)
    }

    property Component windowComponent: Component {
        BrowserWindow {}
    }

    // Some sites turn away browsers that name the Qt web engine in their
    // user agent; the rest of it is Chrome's. The detailed Client Hints
    // headers (Sec-CH-UA-Full-Version-List, -Platform-Version, -Arch...), sent
    // when a site asks, aren't: they'd contradict the Firefox user agent
    // Google's sign-in gets (SiteAgent), and they're one more thing to tell
    // computers apart by. The short Sec-CH-UA ones and what scripts can ask
    // (navigator.userAgentData) stay.
    function setUpProfile(profile) {
        profile.httpUserAgent = profile.httpUserAgent.replace(/ QtWebEngine\/\S+/, "")
        profile.clientHints.isAllClientHintsEnabled = false
        // Google's sign-in's scripts see the same Firefox user agent its
        // requests carry (SiteAgent); the script does nothing elsewhere.
        const agent = WebEngine.script()
        agent.name = "hermod-site-agent"
        agent.sourceCode = Backend.siteAgentScript()
        agent.injectionPoint = WebEngineScript.DocumentCreation
        agent.worldId = WebEngineScript.MainWorld
        agent.runsOnSubFrames = true
        profile.userScripts.insert(agent)
        applySpellCheck(profile)
        SiteData.attach(profile)
        Offline.attach(profile)
        const isPrivate = profile.offTheRecord
        const session = isPrivate ? privateSession : 0
        profile.downloadRequested.connect(d => app.startDownload(d, session))
        // Sites' notifications go to the desktop's notification service.
        profile.presentNotification.connect(notification => Notifier.present(notification, isPrivate))
        return profile
    }

    // ---- spell checking (SpellCheck): the languages chosen, or the system's,
    // among the dictionaries there are; the user's own words as one more.
    readonly property var spellLanguages: {
        const available = SpellCheck.languages.map(l => l.code)   // bestFor looks in it too
        if (Prefs.values.spellCheckLanguages === "") {
            const best = SpellCheck.bestFor(SpellCheck.systemLanguage())
            return best !== "" ? [best] : []
        }
        return Prefs.values.spellCheckLanguages.split(",").filter(c => available.indexOf(c) >= 0)
    }
    function applySpellCheck(profile) {
        if (!profile)
            return
        const languages = spellLanguages.slice()
        const on = Prefs.values.spellCheck && languages.length > 0
        if (on && SpellCheck.personalReady)
            languages.push("hermod-personal")
        // A list set anew makes Chromium read the files again (the user's
        // words change in place).
        profile.spellCheckLanguages = languages
        profile.spellCheckEnabled = on
        if (Backend.debugConsole())
            console.log("[spelling]", profile.offTheRecord ? "private" : "normal", on ? languages.join(",") : "off")
    }
    function applySpellCheckEverywhere() {
        applySpellCheck(persistentProfile)
        applySpellCheck(privateProfile)
    }
    onSpellLanguagesChanged: applySpellCheckEverywhere()
    // A word just added stays underlined until it's checked again, which
    // Chromium does when it's edited: once its dictionary is loaded, the word
    // is put in its own place, if it's still the one selected.
    property var wordJustAdded: null   // { view, word }
    function wordAdded(view, word) {
        wordJustAdded = { view: view, word: word }
    }
    property Timer recheckWord: Timer {
        interval: 300
        onTriggered: {
            const added = app.wordJustAdded
            app.wordJustAdded = null
            if (!added || !added.view)
                return
            const check = "(function () { const a = document.activeElement;"
                + " const text = a && typeof a.selectionStart === 'number' && a.value !== undefined"
                + "   ? a.value.substring(a.selectionStart, a.selectionEnd) : String(getSelection());"
                + " return text === " + JSON.stringify(added.word) + "; })()"
            added.view.runJavaScript(check, WebEngineScript.ApplicationWorld, function (same) {
                if (same === true)
                    added.view.replaceMisspelledWord(added.word)
            })
        }
    }
    property Connections spellCheckConnections: Connections {
        target: SpellCheck
        function onPersonalBuilt() {
            app.applySpellCheckEverywhere()
            if (app.wordJustAdded && SpellCheck.personalReady && SpellCheck.personalWords.indexOf(app.wordJustAdded.word) >= 0)
                app.recheckWord.restart()
        }
    }
    property Connections spellPrefsConnections: Connections {
        target: Prefs.values
        function onSpellCheckChanged() { app.applySpellCheckEverywhere() }
        function onMediaControlsChanged() {
            if (!Prefs.values.mediaControls)
                app.mediaGone(app.mediaTab)
        }
    }

    // ---- media keys and the desktop's media controls (Mpris): the tab of a
    // normal window that made sound last, for as long as it has media.
    property var mediaTab: null
    property int mediaMisses: 0
    function mediaStarted(tab) {
        if (!Prefs.values.mediaControls || !tab || tab.isPrivate)
            return
        if (mediaTab !== tab) {
            mediaTab = tab
            mediaMisses = 0
        }
        pollMedia()
    }
    function mediaGone(tab) {
        if (!tab || mediaTab !== tab)
            return
        mediaTab = null
        if (!readingShown)
            Mpris.update({ active: false })
    }
    // A page read aloud has them while that lasts.
    readonly property bool readingShown: Prefs.values.mediaControls && reader.active && !reader.needsVoice && !!reader.tab && !reader.tab.isPrivate
    readonly property string readingState: readingShown ? (reader.paused ? "paused " : "playing ") + reader.tab.title : ""
    onReadingStateChanged: {
        if (readingShown)
            Mpris.update({ active: true, playing: !reader.paused, title: reader.tab.title, artist: "Read aloud", album: "", art: "",
                           url: reader.tab.url, position: 0, duration: 0, canNext: true, canPrevious: true })
        else if (mediaTab)
            pollMedia()
        else
            Mpris.update({ active: false })
    }
    // Asks the tab's hermod-media script (Tab.qml) what plays.
    function pollMedia() {
        const t = mediaTab
        if (!t)
            return
        t.view.runJavaScript("window.__hermodMedia ? window.__hermodMedia.state() : null", function (json) {
            if (t !== app.mediaTab || app.readingShown)
                return
            let s = null
            try {
                s = json ? JSON.parse(json) : null
            } catch (e) {
                s = null
            }
            if (!s || !s.hasMedia) {
                // Gone for a few seconds (another page, the player closed).
                if (++app.mediaMisses >= 3 && !t.view.recentlyAudible)
                    app.mediaGone(t)
                return
            }
            app.mediaMisses = 0
            // A page that doesn't name what plays: its title, from its site.
            Mpris.update({
                active: true, playing: !!s.playing,
                title: s.title || t.title, artist: s.artist || (s.title ? "" : Backend.siteName(t.url)), album: s.album || "",
                art: s.art || "", url: t.url, position: Number(s.position) || 0, duration: Number(s.duration) || 0,
                canNext: !!s.canNext, canPrevious: !!s.canPrevious
            })
        })
    }
    property Timer mediaTimer: Timer {
        interval: 1000
        repeat: true
        running: app.mediaTab !== null
        onTriggered: app.pollMedia()
    }
    property Timer mediaSoon: Timer {
        interval: 250
        onTriggered: app.pollMedia()
    }
    property Connections mprisConnections: Connections {
        target: Mpris
        function onAction(name, argument) {
            const r = app.reader
            if (app.readingShown && name !== "raise") {
                if (name === "next")
                    r.next()
                else if (name === "previous")
                    r.previous()
                else if (name === "stop")
                    r.stop()
                else if (name === "playpause" || name === "play" && r.paused || name === "pause" && !r.paused)
                    r.toggle()
                return
            }
            const t = app.readingShown ? r.tab : app.mediaTab
            if (!t)
                return
            if (Backend.debugConsole())
                console.log("[media]", name, argument)
            if (name === "raise") {
                t.browser.activate(t)
                t.browser.raise()
                t.browser.requestActivate()
                return
            }
            // For the page, the media key is the user pressing something.
            if (!t.autoplay.pressed && !t.autoplay.allowed && name.startsWith("play"))
                Backend.pressForPage(t.view)
            t.view.runJavaScript("window.__hermodMedia && window.__hermodMedia.act(" + JSON.stringify(name) + ", " + Number(argument) + ")")
            app.mediaSoon.restart()
        }
    }

    // ---- picture-in-picture: one little window (PipWindow) with the live
    // page of the tab whose video it shows. The engine has none of its own.
    property var pipTab: null
    property var pipWindow: null
    property Component pipComponent: Component {
        PipWindow {}
    }
    function openPip(t, src) {
        if (!t || t === pipTab)
            return
        // Out of full screen first: the page must be its usual size.
        if (t.browser.pageFullScreen) {
            t.browser.leavePageFullScreen()
            pipLater.tab = t
            pipLater.src = src
            pipLater.restart()
            return
        }
        closePip(false)
        const at = t.url
        t.pip.take(src, function (shape) {
            if (!t.browser || t.url !== at || app.pipTab) {
                t.pip.putBack()
                return
            }
            if (!shape) {
                t.browser.showNotice("No video was found on this page")
                return
            }
            // A window tells the desktop its name when it's made.
            Pip.nameWindows(true)
            const w = pipComponent.createObject(null, { app: app, shape: Qt.size(shape.width, shape.height) })
            const size = w.sizeFor(Prefs.values.pipSize)
            w.width = size.width
            w.height = size.height
            w.tab = t
            t.pip.resize(w.width, w.height)
            app.pipWindow = w
            app.pipTab = t
            t.view.parent = w.holder
            w.takeKeys()
            w.show()
            Pip.nameWindows(false)
            Pip.keepAbove()
            w.refresh()
            if (Backend.debugConsole())
                console.log("[pip] open", shape.width + "x" + shape.height, "in", w.width + "x" + w.height)
        })
    }
    property Timer pipLater: Timer {
        property var tab: null
        property string src
        interval: 400
        onTriggered: {
            if (tab && tab.browser && !tab.browser.pageFullScreen)
                app.openPip(tab, src)
            tab = null
        }
    }
    // Puts the page back in its tab: paused, or playing on there; show: and
    // brings that tab to the front.
    function closePip(pause, show) {
        const t = pipTab, w = pipWindow
        if (!t)
            return
        if (pause)
            t.pip.act("pause")
        t.pip.putBack()
        t.view.parent = t.pageFrame()
        pipTab = null
        pipWindow = null
        w.tab = null
        w.visible = false
        Qt.callLater(() => w.destroy())
        if (Backend.debugConsole())
            console.log("[pip] closed", pause ? "paused" : "")
        if (show) {
            t.browser.activate(t)
            t.browser.raise()
            t.browser.requestActivate()
        }
    }
    // The tab closes, or goes to another page.
    function pipTabGone(t) {
        if (t && t === pipTab)
            closePip(false)
    }

    // A site's notification was clicked: show a tab of that site, in the
    // window used last if it has one.
    function showSite(origin) {
        const host = Backend.host(origin)
        const order = windows.slice().sort((a, b) => (b === lastActiveWindow) - (a === lastActiveWindow))
        for (const w of order) {
            const t = w.tabs.find(t => !t.isNewTab && Backend.host(t.url) === host)
            if (t) {
                w.activate(t)
                w.raise()
                w.requestActivate()
                return
            }
        }
        if (lastActiveWindow) {
            lastActiveWindow.raise()
            lastActiveWindow.requestActivate()
        }
    }
    property Connections notifierConnections: Connections {
        target: Notifier
        function onClicked(origin) { app.showSite(origin) }
        function onDownloadAction(file, action) {
            if (Backend.debugConsole())
                console.log("[downloads] notification action", action, file)
            if (action === "open") {
                Qt.openUrlExternally("file://" + file)
            } else if (action === "folder") {
                Backend.showInFolder(file)
            } else {
                const w = app.lastNormalWindow || app.lastActiveWindow || app.newWindow([], false)
                w.panelPage = "downloads"
                w.raise()
                w.requestActivate()
            }
        }
    }

    // ---- Gna: what the phone sends

    function showGna() {
        const w = lastNormalWindow || newWindow([], false)
        w.panelPage = "gna"
        w.raise()
        w.requestActivate()
    }
    property Connections gnaConnections: Connections {
        target: Gna
        function onReceived(message) {
            if (Backend.debugConsole())
                console.log("[gna] received", message.kind, message.kind === "file" ? message.name : message.text.length + " characters")
            // Not over the list that shows it already.
            if (app.windows.some(w => w.active && w.panelPage === "gna"))
                return
            Notifier.fromPhone("From " + message.from, message.kind === "file" ? message.name : message.text.substring(0, 300))
        }
        function onPaired(name) {
            if (Backend.debugConsole())
                console.log("[gna] connected", name)
            if (app.lastNormalWindow)
                app.lastNormalWindow.showNotice(name + " is connected", "", null, true)
        }
    }
    property Connections phoneNotifications: Connections {
        target: Notifier
        function onPhoneClicked() { app.showGna() }
    }

    // ---- windows

    function newWindow(urls, isPrivate) {
        if (!isPrivate && !normalStarted)
            return firstNormalWindow(urls || [])
        const w = windowComponent.createObject(null, {
            app: app, privateMode: isPrivate, profile: isPrivate ? startPrivateSession() : persistentProfile
        })
        windows = windows.concat([w])
        // The only normal window again (the last one closed with private ones
        // or site apps open): it gets the pinned tabs, as at a start, so its
        // first save doesn't drop them.
        if (!isPrivate && !windows.some(x => x !== w && x.ordinary)) {
            for (const tabs of Store.loadSession())
                for (const s of tabs.filter(t => t.pinned))
                    w.pinTab(w.newTab(s.url, true), true)
        }
        if (urls && urls.length > 0)
            for (let i = 0; i < urls.length; i++)
                w.newTab(urls[i], i > 0)
        else
            w.newTab("")
        windowActivated(w)
        return w
    }
    // This run's first normal window, at the start or after Hermod started
    // private or as a site app: the tabs it had ("continue where you left
    // off"), or the pinned ones with urls or a new tab.
    property bool normalStarted: false
    function firstNormalWindow(urls) {
        normalStarted = true
        previousSession = Store.loadSession()
        const welcome = Store.welcomeStep()
        Store.setWelcomeStep(welcome)
        const crashed = Store.startRun()
        listUnfinishedDownloads()
        if (Backend.debugConsole())
            console.log("[session] saved:", JSON.stringify(previousSession.map(tabs => tabs.map(t => (t.pinned ? "*" : "") + (t.active ? ">" : "") + t.url))),
                        "crashed:", crashed)
        let w = null
        let restored = false
        if (urls.length === 0 && Prefs.values.startup === "restore" && previousSession.length > 0) {
            previousSession.forEach(saved => { w = openSavedTabs(saved, null) })
            restored = true
        } else {
            const pinned = [].concat(...previousSession.map(tabs => tabs.filter(t => t.pinned)))
            w = openSavedTabs(pinned, null)
            if (urls.length > 0) {
                const blank = w.tabs.find(t => t.isNewTab)
                for (let i = 0; i < urls.length; i++)
                    w.newTab(urls[i], i > 0)
                if (blank)
                    w.closeTab(blank)
            } else if (pinned.length > 0) {
                w.newTab("")
            }
        }
        // Ctrl+Shift+T brings back what was open when Hermod closed.
        if (!restored)
            closedWindows = previousSession.map(tabs => ({ tabs: tabs.filter(t => !t.pinned), closedTabs: [], when: 0 })).filter(w => w.tabs.length > 0)
        const unpinnedCount = previousSession.reduce((n, tabs) => n + tabs.filter(t => !t.pinned).length, 0)
        if (crashed && !restored && unpinnedCount > 0) {
            if (Backend.debugConsole())
                console.log("[session] last run didn't close properly;", unpinnedCount, "tabs to offer")
            w.showNotice("Hermod didn't close properly last time.",
                         unpinnedCount === 1 ? "Restore 1 tab" : "Restore " + unpinnedCount + " tabs",
                         () => app.restorePreviousSession())
        }
        if (welcome !== "done" && Backend.testWelcome() !== "skip" && w.currentTab && w.currentTab.isNewTab)
            welcomeTab = w.currentTab
        sessionReady = true
        saveSessionSoon()
        return w
    }

    // ---- the welcome (Welcome.qml), on the new tab welcomeTab
    property var welcomeTab: null
    function welcomeAt(step) {
        Store.setWelcomeStep(step)
        if (Backend.debugConsole())
            console.log("[welcome] at", step)
    }
    function closeWelcome() {
        Store.setWelcomeStep("done")
        welcomeTab = null
        if (Backend.debugConsole())
            console.log("[welcome] closed")
    }
    // From Settings: the welcome again, from the start.
    function showWelcome(w) {
        Store.setWelcomeStep("hello")
        w.panelPage = ""
        welcomeTab = w.currentTab && w.currentTab.isNewTab && !w.currentTab.partner ? w.currentTab : w.newTab("")
    }

    // ---- site apps (SiteApps): windows of one page, without tabs. Links
    // that want a new tab open in a normal window (BrowserWindow.newTab).
    function openSiteApp(id) {
        const open = windows.find(w => w.siteApp && w.siteApp.id === id)
        if (open) {
            open.raise()
            open.requestActivate()
            return open
        }
        const siteApp = SiteApps.app(id)
        return siteApp.id ? siteAppWindow(siteApp, siteApp.url, false) : newWindow([], false)
    }
    // Another window of that app; forRequest: its page comes from a
    // WebEngineNewWindowRequest.
    function siteAppWindow(siteApp, url, forRequest) {
        // A window tells the desktop whose it is when it's made.
        SiteApps.nameWindows(siteApp.id)
        const w = windowComponent.createObject(null, { app: app, privateMode: false, profile: persistentProfile, siteApp: siteApp })
        SiteApps.nameWindows("")
        windows = windows.concat([w])
        w.newTab(url, false, false, forRequest)
        windowActivated(w)
        if (Backend.debugConsole())
            console.log("[siteapps] window of", siteApp.name, url || "(a pop-up)")
        return w
    }
    // A tab in a normal window, for a site app.
    function tabInBrowser(url, background, forRequest) {
        let w = lastNormalWindow
        const t = w ? w.newTab(url, background, false, forRequest) : null
        if (!w)
            w = newWindow([url], false)
        if (Backend.debugConsole())
            console.log("[siteapps] opened in a normal window:", url || "(a request)")
        if (!background) {
            w.raise()
            w.requestActivate()
        }
        return t || w.currentTab
    }

    // Tabs dragged out of their window's tab strip (one, or a group) get a
    // window of their own; the pages move as they are (nothing reloads).
    function moveTabToNewWindow(t, from) { return moveTabsToNewWindow([t], from, null) }
    function moveTabsToNewWindow(moving, from, group) {
        if (moving.length === 0 || from.tabs.length <= moving.length)
            return null
        const w = windowComponent.createObject(null, { app: app, privateMode: from.privateMode, profile: from.profile })
        windows = windows.concat([w])
        const groupIds = {}
        // A group's split views stay as they are.
        const pairs = moving.filter(t => t.partner && !t.onRight && moving.indexOf(t.partner) >= 0)
                            .map(t => ({ left: t, right: t.partner, share: t.share }))
        for (const t of moving) {
            from.detachTab(t)
            w.adoptTab(t)
            if (group)
                w.restoreGroup(t, group, groupIds)
        }
        for (const p of pairs)
            w.pairAgain(p.left, p.right, p.share)
        windowActivated(w)
        w.requestActivate()
        if (Backend.debugConsole())
            console.log("[tabs] moved", moving.map(t => t.url).join(" "), "to a new window; windows:", windows.length)
        return w
    }
    function windowActivated(w) {
        lastActiveWindow = w
        Profiles.used()
        if (w.ordinary)
            lastNormalWindow = w
    }
    // ---- windows closed lately, the last one at the end: { tabs (as
    // sessionTabs), closedTabs, when }. Only for as long as Hermod runs (the
    // windows of the last run, at the start), and never private windows or
    // site apps.
    property var closedWindows: []
    function rememberWindow(w) {
        let tabs = w.sessionTabs(), closed = w.closedTabs
        // It closed with its last tab: that's the one to bring back.
        if (tabs.length === 0 && closed.length > 0) {
            tabs = [closed[closed.length - 1]]
            closed = closed.slice(0, -1)
        }
        if (tabs.length > 0)
            closedWindows = closedWindows.concat([{ tabs: tabs, closedTabs: closed, when: Date.now() }]).slice(-10)
    }
    // from: the window it was asked in. Its tabs open there if it's empty.
    // False if there was nothing left to open.
    function reopenWindow(entry, from) {
        if (closedWindows.indexOf(entry) < 0)
            return false
        closedWindows = closedWindows.filter(x => x !== entry)
        // Pinned tabs a new window has brought back already (newWindow).
        const pinned = [].concat(...windows.filter(x => x.ordinary).map(x => x.tabs.filter(t => t.pinned)))
        const tabs = entry.tabs.filter(s => !s.pinned || !pinned.some(t => t.url === s.url && t.container === (s.container || "")))
        if (tabs.length === 0)
            return false
        const loose = from && from.ordinary ? from.tabs.filter(t => !t.pinned) : []
        const blank = loose.length === 1 && loose[0].isNewTab && loose[0] !== welcomeTab ? loose[0] : null
        const w = openSavedTabs(tabs, blank ? from : null)
        if (blank)
            w.closeTab(blank)
        w.closedTabs = entry.closedTabs.concat(blank ? w.closedTabs : [])
        w.raise()
        w.requestActivate()
        if (Backend.debugConsole())
            console.log("[tabs] reopened a window of", tabs.length, "tabs")
        return true
    }
    function windowClosing(w) {
        if (w.ordinary && !quitting)
            rememberWindow(w)
        const lastNormal = w.ordinary && windows.filter(x => x !== w && x.ordinary).length === 0
        if (pipTab && pipTab.browser === w)
            closePip(false)
        windows = windows.filter(x => x !== w)
        // Its sites may be left now (not while quitting: that's all of them).
        if (!quitting) {
            const profiles = []
            for (const t of w.tabs)
                if (t.profile && profiles.indexOf(t.profile) < 0)
                    profiles.push(t.profile)
            for (const p of profiles)
                Qt.callLater(() => app.forgetLeftSites(p, false))
        }
        // The last normal window's tabs are what "continue where you left
        // off" opens; another window that closes just leaves the session.
        // When Hermod quits, every window was saved before they close.
        if (quitting) {
            // nothing to save
        } else if (lastNormal) {
            sessionTimer.stop()
            Store.saveSession([w.sessionTabs()])
            Sync.setTabs(w.sessionTabs())
        } else if (w.ordinary) {
            saveSessionNow()
        }
        if (lastActiveWindow === w)
            lastActiveWindow = windows.length ? windows[windows.length - 1] : null
        if (lastNormalWindow === w)
            lastNormalWindow = windows.filter(x => x.ordinary).pop() || null
        Qt.callLater(() => w.destroy())
        if (w.privateMode && !windows.some(x => x.privateMode))
            endPrivateSession()
    }
    // Ctrl+Q, the menu, or a signal (Backend.quitRequested): all windows
    // are saved, then Qt closes them one by one and quits.
    property bool quitting: false
    function quit() {
        // Pages with something unsaved are asked first, window by window.
        const ask = list => {
            const w = list.find(x => windows.indexOf(x) >= 0)
            if (w)
                w.askAll(w.tabs, () => ask(list.slice(list.indexOf(w) + 1)))
            else
                quitNow()
        }
        ask(windows)
    }
    // A signal doesn't wait for answers: the computer may be shutting down.
    function quitNow() {
        saveSessionNow()
        quitting = true
        Qt.quit()
    }

    // ---- the open tabs, saved as they change (Store.saveSession), so a
    // crash or power cut doesn't lose them. Pinned tabs come back at every
    // start; private windows and site apps are never saved.
    property var previousSession: []    // read before anything is saved (firstNormalWindow)
    property bool sessionReady: false
    function saveSessionSoon() {
        if (sessionReady)
            sessionTimer.restart()
    }
    function saveSessionNow() {
        sessionTimer.stop()
        const normal = windows.filter(w => w.ordinary)
        if (sessionReady && normal.length > 0) {
            const saved = normal.map(w => w.sessionTabs())
            Store.saveSession(saved)
            Sync.setTabs([].concat(...saved))
        }
    }
    property Timer sessionTimer: Timer {
        interval: 1500
        onTriggered: app.saveSessionNow()
    }
    // Opens saved tabs in w (a new window if null), pinned ones first.
    function openSavedTabs(saved, w) {
        if (!w) {
            w = windowComponent.createObject(null, { app: app, privateMode: false, profile: persistentProfile })
            windows = windows.concat([w])
            windowActivated(w)
        }
        const ordered = saved.filter(t => t.pinned).concat(saved.filter(t => !t.pinned))
        const groupIds = {}    // the groups' saved ids: their ids here
        const splits = {}      // the split views' saved ids: their two tabs
        let active = null
        for (const s of ordered) {
            const t = w.newTab(s.url, true, false, false, s.container || "")
            if (s.pinned)
                w.pinTab(t, true)
            else if (s.group)
                w.restoreGroup(t, s.group, groupIds)
            if (s.active)
                active = t
            if (s.split) {
                const sides = splits[s.split.id] || (splits[s.split.id] = { share: Number(s.split.share) || 0.5 })
                sides[s.split.right ? "right" : "left"] = t
            }
        }
        for (const sides of Object.values(splits))
            w.pairAgain(sides.left, sides.right, sides.share)
        if (w.tabs.length === 0)
            w.newTab("")
        else if (active)
            w.activate(active)
        // Groups that were folded away are again, but not over the open tab.
        for (const s of ordered.filter(s => s.group && s.group.collapsed))
            if (w.currentTab && w.currentTab.group !== groupIds[s.group.id])
                w.changeGroup(groupIds[s.group.id], { collapsed: true })
        return w
    }
    // After a crash, when Hermod starts with a new tab: the tabs that were open.
    function restorePreviousSession() {
        const first = windows.find(w => w.ordinary) || null
        closedWindows = closedWindows.filter(w => w.when > 0)
        previousSession.forEach((saved, i) => {
            const unpinned = saved.filter(t => !t.pinned)
            if (unpinned.length > 0)
                openSavedTabs(unpinned, i === 0 ? first : null)
        })
        if (first) {
            // The empty new tab it started with isn't needed any more.
            const blank = first.tabs.find(t => t.isNewTab && t.url === "")
            if (blank && first.tabs.length > 1)
                first.closeTab(blank)
        }
        saveSessionSoon()
    }
    property Connections quitConnections: Connections {
        target: Qt.application
        function onAboutToQuit() {
            for (const p of app.liveProfiles())
                app.forgetLeftSites(p, true)
            app.keepUnfinishedDownloads()
            if (!app.quitting)
                app.saveSessionNow()
            // Without a normal window the last session, and how it ended,
            // are still the ones before.
            if (app.normalStarted)
                Store.endRun()
        }
    }
    property Connections signalConnections: Connections {
        target: Backend
        function onQuitRequested() { app.quitNow() }
    }

    // ---- sync (Sync, in C++): it's told when something changed here, and
    // tells when something came from another computer.
    property bool syncStoring: false
    function syncChanged(what) {
        if (!syncStoring)
            Sync.changed(what)
    }
    property Connections syncStore: Connections {
        target: Store
        function onBookmarksVersionChanged() { app.syncChanged("items") }
        function onReadingVersionChanged() { app.syncChanged("items") }
        function onHistoryVersionChanged() { app.syncChanged("pages") }
    }
    property Connections syncPasswords: Connections {
        target: Passwords
        function onEdited() {
            if (Sync.info.passwords)
                Sync.changed("items")
        }
    }
    property Connections syncDone: Connections {
        target: Sync
        function onStored(bookmarks, reading, history) {
            app.syncStoring = true
            if (bookmarks)
                Store.bookmarksVersion++
            if (reading)
                Store.readingVersion++
            if (history)
                Store.historyVersion++
            app.syncStoring = false
        }
        function onStoredPasswords(replaced) { Passwords.refresh() }
        function onBegun(problem) {
            if (problem === "")
                app.saveSessionSoon()
        }
    }
    property Connections syncBack: Connections {
        target: Qt.application
        function onStateChanged() {
            if (Qt.application.state === Qt.ApplicationActive)
                Sync.changed("back")
        }
    }

    // ---- pages that see the screen (ShareStrip shows them in every window).
    // followed: ScreenShare tells when it ends. Without a portal (X11) nobody
    // does: then it's taken to last until the page is left.
    property var shares: []          // { id, tab, site, kind, hidden, followed }
    property var allowedShares: ({}) // allowed, and the desktop is still asking which
    function shareAllowed(tab, site, kind) {
        const share = { id: ScreenShare.expect(), tab: tab, site: site, kind: kind, hidden: tab.isPrivate, followed: ScreenShare.desktopAsks }
        if (share.followed)
            allowedShares[share.id] = share
        else
            shares = shares.filter(s => s.tab !== tab).concat([share])
    }
    function stopShare(share) {
        if (share.followed) {
            ScreenShare.stop(share.id)
        } else {
            shares = shares.filter(s => s !== share)
            share.tab.view.reload()
        }
    }
    // Another page in tab, or (closed) the tab goes.
    function shareLeft(tab, closed) {
        if (!shares.some(s => s.tab === tab))
            return
        shares = shares.filter(s => s.tab !== tab || s.followed).map(s => closed && s.tab === tab ? Object.assign({}, s, { tab: null }) : s)
    }
    function showTab(tab) {
        tab.browser.activate(tab)
        if (tab.browser.visibility === Window.Minimized)
            tab.browser.showNormal()
        tab.browser.raise()
        tab.browser.requestActivate()
    }
    property Connections shareConnections: Connections {
        target: ScreenShare
        function onStarted(id) {
            const share = app.allowedShares[id] || { id: id, tab: null, site: "", kind: "screen", hidden: false, followed: true }
            delete app.allowedShares[id]
            app.shares = app.shares.concat([share])
        }
        function onEnded(id) { app.shares = app.shares.filter(s => s.id !== id) }
        function onStuck(id) {
            const share = app.shares.find(s => s.id === id)
            if (share && share.tab)
                share.tab.view.reload()
        }
    }

    // ---- downloads (saved to ~/Downloads)

    function downloadIndex(id) {
        for (let i = 0; i < downloads.count; i++)
            if (downloads.get(i).did === id)
                return i
        return -1
    }
    function downloadStatus(d) {
        switch (d.state) {
        case WebEngineDownloadRequest.DownloadCompleted: return "done"
        case WebEngineDownloadRequest.DownloadCancelled: return "cancelled"
        case WebEngineDownloadRequest.DownloadInterrupted: return "failed"
        }
        return d.isPaused ? "paused" : "progress"
    }
    // Why a download failed, in a few words. Qt's own text is wrong for
    // reasons it has no name for (a site sending less than it said is
    // "canceled by the user").
    function failureText(reason) {
        if (reason === WebEngineDownloadRequest.FileNoSpace)
            return "The disk is full"
        if (reason >= 1 && reason < 20)
            return "The file couldn't be saved"
        if (reason >= 20 && reason < 30)
            return "The connection was lost"
        if (reason === WebEngineDownloadRequest.ServerUnauthorized || reason === WebEngineDownloadRequest.ServerForbidden)
            return "The site refused to send it"
        if (reason >= 30 && reason < 40)
            return "The site stopped sending it"
        if (reason === WebEngineDownloadRequest.Crash)
            return "Hermod's web engine stopped"
        return ""
    }
    function refreshDownloadStats() {
        let active = 0, received = 0, total = 0
        for (let i = 0; i < downloads.count; i++) {
            const e = downloads.get(i)
            if (e.status === "progress" || e.status === "paused") {
                active++
                received += e.received
                total += e.total > 0 ? e.total : e.received
            }
        }
        activeDownloads = active
        downloadProgress = total > 0 ? received / total : 0
    }
    // A file from a site on the scam lists isn't downloaded: the list of
    // downloads says why. Returns whether that's the case.
    function refuseDownload(url, fileName, session) {
        const listed = listedAs(url, session > 0)
        if (listed === "")
            return false
        if (Backend.debugConsole())
            console.log("[scam] refused a download from", Backend.host(url))
        const reason = Backend.siteName(url) + (listed === "malware" ? " is known for harmful downloads" : " is known as a scam")
        downloads.insert(0, downloadEntry({ did: nextDownloadId++, fileName: fileName, status: "failed", reason: reason, session: session || 0 }))
        if (lastActiveWindow)
            lastActiveWindow.showNotice("Didn't download " + fileName + ": " + reason)
        return true
    }
    // An entry of the list, with every role (a ListModel takes the first one's).
    // status: progress, paused, done, failed, cancelled, or cut (stopped when
    // Hermod closed, or a continued one that stopped: DownloadFiles).
    function downloadEntry(e) {
        return Object.assign({ did: 0, fileName: "", dir: "", received: 0, total: 0, status: "progress", reason: "",
                               session: 0, when: Date.now(), url: "", referrer: "", job: 0, asking: false, moveTo: "",
                               note: "" }, e)
    }
    // The folder downloads go to: the one chosen in Settings, if it's there.
    readonly property string downloadFolder: Prefs.values.downloadFolder !== "" ? Prefs.values.downloadFolder : Backend.downloadsDir
    // session: the private session it belongs to, 0 for normal windows.
    function startDownload(d, session) {
        // A picture being kept to read offline that's sent as a file instead.
        if (d.view && d.view.keeper === true) {
            d.cancel()
            return
        }
        if (Backend.debugConsole())
            console.log("[downloads] started", d.downloadFileName)
        if (refuseDownload(d.url.toString(), d.downloadFileName, session)) {
            d.cancel()
            return
        }
        // Another folder than Downloads: if it's gone or can't be written
        // to, Downloads it is, and the notice says so.
        let folderTrouble = ""
        const wanted = Prefs.values.downloadFolder
        if (wanted !== "" && wanted !== d.downloadDirectory) {
            const problem = DownloadFiles.folderProblem(wanted)
            if (problem === "") {
                const path = DownloadFiles.uniquePath(wanted + "/" + d.downloadFileName)
                d.downloadDirectory = wanted
                d.downloadFileName = path.substring(path.lastIndexOf("/") + 1)
            } else {
                folderTrouble = Backend.displayPath(wanted) + (problem === "missing" ? " isn't there" : " can't be written to")
            }
        }
        const id = nextDownloadId++
        d.accept()
        downloadObjects[id] = d
        const referrer = d.view && d.view.url ? d.view.url.toString() : ""
        downloads.insert(0, downloadEntry({
            did: id, fileName: d.downloadFileName, dir: d.downloadDirectory,
            received: Number(d.receivedBytes), total: Number(d.totalBytes),
            session: session || 0, url: d.url.toString(), referrer: referrer, note: folderTrouble
        }))
        // Kept in the list of unfinished ones until it ends, so it can be
        // continued after a restart (never a private window's).
        if (!session)
            Store.noteUnfinished(d.downloadDirectory + "/" + d.downloadFileName, d.url.toString(), Number(d.totalBytes), referrer)
        if (Prefs.values.askWhereToSave)
            askWhereToSave(id)
        const update = function () {
            const i = downloadIndex(id)
            if (i < 0)
                return
            downloads.set(i, {
                fileName: d.downloadFileName, dir: d.downloadDirectory,
                received: Number(d.receivedBytes), total: Number(d.totalBytes),
                status: downloadStatus(d), reason: failureText(d.interruptReason)
            })
            refreshDownloadStats()
        }
        // Done or failed, told once (again if a failed one is resumed and ends).
        // A failed download is interrupted, not finished: it could be resumed.
        let told = false
        const ended = function () {
            const ok = d.state === WebEngineDownloadRequest.DownloadCompleted
            const failed = d.state === WebEngineDownloadRequest.DownloadInterrupted
            if (!ok && !failed) {
                told = false
                return
            }
            if (told)
                return
            told = true
            if (Backend.debugConsole())
                console.log("[downloads]", ok ? "done" : "failed", d.downloadFileName, ok ? "" : d.interruptReason)
            if (ok && !session)
                Store.forgetUnfinished(d.downloadDirectory + "/" + d.downloadFileName)
            // Still waiting to be told where it goes: told once it's there.
            const i = downloadIndex(id)
            if (ok && i >= 0 && downloads.get(i).asking)
                return
            if (ok && i >= 0 && downloads.get(i).moveTo !== "" && !moveFinished(id))
                return
            const e = i >= 0 ? downloads.get(i) : null
            const where = e ? e.dir + "/" + e.fileName : d.downloadDirectory + "/" + d.downloadFileName
            if (ok && lastActiveWindow)
                lastActiveWindow.showNotice("Downloaded " + (e ? e.fileName : d.downloadFileName)
                                            + (e && e.note !== "" ? " to Downloads, because " + e.note : ""))
            // On the desktop when Hermod isn't in front (cancelled ones aren't news).
            const away = !windows.some(w => w.active) || Backend.testGrants().indexOf("download-notifications") >= 0
            if (away)
                Notifier.downloadFinished(where, ok, ok ? "" : failureText(d.interruptReason))
            // The last download of an ended private session lets it go.
            if (endedPrivateSessions.length > 0)
                disposeTimer.restart()
        }
        d.receivedBytesChanged.connect(update)
        d.totalBytesChanged.connect(update)
        d.stateChanged.connect(function () {
            update()
            ended()
        })
        d.isPausedChanged.connect(update)
        d.isFinishedChanged.connect(function () {
            update()
            ended()
        })
        d.stateChanged.connect(function () {
            if (d.state === WebEngineDownloadRequest.DownloadCancelled && !session)
                Store.forgetUnfinished(d.downloadDirectory + "/" + d.downloadFileName)
        })
        refreshDownloadStats()
        if (lastActiveWindow)
            lastActiveWindow.showNotice(folderTrouble !== "" ? folderTrouble + ": downloading " + d.downloadFileName + " to Downloads"
                                                             : "Downloading " + d.downloadFileName)
    }

    // ---- asking where each download goes (Prefs askWhereToSave). The
    // engine wants an answer at once, so it starts in the usual folder and
    // goes where it was asked to when it's done; cancelling the question
    // cancels the download.
    function askWhereToSave(id) {
        const i = downloadIndex(id)
        const host = lastActiveWindow
        if (i < 0 || !host)
            return
        const e = downloads.get(i)
        downloads.setProperty(i, "asking", true)
        const picker = Qt.createComponent("FilePicker.qml").createObject(host.contentItem, {
            title: "Save " + e.fileName, mode: "save", currentName: e.fileName,
            currentFolder: "file://" + e.dir
        })
        picker.accepted.connect(function () {
            const j = downloadIndex(id)
            if (j >= 0) {
                downloads.setProperty(j, "asking", false)
                downloads.setProperty(j, "moveTo", Backend.localPath(picker.selectedFile.toString()))
                if (downloads.get(j).status === "done" && moveFinished(id) && lastActiveWindow)
                    lastActiveWindow.showNotice("Downloaded " + downloads.get(downloadIndex(id)).fileName)
            }
            picker.destroy()
        })
        picker.rejected.connect(function () {
            const j = downloadIndex(id)
            if (j >= 0) {
                downloads.setProperty(j, "asking", false)
                const done = downloads.get(j).status === "done"
                if (done) {
                    // Too late to cancel: it stays in the usual folder.
                    if (lastActiveWindow)
                        lastActiveWindow.showNotice("Downloaded " + downloads.get(j).fileName + " to " + Backend.displayPath(downloads.get(j).dir))
                } else {
                    cancelDownload(id)
                }
            }
            picker.destroy()
        })
        picker.open()
    }
    // A finished download goes where it was asked to. Returns whether it did.
    function moveFinished(id) {
        const i = downloadIndex(id)
        if (i < 0)
            return false
        const e = downloads.get(i)
        const from = e.dir + "/" + e.fileName
        const to = e.moveTo
        downloads.setProperty(i, "moveTo", "")
        if (to === "" || to === from)
            return true
        const trouble = DownloadFiles.move(from, to)
        if (Backend.debugConsole())
            console.log("[downloads] moved", from, "to", to, trouble)
        if (trouble !== "") {
            if (lastActiveWindow)
                lastActiveWindow.showNotice(trouble + ": " + e.fileName + " stays in " + Backend.displayPath(e.dir))
            return true
        }
        downloads.setProperty(i, "dir", to.substring(0, to.lastIndexOf("/")))
        downloads.setProperty(i, "fileName", to.substring(to.lastIndexOf("/") + 1))
        return true
    }

    // ---- downloads that hadn't ended when Hermod closed (or crashed): the
    // engine forgets them and deletes what it had, so keepUnfinished gives
    // that a name of its own first (DownloadFiles.keep), and the next start
    // lists them to continue (DownloadFiles.resume). Continued ones are
    // DownloadFiles' jobs, not the engine's.
    property var downloadJobs: ({})     // DownloadFiles job -> entry's did
    function listUnfinishedDownloads() {
        for (const row of Store.unfinished()) {
            if (downloads.count > 0 && [...Array(downloads.count).keys()].some(k => downloads.get(k).dir + "/" + downloads.get(k).fileName === row.path))
                continue
            const kept = DownloadFiles.kept(row.path)
            const slash = row.path.lastIndexOf("/")
            downloads.append(downloadEntry({
                did: nextDownloadId++, fileName: row.path.substring(slash + 1), dir: row.path.substring(0, slash),
                received: Math.max(0, kept), total: row.total, status: "cut", when: row.started, url: row.url,
                referrer: row.referrer, reason: kept > 0 ? "" : "Nothing was kept of it"
            }))
            if (Backend.debugConsole())
                console.log("[downloads] unfinished:", row.path, "kept:", kept, "of", row.total)
        }
        refreshDownloadStats()
    }
    function keepUnfinishedDownloads() {
        for (let i = 0; i < downloads.count; i++) {
            const e = downloads.get(i)
            if (e.session !== 0)
                continue
            const path = e.dir + "/" + e.fileName
            if (e.job) {
                DownloadFiles.stop(e.job, true)
                Store.updateUnfinished(path, e.received, e.total)
            } else if (e.status === "progress" || e.status === "paused" || (e.status === "failed" && e.url !== "" && downloadObjects[e.did])) {
                const kept = DownloadFiles.keep(path)
                Store.updateUnfinished(path, Math.max(0, kept), e.total)
                if (Backend.debugConsole())
                    console.log("[downloads] kept for next time:", path, kept)
            }
        }
    }
    function continueDownload(i) {
        const e = downloads.get(i)
        const job = DownloadFiles.resume({
            url: e.url, path: e.dir + "/" + e.fileName, total: e.total, referrer: e.referrer,
            userAgent: persistentProfile ? persistentProfile.httpUserAgent : "",
            cookies: persistentProfile ? SiteData.cookieHeader(persistentProfile, e.url) : ""
        })
        downloadJobs[job] = e.did
        downloads.setProperty(i, "job", job)
        downloads.setProperty(i, "status", "progress")
        downloads.setProperty(i, "reason", "")
        refreshDownloadStats()
    }
    property Connections downloadFilesConnections: Connections {
        target: DownloadFiles
        function onProgress(job, received, total) {
            const i = app.downloadIndex(app.downloadJobs[job])
            if (i < 0)
                return
            app.downloads.setProperty(i, "received", Number(received))
            if (total > 0)
                app.downloads.setProperty(i, "total", Number(total))
            app.refreshDownloadStats()
        }
        function onRestarted(job) {
            const i = app.downloadIndex(app.downloadJobs[job])
            if (i >= 0)
                app.downloads.setProperty(i, "reason", "The file had changed on the site, so it's downloading from the start")
        }
        function onFinished(job, path) {
            const i = app.downloadIndex(app.downloadJobs[job])
            delete app.downloadJobs[job]
            if (i < 0)
                return
            const e = app.downloads.get(i)
            Store.forgetUnfinished(e.dir + "/" + e.fileName)
            app.downloads.set(i, { job: 0, status: "done", reason: "", dir: path.substring(0, path.lastIndexOf("/")),
                                   fileName: path.substring(path.lastIndexOf("/") + 1) })
            if (app.lastActiveWindow)
                app.lastActiveWindow.showNotice("Downloaded " + path.substring(path.lastIndexOf("/") + 1))
            if (!app.windows.some(w => w.active))
                Notifier.downloadFinished(path, true, "")
            app.refreshDownloadStats()
        }
        function onFailed(job, reason, kept) {
            const i = app.downloadIndex(app.downloadJobs[job])
            delete app.downloadJobs[job]
            if (i < 0)
                return
            app.downloads.set(i, { job: 0, status: "cut", reason: reason, received: Number(kept) })
            const e = app.downloads.get(i)
            Store.updateUnfinished(e.dir + "/" + e.fileName, Number(kept), e.total)
            app.refreshDownloadStats()
        }
    }

    function pauseDownload(id) {
        const i = downloadIndex(id)
        const e = i >= 0 ? downloads.get(i) : null
        if (e && e.job) {
            DownloadFiles.stop(e.job, true)
            delete downloadJobs[e.job]
            downloads.set(i, { job: 0, status: "cut", reason: "", received: Math.max(0, DownloadFiles.kept(e.dir + "/" + e.fileName)) })
            Store.updateUnfinished(e.dir + "/" + e.fileName, downloads.get(i).received, e.total)
            refreshDownloadStats()
        } else if (downloadObjects[id]) {
            downloadObjects[id].pause()
        }
    }
    function resumeDownload(id) {
        const i = downloadIndex(id)
        if (i >= 0 && downloads.get(i).status === "cut")
            continueDownload(i)
        else if (downloadObjects[id])
            downloadObjects[id].resume()
    }
    function cancelDownload(id) {
        const i = downloadIndex(id)
        const e = i >= 0 ? downloads.get(i) : null
        if (e && (e.job || e.status === "cut")) {
            if (e.job) {
                DownloadFiles.stop(e.job, false)
                delete downloadJobs[e.job]
            }
            DownloadFiles.forget(e.dir + "/" + e.fileName)
            Store.forgetUnfinished(e.dir + "/" + e.fileName)
            downloads.set(i, { job: 0, status: "cancelled", reason: "" })
            refreshDownloadStats()
        } else if (downloadObjects[id]) {
            downloadObjects[id].cancel()
        }
    }
    // since: those started at or after it (ms since 1970); 0 for all.
    function clearFinishedDownloads(since) {
        let count = 0
        for (let i = downloads.count - 1; i >= 0; i--) {
            const e = downloads.get(i)
            if (e.status !== "progress" && e.status !== "paused" && e.status !== "cut" && e.when >= (since || 0)) {
                delete downloadObjects[e.did]
                downloads.remove(i)
                count++
            }
        }
        refreshDownloadStats()
        return count
    }

    // ---- clearing browsing data (ClearDataView): what is { history,
    // downloads, cookies, cache }, since a time in ms since 1970 (0: all of
    // it). Returns what was done, in words.
    function clearData(since, what) {
        const done = []
        const several = (n, one, many) => n === 0 ? "no " + many : n === 1 ? "1 " + one : n + " " + many
        let trouble = ""
        if (what.history) {
            done.push(several(Store.clearHistory(since), "page", "pages"))
            for (const w of windows)
                w.closedTabs = since > 0 ? w.closedTabs.filter(e => Store.inHistory(e.url)) : []
            const kept = list => list.filter(e => Store.inHistory(e.url))
            closedWindows = since > 0 ? closedWindows.map(w => ({ tabs: kept(w.tabs), closedTabs: kept(w.closedTabs), when: w.when }))
                                                     .filter(w => w.tabs.length > 0) : []
        }
        if (what.downloads)
            done.push(several(clearFinishedDownloads(since), "download", "downloads"))
        // The colours' too.
        const profiles = [persistentProfile].concat(containers.map(c => containerProfile(c.id)))
        if (what.cookies) {
            let count = 0
            for (const p of profiles) {
                const n = SiteData.clearCookiesSince(p, since)
                if (n < 0)
                    count = -1
                else if (count >= 0)
                    count += n
            }
            if (count >= 0)
                done.push(several(count, "cookie", "cookies"))
            else
                trouble = " Hermod couldn't tell which cookies are that new, so it left some. Choose Everything to clear them."
        }
        if (what.cache) {
            for (const p of profiles)
                p.clearHttpCache()
            done.push("the cached files")
        }
        const last = done.pop()
        return (last === undefined ? "" : "Cleared: " + (done.length > 0 ? done.join(", ") + " and " : "") + last + ".") + trouble
    }
    function formatBytes(n) {
        if (n < 1024) return n + " B"
        if (n < 1024 * 1024) return (n / 1024).toFixed(0) + " KB"
        if (n < 1024 * 1024 * 1024) return (n / 1024 / 1024).toFixed(1) + " MB"
        return (n / 1024 / 1024 / 1024).toFixed(2) + " GB"
    }

    // ---- links from outside ("valkyrie-browser URL" while Hermod is open)

    property Connections backendConnections: Connections {
        target: Backend
        function onOpenRequested(urls, mode) {
            if (mode === "private") {
                app.newWindow(urls, true)
                return
            }
            if (mode === "app") {
                app.openSiteApp(urls[0] || "")
                return
            }
            const w = mode === "window" ? null : app.lastNormalWindow
            if (!w) {
                app.newWindow(urls, false)
                return
            }
            if (urls.length > 0)
                for (let i = 0; i < urls.length; i++)
                    w.newTab(urls[i], i > 0)
            else
                w.newTab("")
            w.raise()
            w.requestActivate()
        }
    }

    // Encrypted DNS, for every page (SecureDns). The engine only uses a
    // provider it may fall back from after checking it, and it does that
    // some 5 seconds after it has started: what's opened until then would go
    // to the network's own DNS. So until then it has no choice (dnsStarting),
    // unless the provider doesn't answer, or a page's name isn't found.
    property bool dnsStarting: true
    readonly property bool dnsHeld: dnsStarting && Prefs.values.secureDns !== "" && !Prefs.values.secureDnsStrict
    function applySecureDns() {
        const v = Prefs.values
        const works = SecureDns.use(v.secureDns, v.secureDnsCustom, v.secureDnsStrict || dnsStarting)
        if (Backend.debugConsole())
            console.log("[dns]", v.secureDns || "the network's own", v.secureDns && (v.secureDnsStrict || dnsStarting) ? "only" : "", works ? "" : "refused")
    }
    function dnsStarted() {
        if (!dnsStarting)
            return
        dnsStarting = false
        applySecureDns()
    }
    function checkSecureDns() { SecureDns.check(Prefs.values.secureDns, Prefs.values.secureDnsCustom) }
    readonly property Timer dnsSoon: Timer {
        interval: 7000
        running: true
        onTriggered: app.dnsStarted()
    }
    readonly property Connections dnsAnswer: Connections {
        target: SecureDns
        function onStateChanged() {
            if (Backend.debugConsole())
                console.log("[dns] the provider:", SecureDns.state || "not asked")
            if (SecureDns.state === "silent")
                app.dnsStarted()
        }
    }
    readonly property Connections dnsChanges: Connections {
        target: Prefs.values
        function onSecureDnsChanged() { app.applySecureDns(); app.checkSecureDns() }
        function onSecureDnsCustomChanged() { app.applySecureDns(); app.checkSecureDns() }
        function onSecureDnsStrictChanged() { app.applySecureDns() }
    }

    Component.onCompleted: {
        Store.db()      // makes the database, if there's none yet
        Sync.open()
        SpellCheck.refresh()
        applySecureDns()
        if (dnsHeld)
            checkSecureDns()
        applyPrivacySettings()
        persistentProfile = setUpProfile(persistentPrototype.instance())
        AdBlock.attach(persistentProfile)
        setUpExtensions()
        removeGoneContainers()
        Qt.callLater(cleanOffline)
        loadForgetState()
        startAfterWipes = true
        startWait.start()
        forgetLeftSites(persistentProfile, true)
        // The colours' sites too (their profiles are made for it).
        if (Prefs.values.forgetSites !== "off")
            for (const c of containers)
                forgetLeftSites(containerProfile(c.id), true)
    }
    function startWindows() {
        if (!startAfterWipes)
            return
        startAfterWipes = false
        startWait.stop()
        if (Backend.debugConsole() && forgetState.wipe[persistentProfile.storageName] && forgetState.wipe[persistentProfile.storageName].length > 0)
            console.log("[forget] the windows didn't wait any longer for", JSON.stringify(forgetState.wipe))
        if (windows.length > 0)
            return // a link from another program opened one meanwhile
        if (startupMode === "app")
            openSiteApp(startupUrls[0] || "")
        else
            newWindow(startupUrls, startupMode === "private")
    }
}
