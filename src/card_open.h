// HOLD OK AND THE CARD OPENS (2.19): the lines of the poster menu (ctxmenu.c) come out of
// the card itself, which grows sideways while its row makes room. Each line is a word and
// how it stands now. A title without a card on screen (the spotlight, a list) gets the
// same card in the middle.
//
// The page says which card it is (card_open_from, right before ctx_open) and moves the
// rest of that row by card_open_shift().
#ifndef NV_CARD_OPEN_H
#define NV_CARD_OPEN_H
#include "catalog.h"
#include "gfx.h"

#define CARD_OPEN_W 560.0f       // what the lines take beside the poster

int   card_open_on(void);        // the 2.0 look; the others keep the box in the middle
// The card in focus as drawn, its picture and its corner in pixels.
void  card_open_from(GfxRect r, const char *art, float round_);
void  card_open_taken(void);     // the menu opened: with that card, or with none
// Pixels a card of the open one's row moves; `d` = its column minus the open one's.
float card_open_shift(int d);
float card_open_k(void);         // how far open, on a card of the page
void  card_open_step(float k);   // 0 closed .. 1 open, every frame

typedef struct {
  const char *name;              // "Library"
  const char *value, *was;       // "Saved", and what it said before
  float mix;                     // 1 = `value` all the way
  float at, a, f;                // place in lines, alpha, focus
  int   warn;                    // something went wrong
} CardLine;
// `target` gets each line's place, for the pointer (NULL = none)
void  card_open_draw(const CatItem *ci, const CardLine *v, int n, float lines, float k, int leaves,
                     void (*target)(int i, GfxRect r));
GfxRect card_open_rect(void);
#endif
