// Runs a Piper voice: sounds in, samples out. One voice is kept loaded.
import * as ort from './ort.wasm.min.mjs';

// Two threads make sound twice as fast as one, and more hardly help.
ort.env.wasm.numThreads = self.crossOriginIsolated ? Math.min(2, navigator.hardwareConcurrency || 1) : 1;
ort.env.wasm.wasmPaths = new URL('./', import.meta.url).href;

let loaded = null;      // { name, session, config }
let jobs = [], busy = false;

async function load(name) {
    if (loaded && loaded.name === name)
        return loaded;
    const old = loaded;
    loaded = null;
    if (old)
        await old.session.release();
    const get = async ending => {
        const answer = await fetch('voices/' + encodeURIComponent(name) + ending);
        if (!answer.ok)
            throw new Error('the voice isn\'t there');
        return answer;
    };
    const config = await (await get('.json')).json();
    const session = await ort.InferenceSession.create(await (await get('.onnx')).arrayBuffer(), { executionProviders: ['wasm'] });
    return loaded = { name, session, config };
}

// The voice's numbers for its sounds: a start, each sound with a pad after it, and an end.
function numbers(parts, map) {
    const ids = [...map['^'], ...map['_']];
    const put = c => { if (map[c]) ids.push(...map[c], ...map['_']); };
    parts.forEach(([sounds, mark], i) => {
        for (const c of (sounds.normalize('NFD') + mark).replace(/[\^$_]/g, ''))
            put(c);
        if (i < parts.length - 1)
            put(' ');
    });
    ids.push(...map['$']);
    return ids;
}

async function say({ voice, speaker, parts, speed, pause }) {
    const { session, config } = await load(voice);
    const ids = numbers(parts, config.phoneme_id_map);
    const i64 = (list, shape) => new ort.Tensor('int64', BigInt64Array.from(list, BigInt), shape);
    const how = config.inference;
    const feeds = {
        input: i64(ids, [1, ids.length]),
        input_lengths: i64([ids.length], [1]),
        scales: new ort.Tensor('float32', Float32Array.from([how.noise_scale, how.length_scale / speed, how.noise_w]), [3])
    };
    if (config.num_speakers > 1)
        feeds.sid = i64([Math.max(0, speaker)], [1]);
    const made = Object.values(await session.run(feeds))[0].data;
    // Some voices are softer than others.
    let peak = 0;
    for (const x of made)
        peak = Math.max(peak, Math.abs(x));
    const gain = Math.min(6, 0.8 / Math.max(peak, 0.01));
    const rate = config.audio.sample_rate;
    const samples = new Float32Array(made.length + Math.round(pause / speed * rate));
    for (let i = 0; i < made.length; ++i)
        samples[i] = made[i] * gain;
    return { samples, rate };
}

async function work() {
    if (busy)
        return;
    busy = true;
    while (jobs.length) {
        const { id, what } = jobs.shift();
        try {
            const { samples, rate } = await say(what);
            postMessage({ id, samples, rate }, [samples.buffer]);
        } catch (e) {
            jobs = [];
            postMessage({ id, problem: String(e && e.message || e) });
        }
        // Lets a "forget" in before the next.
        await new Promise(go => setTimeout(go));
    }
    busy = false;
}
onmessage = e => {
    if (e.data.forget)
        jobs = [];
    else
        jobs.push(e.data);
    work();
};
