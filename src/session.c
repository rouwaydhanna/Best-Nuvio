#include "session.h"
#include "lang.h"
#include "cloud.h"
#include "data.h"
#include "js.h"
#include "jsw.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <pthread.h>

#define FILE_SESSION "sessao.txt"
// MEASURED: the start response itself carries `poll_interval_seconds` (3 on
// today's server). This value is only the default for when it doesn't come — the real
// interval comes from the server, which is the one that knows the cost it can bear.
#define POLL_MS      3000
// After this the server's code expires anyway; continuing to
// ask only wastes the device's battery and shows a dead code on screen.
#define LOGIN_LIMIT_MS 600000

static char access_[3000];
static char renew[3000];
static char sub[80];
static int  anonymous;              // 1 when the token is from the anonymous session
static long expiresEm;             // `exp` do JWT, em segundos

static SesState state = SES_LOGGED_OUT;
static char code[64];
static char urlLogin[400];
static char nonce[64];
static char error[240];

static unsigned pollMs = POLL_MS;

static pthread_t thread;
static int threadLive;
static int stepReady;           // the thread has finished; the next step can proceed
static unsigned nextPoll;
static unsigned loginStartedMs;

// ---------------------------------------------------------------- JWT

// base64url -> bytes. Only what is needed to read the JWT payload: it neither validates
// the signature nor tries to be general. An invalid JWT here becomes "no sub and no
// exp", which the callers already handle.
static int b64url(const char *s, size_t n, char *dst, size_t size) {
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
      if (w + 1 >= size) return 0;
      dst[w++] = (char)((acc >> bits) & 0xFF);
    }
  }
  dst[w] = 0;
  return 1;
}

// Reads `sub` and `exp` from the payload. Without this the app doesn't know whose the session is or
// when it expires, and would only find out through the 401 — after the operation has
// already failed once.
static void readJwt(const char *token) {
  const char *p1, *p2;
  char payload[2200];
  sub[0] = 0;
  expiresEm = 0;
  if (!token || !*token) return;
  p1 = strchr(token, '.');
  if (!p1) return;
  p2 = strchr(p1 + 1, '.');
  if (!p2) return;
  if (!b64url(p1 + 1, (size_t)(p2 - p1 - 1), payload, sizeof payload)) return;
  { const char *end_pos = payload + strlen(payload);
    js_text(payload, end_pos, "sub", sub, sizeof sub);
    expiresEm = (long)js_num(payload, end_pos, "exp", 0); }
}

// 30s of slack, same as the web: a token that expires during the request comes back
// as 401 and costs the whole trip.
static int expired(void) {
  if (!access_[0]) return 1;
  if (!expiresEm) return 0;   // no readable exp, only the server can say
  return expiresEm <= (long)time(NULL) + 30;
}

// ---------------------------------------------------------------- disco

static void writeSession(void) {
  char buf[6400];
  snprintf(buf, sizeof buf, "%s\n%s\n%d\n", access_, renew, anonymous ? 1 : 0);
  data_write(FILE_SESSION, buf);
}

static void clear(void) {
  access_[0] = renew[0] = sub[0] = 0;
  anonymous = 0;
  expiresEm = 0;
}

// ---------------------------------------------------------------- respostas

// Stores the tokens of an authentication response. It serves the three
// formats that appear: /auth/v1/signup, /auth/v1/token and the exchange function —
// all bring access_token/refresh_token, some at the root, others inside
// "session".
static int storeTokens(const char *body_text, int ehAnonymous) {
  const char *end_pos, *ses;
  char a[3000], r[3000];
  if (!body_text) return 0;
  end_pos = body_text + strlen(body_text);
  a[0] = r[0] = 0;
  js_text(body_text, end_pos, "access_token", a, sizeof a);
  js_text(body_text, end_pos, "refresh_token", r, sizeof r);
  if (!a[0]) {
    ses = strstr(body_text, "\"session\"");
    if (ses) {
      js_text(ses, end_pos, "access_token", a, sizeof a);
      js_text(ses, end_pos, "refresh_token", r, sizeof r);
    }
  }
  if (!a[0]) return 0;
  snprintf(access_, sizeof access_, "%s", a);
  snprintf(renew, sizeof renew, "%s", r);
  anonymous = ehAnonymous ? 1 : 0;
  readJwt(access_);
  writeSession();
  return 1;
}

// ---------------------------------------------------------------- anonima

static int sessionAnonymous(void) {
  char *resp;
  int st = 0;
  // Same body as the web: the `data` marks where the session came from, and the server uses
  // that in its reports.
  resp = cloud_post("/auth/v1/signup",
                    "{\"data\":{\"tv_client\":\"webos\"}}", NULL, &st);
  if (resp && st >= 200 && st < 300 && storeTokens(resp, 1)) { free(resp); return 1; }
  free(resp);
  // Anonymous signup may be turned off in the project; then the path is the dedicated
  // grant. The web tries both in the same order.
  resp = cloud_post("/auth/v1/token?grant_type=anonymous", "{}", NULL, &st);
  if (resp && st >= 200 && st < 300 && storeTokens(resp, 1)) { free(resp); return 1; }
  if (resp) {
    snprintf(error, sizeof error, i18n("anonymous session refused (HTTP %d)"), st);
    free(resp);
  } else {
    snprintf(error, sizeof error, "no network when opening the session");
  }
  return 0;
}

// ---------------------------------------------------------------- renovacao

static int renewToken(void) {
  Jsw w;
  char *resp;
  int st = 0, ok;
  if (!renew[0]) return 0;
  jsw_start(&w);
  jsw_obj_ini(&w);
  jsw_cs(&w, "refresh_token", renew);
  jsw_obj_end(&w);
  resp = cloud_post("/auth/v1/token?grant_type=refresh_token",
                    jsw_text_final(&w), NULL, &st);
  jsw_free(&w);
  ok = (resp && st >= 200 && st < 300 && storeTokens(resp, anonymous));
  free(resp);
  if (!ok) {
    // A refused renewal is the end of the session, not a transient error: insisting
    // with an invalid refresh token returns 400 forever.
    printf("[session] renewal refused (HTTP %d): logging out\n", st);
    clear();
    data_erase(FILE_SESSION);
    state = SES_LOGGED_OUT;
  }
  return ok;
}

// ---------------------------------------------------------------- RPC

static char *call(const char *path_str, const char *body_text, int *status) {
  char *resp;
  int st = 0;
  if (!cloud_ready()) { if (status) *status = 0; return NULL; }
  if (expired() && renew[0]) renewToken();
  resp = cloud_post(path_str, body_text, access_, &st);
  if (st == 401 && renew[0]) {
    free(resp);
    if (!renewToken()) { if (status) *status = 401; return NULL; }
    resp = cloud_post(path_str, body_text, access_, &st);
  }
  if (status) *status = st;
  if (!resp || st == 0 || st >= 500) cloud_failed();
  else cloud_ok();
  return resp;
}

char *session_rpc(const char *func, const char *bodyJson, int *status) {
  char path_str[300];
  if (!func || !*func) return NULL;
  snprintf(path_str, sizeof path_str, "/rest/v1/rpc/%s", func);
  return call(path_str, bodyJson, status);
}

char *session_table(const char *table, const char *query, int *status) {
  char *resp;
  int st = 0;
  if (!cloud_ready()) { if (status) *status = 0; return NULL; }
  if (expired() && renew[0]) renewToken();
  resp = cloud_table(table, query, access_, &st);
  if (st == 401 && renew[0]) {
    free(resp);
    if (!renewToken()) { if (status) *status = 401; return NULL; }
    resp = cloud_table(table, query, access_, &st);
  }
  if (status) *status = st;
  if (!resp || st == 0 || st >= 500) cloud_failed();
  else cloud_ok();
  return resp;
}

char *session_func(const char *name_str, const char *bodyJson, int *status) {
  char path_str[300];
  if (!name_str || !*name_str) return NULL;
  snprintf(path_str, sizeof path_str, "/functions/v1/%s", name_str);
  return call(path_str, bodyJson, status);
}

// ---------------------------------------------------------------- login

// Step 1+2, on the thread: anonymous session and code request.
static void *threadRequest(void *u) {
  Jsw w;
  char *resp;
  int st = 0;
  (void)u;
  error[0] = 0;
  code[0] = 0;
  urlLogin[0] = 0;

  if (!access_[0] || (anonymous && expired())) {
    if (!sessionAnonymous()) { state = SES_ERROR; stepReady = 1; return NULL; }
  }

  // MEASURED against the server: an empty `p_redirect_base_url` returns 400 with
  // "Invalid TV login redirect base URL". There is no login without this configuration, and
  // trying anyway would only produce an error that the person can't resolve.
  if (!cloud_base_login()[0]) {
    snprintf(error, sizeof error, "package built without a login address");
    state = SES_ERROR;
    stepReady = 1;
    return NULL;
  }

  // MEASURED: the nonce HAS to be a UUID. With an identifier of our own, even
  // a unique one, the server returns 400 "Invalid device nonce".
  data_uuid(nonce, sizeof nonce);

  jsw_start(&w);
  jsw_obj_ini(&w);
  jsw_cs(&w, "p_device_nonce", nonce);
  jsw_cs(&w, "p_redirect_base_url", cloud_base_login());
  jsw_cs(&w, "p_device_name", "LG webOS (Nuvio nativo)");
  jsw_obj_end(&w);
  resp = cloud_rpc_with("start_tv_login_session", jsw_text_final(&w), access_, &st);

  // An old server refuses p_device_name; the web repeats without it. Without this
  // second attempt login simply doesn't exist on those projects.
  if (resp && cloud_error_missing(resp)) {
    free(resp);
    jsw_free(&w);
    jsw_start(&w);
    jsw_obj_ini(&w);
    jsw_cs(&w, "p_device_nonce", nonce);
    jsw_cs(&w, "p_redirect_base_url", cloud_base_login());
    jsw_obj_end(&w);
    resp = cloud_rpc_with("start_tv_login_session", jsw_text_final(&w), access_, &st);
  }
  jsw_free(&w);

  if (resp && st >= 200 && st < 300) {
    const char *end_pos = resp + strlen(resp);
    double interval;
    js_text(resp, end_pos, "code", code, sizeof code);
    // MEASURED: the response already carries the COMPLETE URL, with the code in the query. Building
    // "base + ?code=" by hand would give the same result today and would break on the day
    // the server changes the format — using what it sent is free.
    js_text(resp, end_pos, "web_url", urlLogin, sizeof urlLogin);
    interval = js_num(resp, end_pos, "poll_interval_seconds", 0);
    if (interval >= 1.0 && interval <= 60.0) pollMs = (unsigned)(interval * 1000.0);
  }
  if (!code[0]) {
    // The PostgREST error body has the useful message ("Invalid device nonce",
    // "Invalid TV login redirect base URL"); throwing it away and keeping only the HTTP
    // number would turn a configuration defect into a mystery.
    char msg[160];
    msg[0] = 0;
    if (resp) js_text(resp, resp + strlen(resp), "message", msg, sizeof msg);
    if (msg[0]) snprintf(error, sizeof error, i18n("the server refused: %s"), msg);
    else        snprintf(error, sizeof error, i18n("could not request the code (HTTP %d)"), st);
    state = SES_ERROR;
  } else {
    if (!urlLogin[0])
      snprintf(urlLogin, sizeof urlLogin, "%s?code=%s", cloud_base_login(), code);
    state = SES_WAITING;
  }
  free(resp);
  stepReady = 1;
  return NULL;
}

// Step 3: asks whether they have authorized yet; when so, exchanges for the token.
static void *threadPoll(void *u) {
  Jsw w;
  char *resp;
  int st = 0;
  char status[48];
  (void)u;

  jsw_start(&w);
  jsw_obj_ini(&w);
  jsw_cs(&w, "p_code", code);
  jsw_cs(&w, "p_device_nonce", nonce);
  jsw_obj_end(&w);
  resp = cloud_rpc_with("poll_tv_login_session", jsw_text_final(&w), access_, &st);
  jsw_free(&w);

  status[0] = 0;
  if (resp && st >= 200 && st < 300)
    js_text(resp, resp + strlen(resp), "status", status, sizeof status);
  free(resp);

  // "approved"/"authorized"/"ready": the server doesn't publish the list, so
  // anything that is NOT pending/expired attempts the exchange. A refused exchange costs
  // nothing; an unknown state treated as pending would leave the user
  // stuck on a screen that could already have moved on.
  if (status[0] && strcmp(status, "pending") && strcmp(status, "expired") &&
      strcmp(status, "cancelled")) {
    state = SES_SWAPPING;
    jsw_start(&w);
    jsw_obj_ini(&w);
    jsw_cs(&w, "code", code);
    jsw_cs(&w, "device_nonce", nonce);
    jsw_obj_end(&w);
    resp = cloud_post("/functions/v1/tv-logins-exchange", jsw_text_final(&w),
                      access_, &st);
    jsw_free(&w);
    if (resp && st >= 200 && st < 300 && storeTokens(resp, 0)) {
      state = SES_LOGGED;
      code[0] = 0;
      // Not the account's number: it is what seals the copy of the setup (backup.h),
      // and a log may be sent to somebody.
      printf("[session] logged in%s\n", sub[0] ? "" : " (no sub)");
    } else {
      snprintf(error, sizeof error, i18n("code exchange refused (HTTP %d)"), st);
      state = SES_ERROR;
    }
    free(resp);
  } else if (!strcmp(status, "expired") || !strcmp(status, "cancelled")) {
    snprintf(error, sizeof error, "the code expired");
    state = SES_ERROR;
  }
  stepReady = 1;
  return NULL;
}

static void release(void *(*routine)(void *)) {
  if (threadLive) return;
  stepReady = 0;
  if (pthread_create(&thread, NULL, routine, NULL) == 0) {
    pthread_detach(thread);
    threadLive = 1;
  } else {
    snprintf(error, sizeof error, "no connection to reach the server");
    state = SES_ERROR;
  }
}

void session_start(void) {
  char *buf = data_read(FILE_SESSION);
  char *l1, *l2, *l3;
  if (!buf) return;
  l1 = buf;
  l2 = strchr(l1, '\n');
  if (l2) { *l2++ = 0; l3 = strchr(l2, '\n'); if (l3) *l3++ = 0; } else l3 = NULL;
  snprintf(access_, sizeof access_, "%s", l1);
  snprintf(renew, sizeof renew, "%s", l2 ? l2 : "");
  anonymous = (l3 && atoi(l3) == 1);
  free(buf);
  readJwt(access_);
  // A stored anonymous session does NOT count as an account: it exists only as a step for
  // requesting the code, and treating it as "logged in" would make the app skip the login
  // screen and then fail on every sync with a 401 without explaining anything.
  if (access_[0] && !anonymous) {
    state = SES_LOGGED;
    printf("[session] session restored%s\n", sub[0] ? "" : " (no sub)");
  }
}

SesState   session_state(void)   { return state; }
// Having an account is a matter of TOKEN, not of the screen's state: if the person opens the
// login screen while logged in and the attempt fails, the state becomes SES_ERROR but
// the previous session remains good. Tying this to the state would log someone out because
// of an error that didn't touch their session.
int         session_logged_in(void)   { return access_[0] != 0 && !anonymous; }
const char *session_code(void)   { return code; }
const char *session_url_login(void){ return urlLogin; }
const char *session_error(void)     { return error; }
const char *session_user(void)  { return sub; }
// "" for an anonymous session on purpose — see the note in session.h.
const char *session_token(void)    { return session_logged_in() ? access_ : ""; }

void session_login_begin(void) {
  if (!cloud_ready()) {
    snprintf(error, sizeof error, "app built without a server");
    state = SES_ERROR;
    return;
  }
  if (state == SES_REQUESTING || state == SES_WAITING || state == SES_SWAPPING) return;
  error[0] = 0;
  code[0] = 0;
  state = SES_REQUESTING;
  loginStartedMs = 0;
  release(threadRequest);
}

void session_step(unsigned nowMs) {
  if (threadLive && stepReady) { threadLive = 0; stepReady = 0; }
  if (threadLive) return;

  if (state == SES_WAITING) {
    if (!loginStartedMs) loginStartedMs = nowMs;
    if (nowMs - loginStartedMs > LOGIN_LIMIT_MS) {
      snprintf(error, sizeof error, "the code expired");
      state = SES_ERROR;
      code[0] = 0;
      return;
    }
    if (nowMs >= nextPoll) {
      nextPoll = nowMs + pollMs;
      release(threadPoll);
    }
  }
}

void session_cancel(void) {
  if (state == SES_REQUESTING || state == SES_WAITING ||
      state == SES_SWAPPING || state == SES_ERROR) {
    code[0] = 0;
    error[0] = 0;
    state = session_logged_in() ? SES_LOGGED : SES_LOGGED_OUT;
  }
}

void session_quit(void) {
  clear();
  data_erase(FILE_SESSION);
  code[0] = 0;
  error[0] = 0;
  state = SES_LOGGED_OUT;
  printf("[session] session ended and erased from disk\n");
}
