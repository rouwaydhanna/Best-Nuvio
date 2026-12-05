#include "sessao.h"
#include "idioma.h"
#include "nuvem.h"
#include "dados.h"
#include "js.h"
#include "jsw.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <pthread.h>

#define ARQ_SESSAO "sessao.txt"
// MEASURED: the start response itself carries `poll_interval_seconds` (3 on
// today's server). This value is only the default for when it doesn't come — the real
// interval comes from the server, which is the one that knows the cost it can bear.
#define POLL_MS      3000
// After this the server's code expires anyway; continuing to
// ask only wastes the device's battery and shows a dead code on screen.
#define LOGIN_LIMITE_MS 600000

static char acesso[3000];
static char renovar[3000];
static char sub[80];
static int  anonima;              // 1 when the token is from the anonymous session
static long expiraEm;             // `exp` do JWT, em segundos

static SesEstado estado = SES_DESLOGADO;
static char codigo[64];
static char urlLogin[400];
static char nonce[64];
static char erro[240];

static unsigned pollMs = POLL_MS;

static pthread_t fio;
static int fioVivo;
static int passoPronto;           // the thread has finished; the next step can proceed
static unsigned proximoPoll;
static unsigned loginComecouMs;

// ---------------------------------------------------------------- JWT

// base64url -> bytes. Only what is needed to read the JWT payload: it neither validates
// the signature nor tries to be general. An invalid JWT here becomes "no sub and no
// exp", which the callers already handle.
static int b64url(const char *s, size_t n, char *dst, size_t tam) {
  static const char *tab =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
  unsigned acc = 0;
  int bits = 0;
  size_t i, w = 0;
  for (i = 0; i < n; i++) {
    const char *p = strchr(tab, s[i]);
    if (!p) continue;
    acc = (acc << 6) | (unsigned)(p - tab);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      if (w + 1 >= tam) return 0;
      dst[w++] = (char)((acc >> bits) & 0xFF);
    }
  }
  dst[w] = 0;
  return 1;
}

// Reads `sub` and `exp` from the payload. Without this the app doesn't know whose the session is or
// when it expires, and would only find out through the 401 — after the operation has
// already failed once.
static void lerJwt(const char *token) {
  const char *p1, *p2;
  char payload[2200];
  sub[0] = 0;
  expiraEm = 0;
  if (!token || !*token) return;
  p1 = strchr(token, '.');
  if (!p1) return;
  p2 = strchr(p1 + 1, '.');
  if (!p2) return;
  if (!b64url(p1 + 1, (size_t)(p2 - p1 - 1), payload, sizeof payload)) return;
  { const char *fim = payload + strlen(payload);
    js_texto(payload, fim, "sub", sub, sizeof sub);
    expiraEm = (long)js_num(payload, fim, "exp", 0); }
}

// 30s of slack, same as the web: a token that expires during the request comes back
// as 401 and costs the whole trip.
static int vencido(void) {
  if (!acesso[0]) return 1;
  if (!expiraEm) return 0;   // no readable exp, only the server can say
  return expiraEm <= (long)time(NULL) + 30;
}

// ---------------------------------------------------------------- disco

static void gravarSessao(void) {
  char buf[6400];
  snprintf(buf, sizeof buf, "%s\n%s\n%d\n", acesso, renovar, anonima ? 1 : 0);
  dados_gravar(ARQ_SESSAO, buf);
}

static void limpar(void) {
  acesso[0] = renovar[0] = sub[0] = 0;
  anonima = 0;
  expiraEm = 0;
}

// ---------------------------------------------------------------- respostas

// Stores the tokens of an authentication response. It serves the three
// formats that appear: /auth/v1/signup, /auth/v1/token and the exchange function —
// all bring access_token/refresh_token, some at the root, others inside
// "session".
static int guardarTokens(const char *corpo, int ehAnonima) {
  const char *fim, *ses;
  char a[3000], r[3000];
  if (!corpo) return 0;
  fim = corpo + strlen(corpo);
  a[0] = r[0] = 0;
  js_texto(corpo, fim, "access_token", a, sizeof a);
  js_texto(corpo, fim, "refresh_token", r, sizeof r);
  if (!a[0]) {
    ses = strstr(corpo, "\"session\"");
    if (ses) {
      js_texto(ses, fim, "access_token", a, sizeof a);
      js_texto(ses, fim, "refresh_token", r, sizeof r);
    }
  }
  if (!a[0]) return 0;
  snprintf(acesso, sizeof acesso, "%s", a);
  snprintf(renovar, sizeof renovar, "%s", r);
  anonima = ehAnonima ? 1 : 0;
  lerJwt(acesso);
  gravarSessao();
  return 1;
}

// ---------------------------------------------------------------- anonima

static int sessaoAnonima(void) {
  char *resp;
  int st = 0;
  // Same body as the web: the `data` marks where the session came from, and the server uses
  // that in its reports.
  resp = nuvem_post("/auth/v1/signup",
                    "{\"data\":{\"tv_client\":\"webos\"}}", NULL, &st);
  if (resp && st >= 200 && st < 300 && guardarTokens(resp, 1)) { free(resp); return 1; }
  free(resp);
  // Anonymous signup may be turned off in the project; then the path is the dedicated
  // grant. The web tries both in the same order.
  resp = nuvem_post("/auth/v1/token?grant_type=anonymous", "{}", NULL, &st);
  if (resp && st >= 200 && st < 300 && guardarTokens(resp, 1)) { free(resp); return 1; }
  if (resp) {
    snprintf(erro, sizeof erro, i18n("sessao anonima recusada (HTTP %d)"), st);
    free(resp);
  } else {
    snprintf(erro, sizeof erro, "sem rede ao abrir sessao");
  }
  return 0;
}

// ---------------------------------------------------------------- renovacao

static int renovarToken(void) {
  Jsw w;
  char *resp;
  int st = 0, ok;
  if (!renovar[0]) return 0;
  jsw_iniciar(&w);
  jsw_obj_ini(&w);
  jsw_cs(&w, "refresh_token", renovar);
  jsw_obj_fim(&w);
  resp = nuvem_post("/auth/v1/token?grant_type=refresh_token",
                    jsw_texto_final(&w), NULL, &st);
  jsw_livre(&w);
  ok = (resp && st >= 200 && st < 300 && guardarTokens(resp, anonima));
  free(resp);
  if (!ok) {
    // A refused renewal is the end of the session, not a transient error: insisting
    // with an invalid refresh token returns 400 forever.
    printf("[sessao] renovacao recusada (HTTP %d): saindo\n", st);
    limpar();
    dados_apagar(ARQ_SESSAO);
    estado = SES_DESLOGADO;
  }
  return ok;
}

// ---------------------------------------------------------------- RPC

static char *chamar(const char *caminho, const char *corpo, int *status) {
  char *resp;
  int st = 0;
  if (!nuvem_pronta()) { if (status) *status = 0; return NULL; }
  if (vencido() && renovar[0]) renovarToken();
  resp = nuvem_post(caminho, corpo, acesso, &st);
  if (st == 401 && renovar[0]) {
    free(resp);
    if (!renovarToken()) { if (status) *status = 401; return NULL; }
    resp = nuvem_post(caminho, corpo, acesso, &st);
  }
  if (status) *status = st;
  if (!resp || st == 0 || st >= 500) nuvem_falhou();
  else nuvem_ok();
  return resp;
}

char *sessao_rpc(const char *funcao, const char *corpoJson, int *status) {
  char caminho[300];
  if (!funcao || !*funcao) return NULL;
  snprintf(caminho, sizeof caminho, "/rest/v1/rpc/%s", funcao);
  return chamar(caminho, corpoJson, status);
}

char *sessao_tabela(const char *tabela, const char *consulta, int *status) {
  char *resp;
  int st = 0;
  if (!nuvem_pronta()) { if (status) *status = 0; return NULL; }
  if (vencido() && renovar[0]) renovarToken();
  resp = nuvem_tabela(tabela, consulta, acesso, &st);
  if (st == 401 && renovar[0]) {
    free(resp);
    if (!renovarToken()) { if (status) *status = 401; return NULL; }
    resp = nuvem_tabela(tabela, consulta, acesso, &st);
  }
  if (status) *status = st;
  if (!resp || st == 0 || st >= 500) nuvem_falhou();
  else nuvem_ok();
  return resp;
}

char *sessao_funcao(const char *nome, const char *corpoJson, int *status) {
  char caminho[300];
  if (!nome || !*nome) return NULL;
  snprintf(caminho, sizeof caminho, "/functions/v1/%s", nome);
  return chamar(caminho, corpoJson, status);
}

// ---------------------------------------------------------------- login

// Step 1+2, on the thread: anonymous session and code request.
static void *fioPedir(void *u) {
  Jsw w;
  char *resp;
  int st = 0;
  (void)u;
  erro[0] = 0;
  codigo[0] = 0;
  urlLogin[0] = 0;

  if (!acesso[0] || (anonima && vencido())) {
    if (!sessaoAnonima()) { estado = SES_ERRO; passoPronto = 1; return NULL; }
  }

  // MEASURED against the server: an empty `p_redirect_base_url` returns 400 with
  // "Invalid TV login redirect base URL". There is no login without this configuration, and
  // trying anyway would only produce an error that the person can't resolve.
  if (!nuvem_base_login()[0]) {
    snprintf(erro, sizeof erro, "pacote sem endereco de login configurado");
    estado = SES_ERRO;
    passoPronto = 1;
    return NULL;
  }

  // MEASURED: the nonce HAS to be a UUID. With an identifier of our own, even
  // a unique one, the server returns 400 "Invalid device nonce".
  dados_uuid(nonce, sizeof nonce);

  jsw_iniciar(&w);
  jsw_obj_ini(&w);
  jsw_cs(&w, "p_device_nonce", nonce);
  jsw_cs(&w, "p_redirect_base_url", nuvem_base_login());
  jsw_cs(&w, "p_device_name", "LG webOS (Nuvio nativo)");
  jsw_obj_fim(&w);
  resp = nuvem_rpc_com("start_tv_login_session", jsw_texto_final(&w), acesso, &st);

  // An old server refuses p_device_name; the web repeats without it. Without this
  // second attempt login simply doesn't exist on those projects.
  if (resp && nuvem_erro_ausente(resp)) {
    free(resp);
    jsw_livre(&w);
    jsw_iniciar(&w);
    jsw_obj_ini(&w);
    jsw_cs(&w, "p_device_nonce", nonce);
    jsw_cs(&w, "p_redirect_base_url", nuvem_base_login());
    jsw_obj_fim(&w);
    resp = nuvem_rpc_com("start_tv_login_session", jsw_texto_final(&w), acesso, &st);
  }
  jsw_livre(&w);

  if (resp && st >= 200 && st < 300) {
    const char *fim = resp + strlen(resp);
    double intervalo;
    js_texto(resp, fim, "code", codigo, sizeof codigo);
    // MEASURED: the response already carries the COMPLETE URL, with the code in the query. Building
    // "base + ?code=" by hand would give the same result today and would break on the day
    // the server changes the format — using what it sent is free.
    js_texto(resp, fim, "web_url", urlLogin, sizeof urlLogin);
    intervalo = js_num(resp, fim, "poll_interval_seconds", 0);
    if (intervalo >= 1.0 && intervalo <= 60.0) pollMs = (unsigned)(intervalo * 1000.0);
  }
  if (!codigo[0]) {
    // The PostgREST error body has the useful message ("Invalid device nonce",
    // "Invalid TV login redirect base URL"); throwing it away and keeping only the HTTP
    // number would turn a configuration defect into a mystery.
    char msg[160];
    msg[0] = 0;
    if (resp) js_texto(resp, resp + strlen(resp), "message", msg, sizeof msg);
    if (msg[0]) snprintf(erro, sizeof erro, i18n("o servidor recusou: %s"), msg);
    else        snprintf(erro, sizeof erro, i18n("nao consegui pedir o codigo (HTTP %d)"), st);
    estado = SES_ERRO;
  } else {
    if (!urlLogin[0])
      snprintf(urlLogin, sizeof urlLogin, "%s?code=%s", nuvem_base_login(), codigo);
    estado = SES_AGUARDANDO;
  }
  free(resp);
  passoPronto = 1;
  return NULL;
}

// Step 3: asks whether they have authorized yet; when so, exchanges for the token.
static void *fioPoll(void *u) {
  Jsw w;
  char *resp;
  int st = 0;
  char status[48];
  (void)u;

  jsw_iniciar(&w);
  jsw_obj_ini(&w);
  jsw_cs(&w, "p_code", codigo);
  jsw_cs(&w, "p_device_nonce", nonce);
  jsw_obj_fim(&w);
  resp = nuvem_rpc_com("poll_tv_login_session", jsw_texto_final(&w), acesso, &st);
  jsw_livre(&w);

  status[0] = 0;
  if (resp && st >= 200 && st < 300)
    js_texto(resp, resp + strlen(resp), "status", status, sizeof status);
  free(resp);

  // "approved"/"authorized"/"ready": the server doesn't publish the list, so
  // anything that is NOT pending/expired attempts the exchange. A refused exchange costs
  // nothing; an unknown state treated as pending would leave the user
  // stuck on a screen that could already have moved on.
  if (status[0] && strcmp(status, "pending") && strcmp(status, "expired") &&
      strcmp(status, "cancelled")) {
    estado = SES_TROCANDO;
    jsw_iniciar(&w);
    jsw_obj_ini(&w);
    jsw_cs(&w, "code", codigo);
    jsw_cs(&w, "device_nonce", nonce);
    jsw_obj_fim(&w);
    resp = nuvem_post("/functions/v1/tv-logins-exchange", jsw_texto_final(&w),
                      acesso, &st);
    jsw_livre(&w);
    if (resp && st >= 200 && st < 300 && guardarTokens(resp, 0)) {
      estado = SES_LOGADO;
      codigo[0] = 0;
      printf("[sessao] logado como %s\n", sub[0] ? sub : "(sem sub)");
    } else {
      snprintf(erro, sizeof erro, i18n("troca de codigo recusada (HTTP %d)"), st);
      estado = SES_ERRO;
    }
    free(resp);
  } else if (!strcmp(status, "expired") || !strcmp(status, "cancelled")) {
    snprintf(erro, sizeof erro, "o codigo expirou");
    estado = SES_ERRO;
  }
  passoPronto = 1;
  return NULL;
}

static void soltar(void *(*rotina)(void *)) {
  if (fioVivo) return;
  passoPronto = 0;
  if (pthread_create(&fio, NULL, rotina, NULL) == 0) {
    pthread_detach(fio);
    fioVivo = 1;
  } else {
    snprintf(erro, sizeof erro, "sem fio para falar com o servidor");
    estado = SES_ERRO;
  }
}

void sessao_iniciar(void) {
  char *buf = dados_ler(ARQ_SESSAO);
  char *l1, *l2, *l3;
  if (!buf) return;
  l1 = buf;
  l2 = strchr(l1, '\n');
  if (l2) { *l2++ = 0; l3 = strchr(l2, '\n'); if (l3) *l3++ = 0; } else l3 = NULL;
  snprintf(acesso, sizeof acesso, "%s", l1);
  snprintf(renovar, sizeof renovar, "%s", l2 ? l2 : "");
  anonima = (l3 && atoi(l3) == 1);
  free(buf);
  lerJwt(acesso);
  // A stored anonymous session does NOT count as an account: it exists only as a step for
  // requesting the code, and treating it as "logged in" would make the app skip the login
  // screen and then fail on every sync with a 401 without explaining anything.
  if (acesso[0] && !anonima) {
    estado = SES_LOGADO;
    printf("[sessao] sessao restaurada (%s)\n", sub[0] ? sub : "sem sub");
  }
}

SesEstado   sessao_estado(void)   { return estado; }
// Having an account is a matter of TOKEN, not of the screen's state: if the person opens the
// login screen while logged in and the attempt fails, the state becomes SES_ERRO but
// the previous session remains good. Tying this to the state would log someone out because
// of an error that didn't touch their session.
int         sessao_logada(void)   { return acesso[0] != 0 && !anonima; }
const char *sessao_codigo(void)   { return codigo; }
const char *sessao_url_login(void){ return urlLogin; }
const char *sessao_erro(void)     { return erro; }
const char *sessao_usuario(void)  { return sub; }
// "" for an anonymous session on purpose — see the note in sessao.h.
const char *sessao_token(void)    { return sessao_logada() ? acesso : ""; }

void sessao_login_comecar(void) {
  if (!nuvem_pronta()) {
    snprintf(erro, sizeof erro, "app sem configuracao de servidor");
    estado = SES_ERRO;
    return;
  }
  if (estado == SES_PEDINDO || estado == SES_AGUARDANDO || estado == SES_TROCANDO) return;
  erro[0] = 0;
  codigo[0] = 0;
  estado = SES_PEDINDO;
  loginComecouMs = 0;
  soltar(fioPedir);
}

void sessao_passo(unsigned agoraMs) {
  if (fioVivo && passoPronto) { fioVivo = 0; passoPronto = 0; }
  if (fioVivo) return;

  if (estado == SES_AGUARDANDO) {
    if (!loginComecouMs) loginComecouMs = agoraMs;
    if (agoraMs - loginComecouMs > LOGIN_LIMITE_MS) {
      snprintf(erro, sizeof erro, "o codigo expirou");
      estado = SES_ERRO;
      codigo[0] = 0;
      return;
    }
    if (agoraMs >= proximoPoll) {
      proximoPoll = agoraMs + pollMs;
      soltar(fioPoll);
    }
  }
}

void sessao_cancelar(void) {
  if (estado == SES_PEDINDO || estado == SES_AGUARDANDO ||
      estado == SES_TROCANDO || estado == SES_ERRO) {
    codigo[0] = 0;
    erro[0] = 0;
    estado = sessao_logada() ? SES_LOGADO : SES_DESLOGADO;
  }
}

void sessao_sair(void) {
  limpar();
  dados_apagar(ARQ_SESSAO);
  codigo[0] = 0;
  erro[0] = 0;
  estado = SES_DESLOGADO;
  printf("[sessao] sessao encerrada e apagada do disco\n");
}
