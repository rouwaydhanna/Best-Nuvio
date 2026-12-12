// THE BROWSER DECODER QUEUE, under a short deadline and concurrent requests.
//
// Reproduces the cascade in the Samsung 1.4.1 logs (a 128x128 icon taking 8 to
// 17 s) and checks the two promises of the bridge (src/webp.c +
// tools/decoder.js):
//
//   1. NO RESPONSE LANDS ON THE WRONG REQUEST: each request has a unique color,
//      and the returned block must have exactly that color in every pixel. The
//      memory freed between one request and the next is poisoned with the decoy
//      color (ISCA_*), the role of the NBC logo: if it shows up in a result, the
//      bridge returned a block nobody wrote, or wrote with another's bytes.
//   2. THE QUEUE DOESN'T JAM: an abandoned request (C gave up at the deadline)
//      can't hold back the following ones. The latency of each fast request is
//      measured.
//
// Two threads, like NV_TEX_THREADS. One request in every SEVEN is slow (delay
// greater than C's deadline), to force abandonment; the others answer in 5 ms.
#include "../src/webp.h"
#include <emscripten.h>
#include <emscripten/threading.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef NV_NAV_DEADLINE_MS
#error "compile with -DNV_NAV_PRAZO_MS=<ms>"
#endif
#define THREADS 2
#define REQUESTS 36
#define SIDE 128
#define BAIT_R 0xAA
#define BAIT_G 0xBB
#define BAIT_B 0xCC

static atomic_int nOk, nNull, nSwapped, nBait, nTrash, nSlowFast, threadsEnd;
static atomic_int maxMsFast, maxMsPrintf;

// Real PNG up to the IHDR (webp.c takes the size from there) + FAKE record that
// the fake codec in tests/decodefila-shim.js understands.
#define SIZE_IMG 40
static void image(unsigned char *b, int w, int h, int r, int g, int bl, int lag) {
  static const unsigned char sig[16] = { 0x89, 'P', 'N', 'G', 13, 10, 26, 10, 0, 0, 0, 13, 'I', 'H', 'D', 'R' };
  unsigned char *f = b + 24;
  memset(b, 0, SIZE_IMG);
  memcpy(b, sig, 16);
  b[18] = w >> 8; b[19] = w & 255; b[22] = h >> 8; b[23] = h & 255;
  memcpy(f, "FAKE", 4);
  f[4] = w & 255; f[5] = w >> 8; f[6] = h & 255; f[7] = h >> 8;
  f[8] = r; f[9] = g; f[10] = bl; f[11] = 255;
  f[12] = lag & 255; f[13] = lag >> 8;
}

// Leaves the decoy color in what the allocator just freed: a block the size of
// the pixels and one the size of the compressed bytes, with a valid decoy image.
static void poison(void) {
  unsigned char *p = malloc(SIDE * (SIDE + 1) * 4), *q = malloc(SIZE_IMG);
  int i;
  if (p) { for (i = 0; i < SIDE * (SIDE + 1) * 4; i += 4) { p[i] = BAIT_R; p[i + 1] = BAIT_G; p[i + 2] = BAIT_B; p[i + 3] = 255; } }
  if (q) image(q, SIDE, SIDE, BAIT_R, BAIT_G, BAIT_B, 0);
  free(p); free(q);
}

static void *thread(void *arg) {
  int id = (int)(intptr_t)arg, i;
  for (i = 0; i < REQUESTS; i++) {
    int slow = (i % 7) == 3;
    int r = 10 + id * 100, g = i, bl = 50;
    int w = 0, h = 0, ow = 0, oh = 0;
    unsigned char *data = malloc(SIZE_IMG);
    double t0 = emscripten_get_now(), ms;
    uint8_t *px;
    image(data, SIDE, SIDE, r, g, bl, slow ? NV_NAV_DEADLINE_MS * 3 : 5);
    px = browser_decode(data, SIZE_IMG, "image/png", SIDE, &w, &h, &ow, &oh);
    ms = emscripten_get_now() - t0;
    free(data);
    if (!px) {
      atomic_fetch_add(&nNull, 1);
      if (!slow) atomic_fetch_add(&nSlowFast, 1);
    } else {
      int k, wrong = 0, bait = 0, other = 0;
      if (w != SIDE || h != SIDE) wrong = 1;
      for (k = 0; !wrong && k < w * h * 4; k += 4) {
        if (px[k] == r && px[k + 1] == g && px[k + 2] == bl && px[k + 3] == 255) continue;
        wrong = 1;
        if (px[k] == BAIT_R && px[k + 1] == BAIT_G && px[k + 2] == BAIT_B) bait = 1;
        else if ((px[k] == 10 || px[k] == 110) && px[k + 2] == 50) other = 1;
      }
      if (!wrong) atomic_fetch_add(&nOk, 1);
      else if (bait) { atomic_fetch_add(&nBait, 1); printf("BAIT   thread=%d request=%d got the color of freed memory\n", id, i); }
      else if (other) { atomic_fetch_add(&nSwapped, 1); printf("TROCA  fio=%d pedido=%d recebeu rgb=%d,%d,%d\n", id, i, px[k - 4], px[k - 3], px[k - 2]); }
      else { atomic_fetch_add(&nTrash, 1); printf("LIXO   fio=%d pedido=%d %dx%d rgb=%d,%d,%d\n", id, i, w, h, px[0], px[1], px[2]); }
      free(px);
    }
    if (!slow) {
      int m = (int)ms, ant = atomic_load(&maxMsFast);
      while (m > ant && !atomic_compare_exchange_weak(&maxMsFast, &ant, m)) {}
    }
    // WHAT A pthread printf COSTS with the main thread busy: it's a synchronously
    // proxied syscall. Measurement only, doesn't count toward PASS.
    if (i % 12 == 0) {
      double tp = emscripten_get_now();
      int m, ant;
      printf("printf fio=%d pedido=%d\n", id, i); fflush(stdout);
      m = (int)(emscripten_get_now() - tp); ant = atomic_load(&maxMsPrintf);
      while (m > ant && !atomic_compare_exchange_weak(&maxMsPrintf, &ant, m)) {}
    }
    poison();
  }
  atomic_fetch_add(&threadsEnd, 1);
  return NULL;
}

// After the threads, waits for the abandoned slow ones to finish in the Worker
// (delay of 3x the deadline) and checks that C returned everything to the
// allocator.
static double endEm;
static void end_pos(void *u) {
  int live, bad;
  (void)u;
  if (atomic_load(&threadsEnd) < THREADS) { emscripten_async_call(end_pos, NULL, 50); return; }
  if (!endEm) endEm = emscripten_get_now();
  live = browser_abandoned_live();
  if (live && emscripten_get_now() - endEm < NV_NAV_DEADLINE_MS * 6) { emscripten_async_call(end_pos, NULL, 50); return; }
  printf("RESULTADO ok=%d nulos=%d nulos_rapidos=%d trocados=%d isca=%d lixo=%d max_ms_rapido=%d abandonados_vivos=%d prazo=%d printf_pthread_max_ms=%d\n",
         nOk, nNull, nSlowFast, nSwapped, nBait, nTrash, maxMsFast, live, NV_NAV_DEADLINE_MS, maxMsPrintf);
  bad = nSwapped || nBait || nTrash || nSlowFast || live || maxMsFast >= NV_NAV_DEADLINE_MS;
  printf("%s\n", bad ? "FALHOU" : "PASS: no reply on the wrong request, queue without a lock, abandoned ones freed");
  fflush(stdout);
  emscripten_force_exit(bad ? 2 : 0);
}

// As in the app (main.c): the decoder is born at startup, and the decode
// threads only start afterwards — here, 300 ms later, time for the Worker and
// the sentinel to come up.
static void split(void *u) {
  static pthread_t t[THREADS];
  int i;
  (void)u;
  for (i = 0; i < THREADS; i++) pthread_create(&t[i], NULL, thread, (void *)(intptr_t)i);
  emscripten_async_call(end_pos, NULL, 50);
}

int main(void) {
#ifndef NV_NO_START
  browser_start();
#endif
  emscripten_async_call(split, NULL, 300);
  return 0;
}
