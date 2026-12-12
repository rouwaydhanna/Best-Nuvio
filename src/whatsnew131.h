// Card of NOVIDADES OF 1.3.1 — one page: art speed, measured, and
// the image quality setting. See whatsnew131.c.
#ifndef NV_WHATSNEW131_H
#define NV_WHATSNEW131_H
#include <SDL2/SDL.h>

void whatsnew131_first_turn(void);
int  whatsnew131_is_open(void);
void whatsnew131_event(const SDL_Event *e);
void whatsnew131_update(float dt, Uint32 now);
void whatsnew131_draw(Uint32 now);
void whatsnew131_open(void);

#endif
