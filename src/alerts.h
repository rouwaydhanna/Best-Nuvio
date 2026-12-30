// THE LIST OF ALERTS, OUT OF THE CLOCK (2.19.0). The capsule (island.c) grows into a panel
// with a picture per alert; the one in focus opens, with what can be done about it, and the
// whole screen turns to its title. An alert counts as seen once it was selected.
//
// notices.c keeps the alerts and what OK does to them; this is only how they look and
// move in the 2.0 bar. The older looks keep the panel that notices.c draws itself.
#ifndef NV_ALERTS_H
#define NV_ALERTS_H
#include <SDL2/SDL.h>

void alerts_open(void);
void alerts_close(void);
int  alerts_key(const SDL_Event *e);        // while open; 1 = used
void alerts_update(float dt, Uint32 now);
void alerts_behind(Uint32 now);             // the title behind it, over the page
void alerts_draw(Uint32 now);               // inside the island, after island_draw()
int  alerts_cover(void);                    // 1 = nothing of the page is to be seen
// A title was opened from the list: it goes with the photograph of the page (app.c).
int  alerts_leaving(void);
void alerts_photo(Uint32 now);
// Poster and picture of a title, from the catalog or, without it there, by its IMDb id.
void alerts_art(const char *imdb, char *poster, char *art, size_t size);
#endif
