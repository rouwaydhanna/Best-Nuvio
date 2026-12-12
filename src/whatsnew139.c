// WHAT'S NEW IN 1.3.4 card — one page: Samsung without freezing (#72, #77),
// the open home card with rating and trend, Settings by category and the
// buttons in the highlight color. Same mold as whatsnew133.c.
//
// THE MARK IS BY CONTENT: "novidades-139.txt".
#include "whatsnew139.h"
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

#define N139_FILE "novidades-139.txt"
#define N139_W        1440.0f
#define N139_H         800.0f
#define N139_X        ((NV_SCREEN_W - N139_W) * 0.5f)
#define N139_Y        ((NV_SCREEN_H - N139_H) * 0.5f)
#define N139_PAD        64.0f
#define N139_FIG_W     620.0f
#define N139_TXT_X     (N139_X + N139_PAD + N139_FIG_W + 56.0f)
#define N139_TXT_W     (N139_X + N139_W - N139_PAD - N139_TXT_X)
#define N139_FEAT_H    124.0f
#define N139_FEAT_ICO   64.0f
#define N139_OPEN_MS  280.0f
#define N139_CLOSE_MS 160.0f

static int   is_open, decided;
static float entry;

int whatsnew139_is_open(void) { return is_open; }
static void markWatched(void) { data_write(N139_FILE, "1\n"); }
void whatsnew139_open(void) { is_open = 1; decided = 1; entry = 1.0f; }

void whatsnew139_first_turn(void) {
  char *s;
  if (decided) return;
  decided = 1;
  s = data_read(N139_FILE);
  if (s) { free(s); return; }
  is_open = 1; entry = 0.0f;
}

static void close_(void) { is_open = 0; markWatched(); }

void whatsnew139_event(const SDL_Event *e) {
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

void whatsnew139_update(float dt, Uint32 now) {
  (void)now;
  if (!is_open && entry < 0.002f) { entry = 0.0f; return; }
  if (settings_animations_reduced()) { entry = is_open ? 1.0f : 0.0f; return; }
  entry = anim_ramp(entry, is_open ? 1.0f : 0.0f, dt,
                       is_open ? N139_OPEN_MS : N139_CLOSE_MS);
}

// --- FIGURE: a miniature hero with the trailer playing ----------------------
//
// 16:9 frame with a "video" (two-color gradient + a band that fades into a
// focus edge), dark ramp at the bottom, title logo in bars,
// play disc in the center and the TRAILER pill in the corner. All primitives.
static void figIntro(float x, float y, float a) {
  float w = N139_FIG_W, h = w * 9.0f / 16.0f;
  float ar, ag, ab;
  settings_accent(&ar, &ag, &ab);
  // Video frame: dark background with a "sky" and a "ground" in two colors.
  gfx_color((GfxRect){ x, y, w, h }, 0.035f, 0.07f, 0.08f, 0.11f, a);
  gfx_crop(x, y, w, h);
  gfx_color((GfxRect){ x, y, w, h * 0.62f }, 0.0f, 0.16f, 0.22f, 0.36f, a);
  gfx_color((GfxRect){ x, y + h * 0.55f, w, h * 0.45f }, 0.0f, 0.36f, 0.20f, 0.14f, a);
  // A "sun" behind: accent disc, very faded.
  gfx_color((GfxRect){ x + w * 0.62f, y + h * 0.16f, 120.0f, 120.0f }, 0.5f, ar, ag, ab, 0.28f * a);
  // Dark ramp at the base, where the text rests — the same as the hero's.
  gfx_rect((GfxRect){ x, y + h * 0.35f, w, h * 0.65f }, 0, GFX_VEIL, 0, 0, 0, 0.0f, 0, 0, 0, 0.85f * a);
  gfx_no_crop();
  // Play disc with the triangle, centered.
  { float d = 96.0f;
    GfxRect disk = { x + (w - d) * 0.5f, y + (h - d) * 0.5f - 10.0f, d, d };
    GfxRect tri   = { disk.x + d * 0.36f, disk.y + d * 0.28f, d * 0.34f, d * 0.44f };
    gfx_color(disk, 0.5f, 1.0f, 1.0f, 1.0f, 0.92f * a);
    gfx_rect(tri, 0, GFX_PLAY, 0, 0, 0, 0.0f, 0.06f, 0.06f, 0.08f, a); }
  // Title logo (two bars) and the meta line, bottom left.
  gfx_color((GfxRect){ x + 28.0f, y + h - 92.0f, 210.0f, 22.0f }, 0.3f, 0.96f, 0.97f, 0.99f, a);
  gfx_color((GfxRect){ x + 28.0f, y + h - 62.0f, 120.0f, 14.0f }, 0.3f, 0.80f, 0.82f, 0.88f, 0.9f * a);
  gfx_color((GfxRect){ x + 28.0f, y + h - 38.0f, 260.0f, 10.0f }, 0.3f, 0.62f, 0.65f, 0.72f, 0.8f * a);
  // TRAILER pill in the top right corner, in the accent color.
  { TxtLine t = txt_line(TXT_CAPTION2, i18n("TRAILER"), 255, 255, 255, 255);
    float pw = t.w + 36.0f, ph = 36.0f, px = x + w - pw - 20.0f, py = y + 20.0f;
    float ink = settings_accent_ink(&ar, &ag, &ab);
    gfx_color((GfxRect){ px, py, pw, ph }, 0.5f, ar, ag, ab, a);
    t = txt_line(TXT_CAPTION2, i18n("TRAILER"), (int)(ink * 255), (int)(ink * 255), (int)(ink * 255), 255);
    txt_draw_alpha(t, px + 18.0f, py + 7.0f, a); }
  // Thin focus frame around the picture.
  gfx_ring_outside((GfxRect){ x, y, w, h }, 0.035f, 0.0f, 3.0f, 1, 1, 1, 0.35f * a);
  txt_block(TXT_BODY,
            i18n("Open a title and, a few seconds later, its trailer plays in place of the artwork. Same on the home hero. OK on a trailer opens it full screen with sound; Back closes it. No leaving the app, no browser."),
            200, 203, 210, x, y + h + 36.0f, N139_FIG_W, 34.0f, a, 5);
}

// --- COLUNA DE RECURSOS -----------------------------------------------------

static float feature(float x, float y, float w, const char *icon,
                     const char *ttl, const char *desc, float a) {
  gfx_color((GfxRect){ x, y + 6.0f, N139_FEAT_ICO, N139_FEAT_ICO },
          0.5f, 0.13f, 0.15f, 0.19f, a);
  gfx_icon((GfxRect){ x + 15.0f, y + 21.0f, 34.0f, 34.0f },
            icon, 0.62f, 0.80f, 0.96f, a);
  { TxtLine t = txt_line_cut(TXT_CALLOUT, i18n(ttl), 246, 247, 252, 255,
                                 w - N139_FEAT_ICO - 20.0f);
    txt_draw_alpha(t, x + N139_FEAT_ICO + 20.0f, y + 4.0f, a); }
  { float h = txt_block(TXT_CAPTION, i18n(desc), 176, 180, 190,
                        x + N139_FEAT_ICO + 20.0f, y + 40.0f,
                        w - N139_FEAT_ICO - 20.0f, 27.0f, a * 0.95f, 3);
    return h > N139_FEAT_H - 40.0f ? h + 40.0f : N139_FEAT_H; }
}

void whatsnew139_draw(Uint32 now) {
  float a = anim_smooth(entry), dy, y;
  (void)now;
  if (entry < 0.002f) return;

  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0.0f, 0, 0, 0, 0.72f * entry);
  dy = (1.0f - a) * 36.0f;
  // FLOATING CARD in the "new look" (menu.c, 21/09/2026): 28 px corners
  // on the shorter side (the height), translucent background and ONE diffuse
  // light in the highlight color entering from the top-left corner, anchored
  // to the card's corners (GFX_LIGHT). With the full-screen veil already paid for, it's the last big layer here.
  { GfxRect p = { N139_X, N139_Y + dy, N139_W, N139_H };
    float ar, ag, ab; settings_accent(&ar, &ag, &ab);
    gfx_color(p, 28.0f / N139_H, 0.055f, 0.058f, 0.068f, 0.94f * a);
    gfx_light_corner(p, 28.0f / N139_H, N139_H * 0.1f, -N139_H * 0.1f, N139_H * 0.65f, ar, ag, ab, 0.22f * a);
    gfx_crop(N139_X, N139_Y + dy, N139_W, N139_H); }

  { float fx = N139_X + N139_PAD, fy = N139_Y + dy + 168.0f;
    { TxtLine t = txt_line(TXT_CAPTION2, i18n("NEW IN 1.3.9"), 150, 154, 165, 255);
      txt_draw_alpha(t, fx, N139_Y + dy + 64.0f, a * 0.92f); }
    { TxtLine t = txt_line_cut(TXT_TITLE3, i18n("Trailers inside the app"),
                                   246, 247, 252, 255, N139_FIG_W + 40.0f);
      txt_draw_alpha(t, fx, N139_Y + dy + 96.0f, a); }
    figIntro(fx, fy, a); }

  y = N139_Y + dy + 96.0f;
  { float fx = N139_TXT_X, fw = N139_TXT_W;
    y += feature(fx, y, fw, "trailer",
          "On a title's page",
          "A few seconds after opening, the trailer plays muted behind the text. Scrolling or leaving brings the art back.", a);
    y += feature(fx, y, fw, "menu_home",
          "On the home hero",
          "With the focus resting on the hero, the title's trailer plays in place of the art. The carousel waits for it to end.", a);
    y += feature(fx, y, fw, "aspecto",
          "No black bars, top quality",
          "On LG the trailer comes from Apple TV (up to 4K HEVC) or IMDb, zoomed to fill the screen. On Samsung, the embedded YouTube player.", a);
    y += feature(fx, y, fw, "menu_settings",
          "Your way",
          "In Settings: on or off for the title page and the hero, the quality ceiling and the aspect (Cinema, slight or ultra zoom, or Original).", a);
  }

  { TxtLine t = txt_line_cut(TXT_CAPTION2, i18n("OK to start"),
                                 140, 144, 154, 255, N139_TXT_W);
    txt_draw_alpha(t, N139_TXT_X, N139_Y + dy + N139_H - 62.0f, a * 0.85f); }
  gfx_no_crop();
}
