// Card of NOVIDADES OF 1.3.3 — one page: the background chosen in Xperience
// becomes the collection's hero, the collection page's tabs entered the app's
// standard, and on Samsung the decode left the main thread (#72). Same mold as
// whatsnew132.c.
//
// THE MARKER IS PER CONTENT: "novidades-133.txt".
#include "whatsnew133.h"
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

#define N133_FILE "novidades-133.txt"
#define N133_W        1440.0f
#define N133_H         800.0f
#define N133_X        ((NV_SCREEN_W - N133_W) * 0.5f)
#define N133_Y        ((NV_SCREEN_H - N133_H) * 0.5f)
#define N133_PAD        64.0f
#define N133_FIG_W     620.0f
#define N133_TXT_X     (N133_X + N133_PAD + N133_FIG_W + 56.0f)
#define N133_TXT_W     (N133_X + N133_W - N133_PAD - N133_TXT_X)
#define N133_FEAT_H    124.0f
#define N133_FEAT_ICO   64.0f
#define N133_OPEN_MS  280.0f
#define N133_CLOSE_MS 160.0f

static int   is_open, decided;
static float entry;

int whatsnew133_is_open(void) { return is_open; }
static void markWatched(void) { data_write(N133_FILE, "1\n"); }
void whatsnew133_open(void) { is_open = 1; decided = 1; entry = 1.0f; }

void whatsnew133_first_turn(void) {
  char *s;
  if (decided) return;
  decided = 1;
  s = data_read(N133_FILE);
  if (s) { free(s); return; }
  is_open = 1; entry = 0.0f;
}

static void close_(void) { is_open = 0; markWatched(); }

void whatsnew133_event(const SDL_Event *e) {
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

void whatsnew133_update(float dt, Uint32 now) {
  (void)now;
  if (!is_open && entry < 0.002f) { entry = 0.0f; return; }
  if (settings_animations_reduced()) { entry = is_open ? 1.0f : 0.0f; return; }
  entry = anim_ramp(entry, is_open ? 1.0f : 0.0f, dt,
                       is_open ? N133_OPEN_MS : N133_CLOSE_MS);
}

// --- ABERTURA ---------------------------------------------------------------
static void figIntro(float x, float y, float a) {
  txt_block(TXT_BODY,
            i18n("The backdrop you pick in Xperience for each collection becomes its hero here, in 4K and in the brand's colors. Collection page tabs now match the rest of the app, and on Samsung the home no longer stutters while a row loads."),
            200, 203, 210, x, y, N133_FIG_W, 34.0f, a, 6);
}

// --- COLUNA DE RECURSOS -----------------------------------------------------

static float feature(float x, float y, float w, const char *icon,
                     const char *ttl, const char *desc, float a) {
  gfx_color((GfxRect){ x, y + 6.0f, N133_FEAT_ICO, N133_FEAT_ICO },
          0.5f, 0.13f, 0.15f, 0.19f, a);
  gfx_icon((GfxRect){ x + 15.0f, y + 21.0f, 34.0f, 34.0f },
            icon, 0.62f, 0.80f, 0.96f, a);
  { TxtLine t = txt_line_cut(TXT_CALLOUT, i18n(ttl), 246, 247, 252, 255,
                                 w - N133_FEAT_ICO - 20.0f);
    txt_draw_alpha(t, x + N133_FEAT_ICO + 20.0f, y + 4.0f, a); }
  { float h = txt_block(TXT_CAPTION, i18n(desc), 176, 180, 190,
                        x + N133_FEAT_ICO + 20.0f, y + 40.0f,
                        w - N133_FEAT_ICO - 20.0f, 27.0f, a * 0.95f, 3);
    return h > N133_FEAT_H - 40.0f ? h + 40.0f : N133_FEAT_H; }
}

void whatsnew133_draw(Uint32 now) {
  float a = anim_smooth(entry), dy, y;
  (void)now;
  if (entry < 0.002f) return;

  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0.0f, 0, 0, 0, 0.72f * entry);
  dy = (1.0f - a) * 36.0f;
  // FLOATING CARD in the "new look" (menu.c, 21/09/2026): 28 px corners
  // by the shorter side (the height), translucent background and ONE diffuse light in the
  // highlight color coming in from the top-left corner, attached to the card's corners
  // (GFX_LIGHT). With the full-screen veil already paid for, it is the last big layer here.
  { GfxRect p = { N133_X, N133_Y + dy, N133_W, N133_H };
    float ar, ag, ab; settings_accent(&ar, &ag, &ab);
    gfx_color(p, 28.0f / N133_H, 0.055f, 0.058f, 0.068f, 0.94f * a);
    gfx_light_corner(p, 28.0f / N133_H, N133_H * 0.1f, -N133_H * 0.1f, N133_H * 0.65f, ar, ag, ab, 0.22f * a);
    gfx_crop(N133_X, N133_Y + dy, N133_W, N133_H); }

  { float fx = N133_X + N133_PAD, fy = N133_Y + dy + 176.0f;
    { TxtLine t = txt_line(TXT_CAPTION2, i18n("NEW IN 1.3.3"), 150, 154, 165, 255);
      txt_draw_alpha(t, fx, N133_Y + dy + 64.0f, a * 0.92f); }
    { TxtLine t = txt_line_cut(TXT_TITLE3, i18n("Your collection, your look"),
                                   246, 247, 252, 255, N133_FIG_W + 40.0f);
      txt_draw_alpha(t, fx, N133_Y + dy + 96.0f, a); }
    figIntro(fx, fy, a); }

  y = N133_Y + dy + 96.0f;
  { float fx = N133_TXT_X, fw = N133_TXT_W;
    y += feature(fx, y, fw, "aspecto",
          "Xperience backdrops",
          "Pick one of the 17 styles in Xperience, per folder or for a whole collection: the home hero and the collection page use that backdrop, with the logo on top.", a);
    y += feature(fx, y, fw, "menu_guide",
          "Collection tabs",
          "A collection's lists now use the same tabs as the rest of the app: sized by name, filled focus, no outline.", a);
    y += feature(fx, y, fw, "fontes",
          "Samsung without stutter",
          "Images are now decoded off the screen thread. Scrolling into a new row no longer freezes while the artwork arrives.", a);
  }

  { TxtLine t = txt_line_cut(TXT_CAPTION2, i18n("OK to start"),
                                 140, 144, 154, 255, N133_TXT_W);
    txt_draw_alpha(t, N133_TXT_X, N133_Y + dy + N133_H - 62.0f, a * 0.85f); }
  gfx_no_crop();
}
