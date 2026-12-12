// Card of NOVIDADES OF 1.3 — one page: IPTV via Xtream Codes.
//
// WHY IT EXISTS: the rule in RELEASE.md. 1.3 opens a door that did not exist
// — Xtream server, user and password in Settings, and the channels in the TV Guide
// — and whoever arrived with "I pasted my Xtream address and nothing happens" needs to
// know there is now a proper place for it, and that the earlier field was the Stalker
// portal's (MAC).
//
// THE MOLD IS whatsnew12.c's, reduced to one page: central card, figure
// on the left with gfx.h's primitives, feature column on the right. Copied
// and not called because the functions there are `static`, and one card must not be able to
// break the other.
//
// THE MARKER IS PER CONTENT: "novidades-13.txt". Whoever saw 1.2's and not this one
// sees only this one.
#include "whatsnew13.h"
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

#define N13_FILE "novidades-13.txt"
#define N13_W        1440.0f
#define N13_H         800.0f
#define N13_X        ((NV_SCREEN_W - N13_W) * 0.5f)
#define N13_Y        ((NV_SCREEN_H - N13_H) * 0.5f)
#define N13_PAD        64.0f
#define N13_FIG_W     620.0f
#define N13_TXT_X     (N13_X + N13_PAD + N13_FIG_W + 56.0f)
#define N13_TXT_W     (N13_X + N13_W - N13_PAD - N13_TXT_X)
#define N13_FEAT_H    124.0f
#define N13_FEAT_ICO   64.0f
#define N13_OPEN_MS  280.0f
#define N13_CLOSE_MS 160.0f

static int   is_open, decided;
static float entry;

int whatsnew13_is_open(void) { return is_open; }
static void markWatched(void) { data_write(N13_FILE, "1\n"); }

void whatsnew13_open(void) { is_open = 1; decided = 1; entry = 1.0f; }

void whatsnew13_first_turn(void) {
  char *s;
  if (decided) return;
  decided = 1;
  s = data_read(N13_FILE);
  if (s) { free(s); return; }
  is_open = 1; entry = 0.0f;
}

static void close_(void) { is_open = 0; markWatched(); }

void whatsnew13_event(const SDL_Event *e) {
  SDL_Keycode k;
  if (!is_open || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE ||
      k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
    close_();
    return;
  }
  // Arrows swallowed: leaking would move the home's focus from under the card.
}

void whatsnew13_update(float dt, Uint32 now) {
  (void)now;
  if (!is_open && entry < 0.002f) { entry = 0.0f; return; }
  if (settings_animations_reduced()) { entry = is_open ? 1.0f : 0.0f; return; }
  entry = anim_ramp(entry, is_open ? 1.0f : 0.0f, dt,
                       is_open ? N13_OPEN_MS : N13_CLOSE_MS);
}

// --- FIGURE: three Settings rows and one guide row -------------------------

static void focusPill(GfxRect r, float radiusPx, float a) {
  gfx_color(r, radiusPx / (r.h > 0 ? r.h : 1.0f), 0.96f, 0.96f, 0.97f, a);
}

static void lineSetting(float x, float y, const char *label2, const char *value,
                        int focus, float a) {
  const float H = 62.0f;
  GfxRect bg = { x, y, N13_FIG_W, H };
  if (focus) focusPill(bg, 10.0f, a);
  else      gfx_color(bg, 0.16f, 0.11f, 0.12f, 0.14f, a * 0.9f);
  { TxtLine t = txt_line(TXT_BODY, i18n(label2), focus ? 20 : 230, focus ? 21 : 232,
                           focus ? 25 : 238, 255);
    txt_draw_alpha(t, x + 18.0f, y + 17.0f, a); }
  { TxtLine t = txt_line(TXT_BODY, value, focus ? 80 : 150, focus ? 82 : 154,
                           focus ? 90 : 165, 255);
    txt_draw_alpha(t, x + N13_FIG_W - 18.0f - t.w, y + 17.0f, a * 0.95f); }
}

static void figXtream(float x, float y, float a) {
  const float H = 62.0f, GAP = 8.0f;
  int i;
  // The server value is fictitious on purpose: a real address on screen
  // would be a real address in a photo. The password is only dots, as on the screen.
  lineSetting(x, y,                    "Xtream server", "meu-servidor.tv:8080", 1, a);
  lineSetting(x, y + (H + GAP),        "Xtream username",  "joao",  0, a);
  lineSetting(x, y + 2.0f * (H + GAP), "Xtream password",    "\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2", 0, a);
  // One guide row, with the channels the server sent.
  { float ly = y + 3.0f * (H + GAP) + 26.0f;
    static const char *CATS[3] = { "Sports", "News", "Movies" };
    { TxtLine t = txt_line(TXT_CAPTION2, i18n("IN THE TV GUIDE"), 120, 124, 134, 255);
      txt_draw_alpha(t, x, ly, a * 0.9f); }
    ly += 30.0f;
    for (i = 0; i < 3; i++) {
      float cx = x + (float)i * ((N13_FIG_W - 2.0f * 12.0f) / 3.0f + 12.0f);
      float cw = (N13_FIG_W - 2.0f * 12.0f) / 3.0f;
      gfx_color((GfxRect){ cx, ly, cw, 96.0f }, 0.10f, 0.13f, 0.15f, 0.19f, a * 0.95f);
      { TxtLine t = txt_line(TXT_CAPTION2, i18n(CATS[i]), 200, 203, 212, 255);
        txt_draw_alpha(t, cx + 14.0f, ly + 12.0f, a); }
      // Three "channels" per category, only bars: real names would be real
      // brands, and the card is not an ad for any provider.
      { int k;
        for (k = 0; k < 3; k++)
          gfx_color((GfxRect){ cx + 14.0f, ly + 42.0f + (float)k * 16.0f,
                             cw * (0.40f + 0.18f * (float)((k + i) % 3)), 8.0f },
                  0.5f, 0.30f, 0.32f, 0.38f, a * 0.9f); }
    } }
}

// --- COLUNA DE RECURSOS -----------------------------------------------------

static float feature(float x, float y, float w, const char *icon,
                     const char *ttl, const char *desc, float a) {
  gfx_color((GfxRect){ x, y + 6.0f, N13_FEAT_ICO, N13_FEAT_ICO },
          0.5f, 0.13f, 0.15f, 0.19f, a);
  gfx_icon((GfxRect){ x + 15.0f, y + 21.0f, 34.0f, 34.0f },
            icon, 0.62f, 0.80f, 0.96f, a);
  { TxtLine t = txt_line_cut(TXT_CALLOUT, i18n(ttl), 246, 247, 252, 255,
                                 w - N13_FEAT_ICO - 20.0f);
    txt_draw_alpha(t, x + N13_FEAT_ICO + 20.0f, y + 4.0f, a); }
  { float h = txt_block(TXT_CAPTION, i18n(desc), 176, 180, 190,
                        x + N13_FEAT_ICO + 20.0f, y + 40.0f,
                        w - N13_FEAT_ICO - 20.0f, 27.0f, a * 0.95f, 3);
    return h > N13_FEAT_H - 40.0f ? h + 40.0f : N13_FEAT_H; }
}

void whatsnew13_draw(Uint32 now) {
  float a = anim_smooth(entry), dy, y;
  (void)now;
  if (entry < 0.002f) return;

  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0.0f, 0, 0, 0, 0.72f * entry);
  dy = (1.0f - a) * 36.0f;
  // FLOATING CARD in the "new look" (menu.c, 21/09/2026): 28 px corners
  // by the shorter side (the height), translucent background and ONE diffuse light in the
  // highlight color coming in from the top-left corner, attached to the card's corners
  // (GFX_LIGHT). With the full-screen veil already paid for, it is the last big layer here.
  { GfxRect p = { N13_X, N13_Y + dy, N13_W, N13_H };
    float ar, ag, ab; settings_accent(&ar, &ag, &ab);
    gfx_color(p, 28.0f / N13_H, 0.055f, 0.058f, 0.068f, 0.94f * a);
    gfx_light_corner(p, 28.0f / N13_H, N13_H * 0.1f, -N13_H * 0.1f, N13_H * 0.65f, ar, ag, ab, 0.22f * a);
    gfx_crop(N13_X, N13_Y + dy, N13_W, N13_H); }

  { float fx = N13_X + N13_PAD, fy = N13_Y + dy + 176.0f;
    { TxtLine t = txt_line(TXT_CAPTION2, i18n("NEW IN 1.3"), 150, 154, 165, 255);
      txt_draw_alpha(t, fx, N13_Y + dy + 64.0f, a * 0.92f); }
    { TxtLine t = txt_line_cut(TXT_TITLE3, i18n("Your IPTV list, via Xtream"),
                                   246, 247, 252, 255, N13_FIG_W + 40.0f);
      txt_draw_alpha(t, fx, N13_Y + dy + 96.0f, a); }
    figXtream(fx, fy, a); }

  y = N13_Y + dy + 96.0f;
  { float fx = N13_TXT_X, fw = N13_TXT_W;
    y += feature(fx, y, fw, "menu_settings",
          "Server, username and password",
          "In Settings › Interface and account. The three your provider gave you, as they came. The password never shows in the clear.", a);
    y += feature(fx, y, fw, "menu_guide",
          "Channels show up in the TV Guide",
          "By category, next to the add-on and portal channels. OK plays, CH+ and CH− zap, favorites work.", a);
    y += feature(fx, y, fw, "portal",
          "The Stalker portal stays where it was",
          "The old field is the MAC portal, now named that way. Xtream is a different thing with fields of its own.", a);
  }

  { TxtLine t = txt_line_cut(TXT_CAPTION2, i18n("OK to start"),
                                 140, 144, 154, 255, N13_TXT_W);
    txt_draw_alpha(t, N13_TXT_X, N13_Y + dy + N13_H - 62.0f, a * 0.85f); }
  gfx_no_crop();
}
