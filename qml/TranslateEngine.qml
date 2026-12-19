// The offline translator at work: Mozilla's engine in a page of its own that
// nobody sees (data/translate/engine.html), with a profile that's kept in
// memory and can't reach the network (Translator.attach). Started when
// there's something to translate, and gone again after a few idle minutes,
// with the memory it took.
import QtQuick
import QtWebChannel
import QtWebEngine
import Hermod

QtObject {
    id: engine

    property var view: null
    property bool ready: false
    property int nextId: 1
    property var jobs: ({})   // id -> { owner, steps, texts, done, sent }
    readonly property int waiting: Object.keys(jobs).length

    // texts (marked up, see data/translate/page.js) by way of steps
    // (Translator.route); then done(texts), or done(null, problem).
    function translate(owner, steps, texts, done) {
        const id = nextId++
        const all = Object.assign({}, jobs)
        all[id] = { owner: owner, steps: steps, texts: texts, done: done, sent: false, at: Date.now() }
        jobs = all
        idle.stop()
        stuck.restart()
        if (!view)
            view = viewComponent.createObject(null)
        send()
    }
    // Its answers aren't wanted any more.
    function forget(owner) {
        const left = {}
        for (const id in jobs)
            if (jobs[id].owner !== owner)
                left[id] = jobs[id]
        jobs = left
        rest()
    }

    function send() {
        if (!ready)
            return
        for (const id in jobs)
            if (!jobs[id].sent) {
                jobs[id].sent = true
                view.runJavaScript("engine.run(" + Number(id) + "," + JSON.stringify(jobs[id].steps) + "," + JSON.stringify(jobs[id].texts) + ")")
            }
    }
    function answer(id, texts, problem) {
        const job = jobs[id]
        if (!job)
            return
        const left = Object.assign({}, jobs)
        delete left[id]
        jobs = left
        stuck.restart()
        rest()
        if (Backend.debugConsole())
            console.log("[translate]", job.texts.length, "texts,", job.texts.join("").length, "characters in", Date.now() - job.at, "ms")
        job.done(texts, problem)
    }
    function rest() {
        if (waiting === 0) {
            stuck.stop()
            if (view)
                idle.restart()
        }
    }
    // It stopped or hangs: everybody is told, and the next one starts afresh.
    function fail(problem) {
        console.warn("translator:", problem)
        unload()
        const lost = jobs
        jobs = ({})
        for (const id in lost)
            lost[id].done(null, problem)
    }
    function unload() {
        ready = false
        idle.stop()
        stuck.stop()
        const old = view
        view = null
        if (old)
            old.destroy()
        if (Backend.debugConsole())
            console.log("[translate] engine unloaded")
    }

    property Timer idle: Timer {
        interval: Translator.idleSeconds() * 1000
        onTriggered: engine.unload()
    }
    property Timer stuck: Timer {
        interval: 90000
        onTriggered: engine.fail("no answer")
    }

    property QtObject bridge: QtObject {
        WebChannel.id: "hermodEngine"
        function ready() {
            if (Backend.debugConsole())
                console.log("[translate] engine page ready")
            engine.ready = true
            engine.send()
        }
        function done(id, json, problem) {
            const texts = JSON.parse(json)
            engine.answer(id, Array.isArray(texts) ? texts : null, problem)
        }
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
                Translator.attach(p)
                return p
            }
            webChannel: engine.channel
            webChannelWorld: WebEngineScript.MainWorld
            backgroundColor: "transparent"
            url: "hermod-translate://engine/engine.html"
            onJavaScriptConsoleMessage: (level, message, line, source) => {
                if (Backend.debugConsole() || level === WebEngineView.ErrorMessageLevel)
                    console.log("[translator]", message, "(" + source + ":" + line + ")")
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
