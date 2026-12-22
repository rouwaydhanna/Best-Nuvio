// Search screen, in the format of the Apple TV app: on-screen keyboard on the left,
// grid of posters on the right filtering as you type.
//
// The screen exists because on a TV device there is no physical keyboard: ALL text input
// goes through the D-pad, and that is why the choice of the keyboard's shape (grid
// versus tvOS's single line) changes the experience more than any visual
// detail. The justification for the choice is at the top of search.c.
#ifndef NV_SEARCH_H
#define NV_SEARCH_H
#include <SDL2/SDL.h>
#include "home.h"

int  search_start(void);
void search_event(const SDL_Event *e);
void search_update(float dt, Uint32 now);
void search_draw(Uint32 now);
// 1 when Back should close the screen. Back only gets here after exhausting
// what it has to undo INSIDE the search (leaving the results back to
// the keyboard); closing directly from the middle of the results loses the typed text without
// the user having asked for it.
int  search_wants_quit(void);
void search_end(void);

// OK pressed on a poster: returns 1 ONCE and writes in
// `indexCatalog` the index in cat_item(). Consumes the request, like
// home_asked_open.
int  search_asked_open(int *indexCatalog);

// Focused poster with the rectangle it occupies on screen IN THIS frame, in the same
// format that the home delivers — it is what detail_open needs for the card to fly
// from there instead of appearing out of nowhere. 0 if there has not yet been a frame drawn with
// focus on the results.
int  search_item_focused(HomeItem *out);

// Lowercase, no accents: how typed text and titles are compared (find.c too).
void search_normalize(const char *s, char *dest, size_t size);
#endif
