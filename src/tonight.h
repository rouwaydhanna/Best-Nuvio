// THE "TONIGHT" ROW — one short row that answers "what can I watch now?"
//
// Part of 2.0 (Roro, 2026-12-22). It mixes what Home already knows and keeps in
// four different places: the titles left half way and the next episodes
// (Continue Watching), episodes that have just aired (schedule.c), saved movies
// that have just become available to stream (arrival.c) and, when that is not
// much, the last titles saved. Each card says in two or three words why it is
// there.
//
// ONLY WHAT CAN BE WATCHED (Roro, 2026-12-30: Dune: Part Three was in it, still in cinemas
// and without a source). A saved title, or a movie said to be out, gets in once the add-ons
// have sources for it (avail_watchable). Until that is known it waits outside, so that no
// card appears only to vanish. What the person has already started stays whatever they say.
//
// Nothing here goes to the network: it only reads what those modules have, and names the
// titles it needs an answer about (tonight_wanted).
#ifndef NV_TONIGHT_H
#define NV_TONIGHT_H

#include <stddef.h>
#include "catalog.h"

#define TONIGHT_MAX 10        // cards in the row
#define TONIGHT_CW_MAX 5      // of those, how many may come from Continue Watching
#define TONIGHT_FILL 7        // saved titles only complete the row up to here

typedef enum {
  TN_NONE = 0,
  TN_LEFT,       // started: "31 min left"
  TN_NEXT,       // the next episode, already aired: "Next: E6"
  TN_NEW,        // an episode that aired in the last days: "New today"
  TN_STREAM,     // a saved movie that can now be streamed
  TN_SAVED       // saved, fills the row
} TonightWhy;

typedef struct {
  int  idx;            // catalog index
  int  why;            // TonightWhy
  char text[48];       // the caption, already translated
} TonightPick;

// MAIN THREAD. `cw` are catalog indices in the order of Continue Watching and
// `resume` the title the person has just left (-1 = none), which goes first.
// Returns how many picks went into `out` (up to `max`).
int tonight_build(const int *cw, int nCw, int resume, TonightPick *out, int max);

// The titles whose sources decide what is in the row, as catalog indices, most needed
// first; -1 = no more. Home has them looked up along with its cards (available.h).
int tonight_wanted(int i);

// Changes when the row may have changed for a reason the catalog doesn't know
// about (an episode was watched, a movie arrived, the day turned). Cheap: it is
// only recomputed every second or so.
unsigned tonight_signature(void);

// --- pure pieces (tests/tonight.sh) -----------------------------------------
// The order of the row: the first of each kind, then the second of each… `n[0]`
// from Continue Watching, `n[1]` new episodes, `n[2]` now streaming. Writes
// kind * 100 + position into `out` and returns how many.
int tonight_mix(const int n[3], int max, int *out);
// Caption of a title left half way: "31 min left", "1h 5min left"…
void tonight_text_left(int minutes, char *dst, size_t size);
// "tt123:2:5" and "tt123" are the same title.
int tonight_same(const char *a, const char *b);

#endif
