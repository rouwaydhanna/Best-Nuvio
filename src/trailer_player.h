// THE TRAILER PLAYER (Roro, 2026-12-24: "a much simpler version of the player for
// trailer playing in fullscreen").
//
// A trailer that takes the whole screen gets one low line: whose it is, a thin bar with
// the player's eye on it, the time, and what the arrow does to the sound. It shows for a
// moment when the trailer comes on and after every key, stays while it is paused, and
// otherwise there is only the trailer.
//
//   OK pauses and plays, Left and Right move five seconds, Up and Down turn the sound on
//   and off, Back goes to the page it came from (that one belongs to the page).
//
// The trailer itself is trailer.c's. Home, Find, Yours and the title page each say whose
// trailer it is when they take it to the full screen (trailer_player_open), hand it the
// keys through trailer_event and draw it over the video (trailer_player_draw).
#ifndef NV_TRAILER_PLAYER_H
#define NV_TRAILER_PLAYER_H
#include "catalog.h"
#include <SDL2/SDL.h>

void trailer_player_open(const CatItem *c);          // may be NULL: no name then
int  trailer_player_key(const SDL_Event *e);         // from trailer_event; 1 = taken
void trailer_player_step(Uint32 now);                // from trailer_update, every frame
void trailer_player_draw(float a);                   // `a` = how much of the page is off the video
int  trailer_player_is_open(void);                   // 1 = its line is on the screen
#endif
