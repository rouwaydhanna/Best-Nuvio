#include "card_label.h"
#include "available.h"
#include "new_episode.h"
#include "gfx.h"

// THE watched mark, the same everywhere: dark graphite disc, light check, a
// faint light ring for dark pictures (Roro, 2026-12-09: no white disc).
void card_watched_disc(float x, float y, float d, float alpha) {
  float ic = d * 0.607f;
  gfx_color((GfxRect){ x, y + 2.0f, d, d }, 0.5f, 0, 0, 0, 0.35f * alpha);
  gfx_color((GfxRect){ x - 1.0f, y - 1.0f, d + 2.0f, d + 2.0f }, 0.5f, 1.0f, 1.0f, 1.0f, 0.22f * alpha);
  gfx_color((GfxRect){ x, y, d, d }, 0.5f, 0.13f, 0.13f, 0.15f, 0.94f * alpha);
  gfx_icon((GfxRect){ x + (d - ic) * 0.5f, y + (d - ic) * 0.5f, ic, ic }, "check",
           0.92f, 0.92f, 0.94f, alpha);
}

void card_watched_draw(const CatItem *ci, float x, float y, float w, float alpha) {
  // Fixed size, not the accent (Roro, 2026-12-09).
  float d = 28.0f;
  if (!ci || alpha <= 0.004f || !cat_item_watched(ci)) return;
  card_watched_disc(x + w - d - 12.0f, y + 12.0f, d, alpha);
}

void card_labels(const CatItem *ci, float x, float y, float w, float h, float focus, float alpha) {
  if (!ci) return;
  card_watched_draw(ci, x, y, w, alpha);
  avail_draw(ci, x, y, w, focus, alpha);
  new_episode_draw(ci, x, y, w, h, alpha);
}
