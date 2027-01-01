// THE BIG PICTURE BEHIND A PAGE, BY WHAT IT SHOWS (2.0) and not by which title is
// current. The lists are rebuilt under it (a finished film leaves Continue
// watching, a catalog arrives), and a picture tied to the index was replaced by the
// empty glow, or by another title's picture, in one frame. Whatever has to be shown
// next waits here until it is decoded and then comes in over what is there. Up to
// three are on at once, so that quick steps never cut a change short.
//
// HOW IT COMES IN (2.26). A page that says where the focus is (art_stack_place, every
// frame, with the page's own dt) gets a picture that arrives from the side that was
// pressed, over the one before, which gives way under it: Right brings it from the right,
// Down from below. Everything else (another picture of the same title, a list that changed
// under the focus, a title that has no picture) fades in place, and so does everything with
// the setting off.
//
// IT MOVES WITH THE CARDS (2.26.2, Roro: "they need to start and stop simultaneously"). No
// picture has a movement of its own. The page has one place, which follows the focus with the
// spring and the dt of the row's scroll, so it is that scroll, measured in cards; where
// each picture is comes out of it. Held down, they pass like the cards; turned around
// halfway, the one that was coming goes back out. A picture that is late joins where the
// cards are by then, or fades in if they have all but stopped: nothing moves after them.
// To have it at the press, a page asks for its neighbours with art_ahead(), half the size:
// the full one is only asked for once all is still, because it takes a frame to upload.
#ifndef NV_ART_STACK_H
#define NV_ART_STACK_H
#include <SDL2/SDL.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "anim.h"
#include "app.h"
#include "gfx.h"
#include "layout.h"
#include "settings.h"
#include "tex_cache.h"

#define ART_SLIDE_FROM  1.00f   // of the screen: outside it, or its edge pops in when presses are quick
#define ART_SLIDE_EDGE  0.25f   // and how soft its edge is there
#define ART_SLIDE_GIVE  0.40f   // how far the one before gives way
#define ART_SLIDE_IN_MS 110.0f  // one that joins late does not pop in
#define ART_SLIDE_JOIN  0.30f   // with less than this to go, a late one fades
// The picture has eight times the way of a card, so the same share of it at the very end, which
// on the card is less than a pixel, was seen on the picture for 200 ms more. Its end is drawn
// in by this much; before that the two are the same within some hundredths.
#define ART_SLIDE_END   0.08f
#define ART_SLIDE_STILL 0.003f  // less than a pixel for both: over
#define ART_LAYERS 4

typedef struct {
  char path[512];
  int poster, glow;             // glow: no picture (yet), the title's own hue
  int moving;                   // set while the page moves: see art_layer_tex
  float a, r, g, b;
  int dx, dy;                   // from which side; 0, 0 = it fades
  float at, from;               // its place on that axis, and how far it was when it joined
  float away;                   // 1 = just starting to come in, 0 = in its place
} ArtLayer;
typedef struct {
  ArtLayer l[ART_LAYERS];       // 0 = the newest
  int n;
  char wanted[512];
  Uint32 wantedEm, last;
  // The focus, in steps from where it began: where it is going and where the page is.
  int placed, row, col, dx, dy, step;
  float toX, toY, x, y, velX, velY;
} ArtStack;
typedef void (*ArtLayerDraw)(const ArtLayer *l, float alpha, void *ctx);

static inline float art_ease_out(float k) { return 1.0f - (1.0f - k) * (1.0f - k); }
// The a whose anim_smooth(a) is v.
static inline float art_unsmooth(float v) {
  float lo = 0.0f, hi = 1.0f;
  int i;
  for (i = 0; i < 12; i++) { float m = (lo + hi) * 0.5f; if (anim_smooth(m) < v) lo = m; else hi = m; }
  return v <= 0.0f ? 0.0f : lo;
}
// The words of a page that stepped aside (`aside`, 1 = they did not) while the focus went on
// to another title: when the next ones come, the old ones go from the strength they had
// left, and do not light up once more.
static inline float art_words_left(float a, float aside) { return art_unsmooth(anim_smooth(a) * anim_smooth(aside)); }

static inline int art_stack_moving(const ArtStack *s) {
  return fabsf(s->toX - s->x) > ART_SLIDE_STILL || fabsf(s->toY - s->y) > ART_SLIDE_STILL;
}

// What a page that places its focus draws a layer with. Sharpening it waits for the end of
// the movement, and the smaller one stays until then.
static inline GLuint art_layer_tex(const ArtLayer *l) {
  GLuint t = l->moving ? 0u : tex_get_hero(l->path);
  return t ? t : tex_get_hero_half(l->path, 1);
}

// Where the focus is now. Called from the page's update, next to the scroll of its rows.
// With placed = 0 it goes there without a movement.
static inline void art_stack_place(ArtStack *s, int placed, int row, int col, float dt) {
  if (placed && s->placed && (row != s->row || col != s->col)) {
    s->dx = s->dy = 0;
    if (row != s->row) { s->dy = row > s->row ? 1 : -1; s->toY += (float)s->dy; }
    else               { s->dx = col > s->col ? 1 : -1; s->toX += (float)s->dx; }
    s->step = 1;
  }
  s->placed = 1; s->row = row; s->col = col;
  s->x = anim_spring2(&s->velX, s->x, s->toX, dt, NV_SPRING2_SCROLL);
  s->y = anim_spring2(&s->velY, s->y, s->toY, dt, NV_SPRING2_SCROLL);
}

// The pictures around the focus, `n` of them, nearest first. Half the size while anything
// moves; after a rest the first `whole` of them in full, to be sharp from the press on.
static inline void art_ahead(const ArtStack *s, const char *const *path, int n, int whole, int rested) {
  int i;
  for (i = 0; i < n; i++) {
    if (!path[i] || !path[i][0] || tex_failed(path[i])) continue;
    if (rested && i < whole && !art_stack_moving(s)) (void)tex_get_hero(path[i]);
    else (void)tex_get_hero_half(path[i], 0);
  }
}

// How much of its way is left for a picture at `at` if the page is at `pos`.
static inline float art_away(const ArtLayer *l, float x, float y) {
  float k = l->dx ? (l->at - x) * (float)l->dx : l->dy ? (l->at - y) * (float)l->dy : 0.0f;
  if (k <= ART_SLIDE_STILL) return 0.0f;
  return k >= 1.0f ? 1.0f : k * k / (k + ART_SLIDE_END) * (1.0f + ART_SLIDE_END);
}

// Where layer `i` is: its own way in, and what the ones over it push it aside.
static inline void art_stack_at(const ArtStack *s, int i, float at[3]) {
  int k;
  at[0] = s->l[i].dx * ART_SLIDE_FROM * s->l[i].away;
  at[1] = s->l[i].dy * ART_SLIDE_FROM * s->l[i].away;
  at[2] = s->l[i].dx || s->l[i].dy ? ART_SLIDE_EDGE * s->l[i].away : 0.0f;
  for (k = 0; k < i; k++) {
    float gone = s->l[k].from - s->l[k].away;
    if (gone <= 0.0f) continue;
    at[0] -= s->l[k].dx * ART_SLIDE_GIVE * gone;
    at[1] -= s->l[k].dy * ART_SLIDE_GIVE * gone;
  }
}
static inline float art_stack_a(const ArtStack *s, int i) {
  const ArtLayer *l = &s->l[i];
  if (!l->dx && !l->dy) return i ? anim_smooth(l->a) : art_ease_out(l->a);
  return l->away >= 1.0f ? 0.0f : art_ease_out(l->a);
}

// The one wanted is still there, under those that came in over it, and these are on their
// way out again: turned around before it was over. There is nothing to bring in then.
static inline int art_stack_back(const ArtStack *s, const char *path) {
  int i;
  for (i = 0; i < s->n; i++) {
    if (!s->l[i].glow && !strcmp(s->l[i].path, path) && art_away(&s->l[i], s->toX, s->toY) < 0.5f) return 1;
    if (art_away(&s->l[i], s->toX, s->toY) < 0.5f) return 0;
  }
  return 0;
}

// `want` is what should be on the screen now: path, poster and its hue. `a` is the opacity
// of the whole. With `noMotion` it changes at once.
static inline void art_stack_draw(ArtStack *s, const ArtLayer *want, float a, int noMotion,
                                  ArtLayerDraw draw, void *ctx) {
  Uint32 now = SDL_GetTicks();
  float dt = s->last && now - s->last < 200u ? (float)(now - s->last) : 16.0f;
  int i, moving = art_stack_moving(s);
  int ready = want->path[0] && (moving ? tex_get_hero_half(want->path, 1) : tex_get_hero(want->path)) != 0;
  s->last = now ? now : 1u;
  if (dt > 33.0f) dt = 33.0f;
  if (strcmp(s->wanted, want->path)) {
    snprintf(s->wanted, sizeof s->wanted, "%s", want->path);
    s->wantedEm = now;
  }
  if (s->n && !strcmp(s->l[0].path, want->path) && (!s->l[0].glow || !ready)) {
    // The same picture, or the same title still without one. The step brought nothing new,
    // and what comes later on this card is not its doing.
    if (!moving) s->step = 0;
  } else if (ready && s->n && !noMotion && art_stack_back(s, want->path)) s->step = 0;
  else if (ready || !s->n || !want->path[0] || now - s->wantedEm >= NV_HERO_WAIT_MS) {
    ArtLayer in = *want;
    in.dx = in.dy = 0; in.at = in.away = 0.0f; in.from = 1.0f;
    if (s->n && ready && !noMotion && s->step && !s->l[0].glow && settings_art_slides() && !app_snap_held()) {
      in.dx = s->dx; in.dy = s->dy;
      in.at = s->dx ? s->toX : s->toY;
      in.from = in.away = art_away(&in, s->x, s->y);
      if (in.away < ART_SLIDE_JOIN) { in.dx = in.dy = 0; in.away = 0.0f; in.from = 1.0f; }
    }
    s->step = 0;
    in.glow = !ready;
    in.a = !s->n || noMotion || app_snap_held() || ((in.dx || in.dy) && in.from > 0.9f) ? 1.0f : 0.0f;
    // What was coming in goes out from the strength it had.
    if (s->n && !in.dx && !in.dy && !s->l[0].dx && !s->l[0].dy) s->l[0].a = art_unsmooth(art_ease_out(s->l[0].a));
    for (i = ART_LAYERS - 1; i > 0; i--) s->l[i] = s->l[i - 1];
    if (s->n < ART_LAYERS) s->n++;
    s->l[0] = in;
  }
  { int slides = s->l[0].dx || s->l[0].dy, fades = 0;
    if (s->l[0].a < 1.0f) s->l[0].a = anim_clamp(s->l[0].a + dt / (slides ? ART_SLIDE_IN_MS : NV_ART_FADE_MS), 0.0f, 1.0f);
    // Under one that fades in the older ones fade out; under one that slides over them they
    // stay, whole, until it covers them.
    for (i = 1; i < s->n; i++) {
      fades |= !s->l[i - 1].dx && !s->l[i - 1].dy;
      if (fades) s->l[i].a -= dt / NV_ART_FADE_MS;
      else if (s->l[i].a < 1.0f) s->l[i].a = anim_clamp(s->l[i].a + dt / NV_ART_FADE_MS, 0.0f, 1.0f);
    } }
  for (i = 0; i < s->n; i++) { s->l[i].away = art_away(&s->l[i], s->x, s->y); s->l[i].moving = moving; }
  while (s->n > 1 && (s->l[s->n - 1].a <= 0.0f || noMotion)) s->n--;
  // One that went back out is over.
  while (s->n > 1 && s->l[0].away >= 0.99f && art_away(&s->l[0], s->toX, s->toY) >= 0.5f) {
    memmove(&s->l[0], &s->l[1], (size_t)(s->n - 1) * sizeof s->l[0]);
    s->n--;
  }
  // Nothing shows under one that slid all the way in, and its way is behind it.
  for (i = 0; i < s->n; i++)
    if ((s->l[i].dx || s->l[i].dy) && s->l[i].away <= 0.0f && s->l[i].a >= 1.0f) {
      s->n = i + 1;
      s->l[i].dx = s->l[i].dy = 0; s->l[i].from = 1.0f;
      break;
    }
  for (i = s->n - 1; i >= 0; i--) {
    float v = art_stack_a(s, i) * a;
    int k, over = 0;
    if (v <= 0.003f) continue;
    art_stack_at(s, i, gfx_slide_current);
    for (k = 0; k < i; k++) {
      if ((!s->l[k].dx && !s->l[k].dy) || art_stack_a(s, k) <= 0.003f) continue;
      if (over == 2) break;
      art_stack_at(s, k, gfx_over_current[over]);
      if (gfx_over_current[over][2] < 0.0001f) gfx_over_current[over][2] = 0.0001f;
      gfx_over_current[over++][3] = art_stack_a(s, k);
    }
    draw(&s->l[i], v, ctx);
    memset(gfx_slide_current, 0, sizeof gfx_slide_current);
    memset(gfx_over_current, 0, sizeof gfx_over_current);
  }
}
#endif
