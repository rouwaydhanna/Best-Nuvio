// See stall_watch.h.
#include "stall_watch.h"
#include <string.h>

void stall_reset(StallWatch *w) { memset(w, 0, sizeof *w); }

int stall_step(StallWatch *w, unsigned now, int settled, int loading) {
  unsigned passed = w->before ? now - w->before : 0;
  int began = loading && !w->stopped;
  w->before = now ? now : 1;
  w->stopped = loading;
  if (!settled) return STALL_NOTHING;
  if (began) {
    memmove(w->at, w->at + 1, sizeof w->at - sizeof w->at[0]);
    w->at[STALL_TIMES - 1] = now;
    if (w->n < STALL_TIMES) w->n++;
    w->smooth = 0;
    if (w->n == STALL_TIMES && now - w->at[0] <= STALL_WITHIN_MS && !(w->told & STALL_TOO_OFTEN)) {
      w->told |= STALL_TOO_OFTEN;
      return STALL_TOO_OFTEN;
    }
  }
  if (loading) return STALL_NOTHING;
  // A long gap is an app that slept, not a film that played.
  if (passed < 2000u) w->smooth += passed;
  if (w->smooth >= STALL_SMOOTH_MS && !w->told) { w->told |= STALL_SMOOTH; return STALL_SMOOTH; }
  return STALL_NOTHING;
}
