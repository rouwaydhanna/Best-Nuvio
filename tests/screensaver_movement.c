// SCREENSAVER MOTION, FRAME BY FRAME (Roro, 2026-12-07: "the zoom is not
// smooth at all, it's very shaky").
//
// Walks screensaver_kb_step/screensaver_kb_rect at 60 frames per second for every
// picture time in Settings, for zooms in and out and pans at the ends of the
// ranges screensaver.c draws from, and checks what the eye sees:
//   1. the picture always covers the screen (no black edge, ever);
//   2. no edge moves more than a fraction of a pixel per frame (no jumps);
//   3. the speed is constant while the picture is on schedule, and changes
//      by a negligible amount per frame afterwards (no jerk, no sudden stop),
//      including the frame where the linear part hands over to the tail;
//   4. the step never goes back and never passes 1.
#include "screensaver_kb.h"
#include "layout.h"
#include <math.h>
#include <stdio.h>

static int failures;
#define CHECK(c, ...) do { if (!(c)) { failures++; if (failures < 20) { printf("FAILED: "); printf(__VA_ARGS__); printf("\n"); } } } while (0)

static void borders(const float kb[6], float p, float ar, double e[4]) {
  float x, y, w, h;
  screensaver_kb_rect(kb, p, ar, &x, &y, &w, &h);
  e[0] = x; e[1] = y; e[2] = x + w; e[3] = y + h;
}

int main(void) {
  static const int SWAPS[] = { 10000, 20000, 30000, 60000 };
  // Extremes of draw()'s ranges in screensaver.c, both zoom directions.
  static const float KB[][6] = {
    { 1.03f, 1.24f, -0.7f,  0.9f, -0.6f,  0.7f },
    { 1.24f, 1.03f,  0.7f, -0.9f,  0.6f, -0.7f },
    { 1.06f, 1.18f,  0.0f,  0.0f,  0.0f,  0.0f },
    { 1.18f, 1.06f, -0.7f,  0.7f,  0.6f, -0.6f },
    { 1.00f, 1.00f,  0.0f,  0.0f,  0.0f,  0.0f },   // reduced animations
  };
  static const float ARS[] = { 16.0f / 9.0f, 1.85f, 2.39f, 1.5f };
  const double frame_ = 1000.0 / 60.0;
  int it, ik, would;
  double worstStep = 0, worstJerk = 0;
  for (it = 0; it < 4; it++)
    for (ik = 0; ik < (int)(sizeof KB / sizeof *KB); ik++)
      for (would = 0; would < 4; would++) {
        double ant[4], vAnt[4] = {0}, pAnt = -1;
        int hasAnt = 0, hasV = 0, q, k;
        // ten minutes on one picture: the case where every next one is late
        for (q = 0; q * frame_ <= 600000.0; q++) {
          double ms = q * frame_, e[4];
          float p = screensaver_kb_step(ms, SWAPS[it]);
          CHECK(p >= pAnt, "passo voltou em %.0f ms", ms);
          CHECK(p <= 1.0f, "passo passou de 1 em %.0f ms", ms);
          pAnt = p;
          borders(KB[ik], p, ARS[would], e);
          CHECK(e[0] <= 0.001 && e[1] <= 0.001 && e[2] >= NV_SCREEN_W - 0.001 &&
                  e[3] >= NV_SCREEN_H - 0.001,
                  "borda preta: troca %d kb %d ar %.2f em %.0f ms (%.2f %.2f %.2f %.2f)",
                  SWAPS[it], ik, ARS[would], ms, e[0], e[1], e[2], e[3]);
          if (hasAnt) {
            double v[4];
            for (k = 0; k < 4; k++) {
              v[k] = e[k] - ant[k];
              if (fabs(v[k]) > worstStep) worstStep = fabs(v[k]);
              CHECK(fabs(v[k]) < 0.5, "salto de %.3f px num quadro em %.0f ms", v[k], ms);
              if (hasV) {
                double j = fabs(v[k] - vAnt[k]);
                if (j > worstJerk) worstJerk = j;
                // Constant speed up to float rounding of the edge
                // (~0.0002 px at 2000 px); the tail eases by far less than a
                // visible amount. The old clamp stopped dead: ~0.3 px/frame.
                CHECK(j < 0.002,
                        "velocidade mudou %.5f px/quadro em %.0f ms (troca %d)", j, ms, SWAPS[it]);
              }
              vAnt[k] = v[k];
            }
            hasV = 1;
          }
          for (k = 0; k < 4; k++) ant[k] = e[k];
          hasAnt = 1;
        }
      }
  printf("protetor_movimento: maior passo %.3f px/quadro, maior variacao de velocidade %.5f px/quadro\n",
         worstStep, worstJerk);
  if (failures) { printf("%d failure(s)\n", failures); return 1; }
  printf("protetor_movimento: ok\n");
  return 0;
}
