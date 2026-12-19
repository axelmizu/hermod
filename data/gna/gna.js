// The phone's side of Gna (src/gna.cpp). Every request is a sealed packet:
// 12 random bytes, then the ChaCha20-Poly1305 of { head length, head (JSON),
// bytes }. The key comes from the code the phone scanned, after the # of the
// address, so it never crosses the network in the clear.
import { chacha20poly1305 } from './noble/chacha.js'

const $ = id => document.getElementById(id)
const utf8 = text => new TextEncoder().encode(text)
const fromPhone = utf8('gna1 phone'), fromHermod = utf8('gna1 hermod')

let me = null            // { id, key }: what this phone kept
let session = ''
let rev = 0
let chunk = 512 * 1024
let reading = null       // the poll under way
const messages = new Map()
const outbox = []        // { uid, text } or { uid, file, sent }, in order
let sending = false

// ---- packets

function random(count) { return crypto.getRandomValues(new Uint8Array(count)) }
function hex(bytes) { return [...bytes].map(b => b.toString(16).padStart(2, '0')).join('') }
function unbase64(text) {
  const raw = atob(text.replace(/-/g, '+').replace(/_/g, '/'))
  return Uint8Array.from(raw, c => c.charCodeAt(0))
}
function join(...parts) {
  const out = new Uint8Array(parts.reduce((n, p) => n + p.length, 0))
  let at = 0
  for (const p of parts) {
    out.set(p, at)
    at += p.length
  }
  return out
}
async function exchange(who, head, body, signal) {
  const json = utf8(JSON.stringify(head)), size = new Uint8Array(4), nonce = random(12)
  new DataView(size.buffer).setUint32(0, json.length)
  const sealed = chacha20poly1305(who.key, nonce, fromPhone).encrypt(join(size, json, body || new Uint8Array(0)))
  const patience = new AbortController()
  const stop = () => patience.abort()
  const timer = setTimeout(stop, 45000)
  if (signal)
    signal.addEventListener('abort', stop)
  try {
    const response = await fetch('/api/' + who.id, {
      method: 'POST', headers: { 'Content-Type': 'application/octet-stream' }, body: join(nonce, sealed),
      signal: patience.signal, cache: 'no-store', credentials: 'omit', redirect: 'error'
    })
    if (response.status === 403)
      throw Object.assign(new Error('refused'), { refused: true })
    if (!response.ok)
      throw new Error('status ' + response.status)
    const data = new Uint8Array(await response.arrayBuffer())
    // Sealed for this very question, or it doesn't open.
    const plain = chacha20poly1305(who.key, data.subarray(0, 12), join(fromHermod, nonce)).decrypt(data.subarray(12))
    const length = new DataView(plain.buffer, plain.byteOffset).getUint32(0)
    return { ...JSON.parse(new TextDecoder().decode(plain.subarray(4, 4 + length))), bytes: plain.subarray(4 + length) }
  } finally {
    clearTimeout(timer)
    if (signal)
      signal.removeEventListener('abort', stop)
  }
}

let greeting = null
function hello() {
  greeting = greeting || (async () => {
    try {
      const r = await exchange(me, { op: 'hello', name: phoneName() })
      session = r.s
      rev = r.rev
      chunk = r.chunk
      $('status').dataset.computer = r.computer
      messages.clear()
      take(r.messages)
    } finally {
      greeting = null
    }
  })()
  return greeting
}
async function ask(op, head, body, signal) {
  for (let i = 0; ; i++) {
    if (!session)
      await hello()
    const r = await exchange(me, { ...head, op, s: session, id: hex(random(8)) }, body, signal)
    if (r.error === 'removed')
      throw Object.assign(new Error('removed'), { refused: true, removed: true })
    if (r.error !== 'session' || i > 0)
      return r
    session = ''       // Hermod was started again
  }
}

// ---- connecting

function phoneName() {
  const ua = navigator.userAgent
  const model = /Android [^;)]*; ([^;)]+?)(?: Build\/[^;)]*)?[;)]/.exec(ua)
  if (/iPhone/.test(ua)) return 'iPhone'
  if (/iPad/.test(ua)) return 'iPad'
  if (model && model[1].length > 1 && !/^(Mobile|Tablet|rv:.*|wv)$/.test(model[1])) return model[1]
  return /Android/.test(ua) ? 'Android phone' : 'Phone'
}
function keep(value) {
  try {
    if (value)
      localStorage.setItem('gna', JSON.stringify(value))
    else
      localStorage.removeItem('gna')
  } catch { /* only until the page is closed, then */ }
}
function kept() {
  try {
    const v = JSON.parse(localStorage.getItem('gna'))
    return v && v.id && v.key ? { id: v.id, key: unbase64(v.key) } : null
  } catch {
    return null
  }
}
async function start() {
  const code = /^#([0-9a-f]{16})\.([A-Za-z0-9_-]{43})$/.exec(location.hash)
  me = kept()
  if (code) {
    try {
      status('Connecting…')
      // The same claim if the page is loaded again halfway.
      let claim = hex(random(16))
      try {
        claim = sessionStorage.getItem(code[1]) || claim
        sessionStorage.setItem(code[1], claim)
      } catch { /* a new one then */ }
      const r = await exchange({ id: code[1], key: unbase64(code[2]) }, { op: 'hello', claim })
      keep({ id: code[1], key: r.key })
      me = { id: code[1], key: unbase64(r.key) }
    } catch (e) {
      if (!e.refused)
        return setup('Can’t reach Hermod', 'Check that this phone is on the same Wi-Fi as the computer, then try again.', true)
      // Scanned before: the key it got then is the one that counts.
      if (!me)
        return setup('This code was used or is too old', 'In Hermod, open the menu, choose ' + document.title + ' and connect a phone for a new one.')
    }
    history.replaceState(null, '', location.pathname)
  }
  if (!me)
    return setup('Connect this phone', 'In Hermod, open the menu, choose ' + document.title + ', then scan the code it shows.')
  follow()
}
async function follow() {
  let pause = 1000
  while (me) {
    try {
      if (!session)
        await hello()
      status('')
      pause = 1000
      flush()
      reading = new AbortController()
      const r = await ask('poll', { since: rev }, null, reading.signal)
      if (r.error)
        throw new Error(r.error)
      rev = r.rev
      take(r.messages || [])
    } catch (e) {
      if (!me)
        return               // disconnected here meanwhile
      if (e.refused) {
        session = ''
        messages.clear()
        $('messages').replaceChildren()
        if (e.removed)
          keep(null)
        return setup('This phone isn’t connected any more', 'In Hermod, open the menu, choose ' + document.title + ' and scan a new code.', !e.removed)
      }
      if (reading && reading.woken)
        continue
      status('Can’t reach Hermod. Is it open, and on the same Wi-Fi?', true)
      await new Promise(done => {
        wake = done
        setTimeout(done, pause)
      })
      pause = Math.min(pause * 2, 15000)
    }
  }
}
let wake = () => {}
// A phone that was in a pocket asks at once; its old request may be dead.
document.addEventListener('visibilitychange', () => {
  if (document.visibilityState !== 'visible')
    return
  wake()
  if (reading) {
    reading.woken = true
    reading.abort()
  }
})

// ---- what's on the page

function status(text, away) {
  const s = $('status')
  s.textContent = text || 'Connected to ' + (s.dataset.computer || 'Hermod')
  s.classList.toggle('away', !!away)
  if (!text) {
    $('setup').hidden = true
    for (const id of ['chat', 'composer', 'leave'])
      $(id).hidden = false
  }
}
function setup(title, text, again) {
  status('Not connected', true)
  for (const id of ['chat', 'composer', 'leave'])
    $(id).hidden = true
  $('setup').hidden = false
  $('setup-title').textContent = title
  $('setup-text').textContent = text
  $('again').hidden = !again
}
let toastTimer = 0
function toast(text) {
  $('toast').textContent = text
  $('toast').hidden = false
  clearTimeout(toastTimer)
  toastTimer = setTimeout(() => { $('toast').hidden = true }, 4000)
}
const troubles = {
  space: 'The computer has too little space for it.', large: 'It’s too large.', many: 'Too many files at once.',
  write: 'The computer couldn’t save it.', unreadable: 'The phone can’t read it any more.', gone: 'The file isn’t on the computer any more.'
}
function sizeText(n) {
  return n < 1024 ? n + ' B' : n < 1024 ** 2 ? Math.round(n / 1024) + ' KB' : n < 1024 ** 3 ? (n / 1024 ** 2).toFixed(1) + ' MB' : (n / 1024 ** 3).toFixed(2) + ' GB'
}
function make(tag, className, text) {
  const e = document.createElement(tag)
  if (className)
    e.className = className
  if (text !== undefined)
    e.textContent = text
  return e
}
function quiet(text, action) {
  const b = make('button', 'quiet', text)
  b.type = 'button'
  b.addEventListener('click', action)
  return b
}
// Text with its web addresses as links; nothing else in it means anything.
function linked(text) {
  const out = document.createDocumentFragment()
  let last = 0
  for (const m of text.matchAll(/\bhttps?:\/\/[^\s<>"]+/gi)) {
    const address = m[0].replace(/[.,;:!?)']+$/, '')
    out.append(text.slice(last, m.index))
    const a = make('a', '', address)
    a.href = address
    a.target = '_blank'
    a.rel = 'noopener noreferrer'
    out.append(a)
    last = m.index + address.length
  }
  out.append(text.slice(last))
  return out
}
async function copy(text) {
  let ok = false
  try {
    await navigator.clipboard.writeText(text)
    ok = true
  } catch {
    // Pages without https can't use that; the old way still works.
    const t = make('textarea')
    t.value = text
    t.readOnly = true
    t.className = 'hidden'
    document.body.append(t)
    t.select()
    t.setSelectionRange(0, text.length)
    ok = document.execCommand('copy')
    t.remove()
  }
  toast(ok ? 'Copied' : 'It couldn’t be copied')
}
// Only pictures get to be what they say: anything else is just bytes, so no
// file can act as a page of this address.
const pictures = ['image/png', 'image/jpeg', 'image/gif', 'image/webp']
async function save(m, button, bar) {
  button.disabled = true
  bar.hidden = false
  try {
    const parts = []
    for (let at = 0; at < m.size || at === 0;) {
      const r = await ask('get', { message: m.id, offset: at })
      if (r.error)
        throw Object.assign(new Error(r.error), { trouble: troubles[r.error] })
      parts.push(r.bytes.slice())
      at += r.bytes.length
      bar.value = m.size ? at / m.size : 1
      if (r.bytes.length === 0)
        break
    }
    const a = make('a')
    a.href = URL.createObjectURL(new Blob(parts, { type: pictures.includes(m.type) ? m.type : 'application/octet-stream' }))
    a.download = m.name
    document.body.append(a)
    a.click()
    a.remove()
    setTimeout(() => URL.revokeObjectURL(a.href), 60000)
  } catch (e) {
    toast(e.trouble || 'It couldn’t be fetched. Try again.')
  }
  button.disabled = false
  bar.hidden = true
}
function row(m) {
  const li = make('li', m.mine ? 'mine' : '')
  const bubble = make('div', 'bubble'), under = make('div', 'under')
  const when = new Date(m.time)
  const today = when.toDateString() === new Date().toDateString()
  under.append(make('span', '', when.toLocaleString([], today ? { timeStyle: 'short' } : { dateStyle: 'medium', timeStyle: 'short' })))
  if (m.kind === 'file') {
    if (pictures.includes(m.type) && m.there)
      ask('thumb', { message: m.id }).then(r => {
        if (!r.bytes || !r.bytes.length)
          return
        const image = make('img')
        image.alt = ''
        image.src = URL.createObjectURL(new Blob([r.bytes.slice()], { type: 'image/jpeg' }))
        const low = atEnd()
        image.onload = () => { if (low) toEnd() }
        bubble.prepend(image)
      }).catch(() => {})
    const bar = make('progress')
    bar.hidden = true
    bubble.append(make('div', 'file', m.name), make('div', 'size', sizeText(m.size)), bar)
    if (m.there) {
      const button = quiet('Save', () => save(m, button, bar))
      under.append(button)
    }
  } else {
    bubble.append(linked(m.text))
    under.append(quiet('Copy', () => copy(m.text)))
  }
  under.append(quiet('Delete', async () => {
    try {
      await ask('delete', { message: m.id })
    } catch {
      toast('It couldn’t be deleted. Try again.')
    }
  }))
  li.append(bubble, under)
  return li
}
function waitingRow(item) {
  const li = make('li', 'mine waiting')
  const bubble = make('div', 'bubble'), under = make('div', 'under')
  if (item.file) {
    item.bar = make('progress')
    item.bar.value = 0
    bubble.append(make('div', 'file', item.file.name), make('div', 'size', sizeText(item.file.size)), item.bar)
  } else {
    bubble.append(linked(item.text))
  }
  under.append(make('span', '', 'Sending…'), quiet('Cancel', () => {
    drop(item)
    if (item.file)
      ask('cancel', { uid: item.uid }).catch(() => {})
  }))
  li.append(bubble, under)
  return li
}
function atEnd() {
  const c = $('chat')
  return c.scrollHeight - c.scrollTop - c.clientHeight < 80
}
function toEnd() { $('chat').scrollTop = $('chat').scrollHeight }
function take(list) {
  const low = atEnd()
  for (const m of list) {
    const known = messages.get(m.id)
    if (known && known.element)
      known.element.remove()
    messages.delete(m.id)
    if (m.gone)
      continue
    m.element = row(m)
    messages.set(m.id, m)
    const item = outbox.find(o => o.uid === m.uid)
    if (item)
      drop(item)
  }
  const ordered = [...messages.values()].sort((a, b) => a.id - b.id)
  $('messages').replaceChildren(...ordered.map(m => m.element), ...outbox.map(o => o.element))
  $('empty').hidden = ordered.length + outbox.length > 0
  if (low)
    toEnd()
}

// ---- sending: in order, going on where it was after a lost connection

function drop(item) {
  const i = outbox.indexOf(item)
  if (i >= 0)
    outbox.splice(i, 1)
  item.element.remove()
}
function post(item) {
  item.uid = hex(random(16))
  item.element = waitingRow(item)
  outbox.push(item)
  $('messages').append(item.element)
  $('empty').hidden = true
  toEnd()
  flush()
}
async function sendFile(item) {
  const about = { uid: item.uid, name: item.file.name, size: item.file.size, type: item.file.type }
  let r = await ask('file', about)
  while (!r.done && !r.error && outbox.includes(item)) {
    item.bar.value = r.received / item.file.size
    let part = new Uint8Array(0)
    try {
      part = new Uint8Array(await item.file.slice(r.received, r.received + chunk).arrayBuffer())
    } catch { /* it was moved or deleted meanwhile */ }
    if (!part.length)
      return { error: 'unreadable' }
    r = await ask('chunk', { uid: item.uid, offset: r.received }, part)
    if (r.error === 'restart')
      r = await ask('file', about)
  }
  return r
}
async function flush() {
  if (sending)
    return
  sending = true
  try {
    for (let item; (item = outbox.find(o => !o.sent));) {
      let r
      if (item.file) {
        r = await sendFile(item)
      } else {
        r = await ask('text', { uid: item.uid, text: item.text })
      }
      if (r.error) {
        toast((item.file ? '“' + item.file.name + '” wasn’t sent. ' : 'It wasn’t sent. ') + (troubles[r.error] || ''))
        drop(item)
      } else {
        // It comes back as a message, which takes this one's place (take).
        item.sent = true
      }
    }
  } catch (e) {
    /* follow() says so, and starts this again when Hermod is back */
  }
  sending = false
}

$('send').addEventListener('click', () => {
  const text = $('text').value.trim()
  if (!text)
    return
  $('text').value = ''
  grow()
  post({ text })
  $('text').focus()
})
function grow() {
  $('text').style.height = 'auto'
  $('text').style.height = Math.min($('text').scrollHeight + 2, 140) + 'px'
}
$('text').addEventListener('input', grow)
$('text').addEventListener('keydown', e => {
  // Ctrl+Enter for a keyboard; Enter alone is a new line, as phones expect.
  if (e.key === 'Enter' && (e.ctrlKey || e.metaKey)) {
    e.preventDefault()
    $('send').click()
  }
})
$('files').addEventListener('change', () => {
  for (const file of $('files').files)
    post({ file })
  $('files').value = ''
})
$('again').addEventListener('click', () => location.reload())
// A code scanned into this very tab only changes what's after the #.
window.addEventListener('hashchange', () => location.reload())
$('leave').addEventListener('click', async () => {
  if (!confirm('Disconnect this phone? To connect it again you scan a new code.'))
    return
  try {
    await ask('leave', {})
  } catch { /* Hermod can also remove it */ }
  // No loading again: without a phone to wait for, Hermod may not answer.
  keep(null)
  me = null
  session = ''
  messages.clear()
  outbox.length = 0
  $('messages').replaceChildren()
  wake()
  if (reading)
    reading.abort()
  setup('This phone is disconnected', 'To connect it again, open the menu in Hermod, choose ' + document.title + ' and scan the code it shows.')
})
start()
