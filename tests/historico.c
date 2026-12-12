// Parser of Trakt's /sync/history page (historico.c). No network, no SDL.
#include "historico.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "trakt.h"
int trakt_cabecalhos(const char **c, char *a, size_t na, char *k, size_t nk) { (void)c;(void)a;(void)na;(void)k;(void)nk; return 0; }
char *rede_baixar_com(const char *u, int s, const char *const *c) { (void)u;(void)s;(void)c; return NULL; }

// The shape Trakt answers with extended=full (trimmed): episode entries carry
// the episode object FIRST and then the show, both with "title" and "ids".
static const char *CORPO =
  "[{\"id\":9001,\"watched_at\":\"2026-12-11T21:40:00.000Z\",\"action\":\"scrobble\",\"type\":\"episode\","
  "\"episode\":{\"season\":2,\"number\":4,\"title\":\"Day One\",\"ids\":{\"trakt\":1,\"imdb\":\"tt9999001\",\"tmdb\":5},"
  "\"overview\":\"A \\\"quoted\\\" {brace} text\",\"runtime\":52},"
  "\"show\":{\"title\":\"The Last of Us\",\"year\":2023,\"ids\":{\"trakt\":2,\"imdb\":\"tt3581920\",\"tmdb\":100088},\"runtime\":55,"
  "\"genres\":[\"drama\"],\"airs\":{\"day\":\"Sunday\",\"time\":\"21:00\"}}},"
  "{\"id\":9000,\"watched_at\":\"2026-12-10T19:00:00.000Z\",\"action\":\"watch\",\"type\":\"movie\","
  "\"movie\":{\"title\":\"The Dark Knight\",\"year\":2008,\"runtime\":152,\"ids\":{\"trakt\":120,\"imdb\":\"tt0468569\",\"tmdb\":155}}},"
  // a double scrobble of the same episode 30 minutes earlier: dropped
  "{\"id\":8999,\"watched_at\":\"2026-12-11T21:10:00.000Z\",\"action\":\"scrobble\",\"type\":\"episode\","
  "\"episode\":{\"season\":2,\"number\":4,\"title\":\"Day One\",\"ids\":{\"trakt\":1}},"
  "\"show\":{\"title\":\"The Last of Us\",\"year\":2023,\"ids\":{\"trakt\":2,\"imdb\":\"tt3581920\"}}},"
  // a movie with no IMDb id: keyed by TMDB
  "{\"id\":8998,\"watched_at\":\"2026-11-20T12:00:00.000Z\",\"type\":\"movie\","
  "\"movie\":{\"title\":\"Small Film\",\"year\":2025,\"ids\":{\"trakt\":3,\"imdb\":null,\"tmdb\":777}}},"
  // no ids at all: skipped
  "{\"id\":8997,\"watched_at\":\"2026-11-19T12:00:00.000Z\",\"type\":\"movie\","
  "\"movie\":{\"title\":\"Ghost\",\"ids\":{\"trakt\":4}}}]";

int main(void) {
  static HistItem v[HIST_MAX];
  int n, brutos;
  setenv("TZ", "UTC", 1);
  n = historico_ler(CORPO, v, HIST_MAX, &brutos);
  assert(brutos == 5);
  assert(n == 3);
  assert(!v[0].filme && !strcmp(v[0].imdb, "tt3581920"));
  assert(!strcmp(v[0].titulo, "The Last of Us"));
  assert(!strcmp(v[0].nomeEp, "Day One"));
  assert(v[0].temporada == 2 && v[0].episodio == 4);
  assert(v[0].ano == 2023 && v[0].duracao == 52);
  assert(!strcmp(v[0].data, "2026-12-11") && !strcmp(v[0].hora, "21:40"));
  assert(v[1].filme && !strcmp(v[1].imdb, "tt0468569") && !strcmp(v[1].titulo, "The Dark Knight"));
  assert(v[1].ano == 2008 && v[1].duracao == 152 && v[1].nomeEp[0] == 0);
  assert(!strcmp(v[2].imdb, "tmdb:777") && !strcmp(v[2].data, "2026-11-20"));
  assert(historico_ler("[]", v, HIST_MAX, NULL) == 0);
  assert(historico_ler("{\"error\":1}", v, HIST_MAX, NULL) == 0);
  assert(historico_ler(CORPO, v, 1, NULL) == 1);
  // A real rewatch days later is a watch of its own.
  { HistItem a = v[0], b = v[0];
    b.quandoMs -= 3LL * 24 * 3600 * 1000;
    assert(!historico_mesmo(&a, &b));
    b.quandoMs = a.quandoMs - 3600 * 1000;
    assert(historico_mesmo(&a, &b)); }
  puts("historico: ok");
  return 0;
}
