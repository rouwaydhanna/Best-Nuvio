// THE "CONTINUE WATCHING" ASSEMBLY OBEYS THE ORDERING (issue #127).
// Part of tests/cwordem.sh: includes src/descoberta.c, like tests/cwremover.c,
// with a fake "Trakt" that returns paused items and "up next" with past and
// future premieres. It checks, per mode, the order montarContinuar delivers,
// who it publishes as future (cwo_e_futuro, which the home uses to split the
// row) and `showUnairedNextUp` off removing the futures altogether.
//
//   bash tests/cwordem.sh
// Home state doubles (Codex merge): no valid snapshot here, which is the case
// of a first startup — the removal is what this test checks.
#include "../src/homeestado.h"
unsigned homeestado_geracao(void) { return 1; }
int homeestado_contexto_valido(void) { return 0; }
int homeestado_tem_fileira(const char *chave) { (void)chave; return 0; }
int homeestado_ordem_fileira(const char *chave) { (void)chave; return -1; }
int homeestado_salvar_se_geracao(const CatFileira *fils, int n, unsigned g) { (void)fils; (void)n; (void)g; return 1; }
int homeestado_identidade_geracao(unsigned g, char *dono, unsigned tamDono, int *perfil) {
  (void)g; if (dono && tamDono) dono[0] = 0; if (perfil) *perfil = 0; return 0; }
int arte_reserva_episodios(const char *imdb, const char *corpo) { (void)imdb; (void)corpo; return 0; }

#include "../src/descoberta.c"
#include <assert.h>
#include <stdio.h>
#include <unistd.h>

// --- DOUBLES: they only make descoberta.c link (the set from tests/cateps.c) -
int         ajustes_idioma_ingles(void) { return 0; }
const char *i18n(const char *s)         { return s; }
const char *dados_dir(void)             { return ""; }
const char *sessao_usuario(void)        { return ""; }
int         perfis_ativo(void)          { return 1; }
int         perfis_precisa_escolher(void) { return 0; }
char *dados_ler(const char *nome)                 { (void)nome; return NULL; }
int   dados_gravar(const char *nome, const char *c) { (void)nome; (void)c; return 1; }
int   dados_apagar(const char *nome)              { (void)nome; return 1; }
void  SDL_Delay(Uint32 ms)                 { usleep(ms * 1000); }
static int fonteTeste = AJ_CWF_AMBAS;
int   ajustes_cw_fonte(void)               { return fonteTeste; }
int   ajustes_tmdb_ligado(void)            { return 0; }
int   ajustes_tmdb_basico(void)            { return 0; }
int   ajustes_tmdb_arte(void)              { return 0; }
int   ajustes_tmdb_elenco(void)            { return 0; }
int   ajustes_tmdb_cw(void)                { return 0; }
int   ajustes_tmdb_eps(void)               { return 0; }
const char *ajustes_tmdb_idioma(void)      { return "pt-BR"; }
const char *ajustes_tmdb_chave(void)       { return ""; }
void  fil_gravar_registro(void)            { }
int   fil_podar_catalogos(const char *const *ids, const char *const *bases, int n,
                          int perfilDaLista) {
  (void)ids; (void)bases; (void)n; (void)perfilDaLista; return 0; }
int   fil_addon_novo(const char *id, const char *base) { (void)id; (void)base; return 0; }
int   addons_perfil_da_lista(void)         { return 1; }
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
// Context in parts (homeestado.h, 1.4.5): constant here, so nothing changes
// mid-assembly and its end follows the usual path.
void homeestado_contexto(HomeContexto *c) { *c = (HomeContexto){0}; c->perfil = 1; }
int homeestado_mudancas(const HomeContexto *a, const HomeContexto *b) { (void)a; (void)b; return 0; }
const char *homeestado_mudancas_texto(int m, char *b, unsigned t) { (void)m; if (b && t) b[0] = 0; return b; }
int   fil_tem_ordem(void)                  { return 0; }
int   fil_unir(const char *const *c, int n, int *s, int m) {
  int i; (void)c; for (i = 0; i < n && i < m; i++) s[i] = i; return i;
}
void  marco(const char *n)                 { (void)n; }
int   simkl_ativo(void)                    { return 0; }
int   simkl_continuar(CatItem *s, int m)   { (void)s; (void)m; return 0; }
int   simkl_plantowatch(CatItem *s, int m) { (void)s; (void)m; return 0; }
int   ajustes_salvos_no_simkl(void)        { return 0; }
int   trakt_enfeitar_lote(CatItem *s, int n) { (void)s; return n; }
int   trakt_lista(const char *q, CatItem *s, int m) { (void)q; (void)s; (void)m; return 0; }
int   trakt_social(CatItem *s, int m)      { (void)s; (void)m; return 0; }
const char *nuvem_trakt_cliente(void)      { return ""; }
static int addonDisponivel = 1;
int   addons_n(void)                       { return addonDisponivel; }
int   addons_tem_catalogo(int i)           { (void)i; return 1; }
int   addons_tem_meta(int i)               { (void)i; return 1; }
const char *addons_base(int i)             { (void)i; return "https://metadata.test"; }
const char *addons_id_manifesto(int i)     { (void)i; return ""; }
const char *addons_nome(int i)             { (void)i; return "addon"; }
unsigned addons_versao(void)               { return 1; }
const char *addons_base_por_id(const char *id) { (void)id; return ""; }
int addons_montar_url(int i, const char *recurso, char *dst, size_t tam) {
  (void)i; (void)recurso; if (tam) dst[0] = 0; return 0; }
void  addons_manifesto_lido(int i, const char *corpo) { (void)i; (void)corpo; }
static int cinemetaMonster;
char *rede_baixar(const char *u, int t)    {
  (void)t;
  if (cinemetaMonster && strstr(u, "v3-cinemeta.strem.io/meta/series/tt13207736.json"))
    return strdup("{\"meta\":{\"id\":\"tt13207736\",\"name\":\"Monster\",\"poster\":\"monster.jpg\"}}");
  if (strstr(u, "metadata.test/meta/series/tt13207736.json"))
    return strdup("{\"meta\":{\"id\":\"tt13207736\",\"name\":\"Monster\",\"poster\":\"monster.jpg\",\"runtime\":\"52 min\"}}");
  if (strstr(u, "metadata.test/meta/"))
    return strdup("{\"meta\":{\"name\":\"Título do addon\",\"description\":\"Sinopse do addon\",\"poster\":\"poster.png\"}}");
  return NULL;
}
char *rede_baixar_com(const char *u, int t, const char *const *c) {
  (void)c; return rede_baixar(u, t); }
int   arte_reserva_registrar(const char *url, const char *imdb, int poster) {
  (void)url; (void)imdb; (void)poster; return 1; }

static int modoTeste = CWO_PADRAO, naoExibidosTeste = 1;
int ajustes_cw_ordem(void)                { return modoTeste; }
int ajustes_cw_mostrar_nao_exibidos(void) { return naoExibidosTeste; }

// --- THE FAKE "TRAKT" --------------------------------------------------------
// By instant (most recent first after the assembly's ordering):
//   ttA:1:3   up next, premieres in 10 days  (future)
//   tt1       paused
//   ttB:2:1   up next, premieres tomorrow    (future)
//   ttC:1:8   up next, aired yesterday
//   tt2       paused
#define DIA (24LL * 60 * 60 * 1000)
static long long agoraMs;
typedef struct { const char *id; int seguir, prog; long long quando, estreiaDias; } Falso;
static const Falso FALSO[] = {
  { "ttA:1:3", 1,  0, 900500,  10 },
  { "tt1",     0, 40, 900400,   0 },
  { "ttB:2:1", 1,  0, 900300,   1 },
  { "ttC:1:8", 1,  0, 900200,  -1 },
  { "tt2",     0, 60, 900100,   0 },
};
// BROTHERS (the owner's C9, 24/09): Trakt sends 10 items, ALL "up next", and the
// most recent is Brothers S1E6 — which premieres on 21/10. The account has 12
// in progress, one of them Brothers S1E4 (older than Trakt's S1E6). That's 21
// candidates for 12 slots. With the simple slice the future one was always the
// one cut: "Separar futuros" gave "0 futuro(s)" and Brothers vanished from the
// home.
static const Falso BROTHERS[] = {
  { "tt6773088:1:6",  1, 0, 900900,  27 },
  { "tt32260680:1:2", 1, 0, 900800,  -2 },
  { "tt10541088:1:2", 1, 0, 900700,  -3 },
  { "tt11691774:1:2", 1, 0, 900600,  -4 },
  { "tt31091039:5:4", 1, 0, 900500,  -5 },
  { "tt31937954:1:3", 1, 0, 900400, -183 },
  { "tt2304589:1:2",  1, 0, 900300,  -6 },
  { "tt13111078:1:2", 1, 0, 900200,  -7 },
  { "tt10986410:1:2", 1, 0, 900100,  -8 },
  { "tt8599532:1:2",  1, 0, 900000,  -9 },
};
static const Falso MONSTROS[] = {
  { "tt13207736:3:2", 0, 42, 990000, 0 },
};
static const Falso *tabela = FALSO;
static int semDataPrimeiro;   // 1 = the first one in the table comes without `released`
static int nTabela = (int)(sizeof FALSO / sizeof *FALSO);
#define NFALSO nTabela
int trakt_e_a_seguir(const char *id) {
  int i;
  for (i = 0; i < NFALSO; i++) if (!strcmp(tabela[i].id, id)) return tabela[i].seguir;
  return 0;
}
int simkl_e_a_seguir(const char *id) { (void)id; return 0; }
int trakt_continuar(CatItem *s, int m) {
  int i;
  for (i = 0; i < NFALSO && i < m; i++) {
    const Falso *f = &tabela[i];
    memset(&s[i], 0, sizeof s[i]);
    snprintf(s[i].imdb, sizeof s[i].imdb, "%s", f->id);
    snprintf(s[i].titulo, sizeof s[i].titulo, "English title");
    snprintf(s[i].sinopse, sizeof s[i].sinopse, "English description");
    snprintf(s[i].tipo, sizeof s[i].tipo, "%s", strchr(f->id, ':') ? "series" : "movie");
    if (strchr(f->id, ':')) sscanf(strchr(f->id, ':') + 1, "%d:%d", &s[i].temporada, &s[i].episodio);
    s[i].progresso = f->prog;
    s[i].retomadoMs = f->quando;
    // What trakt.c does in the decoration, with Cinemeta's `released`.
    if (f->seguir)
      cwo_marcar_estreia(f->id, semDataPrimeiro && i == 0 ? CWO_SEM_DATA
                                                         : agoraMs + f->estreiaDias * DIA);
  }
  return i;
}

static long long relogioProg(void) { return 1000000; }

static void conferir(const char *rotulo, const char *const *esperado, int n) {
  CatItem lote[CONT_MAX];
  int k, nc = montarContinuar(lote, CONT_MAX, NULL);
  if (nc != n) { fprintf(stderr, "%s: %d itens, esperado %d\n", rotulo, nc, n); exit(1); }
  for (k = 0; k < n; k++)
    if (strcmp(lote[k].imdb, esperado[k])) {
      fprintf(stderr, "%s: posicao %d = %s, esperado %s\n", rotulo, k, lote[k].imdb, esperado[k]);
      exit(1);
    }
  for (k = 0; k < n; k++) {
    assert(!strcmp(lote[k].titulo, "Título do addon"));
    assert(!strcmp(lote[k].sinopse, "Sinopse do addon"));
  }
}

int main(void) {
  prog_definir_relogio(relogioProg);
  agoraMs = (long long)time(NULL) * 1000LL;

  { static const char *const e[] = { "ttA:1:3", "tt1", "ttB:2:1", "ttC:1:8", "tt2" };
    modoTeste = CWO_PADRAO;
    conferir("padrao", e, 5);
    assert(!cwo_e_futuro("ttA:1:3") && !cwo_e_futuro("ttB:2:1"));
    puts("ok  padrao: pelo instante, nenhum futuro publicado"); }

  { static const char *const e[] = { "tt1", "ttC:1:8", "tt2", "ttB:2:1", "ttA:1:3" };
    modoTeste = CWO_STREAMING;
    conferir("streaming", e, 5);
    puts("ok  streaming: futuros no fim, a estreia mais proxima primeiro");
    modoTeste = CWO_SEPARAR;
    conferir("separar", e, 5);
    assert(cwo_e_futuro("ttA:1:3") && cwo_e_futuro("ttB:2:1"));
    assert(!cwo_e_futuro("ttC:1:8") && !cwo_e_futuro("tt1") && !cwo_e_futuro("tt2"));
    puts("ok  separar: mesma ordem, futuros publicados para a home"); }

  // Short row: it's the futures that get left out of the cut.
  { CatItem lote[CONT_MAX];
    int nc = montarContinuar(lote, 4, NULL);
    assert(nc == 4 && !strcmp(lote[3].imdb, "ttB:2:1"));
    assert(cwo_e_futuro("ttB:2:1") && !cwo_e_futuro("ttA:1:3"));
    puts("ok  fileira curta: o futuro fica com o lugar reservado, o outro sai"); }

  { static const char *const e[] = { "tt1", "ttC:1:8", "tt2" };
    naoExibidosTeste = 0;
    conferir("nao exibidos desligado", e, 3);
    assert(!cwo_e_futuro("ttA:1:3") && !cwo_e_futuro("ttB:2:1"));
    modoTeste = CWO_PADRAO;
    conferir("nao exibidos desligado (padrao)", e, 3);
    puts("ok  nao exibidos desligado: futuros saem em qualquer modo"); }

  // --- BROTHERS: full row, the future one is the most recent -------------------
  { int k;
    tabela = BROTHERS;
    nTabela = (int)(sizeof BROTHERS / sizeof *BROTHERS);
    for (k = 0; k < 12; k++) {
      ProgRegistro r;
      memset(&r, 0, sizeof r);
      if (k == 0) {             // Brothers S1E4 on the account, OLDER than Trakt's S1E6
        snprintf(r.contentId, sizeof r.contentId, "tt6773088");
        r.temporada = 1; r.episodio = 4;
      } else snprintf(r.contentId, sizeof r.contentId, "tt70000%02d", k);
      r.posSeg = 1200; r.durSeg = 3000;       // 40%
      r.lastWatchedMs = 800000 - k * 100;
      assert(prog_aplicar_remoto(&r));
    }
    naoExibidosTeste = 1;

    // Default: by instant, Brothers (the most recent) first.
    { CatItem lote[CONT_MAX];
      int nc;
      modoTeste = CWO_PADRAO;
      nc = montarContinuar(lote, CONT_MAX, NULL);
      assert(nc == 12 && !strcmp(lote[0].imdb, "tt6773088:1:6"));
      for (k = 1; k < nc; k++) assert(strncmp(lote[k].imdb, "tt6773088", 9));
      assert(!cwo_e_futuro("tt6773088:1:6"));
      puts("ok  brothers padrao: o S1E6 do Trakt na frente, o S1E4 da conta fora"); }

    // Separar futuros: Brothers STAYS in the list (at the end) and is published as
// future.
    { CatItem lote[CONT_MAX];
      int nc;
      modoTeste = CWO_SEPARAR;
      nc = montarContinuar(lote, CONT_MAX, NULL);
      assert(nc == 12);
      assert(!strcmp(lote[11].imdb, "tt6773088:1:6"));
      assert(!strcmp(lote[0].imdb, "tt32260680:1:2"));
      assert(cwo_e_futuro("tt6773088:1:6"));
      assert(!cwo_e_futuro("tt32260680:1:2") && !cwo_e_futuro("tt31937954:1:3"));
      puts("ok  brothers separar: S1E6 publicado como futuro, nao cortado");
      modoTeste = CWO_STREAMING;
      nc = montarContinuar(lote, CONT_MAX, NULL);
      assert(nc == 12 && !strcmp(lote[11].imdb, "tt6773088:1:6"));
      puts("ok  brothers streaming: S1E6 no fim da fileira"); }

    // showUnairedNextUp off: Brothers goes out, and the row stays full.
    { CatItem lote[CONT_MAX];
      int nc;
      naoExibidosTeste = 0;
      modoTeste = CWO_SEPARAR;
      nc = montarContinuar(lote, CONT_MAX, NULL);
      assert(nc == 12);
      for (k = 0; k < nc; k++) assert(strncmp(lote[k].imdb, "tt6773088", 9));
      assert(!cwo_e_futuro("tt6773088:1:6"));
      puts("ok  brothers nao exibidos desligado: S1E6 escondido, fileira cheia"); }

    // No date (Cinemeta gave no `released`): counts as aired, stays in front by
    // instant and isn't published as future.
    { CatItem lote[CONT_MAX];
      int nc;
      naoExibidosTeste = 1;
      modoTeste = CWO_SEPARAR;
      semDataPrimeiro = 1;
      nc = montarContinuar(lote, CONT_MAX, NULL);
      semDataPrimeiro = 0;
      assert(nc == 12 && !strcmp(lote[0].imdb, "tt6773088:1:6"));
      assert(!cwo_e_futuro("tt6773088:1:6"));
      puts("ok  brothers sem data: conta como exibido (e o log diz)"); }
    naoExibidosTeste = 1; }
  { CatItem lote[CONT_MAX];
    addonDisponivel = 0;
    assert(montarContinuar(lote, CONT_MAX, NULL) == 0);
    puts("ok  sem addon, nenhum titulo em ingles e publicado"); }
  // The main series may have no /meta in the addon, but the arcs' cards are in
  // the catalog. Episode S3E2 must use the Ed Gein card, even when the
  // collection also contains the Menendez arc from season 2.
  { CatItem arcos[2] = {0}, lote[CONT_MAX];
    ProgRegistro regs[4], legado = {0};
    snprintf(arcos[0].imdb, sizeof arcos[0].imdb, "ttArcoMenendez");
    snprintf(arcos[0].titulo, sizeof arcos[0].titulo, "Monstros: Menendez");
    snprintf(arcos[0].poster, sizeof arcos[0].poster, "menendez.jpg");
    snprintf(arcos[0].imdbFonte, sizeof arcos[0].imdbFonte, "tt13207736");
    arcos[0].temporadaFonte = 2;
    snprintf(arcos[1].imdb, sizeof arcos[1].imdb, "ttArcoGein");
    snprintf(arcos[1].titulo, sizeof arcos[1].titulo, "Monstro: Ed Gein");
    snprintf(arcos[1].poster, sizeof arcos[1].poster, "gein.jpg");
    snprintf(arcos[1].imdbFonte, sizeof arcos[1].imdbFonte, "tt13207736");
    arcos[1].temporadaFonte = 3;
    for (int i = 0; i < 2; i++) snprintf(arcos[i].tipo, sizeof arcos[i].tipo, "series");
    prog_invalidar();
    cat_definir_tudo(NULL, 0, NULL, 0);
    tabela = MONSTROS; nTabela = 1;
    fonteTeste = AJ_CWF_TRAKT;
    assert(montarContinuar(lote, CONT_MAX, NULL) == 1);
    assert(!strcmp(lote[0].imdb, "tt13207736:3:2"));
    assert(strstr(lote[0].titulo, "Ed Gein"));
    cat_definir_tudo(arcos, 2, NULL, 0);
    assert(montarContinuar(lote, CONT_MAX, NULL) == 1);
    assert(!strcmp(lote[0].imdb, "tt13207736:3:2"));
    assert(!strcmp(lote[0].titulo, "Monstro: Ed Gein"));
    assert(!strcmp(lote[0].poster, "gein.jpg") && lote[0].temporadaFonte == 3);
    puts("ok  Monstros S3 usa o card de Ed Gein sem meta do addon");

    cat_definir_tudo(NULL, 0, NULL, 0);
    cinemetaMonster = 1;
    assert(montarContinuar(lote, CONT_MAX, NULL) == 1);
    assert(strstr(lote[0].titulo, "Ed Gein") && !strcmp(lote[0].poster, "monster.jpg"));
    puts("ok  Monstros continua visivel apos reiniciar sem o card do arco");
    cinemetaMonster = 0;
    cat_definir_tudo(arcos, 2, NULL, 0);

    cat_salvar_progresso_ep(1, 1200, 3000, 3, 2);
    assert(prog_ler(regs, 4) == 1 && !strcmp(regs[0].contentId, "tt13207736"));
    cat_definir_tudo(arcos, 2, NULL, 0);
    assert(cat_item(0)->progresso == 0 && cat_item(1)->progresso == 40);
    puts("ok  progresso do arco grava a serie principal e reaparece so na temporada certa");

    prog_invalidar();
    snprintf(legado.contentId, sizeof legado.contentId, "ttArcoGein");
    legado.temporada = 3; legado.episodio = 2;
    legado.posSeg = 1200; legado.durSeg = 3000; legado.lastWatchedMs = 990001;
    assert(prog_aplicar_remoto(&legado));
    fonteTeste = AJ_CWF_CONTA;
    assert(montarContinuar(lote, CONT_MAX, NULL) == 1);
    assert(!strcmp(lote[0].imdb, "tt13207736:3:2"));
    assert(!strcmp(lote[0].titulo, "Monstro: Ed Gein"));
    puts("ok  progresso antigo pelo ID do arco entra no Continuar assistindo"); }
  { CatItem lizzie = {0}, lote[CONT_MAX];
    ProgRegistro remoto = {0};
    prog_invalidar();
    cat_definir_tudo(NULL, 0, NULL, 0);
    cinemetaMonster = 0;
    fonteTeste = AJ_CWF_CONTA;
    snprintf(remoto.contentId, sizeof remoto.contentId, "tt13207736");
    remoto.temporada = 4; remoto.episodio = 2;
    remoto.posSeg = 1200; remoto.durSeg = 3000; remoto.lastWatchedMs = 990002;
    assert(prog_aplicar_remoto(&remoto));
    assert(montarContinuar(lote, CONT_MAX, NULL) == 1);
    assert(!strcmp(lote[0].imdb, "tt13207736:4:2"));
    assert(strstr(lote[0].titulo, "Lizzie Borden"));
    assert(lote[0].progresso == 40);
    puts("ok  Lizzie Borden da conta aparece mesmo antes do meta e do catalogo");

    snprintf(lizzie.imdb, sizeof lizzie.imdb, "ttArcoLizzie");
    snprintf(lizzie.imdbFonte, sizeof lizzie.imdbFonte, "tt13207736");
    snprintf(lizzie.titulo, sizeof lizzie.titulo, "Monstro: A História de Lizzie Borden");
    snprintf(lizzie.poster, sizeof lizzie.poster, "lizzie.jpg");
    snprintf(lizzie.tipo, sizeof lizzie.tipo, "series");
    lizzie.temporadaFonte = 4;
    cat_definir_tudo(&lizzie, 1, NULL, 0);
    assert(montarContinuar(lote, CONT_MAX, NULL) == 1);
    assert(!strcmp(lote[0].poster, "lizzie.jpg"));
    assert(!strcmp(lote[0].imdb, "tt13207736:4:2"));
    puts("ok  Lizzie Borden ganha a arte do proprio arco ao carregar o catalogo");

    prog_invalidar();
    cat_definir_tudo(NULL, 0, NULL, 0);
    addonDisponivel = 1;
    memset(&remoto, 0, sizeof remoto);
    snprintf(remoto.contentId, sizeof remoto.contentId, "tt13207736");
    remoto.temporada = 4; remoto.episodio = 1;
    remoto.posSeg = 1440; remoto.durSeg = 0;
    remoto.lastWatchedMs = 990003;
    assert(prog_aplicar_remoto(&remoto));
    assert(montarContinuar(lote, CONT_MAX, NULL) == 1);
    assert(!strcmp(lote[0].imdb, "tt13207736:4:1"));
    assert(strstr(lote[0].titulo, "Lizzie Borden"));
    assert(lote[0].progresso == 46);
    assert(lote[0].restanteMin == 28);
    puts("ok  Lizzie Borden sem duracao entra no Continuar assistindo"); }
  puts("cwordem_desc: tudo ok");
  return 0;
}
