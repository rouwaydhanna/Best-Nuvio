// Card of NOVIDADES OF 1.1 — seven pages. See whatsnew11.c for the why.
#ifndef NV_WHATSNEW11_H
#define NV_WHATSNEW11_H
#include <SDL2/SDL.h>

// Call once per frame; it decides on its own (marker file in the data folder).
// It only really opens on the first run in which the home is ready.
void whatsnew11_first_turn(void);
int  whatsnew11_is_open(void);
void whatsnew11_event(const SDL_Event *e);
void whatsnew11_update(float dt, Uint32 now);
void whatsnew11_draw(Uint32 now);

// Opens the card without consulting the marker. It exists for the capture in tests/ and for
// a future "see again" in Settings; the app does not call this.
void whatsnew11_open(int page);

#endif
