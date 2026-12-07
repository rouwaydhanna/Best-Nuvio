// SCREENSAVER MOTION, FRAME BY FRAME (Roro, 2026-12-07: "the zoom is not
// smooth at all, it's very shaky").
//
// Walks protetor_kb_passo/protetor_kb_rect at 60 frames per second for every
// picture time in Settings, for zooms in and out and pans at the ends of the
// ranges protetor.c draws from, and checks what the eye sees:
//   1. the picture always covers the screen (no black edge, ever);
//   2. no edge moves more than a fraction of a pixel per frame (no jumps);
//   3. the speed is constant while the picture is on schedule, and changes
//      by a negligible amount per frame afterwards (no jerk, no sudden stop),
//      including the frame where the linear part hands over to the tail;
//   4. the step never goes back and never passes 1.
#include "protetor_kb.h"
#include "layout.h"
#include <math.h>
#include <stdio.h>

static int falhas;
#define CONFERE(c, ...) do { if (!(c)) { falhas++; if (falhas < 20) { printf("FALHA: "); printf(__VA_ARGS__); printf("\n"); } } } while (0)

static void bordas(const float kb[6], float p, float ar, double e[4]) {
  float x, y, w, h;
  protetor_kb_rect(kb, p, ar, &x, &y, &w, &h);
  e[0] = x; e[1] = y; e[2] = x + w; e[3] = y + h;
}

int main(void) {
  static const int TROCAS[] = { 10000, 20000, 30000, 60000 };
  // Extremes of sortear()'s ranges in protetor.c, both zoom directions.
  static const float KB[][6] = {
    { 1.03f, 1.24f, -0.7f,  0.9f, -0.6f,  0.7f },
    { 1.24f, 1.03f,  0.7f, -0.9f,  0.6f, -0.7f },
    { 1.06f, 1.18f,  0.0f,  0.0f,  0.0f,  0.0f },
    { 1.18f, 1.06f, -0.7f,  0.7f,  0.6f, -0.6f },
    { 1.00f, 1.00f,  0.0f,  0.0f,  0.0f,  0.0f },   // reduced animations
  };
  static const float ARS[] = { 16.0f / 9.0f, 1.85f, 2.39f, 1.5f };
  const double quadro = 1000.0 / 60.0;
  int it, ik, ia;
  double piorPasso = 0, piorJerk = 0;
  for (it = 0; it < 4; it++)
    for (ik = 0; ik < (int)(sizeof KB / sizeof *KB); ik++)
      for (ia = 0; ia < 4; ia++) {
        double ant[4], vAnt[4] = {0}, pAnt = -1;
        int temAnt = 0, temV = 0, q, k;
        // ten minutes on one picture: the case where every next one is late
        for (q = 0; q * quadro <= 600000.0; q++) {
          double ms = q * quadro, e[4];
          float p = protetor_kb_passo(ms, TROCAS[it]);
          CONFERE(p >= pAnt, "passo voltou em %.0f ms", ms);
          CONFERE(p <= 1.0f, "passo passou de 1 em %.0f ms", ms);
          pAnt = p;
          bordas(KB[ik], p, ARS[ia], e);
          CONFERE(e[0] <= 0.001 && e[1] <= 0.001 && e[2] >= NV_TELA_W - 0.001 &&
                  e[3] >= NV_TELA_H - 0.001,
                  "borda preta: troca %d kb %d ar %.2f em %.0f ms (%.2f %.2f %.2f %.2f)",
                  TROCAS[it], ik, ARS[ia], ms, e[0], e[1], e[2], e[3]);
          if (temAnt) {
            double v[4];
            for (k = 0; k < 4; k++) {
              v[k] = e[k] - ant[k];
              if (fabs(v[k]) > piorPasso) piorPasso = fabs(v[k]);
              CONFERE(fabs(v[k]) < 0.5, "salto de %.3f px num quadro em %.0f ms", v[k], ms);
              if (temV) {
                double j = fabs(v[k] - vAnt[k]);
                if (j > piorJerk) piorJerk = j;
                // Constant speed up to float rounding of the edge
                // (~0.0002 px at 2000 px); the tail eases by far less than a
                // visible amount. The old clamp stopped dead: ~0.3 px/frame.
                CONFERE(j < 0.002,
                        "velocidade mudou %.5f px/quadro em %.0f ms (troca %d)", j, ms, TROCAS[it]);
              }
              vAnt[k] = v[k];
            }
            temV = 1;
          }
          for (k = 0; k < 4; k++) ant[k] = e[k];
          temAnt = 1;
        }
      }
  printf("protetor_movimento: maior passo %.3f px/quadro, maior variacao de velocidade %.5f px/quadro\n",
         piorPasso, piorJerk);
  if (falhas) { printf("%d falha(s)\n", falhas); return 1; }
  printf("protetor_movimento: ok\n");
  return 0;
}
