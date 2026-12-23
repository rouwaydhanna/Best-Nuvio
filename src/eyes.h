// THE EYES IN DAILY USE (Roro, 2026-12-23: "it would be nice to see more of the
// design (the eyes) during regular use of the app"). The two eclipses of the icon
// and of the opening (opening.c), alive in the app:
//
//   beside the menu     they watch what is selected, glance at the bell when
//                       something comes in, and get sleepy without the remote
//   edge of light       the frame of the card in focus is lit from one side, like
//                       the eyes, and the light swings when the focus moves
//   quiet moments       while a film opens, where a page has nothing to show, on
//                       "Still watching?"
//   night clock         a screensaver choice: hours on one eye, minutes on the other
//
// Settings > Appearance > Roroflix eyes says how much of it. Never over a film that
// is playing. The drawing itself is in gfx.c (gfx_eclipse_*); the mock-up they come
// from: /mnt/project-files/roroflix/eyes-page.
#ifndef NV_EYES_H
#define NV_EYES_H
#include <SDL.h>
#include "gfx.h"

void eyes_key(int key);          // every key press, whoever gets it (main.c)
void eyes_step(Uint32 now);      // once per frame, before anything is drawn (app.c)

int   eyes_quiet(void);          // 1 = the quiet moments are on
// The menu's words move this far to the right to make room (eases in and out).
float eyes_menu_room(void);
// x = left edge, cy = middle, news = how many notices are new (the bell is to the right).
void  eyes_menu_draw(float x, float cy, int news);
// What the person is on, when it is not a card (a menu word, a button).
void  eyes_watch(float x, float y);

// THE FRAME OF A CARD IN FOCUS, drawn before or after the card: it only paints
// outside of it. f = focus 0..1. 0 comes back when this look is off, and then the
// caller draws the frame it always had.
int   eyes_card(GfxRect card, float radius, float f, float a);

// The quiet ones. Each keeps its own state and starts over when it was away.
// Opening a film: progress 0..1 opens the lids, ready = about to start.
void  eyes_waiting(float cx, float cy, float r, float a, float progress, int ready, Uint32 now);
// Nothing here: they look at (lookX, lookY), -1..1, then at you, and shrug.
void  eyes_nothing(float cx, float cy, float r, float a, float lookX, float lookY, Uint32 now);
// "Still watching?": tired. sleep 0..1 closes them for good; awake = OK was pressed.
void  eyes_tired(float cx, float cy, float r, float a, float sleep, int awake, Uint32 now);
// Two clock hands. move 0..1 shuts the eyes while the clock changes place.
void  eyes_clock(float cx, float cy, float a, float move, Uint32 now);

#endif
