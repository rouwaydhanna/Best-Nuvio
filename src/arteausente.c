#include "arteausente.h"
#include "text.h"

void arte_matiz(const char *titulo, float *r, float *g, float *b) {
  unsigned h = 5381u;
  const char *s = (titulo && titulo[0]) ? titulo : "?";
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

void arte_ausente_desenhar(GfxRect r, float raio, const char *titulo, int nome,
                           float alpha) {
  float cr, cg, cb;
  arte_matiz(titulo, &cr, &cg, &cb);
  gfx_cor(r, raio, cr * 0.42f, cg * 0.42f, cb * 0.42f, alpha);
  gfx_rect(r, 0, GFX_VEU, 0, 0, 0, raio, 0, 0, 0, 0.85f * alpha);
  if (nome && titulo && titulo[0] && r.h >= r.w) {
    int grande = r.w >= 340.0f;
    TxtEstilo e = grande ? TXT_TITULO3 : TXT_COND_CALLOUT;
    float lead = grande ? 52.0f : 32.0f, pad = grande ? 26.0f : 16.0f;
    float h = txt_bloco(e, titulo, 255, 255, 255, -1, 0, r.w - pad * 2.0f,
                        lead, 0.0f, 3);
    txt_bloco(e, titulo, 245, 245, 247, r.x + pad, r.y + r.h - pad - h,
              r.w - pad * 2.0f, lead, alpha, 3);
  }
}
