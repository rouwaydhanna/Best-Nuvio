// HAND-PICKED ART (#142): the table, the per-profile disk, the logout and the
// PRECEDENCE over hero_art.c's automatic policy.
//
// No SDL, no GL and no network: art_choice.c only talks to data.c, and hero_art.c
// receives the table through the registered functions (hero_art_set_choice), in the
// same way main registers them.
//
// WHERE IT WRITES: only in NUVIO_DADOS, and it checks before writing — without
// this the test would write to the ~/.nuvio of whoever runs it.
//
//   bash tests/art_choice.sh
#include "art_choice.h"
#include "hero_art.h"
#include "data.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FALHOU %s:%d  %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)
#define SAME(a, b) do { const char *x_ = (a), *y_ = (b); \
  if (!x_ || !y_ || strcmp(x_, y_)) { printf("FALHOU %s:%d  \"%s\" != \"%s\"\n", __FILE__, __LINE__, \
    x_ ? x_ : "(null)", y_ ? y_ : "(null)"); failures++; } } while (0)

// fake tex_failed: the url that is here "returned 404".
static char dead[512];
static int failedOfLie(const char *u) { return dead[0] && u && !strcmp(u, dead); }

static int fileExists(const char *name_str) {
  char *b = data_read(name_str);
  if (!b) return 0;
  free(b);
  return 1;
}

static CatItem movie(void) {
  CatItem it;
  memset(&it, 0, sizeof it);
  snprintf(it.imdb, sizeof it.imdb, "tt0133093");
  snprintf(it.kind, sizeof it.kind, "movie");
  snprintf(it.title_text, sizeof it.title_text, "Matrix");
  snprintf(it.meta, sizeof it.meta, "1999 · 2 h 16 min");
  snprintf(it.backdrop, sizeof it.backdrop,
           "https://image.tmdb.org/t/p/w1280/catalogo.jpg");
  snprintf(it.logo, sizeof it.logo, "https://image.tmdb.org/t/p/original/logoCat.png");
  return it;
}

static void keys(void) {
  char k[40];
  art_pick_key("tt0903747:2:3", k, sizeof k);  SAME(k, "tt0903747");
  art_pick_key("tt0903747", k, sizeof k);      SAME(k, "tt0903747");
  art_pick_key("kitsu:7442:3", k, sizeof k);   SAME(k, "kitsu:7442");
  art_pick_key("tmdb:m603", k, sizeof k);      SAME(k, "tmdb:m603");
  art_pick_key("", k, sizeof k);               SAME(k, "");
  art_pick_key(NULL, k, sizeof k);             SAME(k, "");
}

static void table(void) {
  art_pick_set_profile(1);
  CHECK(art_pick_n() == 0);
  CHECK(art_pick_bg("tt0133093") == NULL);
  CHECK(art_pick_set_bg("tt0133093", "https://image.tmdb.org/t/p/w1280/escolhido.jpg"));
  SAME(art_pick_bg("tt0133093"), "https://image.tmdb.org/t/p/w1280/escolhido.jpg");
  CHECK(art_pick_logo("tt0133093") == NULL);          // only the background was chosen
  // The SAME choice again changes nothing (and does not write).
  CHECK(!art_pick_set_bg("tt0133093", "https://image.tmdb.org/t/p/w1280/escolhido.jpg"));
  // An episode finds the series' choice.
  CHECK(art_pick_set_logo("tt0903747", "https://image.tmdb.org/t/p/w500/logoSerie.png"));
  SAME(art_pick_logo("tt0903747:5:14"), "https://image.tmdb.org/t/p/w500/logoSerie.png");
  CHECK(art_pick_n() == 2);
  // A strange url does not get in (a corrupted line does not become a texture request).
  CHECK(!art_pick_set_bg("tt1", "javascript:alert(1)"));
  CHECK(!art_pick_set_bg("tt1", "https://nuvio.invalid/arte/fanart/full/tt1/m/1"));
  CHECK(art_pick_n() == 2);
  // AUTOMATIC erases the choice; with both empty the line goes away.
  CHECK(art_pick_set_logo("tt0903747", NULL));
  CHECK(art_pick_logo("tt0903747") == NULL);
  CHECK(art_pick_n() == 1);
  CHECK(!art_pick_set_logo("tt0903747", ""));     // ja era Automatico
  CHECK(art_pick_set_logo("tt0133093", "https://images.metahub.space/logo/medium/tt0133093/img"));
  CHECK(art_pick_n() == 1);
  CHECK(fileExists("arte-escolhida-p1.txt"));
}

static void profiles(void) {
  // PROFILE 2 DOES NOT SEE PROFILE 1'S CHOICE.
  art_pick_set_profile(2);
  CHECK(art_pick_bg("tt0133093") == NULL);
  CHECK(art_pick_set_bg("tt0133093", "https://image.tmdb.org/t/p/w1280/doFilho.jpg"));
  // Going back to 1 RE-READS FROM DISK (cold start of the table).
  art_pick_set_profile(1);
  SAME(art_pick_bg("tt0133093"), "https://image.tmdb.org/t/p/w1280/escolhido.jpg");
  SAME(art_pick_logo("tt0133093"), "https://images.metahub.space/logo/medium/tt0133093/img");
  art_pick_set_profile(2);
  SAME(art_pick_bg("tt0133093"), "https://image.tmdb.org/t/p/w1280/doFilho.jpg");
  // A corrupted line in the file does not bring down the reading of the others.
  CHECK(data_write("arte-escolhida-p3.txt",
    "# nuvio arte v1\n"
    "tt1\tlixo sem protocolo\t\n"
    "\n"
    "tt2\thttps://image.tmdb.org/t/p/w1280/bom.jpg\t\r\n"
    "sem-campos\n"));
  art_pick_set_profile(3);
  CHECK(art_pick_n() == 1);
  SAME(art_pick_bg("tt2"), "https://image.tmdb.org/t/p/w1280/bom.jpg");
}

static void full(void) {
  char id[32], url[128];
  int i;
  art_pick_set_profile(4);
  for (i = 0; i < ART_PICK_MAX; i++) {
    snprintf(id, sizeof id, "tt%07d", i);
    snprintf(url, sizeof url, "https://image.tmdb.org/t/p/w1280/%d.jpg", i);
    CHECK(art_pick_set_bg(id, url));
  }
  CHECK(art_pick_n() == ART_PICK_MAX);
  // Todas achaveis pelo hash.
  for (i = 0; i < ART_PICK_MAX; i++) {
    snprintf(id, sizeof id, "tt%07d", i);
    CHECK(art_pick_bg(id) != NULL);
  }
  // The 161st takes the place of the OLDEST (tt0000000).
  CHECK(art_pick_set_bg("tt9999999", "https://image.tmdb.org/t/p/w1280/nova.jpg"));
  CHECK(art_pick_n() == ART_PICK_MAX);
  CHECK(art_pick_bg("tt0000000") == NULL);
  CHECK(art_pick_bg("tt0000001") != NULL);
  SAME(art_pick_bg("tt9999999"), "https://image.tmdb.org/t/p/w1280/nova.jpg");
}

static void precedence(void) {
  CatItem it = movie(), ep;
  const char *u;
  art_pick_set_profile(5);
  hero_art_set_failed(failedOfLie);
  hero_art_set_choice(art_pick_bg, art_pick_logo);
  hero_art_quality(1);
  // NO CHOICE: the usual rule (the catalog's photo).
  SAME(hero_art_url_highlight(&it, HERO_ART_AUTO, 0), "https://image.tmdb.org/t/p/w1280/catalogo.jpg");
  CHECK(hero_art_url_chosen(&it) == NULL);
  CHECK(hero_art_logo_chosen(&it) == NULL);

  CHECK(art_pick_set_bg("tt0133093", "https://image.tmdb.org/t/p/w1280/escolhido.jpg"));
  CHECK(art_pick_set_logo("tt0133093", "https://image.tmdb.org/t/p/w500/logoEsc.png"));
  // THE CHOICE WINS everywhere on a full screen, whatever the setting.
  SAME(hero_art_url_highlight(&it, HERO_ART_AUTO, 0), "https://image.tmdb.org/t/p/w1280/escolhido.jpg");
  SAME(hero_art_url_highlight(&it, HERO_ART_METAHUB, 0), "https://image.tmdb.org/t/p/w1280/escolhido.jpg");
  SAME(hero_art_url_highlight(&it, HERO_ART_TMDB, 1), "https://image.tmdb.org/t/p/w1280/escolhido.jpg");
  SAME(hero_art_url(&it), "https://image.tmdb.org/t/p/w1280/escolhido.jpg");
  // THE CARD DOES NOT CHANGE: the choice is for full screen.
  SAME(hero_art_url_card_source(&it, HERO_ART_AUTO, 0), "https://image.tmdb.org/t/p/w1280/catalogo.jpg");
  // Size by quality: low w780, high original (only on LG).
  hero_art_quality(0);
  SAME(hero_art_url_chosen(&it), "https://image.tmdb.org/t/p/w780/escolhido.jpg");
  hero_art_quality(2);
#ifdef __EMSCRIPTEN__
  SAME(hero_art_url_chosen(&it), "https://image.tmdb.org/t/p/w1280/escolhido.jpg");
#else
  SAME(hero_art_url_chosen(&it), "https://image.tmdb.org/t/p/original/escolhido.jpg");
#endif
  hero_art_quality(1);
  // The chosen LOGO, at the single size of hero_art_url_logo (w1280 by default),
  // in the detail session, in the hero's observation and in the open card.
  SAME(hero_art_logo_chosen(&it), "https://image.tmdb.org/t/p/w1280/logoEsc.png");
  hero_art_logo_session_start(&it);
  SAME(hero_art_logo_session(&it), "https://image.tmdb.org/t/p/w1280/logoEsc.png");
  SAME(hero_art_logo_session_observe(&it), "https://image.tmdb.org/t/p/w1280/logoEsc.png");
  SAME(hero_art_logo_session_larg(&it, 300.0f), "https://image.tmdb.org/t/p/w1280/logoEsc.png");
  // A Continue Watching EPISODE finds the series/movie choice by id.
  ep = it;
  snprintf(ep.imdb, sizeof ep.imdb, "tt0133093:1:2");
  ep.season = 1; ep.episode2 = 2;
  SAME(hero_art_url_chosen(&ep), "https://image.tmdb.org/t/p/w1280/escolhido.jpg");
  // SUSPENDED (the "Automatico" thumbnail on the choice screen): the rule comes back.
  hero_art_choice_suspend(1);
  SAME(hero_art_url_highlight(&it, HERO_ART_AUTO, 0), "https://image.tmdb.org/t/p/w1280/catalogo.jpg");
  CHECK(hero_art_logo_chosen(&it) == NULL);
  hero_art_choice_suspend(0);
  // A CHOICE THAT RETURNED 404 does not trap the screen: the rule applies, and the disk stays.
  snprintf(dead, sizeof dead, "https://image.tmdb.org/t/p/w1280/escolhido.jpg");
  SAME(hero_art_url_highlight(&it, HERO_ART_AUTO, 0), "https://image.tmdb.org/t/p/w1280/catalogo.jpg");
  CHECK(art_pick_bg("tt0133093") != NULL);
  dead[0] = 0;
  // AUTOMATIC via the screen: the choice goes away and the rule comes back.
  CHECK(art_pick_set_bg("tt0133093", NULL));
  SAME(hero_art_url_highlight(&it, HERO_ART_AUTO, 0), "https://image.tmdb.org/t/p/w1280/catalogo.jpg");
  // Item without imdb, with a TMDB id: the key is "tmdb:m<id>".
  { CatItem t = movie(); char k[64];
    t.imdb[0] = 0; t.tmdb = 603;
    hero_art_id_choice(&t, k, sizeof k);
    SAME(k, "tmdb:m603");
    CHECK(art_pick_set_bg(k, "https://image.tmdb.org/t/p/w1280/pelotmdb.jpg"));
    SAME(hero_art_url_chosen(&t), "https://image.tmdb.org/t/p/w1280/pelotmdb.jpg"); }
  // With no registration (the artehero test runs this way): nothing changes.
  hero_art_set_choice(NULL, NULL);
  CHECK(hero_art_url_chosen(&it) == NULL);
  (void)u;
}

static void logout(void) {
  art_pick_forget();
  CHECK(art_pick_n() == 0);
  CHECK(!fileExists("arte-escolhida-p1.txt"));
  CHECK(!fileExists("arte-escolhida-p2.txt"));
  CHECK(!fileExists("arte-escolhida-p5.txt"));
  art_pick_set_profile(1);
  CHECK(art_pick_bg("tt0133093") == NULL);
}

int main(void) {
  const char *dd;
  data_start("/nao/existe");
  dd = data_dir();
  if (!dd || !strstr(dd, "nuvio-arteesc")) {
    fprintf(stderr, "recuse: NUVIO_DADOS tem de apontar para a pasta temporaria do "
                    "teste (dados_dir = \"%s\")\n", dd ? dd : "");
    return 1;
  }
  keys();
  table();
  profiles();
  full();
  precedence();
  logout();
  if (failures) { printf("%d falha(s)\n", failures); return 1; }
  printf("arteescolha: tudo certo\n");
  return 0;
}
