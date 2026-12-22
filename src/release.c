#include "release.h"
#include "schedule.h"
#include "trakt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

RelState release_rule(const char *today, const char *last, const char *next,
                      int production, int trakt, const char *traktDay, int year,
                      char day[12]) {
  int thisYear = atoi(today);
  day[0] = 0;
  // The record may be hours old: a "next" day that arrived is the latest one.
  if (next[0] && strcmp(next, today) <= 0)      snprintf(day, 12, "%s", next);
  else if (last[0] && strcmp(last, today) <= 0) snprintf(day, 12, "%s", last);
  if (day[0]) return REL_OUT;
  if (trakt > 0 && strcmp(traktDay, today) <= 0) {
    snprintf(day, 12, "%s", traktDay);
    return REL_OUT;
  }
  if (next[0] || production || trakt > 0) return REL_COMING;
  if (year > thisYear) return REL_COMING;
  if (year > 0 && year < thisYear) { snprintf(day, 12, "%d", year); return REL_OUT; }
  // Trakt knows the title and nobody has a date or a past year for it: announced.
  return trakt < 0 ? REL_COMING : REL_UNKNOWN;
}

// The first run of exactly four digits that reads as a year.
static int yearOf(const char *s) {
  while (s && *s) {
    size_t k = strspn(s, "0123456789");
    if (k == 4 && (*s == '1' || *s == '2')) return atoi(s);
    s += k ? k : 1;
  }
  return 0;
}

RelState release_of(const char *id, const char *meta, char day[12]) {
  const AgItem *it = schedule_log(id);
  char traktDay[12] = "", last[12] = "", next[12] = "";
  int trakt = trakt_watchlist_released(id, traktDay), production = 0;
  if (it) {
    snprintf(last, sizeof last, "%s", it->dataUlt);
    snprintf(next, sizeof next, "%s", it->dataNext);
    production = it->status == AG_PRODUCTION;
  }
  return release_rule(schedule_today(), last, next, production, trakt, traktDay,
                      yearOf(meta), day);
}
