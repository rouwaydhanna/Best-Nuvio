// Art priority in the decoration: deterministic metahub BEFORE Cinemeta.
// No network and no SDL — only the pure helper from art_metahub.h.
#include "art_metahub.h"
#include <stdio.h>
#include <string.h>

static int failures = 0;
#define OK(cond, msg) do { if (!(cond)) { printf("FAILED: %s\n", msg); failures++; } } while (0)

int main(void) {
  CatItem d;

  // Movie with only the imdb: builds the three medium URLs (JPEG on this TV).
  memset(&d, 0, sizeof d);
  snprintf(d.imdb, sizeof d.imdb, "%s", "tt0111161");
  OK(art_metahub_fill(&d) == 1, "empty tt gets a poster");
  OK(!strcmp(d.poster,
             "https://images.metahub.space/poster/medium/tt0111161/img"),
     "poster medium");
  OK(!strcmp(d.backdrop,
             "https://images.metahub.space/background/medium/tt0111161/img"),
     "backdrop medium");
  OK(!strcmp(d.logo,
             "https://images.metahub.space/logo/medium/tt0111161/img"),
     "logo medium");

  // Composite episode: cuts at ':' — metahub answers by the plain id.
  memset(&d, 0, sizeof d);
  snprintf(d.imdb, sizeof d.imdb, "%s", "tt0903747:2:4");
  OK(art_metahub_fill(&d) == 1, "episode gets the series art");
  OK(!strcmp(d.poster,
             "https://images.metahub.space/poster/medium/tt0903747/img"),
     "episodio usa id puro");

  // Does not overwrite what the catalog/addon already sent (fast path).
  memset(&d, 0, sizeof d);
  snprintf(d.imdb, sizeof d.imdb, "%s", "tt0111161");
  snprintf(d.poster, sizeof d.poster, "%s", "https://addon.example/p.jpg");
  snprintf(d.backdrop, sizeof d.backdrop, "%s", "https://addon.example/b.jpg");
  OK(art_metahub_fill(&d) == 1, "ja tinha poster");
  OK(!strcmp(d.poster, "https://addon.example/p.jpg"), "poster do addon fica");
  OK(!strcmp(d.backdrop, "https://addon.example/b.jpg"), "fundo do addon fica");
  OK(!strcmp(d.logo,
             "https://images.metahub.space/logo/medium/tt0111161/img"),
     "logo so preenche o buraco");

  // Id without tt (kitsu/anime): metahub does not serve it — do not invent a URL.
  memset(&d, 0, sizeof d);
  snprintf(d.imdb, sizeof d.imdb, "%s", "kitsu:123");
  OK(art_metahub_fill(&d) == 0, "kitsu without metahub");
  OK(!d.poster[0] && !d.backdrop[0] && !d.logo[0], "kitsu intacto");

  printf("%s\n", failures ? "art_metahub: FAILED" : "arte_metahub: ok");
  return failures ? 1 : 0;
}
