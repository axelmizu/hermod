// The engine's page (qml/SpeechEngine.qml): a worker makes sound of what's to
// be said, and this plays it, one after the other. Hermod calls engine.…()
// and is told over Qt WebChannel.
'use strict';
let bridge = null, worker = null, context = null;
let queue = [];         // { id, sound } to play, in order; sound comes from the worker
let current = null;     // { id, source }

function make() {
    worker = new Worker('worker.js', { type: 'module' });
    worker.onmessage = e => {
        const { id, problem, samples, rate } = e.data;
        if (problem) {
            bridge.broken(problem);
            return;
        }
        const job = queue.find(j => j.id === id);
        if (!job)
            return;             // not wanted any more
        job.sound = context.createBuffer(1, samples.length, rate);
        job.sound.copyToChannel(samples, 0);
        next();
    };
    worker.onerror = e => { e.preventDefault(); bridge.broken(String(e.message || 'the worker stopped')); };
}
function listen() {
    if (!context)
        context = new AudioContext({ latencyHint: 'playback' });
}
function next() {
    if (current || queue.length === 0 || !queue[0].sound)
        return;
    const { id, sound } = queue.shift();
    const source = context.createBufferSource();
    const mine = current = { id, source };
    source.buffer = sound;
    source.connect(context.destination);
    source.onended = () => {
        if (current !== mine)
            return;
        current = null;
        bridge.ended(id);
        next();
    };
    source.start();
    bridge.began(id, sound.duration);
}
window.engine = Object.freeze({
    // what: { voice, speaker, parts: [[sounds, mark]], speed, pause (seconds after it) }
    say(id, what) {
        listen();
        if (!worker)
            make();
        queue.push({ id, sound: null });
        worker.postMessage({ id, what });
    },
    // A voice's sample.
    async play(id, name) {
        listen();
        const job = { id, sound: null };
        queue.push(job);
        try {
            const answer = await fetch('samples/' + encodeURIComponent(name));
            job.sound = await context.decodeAudioData(await answer.arrayBuffer());
            next();
        } catch (e) {
            queue = queue.filter(j => j !== job);
            bridge.ended(id);
        }
    },
    pause() { if (context) context.suspend(); },
    resume() { if (context) context.resume(); },
    // Nothing that was asked for is wanted any more.
    stop() {
        queue = [];
        const was = current;
        current = null;
        if (was)
            was.source.stop();
        if (worker)
            worker.postMessage({ forget: true });
        if (context)
            context.resume();
    }
});
new QWebChannel(qt.webChannelTransport, channel => {
    bridge = channel.objects.hermodVoice;
    bridge.ready();
});
