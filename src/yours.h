// "YOURS" — Library and Watch history as one page (2.0, Settings >
// Look > Three places in the top bar).
//
// Same layout as Home: the picture of the title in focus fills the screen and
// there is one row at a time under it.
//
//   Watch history
//                by day, the latest first. Its last card is all of it (schedule_ui.c).
//   Saved        the newest first.
//   No streaming date yet
//                films in theaters, then what nobody has announced a day for. What has
//                a day is on Home (coming_up.h), and only there.
//   Everything   the way into the full pages (library.c, schedule_ui.c), which
//                keep the sorting, the filters and the lists.
//
// Reads what the other modules already have (history.c, schedule.c, saved.c,
// progress.c). The only request it makes is the one for the Trakt history, the
// same one the Schedule page makes.
#ifndef NV_YOURS_H
#define NV_YOURS_H
#include <SDL2/SDL.h>
#include "home.h"

void yours_start(void);
void yours_event(const SDL_Event *e);
void yours_update(float dt, Uint32 now);
void yours_draw(Uint32 now);
int  yours_wants_quit(void);
// 1 when a title was chosen: `out` is its card, with the index in the catalog.
int  yours_asked_open(HomeItem *out);

// A full page asked for, consumed once. The page's Back comes back here, on the
// same card (yours_start knows that it was the one that sent the person there).
typedef enum { YOURS_NOTHING, YOURS_LIBRARY, YOURS_LISTS, YOURS_HISTORY } YoursPage;
YoursPage yours_asked_page(void);
// 1 while one of those pages is open because this one asked for it.
int  yours_waiting(void);

// WHAT WAS WATCHED, FOR HOME (Roro, 2026-12-30: "slso show history on the left side"), left of
// what is coming: the last two weeks, the oldest first, grouped as in Yours. `idx` is the title's place in the catalog, which gains the ones it did not have.
typedef struct { int idx, movie, season, epA, epB; char imdb[24], day[12]; } YoursPast;
#define YOURS_PAST_MAX 14
int yours_past(YoursPast *out, int max);
// Changes when that list does. Cheap: asked on every frame of Home.
unsigned yours_past_signature(void);

// Pure, for the test: the watched episodes of one show on one day become one card.
// `a` and `b` are the first and the last number; writes "S1 E4" or "S1 E4-E6".
void yours_episodes(int season, int a, int b, char *dst, size_t size);
#endif
