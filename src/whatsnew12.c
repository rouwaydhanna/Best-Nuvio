// Card of NOVIDADES OF 1.2 — three pages: the guide, the channels, the addons.
//
// WHY IT EXISTS: the rule in RELEASE.md. Every version that changes what the person
// sees or feels announces it INSIDE the app, not only in the GitHub notes. 1.2
// redoes the TV Guide — list mode, channel addons without leaving it, neighboring
// channel primed — and whoever opens the app after updating needs to know
// that it changed and how to get there, otherwise the new screen reads as "they messed with
// my guide".
//
// THE MOLD IS whatsnew11.c's: central card, figure on the left drawn
// with gfx.h's primitives (there is no SVG), feature column on the right with
// icon + title + text, short slide between pages, dots in the footer.
// Copied and not called from there because the functions there are `static` and this
// card must not be able to break that one.
//
// THE MARKER IS PER CONTENT, not per version: "novidades-12.txt" covers THIS
// round. Whoever saw the 1.1 card and did not see this one sees only this one. The rule from
// whatsnew.c.
//
// WHAT THIS CARD DOES NOT SAY, on purpose: nothing about "faster", "better",
// number of channels or of addons. Only what exists and where it is. A claim about
// performance without measurement is what the house rule forbids on screen.
#include "whatsnew12.h"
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

#define N12_FILE "novidades-12.txt"

#define N12_W        1440.0f
#define N12_H         800.0f
#define N12_X        ((NV_SCREEN_W - N12_W) * 0.5f)
#define N12_Y        ((NV_SCREEN_H - N12_H) * 0.5f)
#define N12_PAD        64.0f
#define N12_FIG_W     620.0f
#define N12_TXT_X     (N12_X + N12_PAD + N12_FIG_W + 56.0f)
#define N12_TXT_W     (N12_X + N12_W - N12_PAD - N12_TXT_X)
#define N12_FEAT_H    124.0f
#define N12_FEAT_ICO   64.0f
#define N12_OPEN_MS  280.0f
#define N12_CLOSE_MS 160.0f
#define N12_PAGE_MS    170.0f
#define N12_PAGES       3

static int   is_open, decided, page, direction;
static float entry, step = 1.0f;

int whatsnew12_is_open(void) { return is_open; }

// Without a writable folder this is a no-op and the card comes back on the next startup; that is
// honest, and data.c already said in the log why there is no folder.
static void markWatched(void) { data_write(N12_FILE, "1\n"); }

void whatsnew12_open(int page2) {
  is_open = 1;
  decided = 1;
  page = (page2 < 0 || page2 >= N12_PAGES) ? 0 : page2;
  direction = 0;
  step = 1.0f;
  entry = 1.0f;
}

void whatsnew12_first_turn(void) {
  char *s;
  if (decided) return;
  decided = 1;
  s = data_read(N12_FILE);
  if (s) { free(s); return; }
  is_open = 1;
  page = 0;
  direction = 0;
  step = 1.0f;
}

static void close_(void) {
  is_open = 0;
  markWatched();
}

static void go(int d) {
  int new2 = page + d;
  if (new2 < 0 || new2 >= N12_PAGES) return;
  page = new2;
  direction = d;
  // With reduced animations the page swaps dry; the footer dots already say
  // that we moved.
  step = settings_animations_reduced() ? 1.0f : 0.0f;
}

void whatsnew12_event(const SDL_Event *e) {
  SDL_Keycode k;
  if (!is_open || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_LEFT)  { go(-1); return; }
  if (k == SDLK_RIGHT) { go(+1); return; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    if (page < N12_PAGES - 1) go(+1);
    else close_();
    return;
  }
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
    close_();
    return;
  }
  // UP/DOWN swallowed: leaking would move the home's focus from under the card.
}

void whatsnew12_update(float dt, Uint32 now) {
  (void)now;
  if (step < 1.0f) step = anim_ramp(step, 1.0f, dt, N12_PAGE_MS);
  if (!is_open && entry < 0.002f) { entry = 0.0f; return; }
  if (settings_animations_reduced()) { entry = is_open ? 1.0f : 0.0f; return; }
  entry = anim_ramp(entry, is_open ? 1.0f : 0.0f, dt,
                       is_open ? N12_OPEN_MS : N12_CLOSE_MS);
}

// --- PRIMITIVAS ---------------------------------------------------------------

static void bar(float x, float y, float w, float h, float lum, float a) {
  gfx_color((GfxRect){ x, y, w, h }, 0.0f, lum, lum, lum * 1.06f, a);
}

// Focus pill: filled, no outline — the app's focus rule since
// 1.1 (white = where you are).
static void focusPill(GfxRect r, float radiusPx, float a) {
  gfx_color(r, radiusPx / (r.h > 0 ? r.h : 1.0f), 0.96f, 0.96f, 0.97f, a);
}

// --- FIGURES -----------------------------------------------------------------
//
// Each figure is the feature itself in miniature, drawn with what the app
// really draws. A figure that "looks like" the feature but is not it misleads
// at 3 meters — the 1.1 mini-guide already taught that.

// Page 0: the guide in LIST MODE. Three channel rows, a time ruler with
// the "now" line, proportional program blocks. It is the C9 capture to
// scale: 76 px per row became 44, 120 min of strip became whatever fits.
static void figGuideList(float x, float y, float a, Uint32 now) {
  const float LIN_H = 44.0f, NAME_W = 150.0f, TRACK_X = x + NAME_W + 12.0f;
  const float TRACK_W = N12_FIG_W - NAME_W - 12.0f;
  float ar, ag, ab;
  int i;
  settings_accent(&ar, &ag, &ab);

  // Header with the mode selector: Cards | List (active) | Addons.
  { const float PW[3] = { 92.0f, 70.0f, 92.0f };
    const char *R[3] = { "Cards", "List", "Add-ons" };
    float px = x;
    for (i = 0; i < 3; i++) {
      GfxRect p = { px, y, PW[i], 34.0f };
      if (i == 1) focusPill(p, 17.0f, a);
      else        gfx_color(p, 0.5f, 0.15f, 0.16f, 0.19f, a * 0.9f);
      { TxtLine t = txt_line(TXT_CAPTION2, i18n(R[i]),
                               i == 1 ? 20 : 200, i == 1 ? 21 : 203,
                               i == 1 ? 25 : 212, 255);
        txt_draw_alpha(t, px + (PW[i] - t.w) * 0.5f, y + 7.0f, a); }
      px += PW[i] + 8.0f;
    } }

  // Time ruler and the "now" line.
  { float ry = y + 78.0f;
    const char *H[4] = { "16:30", "17:00", "17:30", "18:00" };
    for (i = 0; i < 4; i++) {
      float hx = TRACK_X + (float)i * (TRACK_W / 3.6f);
      TxtLine t = txt_line(TXT_CAPTION2, H[i], 120, 124, 134, 255);
      txt_draw_alpha(t, hx, ry, a * 0.9f);
      bar(hx, ry + 24.0f, 1.0f, 6.0f, 0.30f, a);
    }
    bar(TRACK_X, ry + 30.0f, TRACK_W, 1.0f, 0.22f, a);
    // "now" moves slowly: the live line is what says this is TV, not a list.
    { float nx = TRACK_X + 96.0f + (float)((now / 90) % 60);
      gfx_color((GfxRect){ nx, ry + 16.0f, 2.0f, LIN_H * 3.0f + 30.0f },
              0.0f, ar, ag, ab, a * 0.9f);
      // The "AGORA" (NOW) label sits a step ABOVE the hours, as in the real guide —
      // on the same line it steps on top of the time the line crosses
      // ("NOW" was seen over "16:30" and then over "17:00" on the C9).
      { TxtLine t = txt_line(TXT_CAPTION2, i18n("NOW"), 90, 160, 255, 255);
        txt_draw_alpha(t, nx - t.w * 0.5f, ry - 26.0f, a); } } }

  // Three channel rows, the first one focused.
  { const char *N[3] = { "PREMIERE", "SPORTV", "ESPN" };
    const float BLOCK[3][3] = { { 0.00f, 0.42f, 0.30f },
                                { 0.10f, 0.35f, 0.40f },
                                { 0.00f, 0.55f, 0.25f } };
    for (i = 0; i < 3; i++) {
      float ly = y + 118.0f + (float)i * (LIN_H + 8.0f);
      int f = (i == 0);
      GfxRect bg = { x, ly, N12_FIG_W, LIN_H };
      if (f) focusPill(bg, 8.0f, a);
      else   gfx_color(bg, 0.16f, 0.11f, 0.12f, 0.14f, a * 0.9f);
      { TxtLine t = txt_line(TXT_CAPTION, N[i], f ? settings_ink_focus() : 230, f ? settings_ink_focus() : 232,
                               f ? settings_ink_focus() : 238, 255);
        txt_draw_alpha(t, x + 14.0f, ly + 11.0f, a); }
      // Dois blocos de programa por linha, largura = duracao.
      { float bx = TRACK_X + BLOCK[i][0] * TRACK_W;
        float bw = BLOCK[i][1] * TRACK_W;
        gfx_color((GfxRect){ bx, ly + 6.0f, bw - 4.0f, LIN_H - 12.0f }, 0.35f,
                f ? 0.24f : 0.20f, f ? 0.25f : 0.21f, f ? 0.30f : 0.25f, a);
        gfx_color((GfxRect){ bx + bw, ly + 6.0f, BLOCK[i][2] * TRACK_W - 4.0f,
                           LIN_H - 12.0f }, 0.35f,
                f ? 0.20f : 0.16f, f ? 0.21f : 0.17f, f ? 0.25f : 0.20f, a); }
    } }
}

// Page 1: neighboring channel primed. The focus on one channel, the one below with a
// discreet "preparing" — it is what happens underneath when the focus rests.
static void figNeighbors(float x, float y, float a, Uint32 now) {
  const float LIN_H = 56.0f;
  const char *N[4] = { "PREMIERE 2", "PREMIERE 3", "PREMIERE 4", "PREMIERE 5" };
  float ar, ag, ab;
  int i;
  settings_accent(&ar, &ag, &ab);
  for (i = 0; i < 4; i++) {
    float ly = y + 20.0f + (float)i * (LIN_H + 10.0f);
    int f = (i == 1), viz = (i == 0 || i == 2);
    GfxRect bg = { x, ly, N12_FIG_W, LIN_H };
    if (f) focusPill(bg, 10.0f, a);
    else   gfx_color(bg, 0.18f, 0.11f, 0.12f, 0.14f, a * 0.9f);
    { TxtLine t = txt_line(TXT_BODY, N[i], f ? settings_ink_focus() : 230, f ? settings_ink_focus() : 232,
                             f ? settings_ink_focus() : 238, 255);
      txt_draw_alpha(t, x + 18.0f, ly + 14.0f, a); }
    if (f) {
      TxtLine t = txt_line(TXT_CAPTION2, i18n("WATCHING"), 20, 21, 25, 255);
      txt_draw_alpha(t, x + N12_FIG_W - t.w - 18.0f, ly + 19.0f, a * 0.8f);
    } else if (viz) {
      // The "ready" pulses once and settles: it shows that work was done, not
      // that there is a wait.
      float pulse = 0.55f + 0.45f * (float)(((now / 40) % 50) < 25);
      GfxRect d = { x + N12_FIG_W - 30.0f, ly + LIN_H * 0.5f - 6.0f, 12.0f, 12.0f };
      gfx_color(d, 0.5f, ar, ag, ab, a * pulse);
      { TxtLine t = txt_line(TXT_CAPTION2, i18n("READY"), 150, 154, 165, 255);
        txt_draw_alpha(t, d.x - t.w - 12.0f, ly + 19.0f, a * 0.85f); }
    }
  }
}

// Page 2: the channel addons panel, with the On/Off pill and the
// recommended section with "Instalar" (Install).
//
// The names are the figure's DATA, like page 0's channels: addon proper
// names are not translated, and passing them through i18n() would only put garbage in the table.
static const char *ADDONS_FIG[3] = { "FrostView TV", "Akashi TV", "Meu Futebol" };
static const char *RECOMMENDED_FIG = "IMDB Catalogs";
static void figAddons(float x, float y, float a) {
  const float LIN_H = 62.0f;
  const char **N = ADDONS_FIG;
  const int   L[3] = { 1, 0, 1 };
  int i;
  for (i = 0; i < 3; i++) {
    float ly = y + 8.0f + (float)i * (LIN_H + 8.0f);
    int f = (i == 0);
    GfxRect bg = { x, ly, N12_FIG_W, LIN_H };
    if (f) focusPill(bg, 10.0f, a);
    else   gfx_color(bg, 0.16f, 0.11f, 0.12f, 0.14f, a * 0.9f);
    { TxtLine t = txt_line(TXT_BODY, N[i], f ? settings_ink_focus() : 230, f ? settings_ink_focus() : 232,
                             f ? settings_ink_focus() : 238, 255);
      txt_draw_alpha(t, x + 18.0f, ly + 10.0f, a); }
    { TxtLine t = txt_line(TXT_CAPTION2, i18n("Provides channels"),
                             f ? settings_ink_focus2() : 150, f ? settings_ink_focus2() : 154, f ? settings_ink_focus2() : 165, 255);
      txt_draw_alpha(t, x + 18.0f, ly + 38.0f, a * 0.9f); }
    // The pill: filled = on, ring = off. Same design as the
    // real panel.
    { GfxRect p = { x + N12_FIG_W - 120.0f, ly + 15.0f, 102.0f, 32.0f };
      if (L[i]) gfx_color(p, 0.5f, f ? 0.13f : 0.22f, f ? 0.15f : 0.24f,
                        f ? 0.19f : 0.29f, a);
      else {
        gfx_color(p, 0.5f, f ? 0.13f : 0.30f, f ? 0.15f : 0.31f, f ? 0.19f : 0.36f, a);
        gfx_color((GfxRect){ p.x + 2.0f, p.y + 2.0f, p.w - 4.0f, p.h - 4.0f }, 0.5f,
                f ? 0.96f : 0.11f, f ? 0.96f : 0.12f, f ? 0.97f : 0.14f, a);
      }
      { TxtLine t = txt_line(TXT_CAPTION2, i18n(L[i] ? "On" : "Off"),
                               L[i] ? 240 : (f ? settings_ink_focus() : 200), L[i] ? 241 : (f ? settings_ink_focus() : 203),
                               L[i] ? 245 : (f ? settings_ink_focus() : 212), 255);
        txt_draw_alpha(t, p.x + (p.w - t.w) * 0.5f, p.y + 6.0f, a); } }
  }
  // Recommended: just one, with Install.
  { float ly = y + 8.0f + 3.0f * (LIN_H + 8.0f) + 18.0f;
    { TxtLine t = txt_line(TXT_CAPTION2, i18n("RECOMMENDED"), 120, 124, 134, 255);
      txt_draw_alpha(t, x, ly, a * 0.9f); }
    ly += 28.0f;
    gfx_color((GfxRect){ x, ly, N12_FIG_W, LIN_H }, 0.16f, 0.11f, 0.12f, 0.14f, a * 0.9f);
    { TxtLine t = txt_line(TXT_BODY, RECOMMENDED_FIG, 230, 232, 238, 255);
      txt_draw_alpha(t, x + 18.0f, ly + 10.0f, a); }
    { TxtLine t = txt_line(TXT_CAPTION2, i18n("IMDb lists"), 150, 154, 165, 255);
      txt_draw_alpha(t, x + 18.0f, ly + 38.0f, a * 0.9f); }
    { GfxRect p = { x + N12_FIG_W - 120.0f, ly + 15.0f, 102.0f, 32.0f };
      gfx_color(p, 0.5f, 0.30f, 0.31f, 0.36f, a);
      gfx_color((GfxRect){ p.x + 2.0f, p.y + 2.0f, p.w - 4.0f, p.h - 4.0f }, 0.5f,
              0.11f, 0.12f, 0.14f, a);
      { TxtLine t = txt_line(TXT_CAPTION2, i18n("Install"), 200, 203, 212, 255);
        txt_draw_alpha(t, p.x + (p.w - t.w) * 0.5f, p.y + 6.0f, a); } } }
}

// --- COLUNA DE RECURSOS -----------------------------------------------------

static float feature(float x, float y, float w, const char *icon,
                     const char *ttl, const char *desc, float a) {
  gfx_color((GfxRect){ x, y + 6.0f, N12_FEAT_ICO, N12_FEAT_ICO },
          0.5f, 0.13f, 0.15f, 0.19f, a);
  gfx_icon((GfxRect){ x + 15.0f, y + 21.0f, 34.0f, 34.0f },
            icon, 0.62f, 0.80f, 0.96f, a);
  { TxtLine t = txt_line_cut(TXT_CALLOUT, i18n(ttl), 246, 247, 252, 255,
                                 w - N12_FEAT_ICO - 20.0f);
    txt_draw_alpha(t, x + N12_FEAT_ICO + 20.0f, y + 4.0f, a); }
  { float h = txt_block(TXT_CAPTION, i18n(desc), 176, 180, 190,
                        x + N12_FEAT_ICO + 20.0f, y + 40.0f,
                        w - N12_FEAT_ICO - 20.0f, 27.0f, a * 0.95f, 2);
    return h > N12_FEAT_H - 40.0f ? h + 40.0f : N12_FEAT_H; }
}

static void points(float x, float y, float a) {
  float ar, ag, ab;
  int i;
  settings_accent(&ar, &ag, &ab);
  for (i = 0; i < N12_PAGES; i++) {
    float d = (i == page) ? 16.0f : 10.0f;
    GfxRect p = { x + (float)i * 26.0f + (16.0f - d) * 0.5f,
                  y + (16.0f - d) * 0.5f, d, d };
    if (i == page) gfx_color(p, 0.5f, ar, ag, ab, a);
    else             gfx_color(p, 0.5f, 0.34f, 0.35f, 0.40f, a * 0.9f);
  }
}

static const char *titlePage(int p) {
  switch (p) {
    case 0:  return "The guide became a guide";
    case 1:  return "Zap without waiting";
    default: return "Add-ons, inside the guide";
  }
}

void whatsnew12_draw(Uint32 now) {
  float a = anim_smooth(entry), dy, y, ap, dx;
  if (entry < 0.002f) return;

  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0.0f, 0, 0, 0,
          0.72f * entry);

  dy = (1.0f - a) * 36.0f;
  // FLOATING CARD in the "new look" (menu.c, 21/09/2026): 28 px corners
  // by the shorter side (the height), translucent background and ONE diffuse light in the
  // highlight color coming in from the top-left corner, attached to the card's corners
  // (GFX_LIGHT). With the full-screen veil already paid for, it is the last big layer here.
  { GfxRect p = { N12_X, N12_Y + dy, N12_W, N12_H };
    float ar, ag, ab; settings_accent(&ar, &ag, &ab);
    gfx_color(p, 28.0f / N12_H, 0.055f, 0.058f, 0.068f, 0.94f * a);
    gfx_light_corner(p, 28.0f / N12_H, N12_H * 0.1f, -N12_H * 0.1f, N12_H * 0.65f, ar, ag, ab, 0.22f * a);
    gfx_crop(N12_X, N12_Y + dy, N12_W, N12_H); }

  { float s = anim_smooth(step);
    dx = (1.0f - s) * 44.0f * (float)(direction >= 0 ? 1 : -1);
    ap = a * (0.30f + 0.70f * s); }

  // --- coluna da figura ------------------------------------------------------
  { float fx = N12_X + N12_PAD + dx, fy = N12_Y + dy + 176.0f;
    { TxtLine t = txt_line(TXT_CAPTION2, i18n("NEW IN 1.2"),
                             150, 154, 165, 255);
      txt_draw_alpha(t, fx, N12_Y + dy + 64.0f, ap * 0.92f); }
    { TxtLine t = txt_line_cut(TXT_TITLE3, i18n(titlePage(page)),
                                   246, 247, 252, 255, N12_FIG_W + 40.0f);
      txt_draw_alpha(t, fx, N12_Y + dy + 96.0f, ap); }
    switch (page) {
      case 0:  figGuideList(fx, fy, ap, now); break;
      case 1:  figNeighbors(fx, fy, ap, now);  break;
      default: figAddons(fx, fy, ap);           break;
    } }

  // --- coluna de recursos ----------------------------------------------------
  y = N12_Y + dy + 96.0f;
  { float fx = N12_TXT_X + dx, fw = N12_TXT_W;
    switch (page) {
      case 0:
        y += feature(fx, y, fw, "menu_guide",
              "List mode",
              "One channel per line with the time strip beside it, like a TV guide. Cards are still in the switch at the top.", ap);
        y += feature(fx, y, fw, "aspecto",
              "Cards or list, your call",
              "The switch in the header toggles it. The app remembers your choice.", ap);
        y += feature(fx, y, fw, "avancar",
              "← → move along the grid",
              "Half an hour per press, up to three hours ahead. Holding ↑↓ still jumps categories.", ap);
        break;
      case 1:
        y += feature(fx, y, fw, "fluxo",
              "The neighbours get ready",
              "With the focus resting on a channel, the app already looks up sources for the one above and the one below.", ap);
        y += feature(fx, y, fw, "play",
              "OK plays without the wait",
              "If you go to one of them, the source is already at hand. Anywhere else works as before.", ap);
        break;
      default:
        y += feature(fx, y, fw, "addon",
              "Turn on and off without leaving the guide",
              "The Add-ons button in the header lists the ones on your account. One OK turns it on or off, for the whole app.", ap);
        y += feature(fx, y, fw, "mais",
              "Recommended, with Install",
              "A hand-kept list. Not a ranking: there is no public measure of add-on popularity.", ap);
        y += feature(fx, y, fw, "check",
              "Which ones provide channels",
              "Each add-on says whether it has a channel catalog, including the ones turned off.", ap);
        break;
    } }

  // --- rodape ----------------------------------------------------------------
  points(N12_TXT_X, N12_Y + dy + N12_H - 104.0f, a);
  { const char *hint = page < N12_PAGES - 1
        ? "OK or → to continue · Back closes"
        : "OK to start";
    TxtLine t = txt_line_cut(TXT_CAPTION2, i18n(hint),
                                 140, 144, 154, 255, N12_TXT_W);
    txt_draw_alpha(t, N12_TXT_X, N12_Y + dy + N12_H - 62.0f, a * 0.85f); }

  gfx_no_crop();
}
