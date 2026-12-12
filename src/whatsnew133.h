// Card of NOVIDADES OF 1.3.3 — one page: Xperience backgrounds, collection
// tabs and Samsung without stutter when scrolling. See whatsnew133.c.
#ifndef NV_WHATSNEW133_H
#define NV_WHATSNEW133_H
#include <SDL2/SDL.h>

void whatsnew133_first_turn(void);
int  whatsnew133_is_open(void);
void whatsnew133_event(const SDL_Event *e);
void whatsnew133_update(float dt, Uint32 now);
void whatsnew133_draw(Uint32 now);
void whatsnew133_open(void);

#endif
