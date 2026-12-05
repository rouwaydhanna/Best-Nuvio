// Three card micro-animations, with no global state and no allocation: each
// screen keeps its own records (one per place in the grid) and asks every
// frame. All of them obey anim_politica_reduzida (anim.h): with reduced
// animations they return the final state in the same frame.
//
//   revela_arte   the ARTWORK ARRIVING. The card that waited with the skeleton
//                 on screen receives the texture and appears with a ~220 ms
//                 fade, instead of swapping the gray for the photo in a single
//                 frame (the "pop-in"). The card whose art was already in the
//                 cache NEVER fades: only one seen waiting gets the entrance, so
//                 scrolling an already loaded row stays instantaneous.
//
//   revela_varre  the FOCUS LIGHT. The GFX_CARD specular (the light diagonal
//                 strip of the focused poster) slides in from the lower left
//                 corner to its resting place, once per focus. With the key held
//                 down (steps under NV_VARRE_REPETE_MS) the light is born
//                 already settled: one sweep per card crossed would be noise.
//                 Cost: one more uniform in the drawing that already exists.
//
//   revela_entra  the ROW ARRIVING. Each card rises a few pixels and gains
//                 opacity with a delay proportional to the VISIBLE column (the
//                 "stagger"). There is no extra pass: it is the same drawing
//                 with the group opacity and y shifted.
#ifndef NV_REVELA_H
#define NV_REVELA_H
#include "anim.h"
#include <SDL2/SDL.h>

#define NV_REVELA_MS        220.0f
#define NV_VARRE_MS         520.0f
#define NV_VARRE_REPETE_MS  180u
// Starting distance of the strip, in the shader's unit (projection on the
// card's diagonal; the whole card covers ~+-0.68). 1.0 is born outside the
// corner.
#define NV_VARRE_INICIO     1.0f
#define NV_ENTRA_MS         300.0f
#define NV_ENTRA_PASSO_MS    38.0f   // atraso entre colunas visiveis
#define NV_ENTRA_FIL_MS      70.0f   // atraso entre fileiras visiveis
#define NV_ENTRA_MAX_COL        7    // after that the delay stops growing
#define NV_ENTRA_DY          22.0f   // quanto o card sobe ate assentar

// Fast exit and long tail, without overshooting: the exponential "ease-out"
// that tvOS and Google TV use for what ENTERS. Cubic, and not expf, because it
// ends exactly at t = 1.
static inline float revela_saida(float t) {
  t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
  float u = 1.0f - t;
  return 1.0f - u * u * u;
}

typedef struct {
  Uint32 chegou;           // when the texture appeared after the wait
  unsigned char esperou;   // 1 = this place has already shown the skeleton
} RevelaArte;

// Call with `temArte` = the texture exists in this frame. Returns the art's
// opacity (1 = settled). While it is < 1, draw the skeleton underneath.
static inline float revela_arte(RevelaArte *r, int temArte, Uint32 agora) {
  if (!temArte) { r->esperou = 1; r->chegou = 0; return 0.0f; }
  if (!r->esperou) return 1.0f;
  if (anim_politica_reduzida) { r->esperou = 0; return 1.0f; }
  if (!r->chegou) r->chegou = agora ? agora : 1u;
  float t = (float)(agora - r->chegou) / NV_REVELA_MS;
  if (t >= 1.0f) { r->esperou = 0; r->chegou = 0; return 1.0f; }
  return revela_saida(t);
}

typedef struct {
  int alvo;                // identidade do foco atual (-1 = nenhum)
  Uint32 desde;            // when the sweep started (0 = settled)
  Uint32 ultimoPasso;
} RevelaVarre;

// `alvo` identifies the focused place (e.g.: row*64+column). Returns the strip's
// offset for gfx_varre_atual: NV_VARRE_INICIO on the first frame, 0 when
// settled.
static inline float revela_varre(RevelaVarre *v, int alvo, Uint32 agora) {
  if (alvo != v->alvo) {
    int repete = v->ultimoPasso && agora - v->ultimoPasso < NV_VARRE_REPETE_MS;
    v->alvo = alvo;
    v->ultimoPasso = agora;
    v->desde = (repete || alvo < 0 || anim_politica_reduzida) ? 0u : (agora ? agora : 1u);
  }
  if (!v->desde) return 0.0f;
  if (anim_politica_reduzida) { v->desde = 0; return 0.0f; }
  float t = (float)(agora - v->desde) / NV_VARRE_MS;
  if (t >= 1.0f) { v->desde = 0; return 0.0f; }
  return NV_VARRE_INICIO * (1.0f - revela_saida(t));
}

// Progress 0..1 of a card's entrance: `inicio` is when the row started to enter
// (0 = already entered), `ordem` the visible position (column + rows).
static inline float revela_entra(Uint32 inicio, float atrasoMs, Uint32 agora) {
  if (!inicio || anim_politica_reduzida) return 1.0f;
  // Signed: `inicio` may be in the future (the row's delay).
  float t = ((float)(Sint32)(agora - inicio) - atrasoMs) / NV_ENTRA_MS;
  if (t <= 0.0f) return 0.0f;
  return revela_saida(t);
}

#endif
