// Translating a tab's page, on this computer (Translator, TranslateEngine).
// The page's side is data/translate/page.js: it hands over the text that
// shows, and puts the translation in its place. Only when asked to, or for
// a language the user chose to always translate.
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
            page.language = Translator.languageOf(seen.text, seen.lang)
            page.log("the page is in " + (page.language || "?") + ", says " + (seen.lang || "nothing"))
            // Web apps bring their text later: again in 1, 2, 4, ... seconds.
            if ((page.language === "" || seen.text.length < 100) && page.looks < 6) {
                page.again.interval = 1000 * Math.pow(2, page.looks++)
                page.again.restart()
            }
            const into = Prefs.translateInto()
            if (Prefs.listed("translateAlways", page.language) && !page.declined && page.stage === "" && page.language !== into
                    && Translator.route(page.language, into).ready)
                page.start(page.language, into)
        })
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
        view.runJavaScript(Translator.pageScript() + "\n;window.__hermodTranslate.start(" + JSON.stringify(from) + "," + JSON.stringify(to) + ")",
                           WebEngineScript.ApplicationWorld, function () {
            if (now !== page.run)
                return
            page.asking = false
            page.more()
        })
    }
    // The next bit of text, if there's any near what shows.
    function more() {
        if (!active || asking)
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
                    page.log("failed: " + problem)
                    page.showOriginal()
                    page.problem = "The translator stopped. Try again."
                    Translator.refresh()
                    if (page.tab.visible)
                        page.tab.browser.showNotice("The translator stopped, so this is the original again")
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
    function showOriginal() {
        if (stage === "fetching" && Translator.download.active)
            Translator.cancel()
        ++run
        asking = false
        declined = true
        stage = ""
        engine.forget(page)
        view.runJavaScript("window.__hermodTranslate && window.__hermodTranslate.stop()", WebEngineScript.ApplicationWorld, function () {})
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
