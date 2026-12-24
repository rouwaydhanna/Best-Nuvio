#include "film_light.h"
#include "anim.h"
#include "layout.h"
#include "live_color.h"
#include "seekr.h"
#include "settings.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define MOMENTS SEEKR_MOMENTS
#define SMALL   4                       // lines in one of the small bar's (an episode's card)
#define AROUND  12                      // lines to each side that color the light
const float FILM_WHITE[3] = { 1, 1, 1 }, FILM_SOFT[3] = { .81f, .81f, .83f }, FILM_INK[3] = { .04f, .04f, .047f };

static float shown[MOMENTS][9], target[MOMENTS][9];   // sRGB 0..1
static int   moving, first, last, born;               // the lines still on their way: first to last
static unsigned version;
static double durSeen;
static int   colorSeen, artSeen;
static char  artUrl[512];
static GLuint tex[2];                   // the bar, a line a pixel, and its small copy
static float hue[2];                     // the light, as OKLab a and b
static int   hueBorn;

void film_light_reset(void) {
  born = moving = hueBorn = artSeen = 0;
  version = 0; durSeen = 0; artUrl[0] = 0;
}

// The three colors a bar has when the film's own are not known.
static void plain(int color, const char *art, float out[3][3]) {
  static const float WHITE[3][3] = { { .957f, .957f, .965f }, { .886f, .886f, .902f }, { .784f, .784f, .808f } };
  LiveColorPalette p;
  if (color != PLAYER_COLOR_WHITE && art && *art && live_color_palette(art, &p) && p.ok) memcpy(out, p.grad, sizeof p.grad);
  else memcpy(out, WHITE, sizeof WHITE);
}

static void aim(double dur, int color, const char *art) {
  static unsigned char rgb[MOMENTS][9], known[MOMENTS];
  float base[3][3];
  int got = color == PLAYER_COLOR_FILM && dur > 60 ? seekr_colors(dur, MOMENTS, rgb, known) : 0;
  plain(color, art, base);
  for (int i = 0; i < MOMENTS; i++)
    for (int k = 0; k < 9; k++) {
      // A bar of one picture darkens toward its end, so that it still reads as time.
      float v = base[k / 3][k % 3] * (color == PLAYER_COLOR_WHITE ? 1.0f : 1.0f - .45f * i / MOMENTS);
      target[i][k] = got && known[i] ? rgb[i][k] / 255.0f : v;
    }
  first = 0; last = MOMENTS - 1; moving = 1;
  if (!born) { memcpy(shown, target, sizeof shown); born = 1; return; }
  // Only these move: the thumbnails come down a stretch of the film at a time.
  while (first < last && !memcmp(shown[first], target[first], sizeof shown[0])) first++;
  while (last > first && !memcmp(shown[last], target[last], sizeof shown[0])) last--;
}

static void upload(void) {
  static unsigned char px[3][MOMENTS][4], few[3][MOMENTS / SMALL][4];
  if (!tex[0]) { first = 0; last = MOMENTS - 1; }
  for (int y = 0; y < 3; y++) {
    for (int x = first; x <= last; x++) {
      const float *c = shown[x] + y * 3;
      for (int k = 0; k < 3; k++) px[y][x][k] = (unsigned char)(anim_clamp(c[k], 0, 1) * 255.0f + .5f);
      px[y][x][3] = 255;
    }
    for (int x = 0; x < MOMENTS / SMALL; x++) for (int k = 0; k < 4; k++) {
      int sum = SMALL / 2;
      for (int j = 0; j < SMALL; j++) sum += px[y][x * SMALL + j][k];
      few[y][x][k] = (unsigned char)(sum / SMALL);
    }
  }
  for (int i = 0; i < 2; i++) {
    if (!tex[i]) {
      glGenTextures(1, &tex[i]);
      glBindTexture(GL_TEXTURE_2D, tex[i]);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    } else glBindTexture(GL_TEXTURE_2D, tex[i]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, i ? MOMENTS / SMALL : MOMENTS, 3, 0, GL_RGBA, GL_UNSIGNED_BYTE, i ? few[0][0] : px[0][0]);
  }
  gfx_tex_forget(0);
}

// The strongest hue of the moments around this one: a single odd thumbnail must not
// turn the light over. Returns OKLab a, b.
static void hueAt(double sec, double dur, float out[2]) {
  float w[12] = { 0 }, a[12] = { 0 }, b[12] = { 0 }, top[12] = { 0 };
  int at = dur > 1 ? (int)(sec / dur * MOMENTS) : 0, best = 0;
  for (int i = at - AROUND; i <= at + AROUND; i += 3) {
    const float *m = target[i < 0 ? 0 : i >= MOMENTS ? MOMENTS - 1 : i];
    for (int band = 0; band < 3; band++) {
      float lab[3], c; int h;
      live_color_srgb_to_oklab(m + band * 3, lab);
      c = hypotf(lab[1], lab[2]);
      h = ((int)floorf(atan2f(lab[2], lab[1]) / 6.2831853f * 12.0f + .5f) + 12) % 12;
      w[h] += c; a[h] += lab[1]; b[h] += lab[2];
      if (c > top[h]) top[h] = c;
    }
  }
  for (int h = 1; h < 12; h++) if (w[h] > w[best]) best = h;
  { float n = hypotf(a[best], b[best]), k = top[best] < .025f || n < 1e-5f ? 0 : anim_clamp(top[best] * 1.5f, 0, .16f);
    out[0] = n < 1e-5f ? 0 : a[best] / n * k;
    out[1] = n < 1e-5f ? 0 : b[best] / n * k; }
}

static void tone(const float of[2], int which, float light, float most, float part) {
  float c = hypotf(of[0], of[1]), k = part * (c > most ? most / c : 1.0f);
  float lab[3] = { light, of[0] * k, of[1] * k }, *rgb = gfx_light_current[which];
  live_color_oklab_to_srgb(lab, rgb);
  for (int i = 0; i < 3; i++) rgb[i] = anim_clamp(rgb[i], 0, 1);
}

void film_light_step(float dt, const char *art, double sec, double dur) {
  int color = settings_player_color(), hasArt;
  unsigned v = seekr_colors_version();
  LiveColorPalette p;
  float to[2];
  if (!art) art = "";
  if (strcmp(art, artUrl)) { snprintf(artUrl, sizeof artUrl, "%s", art); artSeen = 0; }
  hasArt = artSeen || (art[0] && live_color_palette(art, &p));
  if (!born || v != version || color != colorSeen || fabs(dur - durSeen) > 1.0 || hasArt != artSeen) {
    version = v; colorSeen = color; durSeen = dur; artSeen = hasArt;
    aim(dur, color, art);
  }
  if (moving) {
    float far = 0, step = anim_spring(0, 1, dt, 6.0f);
    for (int i = first; i <= last; i++) for (int k = 0; k < 9; k++) {
      shown[i][k] += (target[i][k] - shown[i][k]) * step;
      far = fmaxf(far, fabsf(target[i][k] - shown[i][k]));
    }
    if (far < .004f) { memcpy(shown, target, sizeof shown); moving = 0; }
    upload();
  }
  hueAt(sec, dur, to);
  for (int k = 0; k < 2; k++) hue[k] = !hueBorn || anim_policy_reduced ? to[k] : anim_spring(hue[k], to[k], dt, 4.0f);
  hueBorn = 1;
  tone(hue, FILM_LIT, .88f, .11f, 1.0f);
  tone(hue, FILM_ACC, .62f, .16f, 1.0f);
  tone(hue, FILM_DEEP, .13f, .16f, .28f);
}
const float *film_light(int which) { return gfx_light_current[which]; }

static float kept[3][3];
void film_light_lend(const float rgb[3]) {
  float lab[3], of[2], c;
  memcpy(kept, gfx_light_current, sizeof kept);
  live_color_srgb_to_oklab(rgb, lab);
  c = hypotf(lab[1], lab[2]);
  for (int i = 0; i < 2; i++) of[i] = c < .02f ? 0 : lab[1 + i] / c * anim_clamp(c * 1.5f, 0, .16f);
  tone(of, FILM_LIT, c < .02f ? .96f : .88f, .11f, 1.0f);      // a white highlight stays white
  tone(of, FILM_ACC, .62f, .16f, 1.0f);
  tone(of, FILM_DEEP, .13f, .16f, .28f);
}
void film_light_back(void) { memcpy(gfx_light_current, kept, sizeof kept); }

void film_bar(GfxRect r, float played, float round_, float a) {
  if (tex[0] && a > .003f) gfx_rect(r, tex[r.w < MOMENTS * .5f], GFX_FILM_BAR, played, 0, 0, fminf(round_ / r.h, .5f), 1, 1, 1, a);
}
void film_glow(GfxRect r, float round_, float reach, float strength) {
  GfxRect o = { r.x - reach, r.y - reach, r.w + 2 * reach, r.h + 2 * reach };
  float edge = fminf(1.0f, 2.0f * reach / o.h), *c = gfx_light_current[FILM_ACC];
  if (strength <= .004f) return;
  // GFX_SHADOW is at its full only in the middle, which the piece covers.
  gfx_rect(o, 0, GFX_SHADOW, 1, 0, 0, fminf((round_ + reach) / o.h, .5f), c[0], c[1], c[2], .5f * strength / (edge * edge));
}

void film_between(float out[3], const float from[3], const float to[3], float t) {
  for (int i = 0; i < 3; i++) out[i] = anim_mix(from[i], to[i], t);
}
void film_card(GfxRect r, float round_, float dim, float a) {
  const float *acc = film_light(FILM_ACC);
  gfx_color(r, round_ / r.h, (.094f * .8f + acc[0] * .2f) * dim, (.094f * .8f + acc[1] * .2f) * dim, (.11f * .8f + acc[2] * .2f) * dim, .95f * a);
}
void film_frame(GfxRect r, float round_, float f, float a) {
  const float *lit = film_light(FILM_LIT);
  gfx_ring(r, round_ / r.h, 2, 1, 1, 1, .10f * (1 - f) * a);
  if (f > .01f) gfx_ring(r, round_ / r.h, 7 * f, lit[0], lit[1], lit[2], f * a);
}
void film_fill(GfxRect r, float round_, float f, float a) {
  const float *lit = film_light(FILM_LIT);
  if (f <= .01f) return;
  film_glow(r, round_, 60, .7f * f * a);
  gfx_color(r, round_ / r.h, lit[0], lit[1], lit[2], f * a);
  gfx_rect(r, 0, GFX_GLOW_TOP, 0, .85f, 0, round_ / r.h, 1, 1, 1, .7f * f * a);
}
void film_shade(float a) {
  const float *deep = film_light(FILM_DEEP);
  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0, deep[0] * .5f, deep[1] * .5f, deep[2] * .5f, .62f * a);
  gfx_rect((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0, GFX_FILM_VEIL, .90f, 1, 0, 0, 0, 0, 0, a);
}
#define PILL_SIDE 28.0f
#define PILL_ICON 30.0f
float film_pill_w(const char *icon, const char *label) {
  return film_line(TXT_DK_LABEL, label, 0).w + 2 * PILL_SIDE + (icon ? PILL_ICON + 12 : 0);
}
void film_pill(float x, float y, const char *icon, const char *label, float f, float on, float a) {
  TxtLine l = film_line(TXT_DK_LABEL, label, 0);
  GfxRect r = { x, y, film_pill_w(icon, label), 64 };
  float ink[3], at = x + PILL_SIDE;
  gfx_color(r, .5f, 1, 1, 1, (.10f + .10f * on) * (1 - f) * a);
  film_fill(r, 32, f, a);
  film_between(ink, FILM_WHITE, film_light(FILM_LIT), on);
  film_between(ink, ink, FILM_INK, f);
  if (icon) { gfx_icon((GfxRect){ at, y + 17, PILL_ICON, PILL_ICON }, icon, ink[0], ink[1], ink[2], a); at += PILL_ICON + 12; }
  film_ink(l, at, y + (64 - l.h) * .5f, ink, a);
}

TxtLine film_line(TxtStyle style, const char *s, float maxW) {
  return maxW > 0 ? txt_line_cut(style, s, 255, 255, 255, 255, maxW) : txt_line(style, s, 255, 255, 255, 255);
}
// A name too long for its line gets smaller letters before it gets cut.
TxtLine film_name(const char *s, float maxW) {
  static const TxtStyle size[] = { TXT_DK_NAME, TXT_DK_TITLE, TXT_DK_TEXT };
  for (int i = 0; i < 3; i++) {
    TxtLine l = film_line(size[i], s, 0);
    if ((float)l.w <= maxW) return l;
  }
  return film_line(TXT_DK_TEXT, s, maxW);
}
void film_ink(TxtLine l, float x, float y, const float rgb[3], float a) {
  if (!l.tex || a <= .003f) return;
  gfx_tex_aspect_current = 0;
  gfx_rect((GfxRect){ roundf(x), roundf(y), (float)l.w, (float)l.h }, l.tex, GFX_BRAND, 0, 0, 0, 0, rgb[0], rgb[1], rgb[2], a);
}
void film_ink_on(TxtLine l, float x, float bottom, float box, const float rgb[3], float a) {
  film_ink(l, x, bottom - (box + l.h) * .5f, rgb, a);
}

float film_figures(const char *s, float x, float y, float scale, int steady, const float rgb[3], float a) {
  float x0 = x, wide = steady ? (float)txt_line(TXT_DK_HUGE, "0", 255, 255, 255, 255).w : 0;
  for (; *s; s++) {
    char one[2] = { *s, 0 };
    TxtLine l = txt_line(TXT_DK_HUGE, one, 255, 255, 255, 255);
    int digit = *s >= '0' && *s <= '9';
    float w = steady && digit ? wide : (float)l.w;
    if (a > .003f && l.tex)
      gfx_rect((GfxRect){ x + (w - l.w) * .5f * scale, y, l.w * scale, l.h * scale }, l.tex, GFX_BRAND, 0, 0, 0, 0,
               rgb[0], rgb[1], rgb[2], a);
    x += (w - 7.0f) * scale;
  }
  return x - x0 + 7.0f * scale;
}
float film_figures_h(float scale) { return txt_line(TXT_DK_HUGE, "0", 255, 255, 255, 255).h * scale; }

// A person without a photo: the first letters of the name, as in the cast row.
void film_initials(const char *name, float cx, float cy, float scale, float a) {
  char d[4];
  int n = 0, start = 1;
  float w;
  for (const char *p = name; *p && n < 2; p++) {
    if (start && (unsigned char)*p < 128 && *p != ' ') d[n++] = *p;
    start = *p == ' ';
  }
  d[n] = 0;
  w = film_figures(d, 0, 0, scale, 0, FILM_WHITE, 0);
  film_figures(d, cx - w * .5f, cy - film_figures_h(scale) * .5f, scale, 0, film_light(FILM_LIT), a);
}
