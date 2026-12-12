// Focused contract of the hero trailer.
//
// The important part of this test executes the real EM_JS bodies of
// src/trailer.c in a minimal DOM. This way, the events are fired on the
// elements that the app really creates; there is no second JS machine that
// could diverge from the callback compiled for Samsung.
const assert = require('node:assert/strict');
const fs = require('node:fs');

const home = fs.readFileSync('src/home.c', 'utf8');
const layout = fs.readFileSync('src/layout.h', 'utf8');
const extras = fs.readFileSync('src/extras.c', 'utf8');
const trailer = fs.readFileSync('src/trailer.c', 'utf8');
const detail = fs.readFileSync('src/detail.c', 'utf8');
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
  'fonte', 'x', 'y', 'w', 'h', 'som', 'zoom', 'proxy', openBody);
const quietConsole = { log() {} };
const closeJs = new Function('Module', 'document', 'location', 'window', 'UTF8ToString', closeBody);
const stateJs = new Function('Module', 'document', 'location', 'window', 'UTF8ToString', stateBody);
const abrir = (...args) => openJs(Module, document, location, window, UTF8ToString, fakeSetTimeout, quietConsole, ...args);
const fechar = () => closeJs(Module, document, location, window, UTF8ToString);
const estado = () => stateJs(Module, document, location, window, UTF8ToString);
const ultimo = () => body.children[body.children.length - 1];

function fonteVideo(url) {
  return [url, 0, 0, 1920, 1080, 0, 1];
}
function fonteYoutube(id) {
  return [id, 0, 0, 1920, 1080, 0, 1];
}
function estadoYoutube(f, value) {
  window.dispatchMessage(f.contentWindow, JSON.stringify({ event: 'onStateChange', info: value }));
}

// A -> B -> A, including reopening the same URL after close. Events emitted by
// the old video must not touch the current source.
abrir(...fonteVideo('https://media.test/a.mp4'));
const videoA1 = ultimo();
const gerA1 = Module.nvTrailer.geracao;
abrir(...fonteVideo('https://media.test/b.mp4'));
const videoB = ultimo();
check('video source switch creates a new generation', Module.nvTrailer.geracao === gerA1 + 1);
videoA1.dispatch('playing');
videoA1.dispatch('error');
check('old video events don’t change the current source', estado() === -1);
videoB.dispatch('playing');
videoB.dispatch('waiting');
check('video atual publica playing e buffering', estado() === 3);
abrir(...fonteVideo('https://media.test/a.mp4'));
const videoA2 = ultimo();
videoA1.dispatch('error');
check('old A doesn’t contaminate reopened A', estado() === -1 && videoA2 !== videoA1);
videoA2.dispatch('playing');
check('A reaberto toca normalmente', estado() === 1);
fechar();
videoA2.dispatch('error');
check('fechar invalida eventos pendentes', estado() === -2);
abrir(...fonteVideo('https://media.test/a.mp4'));
const videoA3 = ultimo();
check('mesma URL pode reabrir apos fechar', videoA3 !== videoA2 && estado() === -1);

// The iframe listener is shared for the session, so it must use the current
// source as well as the current generation before accepting postMessage.
abrir(...fonteYoutube('dQw4w9WgXcQ'));
const frame1 = ultimo();
estadoYoutube(frame1, 1);
check('iframe atual aceita estado do YouTube', estado() === 1);
abrir(...fonteYoutube('ZyX987abc12'));
const frame2 = ultimo();
estadoYoutube(frame1, 0);
check('postMessage do iframe antigo e ignorado', estado() === -1);
estadoYoutube(frame2, 1);
check('postMessage do iframe atual e aceito', estado() === 1);
const mesmaFrame = ultimo();
abrir(...fonteYoutube('ZyX987abc12'));
check('mesma URL aberta enquanto toca reutiliza o elemento atual', ultimo() === mesmaFrame);
fechar();
abrir(...fonteYoutube('ZyX987abc12'));
const frame3 = ultimo();
estadoYoutube(frame2, 0);
check('old iframe doesn’t contaminate reopening the same URL', estado() === -1 && frame3 !== frame2);
estadoYoutube(frame3, 1);
check('iframe reaberto aceita playback', estado() === 1);

// <video> DIAGNOSTIC (log 1646: HLS requested and not a single line after). One
// line per transition, through the app's channel (window.__nvDiag), with a measurement.
fechar();
diagLines.length = 0;
timers.length = 0;
abrir(...fonteVideo('https://vod.test/diag.m3u8'));
const vd = ultimo();
const ger = Module.nvTrailer.geracao;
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
const doPlaying = diagLines.length;
abrir(...fonteVideo('https://vod.test/diag2.m3u8'));
const vd2 = ultimo();
vd2.dispatch('playing');
timers[timers.length - 1].fn();
check('playing loga e cala o aviso de 8 s', diagLines.slice(doPlaying).some((l) => / playing \+/.test(l)) &&
  !diagLines.slice(doPlaying).some((l) => l.includes('sem playing')));

// SESSION DOES NOT GET STUCK (owner: "played a trailer and then none plays any
// more"). A trailer plays and ends, or fails, and closes; the one for ANOTHER
// title, opened afterwards, has to reach `playing` and be seen by the C as playing.
fechar();
abrir(...fonteVideo('https://vod.test/tituloA.m3u8'));
const tA = ultimo();
tA.dispatch('playing');
check('titulo A toca', estado() === 1);
tA.dispatch('ended');
check('titulo A termina', estado() === 0);
fechar();
check('closing goes back to the no-element state', estado() === -2 && !body.children.includes(tA));
abrir(...fonteVideo('https://vod.test/tituloB.m3u8'));
const tB = ultimo();
check('titulo B cria elemento novo e comeca preparando', tB !== tA && estado() === -1);
tA.dispatch('error');
check('late events from A don’t contaminate B', estado() === -1);
tB.dispatch('playing');
check('title B plays after A', estado() === 1);
tB.error = { code: 2, message: 'rede' };
tB.dispatch('error');
fechar();
abrir(...fonteVideo('https://vod.test/tituloC.m3u8'));
const tC = ultimo();
tC.dispatch('playing');
check('after an error, title C still plays', estado() === 1 && tC !== tB);
fechar();

// These checks protect the C state machine around the real bridge. They are
// deliberately small; the event behavior above is the executable evidence.
check('hero reseta fade ao trocar ou desligar', /heroTrailerFade = 0\.0f/.test(home) && /!ajustes_trailer_hero\(\)/.test(home));
check('hero updates fade even while waiting for a source', home.includes('goto trailer_hero_end;') && home.includes('trailer_hero_end:'));
check('preparation respects the total budget', /heroTrailerPrazoPreparacao/.test(home) && /NV_TRAILER_HERO_MAX_ESPERA_MS/.test(home));
check('hero pede retry idempotente no mesmo titulo', /if \(!heroTrailerTentado\)[\s\S]*extras_hero_trailer_pedir/.test(home));
check('worker doesn’t use broad metadata', /\/videos\?api_key=/.test(extras) && !/lacoHeroTrailer[\s\S]*extras_pedir\(/.test(extras));
check('empty retry has a cooldown and no permanent block', extras.includes('HERO_TRAILER_RETRY_S') && !/heroTrailerTentativas >= 2/.test(extras));

// Samsung: the <video> never receives Apple's master (the TV's HLS engine hangs
// on its ABR — trailer_apple.c, varianteMidia), only the media playlist.
check('Samsung delivers the media variant, not the master',
  /#ifdef __EMSCRIPTEN__\s*r = e->toca\[0\] \? e->toca : NULL;/.test(apple) && /varianteMidia\(m, /.test(apple));
// Title page: deadline and next step, with a log.
const prep = number('NV_TRAILER_PREPARES_MS');
check('detalhe tem prazo finito de preparo (~8 s)', prep >= 5000 && prep <= 10000);
check('detail: no playing within the deadline or error moves to the setting’s next source and logs',
  /trailerPrazo = agora \+ NV_TRAILER_PREPARA_MS/.test(detail) &&
  /\[trailer\] detalhe: %s %d ms/.test(detail) &&
  /trailerfonte_depois\(trailerfonte_ajuste\(\), trailerfonte_tizen\(\), trailerEtapa\)/.test(detail) &&
  /trailerEtapa = prox;/.test(detail) && /trailerEtapa = -1;/.test(detail) &&
  /while \(prox && !\(seg = trailerUrlDaFonte\(prox\)\)\)/.test(detail));
check('hero logs giving up on each source', /\[trailer\] hero: sem playing em %d ms/.test(home));
// The order itself (Apple waits to answer; a fixed source is the only one) is
// proved in tests/trailer-source.c, with both platforms. Here: the hero uses that
// rule and only holds while Apple's window has not expired.
check('hero doesn’t open the next source before Apple answers',
  /c\.appleRespondeu = trailerapple_respondeu\(ci->imdb\) \|\| venceu;/.test(home) &&
  /if \(d == TRF_ESPERA && !venceu\) goto trailer_hero_fim;/.test(home) &&
  /venceu = decorrido >= NV_TRAILER_HERO_MAX_ESPERA_MS/.test(home));
check('hero and detail choose by the "Trailer source" setting rule',
  /trailerfonte_escolher\(trailerfonte_ajuste\(\), trailerfonte_tizen\(\), &c, &u, &qual\)/.test(home) &&
  /trailerfonte_escolher\(aj, tz, &c, &u, &q\)/.test(detail));

// SAMSUNG ALWAYS MUTES (owner, 22/09/2026: "trailer stays mute"). Three locks:
// OK in full screen does not choose a source by sound, it asks for the platform's
// sound, and trailer_abrir zeroes the sound before reaching the element.
check('detail no longer has "with sound -> YouTube first"',
  !/if \(som && k < extras_n_trailers\(\)/.test(detail) && !/trailerFonte\(foco\.coluna, 1\)/.test(detail));
// Since 1.5.36 (Roro, 05/12/2026) full screen also OPENS MUTED; UP turns the
// sound on where the platform has it (trailer_definir_som checks
// trailerfonte_com_som), never a hard-wired 1.
// Roro 06/12: a trailer the person ASKED for plays with sound; the background
// one grows and swaps to the audio playlist. trailer.c still refuses sound where
// the source never has it.
check('requested trailer opens with sound; the background one grows and turns sound on',
  /trailer_abrir\(u, tela, 0, 1\); trailer_definir_som\(1\);/.test(detail) &&
  /else trailer_abrir\(u, tela, 1, 1\);/.test(detail) &&
  /if \(!aberto \|\| !trailerfonte_com_som\(trailerfonte_tizen\(\)\)\) return;/.test(trailer));
{
  const i = trailer.indexOf('void trailer_open(const char *fonte');
  const trava = trailer.indexOf('if (!trailer_source_with_sound(trailer_source_tizen())) som = 0;', i);
  const js = trailer.indexOf('trailer_js_open(fonte, r.x, r.y, r.w, r.h, som', i);
  check('trailer_open zeroes the sound before the element on Samsung', i >= 0 && trava > i && js > trava);
}
// And with sound 0 the real element comes out muted in both forms (video and embed).
fechar();
abrir('https://vod.test/mudo.m3u8', 0, 0, 1920, 1080, 0, 1);
check('Apple video with sound 0 starts muted', ultimo().muted === true);
fechar();
abrir('dQw4w9WgXcQ', 0, 0, 1920, 1080, 0, 1);
check('YouTube embed with sound 0 asks mute=1', /[?&]mute=1/.test(ultimo().src));
fechar();
check('C logs every state transition and the state on every try',
  /\[trailer\] estado %d -> %d/.test(trailer) && /\[trailer\] tentativa: aberto=%d/.test(trailer));

// --- #136 (AU7000): YouTube through the service's page, error 153 moves on, hero
// without an iframe, Samsung never opens the browser.
const PROXY = 'https://rec.exemplo.dev';
fechar();
abrir('dQw4w9WgXcQ', 0, 0, 1920, 1080, 0, 1, PROXY);
const fp = ultimo();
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
abrir('dQw4w9WgXcQ', 0, 0, 1920, 1080, 0, 1, '');
const fd = ultimo();
check('no service, the old direct embed', /^https:\/\/www\.youtube\.com\/embed\/dQw4w9WgXcQ\?/.test(fd.src));
estadoYoutube(fd, -1);
window.dispatchMessage(fd.contentWindow, JSON.stringify({ event: 'onError', info: 150 }));
check('embed direto: onError tambem vira -3', estado() === -3);
fechar();
timers.length = 0;
abrir('ZyX987abc12', 0, 0, 1920, 1080, 0, 1, PROXY);
const fw = ultimo();
const cao = timers.find((t) => t.ms === 10000);
check('iframe arms a 10 s deadline for onReady', !!cao);
cao.fn();
check('no onReady in 10 s becomes an error, without staying on the error screen', estado() === -3);
fechar();
timers.length = 0;
abrir('ZyX987abc12', 0, 0, 1920, 1080, 0, 1, PROXY);
const fr = ultimo();
window.dispatchMessage(fr.contentWindow, JSON.stringify({ event: 'onReady' }), PROXY);
timers.find((t) => t.ms === 10000).fn();
check('with onReady the deadline doesn’t kill the player', estado() === -1);
fechar();
check('C passa NV_REC_URL ao elemento', /trailer_js_abrir\(fonte, r\.x, r\.y, r\.w, r\.h, som, ajustes_trailer_zoom\(\), NV_REC_URL\)/.test(trailer));
check('Samsung hero doesn’t open YouTube (iframe = ~1 s long task)',
  /#ifdef __EMSCRIPTEN__[\s\S]{0,900}c\.youtube = NULL;\s*c\.youtubeRespondeu = 1;/.test(home));
check('hero and detail ask IMDb on Samsung when there is a service',
  /if \(\(!trailerfonte_tizen\(\) \|\| trailerfonte_imdb_tizen\(\)\) && trailerfonte_imdb_mudo\(\)\) trailerimdb_pedir\(ci->imdb\);/.test(home) &&
  /if \(!trailerfonte_tizen\(\) \|\| trailerfonte_imdb_tizen\(\)\) trailerimdb_pedir\(ci->imdb\);/.test(detail));
{
  const i = extras.indexOf('void extras_trailer_open(int i)');
  const corpo = extras.slice(i, extras.indexOf('\n}\n', i));
  const tz = corpo.slice(corpo.indexOf('#if defined(__EMSCRIPTEN__)'), corpo.indexOf('#elif'));
  check('Samsung: extras_trailer_open doesn’t call window.open', i >= 0 && !/window\.open\(|emscripten_run_script/.test(tz));
}
check('detail: OK on the card without a source plays the card’s YouTube inside the app on Samsung',
  /trailer_abrir\(extras_trailer_yt\(foco\.coluna\), tela, 0, 1\);/.test(detail));

console.log('trailer-hero-contract: tudo ok');
