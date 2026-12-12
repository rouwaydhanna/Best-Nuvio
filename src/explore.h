// Explorar: the sky of the person's stories. What they watched becomes a star,
// what the stories have in common becomes a line, and between two stars the
// next one is born. The data comes from map.c (local catalog at once, TMDB on
// a thread, with cache); this module only draws and navigates.
#ifndef NV_EXPLORE_H
#define NV_EXPLORE_H

#include <SDL2/SDL.h>

void explore_start(void);
void explore_end(void);
void explore_event(const SDL_Event *e);
void explore_update(float dt, Uint32 now);
void explore_draw(Uint32 now);

// Navigation flags in the same contract as the other screens: reading consumes
// the request, avoiding reopening the detail or the side bar on every frame.
int explore_wants_quit(void);
int explore_asked_open(int *idx_);

#endif
