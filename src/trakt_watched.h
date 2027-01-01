// EVERYTHING WATCHED ON TRAKT, not only the latest plays.
//
// Roro's report (2026-12-08): "You Can See Everything" had the watched check on
// the Home, The Dark Knight and The Shawshank Redemption did not, though Trakt
// has both as watched. The only Trakt source of "watched" the app had was
// /sync/history?limit=300 (trakt.c loadHistoryReal): the 300 most recent
// plays, so anything watched longer ago never got a mark. Episodes were worse:
// the episode map (vistoep) was never fed from Trakt at all.
//
// This module reads the COMPLETE state instead:
//   /sync/watched/movies                 every watched movie
//   /sync/watched/shows?extended=full    every watched episode, plus each
//                                        show's aired_episodes, so a show whose
//                                        aired episodes are all watched counts
//                                        as watched (Trakt's own rule)
// and re-reads them only when /sync/last_activities says they changed. The
// watchlist goes by the same answer: discovery reads it once, as the app starts,
// and what is saved on the phone afterwards is fetched from here
// (desc_refresh_watchlist). So are the ratings (trakt_ratings.h) and the dropped shows (dropped.h).
//
// The network runs on its own thread; what it learned is applied on the UI
// thread (trakt_watched_pump), into cat_historico (titles: Home check, context
// menu) and vistoep (episodes: title page, episode lists, new-episode tag).
// What disappeared from Trakt since the last read is unmarked again.
#ifndef NV_TRAKT_WATCHED_H
#define NV_TRAKT_WATCHED_H
#include <time.h>

// Call once per frame on the UI thread. Cheap when nothing is due.
void trakt_watched_pump(void);

// What Settings > Services shows about this sync.
enum { TV_NEVER = 0, TV_RUNNING, TV_OK, TV_ERROR };
typedef struct {
  int state;          // TV_*
  int errorHttp;        // last error: HTTP status, 0 = no answer, -1 = a list failed
  time_t when;       // last fully successful sync (0 = none yet)
  int movies, series, completed_ones, episodes, list;   // -: 0 until read
} TvState;
void trakt_watched_state(TvState *out);
// When any episode of this show was watched last, on whatever device told Trakt, in
// milliseconds since 1970; 0 when Trakt doesn't know the show. `id` is the IMDb id or
// "tmdb:<n>". UI thread.
long long trakt_watched_last_ms(const char *id);
// 1 once Trakt has said which episodes were watched (the map of watched_ep.h has them
// all). UI thread.
int trakt_watched_known(void);
// Somebody is looking at what is saved or watched (a title page, the Library): asks
// Trakt on the next frame if anything changed, unless it was asked moments ago. UI thread.
void trakt_watched_look(void);
// "Sync now": every list is downloaded again on the next frame.
void trakt_watched_sync_now(void);

// Parsers, public for the tests. Each returns a malloc'd array (caller frees)
// and its size in *n, or NULL.
// `id` is the IMDb id, or "tmdb:<n>" when Trakt has none; `tmdb` is the TMDB
// id (0 = unknown). Cards from TMDB-based rows are keyed "tmdb:<n>", so a
// title is marked under both.
typedef struct { char id[24]; long tmdb; } TvTitle;
typedef struct { char id[16]; short temp, ep; } TvEpisode;
typedef struct { char id[24]; long long ms; } TvLast;
TvTitle *trakt_watched_read_movies(const char *json, int *n);
// Shows: every watched episode (season 0 included) into *eps, once under the
// IMDb id and once under "tmdb:<n>"; the shows whose aired episodes are all
// watched (caught up, ended or still airing) into the return value.
TvTitle *trakt_watched_read_series(const char *json, int *n,
                                 TvEpisode **eps, int *nEps);
// When each show was watched last, under both of its ids, sorted by id.
TvLast *trakt_watched_read_last(const char *json, int *n);

#endif
