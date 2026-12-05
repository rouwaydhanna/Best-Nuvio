// --pre-js of the decoder queue test (tests/decodefila-tizen.sh).
//
// Node has no createImageBitmap or OffscreenCanvas, but it has what matters for
// the BRIDGE: SharedArrayBuffer, Atomics in a worker_thread and real Emscripten
// pthreads. This file swaps only the CODEC: the `Worker` requested by
// src/webp.c with the name 'decodificador.js' becomes a worker_thread that runs
// the REAL tools/decodificador.js, with a fake createImageBitmap. The fake image
// is a real PNG up to the IHDR (webp.c reads the size from there) followed by a
// "FAKE" record with color and delay in ms. Each of the test's requests has a
// unique color: a pixel swapped between requests shows up as a wrong color, and
// a block never written shows up as the decoy color the test leaves in freed
// memory.
//
// NV_SHIM_MORTO=1: the Worker "dies" (onerror) 30 ms after coming up and never
// answers; the main thread gets the same fake codec, and the test exercises
// src/webp.c's rerouting to the old path.
(function () {
  var wt = require('node:worker_threads');
  if (!wt.isMainThread) return;           // pthreads do Emscripten: nada a fazer
  var path = require('node:path');
  var Original = globalThis.Worker;
  var raiz = process.env.NV_RAIZ || process.cwd();
  var morto = process.env.NV_SHIM_MORTO === '1';
  var codec = [
    "function Bmp(w, h, c) { this.width = w; this.height = h; this.c = c; }",
    "Bmp.prototype.close = function () {};",
    "globalThis.createImageBitmap = function (blob) {",
    "  return blob.arrayBuffer().then(function (ab) {",
    "    var b = new Uint8Array(ab), o = 24;",
    "    if (b.length < o + 16 || b[o] !== 70 || b[o + 1] !== 65 || b[o + 2] !== 75 || b[o + 3] !== 69) throw new Error('formato');",
    "    var w = b[o + 4] | (b[o + 5] << 8), h = b[o + 6] | (b[o + 7] << 8), atraso = b[o + 12] | (b[o + 13] << 8);",
    "    var c = [b[o + 8], b[o + 9], b[o + 10], b[o + 11]];",
    "    return new Promise(function (ok) { setTimeout(function () { ok(new Bmp(w, h, c)); }, atraso); });",
    "  });",
    "};",
    "function Tela(w, h) { this.width = w; this.height = h; this.c = [0, 0, 0, 0]; }",
    "Tela.prototype.getContext = function () { var cv = this; return {",
    "  drawImage: function (bmp) { cv.c = bmp.c; },",
    "  getImageData: function (x, y, w, h) { var d = new Uint8ClampedArray(w * h * 4);",
    "    for (var i = 0; i < d.length; i += 4) { d[i] = cv.c[0]; d[i + 1] = cv.c[1]; d[i + 2] = cv.c[2]; d[i + 3] = cv.c[3]; }",
    "    return { data: d }; } }; };",
    "globalThis.OffscreenCanvas = Tela;"
  ].join('\n');
  var boot = [
    "var wt = require('node:worker_threads');",
    "globalThis.self = globalThis;",
    "self.postMessage = function (m, t) { wt.parentPort.postMessage(m, t); };",
    codec,
    "wt.parentPort.on('message', function (d) { if (self.onmessage) self.onmessage({ data: d }); });",
    "require(" + JSON.stringify(path.join(raiz, 'tools/decodificador.js')) + ");"
  ].join('\n');
  function Falso() {
    var eu = this;
    if (morto) {
      setTimeout(function () { if (eu.onerror) eu.onerror({ message: 'teste: worker morto' }); }, 30);
      this.postMessage = function () {};
      return;
    }
    var w = new Original(boot, { eval: true });
    w.on('message', function (m) { if (eu.onmessage) eu.onmessage({ data: m }); });
    w.on('error', function (e) { if (eu.onerror) eu.onerror(e); });
    w.unref();
    this.postMessage = function (m, t) { w.postMessage(m, t); };
  }
  globalThis.Worker = function (url, opts) {
    if (url === 'decodificador.js') return new Falso();
    return new Original(url, opts);
  };
  // NV_SHIM_OCUPADO=<ms>: the MAIN THREAD stays busy in blocks of <ms>, with 20 ms
  // free between one and the next — the role of the 1 to 31 s long tasks in the
  // Samsung 1.4.1 logs. A request that depends on the main thread waits for the
  // whole block; the direct channel (src/webp.c, sentinel) shouldn't even notice.
  var ocupado = parseInt(process.env.NV_SHIM_OCUPADO || '0', 10);
  if (ocupado > 0) {
    var tOcup = setInterval(function () { var t0 = Date.now(); while (Date.now() - t0 < ocupado) {} }, 20);
    tOcup.unref();
  }
  // webp.c only picks the Worker when the main thread says it has OffscreenCanvas.
  (0, eval)(codec);
  if (morto) globalThis.document = { createElement: function () { return new globalThis.OffscreenCanvas(0, 0); } };
})();
