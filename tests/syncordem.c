// THE HOME ORDER COMES BACK FROM THE CACHE IN THE REAL FLOW, and not just in the unit.
//
// Issue #125 ("metadata is delayed, messing up my home screen order"). The
// local cache of catordemcache.c already passed its own test
// (tests/catordemcache.sh) and even so the line "ordem restaurada do cache
// local" almost never showed up in the field logs: the defect was in WHEN
// sync.c calls the cache, not in the cache. This test runs the REAL sync.c — a
// real thread, real sync_iniciar/sync_passo — with network, profiles and disk
// doubled, and reproduces the openings the app does:
//
//   1. boot with a saved profile, profile question open, the person answers
//      after the interrupted cycle, DURING it (perfis_puxar in the air) or in
//      the frame between the end of the thread and the sync_passo that collects it;
//   2. the same switching profiles (saved 1, chooses 2 — the case that failed);
//   3. the account's response arrives with the SAME order: nothing is redone;
//   4. the chosen profile's full cycle always runs, and not only in the
//      sync_periodico five minutes later.
//
// Each "session" is a new process (sync.c's statics do not go back to zero
// within a process); the doubled disk is a real folder, so what one session
// writes the next reads. See tests/syncordem.sh.
#include "sync.h"
#include "addons.h"
#include "catordem.h"
#include "catordemcache.h"
#include "traktauth.h"
#include "plugins.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// ------------------------------------------------------------ disco dublado

static const char *pasta(void) {
  const char *d = getenv("NV_T_DIR");
  return d && *d ? d : "/tmp";
}
static void caminho(char *dst, size_t tam, const char *nome) {
  snprintf(dst, tam, "%s/%s", pasta(), nome);
}
char *dados_ler(const char *nome) {
  char c[600];
  FILE *f;
  long n;
  char *b;
  caminho(c, sizeof c, nome);
  f = fopen(c, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
  b = malloc((size_t)n + 1);
  n = (long)fread(b, 1, (size_t)n, f);
  b[n] = 0;
  fclose(f);
  return b;
}
int dados_gravar(const char *nome, const char *conteudo) {
  char c[600];
  FILE *f;
  caminho(c, sizeof c, nome);
  f = fopen(c, "wb");
  if (!f) return 0;
  fputs(conteudo ? conteudo : "", f);
  fclose(f);
  return 1;
}
int dados_apagar(const char *nome) {
  char c[600];
  caminho(c, sizeof c, nome);
  return remove(c) == 0;
}
const char *dados_cliente_id(void) { return "tv-teste"; }

// ------------------------------------------------------------ doubled profiles
// Same semantics as perfis.c: `ativo` is born from perfil.txt, `escolhido` is
// per session, the question applies while there is no choice in this session.

static int ativo = 1, escolhido;
int  perfis_ativo(void)          { return ativo; }
int  perfis_ativo_addons(void)   { return ativo; }
int  perfis_ativo_plugins(void)  { return ativo; }
void plugins_local_perfil(const char *dono, int perfil) {
  (void)dono; (void)perfil;
}
void plugins_definir_lista(const PluginRepo *lista, int n) {
  (void)lista; (void)n;
}
void plugins_esquecer(void) { }
int  perfis_n(void)              { return 2; }
int  perfis_precisa_escolher(void) { return !escolhido; }
const char *perfis_dono(void)    { return "dono-a"; }
void perfis_esquecer(void)       { ativo = 1; escolhido = 0; }
static void carregarAtivo(void) {
  char *b = dados_ler("perfil.txt");
  if (b) { if (atoi(b) > 0) ativo = atoi(b); free(b); }
}
static void escolher(int indice) {
  char l[16];
  ativo = indice;
  escolhido = 1;
  snprintf(l, sizeof l, "%d\n", indice);
  dados_gravar("perfil.txt", l);
  printf("[perfis] perfil ativo: %d\n", indice);
}

// The first cycle can be HELD inside perfis_puxar: it is the case where the
// person answers the question (which opens from the profile cache, on the first
// frame) before the network returns the list.
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  sinal = PTHREAD_COND_INITIALIZER;
static int segurar, puxandoPerfis;
int perfis_puxar(void) {
  pthread_mutex_lock(&trava);
  puxandoPerfis = 1;
  pthread_cond_broadcast(&sinal);
  while (segurar) pthread_cond_wait(&sinal, &trava);
  puxandoPerfis = 0;
  pthread_mutex_unlock(&trava);
  return 2;
}
static void esperarPuxando(void) {
  pthread_mutex_lock(&trava);
  while (!puxandoPerfis) pthread_cond_wait(&sinal, &trava);
  pthread_mutex_unlock(&trava);
}
static void soltar(void) {
  pthread_mutex_lock(&trava);
  segurar = 0;
  pthread_cond_broadcast(&sinal);
  pthread_mutex_unlock(&trava);
}

// ------------------------------------------------------------ rede dublada

static const char *ORDEM_A =
  "[{\"settings_json\":{\"items\":["
  "{\"addon_id\":\"xperience\",\"type\":\"movie\",\"catalog_id\":\"foryou\",\"order\":0},"
  "{\"addon_id\":\"cinemeta\",\"type\":\"movie\",\"catalog_id\":\"top\",\"order\":1},"
  "{\"addon_id\":\"cinemeta\",\"type\":\"series\",\"catalog_id\":\"top\",\"order\":2,\"enabled\":false}]}}]";
static const char *ORDEM_B =
  "[{\"settings_json\":{\"items\":["
  "{\"addon_id\":\"cinemeta\",\"type\":\"series\",\"catalog_id\":\"top\",\"order\":0},"
  "{\"addon_id\":\"xperience\",\"type\":\"movie\",\"catalog_id\":\"foryou\",\"order\":1}]}}]";

static volatile int rpcCatHome;
static int rpcCredencial;
static int modoQtdAddons, addonsRecebidos, ultimoAddonRecebido, pushAddonsChamado;
// "Switch" mode: profile 1's collections RPC stays stuck until the person
// switches to 2 — 1's cycle ends with 2 already active.
static int segurarCol, puxandoCol;
char *sessao_rpc(const char *funcao, const char *corpo, int *st) {
  *st = 200;
  if (!strcmp(funcao, "sync_pull_collections")) {
    int p1 = strstr(corpo, "\"p_profile_id\":1") != NULL;
    pthread_mutex_lock(&trava);
    puxandoCol = 1;
    pthread_cond_broadcast(&sinal);
    while (segurarCol && p1) pthread_cond_wait(&sinal, &trava);
    pthread_mutex_unlock(&trava);
    return strdup(p1 ? "[{\"marca\":\"perfil1\"}]" : "[{\"marca\":\"perfil2\"}]");
  }
  if (!strcmp(funcao, "sync_pull_home_catalog_settings")) {
    rpcCatHome++;
    // The account keeps one order per profile: 2 has ORDEM_A, 1 has ORDEM_B.
    return strdup(strstr(corpo, "\"p_profile_id\":2") ? ORDEM_A : ORDEM_B);
  }
  if (!strcmp(funcao, "sync_push_provider_credentials")) {
    // Field server response (tapmal5, 1.4.3) for trakt and simkl.
    rpcCredencial++;
    *st = 400;
    return strdup("{\"code\":\"22023\",\"message\":\"Unsupported provider credential\"}");
  }
  if (!strcmp(funcao, "sync_push_addons")) pushAddonsChamado++;
  return strdup("[]");
}
char *sessao_tabela(const char *t, const char *q, int *st) {
  (void)q;
  *st = 200;
  if (modoQtdAddons && !strcmp(t, "addons")) {
    char *r = malloc(4096);
    int n = 0;
    if (!r) return NULL;
    n += snprintf(r + n, 4096 - n, "[");
    for (int i = 0; i < modoQtdAddons; i++)
      n += snprintf(r + n, 4096 - n,
                    "%s{\"url\":\"https://addon-%d.test/manifest.json\",\"enabled\":true}",
                    i ? "," : "", i + 1);
    snprintf(r + n, 4096 - n, "]");
    return r;
  }
  return strdup("[]");
}
int  sessao_logada(void)          { return 1; }
const char *sessao_usuario(void)  { return "conta-a"; }
int  nuvem_freio_ativo(void)      { return 0; }
int  nuvem_erro_ausente(const char *c) { (void)c; return 0; }
const char *nuvem_trakt_cliente(void) { return ""; }
void nuvem_url_escapar(const char *v, char *d, unsigned t) { snprintf(d, t, "%s", v); }

// ------------------------------------------------------------ doubled home
// desc_remontar_fileiras is what reorders the home. Keeping the FIRST key of the
// order at the moment of reassembly proves in what order the rows came out.

static int remontagens;
static char primeiraNaRemontagem[200];
void desc_remontar_fileiras(void) {
  remontagens++;
  snprintf(primeiraNaRemontagem, sizeof primeiraNaRemontagem, "%s", catordem_chave(0));
}
static int repeticoes;
void desc_repetir(void) { repeticoes++; }
void desc_repetir_addons(void) { repeticoes++; }
void desc_refazer_continuar(void) {}
void desc_esquecer(void) {}
void desc_tmdb_definir(const char *c) { (void)c; }

// ------------------------------------------------------------ o resto, mudo

int  addons_definir_lista(const AddonRemoto *l, int n) {
  if (modoQtdAddons == 18) {
    addonsRecebidos = n;
    ultimoAddonRecebido = n == 18 && strstr(l[17].url, "addon-18.test") != NULL;
  }
  return 0;
}
void addons_marcar_da_conta(int perfil) { (void)perfil; }
int addons_perfil_da_lista(void) { return 0; }
void addons_esquecer(void) {}
int  addons_exportar(AddonRemoto *s, int m) {
  if (modoQtdAddons == 33 && m > 0) {
    memset(s, 0, sizeof *s);
    snprintf(s[0].url, sizeof s[0].url, "https://addon-1.test");
    s[0].ativo = 1;
    return 1;
  }
  return 0;
}
void agenda_esquecer(void) {}
void lembrete_esquecer_todos(void) {}
int  ajustes_aplicar_blob(const char *j) { (void)j; return 0; }
int  ajustes_idioma_ingles(void) { return 1; }
void ajustes_definir_ocultar_nao_lancados(int l) { (void)l; }
int  ajustes_mesclar_blob(const char *b, char **s) { (void)b; *s = NULL; return 0; }
void buscasrec_esquecer(void) {}
void arteesc_esquecer(void) {}
void cachearte_limpar_referencias(void) {}
int  cat_apagar_cache(void) { return 0; }
static int colDoOutro, colDoCerto;
int  col_definir_json(const char *j) {
  if (j && strstr(j, "perfil1")) colDoOutro++;
  if (j && strstr(j, "perfil2")) colDoCerto++;
  return 0;
}
int  contalib_aplicar_catalogo(void) { return 0; }
int  contalib_aplicar_vistos(void) { return 0; }
void contalib_esquecer(void) {}
int  contalib_ler_biblioteca(const char *j) { (void)j; return 0; }
int  contalib_ler_vistos(const char *j) { (void)j; return 0; }
void contalib_reconciliar(void) {}
void debrid_definir_chave(const char *s, const char *c) { (void)s; (void)c; }
void debrid_esquecer(void) {}
void extras_definir_chave(const char *c) { (void)c; }
void fontepref_esquecer(void) {}
void homeestado_esquecer(void) {}
void mapa_esquecer(void) {}
void prog_esquecer_tudo(void) {}
void recomenda_esquecer(void) {}
void salvos_esquecer(void) {}
void stalker_esquecer(void) {}
int  syncprog_aplicar(int *c) { (void)c; return 0; }
int  syncprog_empurrar(void) { return 0; }
void syncprog_esquecer(void) {}
int  syncprog_puxadas(void) { return 0; }
int  syncprog_puxar(void) { return 0; }
int  trakt_ativo(void) { return 0; }
int  trakt_definir(const char *t, const char *c) { (void)t; (void)c; return 0; }
int  trakt_credencial_igual(const char *t, const char *c) { (void)t; (void)c; return 0; }
void trakt_esquecer(void) {}
TraEstado traktauth_estado(void) { return TRA_LIGADO; }
void vistoep_esquecer(void) {}
void xtream_esquecer(void) {}

// ------------------------------------------------------------ roteiro

static int falhas;
static void confere(const char *d, int ok) {
  printf("  %-66s %s\n", d, ok ? "ok" : "FALHOU");
  if (!ok) falhas++;
}

// The main loop during the profile question: app.c calls sync_passo every frame
// in TELA_ESCOLHA_PERFIL too.
static void quadros(int n) {
  static unsigned t = 1000;
  while (n-- > 0) { sync_passo(t += 16); usleep(2000); }
}
static void ateTerminar(void) {
  int i;
  for (i = 0; i < 2000 && sync_estado() == SYNC_RODANDO; i++) quadros(1);
  quadros(3);
}

// argv[1] = profile the person chooses; argv[2] = "segura" to answer with the
// first cycle still in the air, "tarde" to answer after it ends and before
// sync_passo collects it; argv[3] = what is expected ("frio" when there is no
// cache: first time for this profile on this TV).
int main(int argc, char **argv) {
  int alvo = argc > 1 ? atoi(argv[1]) : 2;
  int segura = argc > 2 && !strcmp(argv[2], "segura");
  // "tarde": the interrupted thread HAS ALREADY ended, but sync_passo has not
  // seen it yet — the answer falls in the same frame, between the end of the
  // thread and the next step.
  int tarde = argc > 2 && !strcmp(argv[2], "tarde");
  int frio = argc > 3 && !strcmp(argv[3], "frio");
  const char *esperada = alvo == 2 ? "xperience_movie_foryou" : "cinemeta_series_top";
  int remAntes, rpcAntes;

  setvbuf(stdout, NULL, _IOLBF, 0);
  if (argc > 1 && !strcmp(argv[1], "credencial")) {
    // The server refuses the credential: the first attempt goes out, the following
    // ones (token renewal, next cycle) do not ask again.
    int a, b, c;
    printf("-- sessao: servidor recusa credencial trakt/simkl\n");
    a = sync_empurrar_credencial("trakt", "{\"access_token\":\"x\"}");
    b = sync_empurrar_credencial("trakt", "{\"access_token\":\"y\"}");
    c = sync_empurrar_credencial("simkl", "{\"access_token\":\"z\"}");
    if (a != -1 || b != -1 || c != -1 || rpcCredencial != 2) {
      printf("  FALHOU: retornos %d %d %d, %d RPCs (esperado -1 -1 -1, 2)\n", a, b, c, rpcCredencial);
      return 1;
    }
    printf("  credencial recusada perguntada uma vez por provedor\n");
    return 0;
  }
  if (argc > 1 && !strcmp(argv[1], "addons18")) {
    printf("-- sessao: a fonte da colecao e o 18o addon\n");
    modoQtdAddons = 18;
    escolher(1);
    sync_iniciar();
    ateTerminar();
    confere("sync entrega os 18 addons", addonsRecebidos == 18);
    confere("ultimo addon da conta chega inteiro", ultimoAddonRecebido);
    printf("%s\n", falhas ? "FALHOU" : "PASSOU");
    return falhas ? 1 : 0;
  }
  if (argc > 1 && !strcmp(argv[1], "addons33")) {
    printf("-- sessao: lista maior que o limite nao pode ser enviada parcialmente\n");
    modoQtdAddons = 33;
    escolher(1);
    sync_sujar_addons();
    sync_iniciar();
    ateTerminar();
    confere("push parcial bloqueado", pushAddonsChamado == 0);
    printf("%s\n", falhas ? "FALHOU" : "PASSOU");
    return falhas ? 1 : 0;
  }
  if (argc > 1 && !strcmp(argv[1], "troca")) {
    // Profile 1 already chosen; the person goes back to 2 with 1's cycle in the air.
    // Nothing from 1's cycle may be applied to 2 (owner's C9, 24/09: collections,
    // library, Trakt and 103 progress rows of 1 inside 2).
    printf("-- sessao: no perfil 1, troca para o 2 com o ciclo do 1 no ar\n");
    escolher(1);
    segurarCol = 1;
    sync_iniciar();
    pthread_mutex_lock(&trava);
    while (!puxandoCol) pthread_cond_wait(&sinal, &trava);
    pthread_mutex_unlock(&trava);
    escolher(2);
    sync_iniciar();                    // app.c, ramo da escolha: fio vivo
    pthread_mutex_lock(&trava);
    segurarCol = 0;
    pthread_cond_broadcast(&sinal);
    pthread_mutex_unlock(&trava);
    ateTerminar();
    ateTerminar();
    confere("colecoes do perfil 1 nao aplicadas no 2", colDoOutro == 0);
    confere("ciclo do perfil 2 rodou e aplicou as dele", colDoCerto > 0);
    confere("ordem final e a do perfil 2", !strcmp(catordem_chave(0), "xperience_movie_foryou"));
    printf("%s\n", falhas ? "FALHOU" : "PASSOU");
    return falhas ? 1 : 0;
  }
  carregarAtivo();                     // main.c: perfis_carregar_ativo()
  printf("-- sessao: salvo=%d, escolhe=%d%s%s\n", ativo, alvo,
         segura ? ", responde com o 1o ciclo no ar" :
         tarde ? ", responde antes de sync_passo ver o fio acabar" : "",
         frio ? ", sem cache" : "");
  segurar = segura;
  sync_iniciar();                      // app_iniciar, com sessao gravada
  if (segura) esperarPuxando();
  else if (tarde) { int i; for (i = 0; i < 2000 && sync_estado() == SYNC_RODANDO; i++) usleep(1000); }
  else { ateTerminar(); quadros(2); }  // "[sync] ciclo interrompido"

  escolher(alvo);                      // perfilsel_concluido()
  sync_iniciar();                      // app.c, ramo da escolha

  if (!frio) {
    // BEFORE any network response for the chosen profile.
    confere("ordem do perfil escolhido ja na memoria antes da rede",
            rpcCatHome == 0 && !strcmp(catordem_chave(0), esperada));
    confere("home remontada nessa ordem antes da rede",
            remontagens > 0 && !strcmp(primeiraNaRemontagem, esperada));
  }
  remAntes = remontagens;
  rpcAntes = rpcCatHome;
  if (segura) soltar();
  ateTerminar();
  // The interrupted cycle cannot swallow the chosen profile's cycle: if the
  // thread was still alive when the person answered, the full cycle has to
  // start when it ends, and not five minutes later (sync_periodico).
  ateTerminar();
  confere("ciclo completo do perfil escolhido rodou", rpcCatHome > rpcAntes);
  confere("ordem final e a da conta", !strcmp(catordem_chave(0), esperada));
  if (frio)
    confere("sem cache: a resposta da conta remonta a home", remontagens > remAntes);
  else
    confere("mesma ordem na resposta da conta: nenhuma remontagem a mais",
            remontagens == remAntes);
  printf("%s\n", falhas ? "FALHOU" : "PASSOU");
  return falhas ? 1 : 0;
}
