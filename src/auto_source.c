#include "auto_source.h"
#include <stddef.h>

static int inQueue(const int *queue, int n, int i) {
  int j;
  for (j = 0; j < n; j++) if (queue[j] == i) return 1;
  return 0;
}

int auto_source_queue(int mode, int total, int preferred, const long *points,
                   const unsigned char *aboveCeiling, const unsigned char *deleted,
                   int max, int *queue) {
  int n = 0;
  if (!queue || max < 1 || total < 1) return 0;

  // THE PREFERRED ONE GOES FIRST in both modes: it is the source the person chose
  // by hand for this title (issues #56 and #57). It is still ONE candidate — in
  // FIRST mode it is the only one checked, and no other is touched.
  if (preferred >= 0 && preferred < total && !(deleted && deleted[preferred]))
    queue[n++] = preferred;

  if (mode == AUTO_SOURCE_FIRST) {
    // Addon order, with those within the ceiling before those outside. The ceiling is
    // a preference, not a filter (see fitsNoCeiling in streams.c): a list of only
    // 4K with a 1080p ceiling still plays.
    int step, i;
    for (step = 0; step < 2 && n < max; step++)
      for (i = 0; i < total && n < max; i++) {
        int above = aboveCeiling && aboveCeiling[i];
        if ((step == 0) == above) continue;
        if ((deleted && deleted[i]) || inQueue(queue, n, i)) continue;
        queue[n++] = i;
      }
    return n;
  }

  // BEST: those with the highest score, in order — the same order the earlier serial
  // loop went through. `>` and not `>=`: on a tie the first of the list stays.
  while (n < max) {
    int best = -1, i;
    long bigger = 0;
    for (i = 0; i < total; i++) {
      long p;
      if ((deleted && deleted[i]) || inQueue(queue, n, i)) continue;
      p = points ? points[i] : 0;
      if (best < 0 || p > bigger) { best = i; bigger = p; }
    }
    if (best < 0) break;
    queue[n++] = best;
  }
  return n;
}

int auto_source_attempts(int mode, int requested) {
  if (mode == AUTO_SOURCE_FIRST) return 1;
  return requested < 1 ? 1 : requested;
}

int auto_source_first(const int *queue, int n, SourceVerify verify,
                       SourceFailed failed, void *u, int *played) {
  int q, account = 0, chosen = -1;
  if (queue && verify)
    for (q = 0; q < n; q++) {
      account++;
      if (verify(queue[q], u)) { chosen = queue[q]; break; }
      if (failed) failed(queue[q], u);
    }
  if (played) *played = account;
  return chosen;
}
