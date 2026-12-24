// WATCH HISTORY for the Schedule screen (schedule_ui.c): what the owner watched
// most recently, movies and episodes, newest first, from Trakt's history
// (/sync/history, the same list as the "History" page on trakt.tv).
//
// Roro, 12/12/2026: "history tracking ... part of the vertical schedule flow:
// instead of scrolling down for upcoming movies and episodes you can scroll up
// for movies and episodes you've seen most recently". Not a Home row.
//
// One worker thread, started by history_request() (the Schedule calls it on
// opening). The UI reads a snapshot with history_copy() whenever
// history_version() changes. No Trakt link = HIST_NO_ACCOUNT and no request.
#ifndef NV_HISTORY_H
#define NV_HISTORY_H
#include <stddef.h>

// One Trakt page per read; "Load more" at the end of the list asks for the
// next one, up to HIST_MAX rows kept.
#define HIST_PAGE 50
#define HIST_MAX 500

typedef struct {
  int  movie;             // 1 = movie, 0 = episode
  char imdb[24];          // movie or SHOW id: "tt..." or "tmdb:<n>"
  char title_text[160];       // movie title / show title
  char nameEp[120];       // episode title ("" for movies)
  char synopsis[400];     // the episode's ("" for movies)
  int  season, episode2;
  int  year;               // movie/show year, 0 = unknown
  int  duration;           // runtime in minutes, 0 = unknown
  char data[12];          // LOCAL day it was watched, ISO "2026-12-11"
  char hour[8];           // LOCAL time, "21:40"
  long long whenMs;     // watched_at, UTC ms
} HistItem;

typedef enum {
  HIST_NO_ACCOUNT = 0,     // Trakt not linked
  HIST_LOADING,        // first read in flight
  HIST_READY,
  HIST_ERROR               // last read failed (the previous list, if any, stays)
} HistState;

// Starts a read when Trakt is linked and the last one is older than 2 minutes.
void history_request(void);
int  history_version(void);
int  history_state(void);
int  history_copy(HistItem *v, int max);

// Parser of one /sync/history page (pure; exposed for tests). A double
// scrobble keeps only the newest play. Returns the count; `brutos` = entries
// on the page before filtering (a short page = the last one).
int history_read(const char *body_text, HistItem *v, int max, int *raw);
// 1 = the same movie/episode within 6 hours (a double scrobble).
int history_same(const HistItem *a, const HistItem *b);

// "Load more": reads the next page and appends it. 0 when it cannot start
// (a read is running, no more pages, no account).
int history_more(void);
int history_has_more(void);   // 1 = Trakt may have older pages
int history_fetching(void);   // 1 = a read is in flight

// Captures/tests only: installs the list parsed from `corpo` as if Trakt had
// answered (no network).
void history_set_test(const char *body_text);

#endif
