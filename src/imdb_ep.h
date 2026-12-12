// IMDb RATINGS PER EPISODE (and the title's own IMDb rating as a by-product).
//
// Why it exists (2026-12-06): Roro wanted the focused episode's IMDb rating next
// to the show's on Continue watching, the title page and the pause screen. No
// source the app already used has it: Cinemeta's per-episode `rating` is TVDB's
// (Breaking Bad S1E1 = 7.7 there, 9.0 on IMDb), Trakt's is Trakt's, and
// mdbList rates the work, not the episode.
//
// SOURCE (1.6.11): IMDb's official daily ratings dataset (imdb_ds.c). One
// public Trakt request per (series, season) gives each episode's IMDb id; the
// rating of that id comes from the dataset. IMDb's private GraphQL API is no
// longer called (it answers 403 to the TV, and Roro asked to drop it).
//
// Results are cached in memory and on disk (data_dir()/imdbep/<tt>-s<N>) for
// three days; a failed request is retried after ten minutes.
//
// All getters are cheap (a mutex and a table scan) and safe to call every frame
// from the draw loop: the first call for a key starts the request on its own
// thread and returns 0 until it lands.
#ifndef NV_IMDB_EP_H
#define NV_IMDB_EP_H
#include "catalog.h"

// IMDb rating of episode `episodio` of season `temporada` of the series `serie`
// ("tt..." id; anything after a ':' is ignored), in tenths (87 = 8.7). 0 while
// unknown, for an unrated episode, or when `serie` is not an IMDb id.
int imdb_ep_rating(const char *series2, int season, int episode2);

// 1 while the season's IMDb ratings are still being fetched (or were never
// asked for), 0 once an answer, good or bad, is in.
int imdb_ep_loading(const char *series2, int season);

// IMDb rating of the title itself (series or movie), in tenths; 0 while
// unknown. For a series it comes for free with the episode query.
int imdb_ep_rating_title(const char *imdb);

// The IMDb rating to show for a catalog item (1.6.14, Roro: IMDb's daily file
// everywhere): the dataset's, else the catalog's own `nota`. Cheap.
int imdb_ep_rating_item(const CatItem *ci);

#endif
