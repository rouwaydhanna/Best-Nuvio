// THE HIGHLIGHT'S ART IS THE FOCUSED TITLE'S, NOT THE PREVIOUS ONE'S (issue #118, 1.4.2).
//
// The hero draw asks, in the SAME frame, for the current art (arteA) and the
// previous one (arteB, for the fade). Both come from arte_por_identidade,
// which in automatic mode returns artehero_url_episodio or artehero_url — and
// both wrote into a single `static char buf[512]`. The second request rewrote
// the text the first was still pointing to: arteA became the PREVIOUS one's
// art. In 1.4.1 the draw used the item (arteDoItem) and hid this; in
// 1.4.2 desenhaArteHero started drawing the `path` (ce3e15e), and the Continue
// watching hero showed the previous title's still — or "Carregando
// arte" forever, when the previous one's still had returned 404 (C9, 23/09:
// Brothers after One Piece S23E4).
//
// No window, network or TV: includes src/home.c, like tests/cwremover_home.c.
#include <assert.h>
void cachearte_marcar_grupo(int grupo, const char *url, int variante, int essencial, int emUso) {
  (void)grupo; (void)url; (void)variante; (void)essencial; (void)emUso; }
void cachearte_limpar_referencias_grupo(int grupo) { (void)grupo; }
void cachearte_estatisticas_pedir(void) {}
void tex_cache_marcar_larg(int grupo, const char *url, float larg, int essencial, int emUso) {
  (void)grupo; (void)url; (void)larg; (void)essencial; (void)emUso; }
#include "../src/home.c"
int  tex_largura_fonte(const char *u) { (void)u; return 0; }
const char *tex_arquivo(const char *u) { (void)u; return NULL; }
int  player_aberto(void) { return 0; }
int  detail_aberto(void) { return 0; }
int  trailer_aberto(void) { return 0; }
int  trailer_tocando(void) { return 0; }
void ctx_abrir(int indice) { (void)indice; }
void ctx_marcar_retomada(void) {}
void vertudo_abrir(const char *b, const char *t, const char *c, const char *ti) {
  (void)b; (void)t; (void)c; (void)ti;
}
void vertudo_colecao(const ColFolder *f) { (void)f; }
const char *i18n(const char *s) { return s; }
static int stillFalhou;
int  tex_falhou(const char *u) { return stillFalhou && u && strstr(u, "episodes.metahub.space"); }
char *dados_ler(const char *nome) { (void)nome; return NULL; }
void dados_marcar_sujo(int leve) { (void)leve; }
const char *ling_legenda(void) { return ""; }
const char *ling_audio(void) { return ""; }
void ling_conta_legenda(const char *v) { (void)v; }
void ling_conta_legenda2(const char *v) { (void)v; }
void ling_conta_audio(const char *v) { (void)v; }
int  ling_favoritos_mascara(void) { return 0; }
int  perfis_ativo(void) { return 1; }

int main(void) {
  static CatItem it[4];
  static CatFileira fs[1];
  const char *a, *b;
  char esperadoA[512];
  int i;
  ajustes_aplicar_blob("{\"continueWatchingEnabled\":true}");
  // Two episodes (Continue watching) and two movies without a backdrop, which fall
  // back to the metahub background built from the id — the two paths of the single buffer.
  for (i = 0; i < 4; i++) {
    snprintf(it[i].imdb, sizeof it[i].imdb, "tt%07d", 1000 + i);
    snprintf(it[i].titulo, sizeof it[i].titulo, "T%d", i);
    snprintf(it[i].tipo, sizeof it[i].tipo, i < 2 ? "series" : "movie");
    snprintf(it[i].poster, sizeof it[i].poster, "https://p.invalid/%d.jpg", i);
    it[i].progresso = 40;
  }
  it[0].temporada = 1; it[0].episodio = 3;
  it[1].temporada = 5; it[1].episodio = 4;
  snprintf(fs[0].chave, sizeof fs[0].chave, "continue_watching");
  snprintf(fs[0].titulo, sizeof fs[0].titulo, "Continuar assistindo");
  fs[0].ini = 0; fs[0].n = 4;
  cat_definir_tudo(it, 4, fs, 1);

  // The series card uses the episode; movies and an unavailable still keep the
  // title's landscape art. The existing settings key controls the choice.
  a = arte_continuar_do_item(cat_item(0));
  assert(a && strstr(a, "tt0001000/1/3"));
  a = arte_continuar_do_item(cat_item(2));
  assert(a && !strcmp(a, it[2].poster));
  stillFalhou = 1;
  a = arte_continuar_do_item(cat_item(0));
  assert(a && !strcmp(a, it[0].poster));
  stillFalhou = 0;
  ajustes_aplicar_blob("{\"useEpisodeThumbnailsInCw\":false}");
  a = arte_continuar_do_item(cat_item(0));
  assert(a && !strcmp(a, it[0].poster));
  ajustes_aplicar_blob("{\"useEpisodeThumbnailsInCw\":true}");

  // The hero draw order: current, then previous, and only then the use.
  a = arte_por_identidade(0, 2);
  assert(a && strstr(a, "tt0001000/1/3"));
  snprintf(esperadoA, sizeof esperadoA, "%s", a);
  b = arte_por_identidade(1, 2);
  assert(b && strstr(b, "tt0001001/5/4"));
  if (strcmp(a, esperadoA)) {
    fprintf(stderr, "arteA virou a do anterior: %s (esperado %s)\n", a, esperadoA);
    return 1;
  }
  puts("ok  episodio: a arte do atual sobrevive ao pedido do anterior");

  a = arte_por_identidade(2, 2);
  assert(a && strstr(a, "tt0001002"));
  snprintf(esperadoA, sizeof esperadoA, "%s", a);
  b = arte_por_identidade(3, 2);
  assert(b && strstr(b, "tt0001003"));
  if (strcmp(a, esperadoA)) {
    fprintf(stderr, "arteA virou a do anterior: %s (esperado %s)\n", a, esperadoA);
    return 1;
  }
  puts("ok  fundo pelo id: a arte do atual sobrevive ao pedido do anterior");
  puts("heroidentidade: tudo ok");
  return 0;
}
