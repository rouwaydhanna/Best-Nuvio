// WHICH EPISODES WERE WATCHED — the data the app never had.
//
// The history in catalog.c is per TITLE: id_base() truncates the id at ':' on
// purpose, so "tt123:2:8" and "tt123" are the same thing to it. That is enough
// for "mark the series as watched" and is not enough for anything per episode.
//
// WHY A MODULE OF ITS OWN, and not a field in CatEp: the episode list is
// loaded ON DEMAND and discarded when switching titles (cat_set_all zeroes
// nEps), whereas what was watched holds for the whole session and comes from the network
// before any list exists. Storing it in the episode would make the data be born and
// die along with the screen that shows it.
//
// TWO SOURCES, and both write here:
//   - the Nuvio account, via sync_pull_watched_items, which already returns `season` and
//     `episode` on each row (PLANO-CONTA-SYNC.md section 1.5) and whose episode
//     was being read and thrown away;
//   - Trakt, via /sync/watched/shows, which returns the COMPLETE map of
//     seasons and episodes. /sync/history does not work: it is paginated over the
//     latest plays and answers "what was watched recently", not "what
//     is watched".
//
// THE KEY IS THE TITLE ID, always truncated at ':' — the caller may pass
// "tt123" or "tt123:2:8", and the second is the format that CatItem.imdb carries in a
// "Continuar assistindo" item.
#ifndef NV_WATCHED_EP_H
#define NV_WATCHED_EP_H

// -1 not known (never queried, or the title is not in the map)
//  0 known to be NOT watched
//  1 watched
int  watched_ep_state(const char *imdb, int season, int episode2);

// Marks an episode. `visto` 0 or 1. Called both by the network read and
// by the person's action on the TV — the local effect is immediate, and the one who talks to the
// server is the caller.
void watched_ep_set(const char *imdb, int season, int episode2, int watched);

// How many episodes of a title are marked as watched. Serves the list's
// label ("12 de 20") without forcing the screen to sweep the map.
int  watched_ep_count(const char *imdb);

// Does the title HAVE a map? Distinguishes "series with no watched episode" from "we never knew
// anything about this series", which is the difference between drawing zero and drawing nothing.
int  watched_ep_known(const char *imdb);

// Reads the body of Trakt's /shows/<id>/progress/watched, which enumerates the
// WHOLE series with `completed` per episode — so this reader writes 0 too, and
// not only 1. Returns how many episodes went in, or -1 on an invalid body.
int  watched_ep_read_progress(const char *imdb, const char *json);

// One episode, for the batches. The three gestures the screen offers — this
// episode, up to here, the whole season — are the SAME batch with different
// sizes, and that is why there is a single function instead of three.
typedef struct { short season, episode2; } WatchedPair;

// Marks a batch at once, LOCALLY. The one who talks to the server is the caller:
// the local effect must be immediate (the list redraws in the same frame) and the
// network takes seconds. Returns how many actually changed state.
int  watched_ep_mark_batch(const char *imdb, const WatchedPair *pairs, int n, int watched);

// Builds the "up to here" batch: every episode in the map of THIS series at a position less
// than or equal to (season, episode), in order. Returns how many fit in
// `saida`; `max` limits. It comes from the MAP and not from the catalog because it is the map that knows
// which episodes exist for Trakt — an episode the catalog has and
// Trakt does not know cannot be marked there.
int  watched_ep_until_here(const char *imdb, int season, int episode2,
                      WatchedPair *out2, int max);
// The same for a whole season.
int  watched_ep_season(const char *imdb, int season, WatchedPair *out2, int max);

// THE BATCH OF A GESTURE ("whole season", or "up to here" with untilHere=1), from the
// MAP and the CATALOG together, without repeating. The map alone only enumerates the series
// when Trakt has answered; without Trakt it only has what was already watched, and the
// whole season was "0 episodios". `cat` are the episodes the catalog
// lists. (agT, agE) is the next episode to air (TMDB schedule; 0 = not
// known): from it onward nothing goes in. Catalog season 0 stays out of
// "up to here" (a special only goes in if the map brings it). Null `saida` counts.
// Cap of 256 per batch.
int  watched_ep_batch(const char *imdb, int untilHere, int season, int episode2,
                  const WatchedPair *cat, int nCat, int agT, int agE,
                  WatchedPair *out2, int max);
// The whole show was unmarked: every episode of it in the map becomes not watched.
void watched_ep_unmark_show(const char *imdb);
// THE SHOWS with something watched, by the TMDB number their episodes are also kept under
// (Trakt gives both), smallest first. To be freed by the caller; NULL = none. One pass over
// the whole map: not for every frame. The revision says whether anything changed since.
typedef struct { long tmdb; int episodes; } WatchedShow;
WatchedShow *watched_ep_shows(int *count);
unsigned watched_ep_revision(void);
int  watched_ep_n(void);          // total episodes in the map, for log and test
void watched_ep_forget(void);   // logout

#endif
