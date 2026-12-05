#include "legsync.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static void perto(double a, double b) { assert(fabs(a-b) < .002); }

int main(void) {
  LegSync s = {0};
  int atraso = 0;
  // 25 fps subtitle on a 24 fps video: the second line corrects the drift.
  assert(legsync_marcar(&s, 60, 62.5, &atraso) == 1);
  assert(atraso == 2500);
  perto(legsync_tempo(&s, 660, atraso), 662.5);
  assert(legsync_marcar(&s, 660, 687.5, &atraso) == 2);
  perto(legsync_tempo(&s, 360, atraso), 375.0);
  perto(legsync_tempo(&s, 960, atraso), 1000.0);
  // A cut/segment from another edition is anchored locally, without shifting the
  // whole start. Changing the manual delay still translates the whole track.
  assert(legsync_marcar(&s, 1260, 1322.5, &atraso) == 2);
  perto(legsync_tempo(&s, 60, atraso), 62.5);
  perto(legsync_tempo(&s, 960, atraso), 1005.0);
  perto(legsync_tempo(&s, 960, atraso+100), 1005.1);
  // An unlikely pairing does not contaminate the rest of the episode.
  assert(legsync_marcar(&s, 1600, 1900, &atraso) == 0);
  perto(legsync_tempo(&s, 960, atraso), 1005.0);
  legsync_limpar(&s);
  // More than three minutes of drift at the end of a movie is still a valid
  // second point: only the INITIAL delay is capped at three minutes.
  assert(legsync_marcar(&s, 60, 62.5, &atraso) == 1);
  assert(legsync_marcar(&s, 5400, 5625, &atraso) == 2);
  perto(legsync_tempo(&s, 5400, atraso), 5625.0);
  legsync_limpar(&s);
  perto(legsync_tempo(&s, 960, 0), 960.0);
  puts("legsync: ok");
  return 0;
}
