// IMDb RATINGS PER EPISODE (and the title's own IMDb rating as a by-product).
//
// Why it exists (2026-12-06): Roro wanted the focused episode's IMDb rating next
// to the show's on Continue watching, the title page and the pause screen. No
// source the app already used has it: Cinemeta's per-episode `rating` is TVDB's
// (Breaking Bad S1E1 = 7.7 there, 9.0 on IMDb), Trakt's is Trakt's, and
// mdbList rates the work, not the episode.
//
// SOURCE: IMDb's own public GraphQL API (api.graphql.imdb.com), the same one
// trailerimdb.c already uses for trailers on the TV, with the same GET + Referer
// trick and no key. One query per (series, season) returns the series rating
// and every episode's aggregateRating, paged 50 at a time.
//
// Results are cached in memory and on disk (dados_dir()/imdbep/<tt>-s<N>) for
// three days; a failed request is retried after ten minutes.
//
// All getters are cheap (a mutex and a table scan) and safe to call every frame
// from the draw loop: the first call for a key starts the request on its own
// thread and returns 0 until it lands.
#ifndef NV_IMDBEP_H
#define NV_IMDBEP_H

// IMDb rating of episode `episodio` of season `temporada` of the series `serie`
// ("tt..." id; anything after a ':' is ignored), in tenths (87 = 8.7). 0 while
// unknown, for an unrated episode, or when `serie` is not an IMDb id.
int imdbep_nota(const char *serie, int temporada, int episodio);

// 1 while the season's IMDb ratings are still being fetched (or were never
// asked for), 0 once an answer, good or bad, is in.
int imdbep_carregando(const char *serie, int temporada);

// IMDb rating of the title itself (series or movie), in tenths; 0 while
// unknown. For a series it comes for free with the episode query.
int imdbep_nota_titulo(const char *imdb);

// Parses one GraphQL response page. Exposed for tests. Fills `num`/`nota`
// (up to `max` entries) and returns how many episodes it read; `*notaTitulo`
// gets the title rating when the page has one (else untouched); `cursor` gets
// the endCursor when hasNextPage is true, else "".
int imdbep_ler(const char *json, int *notaTitulo, int *num, int *nota, int max,
               char *cursor, unsigned tamCursor);

// Parses one page of the whole-series episode list (numbering fallback, for
// anime whose Trakt numbering differs). Exposed for tests.
int imdbep_ler_mapa(const char *json, int *temp, int *ep, int *data, int *nota,
                    int max, char *cursor, unsigned tamCursor);

#endif
