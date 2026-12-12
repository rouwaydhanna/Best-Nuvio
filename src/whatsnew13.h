// Card of NOVIDADES OF 1.3 — one page: Xtream. See whatsnew13.c.
#ifndef NV_WHATSNEW13_H
#define NV_WHATSNEW13_H
#include <SDL2/SDL.h>

void whatsnew13_first_turn(void);
int  whatsnew13_is_open(void);
void whatsnew13_event(const SDL_Event *e);
void whatsnew13_update(float dt, Uint32 now);
void whatsnew13_draw(Uint32 now);
void whatsnew13_open(void);

#endif
