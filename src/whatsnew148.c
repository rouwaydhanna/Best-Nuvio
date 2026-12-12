// WHAT'S NEW IN 1.4.8 card.
//
// Owner's request: "the what's new with all the changes [...] put in a sneak
// peek of match color with the logo, like a logo and the components in
// gradient". So the card has ONE element in charge, the PREVIEW: a miniature
// title page (background, logo, year, Reproduzir with the focus ring,
// progress bar) painted with the palette that the live color takes from the logo and art.
// Every 4 s it moves to another of the three titles and the colors move along.
// Beside it, the changes in five groups of one or two lines.
//
// NO COLOR REIMPLEMENTED HERE. The palette is live_color_extract's, annotated
// by tex_cache's decode thread (the art requested as hero, the logo because it is
// transparent) and read with live_color_palette; the blend between two titles is in
// OKLab with corviva's conversions; the button and ring gradients are
// the GFX_COLOR_GRAD and GFX_RING_GRAD programs, and the light behind is the GFX_AMBIENT
// (gfx_ambient). These three programs read the colors from globals (nv_grad_live,
// nv_ambient_live): the preview DRESSES the globals with its palette only while
// drawing and gives them back right after (vestir/despir). The interface color
// doesn't change — the card's own button stays in the person's color.
//
// NO NETWORK: the three titles come from deploy/app/art (background, logo and the line of
// catalogo.txt), the same ones as the package's home.
//
// THE MARK IS "novidades-150.txt" (the version came out as 1.5.0). It comes AFTER the 1.4.2 card in the queue of
// app.c: someone jumping from 1.4.1 reads the two in the order they arrived.
#include "whatsnew148.h"
#include "data.h"
#include "settings.h"
#include "live_color.h"
#include "gfx.h"
#include "buttons.h"
#include "text.h"
#include "tex_cache.h"
#include "anim.h"
#include "layout.h"
#include "lang.h"
#include "pointer.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define N148_FILE         "novidades-150.txt"
#define N148_W           1720.0f
#define N148_H            960.0f
#define N148_X           ((NV_SCREEN_W - N148_W) * 0.5f)
#define N148_Y           ((NV_SCREEN_H - N148_H) * 0.5f)
#define N148_PAD           52.0f
#define N148_RADIUS          32.0f
// The preview: the whole left column, above the footer.
#define N148_PV_W         820.0f
#define N148_PV_H         (N148_H - 2.0f * N148_PAD - 36.0f - BUTTON_H_PRIMARY)
#define N148_PV_RADIUS       26.0f
#define N148_ART_H       500.0f
#define N148_COL_GAP       60.0f
#define N148_TXT_X        (N148_X + N148_PAD + N148_PV_W + N148_COL_GAP)
#define N148_TXT_W        (N148_X + N148_W - N148_PAD - N148_TXT_X)
#define N148_ICON         44.0f
#define N148_OPEN_MS     280.0f
#define N148_CLOSE_MS    160.0f
// The cycle: 4 s per title, 700 ms of transition (colors and art together).
#define N148_CYCLE_S        4.0f
#define N148_SWAP_S        0.7f

enum { B_AFTER = 0, B_SPEED = 1, B_COLOR = 2, B_N };

static int   is_open, decided, focus = B_COLOR, request;
static float entry, clock_, phase;
static char  dirArt[512] = "deploy/app/art";

// ---------------------------------------------------------------- the titles
//
// Three from the package with a COLORED logo and hues far from each other — the logo
// of "June & John" goes from orange to magenta, the one of "Lost" is teal and the one
// of "Outcome" goes from orange to green. Chosen on the live color contact sheet
// (tests/live_color_sheet_shot.sh) run over the package's 40 artworks.
#define N148_NT 3
static const int INDICES[N148_NT] = { 30, 21, 6 };

typedef struct {
  char bg[600], logo[600];
  char year[48], dur[48], age[8];
  int  hasPalette;
  // The nine colors in live_color_frame order: highlight, base, three gradient
  // stops and four region lights.
  float color[9][3];
} Title;

static Title ttl[N148_NT];
static int loaded;

// Copies field `n` (0..) of an "a|b|c" line into `d`.
static void field(const char *line, int n, char *d, size_t size) {
  const char *p = line, *q;
  size_t k;
  while (n-- > 0 && p) { p = strchr(p, '|'); if (p) p++; }
  d[0] = 0;
  if (!p) return;
  q = strchr(p, '|');
  k = q ? (size_t)(q - p) : strcspn(p, "\r\n");
  if (k >= size) k = size - 1;
  memcpy(d, p, k);
  d[k] = 0;
}

// "2026  ·  38 min" -> "2026" e "38 min".
static void yearEDuration(const char *s, char *year, size_t in, char *dur, size_t nd) {
  const char *sep = strstr(s, "·");
  size_t k;
  year[0] = dur[0] = 0;
  if (!sep) { snprintf(year, in, "%s", s); return; }
  k = (size_t)(sep - s);
  while (k > 0 && s[k - 1] == ' ') k--;
  if (k >= in) k = in - 1;
  memcpy(year, s, k); year[k] = 0;
  sep += strlen("·");
  while (*sep == ' ') sep++;
  snprintf(dur, nd, "%s", sep);
}

static void loadTitles(void) {
  char path_str[600], line[2048], rel[512], meta[96];
  int n = 0, i;
  FILE *f;
  if (loaded) return;
  loaded = 1;
  memset(ttl, 0, sizeof ttl);
  snprintf(path_str, sizeof path_str, "%s/catalogo.txt", dirArt);
  f = fopen(path_str, "r");
  // Without a catalog the line is empty and the preview draws only background and logo: the
  // file names follow the package's numbering.
  for (i = 0; i < N148_NT; i++) {
    snprintf(ttl[i].bg, sizeof ttl[i].bg, "%s/%02d.jpg", dirArt, INDICES[i]);
    snprintf(ttl[i].logo, sizeof ttl[i].logo, "%s/logo/%02d.png", dirArt, INDICES[i]);
  }
  if (!f) return;
  while (fgets(line, sizeof line, f)) {
    if (line[0] == '\n' || line[0] == '#') continue;
    for (i = 0; i < N148_NT; i++) {
      if (INDICES[i] != n) continue;
      field(line, 0, rel, sizeof rel);
      if (rel[0]) snprintf(ttl[i].bg, sizeof ttl[i].bg, "%s/%s", dirArt, rel);
      field(line, 2, rel, sizeof rel);
      if (rel[0]) snprintf(ttl[i].logo, sizeof ttl[i].logo, "%s/%s", dirArt, rel);
      field(line, 5, meta, sizeof meta);
      yearEDuration(meta, ttl[i].year, sizeof ttl[i].year, ttl[i].dur, sizeof ttl[i].dur);
      field(line, 6, ttl[i].age, sizeof ttl[i].age);
    }
    n++;
  }
  fclose(f);
}

// The same source choice as live_color_frame: the logo gives the highlight and the
// gradient when it has color; the art gives the base and the lights.
static void fetchPalettes(void) {
  int i, k;
  for (i = 0; i < N148_NT; i++) {
    LiveColorPalette art_img, logo;
    const LiveColorPalette *source2;
    int hasArt, hasLogo;
    if (ttl[i].hasPalette) continue;
    hasArt = live_color_palette(ttl[i].bg, &art_img);
    hasLogo = live_color_palette(ttl[i].logo, &logo);
    if (!hasArt || !hasLogo) continue;
    source2 = logo.ok ? &logo : &art_img;
    memcpy(ttl[i].color[0], source2->accent, sizeof ttl[i].color[0]);
    memcpy(ttl[i].color[1], art_img.base, sizeof ttl[i].color[1]);
    for (k = 0; k < 3; k++) memcpy(ttl[i].color[2 + k], source2->grad[k], sizeof ttl[i].color[0]);
    for (k = 0; k < 4; k++) memcpy(ttl[i].color[5 + k], art_img.region[k], sizeof ttl[i].color[0]);
    ttl[i].hasPalette = 1;
  }
}

int whatsnew148_preview_ready(void) {
  int i;
  for (i = 0; i < N148_NT; i++) if (!ttl[i].hasPalette) return 0;
  return loaded;
}

// Requests the six textures. The art goes through the HERO request: only for it does the
// decode thread annotate the palette of an opaque art (tex_cache.c, heroRequest).
static void requestArts(void) {
  int i;
  for (i = 0; i < N148_NT; i++) {
    tex_get_hero(ttl[i].bg);
    tex_get_larg(ttl[i].logo, 440.0f);
  }
}

// ------------------------------------------------------------------- estado
void whatsnew148_dir(const char *d) {
  if (d && d[0]) snprintf(dirArt, sizeof dirArt, "%s", d);
  loaded = 0;
}

int whatsnew148_is_open(void) { return is_open; }

int whatsnew148_request(void) {
  int p = request;
  request = N148_ASKED_NOTHING;
  return p;
}

static void begin(float e) {
  is_open = 1;
  decided = 1;
  focus = B_COLOR;
  entry = e;
  clock_ = 0.0f;
  phase = 0.0f;
  loadTitles();
  requestArts();
}

void whatsnew148_open(void) { begin(1.0f); }

void whatsnew148_first_turn(void) {
  char *s;
  if (decided) return;
  decided = 1;
  s = data_read(N148_FILE);
  if (s) { free(s); return; }
  begin(0.0f);
}

static void close_(int oThat) {
  is_open = 0;
  data_write(N148_FILE, "1\n");
  request = oThat;
}

void whatsnew148_event(const SDL_Event *e) {
  SDL_Keycode k;
  if (!is_open || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_LEFT)  { if (focus > 0) focus--; return; }
  if (k == SDLK_RIGHT) { if (focus < B_N - 1) focus++; return; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    close_(focus == B_COLOR ? N148_ASKED_COLOR
         : focus == B_SPEED ? N148_ASKED_SPEED : N148_ASKED_NOTHING);
    return;
  }
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK)
    close_(N148_ASKED_NOTHING);
}

void whatsnew148_update(float dt, Uint32 now) {
  (void)now;
  if (!is_open && entry < 0.002f) { entry = 0.0f; return; }
  if (is_open) {
    requestArts();
    fetchPalettes();
    // The cycle only advances with the three palettes in hand: without them the preview would stay
    // stuck on a colorless title and then "jump" to the middle of the cycle.
    if (whatsnew148_preview_ready()) clock_ += dt;
    if (!settings_animations_reduced()) phase += dt;
  }
  if (settings_animations_reduced()) { entry = is_open ? 1.0f : 0.0f; return; }
  entry = anim_ramp(entry, is_open ? 1.0f : 0.0f, dt,
                       is_open ? N148_OPEN_MS : N148_CLOSE_MS);
}

// ------------------------------------------------------------ the live palette
//
// From which title to which, and how much of the transition has run (0..1, with cubic ease-out,
// the same curve as live_color_frame). With reduced animations the swap
// still happens every 4 s (it's the preview's content), but with no transition.
static void cycleNow(int *of, int *to, float *e) {
  int back = (int)floorf(clock_ / N148_CYCLE_S);
  float inside = clock_ - (float)back * N148_CYCLE_S;
  float t = settings_animations_reduced() ? 1.0f
          : anim_clamp(inside / N148_SWAP_S, 0.0f, 1.0f);
  float u = 1.0f - t;
  *to = back % N148_NT;
  *of = back > 0 ? (back - 1) % N148_NT : *to;
  *e = 1.0f - u * u * u;
}

static float palette[9][3];
static int   hasPalette;

static void mix(void) {
  int of, to, k;
  float e;
  cycleNow(&of, &to, &e);
  hasPalette = ttl[to].hasPalette;
  if (!hasPalette) return;
  if (!ttl[of].hasPalette) of = to;
  for (k = 0; k < 9; k++) {
    float a[3], b[3], l[3];
    live_color_srgb_to_oklab(ttl[of].color[k], a);
    live_color_srgb_to_oklab(ttl[to].color[k], b);
    l[0] = a[0] + (b[0] - a[0]) * e;
    l[1] = a[1] + (b[1] - a[1]) * e;
    l[2] = a[2] + (b[2] - a[2]) * e;
    live_color_oklab_to_srgb(l, palette[k]);
  }
}

// DRESS/UNDRESS: the globals that the gradient and light programs read.
static float keepsGrad[3][3], keepsAmb[4][3], keepsForce, keepsTime;
static void dress(void) {
  memcpy(keepsGrad, nv_grad_live, sizeof keepsGrad);
  memcpy(keepsAmb, nv_ambient_live, sizeof keepsAmb);
  keepsForce = nv_ambient_force;
  keepsTime = nv_time_live;
  memcpy(nv_grad_live, palette[2], sizeof keepsGrad);
  memcpy(nv_ambient_live, palette[5], sizeof keepsAmb);
  nv_ambient_force = 1.0f;
  nv_time_live = phase;
}
static void undress(void) {
  memcpy(nv_grad_live, keepsGrad, sizeof keepsGrad);
  memcpy(nv_ambient_live, keepsAmb, sizeof keepsAmb);
  nv_ambient_force = keepsForce;
  nv_time_live = keepsTime;
}

// ------------------------------------------------------------------ a previa
static void drawLogo(int i, float x, float yBase, float a) {
  GLuint t;
  float ap, w, h;
  if (a <= 0.004f) return;
  t = tex_get_larg(ttl[i].logo, 440.0f);
  if (!t) return;
  ap = tex_aspect(ttl[i].logo);
  if (ap <= 0.0f) ap = 3.0f;
  h = 150.0f; w = h * ap;
  if (w > 440.0f) { w = 440.0f; h = w / ap; }
  gfx_tex_aspect_current = 0.0f;
  gfx_rect((GfxRect){ x, yBase - h, w, h }, t,
           tex_brand_dark(ttl[i].logo) ? GFX_BRAND : GFX_TEXT,
           0, 0, 0, 0.0f, 1, 1, 1, a);
}

static void drawArt(int i, GfxRect r, float a) {
  GLuint t;
  if (a <= 0.004f) return;
  t = tex_get_hero(ttl[i].bg);
  if (!t) return;
  gfx_tex_aspect_current = tex_aspect(ttl[i].bg);
  if (gfx_tex_aspect_current <= 0.0f) gfx_tex_aspect_current = 16.0f / 9.0f;
  gfx_rect(r, t, GFX_CARD, 0, 0, 0, N148_PV_RADIUS / r.h, 1, 1, 1, a);
  gfx_tex_aspect_current = 0.0f;
}

// Metadata line: year, duration and the rating in an outlined badge.
static void drawMeta(int i, float x, float y, float a) {
  char s[128];
  TxtLine l;
  if (a <= 0.004f || !ttl[i].year[0]) return;
  if (ttl[i].dur[0]) snprintf(s, sizeof s, "%s   ·   %s", ttl[i].year, ttl[i].dur);
  else snprintf(s, sizeof s, "%s", ttl[i].year);
  l = txt_line(TXT_DET_META2, s, 214, 218, 226, 255);
  txt_draw_alpha(l, x, y, a);
  if (ttl[i].age[0]) {
    TxtLine b = txt_line(TXT_CAPTION2, ttl[i].age, 230, 232, 238, 255);
    float bx = x + (float)l.w + 22.0f, bw = (float)b.w + 18.0f, bh = 30.0f;
    float by = y + ((float)l.h - bh) * 0.5f;
    gfx_rect((GfxRect){ bx, by, bw, bh }, 0, GFX_RING, 0, 1.5f / bh, 0, 6.0f / bh,
             1, 1, 1, 0.45f * a);
    txt_draw_alpha(b, bx + 9.0f, by + (bh - (float)b.h) * 0.5f, a);
  }
}

static void drawPreview(float x, float y, float a) {
  GfxRect pv = { x, y, N148_PV_W, N148_PV_H };
  GfxRect art_img = { x, y, N148_PV_W, N148_ART_H };
  float *base = palette[1], *middle = palette[3];
  float lx = x + 52.0f;
  int of, to;
  float e, aOf, aTo;
  cycleNow(&of, &to, &e);
  // The outgoing title fades out in the first half of the transition; the incoming one appears
  // from the start — so there is never a frame with no art at all.
  aTo = e;
  aOf = of == to ? 0.0f : 1.0f - anim_clamp(e * 1.4f, 0.0f, 1.0f);
  if (of == to) aTo = 1.0f;

  // The page's "floor": the art's tinted base, as the stylized theme paints it.
  gfx_color(pv, N148_PV_RADIUS / pv.h, base[0], base[1], base[2], a);
  drawArt(of, art_img, a * aOf);
  drawArt(to, art_img, a * aTo);
  // The art dissolves into the base, and darkens on the left for the logo.
  // Two veil passes: the second, only on the bottom half, takes the base to
  // ~100% at the edge — with only one the art ended in a visible line.
  gfx_rect(art_img, 0, GFX_VEIL_CARD, 0, 0, 0, N148_PV_RADIUS / art_img.h,
           base[0], base[1], base[2], a);
  { GfxRect low = { art_img.x, art_img.y + art_img.h * 0.55f, art_img.w, art_img.h * 0.45f };
    gfx_rect(low, 0, GFX_VEIL_CARD, 0, 0, 0, N148_PV_RADIUS / low.h,
             base[0], base[1], base[2], a); }
  gfx_light_corner(art_img, N148_PV_RADIUS / art_img.h, 0.0f, art_img.h * 0.78f, art_img.h * 0.95f,
                base[0], base[1], base[2], 0.70f * a);
  // The art's light rising from under the buttons: the gradient's middle stop.
  // AFTER the art and the veil, otherwise it stops at the art's edge and draws a
  // line there.
  gfx_light_corner(pv, N148_PV_RADIUS / pv.h, pv.w * 0.30f, pv.h * 1.05f, pv.h * 0.75f,
                middle[0], middle[1], middle[2], 0.30f * a);

  // "Previa" badge at the top and the three cycle dashes on the right.
  { TxtLine t = txt_line(TXT_CAPTION2, i18n("Preview"), 236, 238, 244, 255);
    GfxRect s = { x + 28.0f, y + 28.0f, (float)t.w + 32.0f, 38.0f };
    gfx_color(s, 0.5f, 0.02f, 0.02f, 0.03f, 0.52f * a);
    txt_draw_alpha(t, s.x + 16.0f, s.y + (s.h - (float)t.h) * 0.5f, a); }
  { int i;
    float inside = clock_ - floorf(clock_ / N148_CYCLE_S) * N148_CYCLE_S;
    for (i = 0; i < N148_NT; i++) {
      float tx = x + N148_PV_W - 28.0f - (float)(N148_NT - i) * 44.0f + 8.0f;
      GfxRect tr = { tx, y + 45.0f, 36.0f, 4.0f };
      gfx_color(tr, 0.5f, 1, 1, 1, 0.28f * a);
      if (i == to) {
        float p = settings_animations_reduced() ? 1.0f : inside / N148_CYCLE_S;
        tr.w *= anim_clamp(p, 0.0f, 1.0f);
        if (tr.w > 1.0f) gfx_color(tr, 0.5f, 1, 1, 1, 0.92f * a);
      }
    } }

  // Logo and metadata in SEQUENCE, and not crossed like the art: the outgoing one fades
  // out in the first 40% of the transition and only then does the other come in. Crossed, two
  // logos and two year lines in the same place became a legible blur.
  { float fOf = of == to ? 0.0f : 1.0f - anim_clamp(e / 0.4f, 0.0f, 1.0f);
    float fTo = of == to ? 1.0f : anim_clamp((e - 0.4f) / 0.6f, 0.0f, 1.0f);
    drawLogo(of, lx, y + 440.0f, a * fOf);
    drawLogo(to, lx, y + 440.0f, a * fTo);
    drawMeta(of, lx, y + 466.0f, a * fOf);
    drawMeta(to, lx, y + 466.0f, a * fTo); }

  // Reproduzir: the logo's gradient in the core, its light behind and the focus
  // ring with the rotating light — exactly what "Dinamica gradiente" draws.
  { const char *rot = i18n("Reproduzir");
    TxtLine l = txt_line(TXT_DET_BUTTON, rot, 255, 255, 255, 255);
    float ic = BUTTON_ICON;
    float bw = (float)l.w + ic + BUTTON_ICON_GAP + 2.0f * BUTTON_PAD_X;
    GfxRect b = { lx, y + 552.0f, bw, BUTTON_H_PRIMARY };
    GfxRect ring = { b.x - 7.0f, b.y - 7.0f, b.w + 14.0f, b.h + 14.0f };
    GfxRect d1 = { b.x + b.w + 22.0f, b.y, BUTTON_H_PRIMARY, BUTTON_H_PRIMARY };
    GfxRect d2 = { d1.x + BUTTON_H_PRIMARY + 16.0f, b.y, BUTTON_H_PRIMARY, BUTTON_H_PRIMARY };
    float gx = b.x + (b.w - ((float)l.w + ic + BUTTON_ICON_GAP)) * 0.5f;
    gfx_rect((GfxRect){ b.x - 26.0f, b.y - 20.0f, b.w + 52.0f, b.h + 40.0f }, 0,
             GFX_SHADOW, 0.9f, 0, 0, 0.5f, middle[0], middle[1], middle[2], 0.55f * a);
    gfx_rect(b, 0, GFX_COLOR_GRAD, 0, 0, 0, 0.5f, 1, 1, 1, a);
    gfx_rect(ring, 0, GFX_RING_GRAD, 0, 3.0f / ring.h, 0, 0.5f, 1, 1, 1, a);
    gfx_icon((GfxRect){ gx, b.y + (b.h - ic) * 0.5f, ic, ic }, "play", 1, 1, 1, a);
    txt_draw_alpha(l, gx + ic + BUTTON_ICON_GAP, b.y + (b.h - (float)l.h) * 0.5f, a);
    button_disk(d1, "mais", 0.0f, a);
    button_disk(d2, "trailer", 0.0f, a);

    // Continue where you left off: track, fill in the gradient and what remains.
    { float py = b.y + b.h + 56.0f, pw = 420.0f;
      TxtLine f = txt_line(TXT_CAPTION2, i18n("24 min left"), 196, 202, 214, 255);
      gfx_color((GfxRect){ lx, py, pw, 6.0f }, 0.5f, 1, 1, 1, 0.16f * a);
      gfx_rect((GfxRect){ lx, py, pw * 0.62f, 6.0f }, 0, GFX_COLOR_GRAD, 0, 0, 0, 0.5f, 1, 1, 1, a);
      txt_draw_alpha(f, lx + pw + 20.0f, py + 3.0f - (float)f.h * 0.5f, a * 0.95f); } }
}

// -------------------------------------------------------------- os grupos
typedef struct { const char *title_text, *l1, *l2; } N148Group;

static const N148Group GROUPS[] = {
  { "Matching color",
    "Styled Dynamic: the highlight and background follow the title artwork.",
    "In Settings › Accent color; the logo color is applied automatically." },
  { "TV Guide",
    "Big preview, full-width grid and real channel logos.",
    "Mini guide over the video and reminders for upcoming shows." },
  { "Speed test",
    "In Settings › Diagnostics, under Diagnostics and optimization.",
    "Measures your addons and servers and tells the largest file that plays without stopping, per 2 h movie and per episode." },
  { "Subtitles and channels",
    "Anime ASS subtitles load before the video and stay on.",
    "Slow channels, like 4K, are no longer skipped." },
  { "Saved",
    "Hold OK for More info, Remove or Mark as watched.",
    NULL }
};
#define N148_NG ((int)(sizeof GROUPS / sizeof GROUPS[0]))

// The small drawing for each group, on a discreet disc. The live color's is
// the preview's own gradient: the palette changes there too.
static void icon(int g, float x, float y, float a) {
  GfxRect d = { x, y, N148_ICON, N148_ICON };
  float s = 24.0f, o = (N148_ICON - s) * 0.5f;
  GfxRect ic = { x + o, y + o, s, s };
  if (g == 0) {
    if (hasPalette) {
      dress();
      gfx_rect(d, 0, GFX_COLOR_GRAD, 0, 0, 0, 0.5f, 1, 1, 1, a);
      undress();
    } else {
      gfx_color(d, 0.5f, 1, 1, 1, 0.08f * a);
    }
    return;
  }
  gfx_color(d, 0.5f, 1, 1, 1, 0.08f * a);
  switch (g) {
    case 1: gfx_icon(ic, "menu_guide", 0.92f, 0.93f, 0.96f, a); break;
    case 2:  // tres barras de medida subindo
      gfx_color((GfxRect){ x + 13, y + 24, 5, 9 }, 0.3f, 0.92f, 0.93f, 0.96f, 0.55f * a);
      gfx_color((GfxRect){ x + 20, y + 18, 5, 15 }, 0.3f, 0.92f, 0.93f, 0.96f, 0.75f * a);
      gfx_color((GfxRect){ x + 27, y + 11, 5, 22 }, 0.3f, 0.92f, 0.93f, 0.96f, a);
      break;
    case 3: gfx_icon(ic, "legenda", 0.92f, 0.93f, 0.96f, a); break;
    default: gfx_icon(ic, "menu_library", 0.92f, 0.93f, 0.96f, a); break;
  }
}

// The test result in miniature, on the group's title line: a real
// calculation from throughput.c (median of 40 Mbps -> maximum of 36 Mbps -> 32 GB in a
// 2 h movie), so the person knows what kind of answer the test gives.
static void sampleSpeed(float xDir, float y, float a) {
  char mbps[16];
  TxtLine n;
  snprintf(mbps, sizeof mbps, "%d Mbps", 40);
  n = txt_line(TXT_CAPTION2, mbps, 244, 246, 250, 255);
  TxtLine t = txt_line(TXT_CAPTION2, i18n("up to 32 GB per movie"), 190, 197, 210, 255);
  float h = 38.0f, w = 20.0f + (float)n.w + 14.0f + (float)t.w + 20.0f;
  GfxRect r = { xDir - w, y, w, h };
  gfx_color(r, 0.5f, 1, 1, 1, 0.07f * a);
  txt_draw_alpha(n, r.x + 20.0f, y + (h - (float)n.h) * 0.5f, a);
  txt_draw_alpha(t, r.x + 20.0f + (float)n.w + 14.0f, y + (h - (float)t.h) * 0.5f, a * 0.95f);
}

static float group2(int g, float y, float a) {
  float tx = N148_TXT_X + N148_ICON + 22.0f;
  float tw = N148_TXT_X + N148_TXT_W - tx;
  float local = settings_animations_reduced()
      ? 1.0f : anim_clamp((a - 0.05f * (float)g) * 3.0f, 0.0f, 1.0f);
  float yy = y + (1.0f - local) * 14.0f, al = a * local, h;
  icon(g, N148_TXT_X, yy - 4.0f, al);
  { TxtLine t = txt_line_cut(TXT_CALLOUT, i18n(GROUPS[g].title_text), 246, 247, 252, 255, tw);
    txt_draw_alpha(t, tx, yy, al); }
  if (g == 2) sampleSpeed(N148_TXT_X + N148_TXT_W, yy - 3.0f, al);
  h = 42.0f;
  h += txt_block(TXT_CAPTION, i18n(GROUPS[g].l1), 188, 195, 209,
                 tx, yy + h, tw, 29.0f, al * 0.96f, 2);
  if (GROUPS[g].l2)
    h += txt_block(TXT_CAPTION, i18n(GROUPS[g].l2), 188, 195, 209,
                   tx, yy + h, tw, 29.0f, al * 0.96f, 2);
  return h;
}

static void pointerFocus(int b, int nothing) { (void)nothing; focus = b; }

void whatsnew148_draw(Uint32 now) {
  float a = anim_smooth(entry), dy, y0;
  float ar, ag, ab;
  (void)now;
  if (entry < 0.002f) return;
  settings_accent(&ar, &ag, &ab);
  mix();

  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0.0f, 0, 0, 0, 0.76f * entry);
  // THE ART'S LIGHT LEAKING across the screen around the card — the immersive theme, with
  // the preview's palette.
  if (hasPalette) { dress(); gfx_ambient(0.95f * a); undress(); }

  dy = (1.0f - a) * 34.0f;
  y0 = N148_Y + dy;
  gfx_color((GfxRect){ N148_X, y0, N148_W, N148_H }, N148_RADIUS / N148_H,
          0.050f, 0.053f, 0.062f, 0.92f * a);
  gfx_rect((GfxRect){ N148_X, y0, N148_W, N148_H }, 0, GFX_RING, 0, 1.2f / N148_H, 0,
           N148_RADIUS / N148_H, 1, 1, 1, 0.06f * a);

  if (hasPalette) {
    // The preview's light spilling onto the card around it.
    { float *c = palette[3], m = 110.0f;
      gfx_rect((GfxRect){ N148_X + N148_PAD - m, y0 + N148_PAD - m * 0.6f,
                          N148_PV_W + 2.0f * m, N148_PV_H + 1.6f * m },
               0, GFX_SHADOW, 1.0f, 0, 0, 0.35f, c[0], c[1], c[2], 0.42f * a); }
    dress();
    drawPreview(N148_X + N148_PAD, y0 + N148_PAD, a);
    undress();
  } else {
    gfx_color((GfxRect){ N148_X + N148_PAD, y0 + N148_PAD, N148_PV_W, N148_PV_H },
            N148_PV_RADIUS / N148_PV_H, 0.075f, 0.078f, 0.090f, a);
  }

  txt_block(TXT_TITLE2, i18n("What's new in 1.5"), 248, 249, 252,
            N148_TXT_X, y0 + N148_PAD - 6.0f, N148_TXT_W, 62.0f, a, 1);
  { int g;
    float y = y0 + N148_PAD + 104.0f;
    for (g = 0; g < N148_NG; g++) y += group2(g, y, a) + 24.0f; }

  // FOOTER: the three buttons from the table (buttons.h) flush right, the
  // primary last and with focus on open — OK alone opens the color.
  { float yBase = y0 + N148_H - N148_PAD;
    const char *rotC = i18n("Try matching color");
    const char *rotV = i18n("Run speed test");
    const char *rotD = i18n("Not now");
    float wC = button_width(rotC, NULL, 1), wV = button_width(rotV, NULL, 0);
    float wD = button_width(rotD, NULL, 0);
    GfxRect bC = { N148_X + N148_W - N148_PAD - wC, yBase - BUTTON_H_PRIMARY,
                   wC, BUTTON_H_PRIMARY };
    GfxRect bV = { bC.x - BUTTON_GAP - wV, yBase - BUTTON_H_PRIMARY * 0.5f - BUTTON_H_SECONDARY * 0.5f,
                   wV, BUTTON_H_SECONDARY };
    GfxRect bD = { bV.x - BUTTON_GAP - wD, bV.y, wD, BUTTON_H_SECONDARY };
    button_pill(bD, rotD, NULL, focus == B_AFTER ? 1.0f : 0.0f, 0, 0, a);
    button_pill(bV, rotV, NULL, focus == B_SPEED ? 1.0f : 0.0f, 0, 0, a);
    button_pill(bC, rotC, NULL, focus == B_COLOR ? 1.0f : 0.0f, 1, 0, a);
    if (is_open) {
      pointer_target(bD.x, bD.y, bD.w, bD.h, pointerFocus, NULL, B_AFTER, 0);
      pointer_target(bV.x, bV.y, bV.w, bV.h, pointerFocus, NULL, B_SPEED, 0);
      pointer_target(bC.x, bC.y, bC.w, bC.h, pointerFocus, NULL, B_COLOR, 0);
    } }
}
