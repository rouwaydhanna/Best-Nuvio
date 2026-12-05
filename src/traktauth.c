#include "traktauth.h"
#include "idioma.h"
#include "nuvem.h"
#include "dados.h"
#include "rede.h"
#include "trakt.h"
#include "sync.h"
#include "sessao.h"
#include "descoberta.h"
#include "js.h"
#include "jsw.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <time.h>

// THE LINK IS PER PROFILE: trakt-p<N>.txt and trakt-fluxo-p<N>.txt.
//
// Until now it was ONE trakt.txt per device, and profile 2 of an account used
// profile 1's Trakt — watchlist, "continuar assistindo", history, everything.
// Owner's report on C9 (account with 2 profiles): "profile 2 shows the same Trakt
// as 1", with "[trakt] vinculo desta TV mantido" in the log right after the switch. The
// official app keeps provider credentials per profile
// (sync_pull_provider_credentials takes p_profile_id), and this file now
// says the same.
//
// MIGRATION OF THE OLD trakt.txt: it belongs to PROFILE 1, and only to it. Before profiles
// the app always synced profile 1 (perfis.h), so whoever linked Trakt
// on this TV linked profile 1. It is RENAMED to trakt-p1.txt on the first
// read (see migrarLegado) and is not copied to any other profile — copying
// would be recreating exactly the leak this separation exists to close.
// If profile 1 already has its own file, the old one is stale and is only deleted. The
// same goes for the pending request (trakt-fluxo.txt).
#define TRA_ARQ_LEGADO   "trakt.txt"
#define TRA_FLUXO_LEGADO "trakt-fluxo.txt"
#define TRA_ARQ_FMT      "trakt-p%d.txt"
#define TRA_FLUXO_FMT    "trakt-fluxo-p%d.txt"
// How many profiles logout sweeps. Same ceiling as fontepref/buscasrec (double
// CONTA_PERFIL_MAX): dados_apagar on a file that doesn't exist costs nothing.
#define TRA_PERFIS 16
#define TRA_BASE "https://auth.trakt.tv"
#define TRA_TOKEN_PROXY "https://betternuvio.vercel.app/api/trakt-token"
// When Trakt doesn't send `interval`, 5s is what its documentation suggests.
#define TRA_POLL_PADRAO 5000u

static TraEstado estado = TRA_PARADO;
static char deviceCode[128];
static char userCode[32];
static char url[160];
static char erro[200];
static char token[300], refresh[300];
// 1 when carregar found the access token expired on paper but with a valid
// refresh: renewal goes out in the first step, without waiting for the first 401 and without
// spending the discovery cycle's calls on a dead credential.
static int renovacaoPend;
static unsigned pollMs = TRA_POLL_PADRAO;
static unsigned proximoPoll, comecouMs, limiteMs;
// Deadline in WALL-CLOCK time, not in ticks: the request must survive an
// app restart, and SDL_GetTicks resets along with the process.
static long expiraEm;

static pthread_t fio;
static int fioVivo, fioPronto;

// WHOSE THE STATE ABOVE IS. `perfil` chooses the files; `geracao` goes up on
// each profile switch. A thread that left before the switch (code poll,
// renewal) returns with the response for the PREVIOUS profile: publishing into the variables
// here would hand profile 1's token to 2 — the same leak, only through a race.
// The thread carries the generation and profile from when it left, compares under the lock and, if
// changed, writes the result to its own profile's file without touching the live state.
// It writes rather than discards because renewal ROTATES the refresh: throwing away the
// response would kill the previous profile's link.
static int perfil = 1;
static unsigned geracao;
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
// Copied on the main thread by soltar(), before pthread_create: the thread doesn't
// read the live `refresh`/`deviceCode`, which the profile switch zeroes.
static unsigned gerFio;
static int perfilFio;
static char refreshFio[300], deviceCodeFio[128];
// 1 when the thread just got the token and the main loop hasn't applied it
// yet. Applying inside the thread would touch trakt.c while the UI reads from it.
static int tokenNovo;
static long criadoEm, expiraSeg;   // of the token: the web requires both on the account
static int  pushPendente;          // the account doesn't have this token yet (push failed or never went out)

static char *postar(const char *caminho, const char *corpo, int *status) {
  char completo[300], chave[160], bearer[1400];
  const char *cab[3];
  if (!strcmp(caminho, "/oauth/device/token") || !strcmp(caminho, "/oauth/token")) {
    const char *sessao = sessao_token();
    if (!sessao[0]) { if (status) *status = 401; return NULL; }
    snprintf(bearer, sizeof bearer, "Authorization: Bearer %s", sessao);
    cab[0] = bearer;
    cab[1] = NULL;
    return rede_postar_st(TRA_TOKEN_PROXY, 20, cab, corpo, status);
  }
  snprintf(completo, sizeof completo, "%s%s", TRA_BASE, caminho);
  snprintf(chave, sizeof chave, "trakt-api-key: %s", nuvem_trakt_cliente());
  // The authentication calls use the same headers as the Trakt API.
  cab[0] = "trakt-api-version: 2";
  cab[1] = chave;
  cab[2] = NULL;
  return rede_postar_st(completo, 20, cab, corpo, status);
}

// ---------------------------------------------------------------- disco

// THE PENDING REQUEST goes to disk. Without this the device code lived only in
// memory: it was enough for the app to restart — or the deploy itself — for the
// authorization done on the phone to have no one left asking for it. That is
// exactly what happened: the owner authorized and the app "didn't update", because
// the instance that had requested the code no longer existed. The web app keeps the
// same state (TraktAuthStore.saveDeviceFlow).
// THE NAME RETURNS BY VALUE, and not in a static buffer: the poll and renewal
// threads build the file name for THEIR profile while the main loop
// builds the new profile's. A shared buffer could swap one for the other
// midway — writing profile 1's token to trakt-p2.txt, which is the whole defect.
typedef struct { char s[40]; } TraNome;
static TraNome arqToken(int p) {
  TraNome n;
  snprintf(n.s, sizeof n.s, TRA_ARQ_FMT, p);
  return n;
}
static TraNome arqFluxo(int p) {
  TraNome n;
  snprintf(n.s, sizeof n.s, TRA_FLUXO_FMT, p);
  return n;
}

static void gravarFluxo(void) {
  char buf[600];
  snprintf(buf, sizeof buf, "%s\t%s\t%s\t%ld\n", deviceCode, userCode, url, expiraEm);
  dados_gravar(arqFluxo(perfil).s, buf);
}

static void esquecerFluxo(void) {
  deviceCode[0] = userCode[0] = 0;
  expiraEm = 0;
  dados_apagar(arqFluxo(perfil).s);
}

// An old file becomes profile 1's (see the note at the top). Idempotent: without
// the old file it does nothing, and it runs on every carregar.
static void migrarUm(const char *legado, const char *novo) {
  char *b = dados_ler(legado), *ja;
  char alvo[40];
  if (!b) return;
  snprintf(alvo, sizeof alvo, "%s", novo);   // `novo` is a temporary of arq*()
  ja = dados_ler(alvo);
  if (ja) {
    free(ja);
    dados_apagar(legado);
    printf("[trakt] %s antigo descartado: o perfil 1 ja tem %s\n", legado, alvo);
  } else if (dados_gravar(alvo, b)) {
    dados_apagar(legado);
    printf("[trakt] %s migrado para %s (so o perfil 1)\n", legado, alvo);
  }
  fflush(stdout);
  free(b);
}
static void migrarLegado(void) {
  migrarUm(TRA_ARQ_LEGADO, arqToken(1).s);
  migrarUm(TRA_FLUXO_LEGADO, arqFluxo(1).s);
}

static void gravarLinha(int p, const char *tk, const char *rf, long criado,
                        long expira, int pendente) {
  char buf[800];
  // Same format as the previous art/trakt.txt ("token<TAB>clientId"), so the
  // file stays readable to whoever already knew that one. The difference is the
  // LOCATION: here it is the installation folder, not the package.
  // Columns 3-6 (refresh, created_at, expires_in, pending) are new: without the
  // refresh stored the token can't be resent to the account after a
  // restart, and the failed push was lost forever.
  snprintf(buf, sizeof buf, "%s\t%s\t%s\t%ld\t%ld\t%d\n", tk, nuvem_trakt_cliente(),
           rf, criado, expira, pendente);
  dados_gravar(arqToken(p).s, buf);
}

static void gravar(void) {
  gravarLinha(perfil, token, refresh, criadoEm, expiraSeg, pushPendente);
}

// Zeroes what belongs to the profile in memory. Does NOT delete a file nor touch trakt.c.
static void zerarEstado(void) {
  token[0] = refresh[0] = url[0] = erro[0] = 0;
  deviceCode[0] = userCode[0] = 0;
  expiraEm = 0;
  criadoEm = expiraSeg = 0;
  pushPendente = 0;
  renovacaoPend = 0;
  tokenNovo = 0;
  comecouMs = 0;
  pollMs = TRA_POLL_PADRAO;
  estado = TRA_PARADO;
}

int traktauth_carregar(void) {
  char *b;
  char *col[6] = { NULL, NULL, NULL, NULL, NULL, NULL };
  migrarLegado();
  b = dados_ler(arqToken(perfil).s);
  if (!b) goto fluxo;
  { char *fim = b + strlen(b);
    while (fim > b && (fim[-1] == '\n' || fim[-1] == '\r')) *--fim = 0; }
  { int i; col[0] = b;
    for (i = 1; i < 6 && col[i - 1]; i++) { col[i] = strchr(col[i - 1], '\t'); if (col[i]) *col[i]++ = 0; } }
  if (!col[1] || strcmp(col[1], nuvem_trakt_cliente())) {
    // Tokens from the previous application stop being valid after rotation.
    free(b);
    dados_apagar(arqToken(perfil).s);
    dados_apagar(arqFluxo(perfil).s);
    goto fluxo;
  }
  if (col[2]) snprintf(refresh, sizeof refresh, "%s", col[2]);
  criadoEm  = col[3] ? atol(col[3]) : 0;
  expiraSeg = col[4] ? atol(col[4]) : 0;
  // An old file (2 columns) doesn't say whether the account received it: assume not and
  // try once — the server responds, and the response goes to the log.
  pushPendente = col[5] ? atoi(col[5]) : 1;
  if (b[0]) {
    snprintf(token, sizeof token, "%s", b);
    // Expired on paper: criadoEm+expiraSeg have already passed. Setting this token would make
    // every call of the first discovery cycle go out to the network and come back
    // 401 — seconds per call, in the pool the rest of the home also uses. With
    // a refresh in hand, renewal resolves it first; the step applies the new token and
    // triggers a rebuild of the rows.
    if (refresh[0] && criadoEm > 0 && expiraSeg > 0 &&
        (long)time(NULL) >= criadoEm + expiraSeg - 300) {
      renovacaoPend = 1;
      printf("[trakt] token vencido no arquivo — renovando antes do 401\n");
    } else {
      trakt_definir(token, nuvem_trakt_cliente());
    }
    estado = TRA_LIGADO;
  }
  free(b);
  if (token[0]) return 1;

fluxo:
  // No token, but there may be a request in progress from before the restart.
  { char *f = dados_ler(arqFluxo(perfil).s);
    if (f) {
      char *c[4] = { f, NULL, NULL, NULL };
      int i;
      for (i = 1; i < 4 && c[i - 1]; i++) {
        c[i] = strchr(c[i - 1], '\t');
        if (c[i]) *c[i]++ = 0;
      }
      { char *fim = f + strlen(f);
        while (fim > f && (fim[-1] == '\n' || fim[-1] == '\r')) *--fim = 0; }
      if (c[3]) {
        long agora = (long)time(NULL);
        long ate = atol(c[3]);
        if (ate > agora + 5) {
          snprintf(deviceCode, sizeof deviceCode, "%s", c[0]);
          snprintf(userCode, sizeof userCode, "%s", c[1]);
          snprintf(url, sizeof url, "%s", c[2]);
          expiraEm = ate;
          estado = TRA_AGUARDANDO;
          printf("[trakt] retomando o pedido pendente (%lds restantes)\n", ate - agora);
        } else {
          dados_apagar(arqFluxo(perfil).s);
        }
      }
      free(f);
    } }
  return 0;
}

int traktauth_carregar_perfil(int p) {
  pthread_mutex_lock(&trava);
  perfil = p > 0 ? p : 1;
  geracao++;
  zerarEstado();
  pthread_mutex_unlock(&trava);
  return traktauth_carregar();
}

int traktauth_trocar_perfil(int p) {
  int antes;
  if (p <= 0) p = 1;
  if (p == perfil) return 0;
  antes = trakt_ativo() || token[0];
  // The credential IN USE goes out entirely, whether it comes from this file or from the account
  // (sync.c, temTraktRem): trakt_esquecer zeroes trakt.c's token and the tables
  // of the last read. What the new profile has arrives through traktauth_carregar
  // (local link) or the next sync cycle (its account credential).
  trakt_esquecer();
  traktauth_carregar_perfil(p);
  printf("[trakt] perfil %d: %s\n", perfil,
         token[0] ? "vinculo deste perfil carregado" : "sem vinculo neste perfil");
  fflush(stdout);
  return antes || trakt_ativo() || token[0];
}

int traktauth_perfil(void) { return perfil; }

void traktauth_esquecer(void) {
  int p;
  pthread_mutex_lock(&trava);
  geracao++;
  zerarEstado();
  // LOGOUT: the link of ALL profiles goes out, and the old file too. The
  // next one to enter starts on profile 1 of their account (perfis_esquecer), and a
  // leftover trakt-p1.txt would be the Trakt of whoever left.
  for (p = 0; p <= TRA_PERFIS; p++) {
    dados_apagar(arqToken(p).s);
    dados_apagar(arqFluxo(p).s);
  }
  dados_apagar(TRA_ARQ_LEGADO);
  dados_apagar(TRA_FLUXO_LEGADO);
  perfil = 1;
  pthread_mutex_unlock(&trava);
}

// 1 when the thread still speaks for the profile in effect. Call with the lock.
static int fioAtual(void) { return gerFio == geracao; }

// ---------------------------------------------------------------- fluxo

static void *fioPedir(void *u) {
  Jsw w;
  char *r;
  int st = 0;
  char dc[128] = "", uc[32] = "", vu[160] = "";
  unsigned novoPoll = 0, novoLimite = 600000u;
  (void)u;

  if (!nuvem_trakt_cliente()[0] || !sessao_token()[0]) {
    // A COMPILATION case, not the user's: the package came out without the application
    // keys. Saying so keeps the person from trying again forever.
    pthread_mutex_lock(&trava);
    if (fioAtual()) {
      snprintf(erro, sizeof erro, "entre na conta para conectar o Trakt");
      estado = TRA_ERRO;
    }
    pthread_mutex_unlock(&trava);
    fioPronto = 1;
    return NULL;
  }

  jsw_iniciar(&w);
  jsw_obj_ini(&w);
  jsw_cs(&w, "client_id", nuvem_trakt_cliente());
  jsw_obj_fim(&w);
  r = postar("/oauth/device/code", jsw_texto_final(&w), &st);
  jsw_livre(&w);

  if (r && st >= 200 && st < 300) {
    const char *fim = r + strlen(r);
    double intervalo, expira;
    js_texto(r, fim, "device_code", dc, sizeof dc);
    js_texto(r, fim, "user_code", uc, sizeof uc);
    js_texto(r, fim, "verification_url", vu, sizeof vu);
    intervalo = js_num(r, fim, "interval", 0);
    expira = js_num(r, fim, "expires_in", 0);
    if (intervalo >= 1.0 && intervalo <= 60.0) novoPoll = (unsigned)(intervalo * 1000.0);
    if (expira > 30.0 && expira < 3600.0) novoLimite = (unsigned)(expira * 1000.0);
  }
  pthread_mutex_lock(&trava);
  // Request from a profile that is no longer on screen: the code isn't shown to
  // anyone, so there is nothing to keep.
  if (!fioAtual()) {
    pthread_mutex_unlock(&trava);
    free(r);
    fioPronto = 1;
    return NULL;
  }
  erro[0] = 0;
  snprintf(deviceCode, sizeof deviceCode, "%s", dc);
  snprintf(userCode, sizeof userCode, "%s", uc);
  snprintf(url, sizeof url, "%s", vu);
  if (novoPoll) pollMs = novoPoll;
  limiteMs = novoLimite;
  if (!deviceCode[0] || !userCode[0]) {
    if (st == 429) snprintf(erro, sizeof erro, "o Trakt pediu para esperar; tente daqui a pouco");
    else snprintf(erro, sizeof erro, i18n("nao consegui pedir o codigo ao Trakt (HTTP %d)"), st);
    estado = TRA_ERRO;
  } else {
    if (!url[0]) snprintf(url, sizeof url, "https://auth.trakt.tv/activate");
    expiraEm = (long)time(NULL) + (long)(limiteMs / 1000u);
    gravarFluxo();
    estado = TRA_AGUARDANDO;
  }
  pthread_mutex_unlock(&trava);
  free(r);
  fioPronto = 1;
  return NULL;
}

static void *fioPoll(void *u) {
  Jsw w;
  char *r;
  int st = 0;
  (void)u;

  jsw_iniciar(&w);
  jsw_obj_ini(&w);
  jsw_cs(&w, "code", deviceCodeFio);
  jsw_obj_fim(&w);
  r = postar("/oauth/device/token", jsw_texto_final(&w), &st);
  jsw_livre(&w);

  pthread_mutex_lock(&trava);
  if (!fioAtual()) {
    // The profile changed with the poll in flight. Authorized: the link belongs to the profile that
    // requested the code, and goes to ITS file — the profile in effect sees
    // nothing. Any other response is simply discarded.
    char t[300], rf[300] = "";
    if (r && st >= 200 && st < 300 &&
        js_texto(r, r + strlen(r), "access_token", t, sizeof t)) {
      js_texto(r, r + strlen(r), "refresh_token", rf, sizeof rf);
      gravarLinha(perfilFio, t, rf,
                  (long)js_num(r, r + strlen(r), "created_at", (double)time(NULL)),
                  (long)js_num(r, r + strlen(r), "expires_in", 86400), 1);
      dados_apagar(arqFluxo(perfilFio).s);
      printf("[trakt] autorizacao do perfil %d chegou depois da troca; guardada no arquivo dele\n",
             perfilFio);
    }
    pthread_mutex_unlock(&trava);
    free(r);
    fioPronto = 1;
    return NULL;
  }
  if (r && st >= 200 && st < 300) {
    char t[300];
    if (js_texto(r, r + strlen(r), "access_token", t, sizeof t)) {
      snprintf(token, sizeof token, "%s", t);
      // The refresh goes along to the account: without it, the link dies on the day
      // the access token expires and the web app would have no way to renew it.
      if (!js_texto(r, r + strlen(r), "refresh_token", refresh, sizeof refresh))
        refresh[0] = 0;
      // The web stores created_at and expires_in on the account and decides to renew
      // by them. Without both the server refuses the row (HTTP 400) and the link
      // stays only on this TV.
      criadoEm  = (long)js_num(r, r + strlen(r), "created_at", (double)time(NULL));
      expiraSeg = (long)js_num(r, r + strlen(r), "expires_in", 86400);
      tokenNovo = 1;
      esquecerFluxo();
      estado = TRA_LIGADO;
    } else {
      snprintf(erro, sizeof erro, "o Trakt respondeu sem token");
      estado = TRA_ERRO;
    }
  } else if (st == 400) {
    /* not authorized yet: keep asking */
  } else if (st == 429) {
    // Trakt said to slow down. Raise the interval, with a ceiling.
    pollMs += 5000u;
    if (pollMs > 60000u) pollMs = 60000u;
  } else if (st == 409) {
    snprintf(erro, sizeof erro, "este codigo ja foi usado");
    esquecerFluxo();
    estado = TRA_ERRO;
  } else if (st == 410) {
    snprintf(erro, sizeof erro, "o codigo expirou");
    esquecerFluxo();
    estado = TRA_ERRO;
  } else if (st == 418) {
    snprintf(erro, sizeof erro, "autorizacao negada no Trakt");
    esquecerFluxo();
    estado = TRA_ERRO;
  } else if (st) {
    snprintf(erro, sizeof erro, i18n("falha ao trocar o codigo (HTTP %d)"), st);
    estado = TRA_ERRO;
  }
  pthread_mutex_unlock(&trava);
  free(r);
  fioPronto = 1;
  return NULL;
}

// Sends the token to the ACCOUNT, so the person's other devices inherit the
// link. The credential_json shape is the web app's (credentialJsonFromState):
// access_token, refresh_token, token_type, created_at, expires_in.
static void empurrarParaConta(void) {
  Jsw c;
  if (!token[0] || !sessao_logada()) return;
  jsw_iniciar(&c);
  jsw_obj_ini(&c);
  jsw_cs(&c, "access_token", token);
  if (refresh[0]) jsw_cs(&c, "refresh_token", refresh);
  jsw_cs(&c, "token_type", "bearer");
  jsw_ci(&c, "created_at", (int)(criadoEm ? criadoEm : (long)time(NULL)));
  jsw_ci(&c, "expires_in", (int)(expiraSeg > 0 ? expiraSeg : 86400));
  jsw_obj_fim(&c);
  // A 4xx refusal also ends the pending state: this server doesn't accept "trakt"
  // (400 22023, same as what the web sees) and insisting on every cycle would be noise.
  // The link remains valid on this TV, kept on disk.
  if (sync_empurrar_credencial("trakt", jsw_texto_final(&c)) != 0) { pushPendente = 0; gravar(); }
  jsw_livre(&c);
}

// RENEW VIA REFRESH TOKEN. The refresh was always WRITTEN (column 3 of
// trakt.txt) but never used — an expired access token stayed forever,
// and the screen said "connected" with everything returning 401. Standard OAuth grant_type;
// Trakt responds with a NEW refresh (rotation), which goes along to the account.
static void *fioRenovar(void *u) {
  Jsw w;
  char *r;
  int st = 0;
  (void)u;
  jsw_iniciar(&w);
  jsw_obj_ini(&w);
  jsw_cs(&w, "refresh_token", refreshFio);
  jsw_cs(&w, "redirect_uri", "urn:ietf:wg:oauth:2.0:oob");
  jsw_cs(&w, "grant_type", "refresh_token");
  jsw_obj_fim(&w);
  r = postar("/oauth/token", jsw_texto_final(&w), &st);
  jsw_livre(&w);

  pthread_mutex_lock(&trava);
  if (!fioAtual()) {
    // Renewal for the PREVIOUS profile. The old refresh died in this response, so
    // discarding would kill that profile's link: the new pair goes to its
    // file, with a pending push to the account (goes out when it becomes active again).
    char t[300], rf[300] = "";
    if (r && st >= 200 && st < 300 &&
        js_texto(r, r + strlen(r), "access_token", t, sizeof t)) {
      js_texto(r, r + strlen(r), "refresh_token", rf, sizeof rf);
      gravarLinha(perfilFio, t, rf,
                  (long)js_num(r, r + strlen(r), "created_at", (double)time(NULL)),
                  (long)js_num(r, r + strlen(r), "expires_in", 86400), 1);
      printf("[trakt] renovacao do perfil %d chegou depois da troca; guardada no arquivo dele\n",
             perfilFio);
    }
    pthread_mutex_unlock(&trava);
    free(r);
    fioPronto = 1;
    return NULL;
  }
  if (r && st >= 200 && st < 300) {
    char t[300];
    const char *fim = r + strlen(r);
    if (js_texto(r, fim, "access_token", t, sizeof t)) {
      snprintf(token, sizeof token, "%s", t);
      // The refresh ROTATES: the old one dies in this response.
      if (!js_texto(r, fim, "refresh_token", refresh, sizeof refresh))
        refresh[0] = 0;
      criadoEm  = (long)js_num(r, fim, "created_at", (double)time(NULL));
      expiraSeg = (long)js_num(r, fim, "expires_in", 86400);
      tokenNovo = 1;
      estado = TRA_LIGADO;
      printf("[trakt] credencial renovada pelo refresh token\n");
    } else {
      snprintf(erro, sizeof erro, "a renovacao veio sem token");
      estado = TRA_INVALIDO;
    }
  } else if (st == 400 || st == 401 || st == 403 || st == 404) {
    // invalid_grant: the refresh died too — only re-pairing helps.
    snprintf(erro, sizeof erro, "%s",
             i18n("a sessão do Trakt expirou — conecte de novo"));
    estado = TRA_INVALIDO;
  }
  // TRANSPORT failure (st==0): state doesn't change; traktauth_passo tries
  // again, because a TV without network for a minute is not a dead session.
  pthread_mutex_unlock(&trava);
  free(r);
  fioPronto = 1;
  return NULL;
}

static void soltar(void *(*rotina)(void *)) {
  if (fioVivo) return;
  fioPronto = 0;
  gerFio = geracao;
  perfilFio = perfil;
  snprintf(refreshFio, sizeof refreshFio, "%s", refresh);
  snprintf(deviceCodeFio, sizeof deviceCodeFio, "%s", deviceCode);
  if (pthread_create(&fio, NULL, rotina, NULL) == 0) { pthread_detach(fio); fioVivo = 1; }
  else { snprintf(erro, sizeof erro, "sem fio para falar com o Trakt"); estado = TRA_ERRO; }
}

void traktauth_comecar(void) {
  if (estado == TRA_PEDINDO || estado == TRA_AGUARDANDO) return;
  erro[0] = 0;
  comecouMs = 0;
  pollMs = TRA_POLL_PADRAO;
  estado = TRA_PEDINDO;
  soltar(fioPedir);
}

void traktauth_passo(unsigned agoraMs) {
  if (fioVivo && fioPronto) { fioVivo = 0; fioPronto = 0; }
  if (fioVivo) return;
  // REQUESTING with no thread in flight: the request was made while a thread of the previous
  // profile was still responding, and soltar() refused. Goes out now.
  if (estado == TRA_PEDINDO) { soltar(fioPedir); return; }

  // 401 IN THE SESSION: the network marked the credential as refused. With a stored
  // refresh, renews — one attempt per minute, because a transport failure
  // doesn't bring the state down. Without a refresh (package credential or one from the account
  // without it), there is no path: the state falls to INVALID and the screen finally
  // tells the truth ("expirou", not "conectado").
  //
  // The guard isn't `estado == TRA_LIGADO`: a token loaded from the package leaves
  // the state at PARADO with trakt_ativo() on, and that was precisely the case
  // that showed "connected" with everything failing.
  if (((trakt_recusada() && trakt_ativo()) || renovacaoPend) &&
      estado != TRA_PEDINDO && estado != TRA_AGUARDANDO &&
      estado != TRA_INVALIDO) {
    // ultimaRenovacao==0 means "never tried", not "tried at instant zero" —
    // without this case a 401 in the app's first minute only renewed after
    // 60 s of uptime, which was the "Trakt takes a while to show up".
    static unsigned ultimaRenovacao;
    if (refresh[0]) {
      if (!ultimaRenovacao || agoraMs - ultimaRenovacao > 60000u) {
        ultimaRenovacao = agoraMs;
        soltar(fioRenovar);
      }
    } else {
      snprintf(erro, sizeof erro, "%s",
               i18n("a sessão do Trakt expirou — conecte de novo"));
      estado = TRA_INVALIDO;
    }
  }

  // A token the account doesn't have yet (push failed, or came from an old file):
  // one attempt per completed sync cycle, never in a loop.
  { static unsigned ultimaTentativa;
    if (pushPendente && token[0] && estado == TRA_LIGADO && sync_estado() == SYNC_PRONTO
        && agoraMs - ultimaTentativa > 60000u) { ultimaTentativa = agoraMs; empurrarParaConta(); } }

  // Apply the token on the MAIN LOOP, never on the thread: trakt.c is read by the UI.
  if (tokenNovo) {
    tokenNovo = 0;
    renovacaoPend = 0;
    trakt_definir(token, nuvem_trakt_cliente());
    pushPendente = 1;
    empurrarParaConta();
    gravar();
    // The catalog was built WITHOUT Trakt: continue watching, "entre amigos" and
    // his lists don't exist in the rows on screen. Without this rebuild,
    // linking only had a visible effect on the next startup.
    desc_repetir();
    printf("[trakt] vinculado nesta TV (perfil %d)\n", perfil);
    fflush(stdout);
  }

  if (estado != TRA_AGUARDANDO) return;
  if (!comecouMs) comecouMs = agoraMs;
  if (expiraEm && (long)time(NULL) >= expiraEm) {
    snprintf(erro, sizeof erro, "o codigo expirou");
    esquecerFluxo();
    estado = TRA_ERRO;
    return;
  }
  if (agoraMs >= proximoPoll) {
    proximoPoll = agoraMs + pollMs;
    soltar(fioPoll);
  }
}

void traktauth_cancelar(void) {
  if (estado == TRA_PEDINDO || estado == TRA_AGUARDANDO || estado == TRA_ERRO)
    estado = token[0] ? TRA_LIGADO : TRA_PARADO;
}

TraEstado   traktauth_estado(void) { return estado; }
const char *traktauth_codigo(void) { return userCode; }
const char *traktauth_url(void)    { return url; }
const char *traktauth_erro(void)   { return erro; }
