// WHAT'S NEW IN 1.3.4 card — one page: Xperience backgrounds, collection
// tabs and Samsung without stutter when scrolling. See whatsnew134.c.
#ifndef NV_WHATSNEW134_H
#define NV_WHATSNEW134_H
#include <SDL2/SDL.h>

void whatsnew134_first_turn(void);
int  whatsnew134_is_open(void);
void whatsnew134_event(const SDL_Event *e);
void whatsnew134_update(float dt, Uint32 now);
void whatsnew134_draw(Uint32 now);
void whatsnew134_open(void);

#endif
