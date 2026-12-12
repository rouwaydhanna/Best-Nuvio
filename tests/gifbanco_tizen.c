// GIF BENCH IN THE BROWSER (tests/gifbanco-tizen.sh, #84): the real gif_texture,
// with WebGL and pthreads, playing each GIF up to the first complete
// loop. It compiles against the NEW gif.c or against the 1.4.6 one (-DNV_BANCO_ANTIGO,
// with its decoder.js), and measures the same in both:
//
//   volta     ms of the first complete loop (the "[gif] looped through " line)
//   fio       ms spent INSIDE gif_texture on the main thread, per GIF frame
//   pior      the longest call (ms)
//   quadros   screen frames (rAF) in the period, and how many went over 50 ms
//
// The OLD one is called every 67 ms, as home.c and profile_picker.c called it (and,
// with -DPASSO_MS=0, on every draw, to separate the step from the decode); the NEW one
// on every draw, as they call it now.
#include "../src/gif.h"
#include <emscripten.h>
#include <emscripten/html5.h>
#include <stdio.h>
#include <string.h>

#ifdef NV_DB_OLD
// The 1.4.6 gif.c asks the art cache whether there is art in the queue; here there is none.
void tex_stats(int *items, int *pend, long *bytes, int *hot, long *bq) {
  if (items) *items = 0;
  if (pend) *pend = 0;
  if (bytes) *bytes = 0;
  if (hot) *hot = 0;
  if (bq) *bq = 0;
}
#define NAME "antigo"
#ifndef STEP_MS
#define STEP_MS 67.0
#endif
#else
#define NAME "novo"
#endif
#ifndef STEP_MS
#define STEP_MS 0.0
#endif

EM_JS(int, laps, (), { return Module.nvLaps | 0; });
EM_JS(void, end_pos, (), { Module.nvEnd && Module.nvEnd(); });

static const struct { const char *fpath; int larg; } G[] = {
  { "/a35.gif", 200 }, { "/b75.gif", 480 }, { "/c198.gif", 200 },
};
static int gi, lapsBefore, calls, framesScreen, slow;
static double start, lastCall, lastFrame, threadMs, worst;

static void loop(void) {
  double t = emscripten_get_now();
  if (gi >= (int)(sizeof G / sizeof G[0])) return;
  if (lastFrame > 0.0) { framesScreen++; if (t - lastFrame > 50.0) slow++; }
  lastFrame = t;
  if (!start) { start = t; lapsBefore = laps(); gif_stop(); }
  if (t - lastCall >= STEP_MS) {
    double a = emscripten_get_now(), d;
    gif_texture(G[gi].fpath, G[gi].larg);
    d = emscripten_get_now() - a;
    threadMs += d;
    if (d > worst) worst = d;
    calls++;
    lastCall = t;
  }
  if (laps() > lapsBefore || t - start > 60000.0) {
    printf("BANCO %s(passo %.0f) %s chamadas=%d fio_total=%.1fms pior=%.2fms quadros_tela=%d acima_50ms=%d periodo=%.0fms\n",
           NAME, STEP_MS, G[gi].fpath, calls, threadMs, worst, framesScreen, slow, t - start);
    fflush(stdout);
    gif_stop();
    gi++;
    start = 0.0; calls = 0; threadMs = 0.0; worst = 0.0; framesScreen = 0; slow = 0; lastFrame = 0.0;
    if (gi >= (int)(sizeof G / sizeof G[0])) { printf("FIM\n"); fflush(stdout); end_pos(); }
  }
}

int main(void) {
  EmscriptenWebGLContextAttributes at;
  EMSCRIPTEN_WEBGL_CONTEXT_HANDLE ctx;
  emscripten_webgl_init_context_attributes(&at);
  at.majorVersion = 1;
  ctx = emscripten_webgl_create_context("#canvas", &at);
  if (ctx <= 0) { printf("BANCO sem WebGL\nFIM\n"); fflush(stdout); end_pos(); return 0; }
  emscripten_webgl_make_context_current(ctx);
  emscripten_set_main_loop(loop, 0, 0);
  return 0;
}
