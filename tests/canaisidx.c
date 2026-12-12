// #37: a channel (FrostView, Stremio type "channel") was clicked and opened ANOTHER channel,
// with "source error" right after. The cause lives in sameTitle() (catalog.c):
// it compares ids only UP TO THE FIRST ':', a rule designed for "tt1234567:2:1"
// (season:episode). A channel id is "cs:channel:<hash>" — the ':' falls right
// after the TWO-letter prefix, so EVERY channel truncated to "cs" and
// cat_index_by_imdb() always returned the catalog's FIRST channel,
// no matter which was clicked.
//
// This test proves the two ends demanded by the report:
//   (a) two channels with DISTINCT ids, with no "tt" prefix (hence without the
//       season:episode rule), do NOT collide in cat_index_by_imdb — each
//       finds ITS own index.
//   (b) the behavior of an IMDb id with a season:episode suffix, which the
//       function exists to serve, remains intact.
//
// Only src/catalog.c is linked, with doubles for the rest — same reason as
// tests/catcache.c and tests/cat_order.c: cache and progress do not matter here.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/catalog.h"
#include "../src/progress.h"

int settings_lang_english(void) { return 0; }
const char *i18n(const char *s) { return s; }
const char *data_dir(void)     { return "/tmp"; }
// trend.c (pulled in by catalog.c) records the order history: here there is no
// disk or history — the doubles say "no folder" and "nothing recorded".
char *data_path(char *dst, unsigned size, const char *name_str) { (void)dst; (void)size; (void)name_str; return 0; }
int   data_write_light(const char *name_str, const char *content) { (void)name_str; (void)content; return 0; }
char *data_read(const char *name_str) { (void)name_str; return 0; }
const char *session_user(void){ return "teste"; }
int         profiles_active(void)  { return 1; }
const char *desc_genre_pt(const char *g) { return g; }
int prog_read(ProgLog *out2, int max) { (void)out2; (void)max; return 0; }
int prog_write_local(const char *imdb, int t, int e, double p, double d) {
  (void)imdb; (void)t; (void)e; (void)p; (void)d; return 0;
}

static int failures;
static void check(const char *o_that, int ok) {
  printf("  %-66s %s\n", o_that, ok ? "ok" : "FALHOU");
  if (!ok) failures++;
}

static void seed(CatItem *items, int n, const char *imdbs[]) {
  CatRow row_i;
  int i;
  memset(items, 0, sizeof(CatItem) * (size_t)n);
  memset(&row_i, 0, sizeof row_i);
  for (i = 0; i < n; i++) {
    snprintf(items[i].imdb, sizeof items[i].imdb, "%s", imdbs[i]);
    snprintf(items[i].kind, sizeof items[i].kind, "channel");
    snprintf(items[i].title_text, sizeof items[i].title_text, "Canal %d", i);
  }
  snprintf(row_i.title_text, sizeof row_i.title_text, "Channels");
  row_i.n = n;
  cat_set_all(items, n, &row_i, 1);
}

int main(void) {
  CatItem items[4];
  // Three channels from the SAME FrostView addon: identical "cs:channel:" prefix,
  // distinct hash afterward. It is exactly the shape measured in the real manifest.
  // imdb[16] in the catalog (14 useful + NUL): "cs:channel:" already takes 11, leaving only
  // 1 byte to differentiate — enough to prove the collision, which is
  // exactly where it bit.
  // REAL FROSTVIEW IDS, LONG ON PURPOSE. With CatItem.imdb[16] the
  // three were cut at "cs:channel:glob" and became the same item — that was the "jump
  // to another channel" measured on the Mac with the owner's account (#37). A short id here
  // would pass without covering the defect.
  const char *channels[] = {
    "cs:channel:globo-tv-integracao-ituiutaba",
    "cs:channel:globo-tv-liberal-maraba",
    "cs:channel:globo-tv-sao-francisco",
  };
  seed(items, 3, channels);

  int i0 = cat_index_by_imdb(channels[0]);
  int i1 = cat_index_by_imdb(channels[1]);
  int i2 = cat_index_by_imdb(channels[2]);
  check("canal 0 acha o proprio indice", i0 == 0);
  check("canal 1 acha o proprio indice (nao o 0)", i1 == 1);
  check("canal 2 acha o proprio indice (nao o 0 nem o 1)", i2 == 2);
  check("os tres indices sao DIFERENTES entre si",
          i0 != i1 && i1 != i2 && i0 != i2);

  // The season:episode rule, which sameTitle() exists to serve,
  // keeps working for a real IMDb id.
  {
    CatItem series[2];
    const char *ids[] = { "tt1234567:2:1", "tt7654321:1:1" };
    seed(series, 2, ids);
    int found = cat_index_by_imdb("tt1234567");
    check("id de IMDb ainda casa sem o sufixo temporada:episodio",
            found == 0);
  }

  // SERIES WITH A NON-IMDB ID. The ":season:episode" suffix is the only one
  // this code creates, so it is the discriminator — not the "tt" prefix.
  // With the rule tied to "tt", "kitsu:12345:2:1" stopped matching the title
  // "kitsu:12345"; with the blind cut at the first ':' it matched ANY
  // other "kitsu:...", which is the same defect as the channels.
  {
    CatItem anime[2];
    const char *ids[] = { "kitsu:12345:2:1", "kitsu:99999:1:1" };
    seed(anime, 2, ids);
    check("serie sem id de IMDb casa com o proprio titulo",
            cat_index_by_imdb("kitsu:12345") == 0);
    check("e nao casa com outra serie do mesmo provedor",
            cat_index_by_imdb("kitsu:99999") == 1);
  }

  if (failures) { printf("FALHOU: %d checagem(ns)\n", failures); return 1; }
  puts("PASS: canais com ids distintos nao colidem em cat_indice_por_imdb; "
       "id de IMDb com temporada:episodio continua casando.");
  return 0;
}
