// Reading aloud, the page's side (qml/ReadAloud.qml). It runs in a world of
// its own (WebEngineScript.ApplicationWorld), where the page's scripts can't
// see it. It finds the text worth reading, cuts it into sentences, and marks
// the one being read; it changes nothing in the page.
(function () {
    'use strict';
    if (window.__hermodRead)
        return;

    // Never read: what isn't text, and what stands around the text.
    const SKIPPED = new Set(['script', 'style', 'noscript', 'template', 'textarea', 'select', 'datalist', 'button', 'input', 'label', 'pre', 'svg', 'math',
        'canvas', 'img', 'picture', 'video', 'audio', 'iframe', 'object', 'embed', 'meter', 'progress', 'nav', 'footer', 'aside', 'menu', 'dialog', 'rp', 'rt', 'figcaption']);
    const ROLES = new Set(['navigation', 'banner', 'contentinfo', 'complementary', 'search', 'menu', 'menubar', 'toolbar', 'tablist', 'dialog', 'alertdialog',
        'alert', 'button', 'img', 'tooltip', 'status']);
    // The same on sites that don't say so (the first line is Wikipedia's).
    const ASIDE = '.mw-editsection, sup.reference, .navbox, .infobox, .toc, #toc, .reflist, .mw-jump-link, .catlinks, .hatnote, .noprint, '
        + '.sr-only, .visually-hidden, .screen-reader-text, .skip-link, .breadcrumb, .breadcrumbs, .share-buttons, .social-share';
    const LONGEST = 400;
    // The full stop of a title or an initial doesn't end a sentence.
    const SHORT = /(?:^|[\s(])(?:\p{Lu}|Dr|Mr|Mrs|Ms|Prof|St|Sr|Jr|Hr|Fr|Nr|No|Mme|Mlle|Sra|Dra|Dott|Sig|vs|bzw|ca)\.\s*$/u;
    const MOST = 30000;             // sentences
    // Asked of the prototypes: a form's fields can hide its own properties.
    const getter = (proto, name) => { const g = Object.getOwnPropertyDescriptor(proto, name).get; return n => g.call(n); };
    const aboveOf = getter(Node.prototype, 'parentElement');
    const attr = (e, name) => Element.prototype.getAttribute.call(e, name);

    let sentences = [];             // { text, node, at, end, to, last }: from at in node up to `to` in end; last: of its paragraph
    let marked = -1, sheet = null, scrolled = 0;

    function skipped(e) {
        const name = e.localName;
        if (SKIPPED.has(name) || ROLES.has(attr(e, 'role')) || attr(e, 'aria-hidden') === 'true' || e.matches(ASIDE))
            return true;
        // A site's header, not an article's.
        if (name === 'header' && !e.closest('article, main, [role=main]'))
            return true;
        return !Element.prototype.checkVisibility.call(e, { opacityProperty: true, visibilityProperty: true }) && getComputedStyle(e).display !== 'contents';
    }

    // The part of the page with the text: an article if it has most of it, or
    // the main part, or everything.
    function root() {
        const words = e => { let n = 0; for (const p of e.querySelectorAll('p')) n += p.textContent.length; return n; };
        const all = words(document.body);
        const found = [...document.querySelectorAll('article, main, [role=main], [itemprop=articleBody]')].map(e => ({ e, words: words(e) })).filter(x => x.words > 200);
        const most = Math.max(0, ...found.map(x => x.words));
        if (most === 0 || most < 0.4 * all)
            return document.body;
        const enough = found.filter(x => x.words >= 0.9 * most);
        return (enough.find(x => x.e.localName === 'article') || enough[0]).e;
    }

    // The page's heading, where it stands before that part.
    function heading(top) {
        if (top.querySelector('h1'))
            return null;
        return [...document.querySelectorAll('h1')].filter(h => !skipped(h) && !h.closest('nav, aside, footer, [role=banner]')
            && (top.compareDocumentPosition(h) & Node.DOCUMENT_POSITION_PRECEDING)).pop() || null;
    }

    // within: only what's in this Range (a selection).
    function collect(tops, language, within) {
        sentences = [];
        for (const top of tops)
            collectFrom(top, language, within);
    }
    function collectFrom(top, language, within) {
        const splitter = (() => {
            try { return new Intl.Segmenter(language || undefined, { granularity: 'sentence' }); } catch (e) { return new Intl.Segmenter(undefined, { granularity: 'sentence' }); }
        })();
        const inline = new Map();
        const block = node => {
            let e = aboveOf(node);
            while (e && e !== top) {
                if (!inline.has(e))
                    inline.set(e, /^(inline|contents|ruby)/.test(getComputedStyle(e).display));
                if (!inline.get(e))
                    break;
                e = aboveOf(e);
            }
            return e;
        };
        const walker = document.createTreeWalker(top, NodeFilter.SHOW_ELEMENT | NodeFilter.SHOW_TEXT, n => {
            if (within && !within.intersectsNode(n))
                return NodeFilter.FILTER_REJECT;
            if (n.nodeType === Node.TEXT_NODE)
                return NodeFilter.FILTER_ACCEPT;
            if (n.localName === 'br')
                return NodeFilter.FILTER_ACCEPT;
            return skipped(n) ? NodeFilter.FILTER_REJECT : NodeFilter.FILTER_SKIP;
        });
        let text = '', nodes = [], starts = [], now = null;   // the paragraph so far, and which node each stretch came from
        const flush = () => {
            if (/[\p{L}\p{N}]/u.test(text))
                cut(text, nodes, starts, splitter);
            text = ''; nodes = []; starts = [];
        };
        let lines = 0;
        for (let n = walker.nextNode(); n && sentences.length < MOST; n = walker.nextNode()) {
            if (n.nodeType !== Node.TEXT_NODE) {
                // One line end is a space; two are a new paragraph.
                if (++lines > 1)
                    flush();
                continue;
            }
            const b = block(n);
            if (b !== now) {
                flush();
                now = b;
            }
            let from = 0, data = n.data;
            if (within) {
                if (n === within.endContainer)
                    data = data.slice(0, within.endOffset);
                if (n === within.startContainer)
                    from = within.startOffset;
            }
            if (/\S/.test(data.slice(from)))
                lines = 0;
            nodes.push({ node: n, from });
            starts.push(text.length);
            text += data.slice(from);
        }
        flush();
    }
    function cut(text, nodes, starts, splitter) {
        const place = i => {
            let a = 0, b = starts.length - 1;
            while (a < b) {
                const m = (a + b + 1) >> 1;
                if (starts[m] <= i) a = m; else b = m - 1;
            }
            return { node: nodes[a].node, offset: nodes[a].from + i - starts[a] };
        };
        // A line end in the source is only a space, not the end of a sentence.
        const flat = text.replace(/\s/g, ' ').replace(/\u00ad/g, '\u200b');
        const before = sentences.length;
        const add = (from, to) => {
            while (from < to && flat[from] === ' ') ++from;
            while (to > from && flat[to - 1] === ' ') --to;
            if (!/[\p{L}\p{N}]/u.test(flat.slice(from, to)))
                return;
            const a = place(from), b = place(to - 1);
            sentences.push({ text: flat.slice(from, to).replace(/\u200b/g, '').replace(/ +/g, ' '), node: a.node, at: a.offset, end: b.node, to: b.offset + 1, last: false });
        };
        let held = -1;              // where a sentence cut too early begins
        for (const s of splitter.segment(flat)) {
            let from = held >= 0 ? held : s.index;
            const end = s.index + s.segment.length;
            const said = flat.slice(from, end);
            // Neither does one that a number or a small letter follows: "Nov. 28".
            if ((SHORT.test(said) || /\p{L}\.\s*$/u.test(said) && /^[\p{Ll}\p{N}]/u.test(flat.slice(end))) && end < flat.trimEnd().length) {
                held = from;
                continue;
            }
            held = -1;
            while (end - from > LONGEST) {
                const part = flat.slice(from, from + LONGEST);
                let at = Math.max(part.lastIndexOf('; '), part.lastIndexOf(', '), part.lastIndexOf(': '));
                if (at < LONGEST / 3)
                    at = part.lastIndexOf(' ');
                at = at < LONGEST / 3 ? LONGEST : at + 1;
                add(from, from + at);
                from += at;
            }
            add(from, end);
        }
        if (sentences.length > before)
            sentences[sentences.length - 1].last = true;
    }

    function rangeOf(s) {
        if (!s.node.isConnected || !s.end.isConnected)
            return null;
        try {
            const r = document.createRange();
            r.setStart(s.node, Math.min(s.at, s.node.length));
            r.setEnd(s.end, Math.min(s.to, s.end.length));
            return r.collapsed ? null : r;
        } catch (e) {
            return null;            // the page changed it
        }
    }
    // The first that shows, or the first at all.
    function firstShown() {
        let a = 0, b = sentences.length - 1;
        // Nearly always in the page's order, so halving finds the place.
        const above = i => { const r = rangeOf(sentences[i]); return !r || r.getBoundingClientRect().bottom < 4; };
        while (a < b) {
            const m = (a + b) >> 1;
            if (above(m)) a = m + 1; else b = m;
        }
        return a;
    }
    function indexAt(node, offset) {
        for (let i = 0; i < sentences.length; ++i) {
            const r = rangeOf(sentences[i]);
            if (r && r.comparePoint(node, offset) <= 0)
                return i;
        }
        return -1;
    }

    // The nearest thing that scrolls, from that element up.
    function scroller(e) {
        for (; e && e !== document.body && e !== document.documentElement; e = aboveOf(e))
            if (e.scrollHeight > e.clientHeight + 4 && /auto|scroll/.test(getComputedStyle(e).overflowY))
                return e;
        return document.scrollingElement || document.documentElement;
    }
    function bring(range) {
        // Whoever scrolls meanwhile is looking for something.
        if (Date.now() - scrolled < 5000)
            return;
        const box = range.getBoundingClientRect(), s = scroller(aboveOf(range.startContainer));
        const page = s === document.scrollingElement || s === document.documentElement;
        const top = page ? 0 : s.getBoundingClientRect().top, height = page ? innerHeight : s.clientHeight;
        if (box.height && (box.top < top + 0.08 * height || box.bottom > top + 0.8 * height))
            s.scrollBy({ top: box.top - top - 0.25 * height, behavior: matchMedia('(prefers-reduced-motion: reduce)').matches ? 'instant' : 'smooth' });
    }
    for (const event of ['wheel', 'touchmove', 'mousedown'])
        addEventListener(event, e => { if (marked >= 0 && e.isTrusted) scrolled = Date.now(); }, { capture: true, passive: true });
    addEventListener('keydown', e => {
        if (marked >= 0 && e.isTrusted && /^(Page|Arrow|Home|End)|^ $/.test(e.key))
            scrolled = Date.now();
    }, true);

    window.__hermodRead = Object.freeze({
        // how: "screen" (from the first sentence that shows), "point" (from
        // the one at x, y) or "selection" (only what's selected).
        begin(how, x, y, color) {
            this.end();
            const chosen = getSelection(), doc = document.documentElement;
            const range = how === 'selection' && chosen.rangeCount && !chosen.isCollapsed ? chosen.getRangeAt(0) : null;
            if (how === 'selection' && !range)
                return JSON.stringify({ count: 0 });
            const point = how === 'point' ? document.caretRangeFromPoint(x, y) : null;
            let top = range ? range.commonAncestorContainer : root();
            if (top.nodeType === Node.TEXT_NODE)
                top = aboveOf(top);
            if (point && !top.contains(point.startContainer))
                top = document.body;
            const said = attr(top.closest('[lang]') || top.querySelector('[lang]') || doc, 'lang') || attr(doc, 'lang') || '';
            const title = how === 'selection' || top === document.body ? null : heading(top);
            collect(title ? [title, top] : [top], said, range);
            let index = 0;
            if (point)
                index = Math.max(0, indexAt(point.startContainer, point.startOffset));
            else if (how === 'screen' && scrollY > 100)
                index = firstShown();
            sheet = new CSSStyleSheet();
            sheet.replaceSync('::highlight(hermod-reading) { background-color: ' + color + '; }');
            document.adoptedStyleSheets = [...document.adoptedStyleSheets, sheet];
            let sample = '';
            for (let i = index; i < sentences.length && sample.length < 3000; ++i)
                sample += sentences[i].text + '\n';
            return JSON.stringify({ count: sentences.length, index, lang: said, sample });
        },
        // The next few from there: [text, whether a paragraph ends with it].
        texts(from, most) {
            return JSON.stringify(sentences.slice(from, from + most).map(s => [s.text, s.last]));
        },
        // Marks one, and brings it into sight.
        show(i) {
            const range = sentences[i] && rangeOf(sentences[i]);
            marked = i;
            if (!range) {
                CSS.highlights.delete('hermod-reading');
                return;
            }
            CSS.highlights.set('hermod-reading', new Highlight(range));
            bring(range);
        },
        end() {
            marked = -1;
            scrolled = 0;
            sentences = [];
            CSS.highlights.delete('hermod-reading');
            if (sheet)
                document.adoptedStyleSheets = document.adoptedStyleSheets.filter(s => s !== sheet);
            sheet = null;
        },
        // A text that isn't in this document (a frame's), cut the same way.
        split(text) {
            const flat = text.replace(/\s+/g, ' ');
            return JSON.stringify([...new Intl.Segmenter(undefined, { granularity: 'sentence' }).segment(flat)]
                .flatMap(s => s.segment.match(new RegExp('.{1,' + LONGEST + '}(?: |$)|.{1,' + LONGEST + '}', 'gu')) || [])
                .map(s => s.trim()).filter(s => /[\p{L}\p{N}]/u.test(s)).slice(0, MOST));
        }
    });
})();
