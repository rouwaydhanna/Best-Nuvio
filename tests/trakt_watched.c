// Parsers of the complete Trakt watched lists (trakt_watched.c) and the episode
// map at full-history size (watched_ep.c hash index). No network, no SDL.
#include "trakt_watched.h"
#include "watched_ep.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// The module's network and catalog ends, unused by the parsers.
#include "trakt.h"
int trakt_headers(const char **c, char *a, size_t in, char *k, size_t nk) { (void)c;(void)a;(void)in;(void)k;(void)nk; return 0; }
char *net_download_with(const char *u, int s, const char *const *c) { (void)u;(void)s;(void)c; return NULL; }
char *net_download_st(const char *u, int s, const char *const *c, int *st) { (void)u;(void)s;(void)c;(void)st; return NULL; }
char *trakt_download_pages(const char *u, int l, const char *const *c) { (void)u;(void)l;(void)c; return NULL; }
void cat_history_set_id(const char *i, const char *t, int v) { (void)i;(void)t;(void)v; }
int trakt_watchlist_count(void) { return -1; }
int desc_refresh_watchlist(void) { return 0; }
int trakt_ratings_read(const char *const *c) { (void)c; return 0; }
int trakt_ratings_known(void) { return 0; }
int dropped_read(const char *const *c) { (void)c; return 0; }

static const char *MOVIES =
  "[{\"plays\":1,\"last_watched_at\":\"2014-03-01T20:00:00.000Z\",\"movie\":{\"title\":\"The Dark Knight\",\"year\":2008,"
  "\"ids\":{\"trakt\":120,\"slug\":\"the-dark-knight-2008\",\"imdb\":\"tt0468569\",\"tmdb\":155}}},"
  "{\"plays\":2,\"last_watched_at\":\"2012-01-01T20:00:00.000Z\",\"movie\":{\"title\":\"The Shawshank Redemption\",\"year\":1994,"
  "\"ids\":{\"trakt\":234,\"imdb\":\"tt0111161\",\"tmdb\":278}}},"
  "{\"plays\":1,\"movie\":{\"title\":\"No imdb\",\"ids\":{\"trakt\":9,\"imdb\":null,\"tmdb\":1}}},"
  "{\"plays\":1,\"movie\":{\"title\":\"Dup\",\"ids\":{\"trakt\":120,\"imdb\":\"tt0468569\"}}}]";

// Show A: 3 aired, all watched (+ a special) -> finished.
// Show B: 10 aired, 2 watched -> not finished, episodes still go in.
// Show C: reset_at after S1E1, before S1E2: only S1E2 counts.
static const char *SERIES =
  "[{\"plays\":4,\"last_watched_at\":\"2020-01-01T00:00:00.000Z\",\"reset_at\":null,"
  "\"show\":{\"title\":\"A\",\"year\":2010,\"ids\":{\"trakt\":1,\"imdb\":\"tt0000001\",\"tvdb\":5},"
  "\"overview\":\"seasons episodes number\",\"aired_episodes\":3,\"status\":\"ended\"},"
  "\"seasons\":[{\"number\":0,\"episodes\":[{\"number\":1,\"plays\":1,\"last_watched_at\":\"2020-01-01T00:00:00.000Z\"}]},"
  "{\"number\":1,\"episodes\":[{\"number\":1,\"plays\":1,\"last_watched_at\":\"2020-01-01T00:00:00.000Z\"},"
  "{\"number\":2,\"plays\":1,\"last_watched_at\":\"2020-01-01T00:00:00.000Z\"}]},"
  "{\"number\":2,\"episodes\":[{\"number\":1,\"plays\":1,\"last_watched_at\":\"2020-01-01T00:00:00.000Z\"}]}]},"
  "{\"plays\":2,\"last_watched_at\":\"2021-01-01T00:00:00.000Z\",\"reset_at\":null,"
  "\"show\":{\"title\":\"B\",\"ids\":{\"trakt\":2,\"imdb\":\"tt0000002\",\"tmdb\":1396},\"aired_episodes\":10},"
  "\"seasons\":[{\"number\":1,\"episodes\":[{\"number\":1,\"plays\":1,\"last_watched_at\":\"2021-01-01T00:00:00.000Z\"},"
  "{\"number\":2,\"plays\":1,\"last_watched_at\":\"2021-01-01T00:00:00.000Z\"}]}]},"
  "{\"plays\":2,\"last_watched_at\":\"2022-06-01T00:00:00.000Z\",\"reset_at\":\"2022-01-01T00:00:00.000Z\","
  "\"show\":{\"title\":\"C\",\"ids\":{\"trakt\":3,\"imdb\":\"tt0000003\"},\"aired_episodes\":2},"
  "\"seasons\":[{\"number\":1,\"episodes\":[{\"number\":1,\"plays\":1,\"last_watched_at\":\"2021-06-01T00:00:00.000Z\"},"
  "{\"number\":2,\"plays\":1,\"last_watched_at\":\"2022-06-01T00:00:00.000Z\"}]}]}]";

static int hasEp(const TvEpisode *v, int n, const char *id, int t, int e) {
  for (int i = 0; i < n; i++) if (!strcmp(v[i].id, id) && v[i].temp == t && v[i].ep == e) return 1;
  return 0;
}

int main(void) {
  int n, ne;
  TvTitle *f = trakt_watched_read_movies(MOVIES, &n);
  assert(f && n == 3);
  assert(!strcmp(f[0].id, "tmdb:1") && f[0].tmdb == 1);
  assert(!strcmp(f[1].id, "tt0111161") && f[1].tmdb == 278);
  assert(!strcmp(f[2].id, "tt0468569") && f[2].tmdb == 155);
  puts("ok  movies: all (no imdb becomes tmdb:<n>), with the TMDB id, no repeats, sorted");
  free(f);

  TvEpisode *eps;
  TvTitle *s = trakt_watched_read_series(SERIES, &n, &eps, &ne);
  assert(s && n == 1 && !strcmp(s[0].id, "tt0000001"));
  puts("ok  completed series = all aired episodes watched (specials don't count)");
  assert(ne == 4 + 2 * 2 + 1);
  assert(hasEp(eps, ne, "tmdb:1396", 1, 1) && hasEp(eps, ne, "tmdb:1396", 1, 2));
  assert(hasEp(eps, ne, "tt0000001", 0, 1) && hasEp(eps, ne, "tt0000001", 2, 1));
  assert(hasEp(eps, ne, "tt0000002", 1, 2));
  assert(!hasEp(eps, ne, "tt0000003", 1, 1) && hasEp(eps, ne, "tt0000003", 1, 2));
  puts("ok  episodes of all series; reset_at discards what came before");
  free(s); free(eps);

  // extended=progress format (Trakt, July 2026): no aired_episodes, every
  // aired episode listed with "completed". D: 3 aired, 2 watched -> not
  // caught up; E: 2 aired, both watched -> caught up.
  static const char *PROG =
    "[{\"plays\":2,\"show\":{\"title\":\"D\",\"ids\":{\"trakt\":4,\"imdb\":\"tt0000004\"}},"
    "\"seasons\":[{\"number\":1,\"aired\":3,\"completed\":2,\"episodes\":["
    "{\"number\":1,\"completed\":true,\"last_watched_at\":\"2020-01-01T00:00:00.000Z\"},"
    "{\"number\":2,\"completed\": true},{\"number\":3,\"completed\":false,\"last_watched_at\":null}]}]},"
    "{\"plays\":2,\"show\":{\"title\":\"E\",\"ids\":{\"trakt\":5,\"imdb\":\"tt0000005\"}},"
    "\"seasons\":[{\"number\":1,\"aired\":2,\"completed\":2,\"episodes\":["
    "{\"number\":1,\"completed\":true},{\"number\":2,\"completed\":true}]}]}]";
  s = trakt_watched_read_series(PROG, &n, &eps, &ne);
  assert(s && n == 1 && !strcmp(s[0].id, "tt0000005"));
  assert(ne == 4 && !hasEp(eps, ne, "tt0000004", 1, 3) && hasEp(eps, ne, "tt0000004", 1, 2));
  puts("ok  extended=progress format: only the completed, aired ones of the seasons");
  free(s); free(eps);

  // When each show was watched last: the show's date and not an episode's, under both ids.
  TvLast *w = trakt_watched_read_last(SERIES, &n);
  assert(w && n == 4 && !strcmp(w[0].id, "tmdb:1396") && !strcmp(w[1].id, "tt0000001"));
  assert(w[0].ms == w[2].ms && w[1].ms == 1577836800000LL && w[3].ms == 1654041600000LL);
  puts("ok  when each show was watched last");
  free(w);

  assert(trakt_watched_read_movies("[]", &n) && n == 0);
  puts("ok  lista vazia");

  // Full-history size: 50 000 episodes in, each found, in well under a second.
  clock_t t0 = clock();
  char id[16];
  for (int i = 0; i < 50000; i++) {
    snprintf(id, sizeof id, "tt%07d", i / 100);
    watched_ep_set(id, 1 + (i % 100) / 25, 1 + i % 25, 1);
  }
  assert(watched_ep_n() == 50000);
  for (int i = 0; i < 50000; i++) {
    snprintf(id, sizeof id, "tt%07d", i / 100);
    assert(watched_ep_state(id, 1 + (i % 100) / 25, 1 + i % 25) == 1);
  }
  assert(watched_ep_state("tt0000001", 9, 9) == -1);
  watched_ep_set("tt0000001", 1, 1, 0);
  assert(watched_ep_state("tt0000001", 1, 1) == 0 && watched_ep_n() == 50000);
  double sec = (double)(clock() - t0) / CLOCKS_PER_SEC;
  printf("ok  map with 50000 episodes (%.3f s)\n", sec);
  assert(sec < 1.0);
  watched_ep_forget();
  assert(watched_ep_n() == 0 && watched_ep_state("tt0000001", 1, 2) == -1);
  watched_ep_set("tt9", 1, 1, 1);
  assert(watched_ep_state("tt9", 1, 1) == 1);
  // TMDB ids keep their number: "tmdb:1396" and "tmdb:999" are two shows.
  watched_ep_set("tmdb:1396", 1, 1, 1);
  assert(watched_ep_state("tmdb:1396:1:1", 1, 1) == 1);
  assert(watched_ep_state("tmdb:999", 1, 1) == -1);
  assert(watched_ep_state("tt9:1:1", 1, 1) == 1);
  puts("ok  esquecer e voltar a usar");
  puts("traktvistos: tudo ok");
  return 0;
}
