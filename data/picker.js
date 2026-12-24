// Hiding part of a page yourself (Tab.startPicking, HideBar). Runs in
// Hermod's isolated world: the part under the pointer is outlined, a click
// chooses it, and Hermod's bar (outside the page) asks status() what was
// chosen and says yes or no. Only real clicks and keys count (isTrusted), so
// the page can't choose for the user, and clicks while choosing don't reach
// the page.
(() => {
    if (window.__hermodPicker) {
        window.__hermodPicker.start();
        return;
    }

    let phase = "off";        // "pointing", then "chosen"
    let pointed = null;       // under the pointer
    let stack = [];           // what was chosen, then each "bigger" step
    let selector = "";
    let matches = [];

    const holder = document.createElement("hermod-picker");
    holder.style.cssText = "all: initial; position: fixed; inset: 0; z-index: 2147483647; pointer-events: none;";
    const root = holder.attachShadow({ mode: "closed" });
    const style = document.createElement("style");
    style.textContent =
        ".box { position: fixed; box-sizing: border-box; pointer-events: none; border-radius: 3px;"
        + " border: 2px solid #4ea8de; background: rgba(78, 168, 222, 0.16); }"
        + ".box.chosen { border-color: #e5484d; background: rgba(229, 72, 77, 0.28); }";
    root.appendChild(style);
    let boxes = [];

    // ---- a selector that finds the chosen part, and nothing else

    // Names a site's tools make up anew for every version (css-1x2y3z,
    // Header_title__3xYzQ, ad-182736): no use for next time.
    const madeUp = (name) => name.length > 40 || /\d{3,}/.test(name) || /^(css|sc|jsx|emotion|svelte)-/i.test(name)
        || /__[A-Za-z0-9-]{4,}$/.test(name) || (/\d/.test(name) && /[a-z][A-Z]|[A-Z][a-z]+[A-Z]/.test(name));
    const count = (sel) => {
        try {
            return document.querySelectorAll(sel).length;
        } catch (e) {
            return -1;
        }
    };
    const idOf = (el) => (el.id && !madeUp(el.id) && count("#" + CSS.escape(el.id)) === 1 ? "#" + CSS.escape(el.id) : "");
    const partOf = (el) => {
        let sel = CSS.escape(el.localName);
        const names = [...el.classList].filter((c) => !madeUp(c)).slice(0, 3);
        sel += names.map((c) => "." + CSS.escape(c)).join("");
        if (names.length === 0) {
            for (const attr of ["role", "aria-label", "data-testid", "name", "type"]) {
                const value = el.getAttribute(attr);
                if (value && value.length < 60) {
                    sel += "[" + attr + "=\"" + CSS.escape(value) + "\"]";
                    break;
                }
            }
        }
        return sel;
    };
    const numberOf = (el) => {
        let n = 1;
        for (let s = el.previousElementSibling; s; s = s.previousElementSibling)
            if (s.localName === el.localName)
                n++;
        return n;
    };
    const top = (el) => !el || el === document.body || el === document.documentElement;
    const only = (sel, el) => count(sel) === 1 && document.querySelector(sel) === el;
    function selectorFor(el) {
        // By names, from the part up to something with an id of its own.
        let path = [];
        for (let e = el, depth = 0; !top(e) && depth < 12; e = e.parentElement, depth++) {
            const id = idOf(e);
            path.unshift(id || partOf(e));
            const sel = path.join(" > ");
            if (only(sel, el))
                return sel;
            if (id)
                break;
        }
        // The same, with each one's place among its kind where it's needed.
        path = [];
        for (let e = el, depth = 0; !top(e) && depth < 12; e = e.parentElement, depth++) {
            const id = idOf(e);
            path.unshift(id || partOf(e) + ":nth-of-type(" + numberOf(e) + ")");
            const sel = path.join(" > ");
            if (only(sel, el))
                return sel;
            if (id)
                break;
        }
        const sel = "body > " + path.join(" > ");
        return only(sel, el) ? sel : "";
    }

    // What it is, in a few words, for Hermod's list.
    function labelFor(el) {
        const name = el.localName;
        if (name === "img")
            return el.alt ? "Picture “" + el.alt.trim().slice(0, 50) + "”" : "Picture";
        if (name === "iframe") {
            try {
                return "Frame from " + new URL(el.src, location.href).host;
            } catch (e) {
                return "Frame";
            }
        }
        if (name === "video")
            return "Video";
        const text = (el.innerText || el.textContent || "").trim().replace(/\s+/g, " ");
        if (text)
            return "“" + (text.length > 60 ? text.slice(0, 60) + "…" : text) + "”";
        const r = el.getBoundingClientRect();
        return "Empty box, " + Math.round(r.width) + " × " + Math.round(r.height);
    }

    // ---- drawing

    function draw() {
        const shown = phase === "chosen" ? matches : pointed ? [pointed] : [];
        while (boxes.length < shown.length) {
            const b = document.createElement("div");
            b.className = "box";
            root.appendChild(b);
            boxes.push(b);
        }
        boxes.forEach((b, i) => {
            const el = shown[i];
            const r = el ? el.getBoundingClientRect() : null;
            b.style.display = r && r.width > 0 && r.height > 0 ? "block" : "none";
            if (!r)
                return;
            b.className = phase === "chosen" ? "box chosen" : "box";
            b.style.left = r.left + "px";
            b.style.top = r.top + "px";
            b.style.width = r.width + "px";
            b.style.height = r.height + "px";
        });
    }
    let frame = 0;
    const redraw = () => {
        if (!frame)
            frame = requestAnimationFrame(() => {
                frame = 0;
                draw();
            });
    };

    function choose(el) {
        if (top(el) || el === holder)
            return;
        stack = [el];
        update();
    }
    function update() {
        const el = stack[stack.length - 1];
        selector = el ? selectorFor(el) : "";
        matches = selector ? [...document.querySelectorAll(selector)] : [];
        phase = selector ? "chosen" : "pointing";
        redraw();
    }

    // ---- the pointer and keys, only real ones

    const swallow = (e) => {
        if (!e.isTrusted || phase === "off")
            return;
        e.preventDefault();
        e.stopImmediatePropagation();
    };
    const listeners = {
        mousemove: (e) => {
            if (!e.isTrusted || phase !== "pointing")
                return;
            const el = e.target;
            if (el !== pointed && !top(el)) {
                pointed = el;
                redraw();
            }
        },
        click: (e) => {
            if (!e.isTrusted || phase === "off")
                return;
            swallow(e);
            choose(e.target);
        },
        keydown: (e) => {
            if (!e.isTrusted || phase === "off" || e.key !== "Escape")
                return;
            swallow(e);
            api.stop();
        },
        mousedown: swallow, mouseup: swallow, pointerdown: swallow, pointerup: swallow,
        auxclick: swallow, dblclick: swallow, submit: swallow,
        scroll: redraw, resize: redraw,
    };

    const api = {
        // Starts pointing; with a point (from Hermod's menu, in CSS pixels),
        // the part there is chosen at once.
        start(x, y) {
            if (phase === "off") {
                for (const [type, f] of Object.entries(listeners))
                    window.addEventListener(type, f, true);
                document.documentElement.appendChild(holder);
            }
            phase = "pointing";
            pointed = null;
            stack = [];
            selector = "";
            matches = [];
            if (typeof x === "number" && typeof y === "number")
                choose(document.elementFromPoint(x, y));
            redraw();
        },
        stop() {
            if (phase === "off")
                return;
            phase = "off";
            for (const [type, f] of Object.entries(listeners))
                window.removeEventListener(type, f, true);
            holder.remove();
            boxes.forEach((b) => b.remove());
            boxes = [];
            pointed = null;
            stack = [];
            matches = [];
        },
        bigger() {
            const el = stack[stack.length - 1];
            if (phase === "chosen" && el && !top(el.parentElement)) {
                stack.push(el.parentElement);
                update();
            }
        },
        smaller() {
            if (phase === "chosen" && stack.length > 1) {
                stack.pop();
                update();
            }
        },
        status() {
            const el = stack[stack.length - 1];
            return {
                phase: phase,
                selector: phase === "chosen" ? selector : "",
                count: phase === "chosen" ? matches.length : 0,
                label: phase === "chosen" && el ? labelFor(el) : "",
                bigger: phase === "chosen" && !!el && !top(el.parentElement),
                smaller: phase === "chosen" && stack.length > 1,
            };
        },
    };
    window.__hermodPicker = api;
    api.start();
})();
