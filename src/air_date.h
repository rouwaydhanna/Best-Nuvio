#ifndef NV_AIR_DATE_H
#define NV_AIR_DATE_H
#include "js.h"
#include <stdio.h>
#include <string.h>
#include <time.h>
// THE DAY AN EPISODE AIRED, from Cinemeta's `released`.
//
// `released` is no airing time: Cinemeta stamps a fixed hour per show. For American
// shows stamped 04:00Z to 06:59Z that hour is the end of the evening it aired on, so
// the first ten characters name the day AFTER: Harry Potter S1E1 aired on December 25
// and comes as 2026-12-26T04:00Z. Measured on 130 popular shows (2026-12-25) against
// TVmaze: about 2,775 of 2,870 such episodes are one day late. The other hours, and
// the other countries, are right as they come (99 in 100), and a move to a time zone
// would break them: Korean shows at 17:00Z, Sherlock at 21:00Z, others at 03:00Z.
//
// The few this gets wrong (Severance's second season) are put right by TMDB's
// air_date on the title page (desc_tmdb_enrich_season).
//
// In a header, with nothing to link: four modules read Cinemeta's episodes, and their
// tests link few files.

// Is the show in this /meta body (or `meta` object) American?
static inline int air_american(const char *body) {
  const char *m = body ? strstr(body, "\"meta\"") : NULL;
  char country[160] = "";
  m = m ? strchr(m, '{') : body;
  if (!m || *m != '{') return 0;
  js_text_root_em(m, js_end(m), "country", country, sizeof country);
  return strstr(country, "United States") != NULL || strstr(country, "USA") != NULL;
}

static inline int air_day_late(const char *released, int american) {
  return american && released && strlen(released) >= 13 && released[10] == 'T' &&
         released[11] == '0' && released[12] >= '4' && released[12] <= '6';
}

// "2026-12-25", or "" with no date.
static inline void air_day(const char *released, int american, char day[12]) {
  long long ms = air_day_late(released, american) ? js_ms_iso(released) : 0;
  time_t t = (time_t)(ms / 1000 - 86400);
  struct tm d;
  if (ms > 0 && gmtime_r(&t, &d)) strftime(day, 12, "%Y-%m-%d", &d);
  else snprintf(day, 12, "%.10s", released ? released : "");
}

// The moment it counts as aired. On a day put right, 08:00Z: the hour the streaming
// services release at (midnight in Los Angeles).
static inline long long air_ms(const char *released, int american) {
  char day[12], at[24];
  if (!air_day_late(released, american)) return js_ms_iso(released);
  air_day(released, american, day);
  snprintf(at, sizeof at, "%sT08:00:00Z", day);
  return js_ms_iso(at);
}
#endif
