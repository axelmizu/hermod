// Picture-in-picture, the page's side (PipPage.qml runs it, in a world of its
// own the page's scripts can't reach, and only where it's needed). The engine
// has no picture-in-picture, so Hermod moves the tab's live view into a small
// window, and this lifts the video over its page: into the top layer (as a
// popover, which takes nobody's click), at the top left, exactly the window's
// size. The page keeps its own size, so nothing on it moves or reloads.
//
// A video in a frame (a player set into an article): the video fills its
// frame, and the frame is lifted the same way in the page around it.
(function () {
    "use strict"
    if (window.__hermodPip)
        return
    const MARK = "data-hermod-pip"
    const outermost = window.parent === window
    let size = { width: 480, height: 270 }
    let held = null   // the lifted element, and what it was like

    // Every element of that kind, also inside open shadow roots.
    function all(name, root, found) {
        found = found || []
        for (const e of (root || document).querySelectorAll("*")) {
            if (e.localName === name)
                found.push(e)
            if (e.shadowRoot)
                all(name, e.shadowRoot, found)
        }
        return found
    }
    const isPlaying = v => !v.paused && !v.ended && v.readyState > 1
    function area(v) {
        const r = v.getBoundingClientRect()
        return r.width * r.height
    }
    // The video meant: the one right-clicked (src), or the one playing, or
    // the largest. Not one without a picture, or too small to be watched.
    function best(src) {
        const videos = all("video").filter(v => v.videoWidth > 0 && v.videoHeight > 0)
        const asked = src ? videos.filter(v => v.currentSrc === src) : []
        const list = asked.length ? asked : videos.filter(v => area(v) >= 120 * 68 && v.checkVisibility())
        return list.sort((a, b) => isPlaying(b) - isPlaying(a) || area(b) - area(a))[0] || null
    }
    // A silent clip that plays by itself over and over is decoration: no
    // button is shown for it (the menu and the shortcut still work).
    const isDecoration = v => v.muted && !v.controls && (v.loop || v.autoplay)

    function css() {
        const width = outermost ? size.width + "px" : "100vw", height = outermost ? size.height + "px" : "100vh"
        const rules = {
            position: "fixed", inset: "0 auto auto 0", width: width, height: height, "z-index": "2147483647",
            "min-width": "0", "min-height": "0", "max-width": "none", "max-height": "none", "aspect-ratio": "auto",
            margin: "0", padding: "0", border: "0", outline: "0", "border-radius": "0", "box-shadow": "none",
            display: "block", float: "none", visibility: "visible", opacity: "1", overflow: "hidden", background: "#000",
            "object-fit": "contain", "object-position": "50% 50%", transform: "none", translate: "none", rotate: "none",
            scale: "none", "clip-path": "none", "mask-image": "none", transition: "none", animation: "none"
        }
        return "[" + MARK + "] {" + Object.keys(rules).map(k => k + ": " + rules[k] + " !important").join("; ") + "}"
    }
    function lift(e) {
        const root = e.getRootNode()
        const sheet = new CSSStyleSheet()
        sheet.replaceSync(css())
        held = { element: e, root: root, sheet: sheet, controls: e.hasAttribute("controls"), popover: e.getAttribute("popover"),
                 x: window.scrollX, y: window.scrollY }
        root.adoptedStyleSheets = [...root.adoptedStyleSheets, sheet]
        e.setAttribute(MARK, "")
        // The little window has its own buttons.
        e.removeAttribute("controls")
        show()
        watcher.observe(root, { childList: true, subtree: true })
    }
    // Players swap their video for another (after an advert, say): the new
    // one is lifted as soon as the old one is gone. True if one is up.
    function follow() {
        if (!held || held.element.isConnected || held.element.localName !== "video")
            return !!held && held.element.isConnected
        const other = best("")
        if (!other)
            return false
        putBack()
        lift(other)
        return true
    }
    const watcher = new MutationObserver(() => { if (held && !held.element.isConnected) follow() })
    // In the top layer nothing around it can cover, cut off or shrink it. If
    // the page won't have that, the style above still does most of it.
    function show() {
        const e = held.element
        try {
            if (e.popover !== "manual")
                e.popover = "manual"
            if (!e.matches(":popover-open"))
                e.showPopover()
        } catch (error) {
        }
    }
    function putBack() {
        if (!held)
            return
        const h = held, e = h.element
        held = null
        watcher.disconnect()
        try {
            if (e.matches(":popover-open"))
                e.hidePopover()
        } catch (error) {
        }
        if (h.popover === null)
            e.removeAttribute("popover")
        else
            e.setAttribute("popover", h.popover)
        if (h.controls)
            e.setAttribute("controls", "")
        e.removeAttribute(MARK)
        h.root.adoptedStyleSheets = h.root.adoptedStyleSheets.filter(s => s !== h.sheet)
        window.scrollTo({ left: h.x, top: h.y, behavior: "instant" })
    }
    // Sound only starts on a page someone has pressed something on (without
    // that, the engine refuses, or pauses what is unmuted). A press in the
    // little window is passed on (Backend.pressForPage), and may take a moment.
    function whenPressed(then) {
        let tries = 0
        const look = () => navigator.userActivation.hasBeenActive || ++tries > 12 ? then() : setTimeout(look, 25)
        look()
    }
    // Which of the frames of the page around it this one is.
    function place() {
        for (let i = 0; !outermost && i < window.parent.length; i++)
            if (window.parent[i] === window)
                return i
        return -1
    }

    const api = {
        look(src) {
            const v = best(src)
            return v ? { playing: isPlaying(v), area: area(v), asked: !!src && v.currentSrc === src, offer: !isDecoration(v) } : null
        },
        // Lifts the video. Says how large its picture is, and where this frame is.
        take(src) {
            putBack()
            const v = best(src)
            if (!v)
                return null
            const shape = { width: v.videoWidth, height: v.videoHeight, place: place() }
            lift(v)
            return shape
        },
        // Lifts the frame with the video in it.
        takeFrame(index) {
            putBack()
            const frame = index < 0 ? null : all("iframe").find(f => f.contentWindow && f.contentWindow === window[index])
            if (!frame)
                return null
            lift(frame)
            return { place: place() }
        },
        resize(width, height) {
            size = { width: width, height: height }
            if (held)
                held.sheet.replaceSync(css())
        },
        // What the little window shows; null once the video is gone.
        state() {
            if (!follow())
                return null
            show()
            const v = held.element
            return { playing: !v.paused && !v.ended, ended: v.ended, time: v.currentTime, muted: v.muted || v.volume === 0,
                     duration: isFinite(v.duration) ? v.duration : 0, pressed: navigator.userActivation.hasBeenActive,
                     width: v.videoWidth, height: v.videoHeight }
        },
        act(name, value) {
            const v = held && held.element
            if (!v || !(v instanceof HTMLVideoElement))
                return
            const end = isFinite(v.duration) ? v.duration : Infinity
            if (name === "play")
                whenPressed(() => v.play().catch(() => {}))
            else if (name === "pause")
                v.pause()
            else if (name === "seek")
                v.currentTime = Math.max(0, Math.min(end, value))
            else if (name === "skip")
                v.currentTime = Math.max(0, Math.min(end, v.currentTime + value))
            else if (name === "mute" && value === 1)
                v.muted = true
            else if (name === "mute")
                whenPressed(() => {
                    v.muted = false
                    if (v.volume === 0)
                        v.volume = 1
                })
        },
        putBack: putBack
    }
    Object.defineProperty(window, "__hermodPip", { value: Object.freeze(api) })
})()
