// THE TRAILER BEHIND A PAGE: Find's browsing page and Yours (2.4), as behind Home.
//
// Both show the title in focus as one picture over the whole screen. Rest on it and
// its trailer plays there, muted, under the same shade; CH+ takes it to the full
// screen with sound and Back brings the page back over it; CH- and GREEN turn the
// sound on and off where it is. "Autoplay trailers" (Settings) decides, with Home.
//
// The page says every frame which title it is showing (page_trailer_want) and opens
// the hole where its picture goes (page_trailer_draw). A page that says nothing has
// no trailer. The sources and their order are trailer_source.h's; Home's own trailer
// is home.c.
#ifndef NV_PAGE_TRAILER_H
#define NV_PAGE_TRAILER_H
#include <SDL2/SDL.h>

// From the page's update: the title whose picture is on the screen. `meta` is its line
// with the year. `resting` 0 = the focus is already on another one: what is playing
// goes on, nothing new starts. -1 = the page has something over itself: it fades out.
void page_trailer_want(const char *imdb, const char *kind, const char *title, const char *meta, int resting);
// From app.c, once per frame, after the pages. `front` 1 = the page is what the person
// sees; `light` 1 = only the top bar or a title's menu is over it: the trailer fades
// instead of being cut.
void page_trailer_step(int front, int light, float dt, Uint32 now);
// Before the page's own keys. 1 = taken.
int  page_trailer_event(const SDL_Event *e);
// Opens the hole. What it returns is how much of the picture is left to draw.
float page_trailer_draw(void);
// The full screen, over the page and the top bar.
void page_trailer_draw_over(void);
// The page is about to be replaced: the picture is back at once, for the photograph
// the next page fades from.
void page_trailer_close(void);
#endif
