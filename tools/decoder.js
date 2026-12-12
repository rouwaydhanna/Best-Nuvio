// IMAGE DECODER OFF THE MAIN THREAD (Tizen target).
//
// Up to 1.3.2 the browser decoded the image on the MAIN THREAD: createImageBitmap
// did run off it, but the downscaled drawImage and the
// getImageData that bring the pixels into the heap ran in the `then`, between two
// app frames. On the AU7000 (#72) this showed up as `swap=1004` ms in the
// [quadro] and FPS=2 while a row loaded: each art cost up to 1 s
// of stalled main thread, and a row has six.
//
// This Worker does all of that here: it receives the request, reads the compressed bytes
// DIRECTLY from the WASM shared memory, decodes and downscales in an
// OffscreenCanvas and writes the pixels into the block that C ALREADY allocated. The main
// thread only forwards the request (one postMessage) and touches no pixel at all.
//
// THIS WORKER NEVER WAITS FOR ANYONE (22/09/2026). Up to 1.4.1 it asked C for the
// block after the decode and sat in Atomics.wait for up to 8 s for the answer;
// when C had already given up on the request, that was 8 s stalled for nobody, with the
// whole queue behind it (a 128x128 icon taking 17 s on the Samsung). Now C
// allocates everything beforehand, from the header's size, and the Worker only closes the job.
//
// PROTOCOL, in job[0] (int32 in the shared memory; the full layout
// is in src/webp.c, enum J_*):
//   0  open: C waits
//   1  ready: job[1]=w job[2]=h (0 = failed) job[4]=ow job[5]=oh; pixels in
//      job[3], which has job[8] bytes — never write beyond that
//   4  C gave up: nothing was freed, the job is still ours
//   5  dropped: we finished an abandoned job; only now does C free it
// job[7] is the request number: if it doesn't match the message, the job is no longer
// this request and nothing is touched.
//
// TWO ROLES, ONE FILE (23/09/2026). src/webp.c creates this file TWICE
// at startup (navegador_iniciar):
//   - the DECODER, which receives requests through the main thread (old path)
//     or through a MessagePort (`porta`, direct channel);
//   - the SENTINEL (`sentinela: 1`), which sleeps in Atomics.wait on top of a
//     stack of jobs in shared memory, pops what C's decode
//     threads pushed and forwards it through the other end of the port. It never
//     returns to the event loop, and that is why it exists: the decoder needs
//     its own loop free for createImageBitmap's promises.
// With that a request goes from the decode thread to the decoder without passing through the
// main thread, which in the Samsung logs is busy for 1 to 31 s. Each
// role sets a bit in canalEstado when it is up; C only uses the channel with
// both set.
//
// ES5 only: the TV's Chromium (76) doesn't go through esbuild here.
'use strict';
var HEAP32 = null, HEAPU8 = null;

function vivo(pJob, seq) {
  var e = Atomics.load(HEAP32, pJob);
  return HEAP32[pJob + 7] === seq && (e === 0 || e === 4);
}

// `direto`: it came through the direct channel, and the main thread keeps nothing of it —
// there is no `feito` to notify (it would just be extra work there).
function fim(pJob, seq, w, h, ow, oh, direto) {
  HEAP32[pJob + 1] = w; HEAP32[pJob + 2] = h;
  HEAP32[pJob + 4] = ow; HEAP32[pJob + 5] = oh;
  // 0 -> 1 hands over to C; if it already gave up (4), 4 -> 5 drops the job.
  if (Atomics.compareExchange(HEAP32, pJob, 0, 1) === 4) Atomics.compareExchange(HEAP32, pJob, 4, 5);
  Atomics.notify(HEAP32, pJob);
  if (!direto) self.postMessage({ feito: seq });
}

function decodificar(m) {
  var pJob = m.job >> 2, seq = m.seq;
  var largMax = m.largMax, d = !!m.direto;
  if (!vivo(pJob, seq)) return;
  // Abandoned before starting: spends no decode, just drops it.
  if (Atomics.load(HEAP32, pJob) === 4) { fim(pJob, seq, 0, 0, 0, 0, d); return; }
  // `slice`: copies into a plain ArrayBuffer. Blob doesn't accept a view over a
  // SharedArrayBuffer. job[9]/job[10] is C's COPY, which lives with the job.
  var bytes = HEAPU8.slice(HEAP32[pJob + 9], HEAP32[pJob + 9] + HEAP32[pJob + 10]);
  createImageBitmap(new Blob([bytes], { type: m.mime })).then(function (bmp) {
    var ow = bmp.width, oh = bmp.height, w = ow, h = oh;
    if (!vivo(pJob, seq)) { if (bmp.close) bmp.close(); return; }
    if (Atomics.load(HEAP32, pJob) === 4) { if (bmp.close) bmp.close(); fim(pJob, seq, 0, 0, 0, 0, d); return; }
    if (largMax > 0 && ow > largMax) {
      w = largMax;
      h = Math.max(1, Math.round(oh * largMax / ow));
    }
    if (!(w > 0 && h > 0) || w * h * 4 > HEAP32[pJob + 8] || !HEAP32[pJob + 3]) {
      if (bmp.close) bmp.close(); fim(pJob, seq, 0, 0, ow, oh, d); return;
    }
    var cv = new OffscreenCanvas(w, h);
    var cx = cv.getContext('2d');
    cx.imageSmoothingEnabled = true;
    if ('imageSmoothingQuality' in cx) cx.imageSmoothingQuality = 'high';
    cx.drawImage(bmp, 0, 0, w, h);
    if (bmp.close) bmp.close();
    HEAPU8.set(cx.getImageData(0, 0, w, h).data, HEAP32[pJob + 3]);
    fim(pJob, seq, w, h, ow, oh, d);
  }).catch(function () { if (vivo(pJob, seq)) fim(pJob, seq, 0, 0, 0, 0, d); });
}

// ANIMATED GIF: no longer goes through here (1.4.7, #84). The Worker composed the
// frames that the main thread sliced; since then GIF is decoded in C,
// in an app pthread (src/gif.c), and this file only decodes still images.

// Layout of the job the sentinel reads (mirror of src/webp.c's J_* enum).
var J_SEQ = 7, J_FILA = 12, J_MIME = 13, J_LARG = 14;

// SENTINEL. Treiber stack: C's threads push via CAS onto job[J_FILA];
// here the WHOLE stack is taken at once (exchange with 0), and so there is no
// ABA. The stack comes out newest to oldest; it forwards in arrival order.
// A job's fields are only read BEFORE it is forwarded: after that
// the decoder may close it and C may free it.
function sentinela(m) {
  var H = new Int32Array(m.memoria);
  var cab = m.cab >> 2, porta = m.porta;
  Atomics.or(H, m.canal >> 2, 2);
  for (;;) {
    var p = Atomics.exchange(H, cab, 0);
    if (!p) { Atomics.wait(H, cab, 0); continue; }
    var lista = [];
    while (p) { lista.push(p); p = H[(p >> 2) + J_FILA]; }
    for (var i = lista.length - 1; i >= 0; i--) {
      var j = lista[i] >> 2;
      var mc = H[j + J_MIME];
      porta.postMessage({ job: lista[i], seq: H[j + J_SEQ], mime: mc === 3 ? 'image/gif' : mc === 2 ? 'image/png' : 'image/webp',
                          largMax: H[j + J_LARG], direto: 1 });
    }
  }
}

function pedido(m) {
  if (!HEAP32) { return; }
  try { decodificar(m); } catch (e) { if (vivo(m.job >> 2, m.seq)) fim(m.job >> 2, m.seq, 0, 0, 0, 0, !!m.direto); }
}

self.onmessage = function (ev) {
  var m = ev.data;
  if (m.sentinela) { sentinela(m); return; }
  if (m.memoria) {
    HEAP32 = new Int32Array(m.memoria);
    HEAPU8 = new Uint8Array(m.memoria);
    if (m.porta) {
      m.porta.onmessage = function (e) { pedido(e.data); };
      Atomics.or(HEAP32, m.canal >> 2, 1);
    }
    return;
  }
  pedido(m);
};
