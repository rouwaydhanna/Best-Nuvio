// Parser of Trakt's /sync/history page (history.c). No network, no SDL.
#include "history.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "trakt.h"
int trakt_headers(const char **c, char *a, size_t in, char *k, size_t nk) { (void)c;(void)a;(void)in;(void)k;(void)nk; return 0; }
char *net_download_with(const char *u, int s, const char *const *c) { (void)u;(void)s;(void)c; return NULL; }

// The shape Trakt answers with extended=full (trimmed): episode entries carry
// the episode object FIRST and then the show, both with "title" and "ids".
static const char *BODY =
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
  int n, raw;
  setenv("TZ", "UTC", 1);
  n = history_read(BODY, v, HIST_MAX, &raw);
  assert(raw == 5);
  assert(n == 3);
  assert(!v[0].movie && !strcmp(v[0].imdb, "tt3581920"));
  assert(!strcmp(v[0].title_text, "The Last of Us"));
  assert(!strcmp(v[0].nameEp, "Day One"));
  assert(v[0].season == 2 && v[0].episode2 == 4);
  assert(v[0].year == 2023 && v[0].duration == 52);
  assert(!strcmp(v[0].data, "2026-12-11") && !strcmp(v[0].hour, "21:40"));
  assert(v[1].movie && !strcmp(v[1].imdb, "tt0468569") && !strcmp(v[1].title_text, "The Dark Knight"));
  assert(v[1].year == 2008 && v[1].duration == 152 && v[1].nameEp[0] == 0);
  assert(!strcmp(v[2].imdb, "tmdb:777") && !strcmp(v[2].data, "2026-11-20"));
  assert(history_read("[]", v, HIST_MAX, NULL) == 0);
  assert(history_read("{\"error\":1}", v, HIST_MAX, NULL) == 0);
  assert(history_read(BODY, v, 1, NULL) == 1);
  // A real rewatch days later is a watch of its own.
  { HistItem a = v[0], b = v[0];
    b.whenMs -= 3LL * 24 * 3600 * 1000;
    assert(!history_same(&a, &b));
    b.whenMs = a.whenMs - 3600 * 1000;
    assert(history_same(&a, &b)); }
  puts("historico: ok");
  return 0;
}
