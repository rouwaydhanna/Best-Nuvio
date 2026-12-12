#include "card_label.h"
#include "available.h"
#include "new_episode.h"
#include "gfx.h"

void card_watched_draw(const CatItem *ci, float x, float y, float w, float alpha) {
  // Fixed size and one fixed colour, not the accent (Roro, 2026-12-09): dark
  // graphite disc, light check, a faint light ring for dark posters.
  float d = 28.0f, mx = x + w - d - 12.0f, my = y + 12.0f;
  if (!ci || alpha <= 0.004f || !cat_item_watched(ci)) return;
  { GfxRect shadow = { mx, my + 2.0f, d, d };
    gfx_color(shadow, 0.5f, 0, 0, 0, 0.35f * alpha); }
  { GfxRect ring = { mx - 1.0f, my - 1.0f, d + 2.0f, d + 2.0f };
    gfx_color(ring, 0.5f, 1.0f, 1.0f, 1.0f, 0.22f * alpha); }
  { GfxRect disk = { mx, my, d, d };
    gfx_color(disk, 0.5f, 0.13f, 0.13f, 0.15f, 0.94f * alpha); }
  { float ic = 17.0f;
    GfxRect g = { mx + (d - ic) * 0.5f, my + (d - ic) * 0.5f, ic, ic };
    gfx_icon(g, "check", 0.92f, 0.92f, 0.94f, alpha); }
}

void card_labels(const CatItem *ci, float x, float y, float w, float h, float focus, float alpha) {
  if (!ci) return;
  card_watched_draw(ci, x, y, w, alpha);
  avail_draw(ci, x, y, w, focus, alpha);
  new_episode_draw(ci, x, y, w, h, alpha);
}
