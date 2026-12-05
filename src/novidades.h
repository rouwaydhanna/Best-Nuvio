// Version news — first-time card. See novidades.c for the why.
#ifndef NV_NOVIDADES_H
#define NV_NOVIDADES_H
#include <SDL2/SDL.h>

// Call once per frame; it decides on its own (marker file in the data folder).
// It only really opens on the first run in which the home is ready.
void novidades_primeira_vez(void);
int  novidades_aberto(void);
void novidades_evento(const SDL_Event *e);
void novidades_atualizar(float dt, Uint32 agora);
void novidades_desenhar(Uint32 agora);

#endif
