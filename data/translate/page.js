// Translation, the page's side (qml/TranslatePage.qml). It runs in a world of
// its own (WebEngineScript.ApplicationWorld), where the page's scripts can't
// see it, and only finds text and puts text back: Hermod asks for some
// (take), has it translated, and returns it (put). What shows comes first.
//
// A unit is a run of text with the inline elements in it (links, bold), sent
// as one sentence with marks: <a i="1">…</a> for an element with text,
// <img i="2"> for anything that stays as it is. What comes back is read by
// the small reader below and only ever becomes text: never HTML.
//
// The page's own nodes stay: their text changes, and elements move when the
// other language puts them elsewhere. Scripts holding on to them (React and
// the like) keep working, and everything can be put back.
//
// A frame in the page runs one of its own, and is asked with visit().
(function () {
    'use strict';
    if (window.__hermodTranslate)
        return;

    // Never looked into.
    const SKIPPED = new Set(['script', 'style', 'noscript', 'template', 'textarea', 'select', 'datalist', 'code', 'pre', 'kbd', 'samp', 'var', 'tt',
        'svg', 'math', 'canvas', 'img', 'picture', 'video', 'audio', 'iframe', 'object', 'embed', 'input', 'meter', 'progress', 'head', 'link', 'meta']);
    const ATTRIBUTES = ['title', 'placeholder', 'alt', 'aria-label'];
    const RTL = /^(ar|fa|he|ur|ug)$/;
    // Asked of the prototypes: in a form, a field named "lang" or "children"
    // hides the form's own.
    const getter = (proto, name) => { const g = Object.getOwnPropertyDescriptor(proto, name).get; return n => g.call(n); };
    const childrenOf = getter(Element.prototype, 'children'), nodesOf = getter(Node.prototype, 'childNodes');
    const textOf = getter(Node.prototype, 'textContent'), aboveOf = getter(Node.prototype, 'parentElement');
    const attr = (e, name) => Element.prototype.getAttribute.call(e, name);
    const setAttr = (e, name, value) => value === null ? Element.prototype.removeAttribute.call(e, name) : Element.prototype.setAttribute.call(e, name, value);
    const titleOf = Object.getOwnPropertyDescriptor(Document.prototype, 'title');
    const base = code => code.split('-')[0].toLowerCase();
    const isText = n => n.nodeType === Node.TEXT_NODE;
    const isElement = n => n.nodeType === Node.ELEMENT_NODE;
    const hasWords = s => /\p{L}/u.test(s);

    let on = false, from = '', to = '', next = 1;
    let queue = [];                 // units to translate
    const asked = new Map();        // id -> unit, being translated
    let done = new Set();           // units translated
    let owner = new WeakMap();      // text node -> the unit it's in
    let known = new Map();          // what was sent -> what came back
    let dirty = new Set();          // elements the page changed
    let watched = new WeakSet();    // shadow roots looked into
    let language = null;            // the page's lang attribute, before
    let moved = true, fresh = true, quiet = 0;   // something may show that didn't
    const EVENTS = ['scroll', 'resize', 'click', 'keyup', 'transitionend'];
    const onMoved = () => { moved = true; };
    // A frame isn't told where it is in the page, only whether it shows.
    const inFrame = window.top !== window;
    let showing = !inFrame, seen = '', askedAt = 0;
    if (inFrame)
        new IntersectionObserver(list => {
            showing = list.at(-1).isIntersecting;
            moved = moved || showing;
        }).observe(document.documentElement);

    function isSkipped(e) {
        return SKIPPED.has(e.localName) || isLeftAlone(e) || e !== document.documentElement && base(attr(e, 'lang') || '') === base(to);
    }
    const isLeftAlone = e => attr(e, 'translate') === 'no' || e.classList.contains('notranslate') || e.isContentEditable === true;
    const isInline = e => /^(inline|contents|ruby.*)$/.test(getComputedStyle(e).display);

    // ---- finding text

    // An inline element with a block inside it is divided like a block.
    function holdsBlock(e) {
        for (const c of childrenOf(e))
            if (c.localName === 'br' || !isSkipped(c) && !/^inline/.test(getComputedStyle(c).display) || holdsBlock(c))
                return true;
        return false;
    }
    // Part of the sentence it's in, rather than a thing in its place.
    const goesIn = e => !isSkipped(e) && isInline(e);
    // Divides an element into units.
    function scan(e) {
        let run = [];
        const end = () => {
            while (run.length && !(isText(run[0]) ? hasWords(run[0].data) : goesIn(run[0]) && hasWords(textOf(run[0]))))
                run.shift();
            while (run.length && !(isText(run.at(-1)) ? run.at(-1).data.trim() !== '' : goesIn(run.at(-1)) && textOf(run.at(-1)).trim() !== ''))
                run.pop();
            if (run.length)
                add(e, run);
            run = [];
        };
        for (const c of [...nodesOf(e)]) {
            if (isText(c)) {
                run.push(c);
            } else if (isElement(c)) {
                attributes(c);
                if (c.localName === 'br') {
                    end();
                } else if (isSkipped(c)) {
                    run.push(c);
                } else {
                    const inline = isInline(c), small = !inline && /^inline/.test(getComputedStyle(c).display);
                    if (inline && !c.shadowRoot && !holdsBlock(c)) {
                        run.push(c);
                        for (const x of c.querySelectorAll('*'))
                            attributes(x);
                    } else {
                        if (small)
                            run.push(c);   // a button in a sentence: in its place, with text of its own
                        else
                            end();
                        scan(c);
                    }
                }
            }
        }
        end();
        if (e.shadowRoot)
            enter(e.shadowRoot);
    }
    function enter(root) {
        if (!watched.has(root)) {
            watched.add(root);
            observer.observe(root, { childList: true, subtree: true, characterData: true });
        }
        scan(root);
    }
    function attributes(e) {
        for (const name of ATTRIBUTES) {
            const value = attr(e, name);
            if (value && hasWords(value) && !isLeftAlone(e))
                attribute(e, name, value);
        }
        // A button's label; not if it's sent with the form.
        if (e.localName === 'input' && /^(submit|button|reset)$/.test(e.type) && !e.name && hasWords(e.value))
            attribute(e, 'value', e.value);
    }
    let labels = new WeakMap();     // element -> { attribute: unit }
    function attribute(e, name, value) {
        const own = labels.get(e) || {};
        if (own[name] && (own[name].shown === value || own[name].source === value))
            return;
        const unit = { id: next++, element: e, name, source: value, html: escape(value) };
        own[name] = unit;
        labels.set(e, own);
        queue.push(unit);
    }

    // ---- a unit, and what's sent for it

    const escape = s => s.replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;');
    function add(parent, run) {
        const texts = [];
        const gather = n => { if (isText(n)) texts.push(n); else if (isElement(n) && goesIn(n)) nodesOf(n).forEach(gather); };
        run.forEach(gather);
        // Already so: every text is what was put there, or is waiting.
        const units = new Set(texts.map(t => owner.get(t)).filter(u => u));
        if (units.size && texts.every(t => { const u = owner.get(t); return u && u.texts.get(t) === t.data; }))
            return;
        // The page changed part of it: start from its own words and order
        // again, which the next look at this place finds.
        if (units.size) {
            units.forEach(putBack);
            dirty.add(parent);
            return;
        }
        const unit = { id: next++, parent, run: run.slice(), marks: [], texts: new Map(), levels: [], made: [] };
        unit.html = write(unit, run, 0).trim();
        if (!hasWords(unit.html.replace(/<[^>]*>/g, '')))
            return;
        for (const t of texts) {
            owner.set(t, unit);
            unit.texts.set(t, t.data);
        }
        queue.push(unit);
    }
    function write(unit, nodes, level) {
        let out = '';
        for (const n of nodes) {
            if (isText(n)) {
                const e = aboveOf(n);
                if (n.data.includes('\n') && e && /^(pre|break-spaces)/.test(getComputedStyle(e).whiteSpace)) {
                    // Here a line break shows: it stays where it is.
                    out += n.data.replace(/\u00ad/g, '').split('\n').map(line => escape(line)).join('<img i="' + mark(unit, { level, line: true }) + '">');
                } else {
                    // Without the marks for where a word may be divided.
                    out += escape(n.data.replace(/\u00ad/g, '')).replace(/\s+/g, ' ');
                }
            } else if (isElement(n)) {
                const words = goesIn(n) && hasWords(textOf(n));
                const i = mark(unit, { level, node: n, words });
                out += words ? '<a i="' + i + '">' + write(unit, nodesOf(n), i) + '</a>' : '<img i="' + i + '">';
            }
        }
        return out;
    }
    const mark = (unit, m) => unit.marks.push(m);   // 1, 2, 3, …

    // ---- putting a translation in

    const ENTITIES = { amp: '&', lt: '<', gt: '>', quot: '"', apos: "'", nbsp: '\u00a0' };
    const unescape = s => s.replace(/&(#x?[0-9a-f]+|[a-z]+);/gi, (all, e) => {
        if (e[0] !== '#')
            return ENTITIES[e.toLowerCase()] ?? all;
        const code = e[1] === 'x' || e[1] === 'X' ? parseInt(e.slice(2), 16) : parseInt(e.slice(1), 10);
        return code > 0 && code <= 0x10ffff ? String.fromCodePoint(code) : all;
    });
    const number = mark => Number((/\bi="(\d+)"/.exec(mark) || [])[1]);
    // Text and marks, as a tree: [ 'text', { i, inside: [ … ] } ].
    function read(html) {
        const top = [], open = [{ inside: top }];
        for (const [all, close, tag, rest] of html.matchAll(/<(\/?)([a-z]+)([^>]*)>|[^<]+|</g)) {
            const here = open.at(-1).inside;
            if (!tag) {
                const text = unescape(all);
                if (typeof here.at(-1) === 'string')
                    here.push(here.pop() + text);
                else
                    here.push(text);
            } else if (close) {
                if (tag === 'a' && open.length > 1)
                    open.pop();
            } else {
                const m = { i: number(rest), inside: [] };
                here.push(m);
                if (tag === 'a')
                    open.push(m);
            }
        }
        return top;
    }
    // The engine loses spaces beside marks ("the command <img i="1">is"), and
    // puts some before commas: as it was in the source, again.
    function mend(source, html) {
        if (!/ [,.)]/.test(source))
            html = html.replace(/ +([,.)])(?=[\s<]|$)/g, '$1');
        if (/^(ja|zh|th)/.test(to))
            return html;   // written without spaces
        // Where the source has spaces (or its end) beside each mark.
        const places = new Map(), open = [];
        let text = '';
        source.split(/(<[^>]*>)/).forEach((part, k) => {
            if (k % 2 === 0) {
                text += part;
            } else if (part[1] === '/') {
                places.get(open.pop()).to = text.length;
            } else {
                const i = number(part);
                places.set(i, { from: text.length, to: text.length });
                if (part[1] === 'a')
                    open.push(i);
            }
        });
        const spaceAt = i => i < 0 || i >= text.length || /\s/.test(text[i]);
        // Even ones are text, odd ones marks.
        const parts = html.split(/(<[^>]*>)/);
        const before = k => { for (k -= 1; k >= 0; k -= 2) if (parts[k] !== '') return parts[k].at(-1); return ''; };
        const after = k => { for (k += 1; k < parts.length; k += 2) if (parts[k] !== '') return String.fromCodePoint(parts[k].codePointAt(0)); return ''; };
        const inside = [];
        for (let k = 1; k < parts.length; k += 2) {
            const closes = parts[k][1] === '/', alone = /^<img/.test(parts[k]);
            const place = places.get(closes ? inside.pop() : number(parts[k]));
            if (!closes && !alone)
                inside.push(number(parts[k]));
            if (!place)
                continue;
            if (!closes && spaceAt(place.from - 1) && /[\p{L}\p{N},.;:!?)]/u.test(before(k)))
                parts[k - 1] += ' ';
            if ((closes || alone) && spaceAt(place.to) && /[\p{L}\p{N}]/u.test(after(k)) && !(closes && /\s/.test(before(k)))) {
                if (alone && !spaceAt(place.from - 1))
                    parts[k - 1] = parts[k - 1].trimEnd();   // a footnote's number stays with its sentence
                parts[k + 1] = ' ' + parts[k + 1];
            }
        }
        return parts.join('');
    }
    const plain = tree => tree.map(t => typeof t === 'string' ? t : plain(t.inside)).join('');

    const following = n => { do n = n.nextSibling; while (n && n.nodeType === Node.COMMENT_NODE); return n; };
    // In that order before what follows them; nothing moves that needn't.
    // Comments don't count: some frameworks mark places with them.
    function arrange(parent, nodes, after) {
        for (let i = nodes.length - 1; i >= 0; --i) {
            if (nodes[i].parentNode !== parent || following(nodes[i]) !== after)
                parent.insertBefore(nodes[i], after);
            after = nodes[i];
        }
    }
    function fill(unit, parent, originals, tree, level) {
        const nodes = originals.filter(n => isText(n) || isElement(n));
        const after = nodes.length ? following(nodes.at(-1)) : null;
        unit.levels.push({ parent, nodes, after });
        const free = nodes.filter(isText), used = new Set(), order = [];
        const text = s => {
            if (order.length && isText(order.at(-1)) && !used.has(order.at(-1))) {
                order.at(-1).data += s;
                return;
            }
            const t = free.shift() || made(unit, document.createTextNode(''));
            t.data = s;
            order.push(t);
        };
        const place = t => {
            if (typeof t === 'string')
                return text(t);
            const m = unit.marks[t.i - 1];
            if (!m || m.level !== level)
                return t.inside.forEach(place);   // a mark out of its place: only its words
            if (m.line)
                return text('\n');
            if (!used.has(m.node)) {
                used.add(m.node);
                order.push(m.node);
                if (m.words)
                    fill(unit, m.node, [...nodesOf(m.node)], t.inside, t.i);
            } else if (m.words && plain(t.inside).trim() !== '') {
                // One link's words ended up in two places: two links.
                const copy = made(unit, m.node.cloneNode(false));
                copy.removeAttribute('id');
                used.add(copy);
                order.push(copy);
                fill(unit, copy, [], t.inside, t.i);
            } else {
                t.inside.forEach(place);
            }
        };
        tree.forEach(place);
        // Nothing is lost: what wasn't mentioned stays, after the rest; texts empty.
        for (const n of nodes)
            if (isElement(n) && !used.has(n)) {
                order.push(n);
                const m = unit.marks.findIndex(x => x.node === n);
                if (m >= 0 && unit.marks[m].words)
                    fill(unit, n, [...nodesOf(n)], [], m + 1);
            }
        for (const t of free) {
            t.data = '';
            order.push(t);
        }
        arrange(parent, order, after);
    }
    const made = (unit, node) => { unit.made.push(node); return node; };

    function apply(unit, html) {
        if (unit.name !== undefined) {
            if (label(unit) !== unit.source)
                return;   // the page changed it
            unit.shown = unescape(html.replace(/<[^>]*>/g, ''));
            setLabel(unit, unit.shown);
            done.add(unit);
            return;
        }
        // Only if the page still has it as it was.
        if (unit.run.some(n => n.parentNode !== unit.parent) || [...unit.texts].some(([t, data]) => t.data !== data || !t.isConnected)) {
            forget(unit);
            if (unit.parent.isConnected)
                dirty.add(unit.parent);
            return;
        }
        const tree = read(mend(unit.html, html)), first = unit.run[0], last = unit.run.at(-1);
        const lead = isText(first) ? /^\s*/.exec(first.data)[0] : '', trail = isText(last) ? /\s*$/.exec(last.data)[0] : '';
        unit.before = new Map(unit.texts);
        fill(unit, unit.parent, unit.run, [lead, ...tree, trail].filter(t => t !== ''), 0);
        for (const t of [...unit.texts.keys(), ...unit.made.filter(isText)]) {
            unit.texts.set(t, t.data);
            owner.set(t, unit);
        }
        for (const copy of unit.made.filter(isElement))
            for (const t of copy.childNodes)
                if (isText(t)) {
                    unit.texts.set(t, t.data);
                    owner.set(t, unit);
                }
        if (RTL.test(from) !== RTL.test(to) && isElement(unit.parent)) {
            unit.dir = { had: attr(unit.parent, 'dir') };
            setAttr(unit.parent, 'dir', RTL.test(to) ? 'rtl' : 'ltr');
        }
        done.add(unit);
    }
    const label = unit => unit.name === '#title' ? titleOf.get.call(document) : unit.name === 'value' ? unit.element.value : attr(unit.element, unit.name);
    function setLabel(unit, value) {
        if (unit.name === '#title')
            titleOf.set.call(document, value);
        else if (unit.name === 'value')
            unit.element.value = value;
        else
            setAttr(unit.element, unit.name, value);
    }

    function forget(unit) {
        for (const t of unit.texts.keys())
            if (owner.get(t) === unit)
                owner.delete(t);
        asked.delete(unit.id);
        done.delete(unit);
        unit.gone = true;
    }
    // The page's own words and order again; not over what the page changed since.
    function putBack(unit) {
        if (unit.name !== undefined) {
            if (unit.shown !== undefined && label(unit) === unit.shown)
                setLabel(unit, unit.source);
            done.delete(unit);
            return;
        }
        if (unit.before) {
            for (const [t, data] of unit.before)
                if (t.data === unit.texts.get(t))
                    t.data = data;
            for (const { parent, nodes, after } of unit.levels)
                if (nodes.every(n => n.parentNode === parent) && (!after || after.parentNode === parent))
                    arrange(parent, nodes, after);
            for (const n of unit.made)
                n.remove();
            if (unit.dir)
                setAttr(unit.parent, 'dir', unit.dir.had);
        }
        forget(unit);
    }

    // ---- the page changes

    function changed(records) {
        for (const r of records) {
            if (r.type === 'characterData') {
                const u = owner.get(r.target);
                if (!(u && u.texts.get(r.target) === r.target.data) && r.target.parentNode)
                    dirty.add(r.target.parentNode);
            } else if ([...r.addedNodes].some(n => isElement(n) || isText(n) && hasWords(n.data))) {
                dirty.add(r.target);
            }
        }
    }
    const observer = new MutationObserver(changed);
    // Our own changes aren't the page's.
    function quietly(change) {
        changed(observer.takeRecords());
        try {
            change();
        } finally {
            observer.takeRecords();
        }
    }
    function rescan() {
        const places = new Set();
        for (let e of dirty) {
            if (!e.isConnected)
                continue;
            // From the whole sentence it's in.
            while (isElement(e) && e !== document.body && aboveOf(e) && /^(inline|contents|ruby)/.test(getComputedStyle(e).display))
                e = aboveOf(e);
            for (let up = e; up && up !== document.body; up = aboveOf(up) || up.getRootNode().host)
                if (isElement(up) && isSkipped(up)) {
                    e = null;
                    break;
                }
            if (e && e !== document.documentElement && e !== document.head && !(document.head && document.head.contains(e)))
                places.add(e);
        }
        dirty = new Set();
        for (const e of places)
            if (![...places].some(o => o !== e && o.contains(e)))
                scan(e);
    }

    let heading = null;   // the title's unit
    function title() {
        const now = inFrame ? '' : titleOf.get.call(document);   // a frame's shows nowhere
        if (!hasWords(now) || heading && (heading.shown === now || heading.source === now))
            return;
        heading = { id: next++, element: document.documentElement, name: '#title', source: now, html: escape(now) };
        queue.push(heading);
    }
    // How far a unit is from what shows, in pixels (0: it shows); Infinity
    // if it's hidden.
    function distance(u) {
        if (u.name === '#title')
            return 0;
        let r;
        if (u.element) {
            r = u.element.getBoundingClientRect();
        } else {
            const range = document.createRange();
            range.setStartBefore(u.run[0]);
            range.setEndAfter(u.run.at(-1));
            r = range.getBoundingClientRect();
        }
        if (r.width === 0 && r.height === 0 && r.top === 0 && r.left === 0)
            return Infinity;
        return r.bottom < 0 ? -r.bottom : Math.max(0, r.top - innerHeight);
    }

    const api = {
        // What tells the page's language: what it says, and some of its text.
        look() {
            const meta = document.querySelector('meta[http-equiv="content-language" i]');
            const says = document.documentElement.lang || document.documentElement.getAttribute('xml:lang') || meta && meta.content || '';
            const long = [], short = [];
            let size = 0, seen = 0;
            const walker = document.createTreeWalker(document.body || document.documentElement, NodeFilter.SHOW_TEXT);
            while (walker.nextNode() && size < 3000 && ++seen < 4000) {
                const t = walker.currentNode, e = t.parentElement, s = t.data.trim();
                if (s.length < 3 || !e || SKIPPED.has(e.localName) || !hasWords(s) || !e.checkVisibility())
                    continue;
                (s.length > 40 ? long : short).push(s.slice(0, 600));
                size += s.length > 40 ? Math.min(600, s.length) : 0;
            }
            return { lang: String(says).split(',')[0].trim().slice(0, 40), text: [...long, ...short].join(' ').slice(0, 4000) };
        },
        start(source, target) {
            api.stop();
            if (source !== from || target !== to)
                known = new Map();
            heading = null;
            labels = new WeakMap();
            from = source;
            to = target;
            on = true;
            moved = fresh = true;
            EVENTS.forEach(e => addEventListener(e, onMoved, { capture: true, passive: true }));
            language = attr(document.documentElement, 'lang');
            setAttr(document.documentElement, 'lang', to);
            observer.observe(document.documentElement, { childList: true, subtree: true, characterData: true });
            watched = new WeakSet();
            title();
            if (document.body)
                scan(document.body);
            return queue.length;
        },
        // Up to that many characters to translate: what shows first, then
        // what's near. The rest waits until it's scrolled to or shown.
        // waiting: how many units do.
        take(most) {
            if (!on)
                return null;
            changed(observer.takeRecords());
            const last = next;
            for (let i = 0; i < 3 && dirty.size; ++i)
                quietly(rescan);
            title();
            fresh = fresh || next !== last;
            // Nothing new and nothing moved: where it all is needn't be
            // worked out each time, only now and then.
            if (!moved && !fresh && ++quiet % 4)
                return { list: [], waiting: queue.length };
            moved = fresh = false;
            quietly(() => {
                // Said before on this page: no need to ask.
                for (const u of queue)
                    if (!u.gone && known.has(u.html)) {
                        apply(u, known.get(u.html));
                        u.gone = true;
                    }
            });
            const here = u => u.element ? u.element.isConnected : u.run[0].parentNode === u.parent && u.run.at(-1).parentNode === u.parent && u.parent.isConnected;
            for (const u of queue)
                if (!u.gone && !here(u) && u.texts)
                    forget(u);   // taken away meanwhile
            queue = queue.filter(u => !u.gone && here(u));
            const far = new Map(queue.map(u => [u, distance(u)]));
            queue.sort((a, b) => far.get(a) === far.get(b) ? a.id - b.id : far.get(a) - far.get(b));
            const list = [], sent = new Set();
            let size = 0;
            while (queue.length && far.get(queue[0]) <= innerHeight * 1.5 && (size === 0 || size + queue[0].html.length <= most) && list.length < 40) {
                const u = queue.shift();
                asked.set(u.id, u);
                if (sent.has(u.html))
                    continue;   // the same twice: one answer does for both
                sent.add(u.html);
                size += u.html.length;
                list.push([u.id, u.html]);
            }
            fresh = list.length > 0;   // there may be more at once
            return { list, waiting: queue.length };
        },
        // The same for a frame. While it shows: { look } until it's started,
        // and again when it has other text; then what take() says, but
        // nothing while an answer is on its way (unless it got lost). round
        // tells one translation of the page from the next.
        visit(most, round) {
            if (!showing)
                return {};
            if (!on) {
                const now = round + ':' + textOf(document.documentElement).length;
                if (now === seen)
                    return {};
                seen = now;
                return { look: api.look() };
            }
            if (asked.size) {
                if (Date.now() - askedAt < 120000)
                    return {};
                queue.push(...asked.values());
                asked.clear();
            }
            askedAt = Date.now();
            return api.take(most);
        },
        // The translations: [[id, marked up text], …].
        put(list) {
            if (!on)
                return;
            quietly(() => {
                for (const [id, html] of list) {
                    const unit = asked.get(id);
                    if (!unit || typeof html !== 'string')
                        continue;
                    if (known.size > 5000)
                        known = new Map();
                    known.set(unit.html, html);
                    for (const [other, u] of [...asked])
                        if (u.html === unit.html) {
                            asked.delete(other);
                            apply(u, html);
                        }
                }
            });
        },
        // As the page was. What was translated is remembered.
        stop() {
            if (!on)
                return;
            on = false;
            changed(observer.takeRecords());
            observer.disconnect();
            EVENTS.forEach(e => removeEventListener(e, onMoved, { capture: true }));
            for (const u of [...done].reverse())
                putBack(u);
            setAttr(document.documentElement, 'lang', language);
            queue = [];
            asked.clear();
            done = new Set();
            owner = new WeakMap();
            dirty = new Set();
        }
    };
    Object.defineProperty(window, '__hermodTranslate', { value: Object.freeze(api) });
})();
