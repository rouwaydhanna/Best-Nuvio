// THE OWNER'S RATINGS ON TRAKT, both ways.
//
// A rating used to be sent once and remembered only until the app closed: the next day the
// card said "None yet" for a film rated 10 on Trakt, and one that failed to go out was lost
// (Roro, 2026-12-30). Now the ratings are read from Trakt (trakt_watched.c asks for them when
// /sync/last_activities says they changed), and one given here waits in
// trakt-ratings-pending.txt until Trakt answers.
//
// The key is a title (movie or show), never an episode: "tt123:1:2" is the show tt123.
// "tmdb:<n>" works too, and needs `kind`: TMDB numbers movies and shows apart.
#ifndef NV_TRAKT_RATINGS_H
#define NV_TRAKT_RATINGS_H

// Rates with 1..10, or takes the rating off with 0. It goes out two seconds after the last
// press, so what one only passes by on the way to another choice never reaches Trakt.
// 0 when there is nothing to rate with (no Trakt, no id).
int  trakt_rate(const char *id, const char *kind, int rating);
// What the title has: 1..10, 0 = none, -1 = Trakt has not told yet.
int  trakt_rating(const char *id, const char *kind);
// How the last one given here stands.
enum { TRAKT_RATING_FINE = 0, TRAKT_RATING_WAITS, TRAKT_RATING_REFUSED };
int  trakt_rating_state(const char *id, const char *kind);

// Once per frame: sends what waits, when it is time. UI thread.
void trakt_ratings_pump(long nowSec);
// On the way out: what was rated a moment ago goes now, for `ms` at most. If it does not
// arrive it goes at the next start.
void trakt_ratings_wait(int ms);
// Reads every rating again. Blocks on the network: only trakt_watched.c's thread calls it.
// 0 when it failed; what was known stays.
int  trakt_ratings_read(const char *const *cab);
int  trakt_ratings_known(void);   // read at least once for this account

#endif
