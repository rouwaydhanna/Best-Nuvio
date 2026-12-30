// Continue Watching coming from Trakt.
//
// Before, the history was a snapshot exported from the web app (watchProgressItems from
// localStorage) and froze at the moment of export. The owner already uses Trakt
// as the progress source (traktSettings.watchProgressSource = "trakt"), so
// asking it directly is what keeps the row alive — and what makes the native
// app agree with the web app without the two writing to each other.
//
// CREDENTIALS live in art/trakt.txt ("token<TAB>clientId"), the owner's file:
// treat as a secret, don't version. Without the file the module simply does
// nothing and the row falls back to what came in the package.
#include "watched_ep.h"
#ifndef NV_TRAKT_H
#define NV_TRAKT_H
#include "catalog.h"
#include "profile.h"
#include <stddef.h>

int  trakt_load(const char *dirArt);   // 1 when there's a credential

// Builds the three headers that EVERY request to Trakt requires (token, api
// version and the application key) in `cab`, which must have 4 slots — the
// last receives NULL. Returns 0 when no credential is loaded.
//
// It exists because this same block was copied into each function of trakt.c, and
// extras.c would be the fourth copy. The buffers `aut` and `chave` belong to the caller:
// the headers point at them and they must live until the end of the request.
int  trakt_headers(const char **cab, char *aut, size_t nAut,
                      char *key2, size_t nKey);
// HEADERS WITHOUT AN ACCOUNT, for the Trakt endpoints that answer with only the
// APPLICATION key. `cab` needs 3 slots (the last receives NULL) and
// `chave` is the caller's buffer, as in trakt_headers.
//
// MEASURED on 09/16/2026 against the real api, with `trakt-api-version: 2` and
// `trakt-api-key` and NO Authorization:
//
//   /shows/tt0903747/stats                        -> 200
//   /shows/tt0903747/seasons/1/episodes/1/stats   -> 200
//   /shows/tt0903747/seasons?extended=episodes,full -> 200
//   without any key                               -> 403
//
// That is: what separated the audience charts and per-episode ratings from
// anyone who NEVER linked Trakt wasn't the api, it was this module — the
// application key only came out through trakt_headers(), which requires a token. The key is not
// anyone's secret: it comes compiled into the package (-DNV_TRAKT_CLIENT_ID) and is the
// same for everyone who installs. Returns 0 when neither the link nor
// the package brings a key — and then the caller hides the section instead of trying.
int  trakt_headers_public(const char **cab, char *key2, size_t nKey);
int  trakt_active(void);
// 1 when Trakt's last response was 401 for THIS token. traktauth
// watches this to trigger renewal via refresh token.
int  trakt_refused(void);

// Credential coming from the ACCOUNT, in place of the file. The token comes from
// sync_pull_provider_credentials (provider "trakt"); the clientId is the
// APPLICATION's, not the person's, and comes compiled (-DNV_TRAKT_CLIENT_ID, generated from
// local.properties). While this didn't exist, the native app's Trakt link
// was the package owner's — for everyone who installed it.
int  trakt_set(const char *token, const char *clientId);
// 1 when Trakt is already on with EXACTLY this token and this client id.
// Whoever receives the account credential on each sync cycle uses this so as not to
// rebuild the whole home for a credential that didn't change.
int  trakt_credential_same(const char *token, const char *clientId);

// Forgets the credential. Called on LOGOUT: a Trakt token that survives
// logout keeps WRITING (trakt_mark) to the account of whoever left, with whatever
// the next person watches.
void trakt_forget(void);

// Completes items that already have imdb, type and progress with artwork (metahub, no
// network), synopsis/meta/rating (Cinemeta only if still missing) and remaining
// minutes, in parallel. Compacts whoever is left without a poster or with an invalid
// "up next" — a Cinemeta failure alone does NOT remove the item. Doesn't depend on a
// Trakt credential. BLOCKS — call from the discovery thread.
int  trakt_decorate_batch(CatItem *out2, int n);

// Fills up to `max` "continue watching" items, already with resolved artwork.
// BLOCKS — call from the discovery thread. Returns how many it filled.
// Removes an item from Trakt's resume bar (DELETE /sync/playback/<id>).
// `imdb` is the COMPOSITE key that trakt_resume built. Returns 0 when there is no
// known id — the item came from the account's progress, not from Trakt.
int trakt_playback_remove(const char *imdb);
// The same for everything paused of this title, asking Trakt what there is now: a
// title stopped a moment ago has no known id yet. BLOCKS; returns how many left.
int trakt_playback_clear(const char *imdb);
// Every page of a paginated Trakt list (/sync/watched/...) joined into one
// JSON array; NULL when the first page failed. trakt.c.
char *trakt_download_pages(const char *base, int limit, const char *const *cab);
// Marks (visto=1) or unmarks (0) a batch of episodes, in a single request.
// SYNCHRONOUS: whoever calls from the drawing thread must hand it off to its own thread.
int trakt_episodes_mark(const char *imdb, const WatchedPair *pairs, int count,
                           int watched);
int  trakt_resume(CatItem *out2, int max);
// When this show was watched last, per the last trakt_resume(); 0 = not known. Only from the
// thread that called it.
long long trakt_resume_last_ms(const char *imdb);
// Has this episode been watched, per that same read? `id` is the show's ("tt..." or
// "tmdb:..."); 0 also when it was not among the shows read.
int trakt_resume_seen(const char *id, int season, int episode);
// The id ("tt:S:E") is an "up next" item from the last read — next episode of a
// series whose last watched one ended. Enters the row with progress 0.
int trakt_e_a_follow(const char *id);

// Recent activity of the owner's FRIENDS. Uses Trakt's official social feed
// (/users/me/friends/activities), keeping the normal title/artwork in CatItem and
// the social data in the presentation fields: `pais` = friend's name,
// `provName` = action and `direcao` = episode context. BLOCKS.
int  trakt_social(CatItem *out2, int max);

// Monthly snapshot used by the Profile and Stats screen. Makes its calls on the
// app's worker thread and must never be run in the drawing loop.
int  trakt_profile(ProfileData *out2);

// Reports where the owner stopped. `imdb` may carry an episode ("tt123:4:9").
// Until now the app only READ Trakt; without this, watching here didn't touch the
// "continue watching" on his other devices. Doesn't block: goes out on a thread, and is kept
// (trakt-pending.txt) until Trakt answers.
void trakt_mark(const char *imdb, double posSec, double durSec);
// Every frame: sends again what Trakt has not accepted yet, and what the last run left behind.
// `nowSec` is time(NULL).
void trakt_mark_pump(long nowSec);
// The app is closing: gives a mark that is still on its way up to `ms` to arrive.
// Closing the app in the middle of a film sends one at the very last moment.
void trakt_mark_wait(int ms);

// The owner's watchlist ("Minha Lista") and collection ("Comprados"). `qual` is
// "watchlist" or "collection". BLOCKS — call from the discovery thread.
int  trakt_list(const char *which, CatItem *out2, int max);
// 1 when this thread's last trakt_list was answered whole.
int  trakt_list_whole(void);

// What Trakt last said about the owner's collection (its "Library"). EMPTY only
// when both the movies and the shows request answered with an empty list: a
// failed request keeps the previous answer. UNKNOWN until the first answer of
// this credential.
enum { TRAKT_COL_UNKNOWN, TRAKT_COL_EMPTY, TRAKT_COL_FILLED };
int  trakt_collection_state(void);

// Is this title in the owner's Trakt watchlist? 1 yes, 0 no, -1 while Trakt has
// not answered with this credential yet. Any thread.
int  trakt_in_watchlist(const char *imdb);
// When it entered the watchlist (epoch ms); 0 when absent or not known.
long long trakt_watchlist_ms(const char *imdb);
// How many titles it has, or -1 while Trakt has not answered. Any thread.
int  trakt_watchlist_count(void);
// The titles that left it since the last read (unsaved on another device, or
// watched), one per call; 0 when there is none left. UI thread.
int  trakt_watchlist_gone(char id[24]);
// The release day Trakt gives a watchlist title (movie: released, show: first
// episode). 1 = `day` holds an ISO day, -1 = Trakt has no date for it, 0 = not in
// the known watchlist.
int  trakt_watchlist_released(const char *imdb, char day[12]);
// Bumps when the known watchlist or its dates change.
unsigned trakt_watchlist_gen(void);

// Adds or removes the title from the owner's WATCHLIST. Doesn't block. The read
// state already comes in CatItem.inList, filled in by trakt_list during discovery —
// what was missing was writing back: the "+" button only touched a local vector and the
// list on other devices never knew.
void trakt_watchlist(const char *imdb, int add);
// RATING (Better Nuvio 1.6 "Amei / Gostei / Não gostei"): POST /sync/ratings
// with `nota` 1..10, or /sync/ratings/remove with 0. Off the draw thread; 0 when
// it could not even start (no Trakt, no IMDb). trakt_rating_local is what this
// session last sent for the title (-1 when nothing was sent).
int  trakt_rate(const char *imdb, const char *kind, int rating);
int  trakt_rating_local(const char *imdb);

// Marks (or unmarks) the title as WATCHED in /sync/history.
//
// DO NOT confuse with trakt_mark, which is /scrobble/pause ("I stopped here") and serves
// the player. The eye button means "I've already seen this", and used trakt_mark with
// duration 1.0 — a value that function's own guard rejects, so nothing
// reached Trakt.
void trakt_watched(const char *imdb, int mark);

// --- HOME ROWS STRAIGHT FROM TRAKT (no addon needed) -------------------------
// `qual` is "watchlist", "collection", "recommendations" or "list:<trakt id>";
// `tipo` is "movie" or "series" (ignored for personal lists, which mix both).
// Watchlist and collection come newest-added first; recommendations and lists
// keep Trakt's order. Items carry Trakt's extended=full synopsis/art with
// metahub as the fallback. `*respondeu` (may be NULL) is 1 when Trakt answered,
// so an empty list is told apart from a network failure.
// BLOCKS — call from a worker thread.
int trakt_row(const char *which, const char *kind, CatItem *out2, int max,
                  int *answered);

// The owner's own Trakt lists (/users/me/lists), cached for 10 minutes.
// Fills ids (as text) and names; returns how many. BLOCKS on a cache miss.
#define TRAKT_LISTS_MAX 12
typedef struct { char id[24]; char name_str[80]; int items; } TraktListInfo;
int trakt_lists_personal(TraktListInfo *v, int max);

// LIBRARY: is this series fully watched on Trakt (every aired episode
// completed, Trakt's own progress)? 1 yes, 0 no or not known yet. An unknown
// series is looked up in the background; trakt_done_gen() changes
// when an answer arrives so the Library can rebuild. Main thread only.
int      trakt_series_done(const char *imdb);
unsigned trakt_done_gen(void);
// The same answer with its counts, for the Schedule: 0 not known yet (asked in
// the background), 1 every aired episode watched, 2 some aired episode not
// watched, 3 never watched on Trakt. aired/feitos = /progress/watched counts.
int      trakt_series_progress(const char *imdb, int *aired, int *made_ones);
// Shows on the Trakt watched list (any episode watched), most recently watched
// first, watched within the last `dias` days. -1 = not loaded yet (asked in the
// background, ready within seconds; trakt_done_gen() moves).
int      trakt_series_views(char (*out2)[24], int max, int days);

#endif
