// Card of NOVIDADES OF 1.3.2 — one page: art speed, measured, and
// the image quality setting. See whatsnew132.c.
#ifndef NV_WHATSNEW132_H
#define NV_WHATSNEW132_H
#include <SDL2/SDL.h>

void whatsnew132_first_turn(void);
int  whatsnew132_is_open(void);
void whatsnew132_event(const SDL_Event *e);
void whatsnew132_update(float dt, Uint32 now);
void whatsnew132_draw(Uint32 now);
void whatsnew132_open(void);

#endif
