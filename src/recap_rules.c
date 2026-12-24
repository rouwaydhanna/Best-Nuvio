// The rules of "Where were we?". See recap_rules.h.
#include "recap_rules.h"
#include "js.h"
#include <stdio.h>
#include <string.h>

#define DAY 86400000LL
// Less than this of an episode is not worth telling: the one before it is.
#define GOOD_PART_SEC 600.0
#define GOOD_PART     0.25
#define OVER          0.90      // and from here on it is as good as finished

int recap_due(long long last, long long now, int setting) {
  static const int DAYS[] = { 0, 7, 14, 30 };
  if (setting <= RECAP_OFF || setting > RECAP_MONTH || last <= 0) return 0;
  return now - last >= DAYS[setting] * DAY;
}

static int before(RecapEp a, RecapEp b) {
  return a.season < b.season || (a.season == b.season && a.episode < b.episode);
}
static int same(RecapEp a, RecapEp b) { return a.season == b.season && a.episode == b.episode; }

int recap_pick(const RecapEp *list, int n, RecapEp target, RecapEp last,
               double resume, double dur, RecapEp *out) {
  RecapEp prev = { 0, 0 };
  int hasTarget = 0, hasLast = 0;
  if (target.season < 1 || target.episode < 1) return RECAP_NONE;
  if (dur > 0 && resume > dur * OVER) resume = 0;
  for (int i = 0; i < n; i++) {
    if (list[i].season < 1 || list[i].episode < 1) continue;
    if (same(list[i], target)) hasTarget = 1;
    if (last.season > 0 && same(list[i], last)) hasLast = 1;
    if (before(list[i], target) && (!prev.season || before(prev, list[i]))) prev = list[i];
  }
  if (hasTarget && (resume >= GOOD_PART_SEC || (dur > 0 && resume >= dur * GOOD_PART))) {
    *out = target;
    return RECAP_STOPPED;
  }
  if (hasLast) {
    if (before(last, target)) { *out = last; return RECAP_LAST; }
    // Further on than what plays now, or this very one seen to the end: they are going
    // back on purpose.
    if (!same(last, target) || resume == 0) return RECAP_NONE;
  }
  if (!prev.season) return RECAP_NONE;
  *out = prev;
  return RECAP_LAST;
}

int recap_ago(long long last, long long now, int *many) {
  int days = (int)((now - last) / DAY);
  if (days < 0) days = 0;
  if (days < 14) { *many = days; return RECAP_AGO_DAYS; }
  if (days < 60) { *many = days / 7; return RECAP_AGO_WEEKS; }
  if (days < 365) { *many = days / 30; return RECAP_AGO_MONTHS; }
  *many = days / 365;
  return *many < 2 ? RECAP_AGO_YEAR : RECAP_AGO_YEARS;
}

unsigned recap_read_ms(const char *text) {
  unsigned letters = 0;
  // Letters and not bytes: an accent is two of those, a Japanese sign three.
  for (const char *p = text ? text : ""; *p; p++) letters += ((unsigned char)*p & 0xC0) != 0x80;
  unsigned ms = 6000u + letters * 45u;
  return ms < 9000u ? 9000u : ms > 24000u ? 24000u : ms;
}

int recap_stills(const char *json, const char *thumb, char out[][64], int max) {
  int n = 0;
  // The first ones are the ones people voted for. One alone says little.
  for (const char *p = json ? js_array(json, NULL, "stills") : NULL; p && n < max; p = js_next(js_end(p))) {
    char f[64] = "";
    if (!js_text(p, js_end(p), "file_path", f, sizeof f) || f[0] != '/') continue;
    if (!thumb || !strstr(thumb, f)) snprintf(out[n++], sizeof out[0], "%.63s", f);
  }
  return n < 2 ? 0 : n;
}
