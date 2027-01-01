// What is next for you (coming_up.h): the day and the hour it is on where you live, how long
// there is to wait, and how wide the pictures are.
#include "coming_up.h"
#include "layout.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static int bad;
static void same(const char *what, const char *got, const char *want) {
  if (strcmp(got, want)) { printf("FAIL %s: \"%s\", not \"%s\"\n", what, got, want); bad++; }
}
static AgItem on(const char *day, long long premiere) {
  AgItem it;
  memset(&it, 0, sizeof it);
  snprintf(it.dataNext, sizeof it.dataNext, "%s", day);
  it.premiere = premiere;
  return it;
}
static void waits(const char *day, long long premiere, const char *want) {
  Coming c;
  char w[48];
  memset(&c, 0, sizeof c);
  c.it = on(day, premiere);
  coming_day(&c.it, c.day, c.hour);
  coming_wait(&c, w, sizeof w);
  same(day, w, want);
}

int main(void) {
  char day[12], hour[8];
  AgItem it;
  float narrow, wide;
  int n;
  schedule_set_today("2027-01-10");       // a Sunday
  waits("2027-01-10", 0, "Tonight");
  waits("2027-01-11", 0, "Tomorrow");
  waits("2027-01-12", 0, "2 days");
  waits("2027-01-23", 0, "13 days");
  waits("2027-01-24", 0, "2 weeks");
  waits("2027-02-21", 0, "6 weeks");
  waits("2027-03-07", 0, "2 months");
  waits("2027-12-10", 0, "11 months");
  waits("2027-01-09", 0, "");             // it is over
  waits("", 0, "");
  // 21:00 in New York on Sunday is 03:00 on Monday in Stockholm.
  it = on("2027-01-10", 1799632800LL);
  coming_day(&it, day, hour);
  same("day of an American show", day, "2027-01-11");
  same("its hour", hour, "03:00");
  waits("2027-01-10", 1799632800LL, "Tomorrow");
  waits("2027-01-10", 1799571600LL, "Today");     // 10:00 here: not tonight
  // The instant of another episode says nothing about this one.
  it = on("2027-01-17", 1799632800LL);
  coming_day(&it, day, hour);
  same("another episode's instant", day, "2027-01-17");
  same("no hour then", hour, "");
  { Coming c;
    char w[48];
    memset(&c, 0, sizeof c);
    snprintf(c.day, sizeof c.day, "2027-01-10");
    c.it.movie = 1;
    coming_wait(&c, w, sizeof w); same("a film is out all day", w, "Today");
    c.it.movie = 0; c.out = 1; snprintf(c.hour, sizeof c.hour, "21:00");
    coming_wait(&c, w, sizeof w); same("an episode that is out", w, "Today"); }
  // They fill the screen up to five, or four next to what was watched; more pass by, the one
  // in focus still wide.
  for (int past = 0; past < 2; past++)
    for (n = 1; n <= 12; n++) {
      float all;
      coming_widths(n, past, &narrow, &wide);
      all = wide + (float)(n - 1) * narrow + (past ? COMING_SLIM : 0);
      if (n <= 5 - past && fabsf(all - NV_SCREEN_W) > .5f) { printf("FAIL %d leave a gap\n", n); bad++; }
      if (n > 5 - past && all <= NV_SCREEN_W) { printf("FAIL %d leave a gap\n", n); bad++; }
      if (wide < 900) { printf("FAIL %d: too narrow to read\n", n); bad++; }
    }
  if (!bad) puts("coming_up: all fine");
  return bad != 0;
}
