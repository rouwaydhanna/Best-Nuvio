// ISSUE #18 — CATALOG INSIDE A COLLECTION BECOMING A STRAY ROW ON THE HOME.
//
// Reproduces the reporter's scenario, who kept seeing the defect after
// v1.0.11: his collections are pushed by the Xperience web app and arrive
// through the ACCOUNT, not the package. An account source declares `addonId`
// and does NOT declare a URL — the URL only exists after someone has read that
// addon's manifest, and at startup that happens AFTER sync has stored the
// collection.
//
// The test runs the real assembly (montar(), via desc_iniciar) against a fake
// network, with the same sequence measured on the TV:
//   1. sync delivers the collections  -> col_definir_json with the probe still mute
//   2. assembly reads the manifest    -> only now does addons_base_por_id know the URL
//   3. assembly filters               -> col_por_catalogo must still match
//
// Without the fix, step 3 doesn't match and the collection's catalogs become rows.
#include <assert.h>
#include <unistd.h>
#include "../src/descoberta.c"

// ------------------------------------------------------------------ o addon
#define BASE "https://xperience.example/abc"
#define AID  "app.xperience.demo"

static int sondaLeu;          // addons_manifesto_lido ja passou?
static int limiteFileiras = 16;
static int addonAtivo = 1;

// Six catalogs: four inside the collection, two loose. The order puts the
// collection's ones FIRST on purpose — that's how Xperience declares its own,
// and it's what makes the ceiling get spent on the wrong ones.
static const char *MANIFESTO =
  "{\"id\":\"" AID "\",\"name\":\"Xperience\",\"resources\":[\"catalog\"],\"catalogs\":["
  "{\"type\":\"movie\",\"id\":\"col_a\",\"name\":\"Col A\"},"
  "{\"type\":\"movie\",\"id\":\"col_b\",\"name\":\"Col B\"},"
  "{\"type\":\"series\",\"id\":\"col_c\",\"name\":\"Col C\"},"
  "{\"type\":\"movie\",\"id\":\"col_d\",\"name\":\"Col D\"},"
  "{\"type\":\"movie\",\"id\":\"solto_a\",\"name\":\"Solto A\"},"
  "{\"type\":\"movie\",\"id\":\"solto_b\",\"name\":\"Solto B\"}]}";

// The account's collection, in the shape of the web's collectionsStore.js:
// `addonId` and no `addonBaseUrl`. This is what the Xperience web app pushes.
static const char *COLECAO_DA_CONTA =
  "{\"collections\":[{\"id\":\"c9\",\"title\":\"Minha selecao\",\"folders\":["
  "{\"id\":\"f1\",\"title\":\"Pasta 1\",\"sources\":["
  "{\"provider\":\"addon\",\"addonId\":\"" AID "\",\"type\":\"movie\",\"catalogId\":\"col_a\"},"
  "{\"provider\":\"addon\",\"addonId\":\"" AID "\",\"type\":\"movie\",\"catalogId\":\"col_b\"}]},"
  "{\"id\":\"f2\",\"title\":\"Pasta 2\",\"sources\":["
  "{\"provider\":\"addon\",\"addonId\":\"" AID "\",\"type\":\"series\",\"catalogId\":\"col_c\"},"
  "{\"provider\":\"addon\",\"addonId\":\"" AID "\",\"type\":\"movie\",\"catalogId\":\"col_d\"}]}"
  "]}]}";

int   addons_n(void)              { return addonAtivo; }
int   addons_tem_catalogo(int i)   { (void)i; return addonAtivo; }
const char *addons_base(int i)    { (void)i; return BASE; }
const char *addons_id_manifesto(int i) { (void)i; return ""; }
const char *addons_nome(int i)              { (void)i; return "addon"; }
unsigned addons_versao(void)        { return 1; }   // static in the test: no list swap
const char *addons_base_por_id(const char *id) {
  if (!sondaLeu) return "";       // exactly what addons.c does before the probe
  return id && !strcmp(id, AID) ? BASE : "";
}
void addons_manifesto_lido(int i, const char *corpo) { (void)i; (void)corpo; sondaLeu = 1; }

// ------------------------------------------------------------------ a rede
static int pedidosDeCatalogo;
static int snapshotValido, snapshotTem;
char *rede_baixar(const char *url, int t) {
  (void)t;
  if (strstr(url, "/manifest.json")) return strdup(MANIFESTO);
  if (strstr(url, "/catalog/")) {
    pedidosDeCatalogo++;
    return strdup("{\"metas\":[{\"id\":\"tt1\",\"name\":\"Um\",\"poster\":\"1.jpg\"},"
                  "{\"id\":\"tt2\",\"name\":\"Dois\",\"poster\":\"2.jpg\"}]}");
  }
  return NULL;
}

// ------------------------------------------------------- what the home receives
static CatFileira publicadas[CAT_FIL_MAX];
static int nPublicadas;
static void guardar(const CatFileira *f, int n) {
  if (n > CAT_FIL_MAX) n = CAT_FIL_MAX;
  memcpy(publicadas, f, sizeof(CatFileira) * (size_t)n);
  nPublicadas = n;
}
void cat_definir_tudo(const CatItem *l, int q, const CatFileira *f, int n) {
  (void)l; (void)q; guardar(f, n);
}
void cat_republicar_fileiras(const CatFileira *f, int n) { guardar(f, n); }

// ------------------------------------------------------------------ o resto
void  SDL_Delay(Uint32 ms)                 { usleep(ms * 1000); }
int   ajustes_cw_fonte(void)               { return 0; }
int   ajustes_cw_ordem(void)               { return 0; }   // Padrao (issue #127)
int   ajustes_cw_mostrar_nao_exibidos(void) { return 1; }
int   ajustes_idioma_ingles(void)          { return 0; }
unsigned homeestado_geracao(void) { return 1; }
int homeestado_contexto_valido(void) { return snapshotValido; }
int homeestado_tem_fileira(const char *chave) { return snapshotTem && chave && !strcmp(chave, "old-row"); }
int homeestado_ordem_fileira(const char *chave) { (void)chave; return -1; }
void homeestado_salvar(const CatFileira *f, int n) { (void)f; (void)n; }
int homeestado_salvar_se_geracao(const CatFileira *f, int n, unsigned g) { (void)f; (void)n; return g == 1; }
int homeestado_identidade_geracao(unsigned g, char *d, unsigned z, int *p) {
  if (g != 1) return 0;
  if (d && z) snprintf(d, z, ""); if (p) *p = 1; return 1;
}
const char *sessao_usuario(void) { return ""; }
// Context in parts (homeestado.h, 1.4.5): constant here, so nothing changes
// mid-assembly and its end follows the usual path.
void homeestado_contexto(HomeContexto *c) { *c = (HomeContexto){0}; c->perfil = 1; }
int homeestado_mudancas(const HomeContexto *a, const HomeContexto *b) { (void)a; (void)b; return 0; }
const char *homeestado_mudancas_texto(int m, char *b, unsigned t) { (void)m; if (b && t) b[0] = 0; return b; }
const CatFileira *cat_fileira(int i) {
  return i >= 0 && i < nPublicadas ? &publicadas[i] : NULL;
}
int cat_n_fileiras(void) { return nPublicadas; }
int cat_copiar_fileira(const char *k, CatItem *o, int m, CatFileira *meta) {
  (void)k; (void)o; (void)m; (void)meta; return 0;
}
int cat_gravar_cache_se_identidade(const char *d, const char *u, int p) {
  (void)d; (void)u; (void)p; return 1;
}
// TMDB integration on by default, like the real app — the desc_chave_tmdb gate
// queries these stubs all the way through.
int   ajustes_tmdb_ligado(void)            { return 1; }
const char *ajustes_tmdb_idioma(void)      { return "pt-BR"; }
int   cat_acrescentar(const CatItem *i)    { (void)i; return -1; }
int   cat_mesclar_listas(const CatItem *v, int qtd) { (void)v; (void)qtd; return 0; }
void  cat_atualizar_item(int i, const CatItem *n) { (void)i; (void)n; }
void  cat_cache_substituido(void)          { }
void  cat_definir_episodios(int i, const CatEp *l, int n) { (void)i; (void)l; (void)n; }
int   cat_do_cache(void)                   { return 0; }
int   cat_n(void)                          { return 0; }
unsigned long cat_assinatura(void)         { return 0; }
unsigned long cat_assinatura_de(const CatItem *l, int q, const CatFileira *f, int n) {
  (void)l; (void)q; (void)f; (void)n; return 1; }
int   cat_gravar_cache(const char *d)      { (void)d; return 0; }
int   cat_indice_por_imdb(const char *s)   { (void)s; return -1; }
const CatItem *cat_item(int i)             { (void)i; return NULL; }
int   cat_n_episodios(int i)               { (void)i; return 0; }
void  fil_gravar_registro(void)            { }
int   fil_podar_catalogos(const char *const *ids, const char *const *bases, int n,
                          int perfilDaLista) {
  (void)ids; (void)bases; (void)n; (void)perfilDaLista; return 0; }
int   fil_addon_novo(const char *id, const char *base) { (void)id; (void)base; return 0; }
int   addons_perfil_da_lista(void)         { return 0; }
int   addons_ativo(int i)                  { (void)i; return 1; }
int   fil_limite(void)                     { return limiteFileiras; }
int   fil_oculta(const char *c)            { (void)c; return 0; }
int   fil_ligada_local(const char *c)       { (void)c; return 0; }
// The signature gained addon/type/count when the row sheet started saying where
// each row comes from. This test has no opinion about any of that.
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
const char *i18n(const char *s)            { return s; }
void  marco(const char *n)                 { (void)n; }
void  prog_chave(char *d, unsigned n, const char *c, int t, int e) {
  (void)c; (void)t; (void)e; if (n) d[0] = 0;
}
void  prog_content_id(char *d, unsigned n, const char *i, int *t, int *e) {
  (void)i; (void)t; (void)e; if (n) d[0] = 0;
}
int   prog_ler(ProgRegistro *s, int m)     { (void)s; (void)m; return 0; }
int   prog_por_chave(const char *c, ProgRegistro *s) { (void)c; (void)s; return 0; }
// "Tirar de Continuar assistindo" (desc_tirar_continuar, tests/cwremover.sh).
void  prog_remover(const char *c)          { (void)c; }
void  prog_marcar_removido(const char *i)  { (void)i; }
int   prog_removido_vence(const char *i, long long ms) { (void)i; (void)ms; return 0; }
int   cat_tirar_continuar(const char *i)   { (void)i; return 0; }
int   trakt_continuar(CatItem *s, int m)   { (void)s; (void)m; return 0; }
// Simkl (issue #110): no link in the row tests, like Trakt above.
int   simkl_ativo(void)                    { return 0; }
int   simkl_continuar(CatItem *s, int m)   { (void)s; (void)m; return 0; }
int   simkl_e_a_seguir(const char *id)     { (void)id; return 0; }
int   simkl_plantowatch(CatItem *s, int m) { (void)s; (void)m; return 0; }
int   ajustes_salvos_no_simkl(void)        { return 0; }
int   trakt_enfeitar_lote(CatItem *s, int n) { (void)s; (void)n; return 0; }
int   trakt_lista(const char *q, CatItem *s, int m) { (void)q; (void)s; (void)m; return 0; }
// Trakt home rows (1.5.44): never offered here (trakt_ativo stays 0).
int   trakt_fileira(const char *q, const char *t, CatItem *s, int m, int *r) { (void)q; (void)t; (void)s; (void)m; if (r) *r = 0; return 0; }
int   trakt_listas_pessoais(TraktListaInfo *v, int m) { (void)v; (void)m; return 0; }
int   fil_eh_trakt(const char *c) { (void)c; return 0; }
int   trakt_ativo(void) { return 0; }
int   trakt_social(CatItem *s, int m)      { (void)s; (void)m; return 0; }
// Non-addon sources (issue #44) and the redo of the CW row (#38): the tested
// scenario has neither, but the code references the symbols.
void  cat_trocar_continuar(const CatItem *l, int q) { (void)l; (void)q; }
const char *nuvem_trakt_cliente(void)      { return ""; }
char *rede_baixar_com(const char *u, int t, const char *const *c) {
  (void)c; return rede_baixar(u, t); }

// ------------------------------------------------------------------ o teste
static void esperarCiclo(void) {
  int i;
  for (i = 0; i < 500 && !buscando; i++) usleep(2000);   // ate o fio pegar
  for (i = 0; i < 5000 && buscando; i++) usleep(2000);
  assert(!buscando);
  usleep(20000);   // the thread publishes and only then zeroes `buscando`; let it settle
}

static int temFileira(const char *catId) {
  int i;
  for (i = 0; i < nPublicadas; i++)
    if (!strcmp(publicadas[i].catId, catId)) return 1;
  return 0;
}

static void listar(const char *rotulo) {
  int i;
  printf("    %s:", rotulo);
  for (i = 0; i < nPublicadas; i++) printf(" %s", publicadas[i].catId);
  printf("\n");
}

static void zerarColecoes(void) {
  // col_definir_json deliberately refuses empty (empty doesn't erase). A
  // collection from an addon that doesn't exist here is the honest way to go
  // back to zero.
  col_definir_json("{\"collections\":[{\"id\":\"z\",\"title\":\"Z\",\"folders\":"
                   "[{\"id\":\"zf\",\"title\":\"Z\",\"sources\":[{\"provider\":\"addon\","
                   "\"addonId\":\"nao.instalado\",\"type\":\"movie\",\"catalogId\":\"z\"}]}]}]}");
}

int main(void) {
  {
    CatFileira antiga = {0};
    snprintf(antiga.chave, sizeof antiga.chave, "old-row");
    snprintf(antiga.base, sizeof antiga.base, "%s", BASE);
    // Same configured add-on URL after a profile switch is not evidence that
    // the live CatItems belong to this profile.
    addonAtivo = 1; snapshotValido = snapshotTem = 0;
    assert(!fileiraPodeSerPreservada(&antiga));
    // A matching snapshot proves that these rows belong to the current
    // owner/profile/config, even if the source disappeared from the add-on list.
    addonAtivo = 0;
    snapshotValido = snapshotTem = 1;
    assert(fileiraPodeSerPreservada(&antiga));
    puts("ok  same-source rows are rejected without the current-profile snapshot");
    addonAtivo = 1; snapshotValido = snapshotTem = 0;
  }
  // ---------------------------------------------------------------- case 1
  // The collection arrives BEFORE the cycle (the normal path: sync in ~2 s,
  // manifests in ~7 s) and the probe hasn't passed yet. The collection's four
  // catalogs must NOT become rows; the two loose ones were explicitly chosen on
  // the account and MUST become rows.
  assert(catordem_ler("[{\"settings_json\":{\"catalog_order_keys\":["
    "\"" AID "_movie_col_a\",\"" AID "_movie_col_b\","
    "\"" AID "_series_col_c\",\"" AID "_movie_col_d\","
    "\"" AID "_movie_solto_a\",\"" AID "_movie_solto_b\"]}}]"));
  sondaLeu = 0;
  assert(col_definir_json(COLECAO_DA_CONTA) == 2);
  assert(!sondaLeu);   // the sources' base stayed empty, as on the TV
  desc_iniciar();
  esperarCiclo();
  listar("caso 1");
  assert(!temFileira("col_a") && !temFileira("col_b") &&
         !temFileira("col_c") && !temFileira("col_d"));
  assert(temFileira("solto_a") && temFileira("solto_b"));
  assert(nPublicadas == 2);
  puts("ok  #18: catalogo de colecao da conta (so addonId) nao vira fileira solta");

  // ---------------------------------------------------------------- case 2
  // THE CEILING. With limit 2 and the collection's catalogs at the FRONT of the
  // order, both slots must go to the loose ones: a filtered row can't spend a
  // slot.
  limiteFileiras = 2;
  pedidosDeCatalogo = 0;
  desc_iniciar();
  esperarCiclo();
  listar("caso 2");
  assert(nPublicadas == 2);
  assert(temFileira("solto_a") && temFileira("solto_b"));
  assert(pedidosDeCatalogo == 2);   // and it didn't spend a request on the collection's ones
  puts("ok  #18: fileira dentro de colecao nao consome vaga do teto");

  // ---------------------------------------------------------------- case 3
  // THE COLLECTION ARRIVING AFTER ASSEMBLY (slow sync, or collection created in
  // the web app with the TV on). The ceiling was already spent on the
  // collection's catalogs; on reassembling without network they drop out and
  // the home ends up SMALLER than the limit. A cycle request has to go out to
  // fill the slots.
  zerarColecoes();
  limiteFileiras = 2;
  desc_iniciar();
  esperarCiclo();
  listar("caso 3 (sem colecao)");
  assert(nPublicadas == 2 && temFileira("col_a") && temFileira("col_b"));
  assert(desc_catalogos_fora() > 0);   // the ceiling LEFT a catalog unrequested
  assert(col_definir_json(COLECAO_DA_CONTA) == 2);
  desc_remontar_fileiras();
  esperarCiclo();
  listar("caso 3 (depois da remontagem)");
  assert(nPublicadas == 2);
  assert(temFileira("solto_a") && temFileira("solto_b"));
  puts("ok  #18: colecao que chega tarde nao deixa a home abaixo do limite");

  // Current report's profile: Xperience declares hundreds of catalogs, but the
  // person selected ZERO rows and only built collections. No manifest catalog
  // may be requested to fill the Home limit.
  // The RPC may answer [] when that profile never saved an order.
  catordem_esquecer();
  assert(!catordem_ler("[]") && col_tem_conta());
  pedidosDeCatalogo = 0;
  desc_iniciar();
  esperarCiclo();
  assert(nPublicadas == 0 && pedidosDeCatalogo == 0);

  // Also covers an empty choice explicitly saved on Xperience.
  assert(catordem_ler("[{\"settings_json\":{\"items\":[]}}]"));
  pedidosDeCatalogo = 0;
  desc_iniciar();
  esperarCiclo();
  assert(nPublicadas == 0 && pedidosDeCatalogo == 0);
  puts("ok  zero linhas escolhidas e colecoes presentes nao le catalogos da Home");

  puts("colfileiras: tudo ok");
  return 0;
}
