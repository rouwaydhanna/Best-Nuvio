// Movies arriving on streaming (src/chegada.c). Run by tests/chegada.sh.
#include "chegada.h"
#include "agenda.h"
#include "dados.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int falhas = 0;
#define CONFERE(c, ...) do { if (!(c)) { falhas++; printf("FALHA: " __VA_ARGS__); printf("\n"); } } while (0)

// The shape TMDB answers for /movie/<id>?append_to_response=release_dates,watch/providers
// (trimmed). "release_dates" also appears nested per country, and the movie's own
// "release_date" sits at the root.
static const char *CORPO_FMT =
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
static char seDigital[200] = "";
static char seProv[300] = "";

static char *falso(const char *url, int segundos, const char *const *cab, int *st) {
  char *c;
  (void)segundos; (void)cab;
  *st = 404;
  if (strstr(url, "/3/find/tt0000001")) {
    *st = 200;
    return strdup("{\"movie_results\":[{\"id\":101,\"title\":\"X\"}],\"tv_results\":[]}");
  }
  if (strstr(url, "/3/find/")) { *st = 200; return strdup("{\"movie_results\":[],\"tv_results\":[]}"); }
  if (strstr(url, "/3/movie/101?")) {
    c = malloc(4096);
    snprintf(c, 4096, CORPO_FMT, 101, seDigital, digitalUS, seProv);
    *st = 200;
    return c;
  }
  return NULL;
}

int main(void) {
  const char *dir = getenv("NUVIO_DADOS");
  char dig[12], prov[64], corpo[4096];
  int flat;
  ChEvento ev[4];
  const char *ids[] = { "tt0000001", "tt0000002" };
  const char *tit[] = { "Movie One", "Unknown" };

  dados_iniciar(".");
  if (!dir || strcmp(dados_dir(), dir)) { printf("FALHA: NUVIO_DADOS\n"); return 1; }
  chegada_rede_teste(falso);
  chegada_esquecer();

  // --- parse ---------------------------------------------------------------
  snprintf(corpo, sizeof corpo, CORPO_FMT, 1, "", "2026-11-28T00:00:00.000Z", "");
  CONFERE(chegada_ler_tmdb(corpo, "SE", dig, sizeof dig, &flat, prov, sizeof prov), "parse SE");
  CONFERE(!strcmp(dig, "2026-11-28"), "SE without type 4 falls back to US: [%s]", dig);
  CONFERE(flat == 0 && !prov[0], "SE has no flatrate yet");
  snprintf(corpo, sizeof corpo, CORPO_FMT, 1,
           ",{\"release_date\":\"2026-12-05T00:00:00.000Z\",\"type\":4},{\"release_date\":\"2026-12-02T00:00:00.000Z\",\"type\":4}",
           "2026-11-28T00:00:00.000Z",
           ",\"flatrate\":[{\"logo_path\":\"/n.jpg\",\"provider_id\":8,\"provider_name\":\"Netflix\"}]");
  chegada_ler_tmdb(corpo, "SE", dig, sizeof dig, &flat, prov, sizeof prov);
  CONFERE(!strcmp(dig, "2026-12-02"), "earliest SE type 4: [%s]", dig);
  CONFERE(flat == 1 && !strcmp(prov, "Netflix"), "SE flatrate Netflix: %d [%s]", flat, prov);
  chegada_ler_tmdb(corpo, "US", dig, sizeof dig, &flat, prov, sizeof prov);
  CONFERE(flat == 0 && !strcmp(dig, "2026-11-28"), "US: rent only is not streaming");
  CONFERE(!chegada_ler_tmdb("{\"id\":1}", "US", dig, sizeof dig, &flat, prov, sizeof prov), "no release_dates = not read");

  // --- events: digital release in the window ---------------------------------
  agenda_definir_hoje("2026-12-09");
  snprintf(digitalUS, sizeof digitalUS, "2026-12-01T00:00:00.000Z");
  chegada_checar_agora(ids, tit, 2, "SE", "k");
  { int q = chegada_eventos(ev, 4);
    CONFERE(q == 1, "one event, got %d", q);
    CONFERE(q >= 1 && ev[0].digital && !strcmp(ev[0].data, "2026-12-01") && !strcmp(ev[0].titulo, "Movie One"),
            "digital event 2026-12-01"); }

  // --- outside the window: nothing ------------------------------------------------
  chegada_esquecer();
  snprintf(digitalUS, sizeof digitalUS, "2026-08-01T00:00:00.000Z");
  chegada_checar_agora(ids, tit, 1, "SE", "k");
  CONFERE(chegada_eventos(ev, 4) == 0, "old digital release gives no notice");

  // --- arrival on a service: only after a check that did not see it -------------
  snprintf(seProv, sizeof seProv, ",\"flatrate\":[{\"provider_id\":8,\"provider_name\":\"Netflix\"}]");
  chegada_checar_agora(ids, tit, 1, "SE", "k");
  { int q = chegada_eventos(ev, 4);
    CONFERE(q == 1 && !ev[0].digital && !strcmp(ev[0].prov, "Netflix"), "arrival on Netflix, got %d", q); }
  // Already streaming at the first check: no notice.
  chegada_esquecer();
  chegada_checar_agora(ids, tit, 1, "SE", "k");
  CONFERE(chegada_eventos(ev, 4) == 0, "streaming at first check is not an arrival");

  // --- disk round trip ---------------------------------------------------------------
  chegada_passo();
  { char *t = dados_ler("streaming-filmes.txt");
    CONFERE(t && strstr(t, "tt0000001\t101\t") && strstr(t, "\tNetflix\t"), "saved: %s", t ? t : "(none)");
    free(t); }

  if (falhas) { printf("%d falha(s)\n", falhas); return 1; }
  printf("chegada: ok\n");
  return 0;
}
