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

int auto_source_well_seeded(int seeders, int top) {
  if ((long)seeders * 2 >= top) return 1;
  return seeders >= AUTO_SOURCE_SEEDS_PLENTY && (long)seeders * 4 >= top;
}

void auto_source_seeds(int total, const int *group2, const int *seeders, long *points) {
  int i, j;
  if (!group2 || !seeders || !points) return;
  for (i = 0; i < total; i++) {
    int top = 0, found = 0;
    long floor_ = 0;
    if (group2[i] < 0) continue;
    for (j = 0; j < total; j++)
      if (group2[j] == group2[i] && seeders[j] > top) top = seeders[j];
    if (auto_source_well_seeded(seeders[i], top)) continue;
    // The ORIGINAL scores decide the floor, so the order of this loop does not
    // matter: a source never lowered is the only kind that sets it.
    for (j = 0; j < total; j++)
      if (group2[j] == group2[i] && auto_source_well_seeded(seeders[j], top) &&
          (!found || points[j] < floor_)) { floor_ = points[j]; found = 1; }
    if (found && points[i] >= floor_) points[i] = floor_ - 1;
  }
}
