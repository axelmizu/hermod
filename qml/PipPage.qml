// Picture-in-picture, between Hermod and the page: finds the video among the
// page's frames and lifts it over the page (data/pip.js does it there).
import QtQuick
import QtWebEngine
import Hermod

QtObject {
    id: page

    required property var view
    // The frame with the lifted video, and the frames around it, the page itself last.
    property var frame: null
    property var around: []

    function run(f, call, callback) {
        f.runJavaScript("window.__hermodPip ? JSON.stringify(window.__hermodPip." + call + ") : null", WebEngineScript.ApplicationWorld,
                        function (json) {
            let result = null
            try {
                result = json ? JSON.parse(json) : null
            } catch (e) {
                result = null
            }
            if (callback)
                callback(result)
        })
    }
    // Every frame, each with the frames around it, nearest first.
    function frames() {
        const out = []
        const walk = (f, outside) => {
            if (!f.isValid || out.length >= 60)
                return
            out.push({ frame: f, around: outside })
            for (const inner of f.children)
                walk(inner, [f].concat(outside))
        }
        walk(view.mainFrame, [])
        return out
    }
    // Looks for a video: the one at src if there is one, or one that plays,
    // or the largest. Calls back with { frame, around, offer } or null. A
    // frame that doesn't answer (it's busy, or gone) isn't waited for.
    function find(src, callback) {
        const list = frames()
        const found = []
        let waiting = list.length, done = false
        const finish = () => {
            if (done)
                return
            done = true
            patience.stop()
            found.sort((a, b) => b.look.asked - a.look.asked || b.look.playing - a.look.playing || b.look.area - a.look.area)
            callback(found.length ? { frame: found[0].frame, around: found[0].around, offer: found.some(f => f.look.offer) } : null)
        }
        patience.finish()
        patience.finish = finish
        patience.restart()
        for (const f of list) {
            // With a callback always: without one, a frame takes the world for
            // it, and runs the script among the page's own.
            f.frame.runJavaScript(Pip.script(), WebEngineScript.ApplicationWorld, () => {})
            run(f.frame, "look(" + JSON.stringify(src || "") + ")", function (look) {
                if (look)
                    found.push({ frame: f.frame, around: f.around, look: look })
                if (--waiting === 0)
                    finish()
            })
        }
    }
    property Timer patience: Timer {
        property var finish: () => {}
        interval: 1200
        onTriggered: finish()
    }

    // Lifts the video, and the frames it's in. Calls back with the size of
    // its picture, or null.
    function take(src, callback) {
        find(src, function (found) {
            if (!found) {
                callback(null)
                return
            }
            page.run(found.frame, "take(" + JSON.stringify(src || "") + ")", function (shape) {
                if (!shape) {
                    callback(null)
                    return
                }
                page.frame = found.frame
                page.around = found.around
                const next = (i, place) => {
                    if (i === found.around.length) {
                        callback(shape)
                        return
                    }
                    page.run(found.around[i], "takeFrame(" + Number(place) + ")", function (outer) {
                        if (outer) {
                            next(i + 1, outer.place)
                        } else {
                            page.putBack()
                            callback(null)
                        }
                    })
                }
                next(0, shape.place)
            })
        })
    }
    function resize(width, height) {
        if (!frame)
            return
        const z = view.zoomFactor || 1
        run(view.mainFrame, "resize(" + width / z + ", " + height / z + ")")
    }
    function state(callback) {
        if (frame && frame.isValid)
            run(frame, "state()", callback)
        else if (frame)
            callback(null)   // the page took the frame away
    }
    function act(name, value) { if (frame) run(frame, "act(" + JSON.stringify(name) + ", " + Number(value || 0) + ")") }
    function putBack() {
        if (!frame)
            return
        for (const f of [frame].concat(around))
            if (f.isValid)
                run(f, "putBack()")
        frame = null
        around = []
    }
}
