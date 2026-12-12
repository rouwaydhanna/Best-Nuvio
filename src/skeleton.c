#include "skeleton.h"
#include "gfx.h"
#include "layout.h"
#include "settings.h"

void left_bar(float x, float y, float w, float h, float a) {
  if (a <= 0.005f || w <= 0 || h <= 0) return;
  gfx_skeleton((GfxRect){ x, y, w, h }, 0.5f, NV_COLOR_SKELETON_R,
                NV_COLOR_SKELETON_G, NV_COLOR_SKELETON_B, a);
}

void left_row(float x, float y, float cw, float ch, float gap, int n,
                 float radiusPx, float a) {
  left_bar(x, y, 260.0f, 26.0f, a);
  float cy = y + 50.0f, radius = ch > 0 ? radiusPx / ch : 0;
  for (int i = 0; i < n; i++) {
    float cx = x + i * (cw + gap);
    if (cx > NV_SCREEN_W) break;
    gfx_skeleton((GfxRect){ cx, cy, cw, ch }, radius, NV_COLOR_SKELETON_R,
                  NV_COLOR_SKELETON_G, NV_COLOR_SKELETON_B, a);
  }
}

void left_lines(float x, float y, float w, int n, float ld, float a) {
  float h = ld * 0.55f;
  for (int i = 0; i < n; i++)
    left_bar(x, y + i * ld + (ld - h) * 0.5f, i == n - 1 && n > 1 ? w * 0.62f : w, h, a);
}
