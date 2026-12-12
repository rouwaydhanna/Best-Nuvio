#include "screensaver_kb.h"
#include "layout.h"
#include <math.h>

// KEN BURNS, as two pure functions so tests/screensaver_movement.c can walk
// them frame by frame.
//
// SPEED. The step is LINEAR in time (constant speed: no easing that makes the
// picture accelerate and brake) and the same speed for every "Change picture
// every" choice: a picture on 10 s travels less, it does not hurry. A picture
// that stays longer than planned (the next one is late, or it is on 1 min)
// carries on past 0.7 with an exponential tail whose starting speed is
// exactly the linear one, so it slows down without a jolt and never reaches 1:
// it never stops dead and never runs out of picture.
#define KB_LINEAR_MS 21600.0   // 20 s + crossfade: the default picture time
#define KB_PAN_MAX   200.0     // px: the most a pan travels from the centre

float screensaver_kb_step(double ms, int swapMs) {
  double dur = (double)swapMs + SCREENSAVER_FADE_MS, d;
  if (dur < KB_LINEAR_MS) dur = KB_LINEAR_MS;
  d = dur / 0.7;
  if (ms <= 0.0) return 0.0f;
  if (ms <= dur) return (float)(ms / d);
  return (float)(0.7 + 0.3 * (1.0 - exp(-(ms - dur) / (0.3 * d))));
}

// Rectangle of a picture of aspect `ar` at step `p`, in double until the end:
// positions are fractional all the way to the GPU and the texture is sampled
// with GL_LINEAR, so a 0.2 px move per frame IS a 0.2 px move.
//
// The pan is measured against the slack at the SMALLEST zoom of the picture
// (constant for its whole life) and capped at KB_PAN_MAX: a wide 2.39 poster
// art has ~600 px of slack and panning across all of it was a fast slide.
// Since the zoom never goes below that smallest one, the capped pan always
// stays inside the picture.
void screensaver_kb_rect(const float kb[6], float p, float ar, float *x, float *y,
                      float *w, float *h) {
  double z = kb[0] + (double)(kb[1] - kb[0]) * p;
  double zMin = kb[0] < kb[1] ? kb[0] : kb[1];
  double px = kb[2] + (double)(kb[3] - kb[2]) * p;
  double py = kb[4] + (double)(kb[5] - kb[4]) * p;
  double bw = NV_SCREEN_W, bh, lx, ly, ww, hh;
  if (ar <= 0.0f) ar = 16.0f / 9.0f;
  bh = bw / ar;
  if (bh < NV_SCREEN_H) { bh = NV_SCREEN_H; bw = bh * ar; }
  lx = (bw * zMin - NV_SCREEN_W) * 0.5; if (lx > KB_PAN_MAX) lx = KB_PAN_MAX;
  ly = (bh * zMin - NV_SCREEN_H) * 0.5; if (ly > KB_PAN_MAX) ly = KB_PAN_MAX;
  ww = bw * z; hh = bh * z;
  *w = (float)ww; *h = (float)hh;
  *x = (float)((NV_SCREEN_W - ww) * 0.5 + px * lx);
  *y = (float)((NV_SCREEN_H - hh) * 0.5 + py * ly);
}
