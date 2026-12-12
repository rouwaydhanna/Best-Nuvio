// CHANNEL PiP — THE FIRST-EXIT QUESTION.
//
// Leaving a channel for the first time can't simply shrink the video
// to a corner: the person pressed Back expecting it to "stop", and a window that
// stays on without warning reads as a defect. This card appears ONCE, with
// the channel already in miniature behind it — the explanation happens over the living
// thing — and asks: keep it in the corner or really close it.
//
// The choice is written to pip-modo.txt and holds for later exits: "1" exits
// straight to PiP, "0" ends the player as it always was. Whoever wants to change it
// later deletes the file — there is no toggle in Settings yet.
//
// Sibling of whatsnew.c: same anatomy (central card, figure on the left,
// features on the right), but with TWO BUTTONS — here there is a real question,
// and not just a notice.
#include "pip_intro.h"
#include "settings.h"
#include "data.h"
#include "lang.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "player.h"
#include <stdlib.h>
#include <string.h>

#define PI_FILE "pip-modo.txt"   // "1" = exits to PiP, "0" = closes the video

// Same geometry as the what's-new card — the family of announcements stays
// recognizable from afar.
#define PI_W        1440.0f
#define PI_H         800.0f
#define PI_X        ((NV_SCREEN_W - PI_W) * 0.5f)
#define PI_Y        ((NV_SCREEN_H - PI_H) * 0.5f)
#define PI_PAD        64.0f
#define PI_FIG_W     560.0f
#define PI_TXT_X     (PI_X + PI_PAD + PI_FIG_W + 56.0f)
#define PI_TXT_W     (PI_X + PI_W - PI_PAD - PI_TXT_X)
#define PI_FEAT_H    118.0f
#define PI_FEAT_ICO    64.0f
#define PI_OPEN_MS   280.0f
#define PI_CLOSE_MS  160.0f
#define PI_BTN_H       76.0f

static int   is_open;
static int   focusBtn;          // 0 = "continuar no canto", 1 = "fechar o video"
static float entry;

int pip_intro_decision(void) {
  char *s = data_read(PI_FILE);
  int d;
  if (!s) return -1;
  d = s[0] == '1' ? 1 : 0;
  free(s);
  return d;
}

int  pip_intro_is_open(void) { return is_open; }
void pip_intro_open(void) {
  if (pip_intro_decision() >= 0) return;   // already decided: doesn't ask again
  is_open = 1; focusBtn = 0;
}

void pip_intro_event(const SDL_Event *e) {
  SDL_Keycode k;
  if (!is_open || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_LEFT  || k == SDLK_UP)   { focusBtn = 0; return; }
  if (k == SDLK_RIGHT || k == SDLK_DOWN) { focusBtn = 1; return; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    data_write(PI_FILE, focusBtn == 0 ? "1\n" : "0\n");
    is_open = 0;
    if (focusBtn == 1) player_close_mini();
    return;
  }
  // Back = "just leave the video": the gesture already says the answer, the card only records it.
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
    data_write(PI_FILE, "0\n");
    is_open = 0;
    player_close_mini();
  }
}

void pip_intro_update(float dt, Uint32 now) {
  (void)now;
  if (!is_open && entry < 0.002f) { entry = 0.0f; return; }
  entry = anim_ramp(entry, is_open ? 1.0f : 0.0f, dt,
                       is_open ? PI_OPEN_MS : PI_CLOSE_MS);
}

// THE FIGURE: a miniature of the home (dark rows) with the video lit in the
// bottom right corner — it's what the person sees behind the card at this exact
// moment.
static void drawFigure(float x, float y, float w, float a) {
  GfxRect screen = { x, y + 40.0f, w, w * 0.62f };
  int l;
  gfx_color(screen, 0.045f, 0.10f, 0.105f, 0.12f, a);
  gfx_rect(screen, 0, GFX_RING, 0, 3.0f / screen.w, 0, 0.045f,
           0.35f, 0.37f, 0.42f, a * 0.8f);
  // fileiras da home: rotulo fino + cartoes
  for (l = 0; l < 3; l++) {
    float ry = screen.y + 26.0f + (float)l * (screen.h - 52.0f) / 3.0f;
    int c;
    gfx_color((GfxRect){ screen.x + 20.0f, ry, 90.0f + (float)(l % 2) * 30.0f, 9.0f },
            0.5f, 0.30f, 0.31f, 0.35f, a * 0.8f);
    for (c = 0; c < 4; c++)
      gfx_color((GfxRect){ screen.x + 20.0f + (float)c * 98.0f, ry + 16.0f,
                         84.0f, 44.0f },
              0.16f, 0.16f, 0.165f, 0.18f, a * 0.9f);
  }
  // the PiP lit on top of the rows
  { GfxRect pip = { screen.x + screen.w - 178.0f, screen.y + screen.h - 118.0f,
                    160.0f, 90.0f };
    gfx_color(pip, 0.10f, 0.30f, 0.42f, 0.62f, a);
    gfx_ring(pip, 0.10f, NV_RING_FOCUS, 0.96f, 0.96f, 0.98f, a);
    // ponto AO VIVO + etiqueta
    gfx_color((GfxRect){ pip.x + 12.0f, pip.y + pip.h - 24.0f, 9.0f, 9.0f },
            0.5f, 0.96f, 0.25f, 0.25f, a);
    gfx_color((GfxRect){ pip.x + 28.0f, pip.y + pip.h - 21.0f, 64.0f, 7.0f },
            0.5f, 0.92f, 0.93f, 0.95f, a * 0.9f); }
}

// A feature line: disc icon + title + description — same design
// as whatsnew.c, at the same measure.
static float drawFeature(float x, float y, float w, const char *icon,
                            const char *ttl, const char *desc, float a) {
  gfx_color((GfxRect){ x, y + 6.0f, PI_FEAT_ICO, PI_FEAT_ICO },
          0.5f, 0.13f, 0.15f, 0.19f, a);
  gfx_icon((GfxRect){ x + 15.0f, y + 21.0f, 34.0f, 34.0f },
            icon, 0.62f, 0.80f, 0.96f, a);
  { TxtLine t = txt_line(TXT_CALLOUT, i18n(ttl), 246, 247, 252, 255);
    txt_draw_alpha(t, x + PI_FEAT_ICO + 20.0f, y + 4.0f, a); }
  { float h = txt_block(TXT_CAPTION, i18n(desc), 176, 180, 190,
                        x + PI_FEAT_ICO + 20.0f, y + 40.0f,
                        w - PI_FEAT_ICO - 20.0f, 27.0f, a * 0.95f, 2);
    return h > PI_FEAT_H - 40.0f ? h + 40.0f : PI_FEAT_H; }
}

static void drawButton(GfxRect r, const char *txt, int focus, int prim, float a) {
  float lum = prim ? 0.24f : 0.13f;
  // Focus = filled in the highlight color with dark text, no ring (the rule
  // of NV_COR_FOCO in layout.h).
  if (focus) { float ar, ag, ab; settings_accent(&ar, &ag, &ab);
              gfx_color(r, 0.28f, ar, ag, ab, a); }
  else gfx_color(r, 0.28f, lum, lum + 0.01f, lum + 0.03f, a);
  { TxtLine t = txt_line(TXT_CALLOUT, i18n(txt),
        focus ? settings_ink_focus() : (prim ? 252 : 226), focus ? settings_ink_focus() : (prim ? 253 : 228),
        focus ? settings_ink_focus() : (prim ? 255 : 234), 255);
    txt_draw_alpha(t, r.x + (r.w - t.w) * 0.5f,
                       r.y + (r.h - t.h) * 0.5f, a); }
}

void pip_intro_draw(Uint32 now) {
  float a = anim_smooth(entry), dy, y;
  (void)now;
  if (entry < 0.002f) return;

  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0.0f, 0, 0, 0, 0.72f * entry);

  dy = (1.0f - a) * 36.0f;
  { GfxRect p = { PI_X, PI_Y + dy, PI_W, PI_H };
    gfx_color(p, 0.030f, 0.075f, 0.078f, 0.088f, 0.98f * a); }
  gfx_crop(PI_X, PI_Y + dy, PI_W, PI_H);

  // --- coluna da figura -------------------------------------------------
  { float fx = PI_X + PI_PAD, fy = PI_Y + dy + 190.0f;
    { TxtLine t = txt_line(TXT_CAPTION2, i18n("NEW IN NUVIO"),
                           150, 154, 165, 255);
      txt_draw_alpha(t, fx, PI_Y + dy + 64.0f, a * 0.92f); }
    { TxtLine t = txt_line(TXT_TITLE2, i18n("Picture in picture"),
                           246, 247, 252, 255);
      txt_draw_alpha(t, fx, PI_Y + dy + 96.0f, a); }
    drawFigure(fx, fy, PI_FIG_W, a);
  }

  // --- coluna de recursos ------------------------------------------------
  y = PI_Y + dy + 96.0f;
  y += drawFeature(PI_TXT_X, y, PI_TXT_W, "aspecto",
        "The video stays in the corner",
        "Leaving the player shrinks the channel to the edge — picture and sound keep going.", a);
  y += drawFeature(PI_TXT_X, y, PI_TXT_W, "avancar",
        "Blue restores instantly",
        "The BLUE button brings it back full screen — the source never stopped.", a);
  y += drawFeature(PI_TXT_X, y, PI_TXT_W, "menu_guide",
        "CH+ and CH− zap in the corner",
        "Switch channels without leaving home, without opening anything.", a);
  y += drawFeature(PI_TXT_X, y, PI_TXT_W, "oculto",
        "Back closes it for good",
        "The Back button ends the mini player when you are done.", a);


  // --- the two buttons: the real question ---------------------------------
  { float bw = (PI_TXT_W - 24.0f) * 0.5f;
    float by = PI_Y + dy + PI_H - PI_PAD - PI_BTN_H;
    drawButton((GfxRect){ PI_TXT_X, by, bw, PI_BTN_H },
                 "Keep it in the corner", focusBtn == 0, 1, a);
    drawButton((GfxRect){ PI_TXT_X + bw + 24.0f, by, bw, PI_BTN_H },
                 "Close the video", focusBtn == 1, 0, a); }

  gfx_no_crop();
}
