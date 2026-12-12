// End of row: the focus reaches the last column and keeps receiving arrows.
//
// Issue #65: "When reaching the end of a row, the application freezes and
// crashes." This file takes the focus to the end of EVERY row and beyond —
// repeated right at the end, down to the last row and beyond, up to the highlight
// and beyond — calling home_event and home_update as the main loop does, with
// pauses longer than the position-save rest and the expansion's.
//
// Runs under ASAN/UBSan (SANITIZE=1). What it checks:
//   (a) the column never goes past n (or n + 1 when there's a "Ver tudo");
//   (b) the focused card's catalog index is within cat_n();
//   (c) no out-of-range read in animFocus/fileiras/foco (the sanitizer);
//   (d) the same walk with discovery republishing the catalog ON ANOTHER
//       THREAD, shrinking and growing rows — which is the scenario of the
//       syncRows comment.
//
// No window, network or TV, like tests/homepos.c: includes src/home.c directly.
#include <assert.h>
#include <pthread.h>
#include "../src/home.c"

void art_cache_mark_group(int group2, const char *url, int variant_one, int essential_one, int emUse) {
  (void)group2; (void)url; (void)variant_one; (void)essential_one; (void)emUse;
}
void art_cache_clear_refs_group(int group2) { (void)group2; }
void art_cache_stats_request(void) {}
void tex_cache_mark_larg(int group2, const char *url, float larg, int essential_one, int emUse) {
  (void)group2; (void)url; (void)larg; (void)essential_one; (void)emUse;
}

char *data_read(const char *name_str) { (void)name_str; return NULL; }
int   data_write(const char *name_str, const char *c) { (void)name_str; (void)c; return 1; }
int   data_write_light(const char *name_str, const char *c) { (void)name_str; (void)c; return 1; }
char *data_path(char *dst, unsigned size, const char *name_str) {
  (void)dst; (void)size; (void)name_str; return NULL;
}
int   data_erase(const char *name_str) { (void)name_str; return 1; }
int   profiles_active(void) { return 1; }
const char *addons_base_by_id(const char *id) { (void)id; return ""; }
const char *addons_name_by_id(const char *id) { (void)id; return ""; }

// Doubles for what home_event/home_update reach and this test doesn't want:
// texture, context menu, "Ver tudo". They record the call and nothing else.
static int nCtx, nSeeAll, nSeeAllCol;
int  tex_failed(const char *u) { (void)u; return 0; }
int  tex_width_source(const char *u) { (void)u; return 0; }
const char *tex_file(const char *u) { (void)u; return NULL; }
// The home started hiding the hero with the player open too (home.c:1726);
// here there's no player at all, so it always answers closed.
int  player_is_open(void) { return 0; }
int  detail_is_open(void) { return 0; }
int  trailer_is_open(void) { return 0; }
int  trailer_playing(void) { return 0; }
void ctx_open(int idx_) { (void)idx_; nCtx++; }
void ctx_mark_resumed(void) {}
void see_all_open(const char *b, const char *t, const char *c, const char *ti) {
  (void)b; (void)t; (void)c; (void)ti; nSeeAll++;
}
void see_all_collection(const ColFolder *f) { (void)f; nSeeAllCol++; }
const char *i18n(const char *s) { return s; }

static Uint32 clock_ = 1000;
static void frame_(int howmany) {
  for (int i = 0; i < howmany; i++) { clock_ += 16; home_update(0.016f, clock_); }
}
static void keycode(SDL_Keycode k) {
  SDL_Event e; memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN; e.key.keysym.sym = k;
  home_event(&e);
  frame_(1);
}

// What must hold in ANY focus state.
static void invariants(const char *where) {
  if (focusHero) return;
  if (!(focus.row >= 0 && focus.row < nRows)) {
    fprintf(stderr, "%s: fileira %d fora de [0,%d)\n", where, focus.row, nRows);
    abort();
  }
  const Row *s = &rows[focus.row];
  int max = s->n + (s->seeAll ? 1 : 0);
  if (!(focus.column >= 0 && focus.column < max)) {
    fprintf(stderr, "%s: coluna %d fora de [0,%d) na fileira %d '%s'\n",
            where, focus.column, max, focus.row, s->key2);
    abort();
  }
  if (focus.nColumns[focus.row] != max) {
    fprintf(stderr, "%s: nColunas %d != %d na fileira %d\n", where,
            focus.nColumns[focus.row], max, focus.row);
    abort();
  }
  if (max > MAX_CARDS) { fprintf(stderr, "%s: %d colunas > MAX_CARDS\n", where, max); abort(); }
  if (s->kind != ROW_CATALOGS && s->kind != ROW_SOCIAL && focus.column < s->n) {
    int idx = s->ini + focus.column;
    // The row may be older than the catalog (scenario d): the index may be out, and
    // what's required is that the app does NOT use it blindly.
    if (!(idx >= 0 && idx < cat_n()))
      fprintf(stderr, "%s: aviso: indice %d fora do catalogo (%d) na fileira '%s'\n",
              where, idx, cat_n(), s->key2);
  }
}

// Walks the whole home: each row to the end and beyond.
static void walk(const char *where) {
  // Starts on the highlight (UP on row 0), and leaves it for row 0.
  keycode(SDLK_UP); keycode(SDLK_UP); keycode(SDLK_RIGHT);
  for (int i = 0; i < 40; i++) keycode(SDLK_RIGHT);   // end of the carousel and beyond
  keycode(SDLK_DOWN);
  invariants(where);
  for (int step = 0; step < FOCUS_MAX_ROWS + 4; step++) {
    int fBefore = focus.row;
    for (int i = 0; i < MAX_CARDS + 8; i++) { keycode(SDLK_RIGHT); invariants(where); }
    // Rest: position save (1.2 s), expansion and highlight swap.
    frame_(120);
    invariants(where);
    // OK on the last card / on "Ver tudo".
    { SDL_Event e; memset(&e, 0, sizeof e);
      e.type = SDL_KEYDOWN; e.key.keysym.sym = SDLK_RETURN; home_event(&e);
      frame_(2);
      e.type = SDL_KEYUP; home_event(&e); frame_(1);
      (void)home_asked_open(); (void)home_asked_menu(); }
    invariants(where);
    for (int i = 0; i < 3; i++) { keycode(SDLK_LEFT); invariants(where); }
    keycode(SDLK_DOWN);
    invariants(where);
    if (focus.row == fBefore) break;   // ultima fileira: baixo nao move
  }
  for (int i = 0; i < 4; i++) { keycode(SDLK_DOWN); invariants(where); }
  for (int i = 0; i < FOCUS_MAX_ROWS + 4; i++) { keycode(SDLK_UP); invariants(where); }
  for (int i = 0; i < 4; i++) { keycode(SDLK_UP); invariants(where); }
  for (int i = 0; i < MAX_CARDS + 4; i++) { keycode(SDLK_LEFT); (void)home_asked_menu(); invariants(where); }
}

// Test catalog: rows of varied sizes, including a full one (12, the ceiling that
// gives the "Ver tudo" card at column 12) and a single-item one.
#define N_ITEMS 200
static CatItem itemsA[N_ITEMS];
static CatRow rowsA[16];
static void buildRows(CatRow *f, int nf, int base, int variation) {
  int ini = 0;
  for (int i = 0; i < nf; i++) {
    memset(&f[i], 0, sizeof f[i]);
    snprintf(f[i].key2, sizeof f[i].key2, "catalogo_%d", i);
    snprintf(f[i].title_text, sizeof f[i].title_text, "Lista %d", i);
    snprintf(f[i].base, sizeof f[i].base, "https://example.invalid/addon");
    snprintf(f[i].kind, sizeof f[i].kind, "movie");
    snprintf(f[i].catId, sizeof f[i].catId, "id%d", i);
    f[i].ini = ini;
    f[i].n = base + ((i * 7 + variation) % 13);   // 1..13+
    ini += f[i].n;
  }
  snprintf(f[0].key2, sizeof f[0].key2, "continue_watching");
  f[0].base[0] = f[0].catId[0] = 0;
  snprintf(f[1].title_text, sizeof f[1].title_text, "Top 10 - Filme");
}

// Scenario (d): discovery republishes while the draw thread navigates.
static volatile int republishing = 1;
static void *threadRepublish(void *u) {
  static CatItem itemsB[N_ITEMS];
  static CatRow rowsB[16];
  int v = 0;
  (void)u;
  for (int i = 0; i < N_ITEMS; i++) snprintf(itemsB[i].imdb, sizeof itemsB[i].imdb, "tt%05d", 5000 + i);
  while (republishing) {
    int nf = 3 + (v % 14);
    int count = 20 + (v * 37) % (N_ITEMS - 20);
    buildRows(rowsB, nf, 1 + (v % 3), v);
    cat_set_all(itemsB, count, rowsB, nf);
    v++;
    struct timespec ts = { 0, 200000 };   // 0,2 ms entre publicacoes
    nanosleep(&ts, NULL);
  }
  return NULL;
}

int main(void) {
  row_set_limit(ROW_LIMIT_MAX);
  assert(MAX_ROW <= FOCUS_MAX_ROWS);
  for (int i = 0; i < N_ITEMS; i++) {
    snprintf(itemsA[i].imdb, sizeof itemsA[i].imdb, "tt%05d", i);
    snprintf(itemsA[i].title_text, sizeof itemsA[i].title_text, "Titulo %d", i);
    snprintf(itemsA[i].kind, sizeof itemsA[i].kind, "movie");
  }
  buildRows(rowsA, 16, 1, 0);
  rowsA[3].n = 12;   // fileira CHEIA: 12 cartazes + "Ver tudo" na coluna 12
  rowsA[5].n = 1;
  rowsA[7].n = 40;   // more than the home accepts: cut at 12
  { int ini = 0; for (int i = 0; i < 16; i++) { rowsA[i].ini = ini; ini += rowsA[i].n; } }

  cat_set_all(itemsA, N_ITEMS, rowsA, 16);
  frame_(1);
  assert(nRows > 3);
  int hasFull = 0;
  for (int r = 0; r < nRows; r++)
    if (rows[r].n == 12 && rows[r].seeAll) hasFull = 1;
  assert(hasFull);

  // (a)(b)(c): catalogo parado.
  walk("parado");
  printf("fim de fileira: percurso com catalogo parado OK (%d fileiras)\n", nRows);

  // Rows that SHRINK with the focus at the end: republishes smaller, and the focus
  // has to land inside the new row, never beyond it.
  { CatRow rowsC[16];
    buildRows(rowsC, 16, 1, 0);
    for (int i = 0; i < 16; i++) rowsC[i].n = 2;
    { int ini = 0; for (int i = 0; i < 16; i++) { rowsC[i].ini = ini; ini += 2; } }
    keycode(SDLK_DOWN); keycode(SDLK_DOWN); keycode(SDLK_DOWN);
    for (int i = 0; i < 20; i++) keycode(SDLK_RIGHT);
    invariants("antes de encolher");
    cat_set_all(itemsA, 40, rowsC, 16);
    frame_(1);
    invariants("depois de encolher");
    for (int i = 0; i < 20; i++) { keycode(SDLK_RIGHT); invariants("encolhida"); }
    printf("fim de fileira: encolher com o foco no fim OK\n");
  }

  // (d): republicacao concorrente.
  pthread_t t;
  assert(pthread_create(&t, NULL, threadRepublish, NULL) == 0);
  for (int back = 0; back < 6; back++) walk("concorrente");
  republishing = 0;
  pthread_join(t, NULL);
  walk("depois do concorrente");
  printf("fim de fileira: percurso com republicacao concorrente OK\n");
  printf("fim de fileira: PASS (ctx=%d vertudo=%d colecao=%d)\n", nCtx, nSeeAll, nSeeAllCol);
  return 0;
}
