// NOVIDADES (what's new) card — what arrived in this version, shown once.
//
// WHY IT EXISTS: the TV Guide changes what the app is — from a "list of titles"
// to a "real TV" — and the owner asked to tell people about it on first
// open, nicely and in both languages. Its sibling is saved_intro.c: same format
// (card over the home, marker file in the data folder, any confirm
// key or back closes it and writes the marker).
//
// THE MARKER IS PER CONTENT, not per version: "novidades-guia.txt" covers THIS
// round of news. The next version with something to announce gets its
// own file and its own card — whoever already saw this one does not see it again,
// whoever never saw it receives only the new one.
//
// THE FIGURE is not an image: there is no SVG renderer in this app (see gfx.h),
// so the "guide photo" is drawn with the same primitives as the real
// guide — rows with a label, cards with a name and the "now" bar. A
// mini-guide inside the guide's announcement.
#include "whatsnew.h"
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

#define ND_FILE "novidades-guia.txt"

// Centered card — it is an announcement, not a side panel like Salvos's: the news
// deserves the whole screen. On the left goes the figure (the mini-guide), on the
// right the four feature lines.
#define ND_W        1440.0f
#define ND_H         800.0f
#define ND_X        ((NV_SCREEN_W - ND_W) * 0.5f)
#define ND_Y        ((NV_SCREEN_H - ND_H) * 0.5f)
#define ND_PAD        64.0f
#define ND_FIG_W     560.0f    // coluna da figura
#define ND_TXT_X     (ND_X + ND_PAD + ND_FIG_W + 56.0f)
#define ND_TXT_W     (ND_X + ND_W - ND_PAD - ND_TXT_X)
#define ND_FEAT_H    128.0f
#define ND_FEAT_ICO    64.0f
#define ND_OPEN_MS   280.0f
#define ND_CLOSE_MS  160.0f

static int is_open, decided;
static float entry;

int whatsnew_is_open(void) { return is_open; }

static void markWatched(void) { data_write(ND_FILE, "1\n"); }

void whatsnew_first_turn(void) {
  char *s;
  if (decided) return;
  decided = 1;
  s = data_read(ND_FILE);
  if (s) { free(s); return; }
  is_open = 1;
}

void whatsnew_event(const SDL_Event *e) {
  SDL_Keycode k;
  if (!is_open || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  // Announcement, not a form: any confirm or back closes it. UP/DOWN
  // are swallowed — there is nothing to focus, and leaking the key to the home would move
  // its focus underneath the card.
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE ||
      k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
    is_open = 0;
    markWatched();
  }
}

void whatsnew_update(float dt, Uint32 now) {
  (void)now;
  if (!is_open && entry < 0.002f) { entry = 0.0f; return; }
  entry = anim_ramp(entry, is_open ? 1.0f : 0.0f, dt,
                     is_open ? ND_OPEN_MS : ND_CLOSE_MS);
}

// THE MINI-GUIDE: three rows with a label and cards; each card has the logo's
// pill, the name and two bars — the thick one is "now", the thin one "up next".
// One of the cards carries the focus ring, because that is how the guide looks.
static void drawMiniGuide(float x, float y, float w, float a) {
  static const float heightLbl = 22.0f, cardW = 128.0f, cardH = 84.0f;
  static const float will = 14.0f, stepY = 118.0f;
  int l, c, focusL = 1, focusC = 1;
  for (l = 0; l < 3; l++) {
    float ry = y + (float)l * stepY;
    // rotulo da categoria
    gfx_color((GfxRect){ x, ry + 2.0f, 120.0f + (float)(l % 2) * 40.0f, 12.0f },
            0.5f, 0.30f, 0.31f, 0.35f, a * 0.9f);
    for (c = 0; c < 4; c++) {
      float cx = x + (float)c * (cardW + will), cy = ry + heightLbl;
      GfxRect card = { cx, cy, cardW, cardH };
      float lum = (l == focusL && c == focusC) ? 0.20f : 0.115f;
      gfx_color(card, 0.14f, lum, lum + 0.004f, lum + 0.016f, a);
      if (l == focusL && c == focusC)
        gfx_ring(card, 0.16f, NV_RING_FOCUS, 0.96f, 0.96f, 0.98f, a);
      // logo disc + name bar
      gfx_color((GfxRect){ cx + 10.0f, cy + 10.0f, 22.0f, 22.0f },
              0.5f, 0.36f + 0.05f * c, 0.38f, 0.50f + 0.06f * l, a * 0.85f);
      gfx_color((GfxRect){ cx + 40.0f, cy + 16.0f, 66.0f, 10.0f },
              0.5f, 0.42f, 0.43f, 0.47f, a * 0.9f);
      // "agora" — barra mais forte, largura variando como grade de verdade
      gfx_color((GfxRect){ cx + 10.0f, cy + 46.0f, (float)(cardW - 20) * (0.55f + 0.1f * ((l + c) % 3)), 8.0f },
              0.5f, 0.55f, 0.58f, 0.68f, a * 0.95f);
      // "up next" — shorter and dimmer
      gfx_color((GfxRect){ cx + 10.0f, cy + 62.0f, (float)(cardW - 20) * (0.4f + 0.08f * ((l * 2 + c) % 3)), 6.0f },
              0.5f, 0.30f, 0.31f, 0.36f, a * 0.8f);
    }
  }
  (void)w;
}

// A feature line: icon in a disc + title + description of up to 2 lines.
static float drawFeature(float x, float y, float w, const char *icon,
                            const char *ttl, const char *desc, float a) {
  gfx_color((GfxRect){ x, y + 6.0f, ND_FEAT_ICO, ND_FEAT_ICO },
          0.5f, 0.13f, 0.15f, 0.19f, a);
  gfx_icon((GfxRect){ x + 15.0f, y + 21.0f, 34.0f, 34.0f },
            icon, 0.62f, 0.80f, 0.96f, a);
  { TxtLine t = txt_line(TXT_CALLOUT, i18n(ttl), 246, 247, 252, 255);
    txt_draw_alpha(t, x + ND_FEAT_ICO + 20.0f, y + 4.0f, a); }
  { float h = txt_block(TXT_CAPTION, i18n(desc), 176, 180, 190,
                        x + ND_FEAT_ICO + 20.0f, y + 40.0f,
                        w - ND_FEAT_ICO - 20.0f, 27.0f, a * 0.95f, 2);
    return h > ND_FEAT_H - 40.0f ? h + 40.0f : ND_FEAT_H; }
}

void whatsnew_draw(Uint32 now) {
  float a = anim_smooth(entry), dy, y;
  (void)now;
  if (entry < 0.002f) return;

  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0.0f, 0, 0, 0, 0.72f * entry);

  // Rises slightly on entry — a central card calls for vertical movement, not the
  // side slide of the Salvos panel.
  dy = (1.0f - a) * 36.0f;
  // FLOATING CARD in the "new look" (menu.c, 21/09/2026): 28 px corners
  // by the shorter side (the height), translucent background and ONE diffuse light in the
  // highlight color coming in from the top-left corner, attached to the card's corners
  // (GFX_LIGHT). With the full-screen veil already paid for, it is the last big layer here.
  { GfxRect p = { ND_X, ND_Y + dy, ND_W, ND_H };
    float ar, ag, ab; settings_accent(&ar, &ag, &ab);
    gfx_color(p, 28.0f / ND_H, 0.055f, 0.058f, 0.068f, 0.94f * a);
    gfx_light_corner(p, 28.0f / ND_H, ND_H * 0.1f, -ND_H * 0.1f, ND_H * 0.65f, ar, ag, ab, 0.22f * a);
    gfx_crop(ND_X, ND_Y + dy, ND_W, ND_H); }

  // --- coluna da figura -------------------------------------------------
  { float fx = ND_X + ND_PAD, fy = ND_Y + dy + 178.0f;
    { TxtLine t = txt_line(TXT_CAPTION2, i18n("NEW IN NUVIO"),
                           150, 154, 165, 255);
      txt_draw_alpha(t, fx, ND_Y + dy + 64.0f, a * 0.92f); }
    { TxtLine t = txt_line(TXT_TITLE1, i18n("TV Guide"),
                           246, 247, 252, 255);
      txt_draw_alpha(t, fx, ND_Y + dy + 92.0f, a); }
    drawMiniGuide(fx, fy, ND_FIG_W, a);
    // figure caption: the two bars the cards carry
    { float ly = fy + 3.0f * 118.0f + 8.0f;
      gfx_color((GfxRect){ fx, ly + 5.0f, 34.0f, 8.0f },
              0.5f, 0.55f, 0.58f, 0.68f, a * 0.95f);
      { TxtLine t = txt_line(TXT_CAPTION2, i18n("on now"),
                               176, 180, 190, 255);
        txt_draw_alpha(t, fx + 44.0f, ly, a * 0.85f); }
      gfx_color((GfxRect){ fx + 190.0f, ly + 6.0f, 30.0f, 6.0f },
              0.5f, 0.30f, 0.31f, 0.36f, a * 0.8f);
      { TxtLine t = txt_line(TXT_CAPTION2, i18n("up next"),
                               176, 180, 190, 255);
        txt_draw_alpha(t, fx + 230.0f, ly, a * 0.85f); } }
  }

  // --- coluna de recursos ------------------------------------------------
  y = ND_Y + dy + 96.0f;
  y += drawFeature(ND_TXT_X, y, ND_TXT_W, "menu_guide",
        "Your channels become a guide",
        "By category, with what's on now and what's up next — the schedule comes from the EPG.", a);
  y += drawFeature(ND_TXT_X, y, ND_TXT_W, "addon",
        "Works by itself",
        "Any installed channel add-on joins the guide automatically — FrostView and the next ones too.", a);
  y += drawFeature(ND_TXT_X, y, ND_TXT_W, "play",
        "Switch without leaving the video",
        "OK plays right away. While a channel is on, DOWN or the BLUE button open the guide over the video; CH+ and CH− zap.", a);
  y += drawFeature(ND_TXT_X, y, ND_TXT_W, "avancar",
        "Fast navigation",
        "Hold ↑ or ↓ in the guide to jump categories; hold OK to favorite.", a);

  // --- rodape -------------------------------------------------------------
  { TxtLine t = txt_line_cut(TXT_CAPTION,
        i18n("After that it lives in the side menu, on the grid icon."),
        144, 148, 158, 255, ND_TXT_W);
    txt_draw_alpha(t, ND_TXT_X, ND_Y + dy + ND_H - 96.0f, a * 0.85f); }
  { TxtLine t = txt_line(TXT_CAPTION2, i18n("OK to start"),
                         132, 136, 146, 255);
    txt_draw_alpha(t, ND_TXT_X, ND_Y + dy + ND_H - 62.0f, a * 0.8f); }

  gfx_no_crop();
}
