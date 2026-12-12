// Channel PiP — the first-exit question. See pip_intro.c for why.
#ifndef NV_PIP_INTRO_H
#define NV_PIP_INTRO_H
#include <SDL2/SDL.h>

// -1 = not decided yet (show the card), 1 = PiP on exit, 0 = closes for good.
int  pip_intro_decision(void);
// Opens the card only when the decision doesn't exist yet.
void pip_intro_open(void);
int  pip_intro_is_open(void);
void pip_intro_event(const SDL_Event *e);
void pip_intro_update(float dt, Uint32 now);
void pip_intro_draw(Uint32 now);

#endif
