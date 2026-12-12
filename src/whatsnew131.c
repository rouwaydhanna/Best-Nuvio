// Card of NOVIDADES OF 1.3.1 — one page: the art got faster, and the
// card says HOW MUCH, because it was measured.
//
// WHY IT EXISTS: the rule in RELEASE.md, and a conscious exception to another
// house rule — "no 'faster' on screen without measurement". Here the
// numbers ARE the measurement, made on the owner's OLED65C9 on 19/09/2026 with the
// "[tex] decode lento" line from the log, before and after, in the same navigation. A number that
// was not measured does not go in; that is why the title sheet (two parallel
// threads) is described without a figure — the TV's network was degraded on the day of the measurement.
//
// THE FIGURE is three "before/after" bars, drawn with gfx_color. There is no
// SVG in the app; it is the same mold as whatsnew13.c.
//
// THE MARKER IS PER CONTENT: "novidades-131.txt".
#include "whatsnew131.h"
#include "data.h"
#include "settings.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "lang.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define N131_FILE "novidades-131.txt"
#define N131_W        1440.0f
#define N131_H         800.0f
#define N131_X        ((NV_SCREEN_W - N131_W) * 0.5f)
#define N131_Y        ((NV_SCREEN_H - N131_H) * 0.5f)
#define N131_PAD        64.0f
#define N131_FIG_W     620.0f
#define N131_TXT_X     (N131_X + N131_PAD + N131_FIG_W + 56.0f)
#define N131_TXT_W     (N131_X + N131_W - N131_PAD - N131_TXT_X)
#define N131_FEAT_H    124.0f
#define N131_FEAT_ICO   64.0f
#define N131_OPEN_MS  280.0f
#define N131_CLOSE_MS 160.0f

static int   is_open, decided;
static float entry;

int whatsnew131_is_open(void) { return is_open; }
static void markWatched(void) { data_write(N131_FILE, "1\n"); }
void whatsnew131_open(void) { is_open = 1; decided = 1; entry = 1.0f; }

void whatsnew131_first_turn(void) {
  char *s;
  if (decided) return;
  decided = 1;
  s = data_read(N131_FILE);
  if (s) { free(s); return; }
  is_open = 1; entry = 0.0f;
}

static void close_(void) { is_open = 0; markWatched(); }

void whatsnew131_event(const SDL_Event *e) {
  SDL_Keycode k;
  if (!is_open || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE ||
      k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
    close_();
    return;
  }
}

void whatsnew131_update(float dt, Uint32 now) {
  (void)now;
  if (!is_open && entry < 0.002f) { entry = 0.0f; return; }
  if (settings_animations_reduced()) { entry = is_open ? 1.0f : 0.0f; return; }
  entry = anim_ramp(entry, is_open ? 1.0f : 0.0f, dt,
                       is_open ? N131_OPEN_MS : N131_CLOSE_MS);
}

// --- FIGURE: three measurements, before and after ---------------------------

// One measurement: label, before value, after value, and the bars in
// proportion. `escala` is the value that fills the bar (the "before" is always 100%).
static float measurement(float x, float y, float w, const char *label2,
                     const char *before, const char *after, float ratio, float a) {
  float ar, ag, ab, bw = w - 150.0f, h = 14.0f;
  settings_accent(&ar, &ag, &ab);
  { TxtLine t = txt_line(TXT_BODY, i18n(label2), 230, 232, 238, 255);
    txt_draw_alpha(t, x, y, a); }
  y += 40.0f;
  // Antes: barra cinza cheia.
  gfx_color((GfxRect){ x, y, bw, h }, 0.5f, 0.28f, 0.29f, 0.33f, a * 0.9f);
  { TxtLine t = txt_line(TXT_CAPTION2, before, 170, 174, 184, 255);
    txt_draw_alpha(t, x + bw + 14.0f, y - 6.0f, a); }
  y += 26.0f;
  // After: accent bar, in the measured proportion (never smaller than 6 px, so
  // the "12 ms" does not vanish next to the "1212").
  { float dw = bw * ratio; if (dw < 6.0f) dw = 6.0f;
    gfx_color((GfxRect){ x, y, dw, h }, 0.5f, ar, ag, ab, a); }
  { TxtLine t = txt_line(TXT_CAPTION2, after, 246, 247, 252, 255);
    txt_draw_alpha(t, x + bw + 14.0f, y - 6.0f, a); }
  return y + 46.0f;
}

static void figMeasurements(float x, float y, float a) {
  { TxtLine t = txt_line(TXT_CAPTION2, i18n("MEASURED ON A 2019 LG C9"), 120, 124, 134, 255);
    txt_draw_alpha(t, x, y, a * 0.9f); }
  y += 34.0f;
  y = measurement(x, y, N131_FIG_W, "Shrinking an image from 2560 to 1920",
              "1.212 ms", "12 ms", 12.0f / 1212.0f, a);
  y = measurement(x, y, N131_FIG_W, "Decodes over 250 ms on one pass through Home",
              i18n("dezenas"), i18n("zero"), 0.0f, a);
  y = measurement(x, y, N131_FIG_W, "Downloads when opening a title",
              "1", "0", 0.0f, a);
  (void)y;
}

// --- COLUNA DE RECURSOS -----------------------------------------------------

static float feature(float x, float y, float w, const char *icon,
                     const char *ttl, const char *desc, float a) {
  gfx_color((GfxRect){ x, y + 6.0f, N131_FEAT_ICO, N131_FEAT_ICO },
          0.5f, 0.13f, 0.15f, 0.19f, a);
  gfx_icon((GfxRect){ x + 15.0f, y + 21.0f, 34.0f, 34.0f },
            icon, 0.62f, 0.80f, 0.96f, a);
  { TxtLine t = txt_line_cut(TXT_CALLOUT, i18n(ttl), 246, 247, 252, 255,
                                 w - N131_FEAT_ICO - 20.0f);
    txt_draw_alpha(t, x + N131_FEAT_ICO + 20.0f, y + 4.0f, a); }
  { float h = txt_block(TXT_CAPTION, i18n(desc), 176, 180, 190,
                        x + N131_FEAT_ICO + 20.0f, y + 40.0f,
                        w - N131_FEAT_ICO - 20.0f, 27.0f, a * 0.95f, 3);
    return h > N131_FEAT_H - 40.0f ? h + 40.0f : N131_FEAT_H; }
}

void whatsnew131_draw(Uint32 now) {
  float a = anim_smooth(entry), dy, y;
  (void)now;
  if (entry < 0.002f) return;

  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0.0f, 0, 0, 0, 0.72f * entry);
  dy = (1.0f - a) * 36.0f;
  // FLOATING CARD in the "new look" (menu.c, 21/09/2026): 28 px corners
  // by the shorter side (the height), translucent background and ONE diffuse light in the
  // highlight color coming in from the top-left corner, attached to the card's corners
  // (GFX_LIGHT). With the full-screen veil already paid for, it is the last big layer here.
  { GfxRect p = { N131_X, N131_Y + dy, N131_W, N131_H };
    float ar, ag, ab; settings_accent(&ar, &ag, &ab);
    gfx_color(p, 28.0f / N131_H, 0.055f, 0.058f, 0.068f, 0.94f * a);
    gfx_light_corner(p, 28.0f / N131_H, N131_H * 0.1f, -N131_H * 0.1f, N131_H * 0.65f, ar, ag, ab, 0.22f * a);
    gfx_crop(N131_X, N131_Y + dy, N131_W, N131_H); }

  { float fx = N131_X + N131_PAD, fy = N131_Y + dy + 176.0f;
    { TxtLine t = txt_line(TXT_CAPTION2, i18n("NEW IN 1.3.1"), 150, 154, 165, 255);
      txt_draw_alpha(t, fx, N131_Y + dy + 64.0f, a * 0.92f); }
    { TxtLine t = txt_line_cut(TXT_TITLE3, i18n("Artwork got faster"),
                                   246, 247, 252, 255, N131_FIG_W + 40.0f);
      txt_draw_alpha(t, fx, N131_Y + dy + 96.0f, a); }
    figMeasurements(fx, fy, a); }

  y = N131_Y + dy + 96.0f;
  { float fx = N131_TXT_X, fw = N131_TXT_W;
    y += feature(fx, y, fw, "aspecto",
          "Decoded at the right size",
          "A 1920 backdrop for a 736 card leaves the decoder with a quarter of the pixels. Shrinking up to 2× now costs milliseconds.", a);
    y += feature(fx, y, fw, "play",
          "Opening a title downloads nothing",
          "The hero and the title page use the card's own file, just larger. They used to fetch another image on every open.", a);
    y += feature(fx, y, fw, "menu_settings",
          "Image quality, in Settings",
          "Default uses the card's file. High asks TMDB for the original, which arrives at 1920 through the same decode. Low shrinks stills and logos.", a);
    y += feature(fx, y, fw, "fluxo",
          "Title details in parallel",
          "Trakt and TMDB are queried at the same time, over connections kept open between titles — no handshake again.", a);
  }

  { TxtLine t = txt_line_cut(TXT_CAPTION2, i18n("OK to start"),
                                 140, 144, 154, 255, N131_TXT_W);
    txt_draw_alpha(t, N131_TXT_X, N131_Y + dy + N131_H - 62.0f, a * 0.85f); }
  gfx_no_crop();
}
