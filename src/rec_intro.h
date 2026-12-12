// First-time explainer for SOCIAL — three pages. See rec_intro.c.
#ifndef NV_REC_INTRO_H
#define NV_REC_INTRO_H
#include <SDL2/SDL.h>

// Call once per frame, with the home up; it decides on its own (marker file in
// the data folder) and never opens in a package without a compiled
// NUVIO_REC_URL.
void rec_intro_first_turn(void);
int  rec_intro_is_open(void);
void rec_intro_event(const SDL_Event *e);
void rec_intro_update(float dt, Uint32 now);
void rec_intro_draw(Uint32 now);

#endif
