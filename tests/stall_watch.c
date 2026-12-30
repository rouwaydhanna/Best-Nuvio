// A film that keeps stopping to load (src/stall_watch.c).
#include "../src/stall_watch.h"
#include <stdio.h>

static int failures;
static StallWatch w;
static unsigned now;
static void check(int got, int want, const char *what) {
  printf("  %-66s %s\n", what, got == want ? "ok" : "FAILED");
  if (got != want) { failures++; printf("    got %d, wanted %d\n", got, want); }
}
// `ms` of film in frames of 50; what was said, or'd together.
static int run(unsigned ms, int settled, int loading) {
  int r = 0;
  for (unsigned t = 0; t < ms; t += 50) { now += 50; r |= stall_step(&w, now, settled, loading); }
  return r;
}
int main(void) {
  int r;
  // Groundhog Day at 102 Mbps on Roro's C4, from the log: the start, then stops at 2391.3,
  // 2403.2 and on like that.
  stall_reset(&w); now = 2374600;
  r = run(4400, 0, 0) | run(3600, 0, 1) | run(4400, 0, 0);
  check(r, 0, "loading at the start says nothing");
  r = run(4300, 1, 0) | run(2500, 1, 1) | run(9400, 1, 0) | run(2100, 1, 1) | run(9000, 1, 0);
  check(r, 0, "two stops: wait and see");
  check(run(2000, 1, 1), STALL_TOO_OFTEN, "the third one within half a minute: too heavy");
  check(run(9000, 1, 0) | run(2000, 1, 1), 0, "said once");
  stall_reset(&w);
  r = 0;
  for (int i = 0; i < 6; i++) r |= run(100000, 1, 0) | run(3000, 1, 1);
  check(r, 0, "a stop every minute and a half: a slow moment, no more");
  stall_reset(&w);
  r = 0;
  for (int i = 0; i < 5; i++) r |= run(3000, 0, 1) | run(20000, 1, 0);
  check(r, 0, "loading after each jump says nothing");
  stall_reset(&w);
  check(run(599000, 1, 0), 0, "nearly ten minutes");
  check(run(2000, 1, 0), STALL_SMOOTH, "ten minutes without a stop: it plays well");
  check(run(700000, 1, 0), 0, "said once");
  stall_reset(&w);
  run(300000, 1, 0); run(3000, 1, 1);
  check(run(599000, 1, 0), 0, "a stop starts the ten minutes again");
  stall_reset(&w);
  run(1000, 1, 0); now += 900000;
  check(run(1000, 1, 0), 0, "an app that slept did not play");
  printf(failures ? "%d FAILED\n" : "stall_watch: ok\n", failures);
  return failures != 0;
}
