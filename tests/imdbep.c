// imdbep: parse of IMDb GraphQL episode pages (offline), plus an optional live
// query when a series id is passed (`tests/imdbep.sh tt0903747 1`).
#include "imdbep.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>

// Shape of api.graphql.imdb.com's answer to the SeasonEpisodes-style query.
static const char *PAG1 =
  "{\"data\":{\"title\":{\"ratingsSummary\":{\"aggregateRating\":9.5,\"voteCount\":2400000},"
  "\"episodes\":{\"episodes\":{\"pageInfo\":{\"hasNextPage\":true,\"endCursor\":\"Y3Vyc29yMg==\"},"
  "\"edges\":["
  "{\"node\":{\"id\":\"tt0959621\",\"ratingsSummary\":{\"aggregateRating\":9,\"voteCount\":50000},"
  "\"series\":{\"displayableEpisodeNumber\":{\"episodeNumber\":{\"displayableProperty\":{\"value\":{\"plainText\":\"1\"}}}}}}},"
  "{\"node\":{\"id\":\"tt1054724\",\"ratingsSummary\":{\"aggregateRating\":8.6,\"voteCount\":40000},"
  "\"series\":{\"displayableEpisodeNumber\":{\"episodeNumber\":{\"displayableProperty\":{\"value\":{\"plainText\":\"2\"}}}}}}},"
  "{\"node\":{\"id\":\"tt9999999\",\"ratingsSummary\":{\"aggregateRating\":null,\"voteCount\":0},"
  "\"series\":{\"displayableEpisodeNumber\":{\"episodeNumber\":{\"displayableProperty\":{\"value\":{\"plainText\":\"7\"}}}}}}}"
  "]}}}}}";
static const char *MINIMA =
  "{\"data\":{\"title\":{\"ratingsSummary\":{\"aggregateRating\":8.1},\"episodes\":{\"episodes\":{"
  "\"pageInfo\":{\"hasNextPage\":false,\"endCursor\":\"x\"},\"edges\":["
  "{\"node\":{\"id\":\"tt1\",\"ratingsSummary\":{\"aggregateRating\":7.4},\"series\":{\"episodeNumber\":{\"episodeNumber\":5,\"seasonNumber\":2}}}}"
  "]}}}}}";
static const char *MAPA =
  "{\"data\":{\"title\":{\"episodes\":{\"episodes\":{\"pageInfo\":{\"hasNextPage\":false},\"edges\":["
  "{\"node\":{\"id\":\"tt9\",\"ratingsSummary\":{\"aggregateRating\":8.8},\"releaseDate\":{\"year\":2021,\"month\":12,\"day\":1},"
  "\"series\":{\"displayableEpisodeNumber\":{\"episodeNumber\":{\"displayableProperty\":{\"value\":{\"plainText\":\"1\"}}},"
  "\"displayableSeason\":{\"displayableProperty\":{\"value\":{\"plainText\":\"5\"}}}}}}},"
  "{\"node\":{\"id\":\"tt8\",\"ratingsSummary\":{\"aggregateRating\":7.2},\"releaseDate\":{\"year\":2021,\"month\":12,\"day\":1},"
  "\"series\":{\"episodeNumber\":{\"episodeNumber\":2,\"seasonNumber\":5}}}}"
  "]}}}}}";
static const char *FILME =
  "{\"data\":{\"title\":{\"ratingsSummary\":{\"aggregateRating\":7.8,\"voteCount\":100}}}}";

static int falhas;
#define CONFERE(c) do { if (!(c)) { printf("FALHOU %s:%d %s\n", __FILE__, __LINE__, #c); falhas++; } } while (0)

int main(int argc, char **argv) {
  int num[16], nota[16], nt = 0, n;
  char cur[64];
  n = imdbep_ler(PAG1, &nt, num, nota, 16, cur, sizeof cur);
  CONFERE(n == 3);
  CONFERE(nt == 95);
  CONFERE(num[0] == 1 && nota[0] == 90);
  CONFERE(num[1] == 2 && nota[1] == 86);
  CONFERE(num[2] == 7 && nota[2] == 0);       // null rating = unrated, not the next one
  CONFERE(!strcmp(cur, "Y3Vyc29yMg=="));
  nt = 0;
  n = imdbep_ler(MINIMA, &nt, num, nota, 16, cur, sizeof cur);
  CONFERE(n == 1 && nt == 81 && num[0] == 5 && nota[0] == 74 && cur[0] == 0);
  { int t[4], e[4], d[4], nn[4];
    n = imdbep_ler_mapa(MAPA, t, e, d, nn, 4, cur, sizeof cur);
    CONFERE(n == 2);
    CONFERE(t[0] == 5 && e[0] == 1 && d[0] == 20211201 && nn[0] == 88);
    CONFERE(t[1] == 5 && e[1] == 2 && nn[1] == 72); }
  nt = 0;
  n = imdbep_ler(FILME, &nt, num, nota, 16, cur, sizeof cur);
  CONFERE(n == 0 && nt == 78 && cur[0] == 0);
  CONFERE(imdbep_nota("tmdb:123", 1, 1) == 0);
  CONFERE(imdbep_nota("tt0903747", 0, 1) == 0);
  if (argc > 2) {
    int i, t = atoi(argv[2]), r = 0;
    for (i = 0; i < 40 && !r; i++) { r = imdbep_nota(argv[1], t, 1); if (!r) usleep(250000); }
    printf("live %s S%dE1 = %d, titulo = %d\n", argv[1], t, r, imdbep_nota_titulo(argv[1]));
    CONFERE(r > 0);
  }
  printf(falhas ? "imdbep: %d falhas\n" : "imdbep: ok\n", falhas);
  return falhas != 0;
}
