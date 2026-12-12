// THE HIGHLIGHT'S ART IS THE FOCUSED TITLE'S, NOT THE PREVIOUS ONE'S (issue #118, 1.4.2).
//
// The hero draw asks, in the SAME frame, for the current art (artA) and the
// previous one (artB, for the fade). Both come from art_by_identity,
// which in automatic mode returns hero_art_url_episode or hero_art_url — and
// both wrote into a single `static char buf[512]`. The second request rewrote
// the text the first was still pointing to: artA became the PREVIOUS one's
// art. In 1.4.1 the draw used the item (artOfItem) and hid this; in
// 1.4.2 drawArtHero started drawing the `path` (ce3e15e), and the Continue
// watching hero showed the previous title's still — or "Carregando
// arte" forever, when the previous one's still had returned 404 (C9, 23/09:
// Brothers after One Piece S23E4).
//
// No window, network or TV: includes src/home.c, like tests/cwremover_home.c.
#include <assert.h>
void art_cache_mark_group(int group2, const char *url, int variant_one, int essential_one, int emUse) {
  (void)group2; (void)url; (void)variant_one; (void)essential_one; (void)emUse; }
void art_cache_clear_refs_group(int group2) { (void)group2; }
void art_cache_stats_request(void) {}
void tex_cache_mark_larg(int group2, const char *url, float larg, int essential_one, int emUse) {
  (void)group2; (void)url; (void)larg; (void)essential_one; (void)emUse; }
#include "../src/home.c"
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
static int stillFailed;
int  tex_failed(const char *u) { return stillFailed && u && strstr(u, "episodes.metahub.space"); }
char *data_read(const char *name_str) { (void)name_str; return NULL; }
void data_mark_dirty(int light) { (void)light; }
const char *lang_subtitle(void) { return ""; }
const char *lang_audio(void) { return ""; }
void lang_account_subtitle(const char *v) { (void)v; }
void lang_account_subtitle2(const char *v) { (void)v; }
void lang_account_audio(const char *v) { (void)v; }
int  lang_favorites_mask(void) { return 0; }
int  profiles_active(void) { return 1; }

int main(void) {
  static CatItem it[4];
  static CatRow fs[1];
  const char *a, *b;
  char expectedA[512];
  int i;
  settings_apply_blob("{\"continueWatchingEnabled\":true}");
  // Two episodes (Continue watching) and two movies without a backdrop, which fall
  // back to the metahub background built from the id — the two paths of the single buffer.
  for (i = 0; i < 4; i++) {
    snprintf(it[i].imdb, sizeof it[i].imdb, "tt%07d", 1000 + i);
    snprintf(it[i].title_text, sizeof it[i].title_text, "S%d", i);
    snprintf(it[i].kind, sizeof it[i].kind, i < 2 ? "series" : "movie");
    snprintf(it[i].poster, sizeof it[i].poster, "https://p.invalid/%d.jpg", i);
    it[i].progress = 40;
  }
  it[0].season = 1; it[0].episode2 = 3;
  it[1].season = 5; it[1].episode2 = 4;
  snprintf(fs[0].key2, sizeof fs[0].key2, "continue_watching");
  snprintf(fs[0].title_text, sizeof fs[0].title_text, "Continue Watching");
  fs[0].ini = 0; fs[0].n = 4;
  cat_set_all(it, 4, fs, 1);

  // The series card uses the episode; movies and an unavailable still keep the
  // title's landscape art. The existing settings key controls the choice.
  a = art_resume_of_item(cat_item(0));
  assert(a && strstr(a, "tt0001000/1/3"));
  a = art_resume_of_item(cat_item(2));
  assert(a && !strcmp(a, it[2].poster));
  stillFailed = 1;
  a = art_resume_of_item(cat_item(0));
  assert(a && !strcmp(a, it[0].poster));
  stillFailed = 0;
  settings_apply_blob("{\"useEpisodeThumbnailsInCw\":false}");
  a = art_resume_of_item(cat_item(0));
  assert(a && !strcmp(a, it[0].poster));
  settings_apply_blob("{\"useEpisodeThumbnailsInCw\":true}");

  // The hero draw order: current, then previous, and only then the use.
  a = art_by_identity(0, 2);
  assert(a && strstr(a, "tt0001000/1/3"));
  snprintf(expectedA, sizeof expectedA, "%s", a);
  b = art_by_identity(1, 2);
  assert(b && strstr(b, "tt0001001/5/4"));
  if (strcmp(a, expectedA)) {
    fprintf(stderr, "artA became the previous one's: %s (expected %s)\n", a, expectedA);
    return 1;
  }
  puts("ok  episodio: a arte do atual sobrevive ao pedido do anterior");

  a = art_by_identity(2, 2);
  assert(a && strstr(a, "tt0001002"));
  snprintf(expectedA, sizeof expectedA, "%s", a);
  b = art_by_identity(3, 2);
  assert(b && strstr(b, "tt0001003"));
  if (strcmp(a, expectedA)) {
    fprintf(stderr, "artA became the previous one's: %s (expected %s)\n", a, expectedA);
    return 1;
  }
  puts("ok  backdrop by id: the current one's art survives the previous one's request");
  puts("heroidentidade: tudo ok");
  return 0;
}
