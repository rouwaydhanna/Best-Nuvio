// EPISODE RANGES SURVIVE THE CATALOG GROWING.
//
// Episodes don't live in a per-title vector: there is a single vector and each
// title keeps a window (epIni, epQtd) over it — the same shape as the rows, and
// the same trap. Whoever appends a title at the END changes nobody's index, so
// nothing there may invalidate the others' windows.
//
// That was the defect: garantirFaixas() zeroed the whole vector and was also
// called by cat_acrescentar and by the batch append. On the TV that wiped the
// OPEN series' episodes as soon as discovery appended any title, and the
// episodes section disappeared from the detail page — the D-pad went from
// "Seasons" straight to the tabs, because a section with zero columns is
// impassable.
//
// WHAT THIS TEST PROVES:
//   1. appending ONE title doesn't touch the episodes of the existing ones;
//   2. appending a BATCH doesn't either;
//   3. the NEW title is born with zero episodes, not realloc garbage;
//   4. replacing the whole catalog (cat_definir_tudo) INVALIDATES everything,
//      because then the indexes really did change — the opposite of the cases
//      above.
//
//   bash tests/cateps.sh
// Besides the ranges, the TMDB EPISODE NOTE test (issue #87) lives here:
// desc_tmdb_enriquecer_temporada is pure over JSON + CatEp, and the way to
// link it is the same as in tests/colfileiras.c — the WHOLE descoberta.c comes
// in via #include and the symbols it asks for (addons, network, trakt...)
// become doubles below. The cat_* are NOT doubles: this file exists exactly
// to exercise catalogo.c's real ones.
#include "../src/seriealias.h"
#include "../src/descoberta.c"
#include "../src/progresso.h"
#include <assert.h>
#include <stdio.h>
#include <unistd.h>

// --- DOUBLES: none takes part in the rule, they only make descoberta.c link --
// (the set is that of tests/colfileiras.c, minus the cat_* — which catalogo.c
// already brings — and plus the ones this test already had)
int         ajustes_idioma_ingles(void) { return 0; }
int   ajustes_cw_ordem(void)               { return 0; }   // Padrao (issue #127)
int   ajustes_cw_mostrar_nao_exibidos(void) { return 1; }
const char *i18n(const char *s)         { return s; }
const char *dados_dir(void)             { return ""; }
const char *sessao_usuario(void)        { return ""; }
int         perfis_ativo(void)          { return 1; }
int         perfis_precisa_escolher(void) { return 0; }
unsigned homeestado_geracao(void) { return 1; }
int homeestado_contexto_valido(void) { return 0; }
int homeestado_tem_fileira(const char *chave) { (void)chave; return 0; }
int homeestado_ordem_fileira(const char *chave) { (void)chave; return -1; }
int homeestado_salvar_se_geracao(const CatFileira *f, int n, unsigned g) {
  (void)f; (void)n; return g == 1;
}
int homeestado_identidade_geracao(unsigned g, char *d, unsigned z, int *p) {
  if (g != 1) return 0;
  if (d && z) d[0] = 0;
  if (p) *p = 1;
  return 1;
}
int arte_reserva_episodios(const char *imdb, const char *corpo) { (void)imdb; (void)corpo; return 0; }
// Context in parts (homeestado.h, 1.4.5): constant here, so nothing changes
// mid-assembly and its end follows the usual path.
void homeestado_contexto(HomeContexto *c) { *c = (HomeContexto){0}; c->perfil = 1; }
int homeestado_mudancas(const HomeContexto *a, const HomeContexto *b) { (void)a; (void)b; return 0; }
const char *homeestado_mudancas_texto(int m, char *b, unsigned t) { (void)m; if (b && t) b[0] = 0; return b; }
int prog_ler(ProgRegistro *saida, int max) { (void)saida; (void)max; return 0; }
int prog_gravar_local(const char *imdb, int t, int e, double p, double d) {
  (void)imdb; (void)t; (void)e; (void)p; (void)d; return 0;
}

void  SDL_Delay(Uint32 ms)                 { usleep(ms * 1000); }
int   ajustes_cw_fonte(void)               { return 0; }
int   ajustes_tmdb_ligado(void)            { return 1; }
int   ajustes_tmdb_basico(void)            { return 0; }
int   ajustes_tmdb_eps(void)               { return 0; }
int   ajustes_tmdb_arte(void)              { return 0; }
int   ajustes_tmdb_elenco(void)            { return 0; }
int   ajustes_tmdb_cw(void)                { return 0; }
const char *ajustes_tmdb_idioma(void)      { return "pt-BR"; }
const char *ajustes_tmdb_chave(void)       { return ""; }
void  fil_gravar_registro(void)            { }
int   fil_podar_catalogos(const char *const *ids, const char *const *bases, int n,
                          int perfilDaLista) {
  (void)ids; (void)bases; (void)n; (void)perfilDaLista; return 0; }
int   fil_addon_novo(const char *id, const char *base) { (void)id; (void)base; return 0; }
int   addons_perfil_da_lista(void)         { return 0; }
int   addons_ativo(int i)                  { (void)i; return 1; }
int   fil_limite(void)                     { return 16; }
int   fil_oculta(const char *c)            { (void)c; return 0; }
int   fil_ligada_local(const char *c)       { (void)c; return 0; }
// Quota-choice doubles (#126): nothing chosen on the TV, and the registry of
// catalogs outside the quota doesn't matter to this test.
int fil_escolhida(const char *c) { (void)c; return -1; }
void fil_registrar_se_couber(const char *c, const char *t, const char *a,
                             const char *tp) { (void)c; (void)t; (void)a; (void)tp; }
void  fil_registrar(const char *c, const char *t, const char *a,
                    const char *tp, int itens) {
  (void)c; (void)t; (void)a; (void)tp; (void)itens;
}
int   fil_tem_ordem(void)                  { return 0; }
int   fil_unir(const char *const *c, int n, int *s, int m) {
  int i; (void)c; for (i = 0; i < n && i < m; i++) s[i] = i; return i;
}
void  marco(const char *n)                 { (void)n; }
void  prog_chave(char *d, unsigned n, const char *c, int t, int e) {
  (void)c; (void)t; (void)e; if (n) d[0] = 0;
}
void  prog_content_id(char *d, unsigned n, const char *i, int *t, int *e) {
  (void)i; (void)t; (void)e; if (n) d[0] = 0;
}
int   prog_por_chave(const char *c, ProgRegistro *s) { (void)c; (void)s; return 0; }
// "Tirar de Continuar assistindo" (desc_tirar_continuar, tests/cwremover.sh).
void  prog_remover(const char *c)          { (void)c; }
void  prog_marcar_removido(const char *i)  { (void)i; }
int   prog_removido_vence(const char *i, long long ms) { (void)i; (void)ms; return 0; }
int   trakt_continuar(CatItem *s, int m)   { (void)s; (void)m; return 0; }
// Simkl (issue #110): no link in the row tests, like Trakt above.
int   simkl_ativo(void)                    { return 0; }
int   simkl_continuar(CatItem *s, int m)   { (void)s; (void)m; return 0; }
int   simkl_e_a_seguir(const char *id)     { (void)id; return 0; }
int   simkl_plantowatch(CatItem *s, int m) { (void)s; (void)m; return 0; }
int   ajustes_salvos_no_simkl(void)        { return 0; }
int   trakt_enfeitar_lote(CatItem *s, int n) { (void)s; (void)n; return 0; }
int   trakt_lista(const char *q, CatItem *s, int m) { (void)q; (void)s; (void)m; return 0; }
int   trakt_social(CatItem *s, int m)      { (void)s; (void)m; return 0; }
const char *nuvem_trakt_cliente(void)      { return ""; }
static int addonTesteAtivo;
int   addons_n(void)                       { return addonTesteAtivo; }
int   addons_tem_catalogo(int i)           { (void)i; return 0; }
int   addons_tem_meta(int i)               { return addonTesteAtivo && i == 0; }
const char *addons_base(int i)             { (void)i; return "https://metadata.example.test"; }
int addons_montar_url(int i, const char *r, char *d, size_t n) {
  (void)i; (void)r; if (n) d[0] = 0; return 0;
}
const char *addons_id_manifesto(int i)     { (void)i; return ""; }
const char *addons_nome(int i)            { (void)i; return "addon"; }
unsigned addons_versao(void)             { return 1; }   // estatico no teste
const char *addons_base_por_id(const char *id) { (void)id; return ""; }
void  addons_manifesto_lido(int i, const char *corpo) { (void)i; (void)corpo; }
static int requisicoesMonstro;
char *rede_baixar(const char *u, int t) {
  (void)t;
  if (strstr(u, "/meta/series/tt13207736.json")) {
    requisicoesMonstro++;
    return strdup("{\"meta\":{\"id\":\"tt13207736\",\"name\":\"Monster\","
                  "\"videos\":["
                  "{\"season\":1,\"episode\":1,\"name\":\"Dahmer\"},"
                  "{\"season\":2,\"episode\":1,\"name\":\"Menendez\"},"
                  "{\"season\":3,\"episode\":1,\"name\":\"Ed Gein\"},"
                  "{\"season\":4,\"episode\":1,\"name\":\"Lizzie Borden\"}]}}");
  }
  if (strstr(u, "/meta/series/tmdb:777.json"))
    return strdup("{\"meta\":{\"id\":\"tmdb:777\",\"imdb_id\":\"tt0000777\",\"name\":\"Exemplo\","
                  "\"videos\":[{\"season\":1,\"episode\":1,\"name\":\"Piloto\"}]}}");
  return NULL;
}
char *rede_baixar_com(const char *u, int t, const char *const *c) {
  (void)c; return rede_baixar(u, t); }

// cat_acrescentar publishes the reserve together with the item. This spy lets
// the test prove both fields without depending on the network or a TMDB
// implementation: the registry itself is exercised in tests/artereserva.c.
static int reservaN;
static char reservaUrls[8][512];
static char reservaIds[8][24];
static int reservaTipos[8];
int arte_reserva_registrar(const char *url, const char *imdb, int poster) {
  if (reservaN < 8) {
    snprintf(reservaUrls[reservaN], sizeof reservaUrls[reservaN], "%s", url);
    snprintf(reservaIds[reservaN], sizeof reservaIds[reservaN], "%s", imdb);
    reservaTipos[reservaN] = poster;
  }
  reservaN++;
  return 1;
}

static CatItem itens[3];

static void montarCatalogo(void) {
  int i;
  memset(itens, 0, sizeof itens);
  for (i = 0; i < 3; i++) {
    snprintf(itens[i].titulo, sizeof itens[i].titulo, "T%d", i);
    snprintf(itens[i].imdb, sizeof itens[i].imdb, "tt%d", i);
    snprintf(itens[i].tipo, sizeof itens[i].tipo, "series");
  }
  cat_definir_tudo(itens, 3, NULL, 0);
}

// Three episodes with recognizable names, so the assertion is about CONTENT and
// not just the count: a vector of the right size holding another series' data
// would pass a test that only counted.
static void publicar(int alvo, const char *prefixo, int quantos) {
  CatEp eps[4];
  int i;
  memset(eps, 0, sizeof eps);
  for (i = 0; i < quantos; i++) {
    eps[i].temporada = 1;
    eps[i].episodio = i + 1;
    snprintf(eps[i].nome, sizeof eps[i].nome, "%s-E%d", prefixo, i + 1);
  }
  cat_definir_episodios(alvo, eps, quantos);
}

static int temEpisodios(int alvo, const char *prefixo, int quantos) {
  int i;
  if (cat_n_episodios(alvo) != quantos) return 0;
  for (i = 0; i < quantos; i++) {
    char esperado[64];
    const CatEp *e = cat_episodio(alvo, i);
    snprintf(esperado, sizeof esperado, "%s-E%d", prefixo, i + 1);
    if (!e || strcmp(e->nome, esperado)) return 0;
  }
  return 1;
}

int main(void) {
  CatItem novo;
  CatItem lote[2];

  // A) A TITLE APPENDED at the end doesn't wipe the episodes of those already
  //    there. This is the case the TV showed: the open series lost its whole
  //    section when discovery brought one more title.
  montarCatalogo();
  publicar(0, "A", 3);
  publicar(2, "C", 2);
  assert(temEpisodios(0, "A", 3));
  memset(&novo, 0, sizeof novo);
  snprintf(novo.titulo, sizeof novo.titulo, "novo");
  { int i = cat_acrescentar(&novo);
    assert(i == 3);
    assert(temEpisodios(0, "A", 3));
    assert(temEpisodios(2, "C", 2));
    // And the newcomer is born EMPTY. realloc doesn't initialize what grew: a
    // garbage epQtd here would make cat_episodio read outside the episode vector.
    assert(cat_n_episodios(i) == 0); }
  puts("ok  acrescentar um titulo preserva as faixas e o novo nasce vazio");

  // B) THE SAME FOR THE BATCH, which is another code path.
  montarCatalogo();
  publicar(1, "B", 4);
  memset(lote, 0, sizeof lote);
  snprintf(lote[0].titulo, sizeof lote[0].titulo, "L0");
  snprintf(lote[1].titulo, sizeof lote[1].titulo, "L1");
  { int idx[2];
    assert(cat_acrescentar_lote(lote, 2, idx) == 2);
    assert(temEpisodios(1, "B", 4));
    assert(cat_n_episodios(idx[0]) == 0 && cat_n_episodios(idx[1]) == 0); }
  puts("ok  acrescentar em lote preserva as faixas");

  // C) TWO APPENDS IN A ROW. The tail zeroed the first time can't be zeroed
  //    again on top of episodes published after it.
  montarCatalogo();
  { int i = cat_acrescentar(&novo);
    publicar(i, "D", 2);
    assert(cat_acrescentar(&novo) >= 0);
    assert(temEpisodios(i, "D", 2)); }
  puts("ok  publicar depois de crescer e crescer de novo mantem o que foi publicado");

  // D) REPLACING THE WHOLE CATALOG INVALIDATES, and it must: the indexes now
  //    point to other titles. It is the exact opposite of (A), which is why
  //    both are in the same file — whoever touches one will read the other.
  montarCatalogo();
  publicar(0, "A", 3);
  assert(temEpisodios(0, "A", 3));
  cat_definir_tudo(itens, 3, NULL, 0);
  assert(cat_n_episodios(0) == 0);
  puts("ok  trocar o catalogo inteiro invalida as faixas");

  // E) ART APPEND: the single-item path must register poster and backdrop
  // exactly like the batch and the full publication. Repeating the same item
  // is allowed by the catalog, but it must reuse the same key in the registry
  // (key deduplication is covered by the art test); here we ensure there is no
  // single-item path that simply forgets the art.
  montarCatalogo();
  { CatItem arte;
    int antes;
    memset(&arte, 0, sizeof arte);
    snprintf(arte.imdb, sizeof arte.imdb, "tt9000001");
    snprintf(arte.poster, sizeof arte.poster, "https://addon/poster/one.jpg");
    snprintf(arte.backdrop, sizeof arte.backdrop, "https://addon/background/one.jpg");
    reservaN = 0;
    assert(cat_acrescentar(&arte) == 3);
    assert(reservaN == 2);
    assert(!strcmp(reservaUrls[0], arte.poster) && !strcmp(reservaIds[0], arte.imdb) && reservaTipos[0] == 1);
    assert(!strcmp(reservaUrls[1], arte.backdrop) && !strcmp(reservaIds[1], arte.imdb) && reservaTipos[1] == 0);
    antes = reservaN;
    assert(cat_acrescentar(&arte) == 4);
    assert(reservaN == antes + 2);
  }
  puts("ok  append unitario registra poster/fundo em novo e repetido item");

  // F) TMDB LOCALIZED PER EPISODE. Matches number and season, replaces
  //    translated name/synopsis without erasing missing fields, and respects
  //    the independent text and ratings settings.
  { CatEp eps2[4];
    const char *json =
      "{\"episodes\":["
      "{\"episode_number\":1,\"crew\":[{\"name\":\"Pessoa\"}],\"name\":\"O início\",\"overview\":\"Sinopse em português\",\"vote_average\":8.3},"
      "{\"episode_number\":2,\"name\":\"\",\"overview\":\"\"},"
      "{\"episode_number\":3,\"name\":\"O final\",\"vote_average\":7.0}]}";
    memset(eps2, 0, sizeof eps2);
    eps2[0].temporada = 1; eps2[0].episodio = 1;
    eps2[1].temporada = 1; eps2[1].episodio = 2;
    eps2[2].temporada = 1; eps2[2].episodio = 3;
    eps2[3].temporada = 2; eps2[3].episodio = 1;
    snprintf(eps2[1].nome, sizeof eps2[1].nome, "Original");
    snprintf(eps2[1].sinopse, sizeof eps2[1].sinopse, "Resumo original");
    assert(desc_tmdb_enriquecer_temporada(json, eps2, 4, 1, 1, 1) == 2);
    assert(!strcmp(eps2[0].nome, "O início"));
    assert(!strcmp(eps2[0].sinopse, "Sinopse em português"));
    assert(eps2[0].nota == 83);          // 8.3 x10
    assert(!strcmp(eps2[1].nome, "Original"));
    assert(!strcmp(eps2[1].sinopse, "Resumo original"));
    assert(eps2[1].nota == 0);
    assert(!strcmp(eps2[2].nome, "O final"));
    assert(eps2[2].nota == 70);
    assert(eps2[3].nota == 0 && !eps2[3].nome[0]);
    // Asking for the wrong season doesn't touch the episodes.
    memset(eps2, 0, sizeof eps2);
    eps2[0].temporada = 1; eps2[0].episodio = 1;
    assert(desc_tmdb_enriquecer_temporada(json, eps2, 1, 2, 1, 1) == 0);
    assert(eps2[0].nota == 0 && !eps2[0].nome[0]);
    assert(desc_tmdb_enriquecer_temporada(json, eps2, 1, 1, 0, 1) == 1);
    assert(eps2[0].nota == 83 && !eps2[0].nome[0]); }
  puts("ok  TMDB complementa episodios localizados sem trocar outros campos");

  // G) The account's addon can offer the translated names without a TMDB key.
  //    The Cinemeta list still rules episode coverage; the supplement only
  //    swaps the pairs found and preserves missing text.
  { CatEp eps2[3] = {0};
    const char *json = "{\"videos\":["
      "{\"season\":1,\"episode\":1,\"name\":\"Piloto\",\"overview\":\"Apresentação da série\"},"
      "{\"season\":1,\"episode\":2,\"name\":\"\"},"
      "{\"season\":2,\"episode\":1,\"name\":\"Outra temporada\"}]}";
    eps2[0].temporada = 1; eps2[0].episodio = 1;
    eps2[1].temporada = 1; eps2[1].episodio = 2;
    eps2[2].temporada = 3; eps2[2].episodio = 1;
    snprintf(eps2[0].nome, sizeof eps2[0].nome, "Pilot");
    snprintf(eps2[1].nome, sizeof eps2[1].nome, "Second episode");
    assert(desc_addon_enriquecer_episodios(json, eps2, 3) == 1);
    assert(!strcmp(eps2[0].nome, "Piloto"));
    assert(!strcmp(eps2[0].sinopse, "Apresentação da série"));
    assert(!strcmp(eps2[1].nome, "Second episode"));
    assert(!eps2[2].nome[0]); }
  puts("ok  addon completa nomes sem chave TMDB nem perder episodios");

  // H) The catalog lists Monster's arcs separately. Each card keeps its own ID,
  // but the episodes and sources belong to tt13207736.
  { CatItem arcos[4] = {0};
    const char *nomes[] = {
      "Monstro: A História de Jeffrey Dahmer",
      "Monstros: Irmãos Menendez: Assassinos dos Pais",
      "Monstro: A História de Ed Gein",
      "Monstro: A História de Lizzie Borden"
    };
    for (int i = 0; i < 4; i++) {
      snprintf(arcos[i].titulo, sizeof arcos[i].titulo, "%s", nomes[i]);
      snprintf(arcos[i].imdb, sizeof arcos[i].imdb, "tmdb:%d", 100 + i);
      snprintf(arcos[i].tipo, sizeof arcos[i].tipo, "series");
      assert(seriealias_aplicar(&arcos[i]));
      assert(arcos[i].temporadaFonte == i + 1);
      assert(!strcmp(cat_id_fonte(&arcos[i]), "tt13207736"));
      assert(strncmp(arcos[i].imdb, "tmdb:", 5) == 0);
    }
    cat_definir_tudo(arcos, 4, NULL, 0);
    for (int i = 0; i < 4; i++) {
      epItem = i; epTemp = i + 1; fioEpVivo = 1;
      buscarEps(NULL);
      assert(cat_n_episodios(i) == 4);
      assert(cat_item(i)->nTemporadas == 4);
      assert(cat_item(i)->temporadaFonte == i + 1);
      assert(!strcmp(cat_item(i)->imdb, arcos[i].imdb));
    }
    assert(requisicoesMonstro == 1);
    CatItem doc = {0};
    snprintf(doc.titulo, sizeof doc.titulo, "Ed Gein: Original Psycho");
    snprintf(doc.tipo, sizeof doc.tipo, "series");
    assert(!seriealias_aplicar(&doc));
  }
  puts("ok  arcos de Monster preservam cards e carregam as quatro temporadas da serie");

  // I) An add-on's own ID keeps the whole prefix in the /meta URL.
  // Cutting at the first ':' made the episode lookup die before the network.
  { CatItem proprio = {0};
    addonTesteAtivo = 1;
    snprintf(proprio.titulo, sizeof proprio.titulo, "Exemplo");
    snprintf(proprio.imdb, sizeof proprio.imdb, "tmdb:777");
    snprintf(proprio.tipo, sizeof proprio.tipo, "series");
    cat_definir_tudo(&proprio, 1, NULL, 0);
    epItem = 0; epTemp = 1; fioEpVivo = 1;
    buscarEps(NULL);
    assert(cat_n_episodios(0) == 1);
    assert(!strcmp(cat_episodio(0, 0)->nome, "Piloto"));
    assert(!strcmp(cat_item(0)->imdb, "tmdb:777"));
    assert(!strcmp(cat_id_fonte(cat_item(0)), "tt0000777"));
    addonTesteAtivo = 0;
  }
  puts("ok  serie com ID proprio recebe episodios do meta do addon");

  puts("cateps: tudo ok");
  return 0;
}
