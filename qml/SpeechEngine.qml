// The voice at work: ONNX Runtime with a Piper voice in a page of its own
// that nobody sees (data/speech/engine.html), with a profile that's kept in
// memory and can't reach the network (Speech.attach). It makes the sound and
// plays it. Started when there's something to say, and gone again after a few
// idle minutes, with the memory it took.
import QtQuick
import QtWebChannel
import QtWebEngine
import Hermod

QtObject {
    id: engine

    property var view: null
    property bool ready: false
    property var calls: []      // asked for before it was ready
    readonly property bool loaded: view !== null

    // A text's sound begins (it lasts that many seconds), or has ended.
    signal began(int job, real seconds)
    signal ended(int job)
    signal broken(string problem)

    function say(job, what) { call("say(" + Number(job) + "," + JSON.stringify(what) + ")") }
    function play(job, sample) { call("play(" + Number(job) + "," + JSON.stringify(sample) + ")") }
    function pause() {
        if (view)
            call("pause()")
        idle.interval = 600000
        idle.restart()
    }
    function resume() { if (view) call("resume()") }
    // Nothing asked for is wanted any more.
    function stop() {
        calls = []
        if (ready)
            view.runJavaScript("engine.stop()")
        rest()
    }
    // Nothing to do for now.
    function rest() {
        if (!view)
            return
        idle.interval = Speech.idleSeconds() * 1000
        idle.restart()
    }
    function unload() {
        ready = false
        calls = []
        idle.stop()
        const old = view
        view = null
        if (old)
            old.destroy()
        if (old && Backend.debugConsole())
            console.log("[speech] engine unloaded")
    }

    function call(what) {
        idle.stop()
        if (!view)
            view = viewComponent.createObject(null)
        if (ready)
            view.runJavaScript("engine." + what)
        else
            calls = calls.concat(["engine." + what])
    }
    function fail(problem) {
        console.warn("speech:", problem)
        unload()
        broken(problem)
    }

    property Timer idle: Timer { onTriggered: engine.unload() }

    property QtObject bridge: QtObject {
        WebChannel.id: "hermodVoice"
        function ready() {
            if (Backend.debugConsole())
                console.log("[speech] engine page ready")
            engine.ready = true
            const waiting = engine.calls
            engine.calls = []
            for (const c of waiting)
                engine.view.runJavaScript(c)
        }
        function began(job, seconds) { engine.began(job, seconds) }
        function ended(job) { engine.ended(job) }
        function broken(problem) { engine.fail(problem) }
    }
    property WebChannel channel: WebChannel { registeredObjects: [engine.bridge] }
    property WebEngineProfilePrototype prototype: WebEngineProfilePrototype {
        httpCacheType: WebEngineProfile.NoCache
        persistentPermissionsPolicy: WebEngineProfile.PersistentPermissionsPolicy.AskEveryTime
    }
    property Component viewComponent: Component {
        WebEngineView {
            id: host
            profile: {
                const p = engine.prototype.instance()
                Speech.attach(p)
                return p
            }
            webChannel: engine.channel
            webChannelWorld: WebEngineScript.MainWorld
            backgroundColor: "transparent"
            // Nobody can press anything in it.
            settings.playbackRequiresUserGesture: false
            url: "hermod-speech://engine/engine.html"
            onJavaScriptConsoleMessage: (level, message, line, source) => {
                if (Backend.debugConsole() || level === WebEngineView.ErrorMessageLevel)
                    console.log("[speech engine]", message, "(" + source + ":" + line + ")")
            }
            onNewWindowRequested: request => {}
            onPermissionRequested: permission => permission.deny()
            onLoadingChanged: info => {
                if (info.status === WebEngineView.LoadFailedStatus && engine.view === host)
                    engine.fail("its page didn't load")
            }
            onRenderProcessTerminated: (status, code) => {
                if (engine.view === host)
                    engine.fail("its process ended")
            }
        }
    }
}
