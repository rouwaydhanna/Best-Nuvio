// Version news — first-time card. See whatsnew.c for the why.
#ifndef NV_WHATSNEW_H
#define NV_WHATSNEW_H
#include <SDL2/SDL.h>

// Call once per frame; it decides on its own (marker file in the data folder).
// It only really opens on the first run in which the home is ready.
void whatsnew_first_turn(void);
int  whatsnew_is_open(void);
void whatsnew_event(const SDL_Event *e);
void whatsnew_update(float dt, Uint32 now);
void whatsnew_draw(Uint32 now);

#endif
