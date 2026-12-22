// IS THIS TITLE OUT, and since when? For the Library: the "Recently released"
// order and hiding what has not been released yet (Roro, 2026-12-22).
//
// No request of its own. It reads, in this order:
//   1. the Schedule's records (schedule.h): a show's last aired episode, a
//      movie's latest release day (theaters or streaming, whichever came last);
//   2. the release day Trakt sends with the watchlist;
//   3. the year in the catalog.
// A movie in theaters IS released. When nothing is known the answer is
// REL_UNKNOWN, and the title must stay visible: hiding it would be a guess.
#ifndef NV_RELEASE_H
#define NV_RELEASE_H

typedef enum { REL_UNKNOWN = 0, REL_OUT, REL_COMING } RelState;

// `day` receives the latest day something came out: "2026-12-20", only the year
// ("2019") when that is all there is, or "" (coming, or unknown). MAIN THREAD.
RelState release_of(const char *id, const char *meta, char day[12]);

// The rule alone, for tests. Dates are ISO or "". `production`: the Schedule
// says it is still being made. `trakt`: 1 `traktDay` is good, -1 Trakt has the
// title and no date for it, 0 not known.
RelState release_rule(const char *today, const char *last, const char *next,
                      int production, int trakt, const char *traktDay, int year,
                      char day[12]);
#endif
