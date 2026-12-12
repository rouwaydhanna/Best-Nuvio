#include "missing_art.h"
#include "text.h"

void art_hue(const char *title_text, float *r, float *g, float *b) {
  unsigned h = 5381u;
  const char *s = (title_text && title_text[0]) ? title_text : "?";
  while (*s) h = h * 33u + (unsigned char)*s++;
  float hue = (float)(h % 360u) / 60.0f, sat = 0.42f, val = 0.62f;
  int i = (int)hue; float f = hue - (float)i;
  float p = val * (1 - sat), q = val * (1 - sat * f), t = val * (1 - sat * (1 - f));
  switch (i % 6) {
    case 0: *r = val; *g = t; *b = p; break;
    case 1: *r = q; *g = val; *b = p; break;
    case 2: *r = p; *g = val; *b = t; break;
    case 3: *r = p; *g = q; *b = val; break;
    case 4: *r = t; *g = p; *b = val; break;
    default: *r = val; *g = p; *b = q; break;
  }
}

void art_missing_draw(GfxRect r, float radius, const char *title_text, int name_str,
                           float alpha) {
  float cr, cg, cb;
  art_hue(title_text, &cr, &cg, &cb);
  gfx_color(r, radius, cr * 0.42f, cg * 0.42f, cb * 0.42f, alpha);
  gfx_rect(r, 0, GFX_VEIL, 0, 0, 0, radius, 0, 0, 0, 0.85f * alpha);
  if (name_str && title_text && title_text[0] && r.h >= r.w) {
    int big = r.w >= 340.0f;
    TxtStyle e = big ? TXT_TITLE3 : TXT_COND_CALLOUT;
    float lead = big ? 52.0f : 32.0f, pad = big ? 26.0f : 16.0f;
    float h = txt_block(e, title_text, 255, 255, 255, -1, 0, r.w - pad * 2.0f,
                        lead, 0.0f, 3);
    txt_block(e, title_text, 245, 245, 247, r.x + pad, r.y + r.h - pad - h,
              r.w - pad * 2.0f, lead, alpha, 3);
  }
}
