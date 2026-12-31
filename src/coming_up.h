// WHAT IS NEXT FOR YOU (2.22): the Schedule in the 2.0 look. Only what is coming, tonight
// or in six weeks, side by side as tall pictures. The one in focus is wide and says what it
// is and how long there is to wait; the fewer there are, the wider they all are. What has no
// day yet shares the last one, as posters.
//
// The titles are schedule.h's, and so is the focus: an index of schedule_list(), kept by
// schedule_ui.c, which also has the keys, the reminders and the menu. The older looks keep
// the list drawn there.
#ifndef NV_COMING_UP_H
#define NV_COMING_UP_H
#include <SDL2/SDL.h>
#include "schedule.h"

int  coming_on(void);
void coming_start(void);
// Left, Right, Up or Down from `focus`: where it lands, -1 = up and out of the pictures.
int  coming_move(int focus, SDL_Keycode k);
int  coming_first(void);                    // the title on the left, -1 = there is none
// OK on this title turns its reminder on and off; on the others it opens it.
int  coming_reminds(const AgItem *it);
// The clock says the reminder was turned on or off.
void coming_said(const AgItem *it, int on);
void coming_update(float dt, Uint32 now, int focus);
void coming_draw(Uint32 now, int focus, void (*point)(int i, int b));
// The picture of the title in focus, for the page's color. "" = none.
const char *coming_art(int focus);

// Pure, for the test.
// The day it is on where you live: a show from America is often on after midnight.
// `hour` (may be NULL) gets "21:00", "" when only the day is known.
void coming_day(const AgItem *it, char day[12], char hour[8]);
// "Tonight", "Tomorrow", "3 days", "6 weeks", "2 months".
void coming_wait(const AgItem *it, char *dst, size_t size);
// How wide one that is not in focus is, and the one that is, for so many.
void coming_widths(int n, float *narrow, float *wide);
#endif
