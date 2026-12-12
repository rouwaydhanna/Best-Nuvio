// The background-art list for the profile selection screen (issue #90).
//
// What this file proves, and which can only be proven without a TV:
//   - empty catalog -> empty list (the screen stays as it was, plain black)
//   - no index outside cat_n(), in any of the three sources
//   - the same seed in the session gives the SAME order (stable draw)
//   - the rotation over time is a pure function, even when SDL_GetTicks
//     wraps around at 2^32
//
// Only src/ps_bg.c + src/catalog.c + src/hero_art.c, with doubles for the
// rest: none of this depends on SDL, network or disk (same reason as
// tests/catcache.sh).
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/ps_bg.h"
#include "../src/catalog.h"
#include "../src/progress.h"

// --- DOUBLES -----------------------------------------------------------------
// catalog.c asks for identity and a writable folder for the disk cache. Here
// nothing is written: the catalog comes in through cat_set_all, in memory.
int settings_lang_english(void) { return 0; }
const char *i18n(const char *s) { return s; }
const char *data_dir(void)      { return ""; }
const char *session_user(void) { return ""; }
int         profiles_active(void)   { return 1; }
const char *desc_genre_pt(const char *g) { return g; }
int prog_read(ProgLog *out2, int max) { (void)out2; (void)max; return 0; }
int prog_write_local(const char *imdb, int t, int e, double p, double d) {
  (void)imdb; (void)t; (void)e; (void)p; (void)d; return 0;
}

// --- APOIO -------------------------------------------------------------------
static void seed(int n, int nRows) {
  static CatItem items[40];
  static CatRow rows_[4];
  int i;
  memset(items, 0, sizeof items);
  memset(rows_, 0, sizeof rows_);
  for (i = 0; i < n && i < (int)(sizeof items / sizeof *items); i++) {
    snprintf(items[i].title_text, sizeof items[i].title_text, "Titulo %d", i);
    snprintf(items[i].backdrop, sizeof items[i].backdrop,
             "https://image.tmdb.org/t/p/w1280/art%d.jpg", i);
    snprintf(items[i].imdb, sizeof items[i].imdb, "tt%07d", i + 1);
    snprintf(items[i].kind, sizeof items[i].kind, "movie");
  }
  if (nRows >= 1) {
    snprintf(rows_[0].key2, sizeof rows_[0].key2, "addon_movie_top");
    rows_[0].ini = 0; rows_[0].n = n < 4 ? n : 4;
  }
  if (nRows >= 2) {
    snprintf(rows_[1].key2, sizeof rows_[1].key2, "addon_series_novos");
    rows_[1].ini = n < 4 ? n : 4; rows_[1].n = n > 4 ? n - 4 : 0;
  }
  cat_set_all(items, n, rows_, nRows);
  ps_bg_clear();
}

static void check(const char *o_that, int ok) {
  printf("%s  %s\n", ok ? "ok " : "FALHA", o_that);
  assert(ok);
}

int main(void) {
  int i;

  // --- EMPTY CATALOG: the screen stays exactly as it was ---------------------
  seed(0, 0);
  ps_bg_ensure("", 0);
  check("catalogo vazio -> lista vazia", ps_bg_n() == 0);
  check("catalogo vazio -> sem url", ps_bg_url(0) == NULL);
  check("posicao negativa nao e indice", ps_bg_index(-1) == -1);

  // --- SOURCE "" : the first ones in the catalog -----------------------------
  seed(25, 2);
  ps_bg_ensure("", 0);
  check("topo do catalogo enche a lista", ps_bg_n() == PS_BG_MAX);
  for (i = 0; i < ps_bg_n(); i++) check("topo em ordem", ps_bg_index(i) == i);
  check("url de arte existe", ps_bg_url(0) != NULL);
  check("url e a arte do item",
          !strcmp(ps_bg_url(3), "https://image.tmdb.org/t/p/w1280/art3.jpg"));
  check("pos fora da faixa nao devolve url", ps_bg_url(PS_BG_MAX) == NULL);

  // Catalog smaller than the list: no invented index.
  seed(3, 1);
  ps_bg_ensure("", 0);
  check("catalogo de 3 -> lista de 3", ps_bg_n() == 3);

  // --- SOURCE "*" : STABLE draw in the session -------------------------------
  seed(25, 2);
  ps_bg_ensure("*", 12345u);
  {
    int first[PS_BG_MAX], n = ps_bg_n();
    check("sorteio enche a lista", n == PS_BG_MAX);
    for (i = 0; i < n; i++) first[i] = ps_bg_index(i);
    // Mesma semente, mesma chamada: nada remonta e nada muda.
    ps_bg_ensure("*", 12345u);
    for (i = 0; i < n; i++) check("mesma semente, mesma ordem",
                                    ps_bg_index(i) == first[i]);
    // No repetition and inside the catalog — the partial Fisher-Yates guarantees
    // both, and it is precisely what a naive draw with % gets wrong.
    for (i = 0; i < n; i++) {
      int j;
      check("indice dentro do catalogo",
              ps_bg_index(i) >= 0 && ps_bg_index(i) < cat_n());
      for (j = i + 1; j < n; j++) check("sem titulo repetido",
                                          ps_bg_index(i) != ps_bg_index(j));
    }
  }
  // Semente diferente sorteia outra coisa (senao "aleatorio" era enfeite).
  {
    int before = ps_bg_index(0);
    int changed = 0;
    ps_bg_ensure("*", 999u);
    for (i = 0; i < ps_bg_n(); i++) if (ps_bg_index(i) != before) changed = 1;
    check("semente diferente muda a lista", changed);
  }

  // --- SOURCE = row key ------------------------------------------------------
  seed(25, 2);
  ps_bg_ensure("addon_movie_top", 0);
  check("fileira escolhida da os itens dela", ps_bg_n() == 4);
  for (i = 0; i < ps_bg_n(); i++)
    check("fileira: indices na janela dela", ps_bg_index(i) == i);

  // A key that does not exist is NOT an error: it falls back to automatic, as
    // on the home.
  ps_bg_ensure("addon_que_nao_existe", 0);
  check("chave ausente cai no topo do catalogo", ps_bg_n() == PS_BG_MAX);
  check("chave ausente: topo em ordem", ps_bg_index(0) == 0);

  // The catalog shrinking must not leave a stale index behind.
  ps_bg_ensure("addon_movie_top", 0);
  seed(2, 1);
  ps_bg_ensure("addon_movie_top", 0);
  for (i = 0; i < ps_bg_n(); i++)
    check("catalogo menor: indice ainda valido",
            ps_bg_index(i) >= 0 && ps_bg_index(i) < cat_n());

  // --- ROTACAO NO TEMPO (funcao pura) ---------------------------------------
  check("tempo: lista vazia fica em 0", ps_bg_pos_no_time(9999, 0, 7000, 0) == 0);
  check("tempo: intervalo 0 nao divide", ps_bg_pos_no_time(9999, 0, 0, 5) == 0);
  check("tempo: antes do primeiro passo", ps_bg_pos_no_time(6999, 0, 7000, 5) == 0);
  check("tempo: primeiro passo", ps_bg_pos_no_time(7000, 0, 7000, 5) == 1);
  check("tempo: quarto passo", ps_bg_pos_no_time(28000, 0, 7000, 5) == 4);
  check("tempo: da a volta na lista", ps_bg_pos_no_time(35000, 0, 7000, 5) == 0);
  check("tempo: inicio deslocado", ps_bg_pos_no_time(10000, 3000, 7000, 5) == 1);
  // SDL_GetTicks goes past 2^32 after 49 days of the TV being on. Unsigned
  // subtraction stays correct across the wrap; in int it would be negative.
  check("tempo: sobrevive a volta do contador",
          ps_bg_pos_no_time(1000u, 0xFFFFFFFFu - 6000u, 7000, 5) == 1);

  puts("psfundo: tudo ok");
  return 0;
}
