// Contract of progress with the account: the push body has the web's format, the
// pull accepts the formats the server returns, and the rollback scenario (an old
// pull applied on top of the just-watched local) does NOT regress.
// No network: sessao_rpc is a double that records the request and returns what
// was agreed.
#include "syncprog.h"
#include "progresso.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---- doubles ---------------------------------------------------------------
static char *arquivo;
static int   perfil = 1;
static long long agora = 1757000000000LL;

char *dados_ler(const char *n) { (void)n; return arquivo ? strdup(arquivo) : NULL; }
int   dados_gravar(const char *n, const char *c) { (void)n; free(arquivo); arquivo = strdup(c); return 1; }
int   dados_apagar(const char *n) { (void)n; free(arquivo); arquivo = NULL; return 1; }
const char *dados_cliente_id(void) { return "cliente-teste-0001"; }
int   perfis_ativo(void) { return perfil; }
static long long relogio(void) { return agora; }

static char ultimaFuncao[64], ultimoCorpo[4096];
static int  chamadas, proximoStatus = 200;
static const char *proximaResposta = "[]";
char *sessao_rpc(const char *funcao, const char *corpo, int *status) {
  snprintf(ultimaFuncao, sizeof ultimaFuncao, "%s", funcao);
  snprintf(ultimoCorpo, sizeof ultimoCorpo, "%s", corpo);
  chamadas++;
  if (status) *status = proximoStatus;
  return strdup(proximaResposta);
}

// Catalog: only tt1234567 and tt7654321 exist.
static int aplicadosNoCatalogo;
static double ultimaPosAplicada;
int cat_indice_por_imdb(const char *imdb) {
  if (!strcmp(imdb, "tt1234567")) return 0;
  if (!strcmp(imdb, "tt7654321")) return 1;
  return -1;
}
void cat_aplicar_progresso(int i, double pos, double dur, int t, int e) {
  (void)i; (void)dur; (void)t; (void)e;
  aplicadosNoCatalogo++;
  ultimaPosAplicada = pos;
}

static void zerar(void) {
  free(arquivo); arquivo = NULL;
  prog_invalidar();
  syncprog_esquecer();
  chamadas = 0; proximoStatus = 200; proximaResposta = "[]";
  aplicadosNoCatalogo = 0; ultimaPosAplicada = -1;
  ultimoCorpo[0] = 0; ultimaFuncao[0] = 0;
}

static int tem(const char *trecho) { return strstr(ultimoCorpo, trecho) != NULL; }

static ProgRegistro porChave(const char *chave) {
  ProgRegistro c; memset(&c, 0, sizeof c);
  prog_por_chave(chave, &c);
  return c;
}

// ---- casos -----------------------------------------------------------------

static void pushNoFormatoDoWeb(void) {
  ProgRegistro r[8];
  zerar();
  agora = 1757000100000LL;
  assert(prog_gravar_local("tt1234567", 4, 9, 1432, 2640));      // serie de catalogo
  assert(prog_gravar_local("tt7654321", 0, 0, 5400, 7200));      // filme
  assert(prog_gravar_local("tt5550000", 0, 0, 10, 30));          // dur < 60s: nao vai
  assert(prog_pendentes(r, 8) == 3);

  assert(syncprog_empurrar() == 2);
  assert(chamadas == 1 && !strcmp(ultimaFuncao, "sync_push_watch_progress"));
  assert(tem("\"p_profile_id\":1"));
  assert(tem("\"p_origin_client_id\":\"cliente-teste-0001\""));
  // Serie: chave do web, tipo certo, episodio separado, video_id sintetico, ms.
  assert(tem("\"content_id\":\"tt1234567\""));
  assert(tem("\"content_type\":\"series\""));
  assert(tem("\"video_id\":\"__nuvio_episode__:4:9\""));
  assert(tem("\"season\":4") && tem("\"episode\":9"));
  assert(tem("\"position\":1432000") && tem("\"duration\":2640000"));
  assert(tem("\"last_watched\":1757000100000"));
  assert(tem("\"progress_key\":\"tt1234567_s4e9\""));
  // Filme: season/episode nulos, video_id = content_id, chave = content_id.
  assert(tem("\"content_type\":\"movie\""));
  assert(tem("\"video_id\":\"tt7654321\""));
  assert(tem("\"season\":null") && tem("\"episode\":null"));
  assert(tem("\"progress_key\":\"tt7654321\""));
  // The old format does NOT appear.
  assert(!tem("tt1234567:4:9"));
  assert(!tem("tt5550000"));
  // 2xx: the two sent stop being pending; the short one stays.
  assert(prog_pendentes(r, 8) == 1 && !strcmp(r[0].chave, "tt5550000"));
  // With no worthwhile pending ones, there is no request.
  chamadas = 0;
  assert(syncprog_empurrar() == 0 && chamadas == 0);
  puts("ok  push: formato do web, so pendentes, marca empurrados em 2xx");
}

static void pushFalhoMantemPendente(void) {
  ProgRegistro r[8];
  zerar();
  assert(prog_gravar_local("tt1234567", 4, 9, 1432, 2640));
  proximoStatus = 500;
  assert(syncprog_empurrar() == -1);
  assert(prog_pendentes(r, 8) == 1 && r[0].pendente);
  puts("ok  push com erro: continua pendente");
}

static void pullAceitaOsFormatosDoServidor(void) {
  ProgRegistro s;
  zerar();
  agora = 1757000200000LL;
  proximaResposta =
    "[{\"content_id\":\"tt1234567\",\"content_type\":\"series\",\"season\":4,\"episode\":9,"
    "  \"position_ms\":900000,\"duration_ms\":2640000,\"position\":900000,\"duration\":2640000,"
    "  \"updated_at\":\"2026-09-04T18:00:00.250+00:00\",\"progress_key\":\"tt1234567_s4e9\"},"
    " {\"content_id\":\"tt7654321\",\"content_type\":\"movie\",\"season\":null,\"episode\":null,"
    "  \"position\":5400000,\"duration\":7200000,\"last_watched\":1757000150000},"
    " {\"content_id\":\"tt5550000:2:3\",\"position\":1000,\"duration\":100000,\"last_watched\":1757000150},"
    " {\"content_id\":\"tt9990000\",\"position_ms\":10,\"duration_ms\":500}]";
  assert(syncprog_puxar() == 3);            // the one with dur <= 1s is left out
  assert(!strcmp(ultimaFuncao, "sync_pull_watch_progress") && tem("\"p_profile_id\":1"));
  assert(syncprog_puxadas() == 3);
  { int casaram = -1;
    assert(syncprog_aplicar(&casaram) == 3);
    assert(casaram == 2 && aplicadosNoCatalogo == 2);   // tt5550000 is not in the catalog
    assert(syncprog_puxadas() == 0); }
  s = porChave("tt1234567_s4e9");
  assert(s.chave[0] && s.posSeg == 900 && s.durSeg == 2640 && !s.pendente);
  assert(s.lastWatchedMs == 1788544800250LL);        // 2026-09-04T18:00:00.250Z
  s = porChave("tt7654321");
  assert(s.chave[0] && s.posSeg == 5400 && s.lastWatchedMs == 1757000150000LL && !strcmp(s.tipo, "movie"));
  // Cliente antigo mandou id composto: chave recalculada, segundos virados em ms.
  s = porChave("tt5550000_s2e3");
  assert(s.chave[0] && s.temporada == 2 && s.episodio == 3 && !strcmp(s.contentId, "tt5550000"));
  assert(s.lastWatchedMs == 1757000150000LL);
  assert(!porChave("tt9990000").chave[0]);
  puts("ok  pull: ISO e numero, ms e s, id composto, retem sem catalogo");
}

static void pullEpisodioDoNuvioComCamposAlternativos(void) {
  ProgRegistro s;
  zerar();
  proximaResposta =
    "[{\"contentId\":\"tt13207736\",\"content_type\":\"series\","
    "\"season_number\":4,\"episode_number\":2,"
    "\"position_ms\":1200000,\"duration_ms\":3000000,"
    "\"last_watched\":1757000150000},"
    "{\"content_id\":\"tt13207736\",\"video_id\":\"__nuvio_episode__:4:3\","
    "\"position\":1200,\"duration\":3000,\"last_watched\":1757000160000}]";
  assert(syncprog_puxar() == 2);
  assert(syncprog_aplicar(NULL) == 2);
  s = porChave("tt13207736_s4e2");
  assert(s.chave[0] && s.posSeg == 1200 && s.durSeg == 3000);
  s = porChave("tt13207736_s4e3");
  assert(s.chave[0] && s.posSeg == 1200 && s.durSeg == 3000);
  puts("ok  pull: Lizzie Borden da conta conserva temporada/episodio e segundos antigos");
}

static void pullArcoComPosicaoSemDuracao(void) {
  ProgRegistro s;
  zerar();
  // Format found in the previous app: the arc's card in content_id, the main
  // series' episode in video_id. Position and date values are synthetic.
  proximaResposta =
    "[{\"content_id\":\"tmdb:299939\",\"content_type\":\"series\","
    "\"season\":1,\"episode\":1,\"video_id\":\"tt13207736:4:1\","
    "\"position\":1440000,\"duration\":0,\"last_watched\":1800000000000}]";
  assert(syncprog_puxar() == 1);
  assert(syncprog_aplicar(NULL) == 1);
  s = porChave("tt13207736_s4e1");
  assert(!strcmp(s.contentId, "tt13207736"));
  assert(s.temporada == 4 && s.episodio == 1);
  assert(s.posSeg == 1440.0 && s.durSeg == 0 && !s.pendente);
  assert(!porChave("tmdb:299939_s1e1").chave[0]);
  puts("ok  pull: arco de Lizzie Borden sem duracao conserva identidade e posicao");
}

static void rollbackNaoAcontece(void) {
  ProgRegistro s;
  zerar();
  agora = 1757000300000LL;
  // 1. Assistiu aqui ate 1500s. Pendente.
  assert(prog_gravar_local("tt1234567", 4, 9, 1500, 2640));
  // 2. Ciclo: pull traz o servidor ANTIGO (900s, 5 min atras) ...
  proximaResposta =
    "[{\"content_id\":\"tt1234567\",\"season\":4,\"episode\":9,"
    "  \"position\":900000,\"duration\":2640000,\"last_watched\":1757000000000}]";
  assert(syncprog_puxar() == 1);
  // 3. ... and pushes the new one.
  assert(syncprog_empurrar() == 1);
  assert(tem("\"position\":1500000"));
  // 4. On the main thread, the pulled one is applied. Before the fix, here the
  //    position went back to 900 and the file was rewritten with it.
  assert(syncprog_aplicar(NULL) == 0);
  assert(aplicadosNoCatalogo == 0);
  s = porChave("tt1234567_s4e9");
  assert(s.posSeg == 1500 && !s.pendente);           // already went up, and stays 1500
  // 5. Next cycle: the server now has ours (or something newer). It comes in.
  proximaResposta =
    "[{\"content_id\":\"tt1234567\",\"season\":4,\"episode\":9,"
    "  \"position\":1600000,\"duration\":2640000,\"last_watched\":1757000400000}]";
  assert(syncprog_puxar() == 1 && syncprog_aplicar(NULL) == 1);
  assert(aplicadosNoCatalogo == 1 && ultimaPosAplicada == 1600);
  assert(porChave("tt1234567_s4e9").posSeg == 1600);
  // 6. An old echo after that does not regress.
  proximaResposta =
    "[{\"content_id\":\"tt1234567\",\"season\":4,\"episode\":9,"
    "  \"position\":900000,\"duration\":2640000,\"last_watched\":1757000000000}]";
  assert(syncprog_puxar() == 1 && syncprog_aplicar(NULL) == 0);
  assert(porChave("tt1234567_s4e9").posSeg == 1600);
  puts("ok  rollback: pull antigo nao volta a posicao, nem antes nem depois do push");
}

static void migradoSobeComChaveCerta(void) {
  zerar();
  // File in the old format: catalog series (5 columns) and a Trakt item.
  arquivo = strdup("tt1234567\t1432\t2640\t4\t9\ntt7654321:1:2\t100\t3000\n");
  prog_invalidar();
  agora = 1757000500000LL;
  assert(syncprog_empurrar() == 2);
  assert(tem("\"progress_key\":\"tt1234567_s4e9\"") && tem("\"content_type\":\"series\""));
  assert(tem("\"progress_key\":\"tt7654321_s1e2\"") && tem("\"content_id\":\"tt7654321\""));
  assert(!tem("tt7654321:1:2"));
  // With no known time, the current one goes — never 0.
  assert(tem("\"last_watched\":1757000500000"));
  puts("ok  linhas antigas sobem como serie, com a chave do web");
}

int main(void) {
  prog_definir_relogio(relogio);
  pushNoFormatoDoWeb();
  pushFalhoMantemPendente();
  pullAceitaOsFormatosDoServidor();
  pullEpisodioDoNuvioComCamposAlternativos();
  pullArcoComPosicaoSemDuracao();
  rollbackNaoAcontece();
  migradoSobeComChaveCerta();
  puts("syncprog: tudo ok");
  return 0;
}
