// WHAT'S NEW IN 1.4.8 card — the live color preview (three package titles
// swapping color) and the version's changes in five short groups.
#ifndef NV_WHATSNEW148_H
#define NV_WHATSNEW148_H
#include <SDL2/SDL.h>

// Package art folder (the same as app_start): the preview uses background and logo
// of three of its titles, with no network.
void whatsnew148_dir(const char *dirArt);
void whatsnew148_first_turn(void);
int  whatsnew148_is_open(void);
void whatsnew148_event(const SDL_Event *e);
void whatsnew148_update(float dt, Uint32 now);
void whatsnew148_draw(Uint32 now);
void whatsnew148_open(void);

// What the card asked for on closing, only once: the caller opens the screen.
#define N148_ASKED_NOTHING        0
#define N148_ASKED_COLOR         1   // Settings, on the "Cor de destaque" line
#define N148_ASKED_SPEED  2   // Diagnostic, straight to the speed test
int  whatsnew148_request(void);

// For testing: 1 when the palettes of the three titles have already arrived.
int  whatsnew148_preview_ready(void);

#endif
