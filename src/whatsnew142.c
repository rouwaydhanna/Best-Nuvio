// WHAT'S NEW IN 1.4.2 card.
//
// Same panel and same grammar as the 1.4 card (whatsnew1312.c): left
// column with a title and a native illustration, right column with the
// highlights. The difference is the footer: instead of a lone "Continuar", an
// invitation to run the diagnostic NOW, with what it does in one sentence.
//
// ONE CARD ONLY. Someone coming from before 1.4 who hasn't seen its card yet
// would see both in a row; when this one is closed, the 1.4 mark is also
// written (what mattered from that round is already in this one or in the
// version itself).
//
// THE DIAGNOSTIC PRESENTATION ("Antes de comecar", diagnostics.c) does NOT
// come right after this card. While it is pending app.c doesn't decide the
// global presentation, and when this card is closed it is dismissed for this
// session. "Rodar o diagnostico" records the presentation as seen: the
// footer sentence already says what the test does (measures, adjusts, sends
// the report) and the screen opens straight on the goal choice, without a
// third notice.
#include "whatsnew142.h"
#include "data.h"
#include "settings.h"
#include "diagnostics.h"
#include "gfx.h"
#include "buttons.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "lang.h"
#include "pointer.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define N142_FILE        "novidades-142.txt"
#define N142_FILE_14     "novidades-14-celebracao.txt"   // the one in whatsnew1312.c
#define N142_W          1536.0f
#define N142_H           840.0f
#define N142_X          ((NV_SCREEN_W - N142_W) * 0.5f)
#define N142_Y          ((NV_SCREEN_H - N142_H) * 0.5f)
#define N142_PAD          56.0f
#define N142_FIG_W       540.0f
#define N142_COL_GAP      56.0f
#define N142_TXT_X      (N142_X + N142_PAD + N142_FIG_W + N142_COL_GAP)
#define N142_TXT_W      (N142_X + N142_W - N142_PAD - N142_TXT_X)
#define N142_FEAT_H      106.0f
#define N142_ICON         50.0f
#define N142_OPEN_MS    280.0f
#define N142_CLOSE_MS   160.0f

enum { B_AFTER = 0, B_DIAGNOSTICS = 1 };

static int   is_open, decided, focus = B_DIAGNOSTICS, request;
static int   watchedCache = -1;
static float entry, phase;

static int watched(void) {
  if (watchedCache < 0) {
    char *s = data_read(N142_FILE);
    watchedCache = s != NULL;
    free(s);
  }
  return watchedCache;
}

int whatsnew142_is_open(void) { return is_open; }

int whatsnew142_pending(void) {
  return is_open || (!decided && !watched());
}

int whatsnew142_asked_diagnostics(void) {
  int p = request;
  request = 0;
  return p;
}

void whatsnew142_open(void) {
  is_open = 1;
  decided = 1;
  focus = B_DIAGNOSTICS;
  entry = 1.0f;
  phase = 0.0f;
}

void whatsnew142_first_turn(void) {
  if (decided) return;
  decided = 1;
  if (watched()) return;
  is_open = 1;
  focus = B_DIAGNOSTICS;
  entry = 0.0f;
  phase = 0.0f;
}

static void close_(int run) {
  is_open = 0;
  data_write(N142_FILE, "1\n");
  data_write(N142_FILE_14, "1\n");
  watchedCache = 1;
  // 1 = records the presentation as seen (the screen opens straight on the goal);
  // 0 = just doesn't show it this session.
  diagnostics_intro_dismiss(run);
  request = run;
}

void whatsnew142_event(const SDL_Event *e) {
  SDL_Keycode k;
  if (!is_open || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_LEFT) { focus = B_AFTER; return; }
  if (k == SDLK_RIGHT) { focus = B_DIAGNOSTICS; return; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    close_(focus == B_DIAGNOSTICS);
    return;
  }
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK)
    close_(0);
}

void whatsnew142_update(float dt, Uint32 now) {
  (void)now;
  if (!is_open && entry < 0.002f) { entry = 0.0f; return; }
  if (settings_animations_reduced()) {
    entry = is_open ? 1.0f : 0.0f;
    phase = 0.0f;
    return;
  }
  entry = anim_ramp(entry, is_open ? 1.0f : 0.0f, dt,
                       is_open ? N142_OPEN_MS : N142_CLOSE_MS);
  if (is_open) {
    phase += dt * 1.6f;
    if (phase > 6.2831853f) phase -= 6.2831853f;
  }
}

// The same four-color palette as the 1.4 illustration.
static const float PALETTE[4][3] = {
  { 0.98f, 0.37f, 0.36f },  // coral
  { 1.00f, 0.74f, 0.18f },  // amarelo
  { 0.24f, 0.82f, 0.72f },  // turquesa
  { 0.62f, 0.46f, 0.96f }   // violeta
};

// Short segment with GFX_LINE (see gfx.h): the envelope is the segment itself
// plus the halo, and all of them here are small — no need to split into pieces
// like the Explorar constellation.
static void line(float x0, float y0, float x1, float y1, float esp, float halo,
                  float r, float g, float b, float a) {
  GfxRect q;
  if (a <= 0.004f) return;
  q.x = fminf(x0, x1) - halo; q.y = fminf(y0, y1) - halo;
  q.w = fabsf(x1 - x0) + 2.0f * halo; q.h = fabsf(y1 - y0) + 2.0f * halo;
  gfx_rect(q, 0, GFX_LINE, esp / q.h, ((x1 - x0) * (y1 - y0) < 0.0f) ? 1.0f : 0.0f,
           0, halo / q.h, r, g, b, a);
}

// The Magic Remote cursor as pointer.c draws it: white disc, dark core
// and shadow. `sobre` grows the disc as when there is a target underneath.
static void cursor(float px, float py, float d, float a) {
  gfx_color((GfxRect){ px - d * 0.5f - 3.0f, py - d * 0.5f - 1.0f, d + 6.0f, d + 6.0f },
          0.5f, 0, 0, 0, 0.45f * a);
  gfx_color((GfxRect){ px - d * 0.5f, py - d * 0.5f, d, d }, 0.5f, 1, 1, 1, 0.96f * a);
  d -= d * 0.38f;
  gfx_color((GfxRect){ px - d * 0.5f, py - d * 0.5f, d, d }, 0.5f,
          0.10f, 0.11f, 0.13f, 0.75f * a);
}

// THE ILLUSTRATION: the 1.4 TV, now with the sky of stories on the screen —
// five connected stars — and the remote's cursor resting on one of them.
// It conveys three highlights at once without depending on catalog art.
static void drawFigure(float x, float y, float w, float h, float a, float t) {
  static const float NODES[5][2] = {
    { -78.0f, -30.0f }, { -24.0f, -58.0f }, { 30.0f, -14.0f },
    { 86.0f, -46.0f }, { -2.0f, 38.0f }
  };
  static const int LINKS[5][2] = { {0,1}, {1,2}, {2,3}, {2,4}, {0,4} };
  float ar, ag, ab;
  float cx = x + w * 0.5f;
  float cy = y + h * 0.52f + sinf(t * 1.4f) * 3.0f;
  float sx = cx - 6.0f, sy = cy - 10.0f;   // center of the TV screen
  int i;
  settings_accent(&ar, &ag, &ab);

  gfx_color((GfxRect){ x, y, w, h }, 28.0f / h, 0.035f, 0.055f, 0.105f, a);
  gfx_rect((GfxRect){ cx - 200.0f, cy - 200.0f, 400.0f, 400.0f },
           0, GFX_DISK, 0, 0, 0, 0, ar, ag, ab, 0.075f * a);
  // NO GFX_RING here: the ring is `abs(d) < thickness` in the SDF of the
  // rectangle itself, and the outer half is cut off by the quad — on a big circle that
  // shows up as four straight stretches. A second disc, violet and faint, does
  // the same job as a frame.
  gfx_rect((GfxRect){ cx - 176.0f, cy - 176.0f, 352.0f, 352.0f },
           0, GFX_DISK, 0, 0, 0, 0,
           PALETTE[3][0], PALETTE[3][1], PALETTE[3][2], 0.10f * a);

  // Loose stars outside the TV: the sky continues beyond the frame.
  { static const float LOOSE[8][3] = {
      { -176.0f, -120.0f, 5.0f }, { 150.0f, -150.0f, 4.0f }, { 188.0f, 30.0f, 6.0f },
      { -190.0f, 70.0f, 4.0f }, { -120.0f, 168.0f, 5.0f }, { 128.0f, 150.0f, 4.0f },
      { 40.0f, -178.0f, 3.0f }, { -60.0f, -170.0f, 4.0f } };
    for (i = 0; i < 8; i++) {
      float tw = 0.55f + 0.45f * (0.5f + 0.5f * sinf(t * 2.0f + (float)i * 1.7f));
      float s = LOOSE[i][2];
      gfx_color((GfxRect){ cx + LOOSE[i][0] - s * 0.5f, cy + LOOSE[i][1] - s * 0.5f, s, s },
              0.5f, 0.86f, 0.90f, 1.0f, tw * a);
    } }

  // Antenna, coral frame, dark screen.
  gfx_color((GfxRect){ cx - 5.0f, cy - 128.0f, 10.0f, 30.0f }, 0.5f,
          PALETTE[1][0], PALETTE[1][1], PALETTE[1][2], a);
  gfx_color((GfxRect){ cx - 28.0f, cy - 136.0f, 56.0f, 9.0f }, 0.5f,
          PALETTE[1][0], PALETTE[1][1], PALETTE[1][2], a);
  gfx_color((GfxRect){ cx - 158.0f, cy - 106.0f, 316.0f, 196.0f }, 0.10f,
          PALETTE[0][0], PALETTE[0][1], PALETTE[0][2], a);
  gfx_color((GfxRect){ cx - 144.0f, cy - 92.0f, 288.0f, 168.0f }, 0.075f,
          0.030f, 0.034f, 0.070f, a);
  gfx_rect((GfxRect){ cx - 150.0f, cy - 120.0f, 260.0f, 200.0f },
           0, GFX_SHADOW, 0.35f, 0, 0, 0, ar, ag, ab, 0.18f * a);

  // A constelacao: elos primeiro, estrelas por cima.
  for (i = 0; i < 5; i++) {
    const float *p0 = NODES[LINKS[i][0]], *p1 = NODES[LINKS[i][1]];
    line(sx + p0[0], sy + p0[1], sx + p1[0], sy + p1[1], 2.2f, 7.0f,
          ar, ag, ab, 0.80f * a);
  }
  // The highlight of the star the cursor landed on: accent disc under
  // the white star (the Explorar focus), and not a ring — see above.
  gfx_color((GfxRect){ sx + NODES[2][0] - 17.0f, sy + NODES[2][1] - 17.0f, 34.0f, 34.0f },
          0.5f, ar, ag, ab, a);
  for (i = 0; i < 5; i++) {
    float s = i == 2 ? 20.0f : 12.0f;
    const float *c = PALETTE[i & 3];
    gfx_rect((GfxRect){ sx + NODES[i][0] - s, sy + NODES[i][1] - s, s * 2.0f, s * 2.0f },
             0, GFX_SHADOW, 0.5f, 0, 0, 0, c[0], c[1], c[2], 0.35f * a);
    gfx_color((GfxRect){ sx + NODES[i][0] - s * 0.5f, sy + NODES[i][1] - s * 0.5f, s, s },
            0.5f, i == 2 ? 1.0f : c[0], i == 2 ? 1.0f : c[1], i == 2 ? 1.0f : c[2], a);
  }

  // TV feet.
  gfx_color((GfxRect){ cx - 110.0f, cy + 98.0f, 44.0f, 20.0f }, 0.22f,
          PALETTE[3][0], PALETTE[3][1], PALETTE[3][2], a);
  gfx_color((GfxRect){ cx + 66.0f, cy + 98.0f, 44.0f, 20.0f }, 0.22f,
          PALETTE[3][0], PALETTE[3][1], PALETTE[3][2], a);

  // The cursor arrives diagonally and lands next to the focused star.
  cursor(sx + NODES[2][0] + 24.0f + sinf(t) * 4.0f,
         sy + NODES[2][1] + 26.0f + cosf(t * 1.3f) * 3.0f, 30.0f, a);
}

typedef struct { const char *title_text, *description; } N142Highlight;

static const N142Highlight HIGHLIGHTS[] = {
  { "Magic Remote pointer",
    "Point and click around the app with the LG remote." },
  { "Anime ASS subtitles",
    "Drawn by the app itself, fully styled and right on time." },
  { "Faster artwork",
    "Plus a featured row with truly different art: Apple TV, TMDB and anime." },
  { "Diagnostics and automatic tuning",
    "The app measures this TV and tunes itself to it." }
};

// One small drawing per highlight, on the 18 % highlight disc from 1.4.
static void miniChart(float x, float y, int kind, float ar, float ag, float ab, float a) {
  float xr = 0.93f, xg = 0.95f, xb = 0.99f;
  gfx_rect((GfxRect){ x, y, N142_ICON, N142_ICON }, 0, GFX_DISK, 0, 0, 0, 0,
           ar, ag, ab, 0.18f * a);
  switch (kind) {
    case 0:  // cursor sobre um alvo
      gfx_color((GfxRect){ x + 10, y + 12, 22, 16 }, 4.0f / 16.0f, ar, ag, ab, 0.45f * a);
      cursor(x + 32.0f, y + 32.0f, 16.0f, a);
      break;
    case 1:  // tres estrelas ligadas
      line(x + 13, y + 32, x + 24, y + 16, 1.6f, 3.0f, xr, xg, xb, 0.75f * a);
      line(x + 24, y + 16, x + 37, y + 30, 1.6f, 3.0f, xr, xg, xb, 0.75f * a);
      gfx_color((GfxRect){ x + 10, y + 29, 7, 7 }, 0.5f, PALETTE[2][0], PALETTE[2][1], PALETTE[2][2], a);
      gfx_color((GfxRect){ x + 20, y + 12, 9, 9 }, 0.5f, xr, xg, xb, a);
      gfx_color((GfxRect){ x + 34, y + 27, 7, 7 }, 0.5f, PALETTE[1][0], PALETTE[1][1], PALETTE[1][2], a);
      break;
    case 2:  // falas coloridas
      gfx_color((GfxRect){ x + 10, y + 14, 30, 4 }, 0.5f, xr, xg, xb, a);
      gfx_color((GfxRect){ x + 10, y + 22, 20, 4 }, 0.5f, PALETTE[0][0], PALETTE[0][1], PALETTE[0][2], a);
      gfx_color((GfxRect){ x + 10, y + 30, 27, 4 }, 0.5f, PALETTE[2][0], PALETTE[2][1], PALETTE[2][2], a);
      gfx_color((GfxRect){ x + 10, y + 38, 14, 4 }, 0.5f, PALETTE[1][0], PALETTE[1][1], PALETTE[1][2], a);
      break;
    case 3:  // tres artes diferentes, lado a lado
      gfx_color((GfxRect){ x + 8, y + 15, 12, 20 }, 3.0f / 20.0f, PALETTE[3][0], PALETTE[3][1], PALETTE[3][2], a);
      gfx_color((GfxRect){ x + 19, y + 11, 13, 28 }, 3.0f / 28.0f, xr, xg, xb, a);
      gfx_color((GfxRect){ x + 31, y + 15, 12, 20 }, 3.0f / 20.0f, PALETTE[2][0], PALETTE[2][1], PALETTE[2][2], a);
      break;
    default: // barras de medida subindo
      gfx_color((GfxRect){ x + 11, y + 28, 6, 11 }, 0.3f, xr, xg, xb, 0.60f * a);
      gfx_color((GfxRect){ x + 20, y + 21, 6, 18 }, 0.3f, xr, xg, xb, 0.80f * a);
      gfx_color((GfxRect){ x + 29, y + 13, 6, 26 }, 0.3f, ar, ag, ab, a);
      gfx_color((GfxRect){ x + 10, y + 41, 27, 2 }, 0.5f, xr, xg, xb, 0.40f * a);
      break;
  }
}

static void highlight(float x, float y, float w, int i, float a) {
  float ar, ag, ab, local, yy, alpha;
  float tx = x + N142_ICON + 22.0f;
  float tw = w - N142_ICON - 22.0f;
  settings_accent(&ar, &ag, &ab);
  local = settings_animations_reduced()
      ? 1.0f : anim_clamp((a - 0.04f * (float)i) * 4.0f, 0.0f, 1.0f);
  yy = y + (1.0f - local) * 16.0f;
  alpha = a * local;
  miniChart(x, yy + 8.0f, i ? i + 1 : 0, ar, ag, ab, alpha);
  { TxtLine t = txt_line_cut(TXT_CALLOUT, i18n(HIGHLIGHTS[i].title_text),
                                 246, 247, 252, 255, tw);
    txt_draw_alpha(t, tx, yy + 2.0f, alpha); }
  txt_block(TXT_CAPTION, i18n(HIGHLIGHTS[i].description), 178, 186, 201,
            tx, yy + 38.0f, tw, 24.0f, alpha * 0.96f, 2);
}

static void pointerFocus(int b, int nothing) { (void)nothing; focus = b; }

void whatsnew142_draw(Uint32 now) {
  float a = anim_smooth(entry), dy;
  float ar, ag, ab;
  (void)now;
  if (entry < 0.002f) return;
  settings_accent(&ar, &ag, &ab);

  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0.0f, 0, 0, 0, 0.74f * entry);
  dy = (1.0f - a) * 34.0f;
  gfx_color((GfxRect){ N142_X, N142_Y + dy, N142_W, N142_H },
          30.0f / N142_H, 0.055f, 0.058f, 0.068f, 0.94f * a);
  gfx_light_corner((GfxRect){ N142_X, N142_Y + dy, N142_W, N142_H },
                30.0f / N142_H, N142_W * 0.10f, -N142_H * 0.10f,
                N142_H * 0.65f, ar, ag, ab, 0.22f * a);
  gfx_crop(N142_X, N142_Y + dy, N142_W, N142_H);

  { float fx = N142_X + N142_PAD;
    { TxtLine t = txt_line(TXT_CAPTION2, i18n("NEW IN 1.4.2"), 155, 166, 185, 255);
      txt_draw_alpha(t, fx, N142_Y + dy + 56.0f, a * 0.92f); }
    txt_block(TXT_TITLE2, i18n("What's new"), 248, 249, 252,
              fx, N142_Y + dy + 88.0f, N142_FIG_W, 58.0f, a, 2);
    txt_block(TXT_BODY,
              i18n("A release made to point, explore and fit the app to your TV."),
              205, 213, 226, fx, N142_Y + dy + 166.0f, N142_FIG_W, 34.0f, a * 0.98f, 3);
    drawFigure(fx, N142_Y + dy + 290.0f, N142_FIG_W, N142_H - 290.0f - N142_PAD,
                  a, phase); }

  { int i;
    float y0 = N142_Y + dy + 58.0f;
    for (i = 0; i < (int)(sizeof HIGHLIGHTS / sizeof HIGHLIGHTS[0]); i++)
      highlight(N142_TXT_X, y0 + (float)i * N142_FEAT_H, N142_TXT_W, i, a); }

  // THE FOOTER: a thin rule, the diagnostic sentence and the two buttons from the table
  // (buttons.h) aligned at the bottom, the primary on the right and with focus
  // on open — OK alone already runs the diagnostic.
  { float yBase = N142_Y + dy + N142_H - N142_PAD;   // base of the buttons
    float yFillet = N142_Y + dy + 58.0f +
                    (float)(sizeof HIGHLIGHTS / sizeof HIGHLIGHTS[0]) * N142_FEAT_H + 14.0f;
    const char *rotP = i18n("Run diagnostics");
    const char *rotS = i18n("Later");
    float wP = button_width(rotP, NULL, 1), wS = button_width(rotS, NULL, 0);
    GfxRect bP = { N142_X + N142_W - N142_PAD - wP, yBase - BUTTON_H_PRIMARY,
                   wP, BUTTON_H_PRIMARY };
    GfxRect bS = { bP.x - BUTTON_GAP - wS, yBase - BUTTON_H_SECONDARY,
                   wS, BUTTON_H_SECONDARY };
    gfx_color((GfxRect){ N142_TXT_X, yFillet, N142_TXT_W, 1.5f }, 0.0f,
            1.0f, 1.0f, 1.0f, 0.08f * a);
    txt_block(TXT_BODY,
              i18n("It takes 1 minute: it measures this TV, tunes the app on its own and sends the report so we can make Roroflix better for everyone."),
              214, 219, 230, N142_TXT_X, yFillet + 26.0f, N142_TXT_W, 34.0f, a * 0.98f, 3);
    button_pill(bS, rotS, NULL, focus == B_AFTER ? 1.0f : 0.0f, 0, 0, a);
    button_pill(bP, rotP, NULL, focus == B_DIAGNOSTICS ? 1.0f : 0.0f, 1, 0, a);
    if (is_open) {
      pointer_target(bS.x, bS.y, bS.w, bS.h, pointerFocus, NULL, B_AFTER, 0);
      pointer_target(bP.x, bP.y, bP.w, bP.h, pointerFocus, NULL, B_DIAGNOSTICS, 0);
    } }
  gfx_no_crop();
}
