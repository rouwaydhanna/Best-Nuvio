#include "tex_cache.h"
#include <dirent.h>
#include <sys/stat.h>
#include <utime.h>
#include <errno.h>
#include <math.h>
#ifndef __EMSCRIPTEN__
#include <pthread.h>
#include <sys/statvfs.h>
#include <sys/resource.h>
#include "disk_cache.h"
#ifdef __linux__
#include <sys/syscall.h>
#endif
static void pruneIfNeed(long entry, int force);
static void startRecorder(void);
#endif
#include "sdlcompat.h"
#ifdef NV_TEX_TEST_AFTER_POP
extern void NV_TEX_TEST_AFTER_POP(void);
#endif
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <pthread.h>
#include "data.h"
static void fileDiskRegister(const char *dst);
static int fileDiskHas(const char *dst);
#endif
#include "net.h"
#include "gfx.h"
#include <sys/stat.h>
#include <unistd.h>
#include <stdlib.h>
#include "layout.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include "webp.h"
#include "fast_jpeg.h"
#include "live_color.h"
#include "art_fallback.h"
#include "art_size.h"
#include "tv_profile.h"
#include <stdint.h>
#include "art_cache.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

#define MAX_ITEMS_ABS 512
#define MAX_QUEUE 128
#define NV_TEX_STALE_FRAMES 8
#define NV_TEX_STALE_MS 200
#define NV_TEX_UPLOAD_BUDGET_MS 4.0
// Short telemetry of a session: it only records waits that are already visible to
// whoever is navigating. The identifier is the FNV of the path; no URL goes into the trace.
#define NV_TEX_TRACE_MS 250
#define NV_TEX_TRACE_UPLOAD_MS 16
typedef struct {
  Uint32 netMs;       // somente net_download_bin, incluindo fallback(s)
  Uint32 resolveMs;   // art_fallback_url (/find) before a fallback
  Uint32 cacheMs;     // cache read/lock before downloading
  Uint32 persistMs;   // LG: only enqueue the write (background queue); Tizen: write/rename
  unsigned int netCalls;
} TexFetchTrace;
// Decode ceiling for CARD art; the note justifying the 640 is
// further below, next to the hero ceiling.
#define NV_TEX_LARG_MAX 640
// Hero ceiling; the note with the measurements (LG 1920, Tizen 1280) is further below.
#ifdef __EMSCRIPTEN__
#define NV_TEX_HERO_LARG_MAX 1280
#else
#define NV_TEX_HERO_LARG_MAX 1920
#endif

// FAILED is a real state, not the absence of one. Without it, a path that
// does not decode goes back to EMPTY, the draw code asks again on the next frame and the
// cycle never ends: the item takes an in-flight slot and a turn in the queue
// ahead of the good images, to fail again. With backoff, the second attempt
// only happens 2 s from now, the third at 10 s, and then it gives up for the session.
typedef enum { EMPTY=0, PENDING, DECODED, READY, FAILED } State;

typedef struct {
  char path_str[512];
  unsigned long hash;  // FNV-1a of the path, to skip the strcmp in the lookup
  State state;
  SDL_Surface *sup;   // filled in by the thread; consumed in bombear
  GLuint tex;
  int w, h;
  // Width ceiling REQUESTED for this item. The full-screen hero needs 1920;
  // a 212 poster does not. A single ceiling for all served both badly: at 960 the
  // hero was decoded at half resolution and stretched to 1920 on screen,
  // which is the blur the owner saw.
  int limit;
  // The ceiling with which the CURRENT TEXTURE was actually decoded, and the width of the
  // SOURCE that produced it.
  //
  // `limite` alone was no good for deciding promotion: it is written at REQUEST time
  // and the re-decode may not happen (the decode queue may be full
  // at the moment of the request, or the item may already be decoding with the old
  // ceiling). When that happened, `limite` stayed at 1920 with the texture still
  // at 544 and the condition `limite > itens[i].limite` was NEVER true again:
  // the hero inherited the poster's thumbnail for the rest of the session, stretched 3.5x.
  // With the ceiling ACTUALLY USED stored separately, the next request tries
  // again on its own, without anyone needing to notice.
  int ceilingUsed;
  int sourceW;
  // CEILING WITH WHICH THE SMALLER VARIANT WAS CHOSEN (art_size.h), 0 when the
  // download was from the item's URL. Written by the network thread, read by the decode:
  // with it the decode finds the variant's file on disk, writes `ceilingUsed`
  // with the variant's ceiling and `sourceW` unknown — a card's w780 is not
  // "the source ran out", and promotion to hero has to remain possible.
  int limitSize;
  unsigned long use;  // contador LRU
  // Mean luminance of the OPAQUE pixels, 0..255; -1 while unknown.
  // Measured once, on the decode thread. It serves the title logo: TMDB does not
  // mark light/dark anywhere (the web app's own ranking is only
  // language + vote_average), so the only way to know if a logo is black is to
  // LOOK at the pixels.
  int lum;
  // When to try again (ticks) and how many times it has already failed. See the Estado enum.
  Uint32 tryEm;
  int    failures;
  unsigned long lastFrame;
  Uint32 lastRequest;
  // Queue milestones to separate network/decode/upload wait from CPU time.
  // They are only consumed by telemetry; the cache's policy does not depend on them.
  Uint32 queueNetEm, queueDecEm, queueUploadEm;
  // Mean chroma: max(R,G,B) - min(R,G,B) of the same opaque pixels. Separates a
  // BLACK logo (achromatic, wrong TMDB variant) from a dark but colorful BRAND logo
  // (red, wine), which must pass through intact.
  int chroma;
  // DEVIATION of the opaque pixels' luminance, PLUS ONE (0 = not yet measured; the
  // slot's memset zeroes everything and zero cannot mean "single tone"). It separates the
  // single-color BRAND (white, black, red silhouette) from the TILE logo — a
  // light rounded square with the dark brand inside, with a transparent
  // border. Both have a transparent border; only this number tells them apart,
  // and tinting the second as a brand paints a FLAT SQUARE (the guide's "white logo"
  // on the C9, 25/09/2026). See tex_logo_tone_unique.
  int deviation1;
  // The art's BACKGROUND COLOR: the mean of the BORDER when it is opaque (a logo with
  // its own background), -2 when the border is transparent (cut-out logo), -1
  // while unknown. See tex_color_bg.
  int colorR, colorG, colorB;
  // JUMPS THE QUEUE. Art that TAKES UP THE SCREEN — the home hero, the detail's
  // background — is a single one, it is the one the person is looking at, and it used to enter the same
  // FIFO queue as the row's posters. MEASURED on @rawldon's device (#55): `pend=17`
  // with the cache at the ceiling, and `[hero] arte atrasada chegou em 12249 ms` against
  // a deadline of 400. Twelve seconds of empty background because seventeen thumbnails
  // were ahead of it.
  //
  // Goes back to 0 when the item finishes (READY or FAILED): that way "urgent"
  // means "requested as full screen and still owed", and not "was a hero
  // once" — otherwise, after a few screens, half the queue would be urgent and the
  // preference would go back to being FIFO among them.
  int urgent;
  // Package path or local absolute: does not go through the network thread. When the
  // decode queue is full, the request stays PENDING and the next frame tries
  // again; the draw thread never waits on condFree.
  int localDirect;
  int inQueueDec;
  // PASSING ART: a frame of an animated sequence, worth 67 ms and never
  // more. See tex_get_transient and the note in dump().
  int transient;
  // THE DOWNLOADED BYTES, in place of the cache file (20/09/2026, #72). On
  // Emscripten every file call made by a pthread is PROXIED to the main thread —
  // fopen/fwrite/rename/fread/remove for each art were synchronous trips through the thread that
  // draws, and the AU7000 log showed that thread stuck outside our code
  // (FPS=2 with worst=0) while 15 threads worked. The network thread leaves the bytes here;
  // the decode thread consumes and frees them. Nothing survives the decode: what serves
  // the re-decode is the browser's own HTTP cache, which already existed. Only the GIF
  // still goes to a file, because gif.c reads by path.
  //
  // ON THE LG TOO, since 22/09/2026: the network thread leaves the body here and the decode
  // consumes it from memory; the cache file is written afterwards, by the write
  // queue (queueGrav). Before, the decode only saw the file, so delivery
  // waited for fopen/fwrite/rename and the folder scans under discoMtx —
  // measured on the C9: net_ms=397 and persist_ms=4759 in the same fetch.
  unsigned char *raw;
  long nRaw;
  int variantCache;
  char urlCache[512];
  // THE FIRST 4 BYTES of what the network delivered (#141), and whether they are known yet.
  // The one asking is the collection poster: "is the cover a GIF?" (to animate the
  // cover when the account did not send focusGifUrl) and "did the focus GIF come
  // as a GIF?". On Tizen only GIFs go to a file — the rest lives in `bruto` and vanishes
  // at decode —, so without storing this here there is no file to check.
  unsigned char magic[4];
  int hasMagic;
  // tex_file already asked for this GIF AGAIN once because the file vanished from
  // disk (pruning). Once per item: it is the guard against a download loop.
  int demotedGif;
} Item;

#define NV_TEX_THREADS 2
// Network threads: 4 on the LG; 2 on Tizen, where each one's fetch goes through the main
// thread (see Item.bruto and the ADD_THREADS note in addons.c).
#ifdef __EMSCRIPTEN__
#define NV_TEX_THREADS_NET 2
#else
#define NV_TEX_THREADS_NET 4
#endif
static SDL_Thread *thrs[NV_TEX_THREADS];
static SDL_Thread *thrsNet[NV_TEX_THREADS_NET];
// ACTIVE NETWORK THREADS, adjustable at runtime (tex_set_threads_net). The
// NV_TEX_THREADS_NET are created at startup and the excess WAITS on the condition:
// creating and destroying a thread live would require joining a thread that may be in the middle
// of a 6 s download. Parked on the condition it costs zero CPU. The initial number
// comes from ptv_default (tv_profile.c): 2 on the 1 GB LG, the maximum on the others.
static int threadsNetActive = NV_TEX_THREADS_NET;
static int threadsNetCreated = 0;
static SDL_cond *cond;
// With threads parked on the condition, a Signal may wake precisely one of them, which
// goes back to sleep and the request stays in the queue with nobody. Broadcast only in that case.
static void wakeNet(void) {
  if (threadsNetActive < threadsNetCreated) SDL_CondBroadcast(cond);
  else SDL_CondSignal(cond);
}
static Item items[MAX_ITEMS_ABS];
// Downloaded bytes not yet consumed by the decode (LG and Tizen).
static void releaseRaw(Item *it) {
  free(it->raw); it->raw = NULL; it->nRaw = 0; it->urlCache[0] = 0;
}
static int nMax = 64;
static unsigned long clock_ = 1;

static SDL_mutex *mtx;
static SDL_Thread *thr;
static int running = 0;

// How much memory the READY textures take up. Without this count the cache only
// evicted when it RAN OUT OF SLOTS — and with 96 slots of 1920x1080 art that makes 800
// MB. With real art the app reached 104 MB and died with "double free or
// corruption" inside SDL: it was out of memory, not a pointer bug.
static long bytesUsed = 0;
static long budget = 0;
// Download cache folder. Declared here and no longer below because
// noCache() needs it.
static char dirCache[512];
// IT CAN ONLY DELETE WHAT IS IN OUR DOWNLOAD CACHE.
//
// This function exists because I deleted art from the PACKAGE. The two removals that
// I added in this round (the file that does not decode, and the MEMFS cache ceiling)
// ran on `caminho` without looking at where it came from — and icons and
// badges come from --preload-file, in /app/art/icones, which is not cache: it is
// the package. Deleted from there, the icon HAS NO WAY BACK, because there is no URL to
// download again. The symptom was exactly that: "the icons stopped loading".
//
// The failure branch that already existed in the file always had this guard, with the
// comment "Only deletes what is in OUR cache". I wrote two new removals
// next to it and did not repeat it.
static int noCache(const char *path_str) {
  return dirCache[0] && path_str &&
         !strncmp(path_str, dirCache, strlen(dirCache));
}
// Bytes written to the disk cache. On the Tizen target "disk" is MEMFS, that is RAM
// (the log shows idbfs=0/0.0ms), and nothing is ever deleted — each downloaded art stays in
// memory for the rest of the session. This did not show up anywhere: not in
// [mem], which measures the malloc heap, nor in the textures total, which measures the GPU.
// Without this number there is no way to tell whether the stall after heavy use is the disk
// cache growing or something else.
static long cacheDiskBytes = 0;
// The FPS report runs on the draw thread. The network path may be
// sweeping/pruning hundreds of files under discoMtx; the report receives the
// last published sample instead of stopping to wait for another thread's I/O.
static long cacheDiskSnapshot = 0;
/* On the LG the publisher is publishDiskNative (index bytes); this one remains for
 * Tizen and for tests/texdisco.c. */
__attribute__((unused)) static void publishCacheDisk(void) {
  __atomic_store_n(&cacheDiskSnapshot, cacheDiskBytes, __ATOMIC_RELEASE);
}
// DISK CACHE CEILING, on the Tizen target only.
//
// CORRECTION OF 17/09, and it matters because this comment led me into an error:
// the cache folder is NOT MEMFS. Measured on the QN85Q70AAGXZD through the inspector,
// `FS.lookupPath('/nuvio/cache').node.mount` answers **IDBFS** — IndexedDB,
// real storage, with its own quota, OUTSIDE the 256 MiB heap. The
// "280 MB of RAM" that justified this ceiling were from another folder, or from before
// /nuvio existed; the art never competed with the heap. The old text itself
// admitted that 48 MB "is NOT a measured number".
//
// The ceiling still exists because IndexedDB also has a quota, and blowing it
// makes the write FAIL — the symptom would be "card without art", which is worse than art
// that takes a while. But the number is still unmeasured, and that is why what was fixed
// here was the POLICY, which was wrong regardless of the number: see the note in
// pruneCacheDisk.
#ifdef __EMSCRIPTEN__
#define NV_CACHE_DISK_MAX (48L * 1024L * 1024L)
#else
#define NV_CACHE_DISK_MAX (512L * 1024L * 1024L)
#define NV_CACHE_DISK_FALLBACK (128UL * 1024UL * 1024UL)
// CEILING PROPORTIONAL TO SPACE, on the LG (22/09/2026). A fixed 512 MB was more than
// half of what the C9 had: 497 MB of art in 3309 files on a 4.2 GB partition
// 82% full, with 772 MB free. The effective ceiling is the smaller of the 512 MB
// and 15% of the space the cache COULD occupy (free + what it already occupies) —
// adding the cache itself avoids the ceiling shrinking as it grows and oscillating.
// On the C9 from that log: 15% of (772 + 497) = ~190 MB. Floor of 32 MB so that an almost-full
// TV still keeps the home; the 128 MB free reserve still applies
// on top of that and orders pruning before the system runs out of space.
#define NV_CACHE_DISK_FRACTION 15
#define NV_CACHE_DISK_FLOOR (32L * 1024L * 1024L)
#endif
static unsigned long frameCurrent = 1;

// The driver also allocates the mipmap pyramid. Counting only the base level
// let the cache exceed the real ceiling by about 33% on card art.
// CHARGE FOR THE PYRAMID ONLY WHEN IT EXISTS.
//
// The "w < 1024" rule was the right guess on the LG and WRONG on Tizen. There the Mali
// driver exposes OES_texture_npot and almost every art gets a pyramid; here WebGL 1
// REFUSES mipmaps on non-power-of-two textures (the TV's panel confirms:
// WebGL/npot = false), so practically no card has a pyramid — and yet
// all of them were charged for it.
//
// The effect is ~33% overcounting on each card texture: the cache judged itself
// at the 96 MB budget while being at ~72 MB real, and evicted far more than
// it needed. Measured on the TV: evictions=84, then 66, then 41 at intervals of
// 3 s, with textures=104 — that is, cycling almost the entire cache, and each cycle
// costs downloading, decoding and uploading again. It is this cycling that shows up as FPS
// dropping to 2 from time to time and coming back.
static long bytesTextureMip(int w, int h, int withPyramid) {
  long total = (long)w * h * 4;
  int mw = w, mh = h;
  if (!withPyramid) return total;
  while (mw > 1 || mh > 1) {
    mw = (mw + 1) / 2;
    mh = (mh + 1) / 2;
    total += (long)mw * mh * 4;
  }
  return total;
}

// The same decision the upload makes, so the count and the charge do not diverge.
static int hasPyramid(int w, int h) {
  if (w >= 1024) return 0;
#ifdef __EMSCRIPTEN__
  { int lp = (w > 0) && ((w & (w - 1)) == 0);
    int ap = (h > 0) && ((h & (h - 1)) == 0);
    if (!lp || !ap) return 0; }
#endif
  return 1;
}

static long bytesTexture(int w, int h) {
  return bytesTextureMip(w, h, hasPyramid(w, h));
}

// TWO QUEUES, and the separation is the fix.
//
// `fila` was the only one, and the download happened INSIDE the decode thread
// (ensureLocal, called from threadDecode). With two decode threads at low
// priority, each one was BLOCKED ON THE NETWORK for up to 8 s instead of
// decoding — with a cold cache the art came in a trickle even with the network
// to spare, which was exactly the report: "the internet is fast and the art
// takes forever".
//
// Now `fila` is the NETWORK queue (download to the disk cache) and `queueDec` the
// DECODE one. Network is I/O wait, not CPU work: you can have several
// threads without stealing frames from the draw code. Decoding still has two, at low
// priority, for the reason already measured.
static int queue[MAX_QUEUE];
static int queueIni = 0, queueEnd = 0;
static int queueDec[MAX_QUEUE];
static int decIni = 0, decEnd = 0;
static SDL_cond *condDec;

// Signaled by the decode threads when they FREE a spot in the queue.
static SDL_cond *condFree;

// Takes the next one from the circular queue, with the URGENT one jumping the order. Called with
// the mutex held.
//
// The sweep is linear over at most MAX_QUEUE (128) integers and happens once
// per item taken out, not per frame. Reordering the whole queue would cost the
// same and would lose the others' arrival order, which is what makes the row
// show up from left to right instead of shuffled.
static int removeQueue(int *f, int *ini, int end_pos) {
  int p = *ini, found = -1, idx;
  while (p != end_pos) {
    if (items[f[p]].urgent) { found = p; break; }
    p = (p + 1) % MAX_QUEUE;
  }
  if (found < 0) {
    idx = f[*ini]; *ini = (*ini + 1) % MAX_QUEUE; return idx;
  }
  idx = f[found];
  // Closes the gap by pulling whoever was BEFORE it forward: the others
  // keep their relative order and only the urgent one changes place.
  while (found != *ini) {
    int ant = (found - 1 + MAX_QUEUE) % MAX_QUEUE;
    f[found] = f[ant];
    found = ant;
  }
  *ini = (*ini + 1) % MAX_QUEUE;
  return idx;
}

// Enqueues for DECODING. Called with the mutex held, and WAITS when the
// queue is full.
//
// Discarding silently, which is what was here, left the item PENDING
// forever: nobody decoded it and nothing re-enqueued it. MEASURED with a cold cache:
// the textures climbed to 24 and STOPPED — four network threads fill the queue
// faster than two decode threads empty it, so discarding became the rule
// and not the exception. Waiting here is what makes the network move at the decode's pace instead
// of trampling it.
static void toDecode(int idx) {
  for (;;) {
    int next = (decEnd + 1) % MAX_QUEUE;
    if (next != decIni) {
      queueDec[decEnd] = idx; decEnd = next;
      items[idx].inQueueDec = 1;
      items[idx].queueDecEm = SDL_GetTicks();
      SDL_CondSignal(condDec);
      return;
    }
    if (!running) return;
    SDL_CondWait(condFree, mtx);
  }
}

// Called with mtx held by the draw thread. Local paths cannot
// wait for the decode queue: if it is full, they stay PENDING with no item in the
// queue and the next tex_obter_* call tries again.
static int enqueueDecodeNoWait(int idx) {
  int next = (decEnd + 1) % MAX_QUEUE;
  if (!running || next == decIni) return 0;
  queueDec[decEnd] = idx;
  decEnd = next;
  items[idx].inQueueDec = 1;
  items[idx].queueDecEm = SDL_GetTicks();
  SDL_CondSignal(condDec);
  return 1;
}

static int pathLocal(const char *path_str) {
  return strncmp(path_str, "http://", 7) && strncmp(path_str, "https://", 8);
}

// FNV-1a of the path. The lookup below runs for every visible card on every
// frame, against up to 96 slots; comparing an integer first reduces the strcmp to
// only the candidates with the same hash (in practice, the item itself).
static unsigned long hashPath(const char *s) {
  unsigned long h = 2166136261UL;
  for (; *s; s++) { h ^= (unsigned char)*s; h *= 16777619UL; }
  return h;
}

unsigned long tex_hash_public(const char *path_str) {
  return path_str && *path_str ? hashPath(path_str) : 0;
}

int    tex_n_search = 0;
double tex_ms_search = 0.0;
int    tex_dumps = 0;
int    tex_dumps_hot = 0;
static double texFreqMs = 0.0;

// HOT = requested in this frame or the previous one, that is, IT IS ON SCREEN. It is the
// only art whose eviction produces a visible symptom: it vanishes, the draw code asks
// again on the next frame, the decode redoes it, it comes back — and the eviction picks
// another one from the same screen. This cycle is the "flicker" — each round
// costs 2 frames of gray placeholder and ~30 ms of CPU, and never ends while the set on
// screen does not fit.
//
// Called with the mutex held. frameCurrent advances in tex_new_frame, which runs
// AFTER tex_pump and BEFORE app_draw: inside bombear the frame
// that was just drawn is still `frameCurrent`, inside the draw code it is
// `frameCurrent - 1`. Accepting both covers both phases.
static int hot(const Item *it) {
  return it->lastFrame && frameCurrent - it->lastFrame <= 1;
}

// UNDOES AN IN-FLIGHT REQUEST without losing what was already there.
//
// A PENDING item may have a valid `tex`: it is the PROMOTION (poster requested later
// as hero, or a card that opened and asked for a larger width), in which the slot goes back
// to the queue keeping the small texture. The network and decode threads, on
// giving up an obsolete request, wrote EMPTY and zeroed the path — and the
// old texture was left orphaned on the GPU, with its bytes still summed in
// `bytesUsed`. Not even glDeleteTextures would fix it: there is no GL context in the threads.
//
// If there is a texture, the item GOES BACK TO BEING READY with it — the promotion just
// did not happen, and the small version keeps serving. `limite` stays at the
// promoted value on purpose: with `w < limite` the next request falls into
// `fonteMenor` and does not redo the promotion on every frame.
//
// THE DOWNLOADED BYTES GO TOO (24/09/2026, cards with ANOTHER title's art
// on the C9: "Resident Evil" with the logo of "Searching", "Hokum" with that of
// "Missing"). The network thread leaves the body in Item.bruto and the decode consumes it;
// if the decode gives up before (old request: the panel scrolled), the slot stayed
// EMPTY with the logo still in `bruto`. The next path to occupy the slot was a
// poster that was already on disk — the disk hit returns without touching
// `bruto` —, and the decode, which prefers the bytes over the file, published the logo with
// the poster's name. The decode's path guard does not catch it: the item's path
// really is the poster's. tests/texbruto.c replays the sequence.
static void giveup(int idx) {
  releaseRaw(&items[idx]);
  items[idx].queueNetEm = 0;
  items[idx].queueDecEm = 0;
  items[idx].queueUploadEm = 0;
  if (items[idx].tex) {
    items[idx].state = READY;
    items[idx].urgent = 0;
    // THE PROMOTION WAS TRIED AND DID NOT WORK: do not retry on every frame.
    //
    // `ceilingUsed` normally only changes when a decode finishes — and that is what
    // makes the next frame's request insist when the queue was full. Here
    // it is the opposite case: the re-decode HAPPENED and cannot be published
    // (obsolete request, no slot, no memory). Insisting would be decoding in a
    // loop to throw away in a loop. The small version keeps serving, and the
    // next request with an EVEN LARGER ceiling tries again.
    items[idx].ceilingUsed = items[idx].limit;
    return;
  }
  items[idx].state = EMPTY;
  items[idx].path_str[0] = 0;
}

static void sample(void);
// STALE REQUEST: nobody drew this item for 8 frames AND 200 ms. It covers the
// poster that left the screen while the decode was running — publishing that
// would spend a slot and memory on art nobody is going to see.
//
// ALREADY-DECODED ART IS NOT SUBJECT TO THIS RULE, and this was measured on the
// C9: a 3840x2160 episode still takes 1,6 to 2,0 s to decode, and the hero wait
// is 400 ms (NV_HERO_WAIT_MS). So the draw code gave up BEFORE the decode
// finished, the result was discarded as a "stale request", and when the
// carousel came back the SAME art was decoded again — twice two seconds, for
// nothing. The log showed every heavy piece of art decoded twice.
//
// Whoever already paid for the decode publishes. Keeping a ready surface costs
// one cache slot, and the LRU knows how to evict; throwing it away costs the
// whole decode again.
static int requestStale(const Item *it) {
  Uint32 now;
  if (!it->lastRequest || !it->lastFrame) return 0;
  if (it->sup) return 0;   /* already decoded: don't throw away what was paid for */
  now = SDL_GetTicks();
  return frameCurrent > it->lastFrame + NV_TEX_STALE_FRAMES &&
         now - it->lastRequest >= NV_TEX_STALE_MS;
}

void tex_new_frame(void) {
  tex_n_search = 0;
  tex_ms_search = 0.0;
  (void)texFreqMs;
  if (!mtx) return;
  SDL_LockMutex(mtx);
  frameCurrent++;
  sample();
  // A decode that finished but is never drawn again must not hold memory or
  // block the art that came on screen. PENDING requests are cancelled by the
  // queue consumer, so that the slot index is not reused before the queue
  // removes it.
  for (int i = 0; i < nMax; i++) {
    if (items[i].state == DECODED && requestStale(&items[i])) {
      SDL_FreeSurface(items[i].sup);
      items[i].sup = NULL;
      // Promotion decoded and never drawn: the small texture stays, not
      // an EMPTY slot with an orphaned texture (see desistir).
      giveup(i);
    }
  }
  SDL_UnlockMutex(mtx);
}

// Wraps LOCK + lookup with a CPU clock. Only callers on the DRAW THREAD go
// through here; the decode thread uses the raw findIndex, otherwise the two
// threads would add up in the same counter and the number would stop
// describing the frame.
//
// THE LOCK COUNTS TOWARD THE TOTAL, not just the lookup. The decode threads run
// at LOW priority and take this same mutex: a decode thread preempted WHILE
// HOLDING the mutex makes the draw thread wait for it — classic priority
// inversion. Measuring only findIndex would hide exactly that cost, which is
// the only way decoding can steal the frame.
//
// RESULT, so nobody redoes the math: with 192 slots and ~70 lookups per frame
// on the home screen, lock + linear search added up to 0,04 to 0,12 ms PER
// FRAME — less than 1% of a 20ms frame. The linear search and the priority
// inversion were on the suspect list for the 22ms frame and both were RULED OUT
// BY MEASUREMENT; it is not worth replacing this with a hash table. The clock
// sits behind NV_PERF_THIN because it cost two reads per lookup.
#ifdef NV_PERF_THIN
#define SEARCH_MEASURE(idx, cam, h) do { \
  if (texFreqMs == 0.0) texFreqMs = 1000.0 / (double)SDL_GetPerformanceFrequency(); \
  Uint64 t0_ = SDL_GetPerformanceCounter(); \
  SDL_LockMutex(mtx); \
  (idx) = findIndex((cam), (h)); \
  tex_ms_search += (double)(SDL_GetPerformanceCounter() - t0_) * texFreqMs; \
  tex_n_search++; \
} while (0)
#else
#define SEARCH_MEASURE(idx, cam, h) do { \
  SDL_LockMutex(mtx); \
  (idx) = findIndex((cam), (h)); \
  tex_n_search++; \
} while (0)
#endif

static int findIndex(const char *path_str, unsigned long h) {
  for (int i = 0; i < nMax; i++)
    if (items[i].state != EMPTY && items[i].hash == h &&
        strcmp(items[i].path_str, path_str) == 0) return i;
  return -1;
}

// Picks an LRU victim among the READY ones. Never discards what is in flight,
// otherwise the thread would write over a reused slot.
// How many requests can be IN FLIGHT at the same time.
//
// Without a cap, a screen full of new art asks for ~90 images at once, the
// slots fill up with PENDING and slotFree starts discarding READY textures to
// make room for more pending ones — the screen GOES BLANK and does not come
// back, because whatever finishes is thrown away before it appears.
//
// It only shows up with a COLD disk cache (first run, or right after
// reinstalling the app, which wipes art/cache too). That is how it showed up
// here: I had just deleted the cache by hand and the owner saw the home screen
// with no posters at all.
//
// A third of the slots keeps the decode thread busy and still leaves two thirds
// for what is already on screen.
static int emFlight(void) {
  int n = 0;
  for (int i = 0; i < nMax; i++)
    if (items[i].state == PENDING || items[i].state == DECODED) n++;
  return n;
}

static int dump(int force);
static int slotFree(void) {
  if (emFlight() >= nMax / 3) return -1;   // asks again on the next frame
  for (int i = 0; i < nMax; i++) if (items[i].state == EMPTY) return i;
  // A slot that already gave up is worth more as a free slot than a READY one in
  // use: reuse it before evicting art that is on screen.
  for (int i = 0; i < nMax; i++)
    if (items[i].state == FAILED && items[i].failures >= 3) {
      releaseRaw(&items[i]);
      memset(&items[i], 0, sizeof(Item));
      items[i].lum = -1; items[i].colorR = -1;
      return i;
    }
  return dump(1);
}

// LRU VICTIM AMONG THE READY ONES, COLD FIRST. Returns the slot already
// cleaned, or -1.
//
// Raw LRU picked the smallest `uso`, and with the cache at the ceiling that
// INCLUDES art that is on screen: cards are drawn in order, so the first card
// of the first row is always the one with the smallest `uso` among the visible
// ones. MEASURED on the LG (log from 16/09): texturas=152 at 95.9 MB of 96 in
// almost every 3 s sample — the cache LIVES at the ceiling, and each piece of
// art that comes in evicts one that is there.
//
// `forcar` is only for slotFree: with no free slot at all, evicting a hot one
// is less bad than never loading the new card. prune() never forces — going
// over budget for one frame costs nothing; evicting the screen costs the
// flicker.
//
// COLD HEROES BEYOND THESE LEAVE BEFORE ANY POSTER.
//
// MEASURED on the LG (16/09): tex-despejos=46 in 3 s walking along ONE row,
// with the cache at the ceiling. Each card that gains focus asks for the
// background art at 1920 — 8,3 MB — and to make it fit, twelve 660 KB posters
// leave. Twelve focus cards and the whole cache has turned over: the row above
// is no longer there, and going back to it means watching it load again. The
// heroes, in turn, are only useful while focus is on them: the one three cards
// back will never be drawn again.
//
// Two and not one: the current hero and the previous one, which the crossfade
// still draws.
//
// "Hero" here means what was requested with the full-screen ceiling —
// tex_get_hero and the full-width tex_get_larg, which is where the cap
// saturates. It is not the `urgente` line (cap > 640): on the retina Mac a
// 410 card already goes past it, and the preview would evict posters the TV
// does not evict.
//
// THE SEQUENCE FRAME is in the same family, for the opposite reason: small, but
// there are NINETY per lap. The focused collection poster asks for a new frame
// every 67 ms (home.c), and each one is worth that single instant. MEASURED on
// the LG with focus parked on one: tex-despejos=45 every 3 s with the screen
// IDENTICAL — 15 textures per second coming in, and the plain LRU throwing out,
// for each one, the oldest poster of the rows above. A minute parked there and
// the whole cache is swapped for animation frames; going up a row means seeing
// it load from scratch. Whoever asks for a frame says it is transient
// (tex_get_transient) and it leaves before any poster.
//
// Three and not two, because of the PREFETCHED frame: home.c asks for the next
// one together with the current one, and it stays cold (requested once, drawn 4
// frames later) until its turn. With the previous crossfade hero and the frame
// that just left, that is three legitimately cold ones at the same time.
#define NV_TEX_TRANSIENTS_COLD 3
// A hero is whatever was requested at the full-screen ceiling IN EFFECT. With
// the profile ceiling at 1280 on the LG (Performance mode, 1 GB TV) a hero has
// a limit of 1280, and a raw comparison against 1920 would treat it as a
// poster: it would stop leaving before them.
static int ceilingOfHero(void);
static int ehHero(const Item *it) {
  int t = ceilingOfHero();
  return it->limit >= (t < NV_TEX_HERO_LARG_MAX ? t : NV_TEX_HERO_LARG_MAX);
}
static int ofPassage(const Item *it) { return it->transient || ehHero(it); }

static int dump(int force) {
  int best = -1; unsigned long smaller = ~0UL;
  int cold = 0;
  { int nPf = 0, lru = -1; unsigned long m = ~0UL;
    for (int i = 0; i < nMax; i++) {
      if (items[i].state != READY || hot(&items[i]) || !ofPassage(&items[i])) continue;
      nPf++;
      if (items[i].use < m) { m = items[i].use; lru = i; }
    }
    if (nPf > NV_TEX_TRANSIENTS_COLD) { best = lru; cold = 1; goto leaves; } }
  for (int i = 0; i < nMax; i++) {
    if (items[i].state != READY) continue;
    if (hot(&items[i])) { if (cold) continue; }
    else if (!cold) { cold = 1; best = -1; smaller = ~0UL; }
    if (items[i].use < smaller) { smaller = items[i].use; best = i; }
  }
leaves:
  if (best < 0) return -1;
  if (!cold && !force) return -1;
  tex_dumps++; tex_dumps_total++;
  if (!cold) { tex_dumps_hot++; tex_dumps_hot_total++; }
  if (items[best].tex) { gfx_tex_forget(items[best].tex); glDeleteTextures(1, &items[best].tex); }
  bytesUsed -= bytesTexture(items[best].w, items[best].h);
  if (bytesUsed < 0) bytesUsed = 0;
  releaseRaw(&items[best]);
  memset(&items[best], 0, sizeof(Item));
  items[best].lum = -1;   // 0 would be "black"; unknown is -1
  items[best].colorR = -1;
  return best;
}

// Evicts the least used until it fits the budget. Called with the mutex locked.
// Stops when only hot or in-flight art remains: see dump().
static void prune(void) {
  while (bytesUsed > budget)
    if (dump(0) < 0) break;
}

// Directory where downloaded images are kept. Once downloaded, an image is good
// forever: movie art does not change. Without this, every return to the home
// screen would redo dozens of downloads.
// Texture width ceiling.
//
// 960 and not 1280. The math: the art card is 410px and the detail's large card
// 684; only the hero and full-screen art go past that, and in those two the
// image already shows up blurred or covered in text. At 1280 the cache lived
// PRESSED AGAINST the 72 MB ceiling (measured: 71,4 MB with 29 textures),
// evicting and downgrading non-stop — which shows up as 30fps with jank on
// every frame after a few minutes of use. At 960 the same scene fits with room
// to spare.
// Decode ceiling for CARD art.
//
// It used to be 960 for everything, and the largest card art the screen draws
// is the episode thumbnail, at 640 (NV_DETP_EP_W). A poster 212 wide was
// decoded at 960x1440 and cost 5 MB of texture — twenty of them already exceed
// the whole 96 MB budget.
//
// That is what the owner saw: poking at the rows, and especially when OPENING A
// MOVIE (which asks for a 1920 backdrop plus thumbnails, related posters and
// cast photos all at once), the total blew past the budget and podar evicted
// everything that was on screen — it went gray and did not come back.
//
// 640 covers the largest card art with nothing to spare and divides the cost by
// 2,25: the same poster now costs 2,2 MB. The hero keeps its own 1920 ceiling,
// through promotion. (The #define is at the top of the file: dump() needs
// it earlier.)
// HERO CEILING: 1920 on webOS, 1280 on Tizen. Both numbers are measured, and
// they measure different things because the two TVs behave in opposite ways.
//
//   LG C9      despejos=0    average wait 287 ms   overruns 3 of 18
//   Samsung    despejos=31 to 56 per 3 s sample, average wait 399 ms,
//   AU7000     overruns 18 of 24 — three out of four hero swaps
//              show the placeholder instead of the art
//
// On Tizen the cache lives PRESSED AGAINST the ceiling (texturas=94, 94.4MB of
// 96) and turns over almost entirely every few seconds; each lap costs
// downloading, decoding and uploading again, and that is what shows up as FPS
// 22-28 with 35 janks. A 1920x1080x4 hero is 8,3 MB; at 1280 it is 3,7 MB —
// 55% less, and the decode drops with it, which is what the 400 ms wait
// measures.
//
// WHY NOT PREFETCH THE NEIGHBORS, which was the request in #21: prefetching
// ADDS two hero textures to a cache that already evicts. What would leave is
// the posters — and the same reporter says the posters are slow too. It would
// trade a slow background for everything slow.
//
// The LG stays at 1920 because there is nothing to fix there, and cutting
// quality with no defect is just a loss.
// (The #define of NV_TEX_HERO_LARG_MAX is at the top of the file.)

// CEILING BY USE — the 640 above is the default, and it is TOO BIG for most
// art. It was sized for the LARGEST card art (the episode thumbnail, 640), but
// it applies to all of them: a poster drawn at 212 wide was decoded at 640x960
// and cost 2,4 MB. With the 96 MB budget that gives ~40 textures — MEASURED on
// the device: with the home screen scrolling the log showed
// `texturas=40 pend=32 92.3MB`, meaning the queue clogged and the cache already
// evicting what was still on screen to fit what was coming in.
//
// That is the "loads things as you scroll past": it is not the network or slow
// decoding, it is the cache hitting the ceiling and re-decoding what it just
// evicted.
//
// Here each caller asks for the WIDTH IT DRAWS WITH, and the calculation
// becomes width * buffer scale * slack. On the TV the scale is 1
// (drawable=1920x1080, measured) and a poster now costs ~420 KB instead of
// 2,4 MB — almost six times more art in the same budget. On the retina Mac the
// scale is 2 and the preview stays sharp.
//
// The 1,25 SLACK covers the card that grows when it gains focus (scale ~1,08)
// and avoids resampling at the exact limit, which causes jaggies.
#define NV_TEX_SLACK 1.25f
// IMAGE QUALITY, chosen on the Settings screen: 0 low, 1 default, 2 high.
//
// WHAT IT CHANGES IS THE DECODE CEILING, and only that — the drawing is the
// same at any level. The slack over the draw width exists for the card that
// grows on focus and for art that scales up on a bigger screen; raising the
// slack means asking for more source pixels for the SAME drawing, which is
// literally the definition of image quality here.
//
//   low     1,00  the art arrives at the drawing size; it is the one that loads
//                 first and the one that fits on a 2016 TV with 624 MB of RAM
//   default 1,25  what it always was
//   high    1,60  ~64% more pixels per art; memory goes up with it (area)
//
// THE HERO CEILING follows: on low it drops to 1280, which is what most
// sources deliver, and full-screen art stops costing 8 MB per swap.
//
// There is no reload: it applies to art that COMES IN from now on.
// Re-decoding the whole cache on the switch would be a multi-second hitch on
// the Settings screen, and what is already decoded is not wrong — it just does
// not improve until it is evicted.
static int qualityImg = 1;
void tex_quality(int level) {
  if (level >= 0 && level <= 2) qualityImg = level;
}
static float slackDaQuality(void) {
  return qualityImg == 0 ? 1.00f : qualityImg == 2 ? 1.60f : NV_TEX_SLACK;
}
static long orcMemTotal;   // defined further below (budget by RAM)
// PROFILE HERO CEILING (tex_set_ceiling_hero): 0 = no ceiling of its own,
// only the quality rule below. It is a CEILING, never a floor: 1920 here does
// not raise Tizen above 1280 without the High quality, and the Low quality
// stays at 1280.
static int ceilingHeroProfile = 0;
static int ceilingOfHeroQuality(void);
static int ceilingOfHero(void) {
  int t = ceilingOfHeroQuality();
  return ceilingHeroProfile >= 640 && ceilingHeroProfile < t ? ceilingHeroProfile : t;
}
static int ceilingOfHeroQuality(void) {
  if (qualityImg == 0) return 1280;
#ifdef __EMSCRIPTEN__
  // SAMSUNG: 1280 is the factory ceiling (fixed 256 MiB heap, see the note on
  // the measurements), and on a 4K TV that is a background stretched 1,5x —
  // "the artwork looks kind of pixelated" (owner, 21/09/2026, Tizen 10
  // emulator). Anyone who picked HIGH quality on a TV with 2 GB or more gets
  // the 1920 hero, which costs the same as on the LG (8 MB per art); with 1 GB
  // it stays at 1280, which is where the heap gets tight (D1 record 1193: 5,7
  // MiB free at startup).
  if (qualityImg == 2 && orcMemTotal >= 2000) return 1920;
#endif
  return NV_TEX_HERO_LARG_MAX;
}
static float scaleBuf = 1.0f;

__attribute__((unused)) static int fileCacheImage(const char *name_str) {
  const char *p = name_str;
  while (isxdigit((unsigned char)*p)) p++;
  if (p - name_str < 8 || p - name_str > 16) return 0;
  return !strcmp(p, ".jpg") || !strcmp(p, ".jpeg") || !strcmp(p, ".png") ||
         !strcmp(p, ".webp") || !strcmp(p, ".gif");
}

void tex_scale(float e) {
  if (e > 0.1f && e < 8.0f) scaleBuf = e;
}


void tex_cache_dir(const char *dir) {
  if (!dir || !*dir) return;
  snprintf(dirCache, sizeof dirCache, "%s", dir);
  mkdir(dirCache, 0777);
#ifndef __EMSCRIPTEN__
  art_cache_native_configure_dir(dirCache);
#endif
#ifdef __EMSCRIPTEN__
  /* Artwork has its own lazy IndexedDB database. Do not put these bodies in
   * /nuvio IDBFS: syncfs would hydrate the complete image collection at boot. */
  art_cache_start();
  art_cache_limit_bytes(NV_CACHE_DISK_MAX);
#endif
  // THE FOLDER CAN EXIST AND NOT BE WRITABLE, and that has already happened:
  // tools/arm.sh sends art/ in a tar made on the Mac, and the tar extracted as
  // root on the TV stamps the owner with the Mac's uid (13888160) and mode 755.
  // The app runs as uid 5152, so after EVERY deploy the folder ended up
  // read-only.
  //
  // The effect was invisible: ensureLocal downloaded the image, the fopen of
  // the temp file failed, it returned 0 without saying anything, and the only
  // symptom was "card with no art". Measured: 91 "decode falhou" in one
  // navigation, with ZERO network errors — the images arrived and were thrown
  // away. Each one is requested again until the third backoff, so both decode
  // threads stay busy downloading what can never be stored.
  //
  // The app cannot fix it (chmod by a non-owner fails), but it MUST say so.
  // Without this line there is no way to attribute the defect to its cause.
  if (access(dirCache, W_OK) != 0)
    printf("[tex] CACHE FOLDER NOT WRITABLE: %s — every downloaded image will be"
           " discarded (check the owner, the deploy stamps the Mac's uid)\n",
           dirCache);

  // WHAT IS ALREADY ON DISK COUNTS TOO. cacheDiskBytes started at 0 on every
  // launch and only added what the session contributed, so the
  // NV_CACHE_DISK_MAX ceiling never saw what earlier sessions had
  // accumulated: the folder grew without limit over the days and the log said
  // "cache-disco=0.0MB" with art stored inside.
  //
  // MEASURED on 17/09 on the QN85Q70AAGXZD: 147 files and 23,3 MB in
  // /nuvio/cache while the whole-session report printed 0.0MB. The ceiling is
  // 48 MB — meaning the counter was close to being wrong by more than it
  // measures.
  //
  // The scan runs once per launch, with the folder already open, and what it
  // costs is one stat per file.
  //
  // ON THE LG THE SCAN MOVED OUT OF HERE (22/09/2026): it becomes the in-memory
  // index of art_cache.c, read once by the write thread at birth
  // (startRecorder), without holding anything the drawing or the network
  // threads wait on. With 3309 files on the eMMC it is not a cheap "one stat
  // per file".
#ifdef __EMSCRIPTEN__
  { DIR *d = opendir(dirCache);
    struct dirent *e;
    long total = 0;
    int n = 0;
    if (d) {
      while ((e = readdir(d)) != NULL) {
        char path_str[768];
        struct stat st;
        if (!fileCacheImage(e->d_name)) continue;
        snprintf(path_str, sizeof path_str, "%s/%s", dirCache, e->d_name);
        if (lstat(path_str, &st) == 0 && S_ISREG(st.st_mode)) {
          total += st.st_size; n++;
          fileDiskRegister(path_str);
        }
      }
      closedir(d);
      cacheDiskBytes = total;
      publishCacheDisk();
      if (n)
        printf("[tex] disk cache already had %d file(s), %.1f MB\n",
               n, total / 1048576.0);
    } }
#else
  startRecorder();
#endif
  fflush(stdout);
}

#ifdef __EMSCRIPTEN__
// MARKS USE, so that pruning really is by LEAST USED.
//
// pruneCacheDisk sorts by mtime, and without this call the mtime is the date
// of the WRITE. The effect would be the opposite of what was intended: the MOST
// read art — the home screen's, written weeks ago and served from disk ever
// since — has the oldest mtime and would be the first to go, while a poster
// opened once yesterday would stay. Touching the mtime on a cache hit turns
// "write date" into "last-use date", which is what the sort needs.
//
// On IDBFS the mtime is an in-memory field; it costs no disk round trip.
static void markUse(const char *path_str) { utime(path_str, NULL); }

// PRUNE THE OLDEST, and not the newcomer.
//
// The previous version did the opposite: past the ceiling, it deleted the file
// that had JUST been downloaded ("the newest does not stay"). That is the worst
// possible policy — it guarantees that precisely the art on screen right now
// never stays in the cache, and that it is downloaded again the next time it
// shows up. The "hot" set it meant to preserve is exactly what it threw away.
//
// The defect only became VISIBLE on 17/09, when cacheDiskBytes started
// counting what was already on disk (before, it started at 0 on every launch,
// the ceiling was never reached and the branch never ran). Fixing the counter
// switched on a path that had been wrong since it was written.
//
// Now: sort by modification date and delete from oldest to newest until it fits
// again, with 25% slack so it does not prune on every new file.
static void pruneCacheDisk(void) {
  struct { char name_str[64]; long size; time_t when; } list[512];
  int n = 0, i, j;
  long target = NV_CACHE_DISK_MAX - NV_CACHE_DISK_MAX / 4;
  DIR *d = opendir(dirCache);
  struct dirent *e;
  if (!d) return;
  while ((e = readdir(d)) != NULL && n < (int)(sizeof list / sizeof *list)) {
    char path_str[768];
    struct stat st;
    if (e->d_name[0] == '.') continue;
    snprintf(path_str, sizeof path_str, "%s/%s", dirCache, e->d_name);
    if (stat(path_str, &st) != 0 || !S_ISREG(st.st_mode)) continue;
    snprintf(list[n].name_str, sizeof list[n].name_str, "%s", e->d_name);
    list[n].size = (long)st.st_size;
    list[n].when = st.st_mtime;
    n++;
  }
  closedir(d);
  // Insertion sort: there are hundreds of entries and this runs when the ceiling
  // is exceeded, not per frame. A qsort here would only add a comparator to
  // read.
  for (i = 1; i < n; i++) {
    int k = i;
    while (k > 0 && list[k - 1].when > list[k].when) {
      char nm[64]; long tm; time_t when_;
      snprintf(nm, sizeof nm, "%s", list[k - 1].name_str); tm = list[k - 1].size; when_ = list[k - 1].when;
      list[k - 1] = list[k];
      snprintf(list[k].name_str, sizeof list[k].name_str, "%s", nm); list[k].size = tm; list[k].when = when_;
      k--;
    }
  }
  for (j = 0; j < n && cacheDiskBytes > target; j++) {
    char path_str[768];
    snprintf(path_str, sizeof path_str, "%s/%s", dirCache, list[j].name_str);
    if (remove(path_str) != 0) continue;
    cacheDiskBytes -= list[j].size;
    if (cacheDiskBytes < 0) cacheDiskBytes = 0;
  }
  printf("[tex] disk cache pruned: %d old file(s), now %.1f MB\n",
         j, cacheDiskBytes / 1048576.0);
  fflush(stdout);
}
#endif

// Stable file name from the URL. A simple hash (FNV-1a) and not the URL's own
// name because they carry slashes, queries and characters that do not fit in a
// file name — and because two different URLs need different files.
static void nameOfCache(const char *url, char *dst, size_t size) {
  unsigned long h = 2166136261UL;
  const char *p = url, *point = strrchr(url, '.');
  char ext[8] = ".jpg";
  for (; *p; p++) { h ^= (unsigned char)*p; h *= 16777619UL; }
  if (point && strlen(point) <= 5 && !strchr(point, '/'))
    snprintf(ext, sizeof ext, "%s", point);
  snprintf(dst, size, "%s/%08lx%s", dirCache, h, ext);
}

#ifdef __EMSCRIPTEN__
// FILES THAT ARE ALREADY IN THE CACHE FOLDER (Tizen, 24/09/2026). On Tizen
// only GIFs go to a file (gif.c reads by path); everything else lives in
// Item.bruto. But the network thread only found out it was a GIF AFTER
// downloading the whole body into memory — and then threw the bytes away and
// called ensureLocal, which found the file (download wasted) or downloaded
// everything AGAIN. D1 records from rawldon's TV: the 1 MB GIF avatar
// (a1edacf2, 498x448) downloaded 4 times in session 2262 (1.4.3: 2929+761+473+
// 377 ms), 3 in 2512 (1.4.4) and 2 in 1839 (1.4.1), with the file already in
// /nuvio/cache since the previous session ("cache de disco ja tinha 2
// file(s), 2.1 MB"); in 2565 (1.4.5), without the file, the first request
// downloaded TWICE (`image_requests=2 net_ms=3169`). And one of the TWO art
// network threads sat stalled 0,4-3 s per request, while the home screen was
// already asking for the posters; they waited behind it (`fila-rede wait=2706`).
// With this registry, a request for a file that already exists goes straight to
// ensureLocal (one fopen, no network).
//
// Names only, in memory: the startup scan (tex_cache_dir) already read the
// folder, and ensureLocal registers what it writes. A name that pruning
// deleted stays here without harm: ensureLocal checks the file and downloads
// if it is missing.
#define NV_FILE_DISK_MAX 128
static unsigned long fileDisk[NV_FILE_DISK_MAX];
static int nFileDisk, nextFileDisk;
static pthread_mutex_t fileDiskMtx = PTHREAD_MUTEX_INITIALIZER;
static void fileDiskRegister(const char *dst) {
  unsigned long h = hashPath(dst);
  int i;
  pthread_mutex_lock(&fileDiskMtx);
  for (i = 0; i < nFileDisk && fileDisk[i] != h; i++) {}
  if (i == nFileDisk) {
    if (nFileDisk < NV_FILE_DISK_MAX) fileDisk[nFileDisk++] = h;
    else { fileDisk[nextFileDisk] = h; nextFileDisk = (nextFileDisk + 1) % NV_FILE_DISK_MAX; }
  }
  pthread_mutex_unlock(&fileDiskMtx);
}
static int fileDiskHas(const char *dst) {
  unsigned long h = hashPath(dst);
  int i, found = 0;
  pthread_mutex_lock(&fileDiskMtx);
  for (i = 0; i < nFileDisk && !found; i++) found = fileDisk[i] == h;
  pthread_mutex_unlock(&fileDiskMtx);
  return found;
}
#endif

#ifndef __EMSCRIPTEN__
/* Never removes the file between the network handing it over and the decoder
 * reading it. Lock order: s_native_mtx (cachearte) and mtx are taken
 * separately, never one inside the other. */
static int diskProtected(const char *path_str, void *ctx) {
  int i, protected = 0;
  (void)ctx;
  if (art_cache_native_protected(path_str)) return 1;
  if (!mtx) return 0;
  SDL_LockMutex(mtx);
  for (i = 0; i < nMax; i++) {
    char local[600];
    if (items[i].state != PENDING) continue;
    nameOfCache(items[i].path_str, local, sizeof local);
    if (!strcmp(local, path_str)) { protected = 1; break; }
  }
  SDL_UnlockMutex(mtx);
  return protected;
}
static void publishDiskNative(void) {
  __atomic_store_n(&cacheDiskSnapshot, art_cache_native_index_bytes(), __ATOMIC_RELEASE);
}
/* See NV_CACHE_DISK_FRACTION. One statvfs, microseconds: runs per write. */
static long ceilingDisk(void) {
  struct statvfs fs;
  long ceiling = NV_CACHE_DISK_MAX;
  if (dirCache[0] && statvfs(dirCache, &fs) == 0) {
    double possible = (double)fs.f_bavail * (double)fs.f_frsize +
                      (double)art_cache_native_index_bytes();
    double prop = possible * NV_CACHE_DISK_FRACTION / 100.0;
    if (prop < (double)ceiling) ceiling = (long)prop;
  }
  if (ceiling < NV_CACHE_DISK_FLOOR) ceiling = NV_CACHE_DISK_FLOOR;
  return ceiling;
}
static void pruneIfNeed(long entry, int force) {
  art_cache_native_prune(entry, ceilingDisk(), NV_CACHE_DISK_FALLBACK, force,
                         diskProtected, NULL);
  publishDiskNative();
}

/* Writes `dst` via temp file + rename, WITHOUT fsync: it is a cache, and a file
 * lost in a power cut only costs a re-download (the atomic rename guarantees
 * that a half-written file never gets the final name). ENOSPC/EDQUOT on the
 * first attempt forces a prune and tries again with the SAME bytes, without
 * going back to the network. Holds no lock during the I/O. */
static int writeFile(const char *dst, const char *suffix,
                         const unsigned char *body_text, long n) {
  char tmp[640];
  int attempt, ok = 0, error = 0;
  FILE *f;
  snprintf(tmp, sizeof tmp, "%s%s", dst, suffix);
  pruneIfNeed(n, 0);
  for (attempt = 0; attempt < 2; attempt++) {
    size_t esc = 0;
    int end_pos = 0;
    errno = 0;
    f = fopen(tmp, "wb");
    if (f) {
      esc = fwrite(body_text, 1, (size_t)n, f);
      error = errno;
      end_pos = fclose(f);
      if (end_pos != 0 && !error) error = errno;
      if (esc == (size_t)n && end_pos == 0) {
        if (rename(tmp, dst) == 0) { ok = 1; break; }
        error = errno;
      }
    } else error = errno;
    if (!error) error = EIO;
    printf("[tex] incomplete write (%zu of %ld B, error %d: %s): %.70s\n",
           esc, n, error, strerror(error), dst);
    fflush(stdout);
    remove(tmp);
    if (attempt == 0 && (error == ENOSPC || error == EDQUOT)) {
      pruneIfNeed(n, 1);
      continue;
    }
    break;
  }
  if (ok) art_cache_native_index_register(dst, n);
  art_cache_native_recording(ok);
  publishDiskNative();
  return ok;
}

/* BACKGROUND WRITE QUEUE (22/09/2026).
 *
 * The download hands the bytes to the decode RIGHT AWAY (Item.bruto) and the
 * copy to disk goes in here. A single thread, nice 19 on Linux: the TV's eMMC
 * is a single resource and several writers would only fight over the same
 * controller queue. BOUNDED (entries and bytes): if the disk cannot keep up,
 * the new write is DISCARDED — the cache is an optimization, and the worst
 * consequence of discarding is downloading again some other time. Blocking the
 * network thread, never.
 *
 * While the file does not exist, the same request finds the bytes here
 * (recordingPending) and does not go back to the network. */
#define NV_GRAV_MAX 32
#define NV_GRAV_BYTES (24L * 1024L * 1024L)
typedef struct { char dst[600]; unsigned char *b; long n; } Grav;
static pthread_mutex_t gravMtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t gravCond = PTHREAD_COND_INITIALIZER;
static pthread_cond_t gravEmpty = PTHREAD_COND_INITIALIZER;
static Grav queueGrav[NV_GRAV_MAX];
static Grav gravCurrent;            /* the one being written, still queryable */
static int gravIni, gravN, gravStarted;
static long gravBytes;
static long gravDiscards;

static void clearCachePoisoned(void);
static void *threadRecorder(void *arg) {
  (void)arg;
#ifdef __linux__
  /* Per-thread priority: on Linux nice applies per tid. */
  setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 19);
#endif
  /* The ONLY read of the folder in the session, here and outside any lock that
   * another thread waits on. The first prune (art accumulated above the new
   * ceiling) also runs here, in the background. */
  clearCachePoisoned();
  art_cache_native_index_build();
  publishDiskNative();
  art_cache_stats_request();
  pruneIfNeed(0, 0);
  for (;;) {
    pthread_mutex_lock(&gravMtx);
    while (!gravN) { pthread_cond_broadcast(&gravEmpty); pthread_cond_wait(&gravCond, &gravMtx); }
    gravCurrent = queueGrav[gravIni];
    queueGrav[gravIni].b = NULL;
    gravIni = (gravIni + 1) % NV_GRAV_MAX; gravN--;
    pthread_mutex_unlock(&gravMtx);
    if (gravCurrent.b) writeFile(gravCurrent.dst, ".fila", gravCurrent.b, gravCurrent.n);
    pthread_mutex_lock(&gravMtx);
    gravBytes -= gravCurrent.n;
    free(gravCurrent.b); gravCurrent.b = NULL; gravCurrent.dst[0] = 0; gravCurrent.n = 0;
    pthread_mutex_unlock(&gravMtx);
  }
  return NULL;
}
// ONE-TIME CLEANUP FOR 1.4.3. With the connection reuse of 1.4.2 the TV could
// write to the cache the bytes of ANOTHER image under a poster's name (see
// releaseHandleR in net.c), and the wrong file came back on every launch. The
// first time, here, on the background thread and before the index, the art
// cache is emptied; the marker prevents repeating it. Art is only a cache: it
// is downloaded again on demand.
static void clearCachePoisoned(void) {
  char brand[600], cam[1100];
  DIR *d;
  struct dirent *e;
  long n = 0;
  FILE *f;
  if (!dirCache[0]) return;
  snprintf(brand, sizeof brand, "%s/.limpo-143", dirCache);
  if (access(brand, F_OK) == 0) return;
  d = opendir(dirCache);
  if (d) {
    while ((e = readdir(d)) != NULL) {
      if (e->d_name[0] == '.') continue;
      snprintf(cam, sizeof cam, "%s/%s", dirCache, e->d_name);
      if (remove(cam) == 0) n++;
    }
    closedir(d);
  }
  f = fopen(brand, "w");
  if (f) { fputs("1\n", f); fclose(f); }
  printf("[tex] art cache cleared once (1.4.3): %ld file(s)\n", n);
  fflush(stdout);
}
static void startRecorder(void) {
  pthread_t t;
  pthread_mutex_lock(&gravMtx);
  if (!gravStarted && pthread_create(&t, NULL, threadRecorder, NULL) == 0) {
    pthread_detach(t); gravStarted = 1;
  }
  pthread_mutex_unlock(&gravMtx);
}
/* Copies the bytes: the original goes to the decode, which frees it. 1 if it got in. */
static int enqueueRecording(const char *dst, const unsigned char *b, long n) {
  unsigned char *copy;
  int ok = 0;
  if (!dst || !b || n <= 0) return 0;
  pthread_mutex_lock(&gravMtx);
  if (gravStarted && gravN < NV_GRAV_MAX && gravBytes + n <= NV_GRAV_BYTES &&
      (copy = (unsigned char *)malloc((size_t)n)) != NULL) {
    Grav *g = &queueGrav[(gravIni + gravN) % NV_GRAV_MAX];
    memcpy(copy, b, (size_t)n);
    snprintf(g->dst, sizeof g->dst, "%s", dst);
    g->b = copy; g->n = n;
    gravN++; gravBytes += n; ok = 1;
    pthread_cond_signal(&gravCond);
  } else {
    gravDiscards++;
    if (gravDiscards == 1 || gravDiscards % 50 == 0)
      printf("[tex] write queue full (%d, %.1f MB): %ld write(s) discarded\n",
             gravN, gravBytes / 1048576.0, gravDiscards);
  }
  pthread_mutex_unlock(&gravMtx);
  return ok;
}
/* Copy of the not-yet-written bytes of `dst`, if any. */
static int recordingPending(const char *dst, unsigned char **b, long *n) {
  int i, ok = 0;
  pthread_mutex_lock(&gravMtx);
  for (i = -1; i < gravN && !ok; i++) {
    Grav *g = i < 0 ? &gravCurrent : &queueGrav[(gravIni + i) % NV_GRAV_MAX];
    if (g->b && !strcmp(g->dst, dst) && (*b = (unsigned char *)malloc((size_t)g->n)) != NULL) {
      memcpy(*b, g->b, (size_t)g->n); *n = g->n; ok = 1;
    }
  }
  pthread_mutex_unlock(&gravMtx);
  return ok;
}
/* The decode rejected the bytes: don't let the queue write poison into the cache. */
static void cancelRecording(const char *dst) {
  int i;
  pthread_mutex_lock(&gravMtx);
  for (i = 0; i < gravN; i++) {
    Grav *g = &queueGrav[(gravIni + i) % NV_GRAV_MAX];
    if (g->b && !strcmp(g->dst, dst)) { gravBytes -= g->n; free(g->b); g->b = NULL; g->n = 0; }
  }
  pthread_mutex_unlock(&gravMtx);
}
/* Tests: waits for the queue to drain (including the write in progress). */
void tex_cache_wait_recordings(void) {
  pthread_mutex_lock(&gravMtx);
  while (gravStarted && (gravN || gravCurrent.b)) pthread_cond_wait(&gravEmpty, &gravMtx);
  pthread_mutex_unlock(&gravMtx);
}
#endif

#ifdef __EMSCRIPTEN__
#ifndef NV_REC_URL
#define NV_REC_URL ""
#endif
#endif

// Downloads ONE url and returns the body only if it is an image; NULL with the
// reason in the log. Separate from ensureLocal so the TMDB fallback goes
// through the same screen (signature, size) as the original url.
static char *downloadImage(const char *url, long *n, TexFetchTrace *trace) {
  char *body_text;
  // VIRTUAL SOURCE URL (art_fallback.h): the TMDB/Trakt background of an item that
  // only brought the catalog's. Resolved here, on the network thread, and the
  // real one is downloaded; the caller keeps writing under the virtual one, so
  // the lookup is not repeated.
  // -1 = that art does not exist: fails like a 404, and whoever draws falls
  // back to the next one.
  { char real[512];
    int r;
    Uint32 t = SDL_GetTicks();
    r = art_source_resolve(url, real, sizeof real);
    if (trace) trace->resolveMs += SDL_GetTicks() - t;
    if (r < 0) {
      printf("[tex] source without a background for: %.70s\n", url);
      fflush(stdout);
      return NULL;
    }
    if (r > 0) return downloadImage(real, n, trace);
  }
  // 8 s and not 25: this is an IMAGE. With 25 s, two dead URLs held both decode
  // threads for almost a minute and the whole screen stopped receiving art —
  // repeatedly, because nothing remembers the failure.
  { Uint32 t = SDL_GetTicks();
#ifdef __EMSCRIPTEN__
    // SAMSUNG (#112): Tizen's Chromium blocks EVERY `http://` leaving the app
    // (D1 log 1647: the channel icons from 24horas.cc, http, never arrived).
    // The recommendations service (https) fetches on our behalf and only
    // returns it if the server says image/* — see
    // server/recommendations/src/xtream.js. The cache key remains `url` (the
    // caller is the one that writes): only the network path changes. Without
    // NV_REC_URL in the build, direct as before. The url goes in the POST BODY:
    // some panels put username/password in the icon path, and the worker itself
    // logs incoming urls (see xtream.js).
    if (NV_REC_URL[0] && !strncmp(url, "http://", 7))
      body_text = net_post_bin(NV_REC_URL "/v1/xtream", 8, url, n);
    else
#endif
    body_text = net_download_bin(url, 8, n);
    if (trace) {
      trace->netMs += SDL_GetTicks() - t;
      trace->netCalls++;
    } }
  // THIS BRANCH WAS SILENT. Measured in one home-screen navigation: 93 "decode
  // falhou" with ZERO "[rede] falha" in the log — all the failures went through
  // here, with curl saying success and a body too short to be an image. Without
  // the line there was no way to tell "server refused" from "cache without
  // write permission" from "empty response". It does not repeat the HTTP >= 400
  // case, which net.c now names by itself.
  if (!body_text || *n <= 512) {
    // THE printf WAS INSIDE `if (corpo)`, which silenced precisely the most common
    // case: net_download_bin returning NULL. MEASURED on the Tizen target: 151
    // downloads attempted, ZERO log lines and zero textures — with the comment
    // right above claiming that this branch was no longer silent. Since nothing
    // remembers the failure, every frame asked again for the same URLs, forever.
    if (body_text) printf("[tex] short body (%ld B): %.70s\n", *n, url);
    else       printf("[tex] download failed (no body): %.70s\n", url);
    fflush(stdout);
    free(body_text);
    return NULL;
  }
  // IMAGE SIGNATURE. net.c does not check the HTTP status, so a 404 with an
  // error page of more than 512 bytes was written as an "image" and stayed in
  // the disk cache FOREVER — the item would never have art again, not even
  // after the server came back. Accepts JPEG (FF D8), PNG (89 50 4E 47), GIF and
  // RIFF/WEBP.
  { const unsigned char *b0 = (const unsigned char *)body_text;
    int ok = (*n > 4) && (
       (b0[0] == 0xFF && b0[1] == 0xD8) ||
       (b0[0] == 0x89 && b0[1] == 0x50 && b0[2] == 0x4E && b0[3] == 0x47) ||
       (b0[0] == 'G'  && b0[1] == 'I'  && b0[2] == 'F') ||
       (b0[0] == 'R'  && b0[1] == 'I'  && b0[2] == 'F'  && b0[3] == 'F' &&
        *n > 12 && b0[8] == 'W' && b0[9] == 'E' && b0[10] == 'B' && b0[11] == 'P'));
    if (!ok) {
      printf("[tex] reply is not an image (%ld B): %.70s\n", *n, url);
      fflush(stdout);
      free(body_text);
      return NULL;
    } }
  // Signature of the bytes: "did the hero download the same image as the card?"
  // (art_fallback.h, art_same_image). An FNV of the body, which is already at
  // hand.
  art_bytes_register(url, body_text, *n);
  return body_text;
}

static int resolveFallback(const char *url, char *out2, size_t size,
                           TexFetchTrace *trace) {
  Uint32 t = SDL_GetTicks();
  int ok = art_fallback_url(url, out2, size);
  if (trace) trace->resolveMs += SDL_GetTicks() - t;
  return ok;
}

// Downloads the URL into the cache, if it is not there yet. Returns 1 if there
// is a usable file at the end. Runs on the decode thread, so blocking here
// costs no frame at all.
#ifdef __EMSCRIPTEN__
// Writes `corpo` to `dst` via temp file + rename. 1 if the file remained.
static int writeLocal(const char *dst, const char *body_text, long n,
                       TexFetchTrace *trace) {
  char tmp[600];
  Uint32 persistEm = SDL_GetTicks();
  int ok = 0, error = 0;
  long prev = 0;
  struct stat st;
  size_t esc = 0;
  int end_pos = 0;
  FILE *f;
  snprintf(tmp, sizeof tmp, "%s.parcial", dst);
  if (stat(dst, &st) == 0) prev = (long)st.st_size;
  errno = 0;
  f = fopen(tmp, "wb");
  if (f) {
    esc = fwrite(body_text, 1, (size_t)n, f);
    error = errno;
    end_pos = fclose(f);
    if (end_pos != 0 && !error) error = errno;
    if (esc == (size_t)n && end_pos == 0) {
      if (rename(tmp, dst) == 0) ok = 1;
      else error = errno;
    }
  } else error = errno;
  if (!ok) {
    if (!error) error = EIO;
    printf("[tex] incomplete write (%zu of %ld B, error %d: %s): %.70s\n",
           esc, n, error, strerror(error), dst);
    fflush(stdout);
    remove(tmp);
  } else {
    cacheDiskBytes += n - prev;
    publishCacheDisk();
    fileDiskRegister(dst);
  }
  if (trace) trace->persistMs += SDL_GetTicks() - persistEm;
  return ok;
}

static int ensureLocal(const char *url, char *dst, size_t size, int *wasNet,
                         TexFetchTrace *trace) {
  FILE *f;
  char *body_text;
  long n = 0;
  if (wasNet) *wasNet = 0;
  if (strncmp(url, "http://", 7) && strncmp(url, "https://", 8)) {
    snprintf(dst, size, "%s", url);
    return 1;
  }
  if (!dirCache[0]) return 0;
  nameOfCache(url, dst, size);
  Uint32 cacheEm = SDL_GetTicks();
  f = fopen(dst, "rb");
  if (f) { fseek(f, 0, SEEK_END); n = ftell(f); fclose(f);
    if (n > 512) {
      unsigned char sig[12] = {0};
      FILE *check = fopen(dst, "rb");
      size_t got = check ? fread(sig, 1, sizeof sig, check) : 0;
      if (check) fclose(check);
      { int valid = got >= 4 && (
          (sig[0] == 0xFF && sig[1] == 0xD8) ||
          (sig[0] == 0x89 && sig[1] == 0x50 && sig[2] == 0x4E && sig[3] == 0x47) ||
          (sig[0] == 'G' && sig[1] == 'I' && sig[2] == 'F') ||
          (sig[0] == 'R' && sig[1] == 'I' && sig[2] == 'F' && sig[3] == 'F' &&
           got >= 12 && sig[8] == 'W' && sig[9] == 'E' && sig[10] == 'B' && sig[11] == 'P'));
        if (valid) {
          markUse(dst);   // without this, pruning becomes the opposite of LRU; see the note
          fileDiskRegister(dst);
          if (trace) trace->cacheMs += SDL_GetTicks() - cacheEm;
          return 1;
        }
      }
    } }
  if (trace) trace->cacheMs += SDL_GetTicks() - cacheEm;
  if (wasNet) *wasNet = 1;
  body_text = downloadImage(url, &n, trace);
  // METAHUB DOWN IS NOT A GRAY CARD: the same image exists on TMDB by the IMDb
  // id. Only after the original fails, and it is written under the original
  // URL — to the rest of the app it is as if metahub had answered.
  if (!body_text) {
    char alt[400];
    if (resolveFallback(url, alt, sizeof alt, trace)) body_text = downloadImage(alt, &n, trace);
  }
  if (!body_text) return 0;
  if (!writeLocal(dst, body_text, n, trace)) { free(body_text); return 0; }
  free(body_text);
  return 1;
}

#else
// DISK HIT WITHOUT A GLOBAL LOCK (22/09/2026). One fopen, 12 bytes of
// signature and the size. Before, this took discoMtx, the same lock that
// another thread's download held during the write and the two folder scans; on
// the C9 a hit once waited 11719 ms (`phase=disk-cache cache_ms=11719`), and
// the decode, which calls ensureLocal to translate the URL, inherited the
// wait as `ler 4479`. Pruning does not delete the file of a PENDING item
// (diskProtected), so the file found here stays there until the decode reads
// it.
static int hitDisk(const char *dst, TexFetchTrace *trace) {
  Uint32 cacheEm = SDL_GetTicks();
  unsigned char sig[12] = {0};
  size_t got = 0;
  long n = 0;
  int valid = 0;
  FILE *f = fopen(dst, "rb");
  if (f) {
    got = fread(sig, 1, sizeof sig, f);
    if (!fseek(f, 0, SEEK_END)) n = ftell(f);
    fclose(f);
    valid = n > 512 && got >= 4 && (
        (sig[0] == 0xFF && sig[1] == 0xD8) ||
        (sig[0] == 0x89 && sig[1] == 0x50 && sig[2] == 0x4E && sig[3] == 0x47) ||
        (sig[0] == 'G' && sig[1] == 'I' && sig[2] == 'F') ||
        (sig[0] == 'R' && sig[1] == 'I' && sig[2] == 'F' && sig[3] == 'F' &&
         got >= 12 && sig[8] == 'W' && sig[9] == 'E' && sig[10] == 'B' && sig[11] == 'P'));
    if (valid) {
      art_cache_native_hit();
      art_cache_native_index_play(dst);
      /* Avoids a metadata write on every card/frame; the mtime is the LRU
       * between sessions, the index is the LRU of this one. */
      { struct stat st;
        if (!stat(dst, &st) && time(NULL) - st.st_mtime >= 60) utime(dst, NULL); }
    } else {
      remove(dst);
      art_cache_native_index_remove(dst);
      publishDiskNative();
    }
  }
  if (!valid) art_cache_native_miss();
  if (trace) trace->cacheMs += SDL_GetTicks() - cacheEm;
  return valid;
}

static int ensureLocal(const char *url, char *dst, size_t size, int *wasNet,
                         TexFetchTrace *trace) {
  char *body_text;
  long n = 0;
  int ok;
  if (wasNet) *wasNet = 0;
  if (strncmp(url, "http://", 7) && strncmp(url, "https://", 8)) {
    snprintf(dst, size, "%s", url);
    return 1;
  }
  if (!dirCache[0]) return 0;
  nameOfCache(url, dst, size);
  if (hitDisk(dst, trace)) return 1;
  if (wasNet) *wasNet = 1;
  body_text = downloadImage(url, &n, trace);
  // METAHUB DOWN IS NOT A GRAY CARD: the same image exists on TMDB by the IMDb
  // id. Only after the original fails, and it is written under the original
  // URL — to the rest of the app it is as if metahub had answered.
  if (!body_text) {
    char alt[400];
    if (resolveFallback(url, alt, sizeof alt, trace)) body_text = downloadImage(alt, &n, trace);
  }
  if (!body_text) return 0;
  // SYNCHRONOUS on purpose, and only here: this path is the GIF one (gif.c reads
  // by path, the file has to exist on return) and the decode fallback. The hot
  // path on the LG is downloadToItem, which hands over from memory.
  { Uint32 persistEm = SDL_GetTicks();
    ok = writeFile(dst, ".parcial", (const unsigned char *)body_text, n);
    if (trace) trace->persistMs += SDL_GetTicks() - persistEm; }
  free(body_text);
  return ok;
}

#endif

// WHAT THE NETWORK THREAD HANDS TO THE DECODE ONE. Art downloaded just now: the
// bytes in the item itself (Item.bruto), on both platforms. On the LG, art that
// was already in the disk cache: the file. GIFs and local paths go through the
// file.
// THE BYTES ONLY GO INTO THE ITEM IF IT IS STILL THE SAME REQUEST (23/09/2026,
// #116). The download runs without the lock for seconds; if in the meantime the
// slot is forgotten and reused by another path (a local icon, for example),
// writing the old bytes into it would make the decode draw the WRONG image in
// place of the icon — and it would stay in the texture cache under the icon's
// name. Called with the mutex locked. `pedido` is the path the thread took off
// the queue.
static int sameRequest(int idx, const char *request) {
  return items[idx].state == PENDING && request &&
         !strcmp(items[idx].path_str, request);
}

static int downloadToItem(int idx, const char *url, char *dst, size_t size, int *wasNet,
                          TexFetchTrace *trace) {
  const char *request = url;   // the item's path; `url` may become the variant
  char right[600];
  int limitRequest;
  SDL_LockMutex(mtx); limitRequest = items[idx].limit; SDL_UnlockMutex(mtx);
#ifdef __EMSCRIPTEN__
  if (!strncmp(url, "http://", 7) || !strncmp(url, "https://", 8)) {
    long n = 0;
    unsigned char *body_text;
    char smaller[600];
    int variant_one = NV_CACHE_ART_MEDIUM;
    // THE CARD DOES NOT NEED THE 1920 BACKGROUND (20/09/2026, #72). Metahub serves
    // /background/small/ at 480x270 and 12 KB against 1920x1080 and 600 KB for
    // /medium/ — the header of hero_art.c measured medium/big/large/original as
    // equal, but did not measure small. A landscape card draws 416 (768 in
    // focus), and on this TV each medium was 600 KB of network plus an HD JPEG
    // to decode in software. Only here, only on Tizen, only when the request is
    // for a card (limit <= 640): the item keeps the medium URL as its key, and
    // promotion to hero downloads the medium again, which is what it already
    // did.
    { int limit = limitRequest;
      if (limit > 0 && limit <= 640) {
        variant_one = NV_CACHE_ART_SMALL;
        const char *m = strstr(url, "images.metahub.space/background/medium/");
        if (m) {
          snprintf(smaller, sizeof smaller, "%.*simages.metahub.space/background/small/%s",
                   (int)(m - url), url, m + strlen("images.metahub.space/background/medium/"));
          url = smaller;
        }
      } }
    // THE REST OF THE LADDER (TMDB, metahub still): art_size.h.
    if (art_size_url(url, limitRequest, right, sizeof right)) url = right;
    SDL_LockMutex(mtx);
    if (sameRequest(idx, request)) items[idx].limitSize = url != request ? limitRequest : 0;
    SDL_UnlockMutex(mtx);
    // ALREADY IN THE FOLDER (a GIF from another time or from this session): the
    // file will do, no network. See fileDiskRegister.
    { char fpath[600];
      nameOfCache(url, fpath, sizeof fpath);
      if (dirCache[0] && fileDiskHas(fpath)) return ensureLocal(url, dst, size, wasNet, trace); }
    /* The exact URL, including its query string, remains the key. `variante`
     * is a second dimension so a small response can never satisfy a hero. */
    body_text = NULL;
    if (art_cache_fetch(url, variant_one, &body_text, &n)) {
      if (wasNet) *wasNet = 0;
    } else {
      if (wasNet) *wasNet = 1;
      body_text = (unsigned char *)downloadImage(url, &n, trace);
    }
    if (!body_text) {
      char alt[400];
      if (resolveFallback(url, alt, sizeof alt, trace)) body_text = (unsigned char *)downloadImage(alt, &n, trace);
    }
    if (!body_text) return 0;
    if (n >= 6 && !memcmp(body_text, "GIF8", 4)) {
      // gif.c reads by path: this one still goes to a file. WITH THE BYTES THAT
      // ALREADY CAME: up to 1.4.5 they were thrown away and ensureLocal
      // downloaded the whole GIF again (see fileDiskRegister).
      int ok;
      if (!dirCache[0]) { free(body_text); return 0; }
      nameOfCache(url, dst, size);
      ok = writeLocal(dst, (const char *)body_text, n, trace);
      free(body_text);
      return ok;
    }
    /* JPEG/PNG/WebP bytes are already compressed. Persist the response as-is;
     * decoding remains the existing worker path and no raw RGBA is stored. */
    if (wasNet && *wasNet) art_cache_save(url, variant_one, body_text, n, 0);
    SDL_LockMutex(mtx);
    if (!sameRequest(idx, request)) {
      SDL_UnlockMutex(mtx); free(body_text);
      printf("[tex] bytes discarded: the slot became another request during the download (%.60s)\n", request);
      fflush(stdout);
      return -1;
    }
    free(items[idx].raw);
    items[idx].raw = body_text;
    items[idx].nRaw = n;
    items[idx].variantCache = variant_one;
    snprintf(items[idx].urlCache, sizeof items[idx].urlCache, "%s", url);
    SDL_UnlockMutex(mtx);
    snprintf(dst, size, "%s", url);
    return 1;
  }
#else
  // LG: ART DOES NOT WAIT FOR THE DISK (22/09/2026). New order:
  //   1. file in the cache -> the decode reads the file (no global lock);
  //   2. bytes still in the write queue -> copy, no network;
  //   3. network -> the bytes go to Item.bruto and the decode starts right
  //      away; the copy to disk goes into the background queue
  //      (enqueueRecording).
  // Before, step 3 wrote, ran two folder scans and only then returned: on the
  // C9, `net_ms=962 persist_ms=8786` in a single fetch, and the hero gave up at
  // 613 ms with the image already in memory.
  // GIF remains synchronous through ensureLocal: gif.c reads by path.
  if (dirCache[0] && (!strncmp(url, "http://", 7) || !strncmp(url, "https://", 8))) {
    unsigned char *body_text = NULL;
    long n = 0;
    // THE DRAW-SIZE VARIANT (art_size.h), before the cache name: the file on
    // disk is the variant's, and promotion to hero, with a higher ceiling,
    // looks for another name and downloads the bigger one.
    { int use = art_size_url(url, limitRequest, right, sizeof right);
      if (use) url = right;
      SDL_LockMutex(mtx);
      if (sameRequest(idx, request)) items[idx].limitSize = use ? limitRequest : 0;
      SDL_UnlockMutex(mtx); }
    nameOfCache(url, dst, size);
    if (wasNet) *wasNet = 0;
    if (hitDisk(dst, trace)) return 1;
    if (!recordingPending(dst, &body_text, &n)) {
      if (wasNet) *wasNet = 1;
      body_text = (unsigned char *)downloadImage(url, &n, trace);
      if (!body_text) {
        char alt[400];
        if (resolveFallback(url, alt, sizeof alt, trace))
          body_text = (unsigned char *)downloadImage(alt, &n, trace);
      }
      if (!body_text) return 0;
      if (n >= 6 && !memcmp(body_text, "GIF8", 4)) {
        Uint32 persistEm = SDL_GetTicks();
        int ok = writeFile(dst, ".parcial", body_text, n);
        if (trace) trace->persistMs += SDL_GetTicks() - persistEm;
        free(body_text);
        return ok;
      }
      { Uint32 persistEm = SDL_GetTicks();
        enqueueRecording(dst, body_text, n);
        if (trace) trace->persistMs += SDL_GetTicks() - persistEm; }
    }
    SDL_LockMutex(mtx);
    if (!sameRequest(idx, request)) {
      SDL_UnlockMutex(mtx); free(body_text);
      printf("[tex] bytes discarded: the slot became another request during the download (%.60s)\n", request);
      fflush(stdout);
      return -1;
    }
    free(items[idx].raw);
    items[idx].raw = body_text;
    items[idx].nRaw = n;
    SDL_UnlockMutex(mtx);
    return 1;
  }
#endif
  return ensureLocal(url, dst, size, wasNet, trace);
}

// NETWORK THREAD: takes from the queue, makes sure the file is in the disk
// cache and passes it on to decoding. Does not touch any pixel, so it can run
// at normal priority and in several copies — what it does is WAIT.
static int threadNet(void *arg) {
  int my = (int)(intptr_t)arg;
  for (;;) {
    int idx;
    char path_str[512], local[600];
    Uint32 queueEm = 0, queueWait = 0;
    int urgent = 0;
    SDL_LockMutex(mtx);
    while (running && (queueIni == queueEnd || my >= threadsNetActive)) SDL_CondWait(cond, mtx);
    if (!running) { SDL_UnlockMutex(mtx); return 0; }
    idx = removeQueue(queue, &queueIni, queueEnd);
    if (items[idx].state != PENDING || requestStale(&items[idx])) {
      if (items[idx].state == PENDING) giveup(idx);
      SDL_UnlockMutex(mtx);
      continue;
    }
    strncpy(path_str, items[idx].path_str, sizeof path_str - 1);
    path_str[sizeof path_str - 1] = 0;
    queueEm = items[idx].queueNetEm;
    items[idx].queueNetEm = 0;
    urgent = items[idx].urgent;
    SDL_UnlockMutex(mtx);

    if (queueEm) {
      queueWait = SDL_GetTicks() - queueEm;
      if (queueWait >= NV_TEX_TRACE_MS)
        printf("[tex-trace] net-queue hash=%08lx wait=%u urgent=%d\n",
               hashPath(path_str), (unsigned)queueWait, urgent);
    }

    // A local path returns immediately; only a URL goes out to the network.
    SDL_LockMutex(mtx);
    if (items[idx].state != PENDING || requestStale(&items[idx])) {
      if (items[idx].state == PENDING) giveup(idx);
      SDL_UnlockMutex(mtx);
      continue;
    }
    SDL_UnlockMutex(mtx);

    { Uint32 netEm = SDL_GetTicks();
      int wasNet = 0;
      TexFetchTrace trace = {0, 0, 0, 0, 0};
      int downloaded = downloadToItem(idx, path_str, local, sizeof local, &wasNet, &trace);
      Uint32 netMs = SDL_GetTicks() - netEm;
      if (!downloaded || netMs >= NV_TEX_TRACE_MS)
        printf("[tex-trace] fetch hash=%08lx phase=%s total_ms=%u net_ms=%u resolve_ms=%u cache_ms=%u persist_ms=%u image_requests=%u ok=%d urgent=%d\n",
               hashPath(path_str), wasNet ? "http" : "disk-cache",
               (unsigned)netMs, (unsigned)trace.netMs, (unsigned)trace.resolveMs,
               (unsigned)trace.cacheMs, (unsigned)trace.persistMs, trace.netCalls,
               downloaded, urgent);
      // -1: the slot stopped belonging to this request during the download
      // (sameRequest); the bytes have already been discarded and the new item
      // is not touched.
      if (downloaded < 0) continue;
      if (!downloaded) {
      // The download failed. Marks it as a failure HERE so the backoff applies —
      // before, the decode was what marked it, and until then the item stayed
      // PENDING taking up a slot.
      SDL_LockMutex(mtx);
      if (items[idx].state != PENDING || requestStale(&items[idx])) {
        if (items[idx].state == PENDING) giveup(idx);
        SDL_UnlockMutex(mtx);
        continue;
      }
      // Promotion that did not download: the small texture is still valid. Marking
      // it FALHOU here would erase art that exists from the screen.
      if (items[idx].tex) { giveup(idx); SDL_UnlockMutex(mtx); continue; }
      items[idx].state = FAILED;
      items[idx].urgent = 0;
      items[idx].failures++;
      items[idx].tryEm = SDL_GetTicks() +
          (items[idx].failures == 1 ? 2000 : (items[idx].failures == 2 ? 10000 : 60000));
      SDL_UnlockMutex(mtx);
      continue;
      }
    }
    // THE MAGIC of what arrived (see Item.magica). From the bytes when they came
    // into memory; from the file when what arrived was a file (GIF, and on the
    // LG the disk hit). Read OUTSIDE the lock: it is an fopen.
    { unsigned char mag[4] = {0, 0, 0, 0};
      int hasFile = 0;
      FILE *g;
      SDL_LockMutex(mtx);
      hasFile = !(items[idx].raw && items[idx].nRaw >= 4);
      SDL_UnlockMutex(mtx);
      if (hasFile && (g = fopen(local, "rb")) != NULL) {
        hasFile = fread(mag, 1, 4, g) == 4 ? 2 : 0;
        fclose(g);
      }
      SDL_LockMutex(mtx);
      if (items[idx].state == PENDING && !requestStale(&items[idx])) {
        if (items[idx].raw && items[idx].nRaw >= 4) {
          memcpy(items[idx].magic, items[idx].raw, 4); items[idx].hasMagic = 1;
        } else if (hasFile == 2) {
          memcpy(items[idx].magic, mag, 4); items[idx].hasMagic = 1;
        }
      }
      SDL_UnlockMutex(mtx); }
    SDL_LockMutex(mtx);
    if (items[idx].state != PENDING || requestStale(&items[idx])) {
      if (items[idx].state == PENDING) giveup(idx);
      SDL_UnlockMutex(mtx);
      continue;
    }
    toDecode(idx);
    SDL_UnlockMutex(mtx);
  }
}

// DOWNSCALES BY AREA AVERAGE. Each destination pixel is the average of ALL the
// source pixels that fall in its cell, weighted by alpha (so a transparent
// border does not get a dark fringe).
//
// It exists because SDL_BlitScaled does NOT average neighbors, contrary to what
// the comment that used to be here said: SDL_UpperBlitScaled takes the path
// with SDL_ScaleModeNearest (SDL_surface.c, checked in 2.32.10), and nearest
// neighbor DISCARDS whole columns and rows. A 1920 backdrop going to the 1280
// ceiling lost one column in every three and came out jagged; the GPU stretched
// it back with GL_LINEAR, and the result was jagged AND blurry — the "washed
// out, low quality" of #54. On posters (342 or 500 down to 212), the same.
//
// The format conversion is done PER STRIP of rows, and not on the whole image:
// the full-size intermediate copy was what blew the Tizen 256 MiB heap with
// 3840x2160 backdrops (33 MB each). Here the peak is the source plus a strip of
// a few rows.
// DOWNSCALE UP TO 2x BY BILINEAR, in fixed point, directly on ABGR8888.
//
// MEASURED on the C9 on 19/09: the area average (below) took 1.212 ms to bring
// 2560x1440 down to 1920x1080 — 330 ns per source pixel, with 64-bit
// accumulators on a 32-bit ARM — and 100 to 190 ms for 960x540 -> 544. With
// scaled decoding (fast_jpeg.c) almost every reduction became less than 2x,
// and in that range four samples per OUTPUT pixel give the same result to the
// eye and cost a fraction: that is 2 million output pixels at ~30 cycles
// instead of 3,7 million source pixels at 360. The area average remains the
// path for larger ratios (big PNG, webp), where bilinear would skip pixels and
// alias.
static SDL_Surface *reduceBilinear(SDL_Surface *src, int lw, int lh) {
  SDL_Surface *conv = NULL, *dst;
  const unsigned char *sp; int spitch, sw = src->w, sh = src->h;
  unsigned fx, fy, ox, oy;
  if (src->format->format != SDL_PIXELFORMAT_ABGR8888) {
    conv = SDL_ConvertSurfaceFormat(src, SDL_PIXELFORMAT_ABGR8888, 0);
    if (!conv) return NULL;
    src = conv;
  }
  dst = nv_surface(0, lw, lh, 32, SDL_PIXELFORMAT_ABGR8888);
  if (!dst) { if (conv) SDL_FreeSurface(conv); return NULL; }
  if (SDL_MUSTLOCK(src)) SDL_LockSurface(src);
  sp = src->pixels; spitch = src->pitch;
  // Step in 16.16; the sample lands on the CENTER of the output pixel mapped
  // into the source (the -0.5 on both sides), as bilinear requires.
  fx = (unsigned)(((unsigned long long)sw << 16) / (unsigned)lw);
  fy = (unsigned)(((unsigned long long)sh << 16) / (unsigned)lh);
  for (oy = 0; oy < (unsigned)lh; oy++) {
    unsigned char *out = (unsigned char *)dst->pixels + (size_t)oy * (size_t)dst->pitch;
    long long syf = (long long)oy * fy + (fy >> 1) - 32768; if (syf < 0) syf = 0;
    unsigned sy = (unsigned)(syf >> 16), wy = (unsigned)(syf & 0xFFFF) >> 8;
    unsigned sy1 = sy + 1 < (unsigned)sh ? sy + 1 : sy;
    const unsigned char *r0 = sp + (size_t)sy * (size_t)spitch, *r1 = sp + (size_t)sy1 * (size_t)spitch;
    for (ox = 0; ox < (unsigned)lw; ox++) {
      long long sxf = (long long)ox * fx + (fx >> 1) - 32768; if (sxf < 0) sxf = 0;
      unsigned sx = (unsigned)(sxf >> 16), wx = (unsigned)(sxf & 0xFFFF) >> 8;
      unsigned sx1 = sx + 1 < (unsigned)sw ? sx + 1 : sx;
      const unsigned char *a = r0 + sx * 4, *b = r0 + sx1 * 4, *c = r1 + sx * 4, *d = r1 + sx1 * 4;
      unsigned w00 = (256 - wx) * (256 - wy), w10 = wx * (256 - wy), w01 = (256 - wx) * wy, w11 = wx * wy;
      unsigned k;
      for (k = 0; k < 4; k++)
        out[ox * 4 + k] = (unsigned char)((a[k] * w00 + b[k] * w10 + c[k] * w01 + d[k] * w11 + 32768) >> 16);
    }
  }
  if (SDL_MUSTLOCK(src)) SDL_UnlockSurface(src);
  if (conv) SDL_FreeSurface(conv);
  return dst;
}

SDL_Surface *tex_reduce(SDL_Surface *src, int lw, int lh) {
  SDL_Surface *dst;
  int sw = src->w, sh = src->h;
  if (lw <= 0 || lh <= 0 || sw <= 0 || sh <= 0) return NULL;
  if (sw <= 2 * lw && sh <= 2 * lh && !SDL_ISPIXELFORMAT_INDEXED(src->format->format))
    return reduceBilinear(src, lw, lh);
  if (SDL_ISPIXELFORMAT_INDEXED(src->format->format)) {
    // SDL_ConvertPixels does not carry the palette. An indexed image is a small PNG
    // (logo); converting it whole here costs nothing.
    SDL_Surface *c = SDL_ConvertSurfaceFormat(src, SDL_PIXELFORMAT_ABGR8888, 0);
    if (!c) return NULL;
    dst = tex_reduce(c, lw, lh);
    SDL_FreeSurface(c);
    return dst;
  }
  dst = nv_surface(0, lw, lh, 32, SDL_PIXELFORMAT_ABGR8888);
  if (!dst) return NULL;
  // FRACTIONAL COVERAGE, in weights from 0 to 256. With a ratio of 1,5
  // (1920 -> 1280) a whole cell of pixels would give 1 source pixel in a
  // quarter of the cells — and those would come out with no averaging at all.
  // The source pixel that the cell cuts in half enters with half the weight,
  // and then every destination pixel is a real average.
  //
  // Horizontal pass in 32 bits per source row (255*255*256 per pixel, times the
  // cell width — fits cells up to ~65 pixels); vertical pass in 64 bits,
  // because it sums rows that were already summed times another weight.
  int trackH = sh / lh + 3;
  size_t trackPitch = (size_t)sw * 4;
  unsigned char *track = (unsigned char *)malloc(trackPitch * (size_t)trackH);
  unsigned *lin = (unsigned *)malloc(sizeof(unsigned) * (size_t)lw * 5);
  unsigned long long *acc =
      (unsigned long long *)malloc(sizeof(unsigned long long) * (size_t)lw * 5);
  // Per destination column: x0, x1 (exclusive), weight of the first, weight of the last.
  int *cx = (int *)malloc(sizeof(int) * (size_t)lw * 4);
  if (!track || !lin || !acc || !cx) {
    free(track); free(lin); free(acc); free(cx);
    SDL_FreeSurface(dst);
    return NULL;
  }
  int ox, oy;
  for (ox = 0; ox < lw; ox++) {
    double ini = (double)ox * sw / lw, end_pos = (double)(ox + 1) * sw / lw;
    int x0 = (int)ini, x1 = (int)(end_pos + 0.999999);
    if (x1 <= x0) x1 = x0 + 1;
    if (x1 > sw) x1 = sw;
    double p0 = ((x0 + 1 < end_pos ? x0 + 1 : end_pos) - ini);
    double p1 = (end_pos - (x1 - 1 > ini ? x1 - 1 : ini));
    if (x1 - x0 == 1) p0 = p1 = end_pos - ini;
    cx[ox * 4] = x0; cx[ox * 4 + 1] = x1;
    cx[ox * 4 + 2] = (int)(p0 * 256.0 + 0.5);
    cx[ox * 4 + 3] = (int)(p1 * 256.0 + 0.5);
  }
  int needsLock = SDL_MUSTLOCK(src);
  if (needsLock) SDL_LockSurface(src);
  for (oy = 0; oy < lh; oy++) {
    double ini = (double)oy * sh / lh, end_pos = (double)(oy + 1) * sh / lh;
    int y0 = (int)ini, y1 = (int)(end_pos + 0.999999);
    if (y1 <= y0) y1 = y0 + 1;
    if (y1 > sh) y1 = sh;
    int n = y1 - y0, yy;
    if (n > trackH) n = trackH;
    SDL_ConvertPixels(sw, n, src->format->format,
                      (const unsigned char *)src->pixels + (size_t)y0 * src->pitch,
                      src->pitch, SDL_PIXELFORMAT_ABGR8888, track, (int)trackPitch);
    memset(acc, 0, sizeof(unsigned long long) * (size_t)lw * 5);
    for (yy = 0; yy < n; yy++) {
      const unsigned char *ln = track + (size_t)yy * trackPitch;
      int y = y0 + yy;
      double py = (y + 1 < end_pos ? y + 1 : end_pos) - (y > ini ? y : ini);
      unsigned wy = (unsigned)(py * 256.0 + 0.5);
      if (!wy) continue;
      for (ox = 0; ox < lw; ox++) {
        unsigned *a = lin + ox * 5;
        int x, x0 = cx[ox * 4], x1 = cx[ox * 4 + 1];
        a[0] = a[1] = a[2] = a[3] = a[4] = 0;
        for (x = x0; x < x1; x++) {
          const unsigned char *q = ln + (size_t)x * 4;   // ABGR8888: R,G,B,A
          unsigned w = x == x0 ? (unsigned)cx[ox * 4 + 2]
                     : x == x1 - 1 ? (unsigned)cx[ox * 4 + 3] : 256u;
          unsigned al = q[3] * w;
          a[0] += q[0] * al; a[1] += q[1] * al; a[2] += q[2] * al;
          a[3] += al; a[4] += w;
        }
      }
      for (ox = 0; ox < lw * 5; ox++) acc[ox] += (unsigned long long)lin[ox] * wy;
    }
    unsigned char *out = (unsigned char *)dst->pixels + (size_t)oy * dst->pitch;
    for (ox = 0; ox < lw; ox++) {
      const unsigned long long *a = acc + ox * 5;
      unsigned char *q = out + (size_t)ox * 4;
      if (a[3] > 0) {
        q[0] = (unsigned char)((a[0] + a[3] / 2) / a[3]);
        q[1] = (unsigned char)((a[1] + a[3] / 2) / a[3]);
        q[2] = (unsigned char)((a[2] + a[3] / 2) / a[3]);
        q[3] = (unsigned char)((a[3] + a[4] / 2) / a[4]);
      } else {
        q[0] = q[1] = q[2] = q[3] = 0;
      }
    }
  }
  if (needsLock) SDL_UnlockSurface(src);
  free(track); free(lin); free(acc); free(cx);
  return dst;
}

static int threadDecode(void *arg) {
  (void)arg;
  // LOW PRIORITY, and this is not a detail.
  //
  // Measured: during navigation the worst frame pinned at 42 ms and the janks
  // coincided EXACTLY with `pend>0` — that is, with this thread working. It
  // decodes JPEG and shrinks the image with SDL_BlitScaled, all on the CPU, and
  // this TV has four weak cores: with equal priority, it steals the frame from
  // the draw thread. Art that shows up an instant later nobody notices; the
  // hitch, they do.
  // NORMAL and not LOW since 19/09, MEASURED EXPERIMENT: with LOW (nice 19) the
  // thread got ~1,5% of the CFS weight against the draw thread and the network
  // ones, and a 1920 JPEG took 250 ms to read on a CPU that decodes it in ~80.
  // The jank that justified LOW came from the FULL decode + area average; with
  // scaled decoding and bilinear the work per art dropped 5x, and the TV has
  // four cores. If the worst frame goes back to 40 ms with pend>0, LOW comes
  // back.
  SDL_SetThreadPriority(SDL_THREAD_PRIORITY_NORMAL);
  for (;;) {
    SDL_LockMutex(mtx);
    while (running && decIni == decEnd) SDL_CondWait(condDec, mtx);
    if (!running) { SDL_UnlockMutex(mtx); return 0; }
    int idx = removeQueue(queueDec, &decIni, decEnd);
    // The marker also covers the decode in progress. Clearing it here opens a
    // window in which the draw code sees PENDING and enqueues the same item
    // again, while this thread is still reading/shrinking the pixels.
    SDL_CondSignal(condFree);   // made room: releases a network thread that is waiting
    if (items[idx].state != PENDING || requestStale(&items[idx])) {
      if (items[idx].state == PENDING) giveup(idx);
      items[idx].inQueueDec = 0;
      SDL_UnlockMutex(mtx);
      continue;
    }
    char path_str[512];
    int limit;
    Uint32 queueEm = 0, queueWait = 0;
    int localDirect = 0;
    strncpy(path_str, items[idx].path_str, sizeof path_str - 1);
    path_str[sizeof path_str - 1] = 0;
    char urlOrig[512];
    strncpy(urlOrig, path_str, sizeof urlOrig - 1);
    urlOrig[sizeof urlOrig - 1] = 0;
    // Copied UNDER THE MUTEX: the item can be promoted to hero while this thread
    // decodes, and reading the field afterwards would be an unlocked read.
    limit = items[idx].limit > 0 ? items[idx].limit : NV_TEX_LARG_MAX;
    // Vivid color (live_color.h) only for FULL-SCREEN art: it is what the hero,
    // detail and player ask for (tex_get_hero), and only it decides the color.
    // A row poster would pass through here by the hundreds and push the art that
    // matters out of the 256 ring.
    int heroRequest = ehHero(&items[idx]);
    queueEm = items[idx].queueDecEm;
    items[idx].queueDecEm = 0;
    localDirect = items[idx].localDirect;
    int limSize = localDirect ? 0 : items[idx].limitSize;
    // THE BYTES LEAVE THE ITEM HERE, under the mutex, and become this thread's.
    unsigned char *raw = items[idx].raw;
    long nRaw = items[idx].nRaw;
    int daMemory = raw != NULL;
#ifdef __EMSCRIPTEN__
    int variantCache = items[idx].variantCache;
    char urlCache[512];
    snprintf(urlCache, sizeof urlCache, "%s", items[idx].urlCache);
#endif
    items[idx].raw = NULL; items[idx].nRaw = 0;
    items[idx].urlCache[0] = 0;
    SDL_UnlockMutex(mtx);
    if (queueEm) {
      queueWait = SDL_GetTicks() - queueEm;
      if (queueWait >= NV_TEX_TRACE_MS)
        printf("[tex-trace] decode-queue hash=%08lx wait=%u kind=%s limit=%d\n",
               hashPath(urlOrig), (unsigned)queueWait,
               localDirect ? "local" : "remote", limit);
    }
#ifdef NV_TEX_TEST_AFTER_POP
    NV_TEX_TEST_AFTER_POP();
#endif

    Uint32 t0 = SDL_GetTicks(), tLoad;
    int srcW = 0, srcH = 0;
    SDL_Surface *raw_f = NULL;
    SDL_Surface *conv = NULL;
    if (raw) {
      raw_f = jpeg_fast_load_mem(raw, (size_t)nRaw, limit, &srcW, &srcH);
#ifndef __EMSCRIPTEN__
      // On the LG _mem only does JPEG; PNG through SDL_image and WebP through the
      // system libwebp, in the same order as the by-file path below.
      if (!raw_f) {
        SDL_RWops *rw = SDL_RWFromConstMem(raw, (int)nRaw);
        srcW = srcH = 0;
        raw_f = rw ? IMG_Load_RW(rw, 1) : NULL;
      }
      if (!raw_f) raw_f = webp_load_larg_mem(raw, (size_t)nRaw, limit, &srcW, &srcH);
#endif
      free(raw);
    } else
    {
    // The download ALREADY HAPPENED on the network thread; here ensureLocal only
    // translates the URL into the cache path, without touching the network.
    // With a variant (limitSize), the file on disk is the variant's.
    { char local[600], right[600];
      const char *source2 = path_str;
      if (limSize > 0 && art_size_url(path_str, limSize, right, sizeof right)) source2 = right;
      if (ensureLocal(source2, local, sizeof local, NULL, NULL))
        snprintf(path_str, sizeof path_str, "%s", local);
    }
    // JPEG COMES OUT OF THE DECODER ALREADY SHRUNK (fast_jpeg.h): 1/2, 1/4 or 1/8
    // inside the DCT, which covers the request. srcW/srcH keep the size of the
    // FILE — it is what `sourceW` stores to decide promotion — and not that of
    // what came out. NULL falls back to the usual IMG_Load.
    raw_f = jpeg_fast_load(path_str, limit, &srcW, &srcH);
    if (!raw_f) { srcW = srcH = 0; raw_f = IMG_Load(path_str); }
    // This TV's SDL2_image does not read WebP; the system libwebp does (webp.c),
    // and already shrinks to the limit — Xperience backgrounds are 3840x2160.
    if (!raw_f) raw_f = webp_load_larg(path_str, limit, &srcW, &srcH);
    }
    tLoad = SDL_GetTicks();
    if (raw_f && !srcW) { srcW = raw_f->w; srcH = raw_f->h; }
    if (raw_f) {
      // SHRINKS DIRECTLY FROM THE RAW when it is bigger than the ceiling, instead of
      // converting at full size and only then shrinking.
      //
      // WHY THIS MATTERS, measured on the Samsung TV: the old path kept `bruta`
      // and `conv` ALIVE AT THE SAME TIME, both at full size. A 3840x2160
      // backdrop in ABGR8888 costs 33 MB, so the peak was 66 MB per image — and
      // with NV_TEX_THREADS equal to 2, 132 MB of peak just in decoding, on top of
      // ~60 MB of steady use. On a FIXED 256 MiB heap (the TV agrees to reserve,
      // but refuses to grow afterwards) it ended in "Cannot enlarge memory
      // arrays to size 295014400 bytes (OOM)" with the home screen already
      // drawn and at 38 fps.
      //
      // tex_reduce CONVERTS THE FORMAT per strip of rows while shrinking, so
      // the full-size intermediate copy never needs to exist: the destination
      // is born 640 wide and in the final format. The peak drops from 2x to 1x
      // the size of the source.
      if (raw_f->w > limit) {
        int lw = limit;
        int lh = raw_f->h * lw / raw_f->w;
        // Area average, not SDL_BlitScaled: see tex_reduce.
        conv = tex_reduce(raw_f, lw, lh > 0 ? lh : 1);
      }
      // Source already small, or the shrunk surface cannot be created: the
      // old path still applies.
      // The Emscripten PNG/WebP bridge already builds the surface in the final
      // ABGR8888 format. Do not convert again: besides being an unnecessary
      // copy, SDL_ConvertSurfaceFormat is a sensitive alpha boundary in the old
      // SDLs of the Tizen target. The upload below reads exactly those four
      // bytes (R,G,B,A), and the mask comes from the surface's own format.
      // For any decoder that delivers another format, we keep the normal
      // conversion.
      if (!conv && raw_f && raw_f->format &&
          raw_f->format->format == SDL_PIXELFORMAT_ABGR8888) {
        conv = raw_f;
        raw_f = NULL;
      }
      if (!conv && raw_f) conv = SDL_ConvertSurfaceFormat(raw_f, SDL_PIXELFORMAT_ABGR8888, 0);
      if (raw_f) SDL_FreeSurface(raw_f);
    }
#ifdef __EMSCRIPTEN__
    // THE CACHE FILE DIES HERE, on the Tizen target and only on it.
    //
    // MEASURED ON THE TV: 99 MB of cache-disco just from opening lists. It is
    // RAM — the Emscripten "disk" is MEMFS —, nothing was ever deleted, and
    // this consumption did not show up in any counter: [mem] measures the
    // malloc heap and the textures total measures the GPU. Added to the FIXED
    // 256 MiB heap, it is what makes the app stutter and freeze after some
    // navigation.
    //
    // The disk cache exists so the same art is not downloaded again when the
    // texture is evicted. Here it DOES NOT NEED TO EXIST: the download goes
    // through the browser's own HTTP stack, which already keeps a REAL DISK
    // cache, with its own quota and its own eviction, outside our budget.
    // Keeping the file in MEMFS was duplicating Chromium's cache inside our RAM.
    //
    // The file is still the meeting point between the network thread and the
    // decode one — it just stops outliving it. Art requested again after
    // eviction is downloaded again, and that trip is cheap because the browser
    // serves it from its cache.
    //
    // Only on Emscripten: on the LG the cache is a real disk and deleting there
    // would be trading a local read for the network.
    // DELETE ONLY WHEN IT GOES OVER THE CEILING, and not always.
    //
    // The previous version deleted the file after EVERY decode, and that was a
    // REGRESSION: the disk cache exists precisely so art is not downloaded again
    // when the texture is evicted, and without it every eviction became a new
    // download. With the 2 s/10 s/60 s backoff on failure, the art disappeared
    // for a long time — the owner saw the home screen loading "really nice and
    // fast" in v10 and broken afterwards. Trading 200 MB of RAM for art that
    // does not show up is not a good trade.
    //
    // The real defect was never keeping: it was keeping with NO CEILING. Now it
    // keeps up to NV_CACHE_DISK_MAX and, past that, prunes the OLDEST until it
    // fits again — the freshly downloaded one, which is what is on screen, is
    // precisely what stays. The previous policy discarded it; see the note in
    // pruneCacheDisk.
    if (conv && cacheDiskBytes > NV_CACHE_DISK_MAX) pruneCacheDisk();
#endif
    // WIDTH CEILING. Before, the art came from the package already shrunk; now it
    // comes from the network at whatever size the server has, and a 1920
    // backdrop costs 8 MB DECODED — half a dozen of them blow the budget and the
    // cache starts evicting and downgrading in circles, which shows up as an fps
    // drop and 100 ms frames. Shrinking here applies to any source, present or
    // future.
    if (conv && conv->w > limit) {
      int lw = limit;
      int lh = conv->h * lw / conv->w;
      SDL_Surface *smaller = tex_reduce(conv, lw, lh > 0 ? lh : 1);
      if (smaller) {
        SDL_FreeSurface(conv);
        conv = smaller;
      }
    }

    // WHERE SHARPNESS COMES FROM, when someone complains the art is blurry.
    //
    // Three numbers and a URL per decode: the source the server sent, the
    // ceiling the request imposed and the size that became a texture. Without
    // them, "the art is pixelated" has three possible explanations (small URL,
    // low ceiling, or the promotion that did not happen) and no measurement to
    // tell them apart. Behind an environment variable because it is hundreds of
    // lines per session.
    // A SLOW DECODE ALWAYS SHOWS UP, with no environment variable. 250 ms on a
    // low-priority thread is already art that the person waits for; and it is
    // the only number that separates "the internet is slow" from "this image has
    // too many pixels for this core". Without it, the answer to "why is the art
    // slow" is opinion.
    { Uint32 dt = SDL_GetTicks() - t0;
      if (conv && dt >= 250) {
        // In two parts: reading the file (IMG_Load) and shrinking (tex_reduce +
        // conversion). It is what separates "libjpeg is slow" from "the area
        // average is slow" — two answers with opposite fixes.
        printf("[tex] slow decode: %u ms (read %u, reduce %u) for %dx%d (got %dx%d) %s\n",
               (unsigned)dt, (unsigned)(tLoad - t0), (unsigned)(SDL_GetTicks() - tLoad),
               srcW, srcH, conv->w, conv->h, urlOrig);
        if (limSize > 0) printf("[tex] (size variant, cap %d)\n", limSize);
        printf("[tex-trace] decode hash=%08lx kind=%s queue=%u total=%u load=%u reduce=%u src=%dx%d out=%dx%d\n",
               hashPath(urlOrig), localDirect ? "local" : "remote",
               (unsigned)queueWait, (unsigned)dt, (unsigned)(tLoad - t0),
               (unsigned)(SDL_GetTicks() - tLoad), srcW, srcH, conv->w, conv->h);
        fflush(stdout);
      } }
    if (getenv("NUVIO_TEX_LOG") && conv)
      printf("[tex-sharpness] source=%dx%d cap=%d final=%dx%d %s\n",
             srcW, srcH, limit, conv->w, conv->h, urlOrig);

    // LUMINANCE MEASUREMENT, here and not in the draw code: this thread already
    // has the pixels at hand and runs at low priority. A sample every 4th pixel
    // on both axes — 1/16 of the pixels is enough to say whether art is dark,
    // and the full calculation on a 700x271 logo would be work with no return.
    int lumMedia = -1, chromaMedia = 0, deviation1 = 0;
    int colorR = -1, colorG = 0, colorB = 0;
    if (conv && conv->format->BytesPerPixel == 4) {
      const unsigned char *px = (const unsigned char *)conv->pixels;
      long sum = 0, sumC = 0, n = 0;
      double sum2 = 0.0;
      int yy, xx;
      for (yy = 0; yy < conv->h; yy += 4) {
        const unsigned char *ln = px + (size_t)yy * conv->pitch;
        for (xx = 0; xx < conv->w; xx += 4) {
          const unsigned char *q = ln + (size_t)xx * 4;   // ABGR8888: R,G,B,A
          if (q[3] < 200) continue;                       // only what is opaque
          { int lu = (q[0] * 299 + q[1] * 587 + q[2] * 114) / 1000;
            sum += lu; sum2 += (double)lu * (double)lu; }
          { int mx = q[0] > q[1] ? q[0] : q[1]; if (q[2] > mx) mx = q[2];
            int mn = q[0] < q[1] ? q[0] : q[1]; if (q[2] < mn) mn = q[2];
            sumC += mx - mn; }
          n++;
        }
      }
      if (n > 0) {
        double m = (double)sum / (double)n, v = sum2 / (double)n - m * m;
        lumMedia = (int)(sum / n); chromaMedia = (int)(sumC / n);
        deviation1 = (int)(v > 0.0 ? sqrt(v) : 0.0) + 1;
      }
      // BACKGROUND COLOR: the average of the image BORDER (a 1 px frame on each
      // side). A logo with its own background (Disney+'s gray square) has an
      // opaque border of a single color; a cut-out logo has a transparent border
      // and then there is NO background to copy — whoever draws uses its own
      // tile. It exists so the guide paints the focused card with the color
      // behind the logo, and not with the average of the brand (which on a
      // black-and-white logo gives a gray that belongs to nobody).
      { long br = 0, bg = 0, bb = 0, bn = 0, bt = 0;
        int W = conv->w, H = conv->h;
        for (xx = 0; xx < W; xx += 2) {
          const unsigned char *q0 = px + (size_t)xx * 4;
          const unsigned char *q1 = px + (size_t)(H - 1) * conv->pitch + (size_t)xx * 4;
          bt += 2;
          if (q0[3] >= 200) { br += q0[0]; bg += q0[1]; bb += q0[2]; bn++; }
          if (q1[3] >= 200) { br += q1[0]; bg += q1[1]; bb += q1[2]; bn++; }
        }
        for (yy = 0; yy < H; yy += 2) {
          const unsigned char *q0 = px + (size_t)yy * conv->pitch;
          const unsigned char *q1 = q0 + (size_t)(W - 1) * 4;
          bt += 2;
          if (q0[3] >= 200) { br += q0[0]; bg += q0[1]; bb += q0[2]; bn++; }
          if (q1[3] >= 200) { br += q1[0]; bg += q1[1]; bb += q1[2]; bn++; }
        }
        if (bt > 0 && bn * 10 >= bt * 8) { colorR = (int)(br / bn); colorG = (int)(bg / bn); colorB = (int)(bb / bn); }
        else colorR = -2; }
    }

    // VIVID COLOR: the palette comes from HERE, from the pixels this thread
    // already has — no readback from the GPU, no extra decode. live_color_extract
    // samples a 32x18 grid (576 points) and allocates nothing. The cost goes to
    // the log ONCE, on the first art, so the C9 measurement exists without
    // flooding the log. It runs on EVERY art (~15 us), but only RECORDS
    // full-screen art, art with transparency (logo) and avatars. Profile
    // selection uses the avatar's real color for the gradient; row posters do
    // not take up the palette ring.
    if (conv && conv->format->BytesPerPixel == 4) {
      static int measured;
      LiveColorPalette pal;
      Uint64 c0 = SDL_GetPerformanceCounter();
      live_color_extract((const unsigned char *)conv->pixels, conv->w, conv->h,
                      conv->pitch, &pal);
      if (!measured) {
        measured = 1;
        printf("[color] extraction: %.0f us (%dx%d, %s)\n",
               (double)(SDL_GetPerformanceCounter() - c0) * 1e6 /
                 (double)SDL_GetPerformanceFrequency(),
               conv->w, conv->h, pal.ok ? "with color" : "no color");
        fflush(stdout);
      }
      if (heroRequest || pal.transparent ||
          strstr(urlOrig,"avatar")) live_color_annotate(urlOrig, &pal);
    }

    // THE FAILURE MUST SHOW UP. Without a log, an image that never decodes becomes
    // a silent loop: the draw code asks every frame, the thread tries every
    // frame, and the only symptom is "this card has no art". That is how
    // metahub's WEBP went unnoticed.
    int failed = 0;
    SDL_LockMutex(mtx);
    // IS THE SLOT STILL THIS REQUEST'S? (23/09/2026, cards with ANOTHER title's
    // art.) The decode runs without the lock; if the slot was evicted and reused
    // by another path in the meantime, it is PENDING again, but for ANOTHER
    // image — publishing `conv` there put one title's horizontal background on
    // another's poster ("The Boys" with the Slime scene), and the texture stayed
    // in the cache under the wrong name. Same guard as the download
    // (sameRequest): if it is not the same path, the surface goes in the trash.
    if (strcmp(items[idx].path_str, urlOrig)) {
      if (conv) SDL_FreeSurface(conv);
      printf("[tex] decode discarded: the slot became another request (%.60s)\n", urlOrig);
      fflush(stdout);
      SDL_UnlockMutex(mtx);
      continue;
    }
    if (items[idx].state == PENDING && !conv && requestStale(&items[idx])) {
      // The image finished after the card left the screen AND DID NOT DECODE: do not
      // turn it into a failure, another card can reuse the cold slot.
      //
      // BEFORE, THIS ALSO THREW AWAY A FINISHED DECODE, and that was the costly
      // defect. A 3840x2160 still takes 1,6 to 2,0 s on this TV (measured) and
      // the hero wait is 400 ms: the draw code gave up, the ready surface went in
      // the trash and the same art was decoded again when the carousel came back.
      // The log showed each heavy piece of art decoded twice. Whoever already
      // paid for the decode publishes; the LRU evicts later if nobody uses it.
      giveup(idx);
    } else if (items[idx].state == PENDING && !conv && items[idx].tex) {
      // Promotion that did not decode: the small version stays, without FALHOU —
      // FALHOU would return 0 to the draw code and the art would vanish from the
      // screen.
      giveup(idx);
      failed = 1;
    } else if (items[idx].state == PENDING) {
      items[idx].lum = lumMedia;
      items[idx].chroma = chromaMedia;
      items[idx].deviation1 = deviation1;
      items[idx].colorR = colorR; items[idx].colorG = colorG; items[idx].colorB = colorB;
      items[idx].sup = conv;
      if (conv) {
        items[idx].state = DECODED;
        items[idx].queueUploadEm = SDL_GetTicks();
        items[idx].failures = 0;
        // WHAT CAME OUT, and not what was requested: it is this pair that promotion
    // reads.
        items[idx].ceilingUsed = limit;
        items[idx].sourceW = srcW;
        // SMALLER VARIANT: the ceiling it covers, and the source of truth is not
        // known. Without this a w1280 decoded at 1280 would record sourceW=1280
        // and promotion to 1920 would stay blocked; and a w780 downloaded at 704
        // but decoded after the ceiling rose to 1920 would record ceilingUsed=1920.
        if (limSize > 0) {
          if (limSize < limit) items[idx].ceilingUsed = limSize;
          items[idx].sourceW = 0;
        }
      } else {
        // KEEPS the path: it is what identifies the slot on the next lookup and lets
        // us answer "not yet, try later" instead of re-enqueuing. Zeroing the
        // path, as it was, erased the memory of the failure along with it.
        static const Uint32 INDENT[3] = { 2000, 10000, 60000 };
        int k = items[idx].failures;
        items[idx].state = FAILED;
        items[idx].urgent = 0;
        items[idx].failures = k + 1;
        items[idx].tryEm = SDL_GetTicks() + INDENT[k < 3 ? k : 2];
        failed = 1;
      }
    } else if (conv) {
      SDL_FreeSurface(conv);  // slot was reused midway
    }
    // Only now can the item be re-enqueued by a request from a later frame.
    items[idx].inQueueDec = 0;
    SDL_UnlockMutex(mtx);

    if (failed) {
      // THE SIZE AND THE FIRST BYTES, and not just the SDL_image message.
      //
      // "Unsupported image format" is what it answers for anything no reader
      // recognizes, and the possible cases call for different fixes: a 0-byte
      // file (the write did not happen), a short file with a good signature
      // (truncated — the known MEMFS-under-pressure case, see the comment in
      // ensureLocal), or an HTML/JSON signature (the server answered with an
      // error page and status 200). Without these two numbers the three things
      // reach the log identical, and for lack of them this defect has already
      // consumed two wrong hypotheses — webp (metahub delivers jpeg) and
      // progressive jpeg (emcc's SDL_image decodes it).
      long size = -1; unsigned char mag[4] = {0,0,0,0};
      { FILE *g = fopen(path_str, "rb");
        if (g) { fseek(g, 0, SEEK_END); size = ftell(g); rewind(g);
                 if (fread(mag, 1, 4, g) != 4) { }
                 fclose(g); } }
      printf("[tex] decode failed (%s) size=%ld magic=%02x%02x%02x%02x: %.70s\n",
             IMG_GetError(), size, mag[0], mag[1], mag[2], mag[3], path_str);
      // A WHOLE GIF IS NOT A POISONED FILE — IT IS A FILE FOR ANOTHER READER.
      //
      // Issue #49, and the two photos in @rawldon's log close the chain: the
      // Tizen target's SDL_image does not read GIF ("Unsupported image format",
      // magic 47494638 = "GIF8"), this branch DELETED the file, and the one who
      // really uses it is gif.c, which animates the cover through the browser's
      // <img>. With the file deleted, tex_file() goes back to returning NULL,
      // home.c falls back to the still cover, the cache downloads the GIF AGAIN
      // (its cache-disco went 1,2 -> 2,2 -> 3,2 MB, one megabyte per lap), the
      // cover animates for an instant again, the decode fails again and deletes
      // again. It is the "plays for a second, flickers and freezes" of the
      // report — with the 2 s and 10 s backoff of this same cache setting the
      // pace.
      //
      // A GIF with the right signature and a GIF's size is not corrupted: it is
      // just in the wrong reader. It stays on disk (for gif.c) and the item here
      // remains FALHOU, without downloading again.
      { int ehGif = (mag[0] == 'G' && mag[1] == 'I' && mag[2] == 'F' && mag[3] == '8');
        if (!ehGif) {
#ifdef __EMSCRIPTEN__
          /* The decoder is authoritative: signature checks cannot detect a
           * truncated JPEG with a valid SOI. Remove that exact persistent
           * variant so the retry can refill it from HTTP. */
          if (daMemory && urlCache[0]) art_cache_invalidate(urlCache, variantCache);
#else
          /* Bytes from memory that the decoder rejected: a copy of them may still be
           * in the write queue; don't let it become a poisoned file. */
          if (daMemory) {
            char local[600];
            nameOfCache(urlOrig, local, sizeof local);
            cancelRecording(local);
            if (remove(local) == 0) { art_cache_native_index_remove(local); publishDiskNative(); }
          }
#endif
          // DELETES the file that does not decode. It can only have reached the
          // cache corrupted — the signature was checked at download —, and
          // keeping it means this art will NEVER load again, not even after
          // the problem that truncated it goes away. Deleting it, the next
          // request downloads again. Only deletes what is in OUR cache.
          // SUBTRACTS FROM THE COUNTER. Without this each failed decode left
          // phantom bytes in cacheDiskBytes until the next launch, and the log
          // has recorded runs of 91-93 failures in one navigation — ~48 MB of
          // them is enough for pruning to start deleting everything and never
          // be satisfied, leaving the cache empty for good.
          if (noCache(path_str)) {
#ifdef __EMSCRIPTEN__
            long sizeAnt = 0;
            FILE *g = fopen(path_str, "rb");
            if (g) { fseek(g, 0, SEEK_END); sizeAnt = ftell(g); fclose(g); }
            if (remove(path_str) == 0) {
              cacheDiskBytes -= sizeAnt;
              if (cacheDiskBytes < 0) cacheDiskBytes = 0;
              publishCacheDisk();
            }
#else
            if (remove(path_str) == 0) { art_cache_native_index_remove(path_str); publishDiskNative(); }
#endif
          }
        } else {
          printf("[tex] it's a GIF: stays on disk for gif.c, no new download\n");
        }
        fflush(stdout); }
    }
  }
}

// DEVICE TOTAL RAM, in MB. On the LG TV it comes from /proc/meminfo. On Tizen
// there is no /proc: it comes from navigator.deviceMemory, which the browser
// rounds to 0,25/0,5/1/2/4/8 GB and which not every Chromium exposes — without
// it, 0, and the budget stays at the layout.h default (96 MB), which is what it
// always was.
static long memTotalMB(void) {
#ifdef __EMSCRIPTEN__
  double gb = EM_ASM_DOUBLE({
    try {
      var m = (typeof navigator !== 'undefined') ? navigator.deviceMemory : 0;
      return (typeof m === 'number' && m > 0) ? m : 0;
    } catch (e) { return 0; }
  });
  return (long)(gb * 1024.0 + 0.5);
#else
  FILE *f = fopen("/proc/meminfo", "r");
  char line[128];
  long kb = 0;
  if (!f) return 0;
  while (fgets(line, sizeof line, f))
    if (sscanf(line, "MemTotal: %ld kB", &kb) == 1) break;
  fclose(f);
  return kb / 1024;
#endif
}

// THE BUDGET IS DECIDED AT STARTUP, BY THE TV'S RAM — and not by one build
// for each model.
//
// A single band does not fit all: the C9 (2,2 GB) is comfortable at 128 MB and
// a 2016 webOS 3 (1 to 1,5 GB) does not have that room; a TV with 3 GB or more
// holds double without feeling it. Three IPKs would be three packages to
// maintain and the person having to know how much RAM their TV has. MemTotal
// already says.
//
//   < 800 MB   48 MB    2016 webOS 3: one report of 624 MB TOTAL, ~300 MB
//                       free (README, webOS 3 section). GUESS from the RAM
//                       size, not measured: there is no such device here. The
//                       `rss=` and `tela=` of the FPS report confirm or correct.
//   < 1,2 GB   64 MB    1 GB webOS 3/4, same guess
//   < 2 GB     96 MB    smaller webOS 4/5
//   < 3 GB    128 MB    C9: measured, home uses 44-50 MB hot, RSS 255-278
//   >= 3 GB   192 MB    C1/C2/C3 and newer
//
// ON TIZEN the table is different and shorter, because the number measures
// something else: navigator.deviceMemory is the device RAM as seen by the
// browser, and the textures live in the GPU process, outside the wasm's fixed
// 256 MiB heap. Without a Samsung here, the steps are a conservative GUESS: <=
// 1 GB -> 64, 2 GB -> 96 (what it was), >= 4 GB -> 128. Without deviceMemory
// -> 96. There is no `rss=` there; [mem] and the log panel (red key) are what
// confirm it.
//
// Two doors on top of the table:
//   NV_TEX_MB_FIXED   compile-time -D: it is the "high cache" build
//                    (tools/arm.sh --alto-cache, 300 MB) for those with a TV
//                    with lots of RAM who want the whole cache of a resident
//                    session.
//   NUVIO_TEX_MB     environment variable, to measure a number on a TV without
//                    recompiling. Valid between 16 and 1024.
//
// Tizen stays at the NV_TEX_BUDGET_MB of layout.h: there the heap is fixed
// at 256 MiB and the browser's MemTotal says nothing about it.
static int  orcMB = 0;        // what was decided, for tex_budget_info
static int  orcFixed = 0;      // 1 = NV_TEX_MB_FIXED, 2 = NUVIO_TEX_MB, 3 = Ajustes
static int  orcAuto = 0;      // what budgetMB decided, to go back to it
static int budgetMB(void) {
  long mem = memTotalMB();
  int mb;
  const char *because;
#ifdef NV_TEX_MB_FIXED
  mb = NV_TEX_MB_FIXED; because = "NV_TEX_MB_FIXO"; orcFixed = 1;
#  ifdef __EMSCRIPTEN__
  // THE FIXED CEILING DOES NOT APPLY ON TIZEN, and this limit exists by
  // MEASUREMENT.
  //
  // 17/09, QN85Q70AAGXZD (2 GB): the big-cache variant asks for 300 MB and came
  // out SLOWER than the normal 96 MB one. Same art, same output — the 1920x1080
  // metahub background reduced to 1280x720 took 1481 ms on the normal one and
  // 3575 ms on the 300 MB one. The worst frame went from 465 ms to 1475 ms.
  //
  // IT IS NOT EVICTION: with 300 MB the eviction counter stays at ZERO the whole
  // session, while the normal one evicts (180, 68, 48...). AND IT IS NOT THE
  // HEAP: the [mem] of both shows malloc at 22-31 MiB with 32-40 MiB free inside
  // the 256 MiB. The mechanism I have NOT PROVEN — what is proven is that the
  // bigger number makes it worse, and that nobody has measured a bigger number
  // that helps on this TV.
  //
  // On the LG the fixed ceiling still applies: there it is 2,2 GB of native RAM
  // and the measurement went in its favor. Here the texture lives in the
  // browser's GPU process, inside the same 2 GB the whole TV uses, and 300 MB
  // is a guess.
  //
  // The limit is the very value the automatic rule would pick: anyone who
  // passes a high -DNV_TEX_MB_FIXO on the Tizen target falls to it and the log
  // says why.
  { int aut = ptv_tex_auto_mb(PTV_TIZEN, mem);
    if (mb > aut) {
      printf("[tex] NV_TEX_MB_FIXO=%d ignored on Tizen: %d MB is what the TV "
             "supports (measured: a bigger cap decodes slower)\n", mb, aut);
      mb = aut; because = "NV_TEX_MB_FIXO > teto Tizen"; orcFixed = 0;
    } }
#  else
  // ON THE LG THE FIXED CEILING OBEYS THE RAM (20/09/2026, record 15 of the
  // notices service): a 1350 MB TV (Mali-G31) installed the highcache and got
  // 300 MB of texture — double what the automatic rule gives at 2 GB. The
  // variant's name promises "big cache for a TV with RAM to spare", not "300 on
  // any TV". The ceiling is the same one Settings uses (ceilingAllowedMB): 64
  // below 1,2 GB, 160 below 2 GB, 300 below 3 GB, 512 above.
  { int ceiling = ptv_tex_ceiling_mb(PTV_LG, mem);
    if (mb > ceiling) {
      printf("[tex] NV_TEX_MB_FIXO=%d above what %ld MB of RAM allows: staying at %d MB\n", mb, mem, ceiling);
      mb = ceiling; because = "NV_TEX_MB_FIXO limitado pela RAM";
    } }
#  endif
#else
  // The ladder lives in tv_profile.c (ptv_tex_auto_mb), next to the other
  // per-device defaults; the steps and the numbers are the ones that were here.
  mb = ptv_tex_auto_mb(ptv_platform(), mem);
  because = !mem ? "RAM desconhecida: NV_TEX_ORCAMENTO_MB" : "tv_profile.c (RAM)";
#endif
  { const char *env = getenv("NUVIO_TEX_MB");
    if (env && *env) {
      int v = atoi(env);
      if (v >= 16 && v <= 1024) { mb = v; because = "NUVIO_TEX_MB"; orcFixed = 2; }
    } }
  printf("[tex] texture budget: %d MB (%s; MemTotal=%ld MB)\n", mb, because, mem);
  fflush(stdout);
  orcMB = mb; orcMemTotal = mem; orcAuto = mb;
  return mb;
}

// CEILING CHOSEN IN SETTINGS (settings_tex_mb), applied live. See the note on
// V_TEX_MB in settings.c. `mb` = 0 goes back to what budgetMB decided.
//
// THE LIMIT IS BY RAM, and not by wish: a 1 GB TV with 300 MB of textures
// trades eviction for OOM, and OOM on webOS is the app vanishing without any
// card. The permitted ceiling follows the same ladder as budgetMB, one step
// above the automatic: < 1,2 GB -> 96, < 2 GB -> 160, < 3 GB -> 300 (the only
// high value MEASURED, on the 2,2 GB C9), >= 3 GB -> 512 (C1/C2/C3: guess by
// RAM, no device here — the `rss=` of the FPS report is what confirms). On
// Tizen the ceiling is the automatic one itself (measured: more is slower, see
// above).
static int ceilingAllowedMB(void) {
  return ptv_tex_ceiling_mb(ptv_platform(), orcMemTotal);
}
void tex_set_budget_mb(int mb) {
  int ceiling = ceilingAllowedMB(), applied;
  if (!mtx) return;
  if (mb <= 0) { applied = orcAuto; }
  else {
    applied = mb > ceiling ? ceiling : mb;
    if (mb > ceiling)
      printf("[tex] %d MB cap requested in Settings; this TV supports %d MB (RAM %ld MB)\n", mb, ceiling, orcMemTotal);
  }
  SDL_LockMutex(mtx);
  { float e = scaleBuf > 0.1f ? scaleBuf : 1.0f;
    budget = (long)(applied * e * e) * 1024L * 1024L; }
  // Slots only GROW live: shrinking with items beyond the new nMax would leave
  // live textures out of the LRU's reach. The absolute ceiling still applies.
  { int byBytes = applied * 3 / 2;
    if (byBytes > nMax) nMax = byBytes > MAX_ITEMS_ABS ? MAX_ITEMS_ABS : byBytes; }
  orcMB = applied; orcFixed = mb > 0 ? 3 : (orcFixed == 3 ? 0 : orcFixed);
  SDL_UnlockMutex(mtx);
  printf("[tex] texture budget: %d MB (%s)\n", applied, mb > 0 ? "chosen in Settings" : "automatic again");
  fflush(stdout);
}

// THE AUTOMATIC BECOMES THE PROFILE APPROVED by the diagnostic. It is not the
// same as choosing in Settings: Settings "Automatico" goes back to THIS value,
// and a number chosen in Settings (orcFixed 3), fixed in the build (1,
// alto-cache) or in the environment (2) still takes precedence — the profile
// only swaps the default underneath.
void tex_set_budget_auto_mb(int mb) {
  int ceiling = ceilingAllowedMB();
  if (!mtx) return;
  if (mb <= 0) mb = ptv_tex_auto_mb(ptv_platform(), orcMemTotal);
  if (mb > ceiling) mb = ceiling;
  if (mb < 16) mb = 16;
  if (orcFixed == 1 || orcFixed == 2) {
    printf("[tex] automatic %d MB profile ignored: budget pinned (%s)\n",
           mb, orcFixed == 1 ? "NV_TEX_MB_FIXO" : "NUVIO_TEX_MB");
    return;
  }
  orcAuto = mb;
  if (orcFixed == 0) tex_set_budget_mb(0);
}

void tex_set_threads_net(int n) {
  if (!mtx) return;
  SDL_LockMutex(mtx);
  if (n < 1) n = 1;
  if (n > NV_TEX_THREADS_NET) n = NV_TEX_THREADS_NET;
  threadsNetActive = n;
  // Whoever was parked and now qualifies wakes up and takes the queue that was
// waiting.
  SDL_CondBroadcast(cond);
  SDL_UnlockMutex(mtx);
  printf("[tex] active network threads: %d of %d\n", n, threadsNetCreated);
  fflush(stdout);
}

int tex_threads_net(void) {
  return threadsNetActive < threadsNetCreated ? threadsNetActive : threadsNetCreated;
}

void tex_set_ceiling_hero(int larg) {
  // The ceiling never goes above what the build decodes for full screen on Tizen
  // with High (1920) nor below the card cut (640).
  if (larg > 1920) larg = 1920;
  ceilingHeroProfile = larg >= 640 ? larg : 0;
  printf("[tex] hero cap: %d px (profile %d)\n", ceilingOfHero(), ceilingHeroProfile);
  fflush(stdout);
}

int tex_ceiling_hero(void) { return ceilingOfHero(); }
int tex_ceiling_hero_profile(void) { return ceilingHeroProfile; }

void tex_retry_failed(void) {
  if (!mtx) return;
  SDL_LockMutex(mtx);
  for (int i = 0; i < nMax; i++) if (items[i].state == FAILED) { items[i].failures = 0; items[i].tryEm = 0; }
  SDL_UnlockMutex(mtx);
}

// Forgets ONE ready art: texture, bytes and the failure record. Only from the
// draw thread (deletes a GL texture). In-flight art stays: the thread would
// write into the slot.
int tex_forget(const char *path_str) {
  int i, ok = 0;
  unsigned long h;
  if (!path_str || !*path_str || !mtx) return 0;
  h = hashPath(path_str);
  SEARCH_MEASURE(i, path_str, h);
  if (i >= 0 && (items[i].state == READY || items[i].state == FAILED) &&
      !items[i].inQueueDec) {
    if (items[i].tex) {
      gfx_tex_forget(items[i].tex);
      glDeleteTextures(1, &items[i].tex);
      bytesUsed -= bytesTexture(items[i].w, items[i].h);
      if (bytesUsed < 0) bytesUsed = 0;
    }
    releaseRaw(&items[i]);
    memset(&items[i], 0, sizeof(Item));
    items[i].lum = -1;
    items[i].colorR = -1;
    ok = 1;
  }
  SDL_UnlockMutex(mtx);
  return ok;
}

void tex_budget_info(int *mb, long *memTotal, int *fixed, int *slots) {
  if (mb) *mb = orcMB;
  if (memTotal) *memTotal = orcMemTotal;
  if (fixed) *fixed = orcFixed;
  if (slots) *slots = nMax;
}

void tex_threads_info(int *used, int *available) {
  int u = 0;
  int i;
  if (mtx) {
    SDL_LockMutex(mtx);
    for (i = 0; i < NV_TEX_THREADS; i++) if (thrs[i]) u++;
    for (i = 0; i < NV_TEX_THREADS_NET && i < threadsNetActive; i++) if (thrsNet[i]) u++;
    SDL_UnlockMutex(mtx);
  }
  if (used) *used = u;
  if (available) *available = NV_TEX_THREADS + NV_TEX_THREADS_NET;
}

// OCCUPANCY HISTORY, one sample per second, for the Settings graph.
// A ring of NV_TEX_HIST samples; the reader receives them oldest to newest.
#define NV_TEX_HIST 120
static long   hist[NV_TEX_HIST];
static int    histN = 0, histEnd = 0;
static Uint32 histEm = 0;
long tex_dumps_total = 0;
long tex_dumps_hot_total = 0;

static void sample(void) {
  Uint32 now = SDL_GetTicks();
  if (histEm && now - histEm < 1000) return;
  histEm = now;
  hist[histEnd] = bytesUsed;
  histEnd = (histEnd + 1) % NV_TEX_HIST;
  if (histN < NV_TEX_HIST) histN++;
}

int tex_history(long *out2, int max) {
  int n, i, ini;
  if (!mtx) return 0;
  SDL_LockMutex(mtx);
  n = histN < max ? histN : max;
  ini = (histEnd - n + NV_TEX_HIST) % NV_TEX_HIST;
  for (i = 0; i < n; i++) out2[i] = hist[(ini + i) % NV_TEX_HIST];
  SDL_UnlockMutex(mtx);
  return n;
}

int tex_start(int max_items) {
  int mb = budgetMB();
  int threadsDecode = NV_TEX_THREADS, threadsNet = NV_TEX_THREADS_NET;
  // The other two device defaults (active threads and hero ceiling) come from the
  // SAME table as the budget. See tv_profile.c.
  { PtvProfile pf;
    ptv_default(ptv_platform(), orcMemTotal, &pf);
    threadsNetActive = pf.threadsNet;
    ceilingHeroProfile = pf.heroLarg;
    printf("[tex] device default: %d MB, %d network threads, hero %d px (RAM %ld MB)\n",
           mb, pf.threadsNet, pf.heroLarg, orcMemTotal); }
#ifdef __EMSCRIPTEN__
  /* Recover IDBFS/account data before spending bandwidth on speculative art. */
  if (data_mode_recovery()) threadsDecode = threadsNet = 1;
#endif
  nMax = max_items > 0 && max_items <= MAX_ITEMS_ABS ? max_items : 64;
  // THE SLOTS FOLLOW THE BUDGET. 192 slots were sized for 96-128 MB (~660 KB per
  // C9 poster): with 300 MB the cache would fill up with slots long before
  // filling with bytes, and the LRU would go back to evicting for LACK OF
  // SPACE with two thirds of the budget unused. One and a half slots per MB
  // covers the real mix of poster, logo and hero; the absolute ceiling is
  // MAX_ITEMS_ABS.
  { int byBytes = mb * 3 / 2;
    if (byBytes > nMax) nMax = byBytes > MAX_ITEMS_ABS ? MAX_ITEMS_ABS : byBytes; }
  // THE BUDGET SCALES WITH THE BUFFER. The MB are the TV's calculation, where the
  // scale is 1. On the retina Mac the scale is 2, and the SAME scene needs 4x
  // the pixels — with the fixed ceiling the preview lived pressed against the
  // limit, evicting visible art and showing a defect the device does not have.
  // A preview that lies is worse than having no preview.
  //
  // On the TV the factor is 1 and nothing changes; that is exactly why the
  // calculation can be this one and not a bigger hard-coded number.
  { float e = scaleBuf > 0.1f ? scaleBuf : 1.0f;
    budget = (long)(mb * e * e) * 1024L * 1024L; }
  bytesUsed = 0;
  memset(items, 0, sizeof items);
  mtx = SDL_CreateMutex(); cond = SDL_CreateCond();
  condDec = SDL_CreateCond(); condFree = SDL_CreateCond();
  running = 1;
  // TWO decode threads, not one. The queue is taken under the mutex and each
  // thread carries its own index, so more consumers is safe with no other
  // change.
  //
  // A single thread was the real limit of "loads as you scroll past": with 32
  // items in flight (the slotFree ceiling) and ~30 ms per image on this TV, the
  // queue took a second to drain. Two threads cut that in half.
  //
  // No more than two: there are four weak cores, and both run at LOW priority
  // precisely so as not to steal the frame from the draw thread — the note
  // above, in threadDecode, records that with equal priority the hitch
  // coincided exactly with `pend>0`. Four threads would compete with the
  // drawing even at low priority.
  { int k;
    for (k = 0; k < threadsDecode; k++)
      thrs[k] = SDL_CreateThread(threadDecode, "nv-decode", NULL);
    // FOUR NETWORK threads, and they are NOT like the decode ones: they do not
    // touch pixels, they only wait on I/O. They can run at normal priority and
    // in greater number without competing with the drawing — the cost of a
    // thread parked on a socket is zero CPU. Four covers the four posters that
    // enter the screen at once.
    for (k = 0; k < threadsNet; k++)
      thrsNet[k] = SDL_CreateThread(threadNet, "nv-rede", (void *)(intptr_t)k);
    threadsNetCreated = threadsNet;
    thr = thrs[0]; }
  return thr != NULL;
}

void tex_end(void) {
  SDL_LockMutex(mtx); running = 0;
  SDL_CondBroadcast(cond); SDL_CondBroadcast(condDec);
  SDL_CondBroadcast(condFree);
  SDL_UnlockMutex(mtx);
  // Waits for BOTH threads. Waiting only for the first left the other decoding
  // into itens[] while the loop below was already freeing the surfaces.
  { int k;
    for (k = 0; k < NV_TEX_THREADS; k++)
      if (thrs[k]) { SDL_WaitThread(thrs[k], NULL); thrs[k] = NULL; }
    for (k = 0; k < NV_TEX_THREADS_NET; k++)
      if (thrsNet[k]) { SDL_WaitThread(thrsNet[k], NULL); thrsNet[k] = NULL; }
    thr = NULL; }
  for (int i = 0; i < nMax; i++) {
    if (items[i].tex) glDeleteTextures(1, &items[i].tex);
    if (items[i].sup) SDL_FreeSurface(items[i].sup);
  }
  SDL_DestroyCond(cond); SDL_DestroyMutex(mtx);
}

// See tex_get_larg_any: 1 during that call, and the smaller texture that
// already exists is delivered while the bigger one is reprocessed.
static int acceptsSmaller;
// A PATH THAT IS NOT TEXT DOES NOT BECOME A REQUEST. A guard, not a fix: the
// case that brought it ("[tex] decode falhou (Couldn't open
// ���̑C)", binary garbage as a path) was a pointer to an already-freed
// catalog block, fixed in catalog.c (see cat_frame). This only prevents the
// next defect of the same family from taking a slot, entering the decode queue
// and writing garbage to the log on every attempt. A URL or file path here
// always starts with a visible ASCII character ("http", "/", "."); a control
// byte in any position also refuses it. An accent in the MIDDLE (UTF-8) still
// passes.
static int pathInvalid(const char *c) {
  const unsigned char *s = (const unsigned char *)c;
  if (*s <= 0x20 || *s >= 0x7f) return 1;
  for (; *s; s++) if (*s < 0x20 || *s == 0x7f) return 1;
  return 0;
}

static GLuint tex_get_limit(const char *path_str, int limit, int urgent,
                               int transient) {
  if (!path_str || !*path_str) return 0;
  if (pathInvalid(path_str)) {
    static int notices;
    if (notices < 3) {
      const unsigned char *b = (const unsigned char *)path_str;
      char hex[3 * 12 + 1];
      int k, p = 0;
      notices++;
      // The bytes in hex and not the string: it is what says where the garbage came
      // from (allocator pointer, JPEG header, text from another field).
      for (k = 0; k < 12 && b[k]; k++)
        p += snprintf(hex + p, sizeof hex - (size_t)p, "%02x ", b[k]);
      hex[p] = 0;
      printf("[tex] path refused: not text (%s)\n", hex);
      fflush(stdout);
    }
    return 0;
  }
  GLuint out2 = 0;
  unsigned long h = hashPath(path_str);
  int i; SEARCH_MEASURE(i, path_str, h);
  if (i >= 0 && items[i].state == FAILED) {
    items[i].lastFrame = frameCurrent;
    items[i].lastRequest = SDL_GetTicks();
    if (urgent) items[i].urgent = 1;
    // It already failed: it only goes back to the queue when the BACKOFF expires,
    // and at most FOUR times. Without the wait the request came back every frame
    // and the broken art took the front of the line from the good one; without
    // the cap something worse happens, and it was MEASURED on the Samsung TV.
    //
    // The count was off by one: the guard was `falhas < 3` and the backoff is
    // RECUO[] = {2 s, 10 s, 60 s} indexed by `falhas` BEFORE the increment, so
    // the third failure wrote tryEm 60 s ahead and the guard no longer let
    // that deadline be used — the 60 s was dead code.
    //
    // I FIXED THAT BY REMOVING THE CAP, AND IT WAS WORSE. The cap does not exist
    // to limit requests: it is what gives the slot back. slotFree() reuses,
    // BEFORE evicting art that is on screen, precisely the slot that already
    // gave up (`FALHOU && falhas >= 3`). Without the cap, an item that never
    // decodes goes back to PENDING forever, never satisfies that condition, and
    // slotFree falls into LRU eviction — it starts throwing out GOOD textures
    // to make room for art that will never decode. Measured on the TV's panel:
    // pend=99, despejos=218 in a 3 s window, FPS 54-57 with janks, and the SAME
    // five files reappearing in the log every 2 s (the 2 s backoff of an item
    // recreated from scratch, because eviction erases the memory of the failure
    // along with it).
    //
    // `< 4` and not `< 3`: four attempts in total, which is what the backoff
    // table always described. The 60 s deadline stops being dead code and the
    // slot becomes recyclable again.
    if (items[i].failures < 4 && SDL_GetTicks() >= items[i].tryEm) {
      items[i].state = PENDING;
      items[i].use = ++clock_;
      if (items[i].localDirect) {
        (void)enqueueDecodeNoWait(i);
      } else {
        int next = (queueEnd + 1) % MAX_QUEUE;
      if (next != queueIni) {
          queue[queueEnd] = i; queueEnd = next;
          items[i].queueNetEm = SDL_GetTicks();
          wakeNet();
        } else {
          items[i].state = FAILED;
        }
      }
    }
    SDL_UnlockMutex(mtx);
    return 0;
  }
  if (i >= 0) {
    items[i].lastFrame = frameCurrent;
    items[i].lastRequest = SDL_GetTicks();
    items[i].use = ++clock_;
    if (items[i].localDirect && items[i].state == PENDING && !items[i].inQueueDec)
      (void)enqueueDecodeNoWait(i);
    // Marks even whoever is ALREADY in the queue: the hero art was usually
    // requested before, as a row poster, and that is exactly the item that needs
    // to jump the queue now.
    if (urgent && items[i].state != READY) {
      if (!items[i].urgent)
        printf("[tex-trace] request hash=%08lx role=hero limit=%d\n", h, limit);
      items[i].urgent = 1;
    }
    // PROMOTION: the same art can be requested as a poster (960) and then as a
    // hero (1920). If the new ceiling is bigger and the ready texture ended up
    // smaller than it, redo it — otherwise the hero inherits forever the small
    // version the card asked for first, and the blur comes back with no apparent
    // explanation.
    if (limit > items[i].limit) items[i].limit = limit;
    // PROMOTION BY THE CEILING ACTUALLY USED, and not by the request.
    //
    // `w < limite` is NOT enough: a Cinemeta poster has 250px of source, and
    // asking for it at 320 redoes the decode to return the same 250 — pure work,
    // plus the gray while it redoes. `sourceW` answers that with the number
    // measured at decode: it is only worth re-decoding if the SOURCE has more
    // pixels than the current texture.
    //
    // And the condition is re-evaluated on EVERY request while the texture is
    // below the ceiling. Before, it depended on `limite` going up, and `limite`
    // went up even when the enqueue failed: it was enough for the decode queue to
    // be full on that frame — which at startup, with 32 items in flight, is the
    // common case — for the hero to stay stuck on the poster's thumbnail until
    // the item was evicted. With the 128 MB budget and the screen's art protected
    // from eviction, "until evicted" can be the whole session.
    //
    // UNKNOWN `sourceW` (0) DOES NOT BLOCK. Promotion is only blocked when it is
    // KNOWN that the source ran out — measured source smaller than or equal to
    // the texture already in hand. There are textures published through paths
    // that do not go through the decode (the GIF frame that goes up GPU->GPU, and
    // any hand-built item), and treating "I don't know" as "ran out" would freeze
    // those on the first small version that showed up.
    //
    // WITH 25% SLACK, otherwise promotion becomes the dominant cost of
    // navigation. MEASURED on the C9 on 19/09 (log with the owner opening a
    // movie): the SAME jpeg decoded at 736 and again at 768 (the focused card is
    // 4% bigger), the same logo at 480, 512 and 640 as the detail's entry
    // animation drew it bigger — each decode 300 to 500 ms on this CPU, for a
    // difference the eye does not see at 3 m. The person sees the art "reload"
    // two or three times (the gray between one version and another). Promote
    // only when the request is at least a quarter bigger: the card (928) that
    // becomes a hero (1920) still promotes; focus and animation do not.
    if (items[i].state == READY && items[i].ceilingUsed < limit &&
        limit >= items[i].ceilingUsed + items[i].ceilingUsed / 4 &&
        (items[i].sourceW <= 0 || items[i].sourceW > items[i].w)) {
      if (items[i].localDirect) {
        items[i].state = PENDING;
        (void)enqueueDecodeNoWait(i);
      } else {
        int next = (queueEnd + 1) % MAX_QUEUE;
        if (next != queueIni) {
          items[i].state = PENDING;
          queue[queueEnd] = i; queueEnd = next;
          items[i].queueNetEm = SDL_GetTicks();
          wakeNet();
        }
      }
      // Queue full: nothing to do here. `ceilingUsed` stays at the old value,
      // so the next frame's request comes back to this same point.
    }
    // THE OLD TEXTURE SERVES DURING PROMOTION — when it has at least HALF the
    // requested width. The card that opens in 16:9 and asks for 544 already has
    // the 288 poster: returning 0 here swapped art for gray for a few frames at
    // each focus, and the gray is the "flicker". A new request has tex == 0 and
    // takes the same path as always.
    //
    // The half is the guard against the opposite case: home.c warms the hero
    // file with tex_file, which is a 128 px request. Without the guard, the
    // hero would receive that thumbnail stretched to 1920 — a full-screen blur
    // for ~100 ms at each swap — instead of waiting for the big one, which is
    // what its crossfade already knows how to do.
    out2 = (items[i].state == READY || items[i].w * 2 >= limit || acceptsSmaller)
              ? items[i].tex : 0;
  } else {
    int new_one = slotFree();
    if (new_one >= 0) {
      // A new slot inherits bytes from nobody (see desistir): whatever is in
      // `bruto` belongs to another path and the decode would prefer it to the
      // file.
      releaseRaw(&items[new_one]);
      strncpy(items[new_one].path_str, path_str, sizeof items[new_one].path_str - 1);
      items[new_one].hash = h;
      items[new_one].limit = limit;
      items[new_one].limitSize = 0;
      items[new_one].state = PENDING;
      items[new_one].use = ++clock_;
      items[new_one].lastFrame = frameCurrent;
      items[new_one].lastRequest = SDL_GetTicks();
      items[new_one].urgent = urgent ? 1 : 0;
      items[new_one].transient = transient ? 1 : 0;
      items[new_one].localDirect = pathLocal(path_str);
      if (items[new_one].localDirect) {
        // A full queue does not turn a local path into a network wait nor lock
        // the UI; the PENDING state will be re-enqueued on the next request.
        (void)enqueueDecodeNoWait(new_one);
      } else {
        int next = (queueEnd + 1) % MAX_QUEUE;
        if (next != queueIni) {
          queue[queueEnd] = new_one; queueEnd = next;
          items[new_one].queueNetEm = SDL_GetTicks();
          if (urgent)
            printf("[tex-trace] request hash=%08lx role=hero limit=%d\n", h, limit);
          wakeNet();
        }
        else { items[new_one].state = EMPTY; items[new_one].path_str[0] = 0; } // fila cheia
      }
    }
  }
  SDL_UnlockMutex(mtx);
  return out2;
}

GLuint tex_get(const char *path_str) {
  return tex_get_limit(path_str, NV_TEX_LARG_MAX, 0, 0);
}

// Decode ceiling from the DRAW width. Shared by tex_get_larg and
// tex_get_transient so that the same file requested through both paths lands
// on the same ceiling and is not promoted for nothing.
static int capOfWidth(float largLayout) {
  int cap;
  cap = (int)(largLayout * scaleBuf * slackDaQuality() + 0.5f);
  // Rounds to a multiple of 32: without this each draw width becomes its own
  // ceiling, and the same art requested from two places a few pixels apart was
  // promoted and RE-DECODED with no visible gain.
  cap = ((cap + 31) / 32) * 32;
  if (cap < 128) cap = 128;
  if (cap > ceilingOfHero()) cap = ceilingOfHero();
  return cap;
}

void tex_cache_mark_larg(int group2, const char *url, float largLayout,
                           int essential_one, int emUse) {
  char urlReal[600], sized[600];
  int cap = largLayout <= 1.0f ? NV_TEX_LARG_MAX : capOfWidth(largLayout);
  int variant_one = NV_CACHE_ART_MEDIUM;
  if (!url || !*url) return;
  snprintf(urlReal, sizeof urlReal, "%s", url);
#ifdef __EMSCRIPTEN__
  if (cap <= 640) {
    variant_one = NV_CACHE_ART_SMALL;
    const char *m = strstr(url, "images.metahub.space/background/medium/");
    if (m) {
      snprintf(urlReal, sizeof urlReal, "%.*simages.metahub.space/background/small/%s",
               (int)(m - url), url,
               m + strlen("images.metahub.space/background/medium/"));
    }
  }
#endif
  // The persisted file carries the variant's URL, not the catalog's URL.
  // Protecting only the original let pruning delete the w300/w780 posters used
  // by the Home; each return to the screen required downloading everything
  // again.
  if (art_size_url(urlReal, cap, sized, sizeof sized))
    snprintf(urlReal, sizeof urlReal, "%s", sized);
  art_cache_mark_group(group2, urlReal, variant_one, essential_one, emUse);
}

GLuint tex_get_larg(const char *path_str, float largLayout) {
  int cap;
  if (largLayout <= 1.0f) return tex_get(path_str);
  cap = capOfWidth(largLayout);
  // Full screen jumps the queue; a row card does not (see `urgente` in Item).
  return tex_get_limit(path_str, cap, cap > NV_TEX_LARG_MAX, 0);
}

// Like tex_get_larg, but DELIVERS WHAT ALREADY EXISTS: if the file was
// decoded smaller (the logo of the open card, ~370 px) and the request is
// bigger, the small texture comes back right away, scaled up, while the big one
// is reprocessed — instead of a hole until it arrives. For art that is the same
// in two places (title logo on the card and in the detail).
GLuint tex_get_larg_any(const char *path_str, float largLayout) {
  GLuint t;
  acceptsSmaller = 1;
  t = tex_get_larg(path_str, largLayout);
  acceptsSmaller = 0;
  return t;
}

GLuint tex_get_transient(const char *path_str, float largLayout) {
  int cap = largLayout <= 1.0f ? NV_TEX_LARG_MAX : capOfWidth(largLayout);
  return tex_get_limit(path_str, cap, 0, 1);
}

// Art that takes up the whole screen: home hero, detail backdrop and player
// art. 1920 is the panel's width — asking for more would only spend memory,
// asking for less means scaling up afterwards.
GLuint tex_get_hero(const char *path_str) {
  return tex_get_limit(path_str, ceilingOfHero(), 1, 0);
}
GLuint tex_get_hero_half(const char *path_str, int urgent) {
  return tex_get_limit(path_str, ceilingOfHero() / 2, urgent, 0);
}

// THE FILE, and not the texture. See the note in tex_cache.h.
//
// EVERYTHING HERE IS REUSE, on purpose. The download, the stable URL name, the
// atomic write to .parcial, the signature check, the backoff on failure and the
// deduplication already exist in ensureLocal and in the network thread;
// writing a second download alongside them would repeat six already-fixed
// defects. The only expense is the texture of ONE frame that the decode
// produces as a freebie, requested here with the smallest possible ceiling —
// the LRU evicts it like any other.
//
// KNOWN LIMIT, on the Tizen target: past NV_CACHE_DISK_MAX the decode thread
// DELETES the cache file right after decoding (see the long note down below,
// about MEMFS). When that happens this function never finds the file and
// returns NULL forever — the poster stays still, which is today's behavior. It
// does not become a download loop: the item is already READY and the request
// below only touches the LRU.
const char *tex_file(const char *url) {
  static char local[600];
  FILE *f;
  long n = 0;
  if (!url || !*url) return NULL;
  // It is already a file: it is the case of the package folders, whose path comes
// from disk.
  if (strncmp(url, "http://", 7) && strncmp(url, "https://", 8)) return url;
  if (!dirCache[0]) return NULL;
  nameOfCache(url, local, sizeof local);
  f = fopen(local, "rb");
  if (f) { fseek(f, 0, SEEK_END); n = ftell(f); fclose(f); }
  // Same floor as ensureLocal: below that it is an error page, not a file.
  if (n > 512) return local;
  // THE FILE VANISHED, BUT IT WAS A GIF (#141): the "known limit" of the note
  // above. Pruning (pruneCacheDisk) deletes the file and the item stays READY
  // with a one-frame texture — the request down below would only touch the LRU,
  // and the poster would stay still forever. It asks for the file again ONCE
  // per item (demotedGif): what just arrived is the newest in the folder, and
  // pruning deletes from the oldest, so it stays. The old texture stays on
  // screen during the download (the same rule as promotion in
  // tex_get_limit).
  if (mtx) {
    unsigned long h = hashPath(url);
    int i;
    SEARCH_MEASURE(i, url, h);
    if (i >= 0 && items[i].state == READY && items[i].hasMagic &&
        !memcmp(items[i].magic, "GIF8", 4) && !items[i].demotedGif &&
        !items[i].inQueueDec && !items[i].localDirect) {
      int next = (queueEnd + 1) % MAX_QUEUE;
      if (next != queueIni) {
        items[i].demotedGif = 1;
        items[i].state = PENDING;
        queue[queueEnd] = i; queueEnd = next;
        items[i].queueNetEm = SDL_GetTicks();
        wakeNet();
        printf("[tex] GIF left the disk cache (pruning): requesting the file again, once\n");
        fflush(stdout);
      }
    }
    SDL_UnlockMutex(mtx);
  }
  // 128 is the MINIMUM ceiling that tex_get_limit accepts through the normal
  // path; what matters is the side effect, which is the file on disk.
  tex_get_limit(url, 128, 0, 0);
  return NULL;
}

int tex_magic(const char *path_str, unsigned char magic[4]) {
  int has = 0, i;
  unsigned long h;
  if (!path_str || !*path_str || !mtx) return 0;
  h = hashPath(path_str);
  SEARCH_MEASURE(i, path_str, h);
  if (i >= 0 && items[i].hasMagic) { memcpy(magic, items[i].magic, 4); has = 1; }
  SDL_UnlockMutex(mtx);
  return has;
}

int tex_failed(const char *path_str) {
  int failed = 0;
  unsigned long h;
  int i;
  if (!path_str || !*path_str) return 0;
  h = hashPath(path_str);
  SEARCH_MEASURE(i, path_str, h);
  if (i >= 0) failed = (items[i].state == FAILED);
  SDL_UnlockMutex(mtx);
  return failed;
}

int tex_width_source(const char *path_str) {
  int w = 0, i;
  unsigned long h;
  if (!path_str || !*path_str) return 0;
  h = hashPath(path_str);
  SEARCH_MEASURE(i, path_str, h);
  if (i >= 0 && items[i].tex) w = items[i].sourceW > 0 ? items[i].sourceW : items[i].w;
  SDL_UnlockMutex(mtx);
  return w;
}

float tex_aspect(const char *path_str) {
  if (!path_str || !*path_str) return 0.0f;
  float a = 0.0f;
  unsigned long h = hashPath(path_str);
  int i; SEARCH_MEASURE(i, path_str, h);
  if (i >= 0 && items[i].tex && items[i].h > 0)
    a = (float)items[i].w / (float)items[i].h;
  SDL_UnlockMutex(mtx);
  return a;
}

int tex_luminance(const char *path_str) {
  int r = -1;
  unsigned long h;
  int i;
  if (!path_str || !*path_str) return -1;
  h = hashPath(path_str);
  SEARCH_MEASURE(i, path_str, h);
  if (i >= 0 && items[i].tex) r = items[i].lum;
  SDL_UnlockMutex(mtx);
  return r;
}

int tex_color_bg(const char *path_str, float *r, float *g, float *b) {
  int ok = 0;
  unsigned long h;
  int i;
  if (!path_str || !*path_str) return 0;
  h = hashPath(path_str);
  SEARCH_MEASURE(i, path_str, h);
  if (i >= 0 && items[i].tex) {
    if (items[i].colorR >= 0) {
      if (r) *r = items[i].colorR / 255.0f;
      if (g) *g = items[i].colorG / 255.0f;
      if (b) *b = items[i].colorB / 255.0f;
      ok = 1;
    } else if (items[i].colorR == -2) ok = 2;
  }
  SDL_UnlockMutex(mtx);
  return ok;
}

int tex_logo_tone_unique(const char *path_str) {
  int r = -1;
  unsigned long h;
  int i;
  if (!path_str || !*path_str) return -1;
  h = hashPath(path_str);
  SEARCH_MEASURE(i, path_str, h);
  if (i >= 0 && items[i].tex && items[i].deviation1 > 0)
    r = (items[i].deviation1 - 1) <= NV_LOGO_TONE_UNIQUE_DEVIATION;
  SDL_UnlockMutex(mtx);
  return r;
}

int tex_brand_dark(const char *path_str) {
  int r = 0;
  unsigned long h;
  int i;
  if (!path_str || !*path_str) return 0;
  h = hashPath(path_str);
  SEARCH_MEASURE(i, path_str, h);
  // lum < 0 is "not measured yet": answers NO, so as not to tint art that is
  // still going to arrive. Err on the side of not touching.
  if (i >= 0 && items[i].tex && items[i].lum >= 0)
    r = (items[i].lum < NV_LOGO_LUM_MIN && items[i].chroma < NV_LOGO_CHROMA_MAX);
  SDL_UnlockMutex(mtx);
  return r;
}

int    tex_upl_n;
long   tex_upl_bytes;

int tex_pump(int max_by_frame) {
  int rose = 0;
  Uint64 start = SDL_GetPerformanceCounter();
  double freq = (double)SDL_GetPerformanceFrequency();
  for (int step = 0; step < max_by_frame; step++) {
    if (rose > 0 &&
        (double)(SDL_GetPerformanceCounter() - start) * 1000.0 / freq >=
            NV_TEX_UPLOAD_BUDGET_MS)
      break;
    SDL_Surface *sup = NULL; int target = -1;
    Uint32 queueEm = 0, queueWait = 0;
    char uploadPath[512] = "";
    SDL_LockMutex(mtx);
    for (int i = 0; i < nMax; i++) {
      if (items[i].state == DECODED && items[i].sup) {
        sup = items[i].sup; items[i].sup = NULL; target = i;
        queueEm = items[i].queueUploadEm; items[i].queueUploadEm = 0;
        snprintf(uploadPath, sizeof uploadPath, "%s", items[i].path_str);
        break;
      }
    }
    SDL_UnlockMutex(mtx);
    if (!sup) break;

    if (queueEm) {
      queueWait = SDL_GetTicks() - queueEm;
      if (queueWait >= NV_TEX_TRACE_MS)
        printf("[tex-trace] upload-queue hash=%08lx wait=%u\n",
               hashPath(uploadPath), (unsigned)queueWait);
    }

    Uint32 uploadEm = SDL_GetTicks();
    Uint32 glMs = 0;
    GLuint t; glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t);
    tex_upl_n++;
    tex_upl_bytes += (long)sup->w * sup->h * 4;
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, sup->w, sup->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, sup->pixels);
    // Mipmaps serve two things: reducing jaggies when the art shows up smaller than
  // the original, and — the reason they came in just now — enabling the blurred
  // background of the detail page. On GLES2 there is no cheap blur; sampling a
  // small level of the pyramid with bias is the blur.
  // MIPMAP ONLY ON WHAT SHRINKS ON SCREEN. The pyramid costs +33% GPU memory
  // over the texture, and `bytesUsed` does NOT count it — with the budget at
  // 96 MB, the real usage got close to 128 MB and the driver was the one
  // deciding what to evict.
  //
  // Full-screen art (hero, backdrop) is drawn 1:1 or SCALED UP: a smaller
  // pyramid level is never sampled, so there the pyramid is pure cost. Cards, on
  // the other hand, show up smaller than the decoded size and need it.
  //
  // Without mipmap the filter MUST be GL_LINEAR: with MIPMAP_NEAREST on a
  // texture with no pyramid the sampling is undefined and the texture comes out
  // BLACK.
  // hasPyramid() is the single source of this decision: the byte accounting
  // uses the same function, so charging and generation never diverge.
  int withMip = hasPyramid(sup->w, sup->h);
#ifdef __EMSCRIPTEN__
  // WEBGL 1 REFUSES MIPMAP ON A NON-POWER-OF-TWO TEXTURE, and the price is the
  // BLACK card. glGenerateMipmap on an NPOT returns GL_INVALID_OPERATION and
  // generates no pyramid at all; the MIN_FILTER right below still asks for
  // GL_LINEAR_MIPMAP_NEAREST, the texture is INCOMPLETE, and an incomplete
  // texture samples black. No error in C, no error in the app's log: the only
  // clue is in the browser console, "GL_INVALID_OPERATION: glGenerateMipmap: The
  // texture is a non-power-of-two texture", which the owner was the one who
  // opened and saw.
  //
  // On webOS this WORKS because the Mali driver exposes OES_texture_npot, which
  // lifts the restriction. WebGL 1 does not expose that extension at all.
  // That is why the guard is only for the Emscripten target: changing the
  // behavior on the LG would cost the pyramid of the NPOT art there, which today
  // serves the detail page's blur and has no defect at all.
  //
  // Consistent with what the comment above already warned: "without mipmap the
  // filter MUST be GL_LINEAR". Accepted consequence: on Tizen NPOT art has no
  // pyramid, so the detail page's blur is weaker on it.
  { int lp = (sup->w > 0) && ((sup->w & (sup->w - 1)) == 0);
    int ap = (sup->h > 0) && ((sup->h & (sup->h - 1)) == 0);
    if (!lp || !ap) withMip = 0; }
#endif
  if (withMip) glGenerateMipmap(GL_TEXTURE_2D);
  // MIPMAP_NEAREST and not _LINEAR: trilinear reads TWO levels of the pyramid per
  // sample, and on this GPU that is double the texture cost at every pixel of
  // every card. The visual difference is a step at the transition between
  // levels, which would only show up in a continuous zoom animation — which the
  // app does not do.
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
                  withMip ? GL_LINEAR_MIPMAP_NEAREST : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gfx_tex_forget(0);  // the upload's bind went through outside gfx_rect
    glMs = SDL_GetTicks() - uploadEm;

    SDL_LockMutex(mtx);
    // PROMOTION WAS LEAKING. When the same art is requested with a bigger ceiling
    // (poster at 288 and then hero at 1920), the item goes back to PENDING and
    // passes through here again — and this line overwrote `tex` without deleting
    // the old texture and ADDED the new bytes without subtracting the old ones.
    //
    // Two consequences, both silent: an orphaned texture stayed on the GPU at
    // every promotion, and `bytesUsed` only grew with phantom bytes. With the
    // budget inflated, prune() started evicting earlier and earlier — even
    // evicting art that was on screen, one frame after it went up. It was yet
    // another source of the "poster that disappears".
    if (items[target].tex) {
      gfx_tex_forget(items[target].tex);
      glDeleteTextures(1, &items[target].tex);
    bytesUsed -= bytesTexture(items[target].w, items[target].h);
      if (bytesUsed < 0) bytesUsed = 0;
    }
    items[target].tex = t; items[target].w = sup->w; items[target].h = sup->h;
    items[target].state = READY;
    items[target].urgent = 0;
    bytesUsed += bytesTexture(sup->w, sup->h);
    prune();
    SDL_UnlockMutex(mtx);
    long uploadBytes = (long)sup->w * sup->h * 4;
    SDL_FreeSurface(sup);
    { Uint32 uploadMs = SDL_GetTicks() - uploadEm;
      if (uploadMs >= NV_TEX_TRACE_UPLOAD_MS || glMs >= NV_TEX_TRACE_UPLOAD_MS)
        printf("[tex-trace] upload-total hash=%08lx total_ms=%u gl_ms=%u bytes=%ld mip=%d queue=%u\n",
               hashPath(uploadPath), (unsigned)uploadMs, (unsigned)glMs,
               uploadBytes, withMip, (unsigned)queueWait); }
    rose++;
  }
  return rose;
}

void tex_stats(int *nItems, int *nPend, long *bytes,
                      int *nHot, long *bytesHot) {
  int a=0, p=0, q=0; long b=0, bq=0;
  SDL_LockMutex(mtx);
  for (int i = 0; i < nMax; i++) {
    if (items[i].tex) {
      long t = bytesTexture(items[i].w, items[i].h);
      a++; b += t;
      if (hot(&items[i])) { q++; bq += t; }
    }
    if (items[i].state == PENDING || items[i].state == DECODED) p++;
  }
  SDL_UnlockMutex(mtx);
  if (nItems) *nItems = a;
  if (nPend) *nPend = p;
  if (bytes) *bytes = b;
  if (nHot) *nHot = q;
  if (bytesHot) *bytesHot = bq;
}

long tex_cache_disk_bytes(void) {
#ifndef __EMSCRIPTEN__
  return __atomic_load_n(&cacheDiskSnapshot, __ATOMIC_ACQUIRE);
#else
  return cacheDiskBytes;
#endif
}
long tex_budget_bytes(void) { return budget; }
