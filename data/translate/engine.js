// The engine's page (qml/TranslateEngine.qml): a worker for each way between
// two languages, the last two kept. Hermod calls engine.run() and is told
// over Qt WebChannel.
'use strict';
let bridge = null;
const ways = new Map();   // "de-en,en-es" -> worker, the one used last at the end

function worker(steps) {
    const key = steps.join();
    let w = ways.get(key);
    if (!w) {
        w = new Worker('worker.js');
        w.postMessage({ steps });
        w.busy = 0;
        w.onmessage = e => {
            --w.busy;
            w.failed = w.failed || !!e.data.problem;
            // One that failed may go on failing: the next text gets a new one.
            if (w.failed && w.busy === 0)
                drop(key);
            tidy();
            bridge.done(e.data.id, JSON.stringify(e.data.texts || null), e.data.problem || '');
        };
        w.onerror = e => { e.preventDefault(); drop(key); bridge.broken(String(e.message || 'the worker stopped')); };
    }
    ways.delete(key);
    ways.set(key, w);
    ++w.busy;
    tidy();
    return w;
}
// All but the last two go, once they've answered.
function tidy() {
    for (const old of [...ways.keys()].slice(0, -2))
        if (ways.get(old).busy === 0)
            drop(old);
}
function drop(key) {
    const w = ways.get(key);
    ways.delete(key);
    if (w)
        w.terminate();
}
window.engine = Object.freeze({
    // texts: marked up as data/translate/page.js does.
    run(id, steps, texts) { worker(steps).postMessage({ id, texts }); }
});
new QWebChannel(qt.webChannelTransport, channel => {
    bridge = channel.objects.hermodEngine;
    bridge.ready();
});
