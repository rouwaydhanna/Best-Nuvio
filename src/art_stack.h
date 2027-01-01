// THE BIG PICTURE BEHIND A PAGE, BY WHAT IT SHOWS (2.0) and not by which title is
// current. The lists are rebuilt under it (a finished film leaves Continue
// watching, a catalog arrives), and a picture tied to the index was replaced by the
// empty glow, or by another title's picture, in one frame. Whatever has to be shown
// next waits here until it is decoded and then comes in over what is there. Up to
// three are on at once, so that quick steps never cut a change short.
//
// HOW IT COMES IN (2.26). A page that says where the title is (`placed`, column and row)
// gets a picture that arrives from the side that was pressed, over the one before, which
// gives way under it: Right brings it from the right, Down from below. Everything else
// (another picture of the same title, a list that changed under the focus, a title that
// has no picture) fades in place, and so does everything with the setting off.
#ifndef NV_ART_STACK_H
#define NV_ART_STACK_H
#include <SDL2/SDL.h>
#include <stdio.h>
#include <string.h>
#include "anim.h"
#include "app.h"
#include "gfx.h"
#include "layout.h"
#include "settings.h"
#include "tex_cache.h"

#define ART_SLIDE_FROM  0.75f   // of the screen: where the new picture starts
#define ART_SLIDE_EDGE  0.25f   // and how soft its edge is there
#define ART_SLIDE_GIVE  0.40f   // how far the one before gives way
#define ART_SLIDE_PLACE_MS 1500u
#define ART_SLIDE_IN_MS 110.0f  // the new edge does not pop in

typedef struct {
  char path[512];
  int poster, glow;             // glow: no picture (yet), the title's own hue
  int placed, col, row;         // where its title is on the page
  float a, r, g, b;
  float away, vel;              // 1 = just starting to come in, 0 = in its place
  int dx, dy;                   // from which side; 0, 0 = it fades
} ArtLayer;
typedef struct {
  ArtLayer l[3];                // 0 = the newest
  int n;
  char wanted[512];
  Uint32 movedEm, wantedEm, last;
} ArtStack;
typedef void (*ArtLayerDraw)(const ArtLayer *l, float alpha, void *ctx);

static inline float art_ease_out(float k) { return 1.0f - (1.0f - k) * (1.0f - k); }

// Where layer `i` is: its own way in, and what the ones over it push it aside.
static inline void art_stack_at(const ArtStack *s, int i, float at[3]) {
  int k;
  at[0] = s->l[i].dx * ART_SLIDE_FROM * s->l[i].away;
  at[1] = s->l[i].dy * ART_SLIDE_FROM * s->l[i].away;
  at[2] = s->l[i].dx || s->l[i].dy ? ART_SLIDE_EDGE * s->l[i].away : 0.0f;
  for (k = 0; k < i; k++) {
    at[0] -= s->l[k].dx * ART_SLIDE_GIVE * (1.0f - s->l[k].away);
    at[1] -= s->l[k].dy * ART_SLIDE_GIVE * (1.0f - s->l[k].away);
  }
}

// `want` is what should be on the screen now: path, poster, its hue and its place. `a` is
// the opacity of the whole. With `noMotion` it changes at once.
static inline void art_stack_draw(ArtStack *s, const ArtLayer *want, float a, int noMotion,
                                  ArtLayerDraw draw, void *ctx) {
  Uint32 now = SDL_GetTicks();
  float dt = s->last && now - s->last < 200u ? (float)(now - s->last) : 16.0f;
  int i, ready = want->path[0] && tex_get_hero(want->path) != 0;
  s->last = now ? now : 1u;
  if (dt > 33.0f) dt = 33.0f;
  if (strcmp(s->wanted, want->path)) {
    snprintf(s->wanted, sizeof s->wanted, "%s", want->path);
    s->wantedEm = now;
  }
  // Same picture, or the same title still without one: nothing changes.
  if (s->n && !strcmp(s->l[0].path, want->path) && (!s->l[0].glow || !ready)) {
    // The focus moves before its picture comes: until then the place is still the old
    // title's, or nobody could tell which way it went. One that stays is its own.
    if (s->l[0].placed == want->placed && s->l[0].col == want->col && s->l[0].row == want->row) s->movedEm = 0;
    else if (!s->movedEm) s->movedEm = now ? now : 1u;
    else if (now - s->movedEm > ART_SLIDE_PLACE_MS) {
      s->l[0].placed = want->placed; s->l[0].col = want->col; s->l[0].row = want->row;
      s->movedEm = 0;
    }
  } else if (ready || !s->n || !want->path[0] || now - s->wantedEm >= NV_HERO_WAIT_MS) {
    int dx = 0, dy = 0;
    if (s->n && ready && !noMotion && want->placed && s->l[0].placed && !s->l[0].glow &&
        settings_art_slides() && !app_snap_held()) {
      if (want->row != s->l[0].row)      dy = want->row > s->l[0].row ? 1 : -1;
      else if (want->col != s->l[0].col) dx = want->col > s->l[0].col ? 1 : -1;
    }
    // What was coming in goes out from the strength it had.
    if (s->n && !dx && !dy) {
      float v = art_ease_out(s->l[0].a), lo = 0.0f, hi = 1.0f;
      for (i = 0; i < 12; i++) { float m = (lo + hi) * 0.5f; if (anim_smooth(m) < v) lo = m; else hi = m; }
      s->l[0].a = lo;
    }
    for (i = 2; i > 0; i--) s->l[i] = s->l[i - 1];
    if (s->n < 3) s->n++;
    s->l[0] = *want;
    s->l[0].glow = !ready;
    s->l[0].a = s->n == 1 || noMotion || app_snap_held() ? 1.0f : 0.0f;
    s->l[0].dx = dx; s->l[0].dy = dy;
    s->l[0].away = dx || dy ? 1.0f : 0.0f;
    s->l[0].vel = 0.0f;
    s->movedEm = 0;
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
  for (i = 0; i < s->n; i++) {
    ArtLayer *l = &s->l[i];
    if (l->away <= 0.0f) continue;
    // The curve of the row that moves with it.
    l->away = anim_spring2(&l->vel, l->away, 0.0f, dt / 1000.0f, NV_SPRING2_SCROLL);
    if (l->away < 0.002f || noMotion) { l->away = 0.0f; l->vel = 0.0f; }
  }
  while (s->n > 1 && (s->l[s->n - 1].a <= 0.0f || noMotion)) s->n--;
  // Nothing shows under one that slid all the way in.
  for (i = 0; i < s->n - 1; i++)
    if ((s->l[i].dx || s->l[i].dy) && s->l[i].away <= 0.0f && s->l[i].a >= 1.0f) { s->n = i + 1; break; }
  for (i = s->n - 1; i >= 0; i--) {
    float v = (i ? anim_smooth(s->l[i].a) : art_ease_out(s->l[0].a)) * a;
    int k;
    if (v <= 0.003f) continue;
    art_stack_at(s, i, gfx_slide_current);
    for (k = 0; k < i; k++) {
      if (!s->l[k].dx && !s->l[k].dy) continue;
      art_stack_at(s, k, gfx_over_current[k]);
      if (gfx_over_current[k][2] < 0.0001f) gfx_over_current[k][2] = 0.0001f;
      gfx_over_current[k][3] = k ? anim_smooth(s->l[k].a) : art_ease_out(s->l[0].a);
    }
    draw(&s->l[i], v, ctx);
    memset(gfx_slide_current, 0, sizeof gfx_slide_current);
    memset(gfx_over_current, 0, sizeof gfx_over_current);
  }
}
#endif
