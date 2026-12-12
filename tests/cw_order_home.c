// "SEPARAR FUTUROS" GIVES THEIR OWN ROW ON THE HOME (issue #127). Part of
// tests/cw_order.sh; the pure rule is in tests/cw_order.c and the assembly in
// tests/cwordem_desc.c. Includes src/home.c directly, like
// tests/cwremover_home.c.
//
// What it checks: with the ordering on "Separar futuros", the cards the assembly
// published as futures (cwo_publish_future) leave "Continue watching" and
// appear in a "Proximos episodios" row RIGHT BELOW it; in the other modes the
// row stays whole and the futures one doesn't exist.
#include <assert.h>
// Codex art cache doubles (same as tests/home_layout.c).
void art_cache_mark_group(int group2, const char *url, int variant_one, int essential_one, int emUse) {
  (void)group2; (void)url; (void)variant_one; (void)essential_one; (void)emUse; }
void art_cache_clear_refs_group(int group2) { (void)group2; }
void art_cache_stats_request(void) {}
void tex_cache_mark_larg(int group2, const char *url, float larg, int essential_one, int emUse) {
  (void)group2; (void)url; (void)larg; (void)essential_one; (void)emUse; }
#include "../src/home.c"
#include "../src/cw_order.h"

char *data_read(const char *name_str) { (void)name_str; return NULL; }
int   data_write(const char *name_str, const char *c) { (void)name_str; (void)c; return 1; }
int   data_write_light(const char *name_str, const char *c) { (void)name_str; (void)c; return 1; }
char *data_path(char *dst, unsigned size, const char *name_str) {
  (void)dst; (void)size; (void)name_str; return NULL;
}
int   data_erase(const char *name_str) { (void)name_str; return 1; }
void  data_mark_dirty(int light) { (void)light; }
const char *lang_subtitle(void) { return ""; }
const char *lang_audio(void) { return ""; }
int lang_favorites_mask(void) { return 0; }
void lang_account_subtitle(const char *v) { (void)v; }
void lang_account_subtitle2(const char *v) { (void)v; }
void lang_account_audio(const char *v) { (void)v; }
int   profiles_active(void) { return 1; }
const char *addons_base_by_id(const char *id) { (void)id; return ""; }
const char *addons_name_by_id(const char *id) { (void)id; return ""; }
int  tex_failed(const char *u) { (void)u; return 0; }
int  tex_width_source(const char *u) { (void)u; return 0; }
const char *tex_file(const char *u) { (void)u; return NULL; }
float tex_aspect(const char *u) { (void)u; return 0.0f; }
int  player_is_open(void) { return 0; }
int  detail_is_open(void) { return 0; }
int  trailer_is_open(void) { return 0; }
int  trailer_playing(void) { return 0; }
void ctx_open(int idx_) { (void)idx_; }
void ctx_mark_resumed(void) {}
void see_all_open(const char *b, const char *t, const char *c, const char *ti) {
  (void)b; (void)t; (void)c; (void)ti;
}
void see_all_collection(const ColFolder *f) { (void)f; }
const char *i18n(const char *s) { return s; }
// Changing the ordering in Settings redoes the row through discovery; here the
// assembly doesn't exist, so the request is only counted.
void desc_redo_resume(void) {}

static Uint32 clock_ = 1000;
static void frame_(void) { clock_ += 16; home_update(0.016f, clock_); }

static const Row *inHome(const char *key2) {
  int r;
  for (r = 0; r < nRows; r++) if (!strcmp(rows[r].key2, key2)) return &rows[r];
  return NULL;
}
static int count(const char *key2) {
  int r, q = 0;
  for (r = 0; r < nRows; r++) if (!strcmp(rows[r].key2, key2)) q++;
  return q;
}
static int pos2(const char *key2) {
  int r;
  for (r = 0; r < nRows; r++) if (!strcmp(rows[r].key2, key2)) return r;
  return -1;
}
static const char *card(const Row *f, int c) {
  const CatItem *it = cat_item(rowItemIndex(f, c));
  return it ? it->imdb : "";
}

int main(void) {
  static CatItem it[5];
  static CatRow fs[2];
  const Row *cw, *next;
  const char *fut1[1] = { "tt1:1:2" };
  const char *futAll[3] = { "tt0", "tt1:1:2", "tt2:1:5" };
  int i;
  row_set_limit(ROW_LIMIT_MAX);
  settings_apply_blob("{\"continueWatchingEnabled\":true}");
  for (i = 0; i < 5; i++) {
    snprintf(it[i].title_text, sizeof it[i].title_text, "S%d", i);
    snprintf(it[i].kind, sizeof it[i].kind, "%s", (i == 0 || i > 2) ? "movie" : "series");
  }
  snprintf(it[0].imdb, sizeof it[0].imdb, "tt0");     it[0].progress = 40;
  snprintf(it[1].imdb, sizeof it[1].imdb, "tt1:1:2"); // a seguir, estreia futura
  snprintf(it[2].imdb, sizeof it[2].imdb, "tt2:1:5"); // up next, already aired
  snprintf(it[3].imdb, sizeof it[3].imdb, "tt3");
  snprintf(it[4].imdb, sizeof it[4].imdb, "tt4");
  snprintf(fs[0].key2, sizeof fs[0].key2, "continue_watching");
  snprintf(fs[0].title_text, sizeof fs[0].title_text, "Continue Watching");
  fs[0].ini = 0; fs[0].n = 3;
  snprintf(fs[1].key2, sizeof fs[1].key2, "lista");
  snprintf(fs[1].title_text, sizeof fs[1].title_text, "List");
  snprintf(fs[1].base, sizeof fs[1].base, "https://addon.invalid");
  snprintf(fs[1].catId, sizeof fs[1].catId, "top");
  fs[1].ini = 3; fs[1].n = 2;
  cwo_publish_future(fut1, 1);
  cat_set_all(it, 5, fs, 2);
  frame_(); frame_();

  // DEFAULT: the whole row, without the futures one.
  assert(settings_cw_order() == CWO_DEFAULT);
  cw = inHome("continue_watching");
  assert(cw && cw->n == 3 && !inHome("upcoming_section"));
  puts("ok  padrao: futuro continua em Continuar assistindo");

  settings_apply_blob("{\"continueWatchingSortMode\":\"streaming_style\"}");
  assert(settings_cw_order() == CWO_STREAMING);
  frame_();
  cw = inHome("continue_watching");
  assert(cw && cw->n == 3 && !inHome("upcoming_section"));
  puts("ok  streaming: ainda uma fileira so");

  // SPLIT: the future one leaves and gets a row right below.
  settings_apply_blob("{\"continueWatchingSortMode\":\"split_upcoming\"}");
  assert(settings_cw_order() == CWO_SPLIT);
  frame_();
  cw = inHome("continue_watching");
  next = inHome("upcoming_section");
  assert(cw && next);
  assert(cw->n == 2 && !strcmp(card(cw, 0), "tt0") && !strcmp(card(cw, 1), "tt2:1:5"));
  assert(next->n == 1 && !strcmp(card(next, 0), "tt1:1:2"));
  assert(pos2("upcoming_section") == pos2("continue_watching") + 1);
  assert(!strcmp(next->title_text, "Upcoming"));
  assert(next->kind == cw->kind && !next->seeAll);
  assert(inHome("lista") && inHome("lista")->n == 2);
  assert(!strcmp(card(inHome("lista"), 0), "tt3"));
  puts("ok  separar: futuro numa fileira propria, logo abaixo, lista intacta");

  // THE HOME REASSEMBLED N TIMES GIVES THE SAME HOME. On the owner's C9 (24/09)
  // the log climbed "19 fileiras na tela" -> 20 -> 21 with the catalog stuck at
  // 16, and he saw "Proximos episodios" duplicated. Every path that republishes
  // goes through here several times: a frame with no change, the redo of
  // Continue watching (the same one as early Trakt), reassembly without
  // network, the same set of futures again, a round trip of the Ordering, the
  // whole catalog again.
  { int base = nRows, pos = pos2("upcoming_section"), k;
    assert(count("upcoming_section") == 1);
    for (k = 0; k < 18; k++) {
      switch (k % 6) {
        case 0: frame_(); break;
        case 1: cat_swap_resume(it, 3); frame_(); break;
        case 2: cat_republish_rows(fs, 2); frame_(); break;
        case 3: cwo_publish_future(fut1, 1); cat_swap_resume(it, 3); frame_(); break;
        case 4: settings_apply_blob("{\"continueWatchingSortMode\":\"default\"}"); frame_();
                assert(count("upcoming_section") == 0);
                settings_apply_blob("{\"continueWatchingSortMode\":\"split_upcoming\"}"); frame_(); break;
        case 5: cat_set_all(it, 5, fs, 2); frame_(); break;
      }
      assert(count("upcoming_section") == 1);
      assert(count("continue_watching") == 1);
      assert(pos2("upcoming_section") == pos);
      assert(nRows == base);
    }
    printf("ok  separar: 18 remontagens, %d fileiras e uma so de futuros\n", base);
  }

  // A repeated key coming from below (catalog published with the same row twice)
  // comes out as a single one: the home is idempotent over what arrives.
  { static CatRow dup[3];
    int base = nRows;
    dup[0] = fs[0]; dup[1] = fs[1]; dup[2] = fs[1];
    cat_set_all(it, 5, dup, 3);
    frame_(); frame_();
    assert(count("lista") == 1 && count("upcoming_section") == 1);
    assert(nRows == base);
    cat_set_all(it, 5, fs, 2);
    frame_();
    assert(nRows == base);
    puts("ok  chave repetida no catalogo: uma fileira so");
  }

  // ALL FUTURE: no empty Continue watching header is left.
  cwo_publish_future(futAll, 3);
  cat_swap_resume(it, 3);
  frame_();
  next = inHome("upcoming_section");
  assert(!inHome("continue_watching") && next && next->n == 3);
  puts("ok  separar: so futuros -> so a fileira de futuros");

  // Continue watching OFF takes the futures one with it.
  settings_apply_blob("{\"continueWatchingEnabled\":false}");
  frame_();
  assert(!inHome("continue_watching") && !inHome("upcoming_section"));
  puts("ok  retomada desligada: nenhuma das duas");
  puts("cwordem_home: tudo ok");
  return 0;
}
