// WHAT IS NEXT FOR YOU: a row of Home as tall as the screen (2.24), in the place of the
// Schedule row. Only what has a day, tonight or in six weeks, side by side as tall pictures.
// The one in focus is wide and says what it is and how long there is to wait; the fewer
// there are, the wider they all are. What was watched lately is a slim one on the left that
// opens into small cards.
//
// The focus is Home's: a column of the row, what was watched first (the oldest on the left),
// then what is coming. home.c makes the list, has the keys and says when the row is on; this
// says what goes into it, draws it and moves it. What has no day yet is in Yours.
#ifndef NV_COMING_UP_H
#define NV_COMING_UP_H
#include <SDL2/SDL.h>
#include "gfx.h"
#include "schedule.h"

typedef struct {
  AgItem it;                // the title, and the episode this is about
  char day[12], hour[8];    // where you live; hour "" = only the day is known
  int  past;                // it was watched on `day`
  int  epB;                 // the last of several episodes of that day, 0 = one
  int  out;                 // an episode that came out today
  int  plays;               // and everything before it was watched: OK plays it
} Coming;
#define COMING_MAX 33       // the cards of a row of Home
#define COMING_SLIM 184.0f  // what was watched, folded

int  coming_on(void);       // three places in the top bar: no Schedule page
// What has a day, in the order it is on. The titles are schedule_list()'s.
int  coming_list(Coming *out, int max);
// Home's row: `past` of the `n` were watched. What was there before keeps its place.
void coming_set(const Coming *v, int n, int past);
const Coming *coming_at(int i);

// `on`: the row has the focus, on `focus`. Coming back to it, the words come in again.
void coming_update(float dt, Uint32 now, int focus, int on);
// `next` = the name of the row below and `kind` what is in it, "" = none. `row` is handed back to `point`.
// `down` = how far below its place it is, on its way in or out.
void coming_draw(Uint32 now, int focus, const char *next, const char *kind, int row, void (*point)(int row, int i), float down);
// The picture of the title in focus, for the page's color. "" = none.
const char *coming_art(int focus);
// The small card in focus and what is in it, for the menu that opens out of it. 0 = a tall
// picture has the focus.
int  coming_card(int focus, GfxRect *r, const char **art);

// Pure, for the test.
// The day it is on where you live: a show from America is often on after midnight.
// `hour` (may be NULL) gets "21:00", "" when only the day is known.
void coming_day(const AgItem *it, char day[12], char hour[8]);
// "Tonight", "Tomorrow", "3 days", "6 weeks", "2 months".
void coming_wait(const Coming *c, char *dst, size_t size);
// How wide one that is not in focus is, and the one that is, for so many. `past`: the slim
// one is there too.
void coming_widths(int n, int past, float *narrow, float *wide);
#endif
