#include "esqueleto.h"
#include "gfx.h"
#include "layout.h"
#include "ajustes.h"

void esq_barra(float x, float y, float w, float h, float a) {
  if (a <= 0.005f || w <= 0 || h <= 0) return;
  gfx_esqueleto((GfxRect){ x, y, w, h }, 0.5f, NV_COR_ESQUELETO_R,
                NV_COR_ESQUELETO_G, NV_COR_ESQUELETO_B, a);
}

void esq_fileira(float x, float y, float cw, float ch, float gap, int n,
                 float raioPx, float a) {
  esq_barra(x, y, 260.0f, 26.0f, a);
  float cy = y + 50.0f, raio = ch > 0 ? raioPx / ch : 0;
  for (int i = 0; i < n; i++) {
    float cx = x + i * (cw + gap);
    if (cx > NV_TELA_W) break;
    gfx_esqueleto((GfxRect){ cx, cy, cw, ch }, raio, NV_COR_ESQUELETO_R,
                  NV_COR_ESQUELETO_G, NV_COR_ESQUELETO_B, a);
  }
}

void esq_linhas(float x, float y, float w, int n, float ld, float a) {
  float h = ld * 0.55f;
  for (int i = 0; i < n; i++)
    esq_barra(x, y + i * ld + (ld - h) * 0.5f, i == n - 1 && n > 1 ? w * 0.62f : w, h, a);
}
