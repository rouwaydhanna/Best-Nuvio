#include "milestone.h"
#include <stdio.h>
#include <pthread.h>
#include <time.h>

// OWN CLOCK, and not SDL_GetTicks.
//
// MEASURED, with a stack trace: `montar` -> `marco` -> `SDL_GetTicks_REAL` ->
// jump to 0x0, EXC_BAD_ACCESS. SDL resolves functions through a dynamic table
// filled in at SDL_Init, and the tests that bring up the whole app
// (tests/account_logout.c and company) never initialize SDL — there is no video.
// As long as only the main thread stamped marks, nobody noticed; as soon as a background
// thread (discovery) reached a mark before the end of the process, the test
// started failing about once in twenty, AFTER it had already printed "TUDO
// APAGADO". A test that passes and then segfaults is worse than one that fails: there is no
// way to know whether what it asserted holds.
//
// clock_gettime(CLOCK_MONOTONIC) depends on no initialization, and is
// monotonic like SDL_GetTicks is, and exists both on macOS and on the TV. As a
// bonus this module's only SDL dependency goes away.
static unsigned long long t0;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static unsigned long long nowMs(void) {
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0ULL;
  return (unsigned long long)ts.tv_sec * 1000ULL +
         (unsigned long long)(ts.tv_nsec / 1000000L);
}

void milestone_start(void) {
  FILE *f;
  t0 = nowMs();
  f = fopen("/tmp/nuvio-marcos.txt", "w");
  if (f) { fprintf(f, "ms\tevento\n"); fclose(f); }
}

void milestone(const char *name_str) {
  FILE *f;
  unsigned long long ms;
  if (!name_str) return;
  // The clock is safe across threads; what needs a lock is the file, so
  // two threads do not interleave half a line each.
  ms = nowMs() - t0;
  pthread_mutex_lock(&lock);
  f = fopen("/tmp/nuvio-marcos.txt", "a");
  if (f) { fprintf(f, "%llu\t%s\n", ms, name_str); fclose(f); }
  pthread_mutex_unlock(&lock);
  printf("[t] %llu %s\n", ms, name_str);
  fflush(stdout);
}
