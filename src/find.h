// "FIND" — Search and Discover as one page (2.0, Settings > Appearance > Three
// places in the top bar).
//
// One wall of posters. Typing narrows it to what was typed; the lists under the
// keyboard narrow it by what to show, movies or shows, genre and service. There
// is no second screen to go to: every choice changes the same wall.
//
// TWO KEYBOARDS. The letters on the page, on the left of the wall, and the TV's
// own (field.h), one press above them: it brings the microphone. Both write on
// the same line, and the wall answers to every letter of either.
//
// Search (search.c) and Discover (showcase.c) stay as they are for whoever turns
// the option off; the sources of the titles are theirs.
#ifndef NV_FIND_H
#define NV_FIND_H
#include <SDL2/SDL.h>
#include "home.h"

void find_start(void);
// Straight to the typing: the letters of the page, or the TV's own keyboard.
void find_search_open(int tvKeyboard);
void find_event(const SDL_Event *e);
void find_update(float dt, Uint32 now);
void find_draw(Uint32 now);
int  find_wants_quit(void);
// 1 when a title was chosen: `out` is its card, with the index in the catalog.
int  find_asked_open(HomeItem *out);
#endif
