// THE BIG PICTURE BEHIND A PAGE, BY WHAT IT SHOWS (2.0) and not by which title is
// current. The lists are rebuilt under it (a finished film leaves Continue
// watching, a catalog arrives), and a picture tied to the index was replaced by the
// empty glow, or by another title's picture, in one frame. Whatever has to be shown
// next waits here until it is decoded and then fades in over what is there. Up to
// three are on at once, so that quick steps never cut a fade short.
#ifndef NV_ART_STACK_H
#define NV_ART_STACK_H
#include <SDL2/SDL.h>
#include <stdio.h>
#include <string.h>
#include "anim.h"
#include "app.h"
#include "layout.h"
#include "tex_cache.h"

typedef struct {
  char path[512];
  int poster, glow;             // glow: no picture (yet), the title's own hue
  float a, r, g, b;
} ArtLayer;
typedef struct {
  ArtLayer l[3];                // 0 = the newest
  int n;
  char wanted[512];
  Uint32 wantedEm, last;
} ArtStack;
typedef void (*ArtLayerDraw)(const ArtLayer *l, float alpha, void *ctx);

static inline float art_ease_out(float k) { return 1.0f - (1.0f - k) * (1.0f - k); }

// `want` is what should be on the screen now: path, poster and its hue. `a` is the
// opacity of the whole. With `noMotion` it changes at once.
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
  if (!(s->n && !strcmp(s->l[0].path, want->path) && (!s->l[0].glow || !ready)) &&
      (ready || !s->n || !want->path[0] || now - s->wantedEm >= NV_HERO_WAIT_MS)) {
    // What was coming in goes out from the strength it had.
    if (s->n) {
      float v = art_ease_out(s->l[0].a), lo = 0.0f, hi = 1.0f;
      for (i = 0; i < 12; i++) { float m = (lo + hi) * 0.5f; if (anim_smooth(m) < v) lo = m; else hi = m; }
      s->l[0].a = lo;
    }
    for (i = 2; i > 0; i--) s->l[i] = s->l[i - 1];
    if (s->n < 3) s->n++;
    s->l[0] = *want;
    s->l[0].glow = !ready;
    s->l[0].a = s->n == 1 || noMotion || app_snap_held() ? 1.0f : 0.0f;
  }
  if (s->l[0].a < 1.0f) s->l[0].a = anim_clamp(s->l[0].a + dt / NV_ART_FADE_MS, 0.0f, 1.0f);
  for (i = 1; i < s->n; i++) s->l[i].a -= dt / NV_ART_FADE_MS;
  while (s->n > 1 && (s->l[s->n - 1].a <= 0.0f || noMotion)) s->n--;
  for (i = s->n - 1; i >= 0; i--) {
    float v = (i ? anim_smooth(s->l[i].a) : art_ease_out(s->l[0].a)) * a;
    if (v > 0.003f) draw(&s->l[i], v, ctx);
  }
}
#endif
