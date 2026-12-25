// MOVIES ARRIVING ON STREAMING — the bell's "Now streaming" notices.
//
// Roro asked (2026-12-08) to be told not only when episodes air but also when a
// movie becomes available to stream, on any service. A movie in theaters is
// not something they can play at home; the day it can be is the day worth a
// notice.
//
// WHICH MOVIES: the ones on the list (CatItem.inList: local saved, Trakt
// watchlist, account library) that are not watched yet (progress < 90%).
//
// WHERE THE ANSWER COMES FROM: ONE TMDB request per movie, every 12 h,
//   /movie/<id>?append_to_response=release_dates,watch/providers
//   - release_dates type 4 = the digital release (rent, buy or stream): the
//     earliest in the region of the Discover tab (vitrine-regiao.txt) and the US,
//     elsewhere only when those have none. The same day as the title page's
//     reminder (schedule_digital_to_come) and the phone alert;
//   - watch/providers flatrate/free/ads for that region = on a subscription
//     or free service right now (JustWatch data).
//
// TWO EVENTS, each one a notice once (the id carries the date):
//   1. the digital release date passed within the last 14 days;
//   2. a later check finds the movie on a subscription/free service that an
//      earlier check did not (the day it was seen is stored), within 14 days.
// A movie that was already streaming the first time it was checked gives no
// notice: that is old news, not an arrival.
//
// State lives in NUVIO_DADOS/streaming-filmes.txt (not per profile: whether a
// movie is on Netflix doesn't depend on who is watching).
#ifndef NV_ARRIVAL_H
#define NV_ARRIVAL_H
#include <stddef.h>

#define CH_WINDOW_DAYS 14

typedef struct {
  char imdb[24];
  char title_text[160];
  char data[12];       // ISO day of the event
  char prov[64];       // subscription/free service, "" = rent/buy only or unknown
  int  digital;        // 1 = digital release event, 0 = arrived on a service
} ChEvent;

// MAIN THREAD. Rebuilds the list of tracked movies from the catalog and starts
// the background check of the ones never checked or older than 12 h. Does
// nothing without a TMDB key. Cheap to call: at most one thread runs.
void arrival_update(void);
// Saves the state when the thread changed it. MAIN THREAD, any frame.
void arrival_step(void);

// Events in the window for movies that are still tracked. Thread-safe.
int arrival_events(ChEvent *out2, int max);

// --- pure pieces (tests/arrival.sh) -----------------------------------------
// Reads a /movie/<id>?append_to_response=release_dates,watch/providers body.
// `digital` = earliest type-4 date of `region` and the US (else anywhere), "" when none.
// `flat` = 1 when the region lists flatrate/free/ads providers, else 0;
// `prov` = the first such provider's name. Returns 1 when the body is a movie.
int arrival_read_tmdb(const char *body_text, const char *region,
                     char *digital, size_t tDig, int *flat,
                     char *prov, size_t tProv);

// Test hook: swap the network GET (NULL restores it) and the state file.
void arrival_net_test(char *(*fn)(const char *url, int seconds,
                                    const char *const *cab, int *st));
// Test hook: run one check pass synchronously over these movies.
void arrival_check_now(const char *const *imdbs, const char *const *titles,
                          int n, const char *region, const char *key2);
void arrival_forget(void);

#endif
