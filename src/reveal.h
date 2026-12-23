// Three card micro-animations, with no global state and no allocation: each
// screen keeps its own records (one per place in the grid) and asks every
// frame. All of them obey anim_policy_reduced (anim.h): with reduced
// animations they return the final state in the same frame.
//
//   reveal_art   the ARTWORK ARRIVING. The card that waited with the skeleton
//                 on screen receives the texture and appears with a ~220 ms
//                 fade, instead of swapping the gray for the photo in a single
//                 frame (the "pop-in"). The card whose art was already in the
//                 cache NEVER fades: only one seen waiting gets the entrance, so
//                 scrolling an already loaded row stays instantaneous.
//
//   reveal_sweep  the FOCUS LIGHT. The GFX_CARD specular (the light diagonal
//                 strip of the focused poster) slides in from the lower left
//                 corner to its resting place, once per focus. With the key held
//                 down (steps under NV_SWEEP_REPEATS_MS) the light is born
//                 already settled: one sweep per card crossed would be noise.
//                 Cost: one more uniform in the drawing that already exists.
//
//   reveal_enters  the ROW ARRIVING. Each card rises a few pixels and gains
//                 opacity with a delay proportional to the VISIBLE column (the
//                 "stagger"). There is no extra pass: it is the same drawing
//                 with the group opacity and y shifted.
#ifndef NV_REVEAL_H
#define NV_REVEAL_H
#include "anim.h"
#include <SDL2/SDL.h>

#define NV_REVEAL_MS        220.0f
#define NV_SWEEP_MS         520.0f
#define NV_SWEEP_REPEATS_MS  180u
// Starting distance of the strip, in the shader's unit (projection on the
// card's diagonal; the whole card covers ~+-0.68). 1.0 is born outside the
// corner.
#define NV_SWEEP_START     1.0f
#define NV_ENTERS_MS         300.0f
#define NV_ENTERS_STEP_MS    38.0f   // atraso entre colunas visiveis
#define NV_ENTERS_ROW_MS      70.0f   // atraso entre fileiras visiveis
#define NV_ENTERS_MAX_COL        7    // after that the delay stops growing
#define NV_ENTERS_DY          22.0f   // how far the card rises until it settles

// Fast exit and long tail, without overshooting: the exponential "ease-out"
// that tvOS and Google TV use for what ENTERS. Cubic, and not expf, because it
// ends exactly at t = 1.
static inline float reveal_out(float t) {
  t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
  float u = 1.0f - t;
  return 1.0f - u * u * u;
}

typedef struct {
  Uint32 arrived;           // when the texture appeared after the wait
  unsigned char waited;   // 1 = this place has already shown the skeleton
} RevealArt;

// Call with `hasArt` = the texture exists in this frame. Returns the art's
// opacity (1 = settled). While it is < 1, draw the skeleton underneath.
static inline float reveal_art(RevealArt *r, int hasArt, Uint32 now) {
  if (!hasArt) { r->waited = 1; r->arrived = 0; return 0.0f; }
  if (!r->waited) return 1.0f;
  if (anim_policy_reduced) { r->waited = 0; return 1.0f; }
  if (!r->arrived) r->arrived = now ? now : 1u;
  float t = (float)(now - r->arrived) / NV_REVEAL_MS;
  if (t >= 1.0f) { r->waited = 0; r->arrived = 0; return 1.0f; }
  return reveal_out(t);
}

// Under a fade that already hides the arrival: the art counts as settled.
static inline float reveal_settled(RevealArt *r) { r->waited = 0; r->arrived = 0; return 1.0f; }

typedef struct {
  int target;                // identity of the current focus (-1 = none)
  Uint32 since;            // when the sweep started (0 = settled)
  Uint32 lastStep;
} RevealSweep;

// `alvo` identifies the focused place (e.g.: row*64+column). Returns the strip's
// offset for gfx_sweep_current: NV_SWEEP_START on the first frame, 0 when
// settled.
static inline float reveal_sweep(RevealSweep *v, int target, Uint32 now) {
  if (target != v->target) {
    int repeats = v->lastStep && now - v->lastStep < NV_SWEEP_REPEATS_MS;
    v->target = target;
    v->lastStep = now;
    v->since = (repeats || target < 0 || anim_policy_reduced) ? 0u : (now ? now : 1u);
  }
  if (!v->since) return 0.0f;
  if (anim_policy_reduced) { v->since = 0; return 0.0f; }
  float t = (float)(now - v->since) / NV_SWEEP_MS;
  if (t >= 1.0f) { v->since = 0; return 0.0f; }
  return NV_SWEEP_START * (1.0f - reveal_out(t));
}

// Progress 0..1 of a card's entrance: `inicio` is when the row started to enter
// (0 = already entered), `ordem` the visible position (column + rows).
static inline float reveal_enters(Uint32 start, float delayMs, Uint32 now) {
  if (!start || anim_policy_reduced) return 1.0f;
  // Signed: `inicio` may be in the future (the row's delay).
  float t = ((float)(Sint32)(now - start) - delayMs) / NV_ENTERS_MS;
  if (t <= 0.0f) return 0.0f;
  return reveal_out(t);
}

#endif
