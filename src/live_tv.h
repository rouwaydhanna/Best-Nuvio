// LIVE TV (3.0.0): the page in the top bar that is a television.
//
// One picture that never moves. Over it: nothing while you watch, a row of channels (OK), a
// long list with groups and search (Right, or OK on a group), and the guide (Down). Changing
// channel puts up a card in the channel's color, and the channel is opened when the pressing
// stops. Leaving the page keeps it in the corner.
//
// Off (Settings > Live TV, the default) nothing here runs: no thread, no memory, no request.
// The lists come from live_store.h, what is on from live_guide.h. Drawing: live_view.c.
#ifndef NV_LIVE_TV_H
#define NV_LIVE_TV_H
#include <SDL2/SDL.h>

void live_tv_start(void);                 // the page opens (swapScreen)
void live_tv_event(const SDL_Event *e);
void live_tv_update(float dt, Uint32 now, int here);   // every frame; here = the page is up, 2 = under the bar
void live_tv_draw(Uint32 now);
enum { LIVE_STAYS, LIVE_TO_BAR, LIVE_HOME, LIVE_ADD };
int  live_tv_asked(void);                 // where the page wants to go, once
float live_tv_bar(void);                  // how much of the top bar shows over it, 0..1

// THE PICTURE. It belongs to one thing at a time: whoever opens a film or a trailer with
// sound calls live_tv_let_go first.
int  live_tv_has(void);                   // the TV's video is a channel
int  live_tv_corner(void);                // and it is in the corner (or on its way there)
void live_tv_leave(void);                 // the page is left: the corner, or the end of it
void live_tv_back(void);                  // from the corner to the whole screen
int  live_tv_asked_page(void);            // 1 once: the picture is whole again, show the page
void live_tv_end(void);                   // Back on the corner: it goes
void live_tv_let_go(void);                // at once
void live_tv_over(Uint32 now);            // draws the corner, over the page that is up
void live_tv_closing_draw(void);          // and, under the top bar, the picture that page closes over
void live_tv_corner_cover(int yes, int focused, int top);
int  live_tv_corner_event(const SDL_Event *e);   // CH+ and CH-
void live_tv_hidden(int yes);             // another app is in front

int  live_tv_note_event(const SDL_Event *e);     // the blue key on what the clock says
// "From the start" of what is on: 1 once, with the title to look for.
int  live_tv_asked_title(char *title, unsigned size, int *year, int *season, int *episode, int *film);

void live_tv_ready(int channels);          // so many were just added: the clock says it
void live_tv_tell(const char *title, const char *line);   // the clock says it for a moment
void live_tv_sort(void);                  // from Settings: the page comes up with the favorites, ready to be moved
void live_tv_switched(void);              // the setting, or the profile, changed
int  live_tv_busy(void);                  // something still loads or moves (the walks wait)
const char *live_tv_says(void);           // one line for the walks: mode, channel, state
#endif
