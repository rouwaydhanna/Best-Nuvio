// A FILM THAT KEEPS STOPPING TO LOAD is too heavy for the way from its server to the TV,
// and one that never does is not. Both are worth knowing the next time a source is picked.
//
// Roro's C4 (2026-12-26): a 77 GB Groundhog Day, 102 Mbps, stopped for two to three seconds
// every ten, with never more than three seconds in store. The one stop after the start or a
// jump says nothing: every film has it.
//
// Pure: the caller says what it sees in every frame.
#ifndef NV_STALL_WATCH_H
#define NV_STALL_WATCH_H

#define STALL_TIMES     3         // this many stops
#define STALL_WITHIN_MS 150000u   // within this
#define STALL_SMOOTH_MS 600000u   // and this long without one is a film that plays well
enum { STALL_NOTHING = 0, STALL_TOO_OFTEN = 1, STALL_SMOOTH = 2 };

typedef struct {
  unsigned at[STALL_TIMES];   // when the last stops began
  int      n, stopped, told;
  unsigned smooth, before;    // played without a stop, and when that was last counted
} StallWatch;

// A new source: nothing seen yet.
void stall_reset(StallWatch *w);
// `settled` = the film is meant to be moving, and the start or a jump is well behind it.
// `loading` = it stands still to load. STALL_TOO_OFTEN and STALL_SMOOTH are said once.
int  stall_step(StallWatch *w, unsigned now, int settled, int loading);
#endif
