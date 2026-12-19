// Translates, with Mozilla's Bergamot engine (bergamot.js starts
// engine.wasm) and one model, or two in a row by way of English. It gets
// { steps } once, then { id, texts } and answers { id, texts } or
// { id, problem }. The files come from Hermod (src/translator.cpp).
'use strict';
importScripts('bergamot.js');

// The files of a model, and how the engine wants each lined up in memory.
const ALIGNMENT = { model: 256, lex: 64, vocab: 64, srcvocab: 64, trgvocab: 64 };
// What Mozilla's models are made for: the best word at each step, whole
// numbers of 8 bits.
const SETTINGS = {
    'beam-size': 1, normalize: '1.0', 'word-penalty': 0, 'max-length-break': 128, 'mini-batch-words': 1024,
    workspace: 128, 'max-length-factor': '2.0', 'skip-cost': true, 'cpu-threads': 0, quiet: true, 'quiet-translation': true,
    'gemm-precision': 'int8shiftAlphaAll', alignment: 'soft'
};

async function file(path) {
    try {
        const answer = await fetch(path);
        return answer.ok ? await answer.arrayBuffer() : null;
    } catch (e) {
        return null;
    }
}
async function start(steps) {
    const wasmBinary = await file('engine.wasm');
    if (!wasmBinary)
        throw new Error('the engine is missing');
    const bergamot = await new Promise((done, fail) => {
        const b = loadBergamot({
            INITIAL_MEMORY: 41943040, print() {}, wasmBinary,
            onAbort() { fail(new Error("the engine didn't start")); },
            onRuntimeInitialized() { Promise.resolve().then(() => done(b)); }
        });
    });
    const models = [];
    for (const step of steps) {
        const parts = {};
        await Promise.all(Object.keys(ALIGNMENT).map(async type => {
            const bytes = await file('models/' + step + '/' + type);
            if (!bytes)
                return;
            parts[type] = new bergamot.AlignedMemory(bytes.byteLength, ALIGNMENT[type]);
            parts[type].getByteArrayView().set(new Uint8Array(bytes));
        }));
        if (!parts.model || !(parts.vocab || parts.srcvocab && parts.trgvocab))
            throw new Error('the model ' + step + ' is missing');
        const words = new bergamot.AlignedMemoryList();
        for (const part of parts.vocab ? [parts.vocab] : [parts.srcvocab, parts.trgvocab])
            words.push_back(part);
        const settings = '\n' + Object.entries(SETTINGS).map(([k, v]) => k + ': ' + v + '\n').join('');
        const [from, to] = [step.slice(0, step.startsWith('en-') ? 2 : -3), step.startsWith('en-') ? step.slice(3) : 'en'];
        models.push(new bergamot.TranslationModel(from, to, settings, parts.model, parts.lex || null, words, null));
    }
    return { bergamot, models, service: new bergamot.BlockingService({ cacheSize: 0 }) };
}
function translate({ bergamot, models, service }, texts) {
    const messages = new bergamot.VectorString(), options = new bergamot.VectorResponseOptions();
    let answers = null;
    try {
        for (const text of texts) {
            messages.push_back(text);
            options.push_back({ qualityScores: false, alignment: true, html: true });
        }
        answers = models.length === 1 ? service.translate(models[0], messages, options)
                                      : service.translateViaPivoting(models[0], models[1], messages, options);
        return texts.map((text, i) => answers.get(i).getTranslatedText());
    } finally {
        messages.delete();
        options.delete();
        if (answers)
            answers.delete();
    }
}

let ready = null;
onmessage = async ({ data }) => {
    if (data.steps) {
        ready = start(data.steps);
        ready.catch(() => {});   // told with the first text
        return;
    }
    try {
        postMessage({ id: data.id, texts: translate(await ready, data.texts) });
    } catch (e) {
        postMessage({ id: data.id, problem: String(e && e.message || e) });
    }
};
