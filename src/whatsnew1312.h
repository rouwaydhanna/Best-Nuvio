// Card of NOVIDADES OF 1.3.12 — one page celebrating fluidity, stories and
// the community that keeps Nuvio growing.
#ifndef NV_WHATSNEW1312_H
#define NV_WHATSNEW1312_H
#include <SDL2/SDL.h>

void whatsnew1312_first_turn(void);
int  whatsnew1312_is_open(void);
void whatsnew1312_event(const SDL_Event *e);
void whatsnew1312_update(float dt, Uint32 now);
void whatsnew1312_draw(Uint32 now);
void whatsnew1312_open(void);

#endif
