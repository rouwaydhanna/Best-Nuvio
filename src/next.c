#include "next.h"
#include <stdio.h>
#include <string.h>

// The catalog's episode list is SINGLE and covers all seasons, in order — which
// is why "next" is simply the following index, and why the end of one season
// falls into the start of the other with no special case.
//
// The web guarantees this order in normalizeEpisodeEntries (homeScreen.js:1571),
// which also THROWS AWAY whatever has season 0: a special doesn't enter the
// count and is never offered as next. Here the list can't be reordered (it
// comes const from the catalog), so the order is taken as given and only the
// discarding of the special is repeated, on each sweep.
static int valid(const CatEp *e) {
  return e && e->season > 0 && e->episode2 > 0;
}

int next_anchor_absolute(const CatEp *eps, int n, int season, int episode2) {
  int i, pos = 0;
  // Absolute numbering always arrives as season 1: it is the tracker's single
  // season that was left without a mapping. Any other is a normal reading.
  if (!eps || n <= 0 || season != 1 || episode2 <= 0) return -1;
  for (i = 0; i < n; i++) {
    if (!valid(&eps[i])) continue;
    if (++pos == episode2) return i;
  }
  return -1;
}

int next_anchor(const CatEp *eps, int n, int season, int episode2,
                int absoluteSimkl) {
  int i;
  if (!eps || n <= 0) return -1;
  if (season > 0 && episode2 > 0)
    for (i = 0; i < n; i++)
      if (valid(&eps[i]) && eps[i].season == season &&
          eps[i].episode2 == episode2) return i;
  // Only after the pair fails, and only when the caller ASSERTS that the
  // numbering is absolute. Reinterpreting on our own would turn S2E3 of a
  // normal series into the third episode of the whole series.
  if (absoluteSimkl) return next_anchor_absolute(eps, n, season, episode2);
  return -1;
}

// Days since 1970-01-01 by the civil calendar, without going through mktime:
// mktime interprets in the TV's timezone, and Cinemeta's release date is UTC.
// A one-day error near the edge of the 60-day window changes nothing, but the
// LG's timezone has come out wrong on a test device before, and then the error
// would be hours or a whole day depending on the device — a different result
// per TV.
static long long daysCivil(int a, int m, int d) {
  long long y = a - (m <= 2), was, aoe, doy, doe;
  was = (y >= 0 ? y : y - 399) / 400;
  aoe = y - was * 400;
  doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  doe = aoe * 365 + aoe / 4 - aoe / 100 + doy;
  return was * 146097 + doe - 719468;
}

long long next_data_ms(const char *data) {
  static const char *MONTH[12] = {
    "janeiro", "fevereiro", "mar\xc3\xa7o", "abril", "maio", "junho",
    "julho", "agosto", "setembro", "outubro", "novembro", "dezembro"
  };
  int a = 0, m = 0, d = 0, i;
  char name_str[24];
  if (!data || !data[0]) return NEXT_NO_DATA;
  // ISO, from the case where the date passed straight through unformatted.
  if (sscanf(data, "%4d-%2d-%2d", &a, &m, &d) == 3 && data[4] == '-') {
    if (m < 1 || m > 12 || d < 1 || d > 31) return NEXT_NO_DATA;
    return daysCivil(a, m, d) * 86400000LL;
  }
  // In long form, as desc_data_long writes it: "27 de janeiro de 2023".
  if (sscanf(data, "%d de %23s de %d", &d, name_str, &a) != 3) return NEXT_NO_DATA;
  for (i = 0; i < 12; i++) if (!strcmp(name_str, MONTH[i])) m = i + 1;
  // Only the year ("2026", what's left of a short ISO) lands here and comes out
  // as no date: an unknown month doesn't become a guessed January 1st.
  if (!m || d < 1 || d > 31) return NEXT_NO_DATA;
  return daysCivil(a, m, d) * 86400000LL;
}

int next_show_not_paired(long long seededEmMs, long long releaseMs,
                                 long long nowMs) {
  long long dist;
  if (releaseMs == NEXT_NO_DATA) return 0;    // parseReleaseEpochMs == null
  if (releaseMs <= seededEmMs) return 0;      // already existed when it stopped
  dist = releaseMs - nowMs;
  if (dist < 0) dist = -dist;
  return dist <= NEXT_WINDOW_WHATSNEW_MS;
}

int next_to_item(const CatItem *ci, const CatEp *eps, int n,
                   long long nowMs, NextSuggestion *out2) {
  int anchor, i;
  if (!ci || !out2) return 0;
  if (strcmp(ci->kind, "series")) return 0;
  if (ci->season <= 0 || ci->episode2 <= 0) return 0;
  // Seeded episode still in progress: the card itself already offers the right
  // thing. "Next" only exists after the previous one has finished.
  if (ci->progress < NEXT_DONE) return 0;
  // Without an episode list there is nothing to sweep. It really happens: the
  // catalog only receives the episodes when the title is OPENED (app.c:510), and
  // the home won't go fetch them just to decorate a card — it would be a
  // network round trip per row item, exactly the cost this port spent months
  // tearing down.
  if (!eps || n <= 0) return 0;

  // No "Simkl absolute numbering" signal on native: the item comes from
  // Trakt's /sync/playback, which already delivers season and episode in the
  // addons' numbering. So 0 — never reinterpret.
  anchor = next_anchor(eps, n, ci->season, ci->episode2, 0);
  if (anchor < 0) return 0;

  for (i = anchor + 1; i < n; i++) {
    if (!valid(&eps[i])) continue;
    // An untracked series is the only case native knows (see the header): with no
    // readable date, or outside the news window, it shows nothing.
    if (!next_show_not_paired(0, next_data_ms(eps[i].data), nowMs))
      return 0;
    out2->season = eps[i].season;
    out2->episode2  = eps[i].episode2;
    snprintf(out2->name_str, sizeof out2->name_str, "%s", eps[i].name_str);
    snprintf(out2->data, sizeof out2->data, "%s", eps[i].data);
    return 1;
  }
  // The list ended: the last season finished and there is no next.
  return 0;
}
