// Card of NOVIDADES OF 1.3.2 — one page: art speed, measured, and
// the image quality setting. See novidades132.c.
#ifndef NV_NOVIDADES132_H
#define NV_NOVIDADES132_H
#include <SDL2/SDL.h>

void novidades132_primeira_vez(void);
int  novidades132_aberto(void);
void novidades132_evento(const SDL_Event *e);
void novidades132_atualizar(float dt, Uint32 agora);
void novidades132_desenhar(Uint32 agora);
void novidades132_abrir(void);

#endif
