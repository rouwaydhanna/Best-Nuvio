#include "sleep.h"
#include "lang.h"
#include <stdio.h>

// The cycle OK walks through on the Playback panel row. 0 = off; -1 = end of
// episode. Short list on purpose: a sleep timer is set half asleep.
static const int OPTIONS[] = { 0, 15, 30, 45, 60, 90, -1 };
#define N_OPTIONS ((int)(sizeof OPTIONS / sizeof OPTIONS[0]))

static int    mode;          // index into OPCOES
static Uint32 endEm;         // SDL tick when the minutes run out
static int    autoFollowed;  // episodes started by the countdown, no key since

void sleep_key(void) { autoFollowed = 0; }

void sleep_cycle(Uint32 now) {
  mode = (mode + 1) % N_OPTIONS;
  endEm = OPTIONS[mode] > 0 ? now + (Uint32)OPTIONS[mode] * 60000u : 0;
  if (OPTIONS[mode] > 0 && !endEm) endEm = 1;
}

const char *sleep_label(Uint32 now) {
  static char b[96];
  int m = OPTIONS[mode];
  if (m == 0) snprintf(b, sizeof b, "%s", i18n("Sleep timer: off"));
  else if (m < 0) snprintf(b, sizeof b, "%s", i18n("Sleep timer: end of episode"));
  else {
    int left2 = endEm > now ? (int)((endEm - now + 59999u) / 60000u) : 0;
    snprintf(b, sizeof b, i18n("Sleep timer: %d min (%d left)"), m, left2);
  }
  return b;
}

int sleep_on(void) { return OPTIONS[mode] != 0; }
int sleep_end_episode(void) { return OPTIONS[mode] < 0; }
void sleep_disable(void) { mode = 0; endEm = 0; }

int sleep_won(Uint32 now) {
  if (OPTIONS[mode] <= 0 || !endEm || (int)(now - endEm) < 0) return 0;
  sleep_disable();
  return 1;
}

void sleep_auto_advanced(void) { autoFollowed++; }
int  sleep_ask(void) { return autoFollowed >= SLEEP_AUTO_MAX; }
