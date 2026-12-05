#include "botoes.h"
#include "ajustes.h"
#include "anim.h"
#include "text.h"

// Resting surface of the primary: the floating panel's gray (0.055/0.058/
// 0.068) one step above, tinted toward blue the same way. Never #000 nor
// pure neutral gray — over the translucent panel pure neutral comes out greenish.
#define BT_REP_R 0.14f
#define BT_REP_G 0.15f
#define BT_REP_B 0.17f
// Resting text: 235, the same as the seals (badges.h). 255 over 0.15 vibrates.
#define BT_TEXTO_REP 235

void botao_luz(GfxRect r, float foco, float a) {
  float fr, fg, fb;
  GfxRect luz;
  if (foco < 0.01f) return;
  ajustes_acento(&fr, &fg, &fb);
  // 0.9x the height of slack on each side and alpha 0.35 x spring: the light of the
  // focused pill of the side menu, copied and not reinterpreted.
  luz.x = r.x - r.h * 0.9f; luz.y = r.y - r.h * 0.9f;
  luz.w = r.w + r.h * 1.8f; luz.h = r.h * 2.8f;
  gfx_rect(luz, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f, fr, fg, fb, 0.35f * foco * a);
}

// 1.6 GLASS: at rest a button is a light frosted veil with a thin bright rim
// (measured on Roro's recording of 1.6.18: "Next S5E19", "My list" and the
// round buttons are all translucent grey glass over the art); with focus it
// fills with the accent, as before.
static void superficieVidro(GfxRect r, float raio, float foco, float a) {
  float fr, fg, fb;
  ajustes_acento(&fr, &fg, &fb);
  if (foco < 0.99f) {
    gfx_cor(r, raio, 0.80f, 0.82f, 0.88f, 0.26f * (1.0f - foco) * a);
    gfx_anel(r, raio, 1.5f, 1, 1, 1, 0.24f * (1.0f - foco) * a);
  }
  if (foco > 0.01f) gfx_cor(r, raio, fr, fg, fb, foco * a);
}

float botao_largura(const char *rotulo, const char *icone, int primario) {
  TxtLinha l = txt_linha(TXT_DET_BOTAO, rotulo, 0, 0, 0, 255);
  float w = (float)l.w + (primario ? BOTAO_PAD_X : BOTAO_PAD_X2) * 2.0f;
  if (icone && icone[0]) w += BOTAO_ICONE + BOTAO_ICONE_GAP;
  return w;
}

int botao_superficie(GfxRect r, float foco, float a) {
  float fr, fg, fb, ti = ajustes_acento_tinta(&fr, &fg, &fb);
  botao_luz(r, foco, a);
  (void)fr; (void)fg; (void)fb;
  superficieVidro(r, 0.5f, foco, a);
  return foco >= 0.5f ? (int)(ti * 255.0f + 0.5f) : BT_TEXTO_REP;
}

void botao_pilula(GfxRect r, const char *rotulo, const char *icone,
                  float foco, int primario, int alinhar, float a) {
  float fr, fg, fb, ti = ajustes_acento_tinta(&fr, &fg, &fb);
  int emFoco = foco >= 0.5f;
  int c = emFoco ? (int)(ti * 255.0f + 0.5f) : BT_TEXTO_REP;
  float raio = 0.5f;
  TxtLinha l;
  float temIcone = (icone && icone[0]) ? 1.0f : 0.0f;
  float grupo, x0, padx = primario ? BOTAO_PAD_X : BOTAO_PAD_X2;

  if (primario) {
    botao_superficie(r, foco, a);
  } else {
    botao_luz(r, foco, a);
    // The core only exists to the extent of the focus; at rest it is the outline. The
    // ring thickness is a fraction of the HEIGHT (the SDF normalizes by it):
    // 1.5 px in 56 px.
    // (23/09) At rest there is also a core: the dark surface of the neighboring
    // circular ones (BT_REP), a little translucent. Outline only vanished over
    // light, colorful art — "Play from beginning" illegible over One Piece.
    superficieVidro(r, raio, foco, a);
  }

  l = txt_linha(TXT_DET_BOTAO, rotulo, c, c, c, 255);
  grupo = (float)l.w + temIcone * (BOTAO_ICONE + BOTAO_ICONE_GAP);
  x0 = alinhar ? r.x + padx : r.x + (r.w - grupo) * 0.5f;
  if (temIcone > 0.0f) {
    float ic = (float)c / 255.0f;
    GfxRect ig = { x0, r.y + (r.h - BOTAO_ICONE) * 0.5f, BOTAO_ICONE, BOTAO_ICONE };
    gfx_icone(ig, icone, ic, ic, ic, a);
    x0 += BOTAO_ICONE + BOTAO_ICONE_GAP;
  }
  txt_desenhar_alpha(l, x0, r.y + (r.h - (float)l.h) * 0.5f, a);
}

void botao_disco(GfxRect r, const char *icone, float foco, float a) {
  float fr, fg, fb, ti = ajustes_acento_tinta(&fr, &fg, &fb);
  float ic = foco >= 0.5f ? ti : 1.0f;
  // The glyph measures a third of the disc — proportion measured on the device (detail.h,
  // NV_DETW2_CIRC_GLIFO).
  float g = r.w * 0.333f;
  GfxRect ig = { r.x + (r.w - g) * 0.5f, r.y + (r.h - g) * 0.5f, g, g };
  botao_luz(r, foco, a);
  (void)fr; (void)fg; (void)fb;
  superficieVidro(r, 0.5f, foco, a);
  gfx_icone(ig, icone, ic, ic, ic, a);
}
