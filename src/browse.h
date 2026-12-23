// BROWSING: what Find shows until something is searched for (2.0).
//
// The title in focus fills the page: its picture, logo, why it is here, the facts,
// what it is about, who is in it and where it streams, without opening it. Under it
// goes one row at a time, as on Home: each row is another way into the same choice
// (recommended, the day's ten, a theme, new, top rated...) and goes on for as long
// as there are titles. The line at the top narrows ALL the rows by kind, genre and
// service, and opens the search.
//
// The titles come from showcase.h. The search itself is find.c.
#ifndef NV_BROWSE_H
#define NV_BROWSE_H
#include <SDL2/SDL.h>
#include "home.h"

void browse_start(void);
void browse_event(const SDL_Event *e);
void browse_update(float dt, Uint32 now);
void browse_draw(Uint32 now);
int  browse_wants_quit(void);
// 1 when a title was chosen: `out` is its card, with the index in the catalog.
int  browse_asked_open(HomeItem *out);
// 0 nothing, 1 the search was asked for, 2 the search by voice. Consumed once.
int  browse_asked_search(void);
#endif
