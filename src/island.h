// THE CLOCK SAYS IT (2.19.0). The capsule with the clock, the bell and Settings is where
// the app speaks from: it stretches to the left with the title's picture, says one thing,
// and folds back. Alerts and Undo use it, and the BLUE key (or CH+) always does what it
// offers. The list of alerts (alerts.c) opens out of the same capsule.
//
// Whoever has something to say calls island_want() every frame while it lasts; the most
// important one is shown. Keys stay with whoever said it. Only with the 2.0 top bar
// (Settings > Look > Three places): the older looks keep their own toast and pill.
#ifndef NV_ISLAND_H
#define NV_ISLAND_H
#include <SDL2/SDL.h>
#include "gfx.h"

enum { ISLAND_NOTHING, ISLAND_ALERT, ISLAND_LIVE, ISLAND_UNDO };   // the larger one goes first
typedef struct {
  int  kind;
  char key[96];             // another key = another note: the old words leave first
  char title[160], line[240];
  char act[48];             // what the blue key does, translated; "" = nothing
  char poster[512], art[512];
  const char *icon;         // without a poster
} IslandNote;

int   island_on(void);
void  island_want(const IslandNote *n);
int   island_wanted(void);                 // the kind that is up, or about to be
#define ISLAND_TALL 1036.0f
void  island_open(float height);           // the list: the capsule grows into a panel; 0 = back
void  island_rest(void);                   // at once the plain capsule again
void  island_update(float dt, Uint32 now); // after everybody had a chance to want
void  island_draw(Uint32 now);
GfxRect island_rect(void);                 // where the shape is now
float island_open_k(void);                 // how much the panel's content is there, 0..1
#endif
