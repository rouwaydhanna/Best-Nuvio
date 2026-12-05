// Card of NOVIDADES OF 1.3.12 — one page celebrating fluidity, stories and
// the community that keeps Nuvio growing.
#ifndef NV_NOVIDADES1312_H
#define NV_NOVIDADES1312_H
#include <SDL2/SDL.h>

void novidades1312_primeira_vez(void);
int  novidades1312_aberto(void);
void novidades1312_evento(const SDL_Event *e);
void novidades1312_atualizar(float dt, Uint32 agora);
void novidades1312_desenhar(Uint32 agora);
void novidades1312_abrir(void);

#endif
