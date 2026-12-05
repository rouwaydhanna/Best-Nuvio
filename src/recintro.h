// First-time explainer for SOCIAL — three pages. See recintro.c.
#ifndef NV_RECINTRO_H
#define NV_RECINTRO_H
#include <SDL2/SDL.h>

// Call once per frame, with the home up; it decides on its own (marker file in
// the data folder) and never opens in a package without a compiled
// NUVIO_REC_URL.
void recintro_primeira_vez(void);
int  recintro_aberto(void);
void recintro_evento(const SDL_Event *e);
void recintro_atualizar(float dt, Uint32 agora);
void recintro_desenhar(Uint32 agora);

#endif
