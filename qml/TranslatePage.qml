// Translating a tab's page, on this computer (Translator, TranslateEngine).
// The page's side is data/translate/page.js: it hands over the text that
// shows, and puts the translation in its place. Only when asked to, or for
// a language the user chose to always translate. Frames in the page are asked
// one by one, each on its own.
import QtQuick
import QtWebEngine
import Hermod

QtObject {
    id: page

    property var tab
    readonly property var view: tab.view
    readonly property var engine: tab.browser ? tab.browser.app.translator : null
    readonly property bool possible: !tab.isNewTab && /^(https?|file):/.test(tab.url) && !/\.pdf$/i.test(tab.url.split(/[?#]/)[0])

    property string language: ""   // what the page is in, once known
    property string own: ""        // the same, without what a frame in it says
    property int told: 0           // how much text said so
    // The page around a frame is in the right language already.
    property bool onlyFrames: false
    property string stage: ""      // "", "fetching" (a language), "working", "done"
    property string problem: ""    // why it didn't work
    property string from: ""
    property string to: ""
    readonly property bool active: stage === "working" || stage === "done"

    // Worth a button in the address bar.
    readonly property bool offer: {
        if (active || stage !== "")
            return true
        const into = Prefs.translateInto()
        return possible && Prefs.values.translateOffer && language !== "" && language.split("-")[0] !== into.split("-")[0]
            && !Translator.speaks(language) && !Prefs.listed("translateNever", language) && Translator.knows(language)
    }

    property int run: 0            // tells answers for an earlier page apart
    property bool asking: false
    property int looks: 0          // at a page that has little text yet
    property bool declined: false  // the original was asked for

    function log(what) {
        if (Backend.debugConsole())
            console.log("[translate]", what)
    }
    // Another page loads.
    function reset() {
        ++run
        again.stop()
        asking = false
        declined = false
        language = ""
        own = ""
        told = 0
        onlyFrames = false
        problem = ""
        stage = ""
        if (engine)
            engine.forget(page)
    }
    // A page has loaded, or a web app went to another: what is it in?
    function arrived() {
        looks = 0
        look()
    }
    function look() {
        if (!possible || active)
            return
        const now = run
        view.runJavaScript(Translator.pageScript() + "\n;JSON.stringify(window.__hermodTranslate.look())", WebEngineScript.ApplicationWorld, function (json) {
            if (now !== page.run || page.active || !json)
                return
            const seen = JSON.parse(json)
            page.own = Translator.languageOf(seen.text, seen.lang)
            page.told = seen.text.length
            page.language = page.own
            page.log("the page is in " + (page.language || "?") + ", says " + (seen.lang || "nothing"))
            // Web apps bring their text later: again in 1, 2, 4, ... seconds.
            if ((page.language === "" || seen.text.length < 100) && page.looks < 6) {
                page.again.interval = 1000 * Math.pow(2, page.looks++)
                page.again.restart()
            }
            page.always()
            page.lookInFrames(seen.text.length < 100)
        })
    }
    // A page with hardly any text of its own is in the language of the frame
    // with the most. Else a frame only counts if it's a large part of a page
    // that needn't be translated itself: an article set into it.
    function lookInFrames(bare) {
        const into = Prefs.translateInto()
        if (!bare && own !== into)
            return
        const now = run
        for (const f of frames()) {
            if (!bare && f.size.width * f.size.height < view.width * view.height / 4)
                continue
            ask(f, "look()", function (seen) {
                if (now !== page.run || page.active || !seen || seen.text.length < (bare ? Math.max(100, page.told) : 200))
                    return
                const found = Translator.languageOf(seen.text, seen.lang)
                if (found === "" || !bare && found === into)
                    return
                page.told = seen.text.length
                page.language = found
                page.log("a frame is in " + found)
                page.always()
            })
        }
    }
    function always() {
        const into = Prefs.translateInto()
        if (Prefs.listed("translateAlways", language) && !declined && stage === "" && language !== into && Translator.route(language, into).ready)
            start(language, into)
    }
    function start(source, target) {
        if (!possible)
            return
        problem = ""
        if (active)
            showOriginal()
        from = source
        to = target
        declined = false
        const way = Translator.route(source, target)
        if (!way.possible) {
            problem = "This language can't be translated"
            return
        }
        if (!way.ready) {
            stage = "fetching"
            Translator.prepare(source, target)
            return
        }
        begin()
    }
    function begin() {
        stage = "working"
        asking = true
        const now = run
        log(from + " to " + to)
        onlyFrames = own === to
        if (onlyFrames) {
            stage = "done"
            asking = false
            visitFrames()
            return
        }
        view.runJavaScript(Translator.pageScript() + "\n;window.__hermodTranslate.start(" + JSON.stringify(from) + "," + JSON.stringify(to) + ")",
                           WebEngineScript.ApplicationWorld, function () {
            if (now !== page.run)
                return
            page.asking = false
            page.more()
            page.visitFrames()
        })
    }
    // The next bit of text, if there's any near what shows.
    function more() {
        if (!active || asking || onlyFrames)
            return
        asking = true
        const now = run
        view.runJavaScript("window.__hermodTranslate ? JSON.stringify(window.__hermodTranslate.take(1200)) : ''", WebEngineScript.ApplicationWorld, function (json) {
            if (now !== page.run)
                return
            const got = json ? JSON.parse(json) : null
            if (!got) {
                page.asking = false
                page.stage = ""   // the page went away
                return
            }
            if (got.list.length === 0) {
                page.asking = false
                page.stage = "done"
                return
            }
            page.stage = "working"
            const ids = got.list.map(u => u[0])
            page.engine.translate(page, Translator.route(page.from, page.to).steps, got.list.map(u => u[1]), function (texts, problem) {
                if (now !== page.run)
                    return
                if (!texts) {
                    page.gaveUp(problem)
                    return
                }
                page.view.runJavaScript("window.__hermodTranslate && window.__hermodTranslate.put(" + JSON.stringify(ids.map((id, i) => [id, texts[i]])) + ")",
                                        WebEngineScript.ApplicationWorld, function () {
                    if (now !== page.run)
                        return
                    page.asking = false
                    page.more()
                })
            })
        })
    }
    function gaveUp(why) {
        log("failed: " + why)
        showOriginal()
        problem = "The translator stopped. Try again."
        Translator.refresh()
        if (tab.visible)
            tab.browser.showNotice("The translator stopped, so this is the original again")
    }

    // ---- frames in the page

    // All of them, also those inside others; not the page itself.
    function frames() {
        const out = []
        const walk = outer => {
            for (const f of outer.children)
                if (f.isValid && out.length < 60) {
                    out.push(f)
                    walk(f)
                }
        }
        walk(view.mainFrame)
        return out
    }
    // Calls back with what the frame's script answers, or null. A frame that
    // is busy or gone may never answer, so nothing waits for one.
    function ask(f, call, callback) {
        if (!f.isValid)
            return
        const question = "window.__hermodTranslate ? JSON.stringify(window.__hermodTranslate." + call + ") : 'new'"
        f.runJavaScript(question, WebEngineScript.ApplicationWorld, function (json) {
            if (json !== "new") {
                callback(json ? JSON.parse(json) : null)
                return
            }
            if (f.isValid)
                f.runJavaScript(Translator.pageScript() + "\n;" + question, WebEngineScript.ApplicationWorld,
                                again => callback(again && again !== "new" ? JSON.parse(again) : null))
        })
    }
    // In the language that's translated, as far as can be told. Hardly any
    // text (a button, "12 comments") counts as the page's, unless it says not.
    function isOurs(seen) {
        const found = Translator.languageOf(seen.text, seen.lang)
        return found !== "" ? found === from : seen.text !== "" && (seen.lang === "" || seen.lang.split("-")[0].toLowerCase() === from.split("-")[0])
    }
    function visit(f) {
        const now = run
        ask(f, "visit(1200, " + now + ")", function (got) {
            if (now !== page.run || !page.active || !got)
                return
            if (got.look) {
                if (page.isOurs(got.look)) {
                    page.log("a frame too: " + Backend.host(f.url.toString()))
                    page.ask(f, "start(" + JSON.stringify(page.from) + "," + JSON.stringify(page.to) + ")", () => { if (now === page.run) page.visit(f) })
                }
                return
            }
            if (!got.list || got.list.length === 0)
                return
            page.engine.translate(page, Translator.route(page.from, page.to).steps, got.list.map(u => u[1]), function (texts, problem) {
                if (now !== page.run)
                    return
                if (texts)
                    page.ask(f, "put(" + JSON.stringify(got.list.map((u, i) => [u[0], texts[i]])) + ")", () => { if (now === page.run) page.visit(f) })
                else
                    page.gaveUp(problem)
            })
        })
    }
    function visitFrames() { frames().forEach(visit) }
    property Timer rounds: Timer {
        interval: 1000
        repeat: true
        running: page.active && page.tab.visible && !page.tab.asleep
        onTriggered: page.visitFrames()
    }

    function showOriginal() {
        if (stage === "fetching" && Translator.download.active)
            Translator.cancel()
        ++run
        asking = false
        declined = true
        stage = ""
        engine.forget(page)
        const stop = "window.__hermodTranslate && window.__hermodTranslate.stop()"
        view.runJavaScript(stop, WebEngineScript.ApplicationWorld, function () {})
        for (const f of frames())
            f.runJavaScript(stop, WebEngineScript.ApplicationWorld, function () {})
    }

    property Connections fetched: Connections {
        target: Translator
        enabled: page.stage === "fetching"
        function onPrepared(source, target) {
            if (source === page.from && target === page.to)
                page.begin()
        }
        function onFailed(source, target, message) {
            if (source !== page.from || target !== page.to)
                return
            page.stage = ""
            page.problem = message
        }
    }
    property Timer again: Timer {
        onTriggered: page.look()
    }
    // What the page adds, or is scrolled to.
    property Timer poll: Timer {
        interval: 500
        repeat: true
        running: page.stage === "done" && page.tab.visible && !page.tab.asleep
        onTriggered: page.more()
    }
    Component.onDestruction: if (engine) engine.forget(page)
}
