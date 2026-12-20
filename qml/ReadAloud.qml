// Reading a page aloud: one at a time, for every window. The page's side
// (data/speech/page.js) finds the sentences and marks the one being read,
// Speech says what sounds they are, and SpeechEngine speaks them. Only when
// it's switched on in Settings, and only what the user asks for.
import QtQuick
import QtWebEngine
import Hermod

QtObject {
    id: reader

    property SpeechEngine engine: SpeechEngine {
        onBegan: (job, seconds) => reader.began(job, seconds)
        onEnded: job => reader.ended(job)
        onBroken: problem => reader.fail("The voice stopped. Try again.")
    }

    property bool active: false
    property bool paused: false
    property bool speaking: false       // it's heard (or paused): no longer getting ready
    property var tab: null              // whose text it is
    property var page: null             // its view: the page, or its reader view
    property bool plain: false          // a text without a place in the page (a frame's)
    property string language: ""
    property string voice: ""
    property string problem: ""
    // There's no voice for the language on this computer yet.
    readonly property bool needsVoice: active && voice === ""
    property int count: 0
    property int index: 0               // the sentence that's read

    // Two sentences are made ready ahead of the one that's heard.
    property var texts: ({})            // index -> [text, whether it ends a paragraph]
    property var jobs: ({})             // job -> index: with the engine, or on its way
    property int sent: -1               // the last one on its way
    property bool asking: false         // the page for texts, or espeak-ng for sounds
    property int nextJob: 1
    property int run: 0                 // tells answers of an earlier start apart
    property bool afresh: false         // the engine has lost what was playing

    readonly property var speeds: [0.75, 1, 1.25, 1.5, 1.75, 2]
    readonly property real speed: speeds.indexOf(Prefs.values.readSpeed) >= 0 ? Prefs.values.readSpeed : 1

    // ---- what to read

    // how: "screen", "point" (x, y in the page) or "selection" (text: the
    // same, in case it's in a frame, where the page's script can't see it).
    function start(t, how, x, y, text) {
        if (!Prefs.values.readAloud || !t || t.isNewTab)
            return
        stop()
        if (!Speech.possible()) {
            t.browser.showNotice("Reading aloud needs the program espeak-ng")
            return
        }
        const v = t.readerView || t.view, mine = ++run, asked = Date.now()
        const color = Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 1)
        const mark = "rgb(" + [color.r, color.g, color.b].map(c => Math.round(c * 255)).join(" ") + " / 0.35)"
        v.runJavaScript(Speech.pageScript() + "\nwindow.__hermodRead.begin(" + JSON.stringify(how) + "," + Number(x || 0) + "," + Number(y || 0) + "," + JSON.stringify(mark) + ")",
                        WebEngineScript.ApplicationWorld, function (json) {
            if (mine !== reader.run)
                return
            let found = null
            try { found = JSON.parse(json) } catch (e) {}
            if (Backend.debugConsole())
                console.log("[speech] found in", Date.now() - asked, "ms:", found && found.sample ? JSON.stringify(found.sample.substring(0, 500)) : "nothing")
            if (found && found.count > 0)
                reader.begin(t, v, found)
            else if (how === "selection" && text)
                reader.startText(t, v, text)
            else
                t.browser.showNotice("No text to read was found on this page")
        })
    }
    function startText(t, v, text) {
        const mine = run
        v.runJavaScript("window.__hermodRead.split(" + JSON.stringify(text) + ")", WebEngineScript.ApplicationWorld, function (json) {
            if (mine !== reader.run)
                return
            let list = []
            try { list = JSON.parse(json) || [] } catch (e) {}
            if (list.length === 0)
                return
            const all = {}
            list.forEach((s, i) => all[i] = [s, i === list.length - 1])
            reader.texts = all
            reader.plain = true
            reader.begin(t, v, { count: list.length, index: 0, lang: "", sample: text })
        })
    }
    function begin(t, v, found) {
        tab = t
        page = v
        count = found.count
        index = found.index
        sent = index - 1
        language = languageOf(found.sample || "", found.lang || "")
        voice = Speech.voiceFor(language, chosenFor(language))
        active = true
        if (Backend.debugConsole())
            console.log("[speech]", count, "sentences from", index, "in", language, "with", voice || "no voice yet")
        fill()
    }
    function languageOf(text, declared) {
        const first = declared.split(/[-_]/)[0].toLowerCase()
        const said = first === "no" || first === "nn" ? "nb" : first
        // Languages with a voice that the translator can't tell.
        if (Speech.speaks(said) && !Translator.knows(said))
            return said
        return Translator.languageOf(text, declared) || said || Translator.systemLanguage()
    }

    // ---- the user's voices (Prefs.readVoices), one for each language

    function chosenFor(lang) {
        return Prefs.values.readVoices.split(",").find(id => Speech.voice(id).lang === lang) || ""
    }
    function voiceOf(lang) { return Speech.voiceFor(lang, chosenFor(lang)) }
    function choose(id) {
        const lang = Speech.voice(id).lang
        if (!lang)
            return
        Prefs.values.readVoices = Prefs.values.readVoices.split(",").filter(v => v !== "" && Speech.voice(v).lang !== lang).concat([id]).join(",")
        if (active && language === lang && voice !== id && Speech.installed(id)) {
            voice = id
            go(index)
        }
    }
    // The page is in another language than it seemed.
    function setLanguage(lang) {
        if (!active || lang === language)
            return
        language = lang
        voice = voiceOf(lang)
        go(index)
    }
    property Connections voicesChange: Connections {
        target: Speech
        function onChanged() {
            if (!reader.active || Speech.installed(reader.voice))
                return
            const was = reader.voice
            reader.voice = reader.voiceOf(reader.language)
            if (reader.voice !== was)
                reader.go(reader.index)
        }
        // The one just fetched is the one wanted.
        function onFetched(id) { reader.choose(id) }
        function onSounded(job, parts, problem) { reader.sounded(job, parts, problem) }
        function onSampled(id, problem) { reader.sampled(id, problem) }
    }

    // ---- going on

    function fill() {
        if (!active || voice === "" || problem !== "" || asking)
            return
        const i = sent + 1, mine = run
        if (i >= count || i > index + 2)
            return
        stuck.restart()
        asking = true
        if (!texts[i]) {
            page.runJavaScript("window.__hermodRead ? window.__hermodRead.texts(" + i + ", 20) : '[]'", WebEngineScript.ApplicationWorld, function (json) {
                if (mine !== reader.run)
                    return
                let list = []
                try { list = JSON.parse(json) || [] } catch (e) {}
                reader.asking = false
                if (list.length === 0) {
                    reader.stop()
                    return
                }
                list.forEach((s, k) => reader.texts[i + k] = s)
                reader.fill()
            })
            return
        }
        const job = nextJob++
        jobs[job] = i
        Speech.sounds(job, voice, texts[i][0])
    }
    function sounded(job, parts, trouble) {
        if (!(job in jobs))
            return
        const i = jobs[job]
        asking = false
        sent = i
        if (trouble !== "") {
            fail(trouble)
            return
        }
        if (parts.length === 0) {
            // Nothing in it can be said.
            delete jobs[job]
            if (Object.keys(jobs).length === 0)
                index = i
            over()
        } else {
            engine.say(job, { voice: voice, speaker: Speech.voice(voice).speaker, parts: parts, speed: speed, pause: texts[i][1] ? 0.5 : 0.15 })
            if (paused)
                engine.pause()
        }
        fill()
    }
    function began(job, seconds) {
        if (job === sampleJob) {
            stuck.stop()
            return
        }
        if (!(job in jobs))
            return
        index = jobs[job]
        speaking = true
        stuck.interval = (seconds + 60) * 1000
        stuck.restart()
        // The ones read already aren't needed any more.
        delete texts[index - 30]
        if (!plain)
            page.runJavaScript("window.__hermodRead && window.__hermodRead.show(" + index + ")", WebEngineScript.ApplicationWorld)
        if (Backend.debugConsole())
            console.log("[speech] reading", index, JSON.stringify(texts[index][0]))
        fill()
    }
    function ended(job) {
        if (job === sampleJob) {
            sampleJob = 0
            listening = ""
            engine.rest()
            return
        }
        delete jobs[job]
        over()
    }
    function over() {
        if (active && sent >= count - 1 && Object.keys(jobs).length === 0) {
            if (Backend.debugConsole())
                console.log("[speech] done")
            stop()
        }
    }
    // Nothing is heard for far too long.
    property Timer stuck: Timer {
        interval: 60000
        running: false
        onTriggered: if (reader.active && !reader.paused || reader.sampleJob !== 0) reader.fail("The voice doesn't answer.")
    }

    // ---- the controls

    function go(i) {
        if (!active)
            return
        ++run
        engine.stop()
        sampleJob = 0
        listening = ""
        jobs = ({})
        asking = false
        paused = false
        speaking = false
        afresh = false
        problem = ""
        stuck.interval = 60000
        index = Math.max(0, Math.min(count - 1, i))
        sent = index - 1
        if (!plain && !texts[index])
            texts = ({})
        fill()
    }
    function next() { if (index < count - 1) go(index + 1); else stop() }
    function previous() { go(index - 1) }
    function toggle() {
        if (!active)
            return
        if (problem !== "" || paused && (afresh || !engine.loaded)) {
            go(index)
            return
        }
        paused = !paused
        if (paused) {
            stuck.stop()
            engine.pause()
        } else {
            stuck.restart()
            engine.resume()
        }
    }
    function setSpeed(value) {
        Prefs.values.readSpeed = value
        if (active && !paused)
            go(index)
        else
            afresh = true
    }
    // gone: so is the page, and nothing is asked of it.
    function stop(gone) {
        ++run
        stuck.stop()
        if (active && !plain && page && !gone)
            page.runJavaScript("window.__hermodRead && window.__hermodRead.end()", WebEngineScript.ApplicationWorld)
        if (active || listening !== "")
            engine.stop()
        active = false
        paused = false
        speaking = false
        afresh = false
        plain = false
        tab = null
        page = null
        problem = ""
        texts = ({})
        jobs = ({})
        asking = false
        sampleJob = 0
        listening = ""
    }
    // That tab's page (or its reader view) is covered by another, or gone.
    function left(t, gone) {
        if (active && tab === t)
            stop(gone)
    }
    function fail(message) {
        stuck.stop()
        ++run
        jobs = ({})
        asking = false
        sampleJob = 0
        listening = ""
        speaking = false
        if (active)
            problem = message
    }

    // ---- hearing what a voice is like

    property string listening: ""       // the voice
    property int sampleJob: 0
    function listen(id) {
        if (listening !== "") {
            const same = listening === id
            listening = ""
            sampleJob = 0
            engine.stop()
            if (same)
                return
        }
        if (active) {
            paused = true
            afresh = true
            stuck.stop()
            jobs = ({})
            asking = false
            ++run
            engine.stop()
        }
        listening = id
        Speech.sample(id)
    }
    function sampled(id, trouble) {
        if (listening !== id || sampleJob !== 0)
            return
        if (trouble !== "") {
            listening = ""
            return
        }
        sampleJob = nextJob++
        stuck.interval = 60000
        stuck.restart()
        engine.play(sampleJob, id)
    }

    property Connections switchedOff: Connections {
        target: Prefs.values
        function onReadAloudChanged() {
            if (!Prefs.values.readAloud) {
                reader.stop()
                reader.engine.unload()
            }
        }
    }
}
