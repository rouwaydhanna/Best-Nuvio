#include "buttons.h"
#include "settings.h"
#include "anim.h"
#include "text.h"

// Resting surface of the primary: the floating panel's gray (0.055/0.058/
// 0.068) one step above, tinted toward blue the same way. Never #000 nor
// pure neutral gray — over the translucent panel pure neutral comes out greenish.
#define BT_REP_R 0.14f
#define BT_REP_G 0.15f
#define BT_REP_B 0.17f
// Resting text: 235, the same as the seals (badges.h). 255 over 0.15 vibrates.
#define BT_TEXT_REP 235

void button_light(GfxRect r, float focus, float a) {
  float fr, fg, fb;
  GfxRect light;
  if (focus < 0.01f) return;
  settings_accent(&fr, &fg, &fb);
  // 0.9x the height of slack on each side and alpha 0.35 x spring: the light of the
  // focused pill of the side menu, copied and not reinterpreted.
  light.x = r.x - r.h * 0.9f; light.y = r.y - r.h * 0.9f;
  light.w = r.w + r.h * 1.8f; light.h = r.h * 2.8f;
  gfx_rect(light, 0, GFX_SHADOW, 1.0f, 0, 0, 0.5f, fr, fg, fb, 0.35f * focus * a);
}

// 1.6 GLASS: at rest a button is a light frosted veil with a thin bright rim
// (measured on Roro's recording of 1.6.18: "Next S5E19", "My list" and the
// round buttons are all translucent grey glass over the art); with focus it
// fills with the accent, as before.
static void surfaceGlass(GfxRect r, float radius, float focus, float a) {
  float fr, fg, fb;
  settings_accent(&fr, &fg, &fb);
  if (focus < 0.99f) {
    gfx_color(r, radius, 0.80f, 0.82f, 0.88f, 0.26f * (1.0f - focus) * a);
    gfx_ring(r, radius, 1.5f, 1, 1, 1, 0.24f * (1.0f - focus) * a);
  }
  if (focus > 0.01f) gfx_color(r, radius, fr, fg, fb, focus * a);
}

float button_width(const char *label2, const char *icon, int primary) {
  TxtLine l = txt_line(TXT_DET_BUTTON, label2, 0, 0, 0, 255);
  float w = (float)l.w + (primary ? BUTTON_PAD_X : BUTTON_PAD_X2) * 2.0f;
  if (icon && icon[0]) w += BUTTON_ICON + BUTTON_ICON_GAP;
  return w;
}

int button_surface(GfxRect r, float focus, float a) {
  float fr, fg, fb, ti = settings_accent_ink(&fr, &fg, &fb);
  button_light(r, focus, a);
  (void)fr; (void)fg; (void)fb;
  surfaceGlass(r, 0.5f, focus, a);
  return focus >= 0.5f ? (int)(ti * 255.0f + 0.5f) : BT_TEXT_REP;
}

void button_pill(GfxRect r, const char *label2, const char *icon,
                  float focus, int primary, int align, float a) {
  float fr, fg, fb, ti = settings_accent_ink(&fr, &fg, &fb);
  int emFocus = focus >= 0.5f;
  int c = emFocus ? (int)(ti * 255.0f + 0.5f) : BT_TEXT_REP;
  float radius = 0.5f;
  TxtLine l;
  float hasIcon = (icon && icon[0]) ? 1.0f : 0.0f;
  float group2, x0, padx = primary ? BUTTON_PAD_X : BUTTON_PAD_X2;

  if (primary) {
    button_surface(r, focus, a);
  } else {
    button_light(r, focus, a);
    // The core only exists to the extent of the focus; at rest it is the outline. The
    // ring thickness is a fraction of the HEIGHT (the SDF normalizes by it):
    // 1.5 px in 56 px.
    // (23/09) At rest there is also a core: the dark surface of the neighboring
    // circular ones (BT_REP), a little translucent. Outline only vanished over
    // light, colorful art — "Play from beginning" illegible over One Piece.
    surfaceGlass(r, radius, focus, a);
  }

  // INK FOLLOWS THE SPRING, NOT A STEP AT 0.5. The surface already eased in
  // with `foco`, but label and icon flipped colour in one frame halfway
  // through, which read as a jump (Roro, 1.5.62: focus on the title page
  // "jumps through the navigation", unlike the player). Two cached rasters
  // (rest and focus ink) crossfade; the icon colour is just mixed.
  (void)c; (void)emFocus;
  { float k = focus < 0.0f ? 0.0f : (focus > 1.0f ? 1.0f : focus);
    int cf = (int)(ti * 255.0f + 0.5f);
    TxtLine lr = txt_line(TXT_DET_BUTTON, label2, BT_TEXT_REP, BT_TEXT_REP,
                            BT_TEXT_REP, 255);
    l = lr;
    group2 = (float)l.w + hasIcon * (BUTTON_ICON + BUTTON_ICON_GAP);
    x0 = align ? r.x + padx : r.x + (r.w - group2) * 0.5f;
    if (hasIcon > 0.0f) {
      float ic = ((float)BT_TEXT_REP + ((float)cf - (float)BT_TEXT_REP) * k) / 255.0f;
      GfxRect ig = { x0, r.y + (r.h - BUTTON_ICON) * 0.5f, BUTTON_ICON, BUTTON_ICON };
      gfx_icon(ig, icon, ic, ic, ic, a);
      x0 += BUTTON_ICON + BUTTON_ICON_GAP;
    }
    { float ly = r.y + (r.h - (float)l.h) * 0.5f;
      if (k < 0.99f) txt_draw_alpha(lr, x0, ly, a * (1.0f - k));
      if (k > 0.01f) {
        TxtLine lf = txt_line(TXT_DET_BUTTON, label2, cf, cf, cf, 255);
        txt_draw_alpha(lf, x0, ly, a * k);
      } } }
}

void button_disk(GfxRect r, const char *icon, float focus, float a) {
  float fr, fg, fb, ti = settings_accent_ink(&fr, &fg, &fb);
  float k = focus < 0.0f ? 0.0f : (focus > 1.0f ? 1.0f : focus);
  float ic = 1.0f + (ti - 1.0f) * k;   // eases with the surface (see button_pill)
  // The glyph measures a third of the disc — proportion measured on the device (detail.h,
  // NV_DETW2_CIRC_GLYPH).
  float g = r.w * 0.333f;
  GfxRect ig = { r.x + (r.w - g) * 0.5f, r.y + (r.h - g) * 0.5f, g, g };
  button_light(r, focus, a);
  (void)fr; (void)fg; (void)fb;
  surfaceGlass(r, 0.5f, focus, a);
  gfx_icon(ig, icon, ic, ic, ic, a);
}
