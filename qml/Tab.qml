// One tab: the web page, with the new-tab page, permission prompts, the
// certificate warning and the link preview drawn over it.
import QtQuick
import QtQuick.Layouts
import QtWebChannel
import QtWebEngine
import Hermod

Item {
    id: tab

    property var browser
    property var profile
    property string initialUrl: ""
    property string hoveredLink: ""
    property bool crashed: false
    property alias view: web
    // Pinned: small, at the left of the tab strip, reopened at every start.
    property bool pinned: false
    // The tab group it's in (an id in BrowserWindow.groups), or 0.
    property int group: 0
    // Its colour (Main.containers; its profile is that colour's), "" none.
    property string container: ""
    readonly property var containerInfo: browser && container !== "" ? browser.app.containerOf(container) : null
    // Made for a page's pop-up (it stays in the colour it's opened in).
    property bool popup: false
    // For Google's sign-in (SignInBar): the page whose link or pop-up this tab
    // is, whether it's a pop-up window of that page, and the last page here
    // that wasn't Google's sign-in. A pop-up is often on a go-between page
    // first, so its opener counts more.
    property string openedFrom: ""
    property bool dialog: false
    property var openerTab: null
    property string lastSite: ""
    readonly property string signInFrom: dialog && openedFrom !== "" ? openedFrom : lastSite !== "" ? lastSite : openedFrom
    // ---- leaving: a page may have something unsaved and ask to stay (its
    // beforeunload). A crashed or unloaded one can't be asked, and a paused
    // one is only woken for it if text was typed in it.
    readonly property bool mayObject: !isNewTab && everLoaded && !crashed && (!asleep || keepLoaded)
    property var mayGo: null    // called when the page may go
    function askToLeave(done) {
        if (!mayObject) {
            done()
            return
        }
        // Asked already, and not answered yet (the shortcut held down, say).
        if (mayGo) {
            mayGo = done
            if (pageDialog.active)
                browser.activate(tab)
            return
        }
        // Whatever else it was asking doesn't matter any more.
        pageDialog.answer(false)
        if (asleep)
            web.lifecycleState = WebEngineView.LifecycleState.Active
        mayGo = done
        noAnswer.restart()
        web.triggerWebAction(WebEngineView.RequestClose)
    }
    function pageMayClose() {
        if (mayGo)
            maybeGo()
        else
            browser.closedItself(tab)
    }
    function maybeGo() {
        const done = mayGo
        mayGo = null
        noAnswer.stop()
        if (done)
            done()
    }
    // A page that hangs doesn't keep its tab open.
    Timer {
        id: noAnswer
        interval: 1500
        onTriggered: tab.maybeGo()
    }

    // Whether it has shown a page (a tab that hasn't goes when its page moves
    // to a colour: BrowserWindow.reopenInContainer).
    property bool everLoaded: false

    readonly property string url: web.url.toString()
    readonly property bool isNewTab: url === ""
    readonly property bool isPrivate: profile ? profile.offTheRecord : false
    // The http:// address held back by HTTPS-only mode while its warning shows.
    // Or the one on a scam list.
    readonly property string blockedUrl: scamWarning.visible ? scamWarning.address : httpsWarning.visible ? httpsWarning.insecureUrl : ""
    readonly property string title: blockedUrl !== "" ? Backend.siteName(blockedUrl)
                                  : isNewTab ? (isPrivate ? "Private tab" : "New tab")
                                  : (web.title !== "" ? web.title : Backend.displayUrl(url))

    // ---- split view (BrowserWindow.pair): the tab shown beside this one,
    // which side this one is on, and the left side's share of the width (the
    // same in both). A page in full screen has all of the window.
    property var partner: null
    property bool onRight: false
    property real share: 0.5
    readonly property var splitView: partner && browser ? browser.splitView : null
    readonly property bool halved: !!splitView && !(browser.pageFullScreen && browser.currentTab === tab)
    readonly property real leftWidth: halved ? splitView.leftWidth(share) : 0
    readonly property real inset: halved ? splitView.frame : 0
    x: halved && onRight ? leftWidth + splitView.gap + inset : inset
    y: inset
    width: !parent ? 0 : !halved ? parent.width : (onRight ? parent.width - leftWidth - splitView.gap : leftWidth) - 2 * inset
    height: !parent ? 0 : parent.height - 2 * inset
    z: browser && browser.currentTab === tab ? 1 : 0
    visible: false
    onPartnerChanged: sessionChanged()
    onShareChanged: sessionChanged()

    // The open tabs are saved as they change (Main.saveSessionSoon).
    function sessionChanged() {
        if (!isPrivate && browser)
            browser.app.saveSessionSoon()
    }
    onUrlChanged: {
        sessionChanged()
        if (/^https?:/i.test(url) && Backend.host(url) !== "accounts.google.com")
            lastSite = url
    }
    onTitleChanged: sessionChanged()
    onPinnedChanged: sessionChanged()
    onGroupChanged: sessionChanged()
    onContainerChanged: sessionChanged()

    // ---- dark mode for websites, only where the user chose it
    // (Prefs.values.darkWebsites, Store.isDark): Chromium darkens the page.
    readonly property bool darkMode: {
        Store.darkVersion
        return !isNewTab && Store.isDark(Backend.host(url), isPrivate, Prefs.values.darkWebsites === "all")
    }
    onDarkModeChanged: if (Backend.debugConsole()) console.log("[dark]", url, darkMode ? "on" : "off")
    function setDarkMode(on) {
        if (!isNewTab)
            Store.setDark(Backend.host(url), on, isPrivate, Prefs.values.darkWebsites === "all")
    }

    // ---- reader view (ReaderView): the page's article alone. readerable:
    // Readability thinks the page has one (the address bar shows a button).
    property bool readerable: false
    property bool readerOpen: false
    property var readerItem: null
    readonly property var readerView: readerItem ? readerItem.view : null
    // Made and destroyed by hand: a Loader takes a view's context away before
    // the view, and an answer its page gives in between (runJavaScript)
    // crashes the engine.
    onReaderOpenChanged: {
        // What's read aloud is covered now, or gone.
        browser.app.reader.left(tab, !readerOpen)
        const old = readerItem
        readerItem = readerOpen ? readerComponent.createObject(readerPlace, { owner: tab, html: readerHtml, baseUrl: readerBase,
                                                                              keptAt: readerKept, unreachable: readerUnreachable }) : null
        if (old) {
            old.visible = false
            old.destroy()
        }
    }
    property bool readerWanted: false   // open it once the page has loaded
    property string readerHtml: ""
    property string readerBase: ""
    // The page the reader is of (readerBase is the address it's shown at).
    property string readerFor: ""
    // A copy kept to read offline (Offline): when it was kept, and whether
    // it's shown because the page can't be reached.
    property real readerKept: 0
    property bool readerUnreachable: false
    property bool keptWanted: false     // show the kept copy once the page has loaded or failed
    // Asked in a world of our own, apart from the page's scripts.
    function checkReaderable() {
        if (isNewTab || web.loading || !/^(https?|file):/.test(url)) {
            readerable = false
            return
        }
        const at = url
        web.runJavaScript(Backend.readerScript("readerable") + "\n;isProbablyReaderable(document)",
                          WebEngineScript.ApplicationWorld, function (result) {
            if (tab.url === at)
                tab.readerable = result === true
        })
    }
    function openReader() {
        if (isNewTab || !/^(https?|file):/.test(url))
            return
        const at = url
        web.runJavaScript(Backend.readerScript("readability") + browser.app.readerCall, WebEngineScript.ApplicationWorld, function (article) {
            if (tab.url !== at)
                return
            if (!article) {
                tab.browser.showNotice("Reader view found no article on this page")
                return
            }
            article.url = at
            const html = Backend.readerPage(article, tab.browser.app.readerLook())
            if (html === "") {
                tab.browser.showNotice("This page is too long for reader view")
                return
            }
            tab.readerHtml = html
            tab.readerBase = at
            tab.readerFor = at
            tab.readerKept = 0
            tab.readerUnreachable = false
            tab.readerOpen = true
            if (Backend.debugConsole())
                console.log("[reader] open", at, article.words, "words")
        })
    }
    // The copy of url kept to read offline, in reader view; unreachable: the
    // page couldn't be loaded.
    function openKept(at, unreachable) {
        const address = Offline.show(at, browser.app.readerLook())
        if (address === "")
            return false
        readerOpen = false
        readerHtml = ""
        readerBase = address
        readerFor = at
        readerKept = Offline.status(at).at || 0
        readerUnreachable = unreachable
        readerOpen = true
        if (Backend.debugConsole())
            console.log("[offline] showing the kept copy of", at, unreachable ? "(can't be reached)" : "")
        return true
    }
    function closeReader() {
        if (!readerOpen)
            return
        readerOpen = false
        readerHtml = ""
        web.forceActiveFocus()
    }
    function toggleReader() {
        if (readerOpen)
            closeReader()
        else
            openReader()
    }
    // A link clicked in reader view: the tab goes there.
    function leaveReader(link) {
        closeReader()
        web.url = link
    }
    Timer {
        id: readerCheck
        interval: 700
        onTriggered: {
            tab.checkReaderable()
            tab.checkVideo()
            translatePage.arrived()
        }
    }

    // ---- translating the page, on this computer
    readonly property alias translation: translatePage
    TranslatePage {
        id: translatePage
        tab: tab
    }

    // ---- sound: muted by the user, or quiet because the page hasn't been
    // pressed yet (AutoplayGuard, which also keeps videos from starting).
    property bool muted: false
    readonly property alias autoplay: autoplayGuard
    AutoplayGuard {
        id: autoplayGuard
        tab: tab
    }

    // ---- picture-in-picture (Main.openPip, PipWindow): while it lasts, this
    // tab's live page is in the little window, and a note is in its place.
    // hasVideo: the page has one worth it (the address bar shows a button).
    property bool hasVideo: false
    readonly property bool inPip: !!browser && browser.app.pipTab === tab
    readonly property alias pip: pipPage
    onInPipChanged: hiddenSince = visible ? 0 : Date.now()
    PipPage {
        id: pipPage
        view: web
    }
    // Looked for once the page has loaded and when it starts making sound.
    function checkVideo() {
        if (isNewTab || inPip || asleep || !/^(https?|file):/.test(url)) {
            hasVideo = hasVideo && inPip
            return
        }
        const at = url
        pipPage.find("", function (found) {
            if (tab.url !== at || tab.inPip)
                return
            tab.hasVideo = !!found && found.offer
            if (Backend.debugConsole() && found)
                console.log("[pip] a video on", at, found.offer ? "" : "(decoration)")
        })
    }
    function pageFrame() { return pageHolder }

    // ---- a picture of the page for its tab's hover card, taken now and then
    // while the tab shows (one out of sight isn't drawn). Kept in memory.
    property var thumbnail: null   // the ItemGrabResult, which keeps its url working
    readonly property url thumbnailUrl: thumbnail ? thumbnail.url : ""
    function captureThumbnail() {
        // Windows being made or closed have no picture.
        if (!browser || !browser.visible)
            return
        if (!visible || isNewTab || inPip || crashed || width < 50 || height < 50 || !Prefs.values.tabPreviews)
            return
        tab.grabToImage(function (result) { tab.thumbnail = result }, Qt.size(360, Math.round(360 * height / width)))
    }
    Timer {
        id: thumbnailSoon
        interval: 1200
        onTriggered: tab.captureThumbnail()
    }
    Timer {
        interval: 15000
        repeat: true
        running: tab.visible && !tab.isNewTab && Prefs.values.tabPreviews
        onTriggered: tab.captureThumbnail()
    }
    onIsNewTabChanged: if (isNewTab) thumbnail = null

    // ---- Global Privacy Control (Prefs.values.gpc): pages see
    // navigator.globalPrivacyControl; the Sec-GPC header is AdBlock's.
    function applyGpc() {
        const scripts = web.userScripts
        for (const old of scripts.find("hermod-gpc"))
            scripts.remove(old)
        if (!Prefs.values.gpc)
            return
        const script = WebEngine.script()
        script.name = "hermod-gpc"
        script.sourceCode = "Object.defineProperty(Navigator.prototype, 'globalPrivacyControl', "
                + "{ get: () => true, configurable: true, enumerable: true });"
        script.injectionPoint = WebEngineScript.DocumentCreation
        script.worldId = WebEngineScript.MainWorld
        script.runsOnSubFrames = true
        scripts.insert(script)
    }
    Connections {
        target: Prefs.values
        function onGpcChanged() { tab.applyGpc() }
    }

    // ---- saved passwords (Passwords). The page's side is data/passwords.js,
    // in a world of its own the page can't reach; it talks over Qt
    // WebChannel. Private windows fill in saved logins but never save any.
    property bool loginForm: false      // the page has one
    property bool newPassword: false    // it has a field for a new one
    property bool inPassword: false     // the keyboard is in a password field
    property bool ownPassword: false    // "Choose my own": not offered again on this page
    property var pageSuggestions: []    // the ids of those taken on this page
    property var keptLogin: null        // saved with a suggestion: { id, origin, password, at }
    property var userStep: null         // a name sent by itself: { origin, username, at }
    property var unsureLogin: null      // sent by a button: asked about if the page goes on
    readonly property var logins: {
        Passwords.version
        return loginForm ? Passwords.loginsFor(url) : []
    }
    // Made up for this site and never seen being sent.
    readonly property var suggestions: {
        Passwords.version
        return loginForm ? Passwords.suggestions(url) : []
    }
    readonly property bool suggests: Prefs.values.savePasswords && Prefs.values.suggestPasswords
    // What the key in the address bar is there for.
    readonly property bool hasPasswords: logins.length > 0 || suggestions.length > 0 || (newPassword && suggests)
    function applyPasswordScript() {
        const source = Backend.passwordScript()
        if (source === "")
            return
        const script = WebEngine.script()
        script.name = "hermod-passwords"
        script.sourceCode = source
        script.injectionPoint = WebEngineScript.DocumentCreation
        script.worldId = WebEngineScript.ApplicationWorld
        script.runsOnSubFrames = false
        web.userScripts.insert(script)
    }
    function passwordLog(what) {
        // Never the name or password themselves.
        if (Backend.debugConsole())
            console.log("[passwords]", what)
    }
    function loginSent(d) {
        if (isPrivate || !Prefs.values.savePasswords)
            return
        const origin = Passwords.originOf(url)
        const step = userStep && userStep.origin === origin && Date.now() - userStep.at < 600000 ? userStep.username : ""
        const login = { url: url, username: d.username || step, password: d.password, at: Date.now(), others: pageSuggestions }
        passwordLog("login sent, " + (d.sure ? "by a form" : "by a button") + (login.username === "" ? ", no name" : ""))
        unsureLogin = d.sure ? null : login
        if (d.sure)
            askToSave(login)
    }
    // The page went on after a button was pressed: it was a login.
    function settleLogin() {
        const login = unsureLogin
        unsureLogin = null
        if (login && Date.now() - login.at < 20000)
            askToSave(login)
    }
    function askToSave(login) {
        // Later: comparing with the saved one may wait for the keyring.
        Qt.callLater(() => {
            const o = Passwords.offer(login.url, login.username, login.password)
            passwordLog("offer: " + (o.action || "nothing") + (o.suggested ? ", suggested" : ""))
            if (o.action === "save" && (o.suggested || sameSignUp(login))) {
                keepLogin(login, o.suggested)
                return
            }
            if (o.action === "update")
                login.username = o.username
            if (o.action !== "")
                passwordBar.ask(login, o.action)
        })
    }
    // ---- made-up passwords (NewPasswordCard)

    // One the user took was sent with a new login: they've said yes already.
    function keepLogin(login, suggested) {
        if (suggested) {
            const id = Passwords.save(login.url, login.username, login.password)
            if (id > 0) {
                keptLogin = { id: id, origin: Passwords.originOf(login.url), password: login.password, at: Date.now() }
                // Others tried in the same form before it.
                login.others.forEach(other => Passwords.dropSuggestion(other))
                pageSuggestions = pageSuggestions.filter(other => !login.others.includes(other))
                browser.showNotice("Password saved", "", null, true)
            } else
                browser.showNotice("The password wasn't saved. " + Passwords.problem)
        } else if (Passwords.edit(keptLogin.id, login.username, ""))
            browser.showNotice("Password saved", "", null, true)
    }
    // Sent again with another name, because the first was taken: one login.
    function sameSignUp(login) {
        return keptLogin !== null && keptLogin.password === login.password && keptLogin.origin === Passwords.originOf(login.url)
            && Date.now() - keptLogin.at < 600000
    }
    // field: what the page says about it (data/passwords.js); asked: the
    // user asked for one, so there's an answer either way.
    function offerPassword(field, asked) {
        if (!asked && (!suggests || ownPassword || (!isPrivate && Passwords.isNever(url))))
            return
        const none = () => {
            passwordLog("no password fits")
            if (asked)
                browser.showNotice("This page's rules leave no room for a strong password")
        }
        const made = Passwords.makeUp({ min: field.min, max: field.max, rules: field.rules })
        if (made.length === 0) {
            none()
            return
        }
        const why = isPrivate ? "A private window saves nothing."
                  : !Prefs.values.savePasswords ? "Saving passwords is turned off."
                  : Passwords.isNever(url) ? "Passwords are never saved for this site." : ""
        const z = web.zoomFactor, p = web.mapToItem(tab, field.x * z, field.y * z)
        const place = { x: p.x, y: p.y, width: field.width * z, height: field.height * z, page: field }
        const show = password => {
            passwordLog("offered a new one" + (why ? ", not kept" : ""))
            newPasswordCard.show(password, place, why)
        }
        if (!field.pattern) {
            show(made[0])
            return
        }
        const at = url
        web.runJavaScript("window.__hermodPasswords.fitting(" + JSON.stringify(made) + ")", WebEngineScript.ApplicationWorld, n => {
            if (tab.url !== at)
                return
            if (n >= 0)
                show(made[n])
            else
                none()
        })
    }
    function askForPassword() {
        web.runJavaScript("window.__hermodPasswords ? window.__hermodPasswords.askNew() : null", WebEngineScript.ApplicationWorld, field => {
            if (field)
                offerPassword(field, true)
            else
                browser.showNotice("There's no password field here")
        })
    }
    function usePassword() {
        const password = newPasswordCard.password, kept = newPasswordCard.unkept === ""
        const origin = Passwords.originOf(url)
        let id = 0
        newPasswordCard.close()
        if (kept) {
            id = Passwords.keepSuggestion(url, newPasswordCard.field.page.username, password)
            if (id === 0) {
                browser.showNotice("Not filled in, because it can't be saved. " + Passwords.problem)
                return
            }
            pageSuggestions = pageSuggestions.concat(id)
        }
        web.runJavaScript("window.__hermodPasswords ? window.__hermodPasswords.fillNew(" + JSON.stringify(origin) + ", " + JSON.stringify(password)
                          + ") : 'no script'", WebEngineScript.ApplicationWorld, result => {
            passwordLog("new one: " + result)
            if (result === "filled")
                return
            if (id > 0) {
                Passwords.dropSuggestion(id)
                pageSuggestions = pageSuggestions.filter(other => other !== id)
            }
            browser.showNotice(result === "changed" ? "This page changes what's filled in, so choose a password yourself"
                                                    : "There's no password field here any more")
        })
    }
    // Another page, or another part of it.
    function leftPasswords() {
        newPasswordCard.close()
        ownPassword = false
        pageSuggestions = []
    }

    // The saved logins for this page, at x, y in the window: picking one
    // fills it in.
    function showLogins(x, y) {
        const items = logins.map(l => ({ text: (l.username || "No username") + (l.exact ? "" : " · " + l.site), icon: "key",
                                         action: () => fillLogin(l.id) }))
        for (const one of suggestions)
            items.push({ text: (one.username ? one.username + " · " : "") + "suggested " + new Date(one.created).toLocaleDateString(Qt.locale(), Locale.ShortFormat),
                         icon: "key", action: () => fillIn(one.username, Passwords.suggestion(one.id), 0) })
        if (items.length > 0)
            items.push({ separator: true })
        if (suggests)
            items.push({ text: "Suggest a strong password", icon: "plus", action: () => askForPassword() })
        items.push({ text: "Saved passwords", icon: "sliders", action: () => browser.panelPage = "passwords" })
        browser.showMenu(x, y, items)
    }
    function fillLogin(id) {
        const login = Passwords.loginsFor(url).find(l => l.id === id)
        if (login)
            fillIn(login.username, Passwords.password(id), id)
    }
    // id: the saved login it is, or 0.
    function fillIn(username, password, id) {
        const origin = Passwords.originOf(url)
        if (password === "") {
            browser.showNotice(Passwords.problem)
            return
        }
        web.runJavaScript("window.__hermodPasswords ? window.__hermodPasswords.fill("
                          + [origin, username, password].map(s => JSON.stringify(s)).join(", ") + ") : 'no script'",
                          WebEngineScript.ApplicationWorld, function (result) {
            passwordLog("fill: " + result)
            if (result === "filled" || result === "username") {
                // A private window leaves no trace, not even that.
                if (!isPrivate && id > 0)
                    Passwords.markUsed(id)
            } else
                browser.showNotice("There's no login form to fill in here")
        })
    }
    QtObject {
        id: passwordBridge
        WebChannel.id: "hermodPasswords"
        function formsFound(json) {
            const found = JSON.parse(json)
            tab.loginForm = found.login === true
            tab.newPassword = found.fresh === true
        }
        function newField(json) { tab.offerPassword(JSON.parse(json), false) }
        function fieldLeft(json) { newPasswordCard.close() }
        function passwordFocus(json) { tab.inPassword = JSON.parse(json).password === true }
        function candidate(json) { tab.loginSent(JSON.parse(json)) }
        function settled(json) { tab.settleLogin() }
        function usernameStep(json) {
            if (!tab.isPrivate)
                tab.userStep = { origin: Passwords.originOf(tab.url), username: JSON.parse(json).username, at: Date.now() }
        }
        function fieldClicked(json) {
            if (tab.logins.length === 0 && tab.suggestions.length === 0)
                return
            const box = JSON.parse(json), z = web.zoomFactor
            const p = web.mapToItem(null, box.x * z, (box.y + box.height) * z + 4)
            tab.showLogins(p.x, p.y)
        }
    }
    WebChannel {
        id: passwordChannel
        registeredObjects: [passwordBridge]
    }

    // ---- media keys and the desktop's media controls (Main.mediaStarted):
    // a script in the page's own world notes the page's media session
    // handlers (next track, ...) so they can be called, and tells what plays.
    readonly property string mediaScript: "(function () {"
        + "if (window.__hermodMedia || typeof MediaSession === 'undefined') return;"
        + "const handlers = Object.create(null);"
        + "const set = MediaSession.prototype.setActionHandler;"
        + "MediaSession.prototype.setActionHandler = function (action, handler) {"
        + "  handlers[action] = typeof handler === 'function' ? handler : null; return set.call(this, action, handler); };"
        + "const media = () => Array.from(document.querySelectorAll('video, audio')).filter(m => m.currentSrc || m.srcObject);"
        + "const current = () => { const list = media();"
        + "  return list.find(m => !m.paused && !m.ended) || list.find(m => m.currentTime > 0) || list[0] || null; };"
        + "const art = md => { let best = '', size = -1;"
        + "  for (const a of (md && md.artwork) || []) { const s = parseInt(String(a.sizes || '0').split('x')[0]) || 0;"
        + "    if (s > size) { size = s; best = a.src; } } return best; };"
        + "const call = (name, details) => { const h = handlers[name]; if (!h) return false;"
        + "  try { h(Object.assign({ action: name }, details || {})); } catch (e) {} return true; };"
        + "const playing = m => m ? !m.paused && !m.ended : navigator.mediaSession.playbackState === 'playing';"
        + "const api = {"
        + "  state() { const m = current(); const md = navigator.mediaSession.metadata;"
        + "    return JSON.stringify({ hasMedia: !!m || !!md, playing: playing(m),"
        + "      position: m ? m.currentTime : 0, duration: m && isFinite(m.duration) ? m.duration : 0,"
        + "      title: md ? md.title : '', artist: md ? md.artist : '', album: md ? md.album : '', art: art(md),"
        + "      canNext: !!handlers.nexttrack, canPrevious: !!handlers.previoustrack }); },"
        + "  act(action, value) { const m = current();"
        + "    switch (action) {"
        + "    case 'playpause': return api.act(playing(m) ? 'pause' : 'play');"
        + "    case 'play': return call('play') || (m ? (m.play().catch(() => {}), true) : false);"
        + "    case 'pause': return call('pause') || (m ? (m.pause(), true) : false);"
        + "    case 'stop': return call('stop') || (m ? (m.pause(), true) : false);"
        + "    case 'next': return call('nexttrack');"
        + "    case 'previous': return call('previoustrack');"
        + "    case 'seekto': return call('seekto', { seekTime: value }) || (m ? (m.currentTime = value, true) : false);"
        + "    } return false; } };"
        + "Object.defineProperty(window, '__hermodMedia', { value: Object.freeze(api) });"
        + "})();"
    // For swiping back and forward (BrowserWindow): when the page itself took
    // a sideways wheel movement (a map, a slider), it keeps it.
    function applySwipeScript() {
        const script = WebEngine.script()
        script.name = "hermod-swipe"
        script.sourceCode = "window.addEventListener('wheel', function (e) {"
            + " if (Math.abs(e.deltaX) <= Math.abs(e.deltaY)) return;"
            + " setTimeout(function () { if (e.defaultPrevented) window.__hermodWheelPrevented = performance.now(); }, 0);"
            + "}, { capture: true, passive: true });"
        script.injectionPoint = WebEngineScript.DocumentCreation
        script.worldId = WebEngineScript.ApplicationWorld
        script.runsOnSubFrames = false
        web.userScripts.insert(script)
    }
    function applyMediaScript() {
        if (isPrivate)
            return
        const script = WebEngine.script()
        script.name = "hermod-media"
        script.sourceCode = mediaScript
        script.injectionPoint = WebEngineScript.DocumentCreation
        script.worldId = WebEngineScript.MainWorld
        script.runsOnSubFrames = false
        web.userScripts.insert(script)
    }
    Connections {
        target: web
        function onRecentlyAudibleChanged() {
            if (web.recentlyAudible && tab.browser) {
                tab.browser.app.mediaStarted(tab)
                tab.checkVideo()
            }
        }
    }

    // ---- sleeping: a tab out of sight for a while is frozen (its scripts
    // pause), and later unloaded (it reloads when shown again).

    // When the tab went out of sight (ms), or 0 while it shows.
    property real hiddenSince: Date.now()
    readonly property bool asleep: web.lifecycleState !== WebEngineView.LifecycleState.Active
    // The page held text typed but not sent when it was paused: it is never
    // unloaded, which would lose it.
    property bool keepLoaded: false
    readonly property string unsentTextCheck: "(function () {"
        + "for (const f of document.querySelectorAll('textarea, input')) {"
        + "  if (f.type === 'hidden') continue;"
        + "  if (f.type === 'checkbox' || f.type === 'radio' ? f.checked !== f.defaultChecked : f.value !== f.defaultValue) return true; }"
        + "for (const s of document.querySelectorAll('select'))"
        + "  for (const o of s.options) if (o.selected !== o.defaultSelected) return true;"
        + "const a = document.activeElement;"
        + "return !!(a && a.isContentEditable && a.textContent.trim() !== ''); })()"
    onVisibleChanged: {
        hiddenSince = visible ? 0 : Date.now()
        keepLoaded = false
        // A page must be active before it shows (an unloaded one reloads now).
        if (visible && asleep)
            web.lifecycleState = WebEngineView.LifecycleState.Active
        if (visible)
            thumbnailSoon.restart()
    }
    // Sites allowed to send notifications must stay awake to send them, and
    // ones allowed the camera, microphone or screen may be in a call.
    readonly property var wakefulPermissions: [
        WebEnginePermission.PermissionType.Notifications,
        WebEnginePermission.PermissionType.MediaAudioCapture,
        WebEnginePermission.PermissionType.MediaVideoCapture,
        WebEnginePermission.PermissionType.MediaAudioVideoCapture,
        WebEnginePermission.PermissionType.DesktopVideoCapture,
        WebEnginePermission.PermissionType.DesktopAudioVideoCapture
    ]
    function staysAwake() {
        if (!profile || isNewTab)
            return false
        if (browser.app.reader.tab === tab || sharing || shareBar.active)
            return true
        const origin = Backend.origin(url)
        return wakefulPermissions.some(type => profile.queryPermission(origin, type).state === WebEnginePermission.State.Granted)
    }
    // Called every so often by the window, for every tab.
    function rest(now) {
        if (visible || isNewTab || inPip || hiddenSince === 0 || !Prefs.values.sleepTabs || crashed)
            return
        const away = (now - hiddenSince) / 1000
        let want = away >= Backend.tabSleepAfter("unload") ? WebEngineView.LifecycleState.Discarded
                 : away >= Backend.tabSleepAfter("freeze") ? WebEngineView.LifecycleState.Frozen
                 : WebEngineView.LifecycleState.Active
        if (Backend.debugConsole())
            console.log("[sleep] check", url, "state", web.lifecycleState, "recommended", web.recommendedState,
                        "title", JSON.stringify(web.title), "awake", staysAwake())
        if (want === WebEngineView.LifecycleState.Active || staysAwake() || devTools)
            return
        // Never further than the engine finds safe: it keeps a page playing
        // sound awake (and it only allows unloading a paused page).
        want = Math.min(want, web.recommendedState)
        if (want === WebEngineView.LifecycleState.Discarded && keepLoaded)
            want = WebEngineView.LifecycleState.Frozen
        if (want > web.lifecycleState && web.lifecycleState === WebEngineView.LifecycleState.Active) {
            // Before pausing, look for typed text: a paused page runs no scripts.
            web.runJavaScript(unsentTextCheck, WebEngineScript.ApplicationWorld, function (unsent) {
                tab.keepLoaded = unsent === true
                if (!tab.visible && web.lifecycleState === WebEngineView.LifecycleState.Active
                        && web.recommendedState >= WebEngineView.LifecycleState.Frozen) {
                    if (Backend.debugConsole())
                        console.log("[sleep]", tab.url, "-> frozen", tab.keepLoaded ? "(has typed text: stays loaded)" : "")
                    web.lifecycleState = WebEngineView.LifecycleState.Frozen
                }
            })
        } else if (want > web.lifecycleState) {
            if (Backend.debugConsole())
                console.log("[sleep]", url, "->", want === WebEngineView.LifecycleState.Discarded ? "unloaded" : "frozen")
            web.lifecycleState = want
        }
    }

    // Asked for on the memory page (UsageView): unloaded now, or only paused
    // when text is typed in it. done("unloaded" / "typed" / "") says which.
    function sleepNow(done) {
        const finish = r => { if (done) done(r) }
        if (visible || inPip || isNewTab || web.lifecycleState === WebEngineView.LifecycleState.Discarded)
            return finish("")
        const put = function () {
            if (tab.visible)
                return finish("")
            web.lifecycleState = tab.keepLoaded ? WebEngineView.LifecycleState.Frozen : WebEngineView.LifecycleState.Discarded
            if (Backend.debugConsole())
                console.log("[sleep] asked:", tab.url, "->", tab.keepLoaded ? "frozen (has typed text)" : "unloaded")
            finish(tab.keepLoaded ? "typed" : "unloaded")
        }
        // A paused page runs no scripts: what it had typed was looked at when it paused.
        if (web.lifecycleState === WebEngineView.LifecycleState.Frozen)
            return put()
        web.runJavaScript(unsentTextCheck, WebEngineScript.ApplicationWorld, function (unsent) {
            tab.keepLoaded = unsent === true
            put()
        })
    }

    // ---- sharing the screen: ShareBar asks what to share, before the engine
    // asks whether the page may (it wants both).
    readonly property bool sharing: browser ? browser.app.shares.some(s => s.tab === tab) : false
    property var shareAnswer: null      // { origin, kind, at }: for the question that follows
    property string shareKind: "screen"
    function isScreen(permission) {
        return permission.permissionType === WebEnginePermission.PermissionType.DesktopVideoCapture
            || permission.permissionType === WebEnginePermission.PermissionType.DesktopAudioVideoCapture
    }
    function refuseShare() { shareBar.refuse() }
    function chooseShare(request, kind, row) {
        const model = kind === "window" ? request.windowsModel : request.screensModel
        if (row >= model.rowCount()) {
            request.cancel()    // it's gone meanwhile
            return
        }
        shareAnswer = { origin: Backend.origin(url), kind: kind, at: Date.now() }
        if (kind === "window")
            request.selectWindow(model.index(row, 0))
        else
            request.selectScreen(model.index(row, 0))
    }
    // True if it was answered already. Not if it turns out to be for a page
    // inside this one: then the user is asked about that one by name.
    function answerShare(permission) {
        const answer = shareAnswer
        shareAnswer = null
        if (!answer || Date.now() - answer.at > 10000)
            return false
        shareKind = answer.kind
        if (Backend.origin(permission.origin.toString()) !== answer.origin)
            return false
        browser.app.shareAllowed(tab, Backend.host(permission.origin.toString()), answer.kind)
        permission.grant()
        return true
    }

    // ---- zoom, remembered for each site (Store.zoomFor); every tab of the
    // site follows a change. Private tabs share their changes with each
    // other, and nothing of them is saved.
    function applyZoom() {
        if (isNewTab)
            return
        const z = Store.zoomFor(Backend.host(url), isPrivate)
        if (Math.abs(web.zoomFactor - z) > 0.001)
            web.zoomFactor = z
    }
    function setZoom(z) {
        if (isNewTab)
            return
        if (isPrivate)
            Store.setPrivateZoom(Backend.host(url), z)
        else
            Store.setZoom(Backend.host(url), z)
    }
    Connections {
        target: Store
        function onZoomVersionChanged() { tab.applyZoom() }
    }

    // ---- HTTPS-only (Prefs.values.httpsOnly): an http:// page is asked for
    // over https:// instead; a site that doesn't offer it gets a warning
    // (HttpsWarning) instead of loading unsecured.
    property string upgradingHost: ""   // asked for over https://, not loaded yet
    property bool dnsHeld: false        // began loading while only the encrypted DNS was asked
    property string insecureUrl: ""     // the http:// address that was asked for
    function upgradeFailed() {
        httpsWarning.show(insecureUrl, upgradingHost)
        upgradingHost = ""
        if (Backend.debugConsole())
            console.log("[https] no secure connection to", httpsWarning.host)
    }

    // A print job (Printer) whose PDF is being made.
    property int printJob: 0

    // The developer tools window inspecting this tab, if open.
    property var devTools: null
    Component.onDestruction: {
        if (devTools)
            devTools.close()
        if (browser && browser.app)
            browser.app.mediaGone(tab)
        if (browser && browser.app)
            browser.app.reader.left(tab, true)
    }

    // Ad blocking: the style sheet that hides ad boxes, given to the next
    // page as it is created (in an isolated world the page can't see).
    function applyCosmetics(pageUrl) {
        const scripts = web.userScripts
        for (const old of scripts.find("hermod-adblock"))
            scripts.remove(old)
        const source = AdBlock.cosmeticScript(pageUrl)
        if (Backend.debugConsole())
            console.log("[adblock] hiding script for", pageUrl, source.length, "chars, ready:", AdBlock.ready)
        if (source === "")
            return
        const script = WebEngine.script()
        script.name = "hermod-adblock"
        script.sourceCode = source
        script.injectionPoint = WebEngineScript.DocumentCreation
        script.worldId = WebEngineScript.ApplicationWorld
        script.runsOnSubFrames = false
        scripts.insert(script)
    }
    // Parts of the site the user hid (AdBlock.hide), whatever ad blocking does.
    function applyHidden(pageUrl) {
        const scripts = web.userScripts
        for (const old of scripts.find("hermod-hidden"))
            scripts.remove(old)
        const source = AdBlock.hiddenScript(pageUrl)
        if (source === "")
            return
        const script = WebEngine.script()
        script.name = "hermod-hidden"
        script.sourceCode = source
        script.injectionPoint = WebEngineScript.DocumentCreation
        script.worldId = WebEngineScript.ApplicationWorld
        script.runsOnSubFrames = false
        scripts.insert(script)
    }
    // The page as it is now gets the list too (after a change, or if it was
    // made before the script arrived).
    function updateHidden() {
        if (!/^https?:/.test(tab.url))
            return
        const some = AdBlock.hiddenOn(tab.url).length > 0
        web.runJavaScript(some ? AdBlock.hiddenScript(tab.url) : "window.__hermodHidden && window.__hermodHidden.set([])",
                          WebEngineScript.ApplicationWorld)
    }
    Connections {
        target: AdBlock
        function onHiddenChanged() {
            tab.applyHidden(tab.url)
            tab.updateHidden()
        }
    }

    // ---- hiding a part of the page yourself (data/picker.js, HideBar)
    property bool picking: false
    // x, y: a point of the page in CSS pixels, whose part is chosen at once.
    function startPicking(x, y) {
        if (tab.isPrivate || !/^https?:/.test(tab.url))
            return
        const at = x === undefined ? "" : "window.__hermodPicker.start(" + Number(x) + ", " + Number(y) + ")"
        web.runJavaScript(Backend.pickerScript() + "\n" + at, WebEngineScript.ApplicationWorld)
        hideBar.status = null
        hideBar.site = AdBlock.siteOfPage(tab.url)
        picking = true
        web.forceActiveFocus()
        if (Backend.debugConsole())
            console.log("[hide] choosing on", hideBar.site, x === undefined ? "" : "at " + x + "," + y)
    }
    function stopPicking() {
        if (!picking)
            return
        picking = false
        hideBar.status = null
        web.runJavaScript("window.__hermodPicker && window.__hermodPicker.stop()", WebEngineScript.ApplicationWorld)
    }
    function hideChosen() {
        const s = hideBar.status
        if (!s || s.phase !== "chosen" || s.selector === "")
            return
        const site = hideBar.site
        AdBlock.hide(tab.url, s.selector, s.label)
        stopPicking()
        if (Backend.debugConsole())
            console.log("[hide] hid", JSON.stringify(s.selector), "on", site, "(" + s.count + ")")
        tab.browser.showNotice("Hidden on " + site + ", also next time", "Undo", () => AdBlock.unhide(site, s.selector))
    }
    Timer {
        interval: 150
        repeat: true
        running: tab.picking
        onTriggered: web.runJavaScript("window.__hermodPicker ? window.__hermodPicker.status() : null", WebEngineScript.ApplicationWorld, s => {
            if (!tab.picking)
                return
            if (!s || s.phase === "off")
                tab.stopPicking()
            else
                hideBar.status = s
        })
    }
    // Chrome Web Store: a stand-in for Chrome's private store API, so the
    // store's own "Add to Chrome" button works (see data/store-shim.js).
    readonly property bool onStore: Backend.host(url) === "chromewebstore.google.com"
    function applyStoreScript(pageUrl) {
        const scripts = web.userScripts
        for (const old of scripts.find("hermod-store"))
            scripts.remove(old)
        const app = tab.browser ? tab.browser.app : null
        if (Backend.host(pageUrl) !== "chromewebstore.google.com" || tab.isPrivate || !app || !app.extensionManager)
            return
        const script = WebEngine.script()
        script.name = "hermod-store"
        script.sourceCode = Backend.storeShim(JSON.stringify(app.storeInstalledMap()))
        script.injectionPoint = WebEngineScript.DocumentCreation
        script.worldId = WebEngineScript.MainWorld
        script.runsOnSubFrames = false
        scripts.insert(script)
    }
    function replyStore(call, ok, value) {
        const installed = JSON.stringify(tab.browser.app.storeInstalledMap())
        web.runJavaScript("window.__hermodStore && window.__hermodStore.reply(" + Number(call) + ", " + (ok ? "true" : "false")
                          + ", " + JSON.stringify(String(value)) + ", " + installed + ")")
    }
    function pushStoreInstalled() {
        if (tab.onStore)
            web.runJavaScript("window.__hermodStore && window.__hermodStore.setInstalled("
                              + JSON.stringify(tab.browser.app.storeInstalledMap()) + ")")
    }

    // In case the page was created before the script arrived.
    function ensureCosmetics() {
        web.runJavaScript("!!window.__hermodCosmetic", WebEngineScript.ApplicationWorld, function (applied) {
            if (Backend.debugConsole())
                console.log("[adblock] hiding script ran before load finished:", applied)
            if (applied)
                return
            const source = AdBlock.cosmeticScript(tab.url)
            if (Backend.debugConsole())
                console.log("[adblock] late hiding script", source.length, "chars")
            if (source !== "")
                web.runJavaScript(source, WebEngineScript.ApplicationWorld)
        })
    }

    function record() {
        if (!isPrivate && !isNewTab)
            Store.addVisit(url, web.title)
    }

    // Where the page is, except in picture-in-picture.
    Item {
        id: pageHolder
        anchors.fill: parent
    }
    WebEngineView {
        id: web
        parent: pageHolder
        anchors.fill: parent
        visible: !tab.isNewTab
        profile: tab.profile
        webChannel: passwordChannel
        webChannelWorld: WebEngineScript.ApplicationWorld

        settings.fullScreenSupportEnabled: true
        settings.pluginsEnabled: true
        settings.pdfViewerEnabled: true
        settings.scrollAnimatorEnabled: true
        settings.screenCaptureEnabled: true
        settings.forceDarkMode: tab.darkMode
        audioMuted: tab.muted || autoplayGuard.hushed

        onLoadingChanged: function (info) {
            if (info.status !== WebEngineView.LoadStartedStatus)
                autoplayGuard.ended()
            if (info.status === WebEngineView.LoadStartedStatus) {
                tab.dnsHeld = tab.browser.app.dnsHeld
                if (Backend.host(info.url.toString()) !== tab.upgradingHost)
                    tab.upgradingHost = ""
                AdBlock.resetCount(info.url.toString())
                autoplayGuard.started(info.url.toString())
                tab.browser.app.pipTabGone(tab)
                tab.browser.app.reader.left(tab, true)
                translatePage.reset()
                securityKey.cancel()
                // Answered, not only taken away: a page waiting for one can't
                // even be reloaded.
                if (pageDialog.kind !== "leave" && pageDialog.kind !== "login")
                    pageDialog.answer(false)
                shareBar.refuse()
                tab.hasVideo = false
                tab.readerable = false
                tab.loginForm = false
                tab.newPassword = false
                tab.inPassword = false
                tab.settleLogin()
                tab.leftPasswords()
                tab.closeReader()
                tab.applyCosmetics(info.url.toString())
                tab.applyHidden(info.url.toString())
                tab.applyStoreScript(info.url.toString())
                tab.stopPicking()
                storeBar.pageStarted()
            } else if (info.status === WebEngineView.LoadFailedStatus && tab.dnsHeld && [-105, -137, -118, -7, -21].indexOf(info.errorCode) >= 0) {
                // The name wasn't found (or not in time), while only the
                // provider was asked (Main.dnsStarting): once more, with
                // the network's own DNS as well.
                tab.dnsHeld = false
                tab.browser.app.dnsStarted()
                const again = info.url
                Qt.callLater(() => { if (web.url.toString() === again.toString() || !web.loading) web.url = again })
            } else if (info.status === WebEngineView.LoadFailedStatus) {
                // The https:// address of an upgraded page didn't load (net::ERR_ABORTED
                // is a stop or another navigation, not an answer).
                if (tab.upgradingHost !== "" && /^https:/i.test(info.url.toString())
                        && Backend.host(info.url.toString()) === tab.upgradingHost && info.errorCode !== -3)
                    tab.upgradeFailed()
                if (info.errorCode !== -3)
                    tab.browser.app.shareLeft(tab, false)
                tab.readerWanted = false
                // No connection (or the site's gone): its copy kept to read
                // offline, if there's one.
                if (info.errorCode !== -3) {
                    const failed = info.url.toString()
                    const unreachable = tab.browser.app.offlineErrors.indexOf(info.errorCode) >= 0
                    const kept = Offline.status(failed).state === "kept"
                    if (Backend.debugConsole())
                        console.log("[offline] couldn't load", failed, "error", info.errorCode, kept ? "(kept)" : "")
                    if ((unreachable || tab.keptWanted) && kept)
                        tab.openKept(failed, unreachable)
                }
                tab.keptWanted = false
            } else if (info.status === WebEngineView.LoadSucceededStatus) {
                tab.browser.app.shareLeft(tab, false)
                if (Backend.host(info.url.toString()) === tab.upgradingHost) {
                    if (Backend.debugConsole())
                        console.log("[https] upgraded", tab.insecureUrl, "->", info.url)
                    tab.upgradingHost = ""
                }
                tab.applyZoom()
                tab.crashed = false
                tab.record()
                tab.ensureCosmetics()
                tab.updateHidden()
                tab.browser.app.siteOpened(tab)
                tab.everLoaded = true
                readerCheck.restart()
                thumbnailSoon.restart()
                if (tab.readerWanted) {
                    tab.readerWanted = false
                    tab.openReader()
                }
                if (tab.keptWanted) {
                    tab.keptWanted = false
                    tab.openKept(info.url.toString(), false)
                }
            } else if (info.status === WebEngineView.LoadStoppedStatus) {
                tab.readerWanted = false
                tab.keptWanted = false
            }
        }
        // Pages that change their address without loading (most web apps).
        // The zoom follows the site once the new page takes over (not when it
        // starts loading, which would redraw the old page first).
        onUrlChanged: {
            autoplayGuard.addressChanged()
            if (!loading) {
                tab.record()
                tab.settleLogin()
                tab.leftPasswords()
            }
            tab.applyZoom()
            // Another page of a web app: reader view was of the last one.
            if (tab.readerOpen && tab.url.split("#")[0] !== tab.readerFor.split("#")[0])
                tab.closeReader()
            readerCheck.restart()
        }
        onNavigationRequested: function (request) {
            const u = request.url.toString()
            // Sites on the scam lists: a warning instead of the page, and
            // nothing inside other pages.
            const listed = tab.browser.app.listedAs(u, tab.isPrivate)
            if (listed !== "") {
                request.reject()
                if (request.isMainFrame)
                    scamWarning.show(u, listed)
                return
            }
            if (request.isMainFrame)
                scamWarning.hide()
            // A site sending the tab on to an address with tracking in it:
            // that address without it (AdBlock takes it out of the others).
            if (request.isMainFrame && request.navigationType === WebEngineNavigationRequest.RedirectNavigation) {
                const clean = AdBlock.cleanRedirect(u)
                if (clean !== u) {
                    request.reject()
                    if (Backend.debugConsole())
                        console.log("[links] redirect", u, "->", clean)
                    Qt.callLater(() => { web.url = clean })
                    return
                }
            }
            // A site that always opens in a colour, opened in a tab without
            // one: in a tab of its colour instead.
            if (request.isMainFrame && tab.container === "" && !tab.popup && !tab.isPrivate && !tab.browser.siteApp && /^https?:/i.test(u)) {
                const c = tab.browser.app.containerForHost(Backend.host(u))
                if (c !== "") {
                    request.reject()
                    Qt.callLater(() => tab.browser.reopenInContainer(tab, c, u, false))
                    return
                }
            }
            if (!request.isMainFrame || !Prefs.values.httpsOnly || !/^http:\/\//i.test(u) || request.hasFormData)
                return
            const host = Backend.host(u)
            if (Backend.isLocalHost(host) || tab.browser.app.isHttpAllowed(host, tab.isPrivate))
                return
            request.reject()
            if (tab.upgradingHost === host) {
                // Its https:// address sent the browser back to http://.
                tab.insecureUrl = u
                tab.upgradeFailed()
                return
            }
            tab.upgradingHost = host
            tab.insecureUrl = u
            httpsWarning.hide()
            // Not from inside the request: starting a navigation there stops
            // the web engine.
            const secure = Backend.httpsUrl(u)
            Qt.callLater(() => { web.url = secure })
        }
        onPrintRequested: tab.browser.printPage(tab)
        onTitleChanged: if (!tab.isPrivate && title !== "") Store.setTitle(tab.url, title)
        onNewWindowRequested: function (request) { tab.browser.handleNewWindow(request, tab) }
        onFullScreenRequested: function (request) {
            if ((tab.inPip || !tab.visible) && request.toggleOn) {
                request.reject()
                return
            }
            request.accept()
            if (request.toggleOn)
                tab.browser.useSide(tab)
            tab.browser.setPageFullScreen(request.toggleOn, tab)
        }
        // It closed itself, or it was asked to (askToLeave) and doesn't mind.
        // Not from inside the signal: the tab may go.
        onWindowCloseRequested: Qt.callLater(tab.pageMayClose)
        onJavaScriptDialogRequested: function (request) {
            request.accepted = true
            const leaving = request.type === JavaScriptDialogRequest.DialogTypeBeforeUnload
            if (leaving && tab.mayGo) {
                noAnswer.stop()
                // Its question has to be seen.
                if (!tab.visible)
                    tab.browser.activate(tab)
                tab.browser.raise()
                tab.browser.requestActivate()
            }
            pageDialog.ask(leaving ? "leave" : request.type === JavaScriptDialogRequest.DialogTypeAlert ? "alert"
                           : request.type === JavaScriptDialogRequest.DialogTypeConfirm ? "confirm" : "prompt", request)
        }
        onAuthenticationDialogRequested: function (request) {
            request.accepted = true
            pageDialog.ask("login", request)
        }
        onWebAuthUxRequested: function (request) { securityKey.open(request) }
        onDesktopMediaRequested: function (request) { shareBar.ask(request, Backend.siteName(tab.url)) }
        onPermissionRequested: function (permission) {
            if (permission.permissionType === WebEnginePermission.PermissionType.Notifications
                    && Backend.testGrants().indexOf("notifications") >= 0) {
                permission.grant()
                return
            }
            if (tab.isScreen(permission) && tab.answerShare(permission))
                return
            permissionBar.enqueue(permission)
        }
        onCertificateError: function (error) {
            // An upgraded site whose https:// address has no valid certificate
            // just doesn't offer a secure connection.
            if (error.isMainFrame && tab.upgradingHost !== "" && Backend.host(error.url.toString()) === tab.upgradingHost) {
                error.rejectCertificate()
                tab.upgradeFailed()
                return
            }
            if (error.overridable && error.isMainFrame) {
                error.defer()
                certWarning.show(error)
            } else {
                error.rejectCertificate()
            }
        }
        onContextMenuRequested: function (request) {
            request.accepted = true
            tab.browser.showContextMenu(request, tab)
        }
        onJavaScriptConsoleMessage: function (level, message, line, source) {
            // Only our own script on the store's own pages can talk to Hermod.
            if (source === "userscript:hermod-store" && message.startsWith("hermod-store:") && tab.onStore) {
                try {
                    storeBar.handle(JSON.parse(message.substring(15)))
                } catch (e) {
                    console.warn("store message:", e)
                }
                return
            }
            if (Backend.debugConsole())
                console.log("[page]", message, "(" + source + ":" + line + ")")
        }
        onFindTextFinished: function (result) { tab.browser.findResult(result) }
        onLinkHovered: function (hovered) { tab.hoveredLink = hovered.toString() }
        onRenderProcessTerminated: function (status, code) {
            if (tab.browser.fullScreenTab === tab)
                tab.browser.setPageFullScreen(false)
            pageDialog.drop()
            tab.browser.app.pipTabGone(tab)
            tab.browser.app.reader.left(tab, true)
            tab.browser.app.shareLeft(tab, false)
            shareBar.refuse()
            tab.leftPasswords()
            translatePage.reset()
            if (status !== WebEngineView.NormalTerminationStatus)
                tab.crashed = true
        }
        onPdfPrintingFinished: function (filePath, success) {
            if (tab.printJob && filePath === Printer.tempFile(tab.printJob)) {
                const job = tab.printJob
                tab.printJob = 0
                if (success)
                    Printer.print(job)
                else
                    Printer.cancel(job)
                return
            }
            tab.browser.showNotice(success ? "Saved as PDF in Downloads" : "The page could not be saved")
        }

        Component.onCompleted: {
            tab.applyGpc()
            tab.applyMediaScript()
            tab.applySwipeScript()
            tab.applyPasswordScript()
            autoplayGuard.begin()
            if (tab.initialUrl !== "") {
                tab.applyCosmetics(tab.initialUrl)
                tab.applyHidden(tab.initialUrl)
                tab.applyStoreScript(tab.initialUrl)
                url = tab.initialUrl
            }
        }
    }

    NewTabPage {
        anchors.fill: parent
        visible: tab.isNewTab
        browser: tab.browser
        welcome: !!tab.browser && tab.browser.app.welcomeTab === tab
    }

    // Its video is in the little window.
    Rectangle {
        anchors.fill: parent
        visible: tab.inPip
        color: Theme.surface
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: wheel => wheel.accepted = true }
        ColumnLayout {
            anchors.centerIn: parent
            width: Math.min(460, parent.width - 24)
            spacing: 12
            Icon { Layout.alignment: Qt.AlignHCenter; name: "pip"; size: 40; color: Theme.accent }
            Text {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: "This page's video is in picture-in-picture"
                color: Theme.text
                font.pixelSize: Theme.px(18)
            }
            Btn {
                Layout.alignment: Qt.AlignHCenter
                text: "Bring it back"
                primary: true
                onClicked: tab.browser.app.closePip(false)
            }
        }
    }

    PermissionBar {
        id: permissionBar
        onGranting: permission => {
            if (tab.isScreen(permission))
                tab.browser.app.shareAllowed(tab, Backend.host(permission.origin.toString()), tab.shareKind)
        }
    }
    ShareBar {
        id: shareBar
        anchors.topMargin: permissionBar.visible ? permissionBar.height + 18 : 10
        onChosen: (request, kind, row) => tab.chooseShare(request, kind, row)
    }

    NewPasswordCard {
        id: newPasswordCard
        onAnother: tab.offerPassword(field.page, true)
        onUsed: tab.usePassword()
        onDeclined: {
            tab.ownPassword = true
            close()
            web.forceActiveFocus()
        }
        onCopied: {
            Backend.copyText(password, true)
            tab.browser.showNotice("Password copied. It leaves the clipboard in a minute.", "", null, true)
        }
    }
    // Pressed or typed elsewhere in the page: the answer is no, for now.
    Connections {
        target: Backend
        enabled: newPasswordCard.active
        function onPagePressed(view) {
            if (view === web)
                newPasswordCard.close()
        }
    }
    HideBar {
        id: hideBar
        active: tab.picking
        topMargin: permissionBar.visible ? permissionBar.height + 18 : 10
        onHideIt: tab.hideChosen()
        onCancel: tab.stopPicking()
        onBigger: web.runJavaScript("window.__hermodPicker && window.__hermodPicker.bigger()", WebEngineScript.ApplicationWorld)
        onSmaller: web.runJavaScript("window.__hermodPicker && window.__hermodPicker.smaller()", WebEngineScript.ApplicationWorld)
    }
    PasswordBar {
        id: passwordBar
        browser: tab.browser
        anchors.topMargin: permissionBar.visible ? permissionBar.height + 18 : 10
    }

    Item {
        id: readerPlace
        anchors.fill: parent
        visible: tab.readerOpen
    }
    Component {
        id: readerComponent
        ReaderView { anchors.fill: parent }
    }


    // The lists finished loading (at startup, or after an update).
    Connections {
        target: AdBlock
        function onEngineChanged() {
            if (!web.loading && /^https?:/.test(tab.url))
                tab.ensureCosmetics()
        }
    }

    SignInBar {
        browser: tab.browser
        tab: tab
    }
    StoreBar {
        id: storeBar
        browser: tab.browser
        tab: tab
    }

    CertWarning {
        id: certWarning
        anchors.fill: parent
    }

    PageDialog {
        id: pageDialog
        anchors.fill: parent
        onAnswered: (kind, yes) => {
            // Staying: whatever wanted it to go is off.
            if (kind === "leave" && !yes)
                tab.mayGo = null
            if (tab.browser.currentTab === tab)
                web.forceActiveFocus()
        }
    }

    HttpsWarning {
        id: httpsWarning
        anchors.fill: parent
        tab: tab
    }

    ScamWarning {
        id: scamWarning
        anchors.fill: parent
        tab: tab
    }

    readonly property alias securityKeyDialog: securityKey
    SecurityKeyDialog {
        id: securityKey
        anchors.fill: parent
        tab: tab
    }

    // The page's process died (out of memory, or a crash).
    Rectangle {
        anchors.fill: parent
        visible: tab.crashed
        color: Theme.surface
        MouseArea { anchors.fill: parent }
        ColumnLayout {
            anchors.centerIn: parent
            width: Math.min(460, parent.width - 24)
            spacing: 12
            Icon { Layout.alignment: Qt.AlignHCenter; name: "warning"; size: 40; color: Theme.warning }
            Text {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: "This page stopped working"
                color: Theme.text
                font.pixelSize: Theme.px(18)
            }
            Btn {
                Layout.alignment: Qt.AlignHCenter
                text: "Reload"
                primary: true
                onClicked: { tab.crashed = false; web.reload() }
            }
        }
    }

    // Pressed anywhere, its side is the one in use. Only looks on: the press
    // goes to the page as always.
    Item {
        anchors.fill: parent
        z: 100
        PointHandler {
            enabled: tab.partner !== null
            acceptedButtons: Qt.AllButtons
            onActiveChanged: if (active) tab.browser.useSide(tab)
        }
    }

    // Where a link leads, while the pointer is on it.
    Rectangle {
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: 6
        visible: tab.hoveredLink !== "" && !tab.isNewTab
        width: Math.min(linkText.implicitWidth + 20, parent.width * 0.6)
        height: 26
        radius: 7
        color: Theme.raised
        border.color: Theme.border
        Text {
            id: linkText
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            verticalAlignment: Text.AlignVCenter
            textFormat: Text.PlainText
            text: Backend.editableUrl(tab.hoveredLink)
            elide: Text.ElideMiddle
            color: Theme.subtext
            font.pixelSize: Theme.px(11)
        }
    }
}
