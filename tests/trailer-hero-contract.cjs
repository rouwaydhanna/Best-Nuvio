// Focused contract of the hero trailer.
//
// The important part of this test executes the real EM_JS bodies of
// src/trailer.c in a minimal DOM. This way, the events are fired on the
// elements that the app really creates; there is no second JS machine that
// could diverge from the callback compiled for Samsung.
const assert = require('node:assert/strict');
const fs = require('node:fs');

const layout = fs.readFileSync('src/layout.h', 'utf8');
const trailer = fs.readFileSync('src/trailer.c', 'utf8');
const apple = fs.readFileSync('src/trailer_apple.c', 'utf8');

function check(name, condition) {
  assert.ok(condition, name);
  console.log(`ok ${name}`);
}

const number = (name) => {
  const m = layout.match(new RegExp(`#define ${name} ([0-9]+)`));
  assert.ok(m, `constante ${name}`);
  return Number(m[1]);
};

const appleWait = number('NV_TRAILER_HERO_WAIT_MS');
const maxWait = number('NV_TRAILER_HERO_MAX_WAIT_MS');
const prepare = number('NV_TRAILER_HERO_PREPARES_MS');
check('janela Apple curta e finita', appleWait > 0 && appleWait <= 1500 && maxWait > appleWait);
check('preparacao tem prazo finito', prepare > 0 && prepare <= 5000);
check('explicit total ceiling for two sources',
  layout.includes('NV_TRAILER_HERO_MAX_TOTAL_WAIT_MS') &&
  layout.includes('NV_TRAILER_HERO_MAX_WAIT_MS + 2 * NV_TRAILER_HERO_PREPARES_MS'));

// Extract the JavaScript between the real EM_JS markers. The delimiters are
// intentionally explicit so this test fails if the bridge is moved or the
// implementation stops being the one that is exercised below.
function emjsBody(startMarker, endMarker) {
  const start = trailer.indexOf(startMarker);
  assert.ok(start >= 0, `EM_JS ausente: ${startMarker}`);
  const open = trailer.indexOf('{', start);
  const end = trailer.indexOf(endMarker, open);
  assert.ok(open >= 0 && end > open, `corpo EM_JS ausente: ${startMarker}`);
  return trailer.slice(open + 1, end);
}

const openBody = emjsBody(
  'EM_JS(int, trailer_js_open',
  '\n});\nEM_JS(void, trailer_js_cmd');
const closeBody = emjsBody(
  'EM_JS(void, trailer_js_close',
  '\n});\nEM_JS(int, trailer_js_state');
const stateBody = emjsBody(
  'EM_JS(int, trailer_js_state',
  '\n});\nEM_JS(int, trailer_js_paused');

function fakeElement(tag) {
  const e = {
    tagName: tag,
    listeners: Object.create(null),
    parentNode: null,
    children: [],
    style: {},
    attributes: {},
    paused: true,
    contentWindow: {
      messages: [],
      postMessage(message, origin) { this.messages.push({ message, origin }); },
    },
    addEventListener(name, fn) {
      (this.listeners[name] || (this.listeners[name] = [])).push(fn);
    },
    dispatch(name, event = {}) {
      for (const fn of this.listeners[name] || []) fn(event);
    },
    setAttribute(name, value) { this.attributes[name] = value; },
    removeAttribute(name) { delete this.attributes[name]; },
    appendChild(child) { child.parentNode = this; this.children.push(child); },
    removeChild(child) {
      const i = this.children.indexOf(child);
      if (i >= 0) this.children.splice(i, 1);
      child.parentNode = null;
    },
    play() {
      this.paused = false;
      return { catch() {} };
    },
    pause() { this.paused = true; },
    load() {},
  };
  return e;
}

const body = fakeElement('body');
const canvas = { getBoundingClientRect: () => ({ left: 10, top: 20, width: 1920, height: 1080 }) };
const messageListeners = [];
const diagLines = [];
const timers = [];
const fakeSetTimeout = (fn, ms) => { timers.push({ fn, ms }); return timers.length; };
const window = {
  __nvDiag(t) { diagLines.push(t); },
  addEventListener(name, fn) { if (name === 'message') messageListeners.push(fn); },
  dispatchMessage(source, message, origin = 'https://www.youtube.com') {
    for (const fn of messageListeners) fn({ source, data: message, origin });
  },
};
const document = {
  body,
  documentElement: body,
  getElementById(id) { return id === 'canvas' ? canvas : null; },
  createElement(tag) { return fakeElement(tag); },
};
const location = { origin: 'null' };
const Module = {};
const UTF8ToString = (value) => String(value);
const openJs = new Function(
  'Module', 'document', 'location', 'window', 'UTF8ToString', 'setTimeout', 'console',
  'source2', 'x', 'y', 'w', 'h', 'sound', 'zoom', 'proxy', openBody);
const quietConsole = { log() {} };
const closeJs = new Function('Module', 'document', 'location', 'window', 'UTF8ToString', closeBody);
const stateJs = new Function('Module', 'document', 'location', 'window', 'UTF8ToString', stateBody);
const open_ = (...args) => openJs(Module, document, location, window, UTF8ToString, fakeSetTimeout, quietConsole, ...args);
const fechar = () => closeJs(Module, document, location, window, UTF8ToString);
const estado = () => stateJs(Module, document, location, window, UTF8ToString);
const last = () => body.children[body.children.length - 1];

function fonteVideo(url) {
  return [url, 0, 0, 1920, 1080, 0, 1];
}
function fonteYoutube(id) {
  return [id, 0, 0, 1920, 1080, 0, 1];
}
function stateYoutube(f, value) {
  window.dispatchMessage(f.contentWindow, JSON.stringify({ event: 'onStateChange', info: value }));
}

// A -> B -> A, including reopening the same URL after close. Events emitted by
// the old video must not touch the current source.
open_(...fonteVideo('https://media.test/a.mp4'));
const videoA1 = last();
const gerA1 = Module.nvTrailer.gen;
open_(...fonteVideo('https://media.test/b.mp4'));
const videoB = last();
check('video source switch creates a new generation', Module.nvTrailer.gen === gerA1 + 1);
videoA1.dispatch('playing');
videoA1.dispatch('error');
check('old video events don’t change the current source', estado() === -1);
videoB.dispatch('playing');
videoB.dispatch('waiting');
check('video atual publica playing e buffering', estado() === 3);
open_(...fonteVideo('https://media.test/a.mp4'));
const videoA2 = last();
videoA1.dispatch('error');
check('old A doesn’t contaminate reopened A', estado() === -1 && videoA2 !== videoA1);
videoA2.dispatch('playing');
check('A reaberto toca normalmente', estado() === 1);
fechar();
videoA2.dispatch('error');
check('fechar invalida eventos pendentes', estado() === -2);
open_(...fonteVideo('https://media.test/a.mp4'));
const videoA3 = last();
check('mesma URL pode reabrir apos fechar', videoA3 !== videoA2 && estado() === -1);

// The iframe listener is shared for the session, so it must use the current
// source as well as the current generation before accepting postMessage.
open_(...fonteYoutube('dQw4w9WgXcQ'));
const frame1 = last();
stateYoutube(frame1, 1);
check('iframe atual aceita estado do YouTube', estado() === 1);
open_(...fonteYoutube('ZyX987abc12'));
const frame2 = last();
stateYoutube(frame1, 0);
check('postMessage do iframe antigo e ignorado', estado() === -1);
stateYoutube(frame2, 1);
check('postMessage do iframe atual e aceito', estado() === 1);
const sameFrame = last();
open_(...fonteYoutube('ZyX987abc12'));
check('mesma URL aberta enquanto toca reutiliza o elemento atual', last() === sameFrame);
fechar();
open_(...fonteYoutube('ZyX987abc12'));
const frame3 = last();
stateYoutube(frame2, 0);
check('old iframe doesn’t contaminate reopening the same URL', estado() === -1 && frame3 !== frame2);
stateYoutube(frame3, 1);
check('iframe reaberto aceita playback', estado() === 1);

// <video> DIAGNOSTIC (log 1646: HLS requested and not a single line after). One
// line per transition, through the app's channel (window.__nvDiag), with a measurement.
fechar();
diagLines.length = 0;
timers.length = 0;
open_(...fonteVideo('https://vod.test/diag.m3u8'));
const vd = last();
const ger = Module.nvTrailer.gen;
vd.videoWidth = 1186; vd.videoHeight = 496; vd.duration = 116.1;
vd.dispatch('loadedmetadata');
vd.dispatch('waiting'); vd.dispatch('waiting'); vd.dispatch('stalled'); vd.dispatch('stalled');
check('loadedmetadata loga WxH e duracao', diagLines.some((l) => l.startsWith(`[trailer-js] g${ger} loadedmetadata +`) && l.includes('1186x496 dur=116.1')));
check('waiting and stalled only the first of each', diagLines.filter((l) => / waiting /.test(l)).length === 1 && diagLines.filter((l) => / stalled /.test(l)).length === 1);
const prazo = timers.find((t) => t.ms === 8000);
check('prazo de 8 s armado no elemento', !!prazo);
prazo.fn();
check('no playing in 8 s becomes a line with readyState', diagLines.some((l) => l.includes('sem playing em 8 s') && l.includes('readyState=')));
vd.error = { code: 4, message: 'MEDIA_ERR_SRC_NOT_SUPPORTED' };
vd.dispatch('error');
check('error loga MediaError.code e message', diagLines.some((l) => l.includes(' error ') && l.includes('code=4 MEDIA_ERR_SRC_NOT_SUPPORTED')) && estado() === -3);
const ofPlaying = diagLines.length;
open_(...fonteVideo('https://vod.test/diag2.m3u8'));
const vd2 = last();
vd2.dispatch('playing');
timers[timers.length - 1].fn();
check('playing loga e cala o aviso de 8 s', diagLines.slice(ofPlaying).some((l) => / playing \+/.test(l)) &&
  !diagLines.slice(ofPlaying).some((l) => l.includes('sem playing')));

// SESSION DOES NOT GET STUCK (owner: "played a trailer and then none plays any
// more"). A trailer plays and ends, or fails, and closes; the one for ANOTHER
// title, opened afterwards, has to reach `playing` and be seen by the C as playing.
fechar();
open_(...fonteVideo('https://vod.test/tituloA.m3u8'));
const tA = last();
tA.dispatch('playing');
check('titulo A toca', estado() === 1);
tA.dispatch('ended');
check('titulo A termina', estado() === 0);
fechar();
check('closing goes back to the no-element state', estado() === -2 && !body.children.includes(tA));
open_(...fonteVideo('https://vod.test/tituloB.m3u8'));
const tB = last();
check('titulo B cria elemento novo e comeca preparando', tB !== tA && estado() === -1);
tA.dispatch('error');
check('late events from A don’t contaminate B', estado() === -1);
tB.dispatch('playing');
check('title B plays after A', estado() === 1);
tB.error = { code: 2, message: 'rede' };
tB.dispatch('error');
fechar();
open_(...fonteVideo('https://vod.test/tituloC.m3u8'));
const tC = last();
tC.dispatch('playing');
check('after an error, title C still plays', estado() === 1 && tC !== tB);
fechar();

// And with sound 0 the real element comes out muted in both forms (video and embed).
fechar();
open_('https://vod.test/mudo.m3u8', 0, 0, 1920, 1080, 0, 1);
check('Apple video with sound 0 starts muted', last().muted === true);
fechar();
open_('dQw4w9WgXcQ', 0, 0, 1920, 1080, 0, 1);
check('YouTube embed with sound 0 asks mute=1', /[?&]mute=1/.test(last().src));
fechar();
// --- #136 (AU7000): YouTube through the service's page, error 153 moves on, hero
// without an iframe, Samsung never opens the browser.
const PROXY = 'https://rec.exemplo.dev';
fechar();
open_('dQw4w9WgXcQ', 0, 0, 1920, 1080, 0, 1, PROXY);
const fp = last();
check('with the service, the iframe opens the /v1/trailer/yt page and not the direct embed',
  fp.src === PROXY + '/v1/trailer/yt?id=dQw4w9WgXcQ&mute=1');
window.dispatchMessage(fp.contentWindow, JSON.stringify({ event: 'onStateChange', info: 1 }), PROXY);
check('message relayed by the service page is accepted', estado() === 1);
window.dispatchMessage(fp.contentWindow, JSON.stringify({ event: 'onStateChange', info: 2 }), 'https://outra.origem');
check('mensagem de outra origem e ignorada', estado() === 1);
window.dispatchMessage(fp.contentWindow, JSON.stringify({ event: 'onError', info: 153 }), PROXY);
check('onError 153 becomes an error (-3), like <video>', estado() === -3);
window.dispatchMessage(fp.contentWindow, JSON.stringify({ event: 'onStateChange', info: 1 }), PROXY);
check('error is final: a late state doesn’t revive it', estado() === -3);
check('onError loga o codigo', diagLines.some((l) => l.includes('youtube onError 153')));
fechar();
open_('dQw4w9WgXcQ', 0, 0, 1920, 1080, 0, 1, '');
const fd = last();
check('no service, the old direct embed', /^https:\/\/www\.youtube\.com\/embed\/dQw4w9WgXcQ\?/.test(fd.src));
stateYoutube(fd, -1);
window.dispatchMessage(fd.contentWindow, JSON.stringify({ event: 'onError', info: 150 }));
check('embed direto: onError tambem vira -3', estado() === -3);
fechar();
timers.length = 0;
open_('ZyX987abc12', 0, 0, 1920, 1080, 0, 1, PROXY);
const fw = last();
const cao = timers.find((t) => t.ms === 10000);
check('iframe arms a 10 s deadline for onReady', !!cao);
cao.fn();
check('no onReady in 10 s becomes an error, without staying on the error screen', estado() === -3);
fechar();
timers.length = 0;
open_('ZyX987abc12', 0, 0, 1920, 1080, 0, 1, PROXY);
const fr = last();
window.dispatchMessage(fr.contentWindow, JSON.stringify({ event: 'onReady' }), PROXY);
timers.find((t) => t.ms === 10000).fn();
check('with onReady the deadline doesn’t kill the player', estado() === -1);
fechar();

console.log('trailer-hero-contract: tudo ok');
