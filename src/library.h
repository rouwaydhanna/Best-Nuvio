// Library screen: tabs at the top and a grid of posters below.
//
// It is the only screen of the app where the content is a user's SET, not an
// editorial showcase. That is why the tabs are not decoration: "Minha Lista" and
// "Comprados" exist on the device as account state and change during use,
// and the screen needs to stay legible when that set is empty.
#ifndef NV_LIBRARY_H
#define NV_LIBRARY_H
#include <SDL2/SDL.h>

int  library_start(void);
// Right after library_start: opens on Lists instead of Saved (yours.c).
void library_open_lists(void);
void library_event(const SDL_Event *e);
void library_update(float dt, Uint32 now);
void library_draw(Uint32 now);
int  library_wants_quit(void);   // 1 when Back should close the screen
void library_end(void);

// OK pressed on a poster: consumes the request and returns 1, writing in
// *indexCatalog the index of the item IN THE CATALOG (not the position in the grid — the
// grid is filtered, and whoever opens the detail needs the real item).
int  library_asked_open(int *indexCatalog);

// Account state, in memory. Exposed because whoever marks a title is the detail screen
// (the "+" button), not the library: without this the "Minha Lista" tab could only
// be fed from inside this module, and the detail's "+" would have
// nowhere to write.
int  library_in_list(int indexCatalog);
void library_toggle_list(int indexCatalog);
int  library_bought(int indexCatalog);

#endif
