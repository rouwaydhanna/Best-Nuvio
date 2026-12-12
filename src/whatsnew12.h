// Card of NOVIDADES OF 1.2 — three pages. See whatsnew12.c for the why.
#ifndef NV_WHATSNEW12_H
#define NV_WHATSNEW12_H
#include <SDL2/SDL.h>

// Call once per frame; it decides on its own (marker file in the data folder).
// It only really opens on the first run in which the home is ready.
void whatsnew12_first_turn(void);
int  whatsnew12_is_open(void);
void whatsnew12_event(const SDL_Event *e);
void whatsnew12_update(float dt, Uint32 now);
void whatsnew12_draw(Uint32 now);

// Opens the card without consulting the marker. It exists for the capture in tests/ and for
// a future "see again" in Settings; the app does not call this.
void whatsnew12_open(int page);

#endif
