// Movies arriving on streaming (src/arrival.c). Run by tests/arrival.sh.
#include "arrival.h"
#include "schedule.h"
#include "data.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;
#define CHECK(c, ...) do { if (!(c)) { failures++; printf("FAILED: " __VA_ARGS__); printf("\n"); } } while (0)

// The shape TMDB answers for /movie/<id>?append_to_response=release_dates,watch/providers
// (trimmed). "release_dates" also appears nested per country, and the movie's own
// "release_date" sits at the root.
static const char *BODY_FMT =
  "{\"id\":%d,\"title\":\"X\",\"release_date\":\"2026-10-01\","
  "\"production_countries\":[{\"iso_3166_1\":\"US\",\"name\":\"United States\"}],"
  "\"release_dates\":{\"results\":["
    "{\"iso_3166_1\":\"SE\",\"release_dates\":[{\"certification\":\"15\",\"release_date\":\"2026-10-03T00:00:00.000Z\",\"type\":3}%s]},"
    "{\"iso_3166_1\":\"US\",\"release_dates\":[{\"certification\":\"PG-13\",\"release_date\":\"2026-10-01T00:00:00.000Z\",\"type\":3},"
      "{\"certification\":\"\",\"release_date\":\"%s\",\"type\":4}]}]},"
  "\"watch/providers\":{\"results\":{"
    "\"US\":{\"link\":\"x\",\"rent\":[{\"logo_path\":\"/a.jpg\",\"provider_id\":2,\"provider_name\":\"Apple TV\"}]},"
    "\"SE\":{\"link\":\"x\"%s}}}}";

static char digitalUS[40] = "2026-11-28T00:00:00.000Z";
static char ifDigital[200] = "";
static char ifProv[300] = "";

static char *fake(const char *url, int seconds, const char *const *cab, int *st) {
  char *c;
  (void)seconds; (void)cab;
  *st = 404;
  if (strstr(url, "/3/find/tt0000001")) {
    *st = 200;
    return strdup("{\"movie_results\":[{\"id\":101,\"title\":\"X\"}],\"tv_results\":[]}");
  }
  if (strstr(url, "/3/find/")) { *st = 200; return strdup("{\"movie_results\":[],\"tv_results\":[]}"); }
  if (strstr(url, "/3/movie/101?")) {
    c = malloc(4096);
    snprintf(c, 4096, BODY_FMT, 101, ifDigital, digitalUS, ifProv);
    *st = 200;
    return c;
  }
  return NULL;
}

int main(void) {
  const char *dir = getenv("NUVIO_DADOS");
  char dig[12], prov[64], body_text[4096];
  int flat;
  ChEvent ev[4];
  const char *ids[] = { "tt0000001", "tt0000002" };
  const char *ttl[] = { "Movie One", "Unknown" };

  data_start(".");
  if (!dir || strcmp(data_dir(), dir)) { printf("FAILED: NUVIO_DADOS\n"); return 1; }
  arrival_net_test(fake);
  arrival_forget();

  // --- parse ---------------------------------------------------------------
  snprintf(body_text, sizeof body_text, BODY_FMT, 1, "", "2026-11-28T00:00:00.000Z", "");
  CHECK(arrival_read_tmdb(body_text, "SE", dig, sizeof dig, &flat, prov, sizeof prov), "parse SE");
  CHECK(!strcmp(dig, "2026-11-28"), "SE without type 4 falls back to US: [%s]", dig);
  CHECK(flat == 0 && !prov[0], "SE has no flatrate yet");
  snprintf(body_text, sizeof body_text, BODY_FMT, 1,
           ",{\"release_date\":\"2026-12-05T00:00:00.000Z\",\"type\":4},{\"release_date\":\"2026-12-02T00:00:00.000Z\",\"type\":4}",
           "2026-11-28T00:00:00.000Z",
           ",\"flatrate\":[{\"logo_path\":\"/n.jpg\",\"provider_id\":8,\"provider_name\":\"Netflix\"}]");
  arrival_read_tmdb(body_text, "SE", dig, sizeof dig, &flat, prov, sizeof prov);
  CHECK(!strcmp(dig, "2026-11-28"), "the US day, earlier than Sweden's: [%s]", dig);
  CHECK(flat == 1 && !strcmp(prov, "Netflix"), "SE flatrate Netflix: %d [%s]", flat, prov);
  arrival_read_tmdb(body_text, "US", dig, sizeof dig, &flat, prov, sizeof prov);
  CHECK(flat == 0 && !strcmp(dig, "2026-11-28"), "US: rent only is not streaming");
  snprintf(body_text, sizeof body_text, BODY_FMT, 1,
           ",{\"release_date\":\"2026-12-05T00:00:00.000Z\",\"type\":4},{\"release_date\":\"2026-12-02T00:00:00.000Z\",\"type\":4}",
           "2026-12-09T00:00:00.000Z", "");
  arrival_read_tmdb(body_text, "SE", dig, sizeof dig, &flat, prov, sizeof prov);
  CHECK(!strcmp(dig, "2026-12-02"), "Sweden's first day, earlier than the US's: [%s]", dig);
  arrival_read_tmdb("{\"release_dates\":{\"results\":[{\"iso_3166_1\":\"FR\",\"release_dates\":[{\"release_date\":\"2027-01-04T00:00:00.000Z\",\"type\":4}]},"
                    "{\"iso_3166_1\":\"IT\",\"release_dates\":[{\"release_date\":\"2027-01-02T00:00:00.000Z\",\"type\":4}]}]}}",
                    "SE", dig, sizeof dig, &flat, prov, sizeof prov);
  CHECK(!strcmp(dig, "2027-01-02"), "neither has one: the first anywhere: [%s]", dig);
  CHECK(!arrival_read_tmdb("{\"id\":1}", "US", dig, sizeof dig, &flat, prov, sizeof prov), "no release_dates = not read");

  // --- events: digital release in the window ---------------------------------
  schedule_set_today("2026-12-09");
  snprintf(digitalUS, sizeof digitalUS, "2026-12-01T00:00:00.000Z");
  arrival_check_now(ids, ttl, 2, "SE", "k");
  { int q = arrival_events(ev, 4);
    CHECK(q == 1, "one event, got %d", q);
    CHECK(q >= 1 && ev[0].digital && !strcmp(ev[0].data, "2026-12-01") && !strcmp(ev[0].title_text, "Movie One"),
            "digital event 2026-12-01"); }

  // --- outside the window: nothing ------------------------------------------------
  arrival_forget();
  snprintf(digitalUS, sizeof digitalUS, "2026-08-01T00:00:00.000Z");
  arrival_check_now(ids, ttl, 1, "SE", "k");
  CHECK(arrival_events(ev, 4) == 0, "old digital release gives no notice");

  // --- arrival on a service: only after a check that did not see it -------------
  snprintf(ifProv, sizeof ifProv, ",\"flatrate\":[{\"provider_id\":8,\"provider_name\":\"Netflix\"}]");
  arrival_check_now(ids, ttl, 1, "SE", "k");
  { int q = arrival_events(ev, 4);
    CHECK(q == 1 && !ev[0].digital && !strcmp(ev[0].prov, "Netflix"), "arrival on Netflix, got %d", q); }
  // Already streaming at the first check: no notice.
  arrival_forget();
  arrival_check_now(ids, ttl, 1, "SE", "k");
  CHECK(arrival_events(ev, 4) == 0, "streaming at first check is not an arrival");

  // --- disk round trip ---------------------------------------------------------------
  arrival_step();
  { char *t = data_read("streaming-filmes.txt");
    CHECK(t && strstr(t, "tt0000001\t101\t") && strstr(t, "\tNetflix\t"), "saved: %s", t ? t : "(none)");
    free(t); }

  if (failures) { printf("%d failure(s)\n", failures); return 1; }
  printf("chegada: ok\n");
  return 0;
}
