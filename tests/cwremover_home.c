// THE HOME REASSEMBLES IN THE SAME FRAME in which "Remove from Continue
// watching" removes the card. Half of tests/cwremover.sh; the other half
// (published row and redo) is in tests/cwremover.c.
//
// THE DEFECT MEASURED HERE (22/09): syncRows got a short guard by
// counters in 1.4 (cat_revision, row_revision, col_revision, number of rows). The
// removal shrank the window without raising any of them, and the home carried
// on with n=3 on a row that was already n=2: the removed card was covered by
// its neighbor, the last one appeared twice (the orphan slot) and only the next
// republication got it right. No window, network or TV: includes src/home.c
// directly, like tests/fimfileira.c.
#include <assert.h>
// Codex art cache doubles (same as tests/home_layout.c).
void art_cache_mark_group(int group2, const char *url, int variant_one, int essential_one, int emUse) {
  (void)group2; (void)url; (void)variant_one; (void)essential_one; (void)emUse; }
void art_cache_clear_refs_group(int group2) { (void)group2; }
void art_cache_stats_request(void) {}
void tex_cache_mark_larg(int group2, const char *url, float larg, int essential_one, int emUse) {
  (void)group2; (void)url; (void)larg; (void)essential_one; (void)emUse; }
#include "../src/home.c"

char *data_read(const char *name_str) { (void)name_str; return NULL; }
int   data_write(const char *name_str, const char *c) { (void)name_str; (void)c; return 1; }
int   data_write_light(const char *name_str, const char *c) { (void)name_str; (void)c; return 1; }
char *data_path(char *dst, unsigned size, const char *name_str) {
  (void)dst; (void)size; (void)name_str; return NULL;
}
int   data_erase(const char *name_str) { (void)name_str; return 1; }
void  data_mark_dirty(int light) { (void)light; }
// settings_apply_blob (below) talks to langs.c; none of that is part of the
// rule.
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
float tex_aspect(const char *u) { (void)u; return 1.0f; }
int  tex_width_source(const char *u) { (void)u; return 0; }
const char *tex_file(const char *u) { (void)u; return NULL; }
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

static Uint32 clock_ = 1000;
static void frame_(void) { clock_ += 16; home_update(0.016f, clock_); }

static const Row *inHome(const char *key2) {
  int r;
  for (r = 0; r < nRows; r++) if (!strcmp(rows[r].key2, key2)) return &rows[r];
  return NULL;
}
static const char *card(const Row *f, int c) {
  const CatItem *it = cat_item(rowItemIndex(f, c));
  return it ? it->imdb : "";
}

int main(void) {
  static CatItem it[5];
  static CatRow fs[2];
  const Row *cw, *list;
  int i;
  row_set_limit(ROW_LIMIT_MAX);
  // The resume row comes ON from the profile; without a settings file this
  // binary's default turns it off, and the home wouldn't even assemble it.
  settings_apply_blob("{\"continueWatchingEnabled\":true}");
  for (i = 0; i < 5; i++) {
    snprintf(it[i].imdb, sizeof it[i].imdb, "tt%d", i);
    snprintf(it[i].title_text, sizeof it[i].title_text, "S%d", i);
    snprintf(it[i].kind, sizeof it[i].kind, "movie");
    it[i].progress = i < 3 ? 40 : 0;
  }
  snprintf(fs[0].key2, sizeof fs[0].key2, "continue_watching");
  snprintf(fs[0].title_text, sizeof fs[0].title_text, "Continue Watching");
  fs[0].ini = 0; fs[0].n = 3;
  snprintf(fs[1].key2, sizeof fs[1].key2, "lista");
  snprintf(fs[1].title_text, sizeof fs[1].title_text, "List");
  snprintf(fs[1].base, sizeof fs[1].base, "https://addon.invalid");
  snprintf(fs[1].catId, sizeof fs[1].catId, "top");
  fs[1].ini = 3; fs[1].n = 2;
  cat_set_all(it, 5, fs, 2);
  frame_(); frame_();
  cw = inHome("continue_watching");
  assert(cw && cw->n == 3);

  // The gesture: the same call desc_remove_resume makes (ctxmenu.c), and ONE
  // home_update frame later — the frame in which the menu closes.
  assert(cat_remove_resume("tt1") == 1);
  frame_();
  cw = inHome("continue_watching");
  assert(cw);
  if (cw->n != 2) {
    fprintf(stderr, "home still with %d cards in Continue watching (expected 2): "
            "%s %s %s\n", cw->n, card(cw, 0), card(cw, 1), cw->n > 2 ? card(cw, 2) : "");
    return 1;
  }
  assert(!strcmp(card(cw, 0), "tt0") && !strcmp(card(cw, 1), "tt2"));
  list = inHome("lista");
  assert(list && list->n == 2);
  assert(!strcmp(card(list, 0), "tt3") && !strcmp(card(list, 1), "tt4"));
  puts("ok  home rebuilds in the same frame: tt1 out, no repeated card, list intact");

  // The LAST card: the row leaves the home, no empty header is left.
  assert(cat_remove_resume("tt0") == 1 && cat_remove_resume("tt2") == 1);
  frame_();
  assert(!inHome("continue_watching"));
  list = inHome("lista");
  assert(list && !strcmp(card(list, 0), "tt3") && !strcmp(card(list, 1), "tt4"));
  puts("ok  removing the last card removes the row from home");
  puts("cwremover_home: tudo ok");
  return 0;
}
