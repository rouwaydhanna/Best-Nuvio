#include "film_light.h"
#include "anim.h"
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

static void tone(int which, float light, float most, float part) {
  float c = hypotf(hue[0], hue[1]), k = part * (c > most ? most / c : 1.0f);
  float lab[3] = { light, hue[0] * k, hue[1] * k }, *rgb = gfx_light_current[which];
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
  tone(FILM_LIT, .88f, .11f, 1.0f);
  tone(FILM_ACC, .62f, .16f, 1.0f);
  tone(FILM_DEEP, .13f, .16f, .28f);
}
const float *film_light(int which) { return gfx_light_current[which]; }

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

TxtLine film_line(TxtStyle style, const char *s, float maxW) {
  return maxW > 0 ? txt_line_cut(style, s, 255, 255, 255, 255, maxW) : txt_line(style, s, 255, 255, 255, 255);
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
