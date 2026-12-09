#include "cartaorot.h"
#include "disponivel.h"
#include "novoep.h"
#include "gfx.h"

void cartao_visto_desenhar(const CatItem *ci, float x, float y, float w, float alfa) {
  // Fixed size and one fixed colour, not the accent (Roro, 2026-12-09): dark
  // graphite disc, light check, a faint light ring for dark posters.
  float d = 28.0f, mx = x + w - d - 12.0f, my = y + 12.0f;
  if (!ci || alfa <= 0.004f || !cat_item_visto(ci)) return;
  { GfxRect sombra = { mx, my + 2.0f, d, d };
    gfx_cor(sombra, 0.5f, 0, 0, 0, 0.35f * alfa); }
  { GfxRect anel = { mx - 1.0f, my - 1.0f, d + 2.0f, d + 2.0f };
    gfx_cor(anel, 0.5f, 1.0f, 1.0f, 1.0f, 0.22f * alfa); }
  { GfxRect disco = { mx, my, d, d };
    gfx_cor(disco, 0.5f, 0.13f, 0.13f, 0.15f, 0.94f * alfa); }
  { float ic = 17.0f;
    GfxRect g = { mx + (d - ic) * 0.5f, my + (d - ic) * 0.5f, ic, ic };
    gfx_icone(g, "check", 0.92f, 0.92f, 0.94f, alfa); }
}

void cartao_rotulos(const CatItem *ci, float x, float y, float w, float h, float foco, float alfa) {
  if (!ci) return;
  cartao_visto_desenhar(ci, x, y, w, alfa);
  disp_desenhar(ci, x, y, w, foco, alfa);
  novoep_desenhar(ci, x, y, w, h, alfa);
}
