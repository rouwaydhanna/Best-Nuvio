// "VER TUDO" (see all) SCREEN: a whole catalog in a grid, opened by the card at the end of the
// home row.
//
// It exists because the row shows 12 items and the catalog has hundreds — on the web
// this is the `catalogSeeAllScreen`, opened by the `openCatalogSeeAll` card. Without it
// the rest of each catalog was unreachable: there was NO path in the app
// to see the 13th item of a row.
//
// The grid is 5 columns at 1920, measured from the web (.seeall-card 248px wide,
// and the body reserves 368px for the side panel). The detail panel on the right that
// the web has does NOT enter this version — it repeats what the title screen already
// shows, and the grid alone already solves what was missing.
#ifndef NV_SEE_ALL_H
#define NV_SEE_ALL_H
#include <SDL2/SDL.h>
#include "collections.h"
void see_all_collection(const ColFolder *folder);

// Opens with the catalog of a home row.
void see_all_open(const char *base, const char *kind, const char *catId,
                   const char *title_text);
int  see_all_is_open(void);
void see_all_event(const SDL_Event *e);
void see_all_update(float dt, Uint32 now);
void see_all_draw(Uint32 now);
// Index in the global catalog of the title the owner opened, or -1. Consumed once:
// the router calls it, opens the detail and the screen closes.
int  see_all_asked_open(void);
#endif
