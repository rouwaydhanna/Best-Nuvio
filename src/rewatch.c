#include "rewatch.h"
#include "js.h"
#include <stdio.h>
#include <string.h>

typedef struct { int s, e; long long ms; } Seen;

static int after(int s, int e, const Seen *x) { return s > x->s || (s == x->s && e > x->e); }

// When this episode was watched last: 0 = never.
static long long seenMs(const char *ep, const char *end) {
  char v[8] = "", q[40] = "";
  if (!js_raw(ep, end, "completed", v, sizeof v) || strcmp(v, "true")) return 0;
  js_text(ep, end, "last_watched_at", q, sizeof q);
  return q[0] ? js_ms_iso(q) : 1;
}

int rewatch_next(const char *body, int plays, long long nowMs, int *season, int *episode) {
  Seen last = { 0, 0, 0 }, next = { 0, 0, 0 };
  int found = 0, seen = 0;
  if (!body) return 0;
  const char *end = js_end(body);
  // First the episode watched last, then the one that follows it. Of several with the same
  // time (a season marked at once) the last one counts.
  for (int pass = 0; pass < 2; pass++) {
    for (const char *sp = js_array(body, end, "seasons"); sp; sp = js_next(js_end(sp))) {
      const char *sf = js_end(sp);
      int s = (int)js_num(sp, sf, "number", -1);
      if (s < 1) continue;
      for (const char *ep = js_array(sp, sf, "episodes"); ep; ep = js_next(js_end(ep))) {
        const char *ef = js_end(ep);
        int e = (int)js_num(ep, ef, "number", -1);
        long long ms = seenMs(ep, ef);
        if (e < 1) continue;
        if (pass == 0) {
          if (ms <= 0) continue;
          seen++;
          if (ms > last.ms || (ms == last.ms && after(s, e, &last))) last = (Seen){ s, e, ms };
        } else if (after(s, e, &last) && (!found || !after(s, e, &next))) {
          next = (Seen){ s, e, ms }; found = 1;
        }
      }
    }
    if (last.ms <= 1) return 0;
  }
  // The next one was seen before: earlier than this one, and not because this one had been
  // left out the first time (then every episode has been played once).
  if (!found || next.ms <= 0 || next.ms >= last.ms || plays <= seen) return 0;
  if (nowMs - last.ms > REWATCH_MS) return 0;
  *season = next.s; *episode = next.e;
  return 1;
}
