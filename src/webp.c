#include "webp.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sdlcompat.h"

// Two decoders behind the same door. Both deliver a freshly allocated RGBA block
// (bytes R,G,B,A in memory) and report the size; whoever builds the
// SDL_Surface is webp_load down below, just once.
static uint8_t *decode(const unsigned char *data, size_t n, int largMax,
                            int *lw, int *lh, int *ow, int *oh);
static void     release(uint8_t *px);

#ifdef __EMSCRIPTEN__
// ---------------------------------------------------------------- Tizen ----
//
// THE BROWSER ALREADY KNOWS HOW TO READ WEBP; the problem is that it only knows
// asynchronously, and this code runs on tex_cache's decode thread, which is
// synchronous. Emscripten has no libwebp port (see tools/tizen.sh) and the
// dlopen of the other branch does not exist in WASM — it compiles, always returns NULL,
// and that silence was exactly what the owner's TV showed:
//
//   [tex] decode falhou (Unsupported image format) tam=14312 magica=52494646
//
// 52494646 is "RIFF": plain WebP, coming from the posters addon.
//
// HOW THE BRIDGE WORKS (new protocol, 22/09/2026). The decode thread reads the
// size from the file HEADER (PNG IHDR, WebP VP8/VP8L/VP8X), computes the output
// size with the same formula as the Worker and ALLOCATES EVERYTHING BEFORE: a job
// block, a COPY of the compressed bytes and the pixel block. It sends a piece of JS to the MAIN THREAD, which only
// FORWARDS the request to a Worker of its own (tools/decoder.js), and sleeps on a futex. The Worker decodes
// (createImageBitmap), downscales (OffscreenCanvas), writes the pixels into the block
// that already exists and closes the job with a compareExchange. Nobody waits on
// anybody on the Worker side.
//
// WHY IT CHANGED (Samsung 1.4.1 logs): a 128x128 icon taking 8 to 17 s,
// `decode lento: 17702 ms ... menu_home.png`, `8047 ms ... play.png`. The old
// protocol asked for the malloc AFTER the decode (state 2 -> C allocates ->
// state 3) and the Worker, which is a single thread, sat in Atomics.wait for up to 8 s on
// that malloc. When C had already given up on the request (its deadline counts
// from the send, queue included), the Worker waited the full 8 s for
// nobody, and the WHOLE queue behind it blew its deadline too — each
// overrun generated another abandonment and another 8 s wait. tests/decodefila-tizen.sh
// reproduces it: with a 300 ms deadline and 1 slow request out of 7, the old protocol
// lost 44 of 60 FAST requests (5 ms); the new one loses 0.
//
// JOB OWNERSHIP. job[J_EST]:
//   0 OPEN        C waits; Worker (or main thread) works
//   1 READY       whoever decoded wrote J_W/J_H and the pixels; C consumes
//   4 ABANDONED   C passed the deadline and gave up (CAS 0 -> 4); nothing is freed
//   5 RELEASED    the Worker finished an abandoned job (CAS 4 -> 5): only now can
//                 C free the job, copy and pixels (sweep(), on the next request)
// C NEVER frees anything the Worker can still touch, and a job only returns to the
// allocator after 1 (consumed) or 5 (released) — so no late response
// can land on another request's memory. J_SEQ is a unique number per
// request: the Worker checks it before touching the job, which also discards a
// request re-forwarded by onerror after the job was freed.
//
// WHY IT LEFT THE MAIN THREAD (#72, AU7000, 1.3.2): the previous version did
// drawImage + getImageData in the `then`, on the main thread, and on the AU7000 each artwork
// cost up to 1 s of stalled frame loop (`swap=1004` in [quadro], FPS=2
// while the row loaded, and the app crashing midway). On the Mac this measured
// sub-millisecond and that is why the old note called it cheap.
//
// THE MAIN-THREAD PATH REMAINS AS A FALLBACK: it is what runs if the Worker
// does not come up (Chromium without OffscreenCanvas, file not served). The request in
// flight is handed back to it by onerror, instead of blowing the deadline here. It follows the
// same ownership protocol.
//
// WHY NOT ASYNCIFY HERE, which would be shorter: the frame loop in main.c
// already unwinds via asyncify on every rAF, and putting it on the decode threads too
// would mean trusting unwinding inside a pthread Worker for an
// operation that happens hundreds of times per session. The futex does not depend on
// any of that.
//
// WHY A WORKER OF ITS OWN AND NOT THE DECODE PTHREAD: the pthread is
// blocked on the futex, and createImageBitmap's promise would only resolve when
// it returned to the event loop — never. The own worker does not run C; it only
// waits for requests.
//
// DIRECT CHANNEL, WITHOUT THE MAIN THREAD (23/09/2026). Until now every request went to the
// Worker PASSING through the main thread (MAIN_THREAD_ASYNC_EM_ASM), and the Worker was only
// born on the first request, also via the main thread. The Samsung 1.4.1 logs
// have long tasks of 1 to 31 s on that thread (manifests, home
// assembly): the request waited the whole task in the queue, blew the 8 s and the
// local 128 px icon took 57 s (log 1647). Now:
//   - browser_start(), called at startup (main.c), creates the decode Worker
//     and a SENTINEL (the same decoder.js, another role), linked
//     by a MessageChannel;
//   - the decode thread pushes the job onto a stack in shared memory
//     (queueHead, CAS; only the sentinel pops, and always the whole stack,
//     so there is no ABA) and wakes the sentinel with a futex;
//   - the sentinel sleeps in Atomics.wait, pops, and forwards to the Worker through the
//     port. It never returns to the event loop — it does not need to: a port's postMessage
//     does not depend on it.
// The main thread takes no part in any of this. The old path (via main
// thread) remains for when the channel is not up: before the Worker and
// the sentinel confirm (channelState 1|2), without MessageChannel, or after
// one of them dies (bit 4).
//
// AND THE printf CALLS IN THIS FILE ARE ASYNCHRONOUS (nvLog): in Emscripten a pthread's printf
// is a syscall PROXIED SYNCHRONOUSLY to the main thread. With it
// busy, even the "abandoned" warning held up the decode thread — measured
// in tests/decodefila-tizen.sh: 2000 ms on a request with a 300 ms deadline.
#include <emscripten.h>
#include <emscripten/threading.h>
#include <math.h>
#include <pthread.h>
#include <stdarg.h>

// Decode thread deadline, in wall-clock time since the send. The queue test
// compiles with a short deadline to force abandonment.
#ifndef NV_NAV_DEADLINE_MS
#define NV_NAV_DEADLINE_MS 8000
#endif
// Job layout (int32 each). Mirrored in tools/decoder.js and in the JS
// just below — changing it here means changing it there.
// J_ORIGIN: 0 main thread, 1 Worker via main thread, 2 Worker via the direct
// channel. J_QUEUE links the jobs on the sentinel's stack; J_MIME (1 webp, 2 png, 3 gif) and
// J_LARG are what the sentinel forwards to the Worker, which does not read strings from C.
enum { J_EST, J_W, J_H, J_PTR, J_OW, J_OH, J_ORIGIN, J_SEQ, J_CAP, J_DATA, J_N, J_NEXT,
       J_QUEUE, J_MIME, J_LARG, J_INTS };
enum { EST_IS_OPEN = 0, EST_READY = 1, EST_ABANDONED = 4, EST_DROPPED = 5 };

static int alreadyCounted;
static int seqGlobal;   // __atomic_*: the project's C89 does not use stdatomic
// Abandoned jobs the Worker has not released yet. Linked list through J_NEXT.
static pthread_mutex_t trashMtx = PTHREAD_MUTEX_INITIALIZER;
static int32_t *trash;
static int nTrash;

// DIRECT CHANNEL. queueHead: top of the job stack for the sentinel (0 =
// empty). channelState: bit 1 the Worker received the port, bit 2 the sentinel is
// in its loop, bit 4 one of the two died. The channel is only valid with exactly 1|2.
static int32_t queueHead;
static int32_t channelState;
static int startRequest;
enum { CHANNEL_DEC = 1, CHANNEL_SENT = 2, CHANNEL_DEAD = 4 };

// printf WITHOUT WAITING FOR THE MAIN THREAD. See the direct channel note: a
// pthread's printf is synchronous with the main thread. The line goes out as an asynchronous
// request and the main thread prints it when it can, in the order it arrived.
static void nvLog(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void nvLog(const char *fmt, ...) {
  char *b = (char *)malloc(256);
  va_list ap;
  if (!b) return;
  va_start(ap, fmt);
  vsnprintf(b, 256, fmt, ap);
  va_end(ap);
  if (emscripten_is_main_browser_thread()) { printf("%s\n", b); free(b); return; }
  MAIN_THREAD_ASYNC_EM_ASM({ out(UTF8ToString($0)); _free($0); }, b);
}

static void releaseJob(int32_t *job) {
  free((void *)(intptr_t)job[J_DATA]);
  free((void *)(intptr_t)job[J_PTR]);
  free(job);
}

// Frees the abandoned jobs the Worker has already released (state 5). Cheap: the list only
// has what passed the deadline, and the new Worker finishes each one in milliseconds.
static int sweep(void) {
  int32_t *j, *ant = NULL, *next;
  int live;
  pthread_mutex_lock(&trashMtx);
  for (j = trash; j; j = next) {
    next = (int32_t *)(intptr_t)j[J_NEXT];
    if (__atomic_load_n(&j[J_EST], __ATOMIC_ACQUIRE) == EST_DROPPED) {
      if (ant) ant[J_NEXT] = (int32_t)(intptr_t)next; else trash = next;
      releaseJob(j);
      nTrash--;
    } else ant = j;
  }
  live = nTrash;
  pthread_mutex_unlock(&trashMtx);
  return live;
}

int browser_abandoned_live(void) { return sweep(); }

static unsigned le32be(const unsigned char *p) { return ((unsigned)p[0] << 24) | ((unsigned)p[1] << 16) | ((unsigned)p[2] << 8) | p[3]; }
static unsigned le24le(const unsigned char *p) { return p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16); }

// Image size from the HEADER, without decoding. PNG, WebP and GIF go through
// this bridge (JPEG is software, fast_jpeg.c). 0 when it does not recognize it. For
// GIF the LOGICAL SCREEN counts, which is the size of the first frame that
// createImageBitmap returns.
static int dimensions(const unsigned char *d, size_t n, int *w, int *h) {
  *w = *h = 0;
  if (n >= 24 && d[0] == 0x89 && !memcmp(d + 1, "PNG", 3) && !memcmp(d + 12, "IHDR", 4)) {
    *w = (int)le32be(d + 16); *h = (int)le32be(d + 20);
  } else if (n >= 30 && !memcmp(d, "RIFF", 4) && !memcmp(d + 8, "WEBP", 4)) {
    if (!memcmp(d + 12, "VP8X", 4)) {
      *w = (int)le24le(d + 24) + 1; *h = (int)le24le(d + 27) + 1;
    } else if (!memcmp(d + 12, "VP8L", 4) && d[20] == 0x2f) {
      unsigned b = d[21] | ((unsigned)d[22] << 8) | ((unsigned)d[23] << 16) | ((unsigned)d[24] << 24);
      *w = (int)(b & 0x3fff) + 1; *h = (int)((b >> 14) & 0x3fff) + 1;
    } else if (!memcmp(d + 12, "VP8 ", 4) && d[23] == 0x9d && d[24] == 0x01 && d[25] == 0x2a) {
      *w = (d[26] | (d[27] << 8)) & 0x3fff; *h = (d[28] | (d[29] << 8)) & 0x3fff;
    }
  } else if (n >= 13 && !memcmp(d, "GIF8", 4)) {
    *w = d[6] | (d[7] << 8); *h = d[8] | (d[9] << 8);
  }
  return *w > 0 && *h > 0 && *w <= 32768 && *h <= 32768;
}

// ON THE MAIN THREAD, once, at startup. Creates the decode Worker and the
// sentinel and links the two through a MessageChannel. Idempotent. Called from a
// pthread, it asks the main thread for itself and returns at once (the current
// request goes through the old path).
void browser_start(void) {
  if (!emscripten_is_main_browser_thread()) {
    if (!__atomic_exchange_n(&startRequest, 1, __ATOMIC_ACQ_REL))
      emscripten_async_run_in_main_runtime_thread(EM_FUNC_SIG_V, browser_start);
    return;
  }
  __atomic_store_n(&startRequest, 1, __ATOMIC_RELEASE);
  EM_ASM({
    // `Module.nvDec` holds the worker and the in-flight requests that went THROUGH THE MAIN
    // THREAD, by request number; the Worker reports `feito` and the request leaves
    // the list. If the worker dies, what is still in the list goes back to the
    // old path. Direct-channel requests are not in the list (see onerror).
    // No comma at key level (see the EM_ASM note further below).
    if (Module.nvDec !== undefined) return;
    var pChannel = $1 >> 2;
    var D = {};
    D.w = null;
    D.s = null;
    D.dead = false;
    D.flight = {};
    Module.nvDec = D;
    var killChannel = function (who, e) {
      Atomics.or(HEAP32, pChannel, 4);
      console.log('[webp] ' + who + ' caiu (' + (e && e.message ? e.message : '?') + '); canal direto desligado');
    };
    if (typeof OffscreenCanvas === 'undefined' || typeof Worker === 'undefined') {
      D.dead = true;
      Atomics.or(HEAP32, pChannel, 4);
      return;
    }
    try {
      D.w = new Worker('decodificador.js');
      D.w.onmessage = function (ev) {
        if (ev.data && ev.data.made_it !== undefined) delete D.flight[ev.data.made_it];
      };
      // Dead Worker: the direct channel is dropped (new requests go back to the main
      // thread), and the requests that had gone through the main thread go back to
      // decoding on the main thread itself. The ones that were on the direct channel
      // blow the deadline in C and stay waiting forever — at most one
      // per decode thread, and only if the Worker dies with them in flight.
      D.w.onerror = function (e) {
        D.dead = true;
        killChannel('decodificador.js', e);
        try { if (D.s) D.s.terminate(); } catch (x) {}
        console.log('[webp] decode volta ao fio principal');
        var k;
        for (k in D.flight) { if (D.flight.hasOwnProperty(k)) { var f = D.flight[k]; delete D.flight[k]; f(); } }
      };
      if (typeof MessageChannel === 'undefined') {
        Atomics.or(HEAP32, pChannel, 4);
        D.w.postMessage({ memory: wasmMemory.buffer });
      } else {
        var mc = new MessageChannel();
        D.w.postMessage({ memory: wasmMemory.buffer, port: mc.port2, channel: $1 }, [mc.port2]);
        D.s = new Worker('decodificador.js');
        D.s.onerror = function (e) { killChannel('sentinela', e); };
        D.s.postMessage({ sentinel: 1, memory: wasmMemory.buffer, port: mc.port1, cab: $0, channel: $1 }, [mc.port1]);
      }
    } catch (e) { D.dead = true; killChannel('criacao', e); }
  }, (int)(intptr_t)&queueHead, (int)(intptr_t)&channelState);
}

// Mime code for the sentinel (0 = old path only).
static int mimeCode(const char *mime) {
  if (!mime) return 0;
  if (!strcmp(mime, "image/webp")) return 1;
  if (!strcmp(mime, "image/png")) return 2;
  if (!strcmp(mime, "image/gif")) return 3;
  return 0;
}

uint8_t *browser_decode(const unsigned char *data, size_t n, const char *mime,
                               int largMax, int *lw, int *lh, int *ow, int *oh) {
  int32_t *job;
  int code;
  int fw, fh, sw, sh, w, h, noWorker, seq;
  size_t cap;
  double limit;
  unsigned char *copy;
  uint8_t *px;
  if (ow) *ow = 0;
  if (oh) *oh = 0;

  // Called from the main thread it does not work: it cannot block in Atomics.wait, and
  // if it could, it would itself be the one that stopped running the `then`. Today the only
  // caller is tex_cache's decode thread; this guard exists so that
  // tomorrow this becomes NULL instead of freezing the app.
  if (emscripten_is_main_browser_thread()) return NULL;
  sweep();
  if (!dimensions(data, n, &fw, &fh)) return NULL;
  // THE SAME COMPUTATION as the Worker's (Math.round = floor(x + 0.5)); the extra row in the
  // cap covers a different rounding without opening room for overflow: the
  // Worker only writes if w*h*4 <= J_CAP.
  sw = fw; sh = fh;
  if (largMax > 0 && fw > largMax) {
    sw = largMax;
    sh = (int)floor((double)fh * largMax / fw + 0.5);
    if (sh < 1) sh = 1;
  }
  cap = (size_t)sw * (size_t)(sh + 1) * 4;
  if (cap > 64u * 1024 * 1024) return NULL;   // A full 4K is 33 MB; more than that is not artwork
  job = (int32_t *)calloc(J_INTS, sizeof(int32_t));
  copy = (unsigned char *)malloc(n);
  px = (uint8_t *)malloc(cap);
  if (!job || !copy || !px) { free(job); free(copy); free(px); return NULL; }
  // COPY of the bytes: `dados` belongs to the caller and dies when this function returns;
  // on an abandonment the Worker will still read them. The copy dies with the job.
  memcpy(copy, data, n);
  seq = __atomic_add_fetch(&seqGlobal, 1, __ATOMIC_RELAXED) & 0x7fffffff;
  if (!seq) seq = __atomic_add_fetch(&seqGlobal, 1, __ATOMIC_RELAXED) & 0x7fffffff;
  job[J_SEQ] = seq;
  job[J_CAP] = (int32_t)cap;
  job[J_DATA] = (int32_t)(intptr_t)copy;
  job[J_N] = (int32_t)n;
  job[J_PTR] = (int32_t)(intptr_t)px;
  code = mimeCode(mime);
  job[J_MIME] = code;
  job[J_LARG] = largMax;
  if (!__atomic_load_n(&startRequest, __ATOMIC_ACQUIRE)) browser_start();

  if (code && __atomic_load_n(&channelState, __ATOMIC_ACQUIRE) == (CHANNEL_DEC | CHANNEL_SENT)) {
    // DIRECT CHANNEL: pushes and wakes the sentinel. No main thread.
    int32_t top = __atomic_load_n(&queueHead, __ATOMIC_ACQUIRE);
    job[J_ORIGIN] = 2;
    do { job[J_QUEUE] = top; }
    while (!__atomic_compare_exchange_n(&queueHead, &top, (int32_t)(intptr_t)job, 1,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE));
    emscripten_futex_wake(&queueHead, 1);
  } else MAIN_THREAD_ASYNC_EM_ASM({
    // ONE DECLARATION PER LINE, no `var a = 1, b = 2`: the EM_ASM block
    // goes through the C preprocessor, and there a brace does not protect a comma — only
    // a parenthesis does. A stray comma here splits the block into two
    // macro arguments and the build dies on "undeclared identifier '$1'".
    var pJob = $0 >> 2;
    var seq = $1;
    var mime = UTF8ToString($2);
    var largMax = $3;
    // Only touches the job if it is still THIS request and it is still open or
    // abandoned; a late re-forward (onerror) of an already freed job
    // lands here and writes nothing.
    var live = function () {
      var e = Atomics.load(HEAP32, pJob);
      return HEAP32[pJob + 7] === seq && (e === 0 || e === 4);
    };
    var end_pos = function (w, h, ow, oh) {
      HEAP32[pJob + 1] = w;
      HEAP32[pJob + 2] = h;
      HEAP32[pJob + 4] = ow;
      HEAP32[pJob + 5] = oh;
      // 0 -> 1 delivers to C; if C has already given up (4), 4 -> 5 releases the job.
      if (Atomics.compareExchange(HEAP32, pJob, 0, 1) === 4) Atomics.compareExchange(HEAP32, pJob, 4, 5);
      Atomics.notify(HEAP32, pJob);
    };
    // OLD PATH, on the main thread. It stays as a fallback: it is what runs
    // when the Worker does not come up (no OffscreenCanvas, missing file, CSP).
    var noThreadMain = function () {
      if (!live()) return;
      HEAP32[pJob + 6] = 0;
      // `slice` (and not `subarray`) on purpose: copies into a plain
      // ArrayBuffer. Blob does not accept a view over a SharedArrayBuffer.
      var bytes = HEAPU8.slice(HEAP32[pJob + 9], HEAP32[pJob + 9] + HEAP32[pJob + 10]);
      try {
        createImageBitmap(new Blob([bytes], { type: mime })).then(function (bmp) {
          var ow = bmp.width;
          var oh = bmp.height;
          var w = ow;
          var h = oh;
          if (!live()) { if (bmp.close) bmp.close(); return; }
          if (Atomics.load(HEAP32, pJob) === 4) { if (bmp.close) bmp.close(); end_pos(0, 0, 0, 0); return; }
          // DOWNSCALES ON THE CANVAS, not on the heap: the whole bitmap lives in the
          // browser's memory; only the requested size crosses into the WASM.
          if (largMax > 0 && ow > largMax) {
            w = largMax;
            h = Math.max(1, Math.round(oh * largMax / ow));
          }
          if (w > 0 && h > 0 && w * h * 4 <= HEAP32[pJob + 8]) {
            var cv = document.createElement('canvas');
            cv.width = w; cv.height = h;
            var cx = cv.getContext('2d');
            cx.imageSmoothingEnabled = true;
            if ('imageSmoothingQuality' in cx) cx.imageSmoothingQuality = 'high';
            cx.drawImage(bmp, 0, 0, w, h);
            HEAPU8.set(cx.getImageData(0, 0, w, h).data, HEAP32[pJob + 3]);
          } else { w = 0; h = 0; }
          if (bmp.close) bmp.close();
          end_pos(w, h, ow, oh);
        }).catch(function () { if (live()) end_pos(0, 0, 0, 0); });
      } catch (e) { end_pos(0, 0, 0, 0); }
    };
    // PATH VIA MAIN THREAD TO THE WORKER (#72): only forwards. The Worker is
    // created in browser_start; if it does not exist yet (iniciar requested just now
    // by this same thread), this request decodes right here.
    var D = Module.nvDec;
    if (D === undefined) { noThreadMain(); return; }
    if (D.dead || !D.w) { noThreadMain(); }
    else {
      D.flight[seq] = noThreadMain;
      HEAP32[pJob + 6] = 1;
      D.w.postMessage({ job: $0, seq: seq, mime: mime, largMax: largMax });
    }
  }, (int)(intptr_t)job, seq, (int)(intptr_t)mime, (int)largMax);

  // Deadline in WALL-CLOCK TIME since the send. The old version only summed the
  // slices that expired by timeout, and a futex woken early did not count:
  // the log showed a 17 s request with an 8 s "deadline".
  limit = emscripten_get_now() + NV_NAV_DEADLINE_MS;
  for (;;) {
    double left2;
    if (__atomic_load_n(&job[J_EST], __ATOMIC_ACQUIRE) == EST_READY) break;
    left2 = limit - emscripten_get_now();
    if (left2 <= 0) {
      int32_t expected = EST_IS_OPEN;
      if (__atomic_compare_exchange_n(&job[J_EST], &expected, EST_ABANDONED, 0,
                                      __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        // GIVES UP WITHOUT FREEING: job, copy and pixels stay with the Worker until
        // it releases them (state 5); sweep() returns everything afterward.
        int origin = job[J_ORIGIN], awaiting;
        pthread_mutex_lock(&trashMtx);
        job[J_NEXT] = (int32_t)(intptr_t)trash;
        trash = job;
        awaiting = ++nTrash;
        pthread_mutex_unlock(&trashMtx);
        // From here on the job is no longer this thread's: sweep() from another thread
        // may free it as soon as the Worker releases it. No job[] below.
        nvLog("[webp] browser didn't answer in %d ms; request %d abandoned (%d waiting, %s)",
              NV_NAV_DEADLINE_MS, seq, awaiting, origin == 2 ? "direct channel" : "via the main thread");
        return NULL;
      }
      continue;   // lost the race to the 0 -> 1: the result arrived just now
    }
    emscripten_futex_wait(&job[J_EST], EST_IS_OPEN, left2 < 250.0 ? left2 : 250.0);
  }

  w  = job[J_W];
  h  = job[J_H];
  if (ow) *ow = job[J_OW];
  if (oh) *oh = job[J_OH];
  noWorker = job[J_ORIGIN];
  free(copy);
  free(job);
  if (w < 1 || h < 1 || (size_t)w * (size_t)h * 4 > cap) { free(px); return NULL; }
  if (!alreadyCounted) {
    alreadyCounted = 1;
    nvLog("[webp] browser decoded the first one: %dx%d (%s), %s", w, h, mime,
          noWorker == 2 ? "on the worker, direct channel" : noWorker ? "no worker" : "on the main thread");
  }
  *lw = w; *lh = h;
  return px;
}

static uint8_t *decode(const unsigned char *data, size_t n, int largMax,
                            int *lw, int *lh, int *ow, int *oh) {
  return browser_decode(data, n, "image/webp", largMax, lw, lh, ow, oh);
}

static void release(uint8_t *px) { free(px); }   // the JS _malloc is this malloc

#elif defined(__ANDROID__)
// Android already ships a WebP decoder in BitmapFactory. Decode on the image
// worker that called us, then hand RGBA pixels back to the shared SDL path.
#include <SDL2/SDL_system.h>
#include <jni.h>
static uint32_t le32android(const jbyte *p) {
  return (uint32_t)(uint8_t)p[0] | ((uint32_t)(uint8_t)p[1] << 8) |
         ((uint32_t)(uint8_t)p[2] << 16) | ((uint32_t)(uint8_t)p[3] << 24);
}
static uint8_t *decode(const unsigned char *data, size_t n, int largMax,
                            int *lw, int *lh, int *ow, int *oh) {
  JNIEnv *env = SDL_AndroidGetJNIEnv();
  jobject app = env ? SDL_AndroidGetActivity() : NULL;
  jclass cls = app ? (*env)->GetObjectClass(env, app) : NULL;
  jmethodID method = cls ? (*env)->GetStaticMethodID(env, cls, "decodeWebp",
      "([BI)[B") : NULL;
  jbyteArray input = NULL, output = NULL;
  jbyte *bytes = NULL;
  uint8_t *rgba = NULL;
  jsize len;
  uint32_t w, h, originalW, originalH;
  if (!method || !data || n > 32u * 1024u * 1024u) goto end_pos;
  input = (*env)->NewByteArray(env, (jsize)n);
  if (!input) goto end_pos;
  (*env)->SetByteArrayRegion(env, input, 0, (jsize)n, (const jbyte *)data);
  if ((*env)->ExceptionCheck(env)) goto end_pos;
  output = (jbyteArray)(*env)->CallStaticObjectMethod(env, cls, method, input, largMax);
  if ((*env)->ExceptionCheck(env) || !output) goto end_pos;
  len = (*env)->GetArrayLength(env, output);
  if (len < 16) goto end_pos;
  bytes = (*env)->GetByteArrayElements(env, output, NULL);
  if (!bytes) goto end_pos;
  w = le32android(bytes); h = le32android(bytes + 4);
  originalW = le32android(bytes + 8); originalH = le32android(bytes + 12);
  if (!w || !h || w > 8192 || h > 8192 ||
      (size_t)w * h * 4 != (size_t)len - 16) goto end_pos;
  rgba = malloc((size_t)len - 16);
  if (!rgba) goto end_pos;
  memcpy(rgba, bytes + 16, (size_t)len - 16);
  *lw = (int)w; *lh = (int)h;
  if (ow) *ow = (int)originalW;
  if (oh) *oh = (int)originalH;
end_pos:
  if (bytes) (*env)->ReleaseByteArrayElements(env, output, bytes, JNI_ABORT);
  if (output) (*env)->DeleteLocalRef(env, output);
  if (input) (*env)->DeleteLocalRef(env, input);
  if (cls) (*env)->DeleteLocalRef(env, cls);
  if (app) (*env)->DeleteLocalRef(env, app);
  if (env && (*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
  return rgba;
}
static void release(uint8_t *px) { free(px); }

#else
// -------------------------------------------------------- webOS e Mac ------
#include <dlfcn.h>

typedef int      (*FnInfo)(const uint8_t *, size_t, int *, int *);
typedef uint8_t *(*FnRgba)(const uint8_t *, size_t, int *, int *);
typedef void     (*FnFree)(void *);

// libwebp's ADVANCED API (decode.h), only what scaling needs. The structs
// are copied from the header because the LG target does not have the headers in the toolchain —
// and the lib comes in via dlopen precisely for that reason. The layout has been stable since ABI
// 0x0200 (the `pad[]` fields exist for that), and WebPInitDecoderConfigInternal only
// refuses when the HIGHER byte of the version differs: 0x0209 matches the TV's libwebp 0.5
// and the Mac's 1.x. If it refuses, the old path (full size +
// tex_reduce) remains in force — nothing breaks, it just costs more.
//
// WHY SCALE INSIDE THE DECODER (19/09/2026): the Xperience backgrounds
// started coming in 3840x2160 (~180 KB each, 17 styles per brand). With
// WebPDecodeRGBA one of them is 33 MB of full-size RGBA BEFORE the reduction
// to the hero's 1920 — on the 2 GB C9 that is a peak per focused folder, and on the
// Samsung it is an eighth of the fixed heap. With use_scaling libwebp downscales line by
// line and the block that is born already has the requested size: 8 MB for 1920.
typedef struct { int width, height, has_alpha, has_animation, format; uint32_t pad[5]; } WpFeatures;
typedef struct {
  int colorspace;                // 1 = MODE_RGBA
  int width, height;
  int is_external_memory;
  union {
    struct { uint8_t *rgba; int stride; size_t size; } RGBA;
    struct { uint8_t *y, *u, *v, *a; int y_stride, u_stride, v_stride, a_stride;
             size_t y_size, u_size, v_size, a_size; } YUVA;
  } u;
  uint32_t pad[4];
  uint8_t *private_memory;
} WpBuffer;
typedef struct {
  int bypass_filtering, no_fancy_upsampling, use_cropping;
  int crop_left, crop_top, crop_width, crop_height;
  int use_scaling, scaled_width, scaled_height;
  int use_threads, dithering_strength, flip, alpha_dithering_strength;
  uint32_t pad[5];
} WpOptions;
typedef struct { WpFeatures input; WpBuffer output; WpOptions options; } WpConfig;
#define WP_ABI 0x0209
#define WP_MODE_RGBA 1
typedef int  (*FnCfgInit)(WpConfig *, int);
typedef int  (*FnDecode)(const uint8_t *, size_t, WpConfig *);
typedef void (*FnFreeBuf)(WpBuffer *);

static FnInfo pInfo; static FnRgba pRgba; static FnFree pFree;
static FnCfgInit pCfgInit; static FnDecode pDecode; static FnFreeBuf pFreeBuf;
static int tried, scaleNotified;

static void open_(void) {
  static const char *names[] = { "libwebp.so.7", "libwebp.so", "libwebp.7.dylib", "/opt/homebrew/lib/libwebp.7.dylib", NULL };
  void *h = NULL; int i;
  tried = 1;
  for (i = 0; names[i] && !h; i++) h = dlopen(names[i], RTLD_NOW);
  if (!h) { printf("[webp] libwebp missing; .webp won't decode\n"); return; }
  pInfo = (FnInfo)dlsym(h, "WebPGetInfo");
  pRgba = (FnRgba)dlsym(h, "WebPDecodeRGBA");
  pFree = (FnFree)dlsym(h, "WebPFree");   // ausente em libwebp antiga: free() serve
  if (!pInfo || !pRgba) { printf("[webp] libwebp without WebPDecodeRGBA\n"); pInfo = NULL; pRgba = NULL; }
  pCfgInit = (FnCfgInit)dlsym(h, "WebPInitDecoderConfigInternal");
  pDecode  = (FnDecode)dlsym(h, "WebPDecode");
  pFreeBuf = (FnFreeBuf)dlsym(h, "WebPFreeDecBuffer");
  if (!pCfgInit || !pDecode || !pFreeBuf) {
    printf("[webp] libwebp without the advanced API: big WebP decodes at full size\n");
    pCfgInit = NULL;
  }
}

// Decodes already downscaled to a width of `lw`. NULL when the advanced API does not
// exist or refused (version, memory): the caller falls back to full size.
static uint8_t *decodeScaled(const unsigned char *data, size_t n, int w, int h, int lw, int *lh) {
  WpConfig cfg;
  uint8_t *px;
  size_t line = (size_t)lw * 4, y;
  int high = (int)(((long)h * lw + w / 2) / w);
  if (high < 1) high = 1;
  if (!pCfgInit) return NULL;
  memset(&cfg, 0, sizeof cfg);
  if (!pCfgInit(&cfg, WP_ABI)) {
    if (!scaleNotified) { scaleNotified = 1; printf("[webp] libwebp refused ABI %#x: no scaling in the decoder\n", WP_ABI); }
    pCfgInit = NULL;
    return NULL;
  }
  cfg.options.use_scaling   = 1;
  cfg.options.scaled_width  = lw;
  cfg.options.scaled_height = high;
  cfg.output.colorspace     = WP_MODE_RGBA;
  if (pDecode(data, n, &cfg) != 0 || !cfg.output.u.RGBA.rgba) { pFreeBuf(&cfg.output); return NULL; }
  // Copies into a block of its own, contiguous, that `soltar` frees with free():
  // libwebp's has its own stride and only WebPFreeDecBuffer knows how to release it.
  px = malloc(line * (size_t)cfg.output.height);
  if (px)
    for (y = 0; y < (size_t)cfg.output.height; y++)
      memcpy(px + y * line, cfg.output.u.RGBA.rgba + y * (size_t)cfg.output.u.RGBA.stride, line);
  *lh = cfg.output.height;
  pFreeBuf(&cfg.output);
  return px;
}

// ANIMATED WEBP: ONLY THE FIRST FRAME. A profile avatar can come animated
// (VP8X with ANIM/ANMF), and plain libwebp — the only one LG has, without
// libwebpdemux — answers WebPGetInfo with the canvas size and then
// REFUSES WebPDecodeRGBA (VP8_STATUS_UNSUPPORTED_FEATURE). In the field log
// (LG 1.4.1-1.4.3) it was the "[tex] decode falhou ... magica=52494646" of a small
// avatar: right RIFF, right size, and an empty card in place of the photo.
//
// Frame 1 is cut out of the ANMF and wrapped in a still WebP (VP8/VP8L
// directly, or VP8X+ALPH+VP8 when the frame has separate alpha), which libwebp
// reads. Since the frame may be smaller than the canvas (img2webp trims the transparent
// border already on the first one), it is pasted at its position onto a
// transparent canvas of the declared size. Tizen's browser already does this by itself
// (createImageBitmap takes the first frame).
static unsigned le24(const unsigned char *p) { return p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16); }
static unsigned le32(const unsigned char *p) { return le24(p) | ((unsigned)p[3] << 24); }
static void pe32(unsigned char *p, unsigned v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static void pe24(unsigned char *p, unsigned v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; }

static uint8_t *firstFrame(const unsigned char *d, size_t n, int *lw, int *lh, int *ow, int *oh) {
  size_t pos = 30, end_pos;
  unsigned cw, ch;
  if (n < 30 || memcmp(d + 12, "VP8X", 4) || !(d[20] & 0x02)) return NULL;
  cw = le24(d + 24) + 1; ch = le24(d + 27) + 1;
  if ((size_t)cw * ch > 4096u * 4096u) return NULL;
  end_pos = 8 + (size_t)le32(d + 4);
  if (end_pos > n) end_pos = n;   // RIFF that declares more than it has: read what came
  while (pos + 8 <= end_pos) {
    size_t size = le32(d + pos + 4), given = pos + 8;
    if (size > end_pos - given) return NULL;
    if (!memcmp(d + pos, "ANMF", 4) && size >= 16 + 8) {
      const unsigned char *q = d + given;
      unsigned fx = le24(q) * 2, fy = le24(q + 3) * 2;
      unsigned fw = le24(q + 6) + 1, fh = le24(q + 9) + 1;
      const unsigned char *sub = q + 16;
      size_t nsub = size - 16, i = 0, a = 0, nAlph = 0, img = 0, nImg = 0;
      int ehVp8l = 0, w = 0, h = 0, y;
      unsigned char *stopped; size_t np;
      uint8_t *fr, *screen;
      // Frame subchunks: optional ALPH, then VP8 or VP8L. The stored sizes
      // (nAlph, nImg) are the field's, without the padding byte;
      // the wrapper restores the padding with zero.
      while (i + 8 <= nsub) {
        size_t t = le32(sub + i + 4);
        if (t > nsub - i - 8) return NULL;
        if (!memcmp(sub + i, "ALPH", 4)) { a = i; nAlph = t; }
        else if (!memcmp(sub + i, "VP8 ", 4) || !memcmp(sub + i, "VP8L", 4)) {
          img = i; nImg = t; ehVp8l = sub[i + 3] == 'L';
          break;
        }
        i += 8 + t + (t & 1);
      }
      if (!nImg) return NULL;
      if (ehVp8l) nAlph = 0;   // VP8L carries alpha in the stream itself
      { size_t pA = nAlph ? 8 + nAlph + (nAlph & 1) : 0, pI = 8 + nImg + (nImg & 1);
        np = 12 + (nAlph ? 18 + pA : 0) + pI;
        stopped = calloc(1, np);
        if (!stopped) return NULL;
        memcpy(stopped, "RIFF", 4); pe32(stopped + 4, (unsigned)(np - 8)); memcpy(stopped + 8, "WEBP", 4);
        if (nAlph) {
          memcpy(stopped + 12, "VP8X", 4); pe32(stopped + 16, 10);
          stopped[20] = 0x10;   // only the alpha bit
          pe24(stopped + 24, fw - 1); pe24(stopped + 27, fh - 1);
          memcpy(stopped + 30, sub + a, 8 + nAlph);
          memcpy(stopped + 30 + pA, sub + img, 8 + nImg);
        } else memcpy(stopped + 12, sub + img, 8 + nImg); }
      fr = pRgba(stopped, np, &w, &h);
      free(stopped);
      if (!fr) return NULL;
      if (w == (int)cw && h == (int)ch) screen = fr;
      else {
        screen = calloc((size_t)cw * ch, 4);
        if (screen)
          for (y = 0; y < h && fy + (unsigned)y < ch; y++) {
            int fits = fx >= cw ? 0 : ((unsigned)w > cw - fx ? (int)(cw - fx) : w);
            if (fits > 0) memcpy(screen + ((size_t)(fy + y) * cw + fx) * 4, fr + (size_t)y * w * 4, (size_t)fits * 4);
          }
        release(fr);
        if (!screen) return NULL;
      }
      *lw = (int)cw; *lh = (int)ch;
      if (ow) *ow = (int)cw;
      if (oh) *oh = (int)ch;
      return screen;
    }
    pos = given + size + (size & 1);
  }
  return NULL;
}

static uint8_t *decode(const unsigned char *data, size_t n, int largMax,
                            int *lw, int *lh, int *ow, int *oh) {
  int w = 0, h = 0; uint8_t *px;
  if (!tried) open_();
  if (pRgba && n >= 30 && !memcmp(data + 12, "VP8X", 4) && (data[20] & 0x02))
    return firstFrame(data, n, lw, lh, ow, oh);
  if (!pRgba || !pInfo(data, n, &w, &h) || w < 1 || h < 1) return NULL;
  if (ow) *ow = w;
  if (oh) *oh = h;
  if (largMax > 0 && w > largMax) {
    px = decodeScaled(data, n, w, h, largMax, lh);
    if (px) { *lw = largMax; return px; }
  }
  px = pRgba(data, n, &w, &h);
  if (!px) return NULL;
  *lw = w; *lh = h;
  return px;
}

// The advanced API block has already been copied into malloc; the WebPDecodeRGBA one
// belongs to the lib. Both pass through here: WebPFree and free() are the same allocator in
// libwebp, and that is why the copy above may use malloc.
static void release(uint8_t *px) { if (pFree) pFree(px); else free(px); }
#endif

SDL_Surface *webp_load_larg(const char *path_str, int largMax, int *ow, int *oh) {
  FILE *f; long n; unsigned char *data; SDL_Surface *s;
  if (ow) *ow = 0;
  if (oh) *oh = 0;
  if (!path_str) return NULL;
  f = fopen(path_str, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); n = ftell(f); rewind(f);
  if (n < 16 || n > 32L * 1024 * 1024) { fclose(f); return NULL; }
  data = malloc((size_t)n);
  if (!data || fread(data, 1, (size_t)n, f) != (size_t)n) { free(data); fclose(f); return NULL; }
  fclose(f);
  s = webp_load_larg_mem(data, (size_t)n, largMax, ow, oh);
  free(data);
  return s;
}

/* The bytes from the direct download to the decode on LG (see jpeg_fast_load_mem). */
SDL_Surface *webp_load_larg_mem(const unsigned char *data, size_t n, int largMax,
                                    int *ow, int *oh) {
  int w = 0, h = 0; uint8_t *px; SDL_Surface *s;
  if (ow) *ow = 0;
  if (oh) *oh = 0;
  if (!data || n < 16 || n > 32L * 1024 * 1024) return NULL;
  if (memcmp(data, "RIFF", 4) || memcmp(data + 8, "WEBP", 4)) return NULL;
  px = decode(data, n, largMax, &w, &h, ow, oh);
  if (!px) return NULL;
  // ABGR8888 in SDL = bytes R,G,B,A in memory on little-endian, which is what
  // both decoders deliver. Copies into a surface of its own: the SDL_..From one
  // would point to outside memory.
  s = nv_surface(0, w, h, 32, SDL_PIXELFORMAT_ABGR8888);
  if (s) {
    int y;
    for (y = 0; y < h; y++) memcpy((char *)s->pixels + y * s->pitch, px + (size_t)y * w * 4, (size_t)w * 4);
  }
  release(px);
  return s;
}

SDL_Surface *webp_load(const char *path_str) {
  return webp_load_larg(path_str, 0, NULL, NULL);
}
