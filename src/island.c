#include "island.h"
#include "anim.h"
#include "film_light.h"
#include "layout.h"
#include "live_color.h"
#include "menu.h"
#include "saved_intro.h"
#include "settings.h"
#include "tex_cache.h"
#include "text.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define NOTE_H     100.0f
#define PANEL_W    840.0f
#define PANEL_TOP   16.0f
#define TEXT_X     112.0f
#define TEXT_MAX   620.0f
#define CLUSTER_W  292.0f    // the clock, the bell and Settings, inside the note
#define ALONE_W     34.0f
#define KEY_W       30.0f

typedef struct { float at, v; } Bounce;
static IslandNote want, offered, cur;
static int   panel, standing;
static float panelH = ISLAND_TALL;
static Bounce w, h, mid;            // width, height and the middle's height on the screen
static float noteA, panelA, clusterK, shadeK;
static float light[3] = { 1.0f, .79f, .56f };

int  island_on(void) { return settings_three_places(); }
static int notReady;                // its words are not made yet: it waits for them, a moment
void island_rest(void) { standing = panel = 0; noteA = panelA = shadeK = 0; w.v = h.v = mid.v = 0; memset(&cur, 0, sizeof cur); }
void island_want(const IslandNote *n) { if (n->kind > offered.kind) offered = *n; }
int  island_wanted(void) { return want.kind; }
void island_open(float height) { panel = height > 0; if (panel) panelH = height; }
GfxRect island_rect(void) {
  GfxRect c;
  menu_capsule(&c);
  return (GfxRect){ c.x + c.w - w.at, mid.at - h.at * .5f, w.at, h.at };
}
float island_open_k(void) { return anim_smooth(panelA); }

// A spring that passes its mark a little, as something with weight does.
static void bounce(Bounce *b, float to, float dt) {
  if (settings_animations_reduced()) { b->at = to; b->v = 0; return; }
  for (; dt > 0; dt -= 1.0f / 240.0f) {
    float s = dt < 1.0f / 240.0f ? dt : 1.0f / 240.0f;
    b->v += ((to - b->at) * 118.0f - b->v * 16.6f) * s;
    b->at += b->v * s;
  }
}

static float actW(const char *s) { return s[0] ? (float)film_line(TXT_DET_SIN, s, 0).w + KEY_W + 12.0f + 44.0f : 0.0f; }
static float noteW(const IslandNote *n) {
  float a = (float)film_line(TXT_TW_WORD, n->title, TEXT_MAX).w, b = (float)film_line(TXT_DET_SIN, n->line, TEXT_MAX).w;
  float k = actW(n->act);
  return TEXT_X + (a > b ? a : b) + (k > 0 ? k + 30.0f : 24.0f * clusterK) + ALONE_W + (CLUSTER_W - ALONE_W) * clusterK;
}

void island_update(float dt, Uint32 now) {
  GfxRect c;
  int menu = menu_capsule(&c), same;
  float step = dt > .05f ? .05f : dt;
  (void)now;
  want = offered;
  memset(&offered, 0, sizeof offered);
  if (!standing) { w.at = c.w; h.at = c.h; mid.at = c.y + c.h * .5f; clusterK = (float)menu; standing = 1; }
  if (panel) want.kind = ISLAND_NOTHING;
  same = want.kind && cur.kind && !strcmp(want.key, cur.key);
  if (same) cur = want;             // the same note may say how it goes on
  if (!cur.kind && want.kind) { cur = want; same = 1; if (h.at < c.h + 2.0f) clusterK = (float)menu; }
  // The words come once there is room for them, and leave before it closes.
  { float room = anim_clamp((w.at - c.w) / fmaxf(1.0f, noteW(&cur) - c.w), 0, 1);
    if (same && notReady && noteA > .05f && noteA < .3f) noteA = .05f;
    else noteA = anim_ramp(noteA, same && (room > .55f || noteA > 0) ? 1.0f : 0.0f, step, same ? 280.0f : 150.0f);
    if (!same && noteA <= 0) { memset(&cur, 0, sizeof cur); if (want.kind) { cur = want; same = 1; } } }
  panelA = anim_ramp(panelA, panel && h.at > panelH * .55f ? 1.0f : 0.0f, step, panel ? 260.0f : 130.0f);
  // With the list open the bar under it may not be drawn at all: it stays as it was.
  if (!panel && panelA <= 0) clusterK = anim_spring(clusterK, (float)menu, step, NV_SPRING_SCREEN);
  { int out = panel || cur.kind;
    bounce(&w, panel ? PANEL_W : cur.kind && (same || want.kind) ? noteW(&cur) : c.w, step);
    bounce(&h, panel ? panelH : cur.kind && (same || want.kind) ? NOTE_H : c.h, step);
    bounce(&mid, panel ? PANEL_TOP + panelH * .5f : c.y + c.h * .5f, step);
    // At rest it is the bar's own capsule, and nothing is drawn here.
    if (!out && fabsf(w.at - c.w) < .5f && fabsf(h.at - c.h) < .5f && fabsf(w.v) < 4 && fabsf(h.v) < 4) {
      w = (Bounce){ c.w, 0 }; h = (Bounce){ c.h, 0 }; mid = (Bounce){ c.y + c.h * .5f, 0 };
    } }
  shadeK = anim_clamp((h.at - c.h) / 16.0f, 0, 1);
  // The color of the title it is about.
  { float to[3] = { 1.0f, .79f, .56f };
    LiveColorPalette p;
    if (cur.art[0] && live_color_palette(cur.art, &p) && p.ok) memcpy(to, p.accent, sizeof to);
    for (int i = 0; i < 3; i++) light[i] = anim_spring(light[i], to[i], step, 8.0f); }
}

static void drawNote(GfxRect r, float a) {
  unsigned long before = txt_refused;
  float left = r.x + TEXT_X, end = r.x + r.w - ALONE_W - (CLUSTER_W - ALONE_W) * clusterK, k = actW(cur.act);
  float room = end - left - (k > 0 ? k + 30.0f : 0.0f);
  GLuint t = cur.poster[0] ? tex_get_larg_any(cur.poster, 100.0f) : 0;
  GfxRect face = { r.x + 10, r.y + (r.h - 80) * .5f, 80, 80 };
  const float *lit;
  film_light_lend(light);
  lit = film_light(FILM_LIT);
  gfx_crop(r.x, r.y, r.w, r.h);
  gfx_color(face, .5f, .13f, .13f, .15f, a);
  if (t) {
    gfx_tex_aspect_current = tex_aspect(cur.poster);
    gfx_rect(face, t, GFX_PICTURE, 0, 0, 0, .5f, 0, 0, 0, a);
    gfx_tex_aspect_current = 0;
  } else gfx_icon((GfxRect){ face.x + 21, face.y + 21, 38, 38 }, cur.icon ? cur.icon : "sino", lit[0], lit[1], lit[2], a);
  gfx_ring_outside(face, .5f, 0, 3, lit[0], lit[1], lit[2], a);
  room = room > TEXT_MAX ? TEXT_MAX : room;
  if (room > 80) {
    float mid1 = cur.line[0] ? -18.0f : 0.0f;
    TxtLine one = film_line(TXT_TW_WORD, cur.title, TEXT_MAX), two = film_line(TXT_DET_SIN, cur.line, TEXT_MAX);
    film_ink(one, left, r.y + r.h * .5f + mid1 - one.h * .5f, FILM_WHITE, a);
    if (cur.line[0]) film_ink(two, left, r.y + r.h * .5f + 19.0f - two.h * .5f, FILM_SOFT, a);
  }
  if (k > 0) {
    GfxRect p = { end - k, r.y + (r.h - 54) * .5f, k, 54 };
    TxtLine l = film_line(TXT_DET_SIN, cur.act, 0);
    gfx_color(p, .5f, .17f, .17f, .19f, a);
    sintro_key_shortcut(p.x + 20, p.y + 12, KEY_W, a);
    film_ink(l, p.x + 20 + KEY_W + 12, p.y + (54 - l.h) * .5f, FILM_WHITE, a);
  }
  gfx_no_crop();
  film_light_back();
  notReady = txt_refused != before;
}

void island_draw(Uint32 now) {
  GfxRect r = island_rect();
  float a = shadeK, round_ = fminf(r.h * .5f, 50.0f - 6.0f * panelA) / fminf(r.w, r.h), big;
  float hr, hg, hb;
  (void)now;
  if (a <= .003f) return;
  big = anim_clamp((r.h - NOTE_H) / 200.0f, 0, 1);
  { GfxRect s = { r.x - 60, r.y - 40, r.w + 120, r.h + 110 };
    gfx_rect(s, 0, GFX_SHADOW, 1, 0, 0, .3f, 0, 0, 0, .55f * a); }
  // The ground takes a little of the page's color, more so when it is the whole list.
  hr = .072f + NV_COLOR_BG_R * .55f * big; hg = .072f + NV_COLOR_BG_G * .55f * big; hb = .084f + NV_COLOR_BG_B * .55f * big;
  gfx_color(r, round_, hr, hg, hb, a);
  if (noteA > 0 && cur.art[0]) {
    GLuint t = tex_get_larg_any(cur.art, 640.0f);
    if (t) {
      gfx_tex_aspect_current = tex_aspect(cur.art);
      gfx_rect(r, t, GFX_PICTURE, 0, .80f, 0, round_, 0, 0, 0, .42f * a * anim_smooth(noteA));
      gfx_tex_aspect_current = 0;
    }
  }
  gfx_ring(r, round_, 2, 1, 1, 1, .13f * a);
  if (noteA > 0 && noteA < .3f) txt_boost(4);
  if (noteA > 0) drawNote(r, a * anim_smooth(noteA));
  menu_capsule_draw(a * clusterK);
}
