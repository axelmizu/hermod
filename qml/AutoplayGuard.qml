// Videos that would start by themselves, with sound, wait until something on
// the page is pressed (Prefs.values.blockAutoplay), except on the sites the
// user lets them start on (Main.autoplayAllowed). Silent ones still start.
//
// Chromium itself only does this on the first page of a site: after a click
// there, the site's next pages may play at once. Its stricter setting is too
// strict once a page is in use (a message's sound, a voice in a call), so
// it's on until a page has been pressed, and off from then on.
import QtQuick
import QtWebEngine
import Hermod

Item {
    id: guard

    property var tab
    readonly property var view: tab ? tab.view : null

    // The page has been pressed, with the mouse, a finger or a key: for
    // Chromium it's "activated", and it's asked whether it is.
    property bool pressed: false
    // The address on its way, from when it starts loading; else the page's own.
    property string coming: ""
    readonly property bool allowed: !Prefs.values.blockAutoplay
        || (!!tab && !!tab.browser && tab.browser.app.autoplayAllowed(Backend.host(coming || tab.url), tab.isPrivate))
    // Web Audio doesn't follow the strict setting: a page not pressed yet
    // is muted as well. Only once it has taken over from the one before.
    property bool fresh: true
    readonly property bool hushed: fresh && !pressed && !allowed
    onHushedChanged: log(hushed ? "quiet until it's pressed" : "may play")

    // A press on its way to the page. What the page makes when it gets it
    // must be free to play, and the setting only counts when it's made.
    property bool pressing: false

    onAllowedChanged: apply()
    onPressedChanged: apply()
    onPressingChanged: apply()
    function apply() {
        if (view)
            view.settings.playbackRequiresUserGesture = !allowed && !pressed && !pressing
    }
    function log(what) {
        if (Backend.debugConsole() && tab && !tab.isNewTab)
            console.log("[autoplay]", tab.url, what)
    }

    function started(address) {
        coming = address
        pressed = false
        pressing = false
        asked++
        // Reloaded, or from the address bar; a link's address only shows once
        // its page is there, and may turn out to be a download.
        if (address === tab.url)
            fresh = true
        apply()
    }
    function addressChanged() {
        if (!view.loading)
            return
        fresh = true
        pressed = false
        ask()
    }
    function ended() {
        coming = ""
        ask()
    }

    property int asked: 0
    function ask() {
        const n = ++asked
        view.runJavaScript("navigator.userActivation.hasBeenActive", WebEngineScript.ApplicationWorld, function (active) {
            // Not the answer of a page that has gone since.
            if (n === guard.asked && active === true) {
                guard.pressed = true
                guard.fresh = false
            }
        })
    }
    Connections {
        target: Backend
        enabled: !guard.pressed
        function onPagePressed(view) {
            if (view !== guard.view)
                return
            guard.pressing = true
            soon.tries = 0
            soon.restart()
        }
    }
    // The press reaches the page first.
    Timer {
        id: soon
        property int tries: 0
        interval: tries === 0 ? 30 : 300
        onTriggered: {
            if (guard.pressed)
                return
            guard.ask()
            if (++tries < 3)
                restart()
            else
                letGo.restart()    // it may not have counted (Esc, Ctrl)
        }
    }

    Timer { id: letGo; interval: 300; onTriggered: guard.pressing = false }

    // What the page made before it was pressed stays locked, also when it
    // gets its picture or sound only later (the others in a call, one's own
    // camera). Loading an empty player during a press takes the lock off, and
    // does nothing else. Ones that have something to play already go on waiting.
    // One made by the press itself may still get the lock: it's started.
    readonly property string unlockScript: "(function () {"
        + "const kinds = ['mousedown', 'keydown', 'touchend', 'pointerup'];"
        + "const press = e => { if (!e.isTrusted || !navigator.userActivation.isActive) return;"
        + "  for (const k of kinds) removeEventListener(k, press, true);"
        + "  const all = () => document.querySelectorAll('video, audio');"
        + "  const free = m => { if (m.networkState === 0 && !m.srcObject && !m.hasAttribute('src') && !m.querySelector('source')) m.load(); };"
        + "  const before = new WeakSet(all()); all().forEach(free);"
        + "  setTimeout(() => { for (const m of all()) if (!before.has(m)) {"
        + "    free(m); if (m.autoplay && m.paused && m.played.length === 0) m.play().catch(() => {}); } }, 250); };"
        + "for (const k of kinds) addEventListener(k, press, true);"
        + "})();"

    // Once a page is pressed, frames of other sites in it (adverts, mostly)
    // could start too. Chromium lets them only if the page says so; that is
    // kept up here, in each frame, in a world of its own.
    readonly property string frameScript: "(function () {"
        + "if (window.top === window) return;"
        + "const policy = document.featurePolicy || document.permissionsPolicy;"
        + "if (!policy || policy.allowsFeature('autoplay')) return;"
        + "const look = e => { const m = e.target;"
        + "  if (m instanceof HTMLMediaElement && !m.paused && !m.muted && m.volume > 0 && !navigator.userActivation.hasBeenActive) m.pause(); };"
        + "addEventListener('play', look, true); addEventListener('volumechange', look, true);"
        + "})();"
    function applyScript() {
        const scripts = view.userScripts
        for (const old of scripts.find("hermod-autoplay"))
            scripts.remove(old)
        if (!Prefs.values.blockAutoplay)
            return
        const script = WebEngine.script()
        script.name = "hermod-autoplay"
        script.sourceCode = unlockScript + frameScript
        script.injectionPoint = WebEngineScript.DocumentCreation
        script.worldId = WebEngineScript.ApplicationWorld
        script.runsOnSubFrames = true
        scripts.insert(script)
    }
    Connections {
        target: Prefs.values
        function onBlockAutoplayChanged() { guard.applyScript() }
    }
    function begin() {
        applyScript()
        apply()
    }
}
