// Card of NOVIDADES OF 1.3.2 — one page: the guide opens instantly, the art
// has a reserve, MP4 goes first on LG and Samsung decodes through the
// browser. Same mold as whatsnew131.c, without the measurements figure: what
// changed here has no single measured number worth showing (the guide was
// measured by cause — serial GETs — and not by stopwatch on the owner's TV).
//
// THE MARKER IS PER CONTENT: "novidades-132.txt".
#include "whatsnew132.h"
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

#define N132_FILE "novidades-132.txt"
#define N132_W        1440.0f
#define N132_H         800.0f
#define N132_X        ((NV_SCREEN_W - N132_W) * 0.5f)
#define N132_Y        ((NV_SCREEN_H - N132_H) * 0.5f)
#define N132_PAD        64.0f
#define N132_FIG_W     620.0f
#define N132_TXT_X     (N132_X + N132_PAD + N132_FIG_W + 56.0f)
#define N132_TXT_W     (N132_X + N132_W - N132_PAD - N132_TXT_X)
#define N132_FEAT_H    124.0f
#define N132_FEAT_ICO   64.0f
#define N132_OPEN_MS  280.0f
#define N132_CLOSE_MS 160.0f

static int   is_open, decided;
static float entry;

int whatsnew132_is_open(void) { return is_open; }
static void markWatched(void) { data_write(N132_FILE, "1\n"); }
void whatsnew132_open(void) { is_open = 1; decided = 1; entry = 1.0f; }

void whatsnew132_first_turn(void) {
  char *s;
  if (decided) return;
  decided = 1;
  s = data_read(N132_FILE);
  if (s) { free(s); return; }
  is_open = 1; entry = 0.0f;
}

static void close_(void) { is_open = 0; markWatched(); }

void whatsnew132_event(const SDL_Event *e) {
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

void whatsnew132_update(float dt, Uint32 now) {
  (void)now;
  if (!is_open && entry < 0.002f) { entry = 0.0f; return; }
  if (settings_animations_reduced()) { entry = is_open ? 1.0f : 0.0f; return; }
  entry = anim_ramp(entry, is_open ? 1.0f : 0.0f, dt,
                       is_open ? N132_OPEN_MS : N132_CLOSE_MS);
}

// --- ABERTURA ---------------------------------------------------------------
static void figIntro(float x, float y, float a) {
  txt_block(TXT_BODY,
            i18n("The app now tells you things: recommendations, premieres, new versions and notes from its maker — and if it closes on its own, it offers to send the log. The Guide opens at once, artwork has a backup, and image memory is yours in Settings."),
            200, 203, 210, x, y, N132_FIG_W, 34.0f, a, 6);
}

// --- COLUNA DE RECURSOS -----------------------------------------------------

static float feature(float x, float y, float w, const char *icon,
                     const char *ttl, const char *desc, float a) {
  gfx_color((GfxRect){ x, y + 6.0f, N132_FEAT_ICO, N132_FEAT_ICO },
          0.5f, 0.13f, 0.15f, 0.19f, a);
  gfx_icon((GfxRect){ x + 15.0f, y + 21.0f, 34.0f, 34.0f },
            icon, 0.62f, 0.80f, 0.96f, a);
  { TxtLine t = txt_line_cut(TXT_CALLOUT, i18n(ttl), 246, 247, 252, 255,
                                 w - N132_FEAT_ICO - 20.0f);
    txt_draw_alpha(t, x + N132_FEAT_ICO + 20.0f, y + 4.0f, a); }
  { float h = txt_block(TXT_CAPTION, i18n(desc), 176, 180, 190,
                        x + N132_FEAT_ICO + 20.0f, y + 40.0f,
                        w - N132_FEAT_ICO - 20.0f, 27.0f, a * 0.95f, 3);
    return h > N132_FEAT_H - 40.0f ? h + 40.0f : N132_FEAT_H; }
}

void whatsnew132_draw(Uint32 now) {
  float a = anim_smooth(entry), dy, y;
  (void)now;
  if (entry < 0.002f) return;

  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0.0f, 0, 0, 0, 0.72f * entry);
  dy = (1.0f - a) * 36.0f;
  // FLOATING CARD in the "new look" (menu.c, 21/09/2026): 28 px corners
  // by the shorter side (the height), translucent background and ONE diffuse light in the
  // highlight color coming in from the top-left corner, attached to the card's corners
  // (GFX_LIGHT). With the full-screen veil already paid for, it is the last big layer here.
  { GfxRect p = { N132_X, N132_Y + dy, N132_W, N132_H };
    float ar, ag, ab; settings_accent(&ar, &ag, &ab);
    gfx_color(p, 28.0f / N132_H, 0.055f, 0.058f, 0.068f, 0.94f * a);
    gfx_light_corner(p, 28.0f / N132_H, N132_H * 0.1f, -N132_H * 0.1f, N132_H * 0.65f, ar, ag, ab, 0.22f * a);
    gfx_crop(N132_X, N132_Y + dy, N132_W, N132_H); }

  { float fx = N132_X + N132_PAD, fy = N132_Y + dy + 176.0f;
    { TxtLine t = txt_line(TXT_CAPTION2, i18n("NEW IN 1.3.2"), 150, 154, 165, 255);
      txt_draw_alpha(t, fx, N132_Y + dy + 64.0f, a * 0.92f); }
    { TxtLine t = txt_line_cut(TXT_TITLE3, i18n("Less waiting, fewer surprises"),
                                   246, 247, 252, 255, N132_FIG_W + 40.0f);
      txt_draw_alpha(t, fx, N132_Y + dy + 96.0f, a); }
    figIntro(fx, fy, a); }

  y = N132_Y + dy + 96.0f;
  { float fx = N132_TXT_X, fw = N132_TXT_W;
    y += feature(fx, y, fw, "lembrete",
          "Notice center",
          "Friend recommendations, premieres, new versions and notes from the app's maker: a toast when they arrive, BLUE opens, and a Notices tab in Saved.", a);
    y += feature(fx, y, fw, "menu_guide",
          "The TV Guide opens instantly",
          "The last channel list is kept and shows up right away; the network refreshes behind it and only swaps what changed.", a);
    y += feature(fx, y, fw, "aspecto",
          "Artwork backup, lighter Samsung",
          "If the image server goes down, the same poster comes from TMDB. On Samsung the TV decodes images at the right size, outside the heap.", a);
    y += feature(fx, y, fw, "fontes",
          "MP4 first, on LG",
          "Among sources of the same resolution, automatic picks the MP4, which plays Dolby Vision on this TV. And marking watched is a single OK now.", a);
  }

  { TxtLine t = txt_line_cut(TXT_CAPTION2, i18n("OK to start"),
                                 140, 144, 154, 255, N132_TXT_W);
    txt_draw_alpha(t, N132_TXT_X, N132_Y + dy + N132_H - 62.0f, a * 0.85f); }
  gfx_no_crop();
}
