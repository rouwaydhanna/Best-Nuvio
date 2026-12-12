// WHAT'S NEW IN 1.3.9 card — one page: Xperience backgrounds, collection
// tabs and Samsung without stutter when scrolling. See whatsnew139.c.
#ifndef NV_WHATSNEW139_H
#define NV_WHATSNEW139_H
#include <SDL2/SDL.h>

void whatsnew139_first_turn(void);
int  whatsnew139_is_open(void);
void whatsnew139_event(const SDL_Event *e);
void whatsnew139_update(float dt, Uint32 now);
void whatsnew139_draw(Uint32 now);
void whatsnew139_open(void);

#endif
