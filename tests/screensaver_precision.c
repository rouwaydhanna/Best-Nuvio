// SCREENSAVER ZOOM AT THE TV'S PRECISION (Roro, 2026-12-08: "the
// screensaver is still shaky").
//
// The preview can't show this one: desktop GL ignores precision qualifiers.
// The TV's Mali runs `mediump` as real fp16, and GFX_SNAP's texture
// coordinate was mediump. This simulates, frame by frame at 60 fps, what each
// screen column samples from a 1920-wide art while protetor_kb moves it, once
// with the coordinate rounded to fp16 and once in fp32 (highp), and measures
// what the eye sees:
//   - how far a column's content moves in one frame (smooth zoom: a small,
//     steady fraction of a pixel);
//   - how many columns did not move AT ALL between two frames while the
//     picture is zooming (frozen, then jumping: the shake).
// fp32 must be smooth; fp16 must show the defect, otherwise this simulation
// no longer reproduces it and proves nothing.
#include "screensaver_kb.h"
#include "layout.h"
#include <math.h>
#include <stdio.h>

typedef struct { double biggerStep, frozen; } Measure;

static Measure measure(const float kb[6], int fp16) {
  enum { COLS = 1920, TEX = 1920 };
  static double ant[COLS];
  Measure m = { 0, 0 };
  long tot = 0, stopped = 0;
  int f, c;
  for (f = 0; f < 600; f++) {
    float x, y, w, h;
    screensaver_kb_rect(kb, screensaver_kb_step(f * 1000.0 / 60.0, 20000), 16.0f / 9.0f, &x, &y, &w, &h);
    for (c = 0; c < COLS; c++) {
      float uv = ((float)c + 0.5f - x) / w;          // the interpolated vUv
      double s = fp16 ? (double)(float)(_Float16)uv : (double)uv;
      s *= TEX;                                       // texel sampled
      if (f > 0) {
        double d = fabs(s - ant[c]) * (double)w / TEX; // in screen px
        if (d > m.biggerStep) m.biggerStep = d;
        tot++;
        if (d < 1e-9) stopped++;
      }
      ant[c] = s;
    }
  }
  m.frozen = (double)stopped / (double)tot;
  return m;
}

int main(void) {
  static const float KB[][6] = {
    { 1.04f, 1.21f, -0.6f,  0.8f,  0.5f, -0.5f },
    { 1.24f, 1.03f,  0.7f, -0.9f, -0.6f,  0.7f },
    { 1.03f, 1.24f,  0.0f,  0.0f,  0.0f,  0.0f },
  };
  int i, failures = 0;
  for (i = 0; i < 3; i++) {
    Measure hp = measure(KB[i], 0), mp = measure(KB[i], 1);
    printf("kb %d  highp: maior passo %.3f px, %4.1f%% parados | mediump(fp16): maior passo %.3f px, %4.1f%% parados\n",
           i, hp.biggerStep, 100 * hp.frozen, mp.biggerStep, 100 * mp.frozen);
    if (hp.biggerStep > 0.2 || hp.frozen > 0.01) { printf("FAILED: highp didn't come out smooth\n"); failures++; }
    if (mp.frozen < 0.5) { printf("FAILED: the fp16 simulation no longer reproduces the defect\n"); failures++; }
  }
  if (failures) return 1;
  printf("protetor_precisao: ok\n");
  return 0;
}
