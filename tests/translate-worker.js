// Stands in for data/translate/worker.js in tests (HERMOD_TRANSLATE_WORKER):
// no engine or models, the same questions and answers. Words come back in
// capitals, with the languages' names; what's between ~ and ~ goes first,
// marks and all, as when a language puts words in another order. Spaces
// after a mark that stands alone are lost, as the engine loses them.
'use strict';
let steps = null;
const capitals = s => s.split(/(<[^>]*>|&[#\w]+;)/).map((part, i) => i % 2 ? part : part.toUpperCase()).join('');
onmessage = ({ data }) => {
    if (data.steps) {
        steps = data.steps;
        console.log('worker for ' + steps.join(', '));
        return;
    }
    console.log('asked for ' + data.texts.length + ' texts');
    if (data.texts.some(t => t.includes('CRASH')))
        throw new Error('made to fail');
    if (data.texts.some(t => t.includes('HANG')))
        return;
    setTimeout(() => postMessage({ id: data.id, texts: data.texts.map(t => {
        const m = /^([^]*)~([^]*)~([^]*)$/.exec(t);
        return capitals(m ? m[2] + ' ' + m[1] + m[3] : t).replace(/(<img[^>]*>) /g, '$1');
    }) }), 30);
};
