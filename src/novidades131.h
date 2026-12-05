// Card of NOVIDADES OF 1.3.1 — one page: art speed, measured, and
// the image quality setting. See novidades131.c.
#ifndef NV_NOVIDADES131_H
#define NV_NOVIDADES131_H
#include <SDL2/SDL.h>

void novidades131_primeira_vez(void);
int  novidades131_aberto(void);
void novidades131_evento(const SDL_Event *e);
void novidades131_atualizar(float dt, Uint32 agora);
void novidades131_desenhar(Uint32 agora);
void novidades131_abrir(void);

#endif
