#include "simkl_auth.h"
#include "lang.h"
#include "cloud.h"
#include "data.h"
#include "net.h"
#include "sync.h"
#include "js.h"
#include "jsw.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <time.h>

// THE LINK IS PER PROFILE (simkl-p<N>.txt), for the same reason and with the same
// migration as Trakt (see the top of trakt_auth.c): the old simkl.txt belongs to
// profile 1 — before profiles the app only synced 1 — and is RENAMED to
// simkl-p1.txt, never copied to another profile.
#define SMK_FILE_LEGACY "simkl.txt"
#define SMK_FILE_FMT    "simkl-p%d.txt"
#define SMK_PROFILES     16   // o logout varre p0..16, como fontepref/traktauth
#define SMK_BASE "https://api.simkl.com"
#define SMK_POLL_MS 5000u

static SmkState state = SMK_STOPPED;
static char userCode[48];
static char url[300], deviceCode[300];
static char error[200];
static char token[300], refresh[300];
static unsigned nextPoll, startedMs, limitMs = 900000u;
static unsigned pollMs = SMK_POLL_MS, nextRefresh;
static long expiresEm;

static pthread_t thread;
static int threadLive, threadReady, tokenNew;

// WHOSE THE STATE ABOVE IS. Same seam as trakt_auth.c: the profile switch
// raises `geracao`, and a thread that left before it never publishes into the
// live variables — a PIN authorized after the switch goes to the file of the profile that
// requested it.
static int profile = 1;
static unsigned gen, gerThread;
static int profileThread;
static char deviceCodeThread[300], refreshThread[300];
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

// This installation's key is AUTH V2. The /oauth/pin endpoints (AUTH V1)
// answer unauthorized_client for it; V2 uses a form-urlencoded POST.
static char *postOauth(const char *path_str, const char *fields, int *status) {
  char complete[200];
  const char *cab[] = { "Accept: application/json",
                        "Content-Type: application/x-www-form-urlencoded",
                        "User-Agent: BetterNuvio/1.0", NULL };
  snprintf(complete, sizeof complete, "%s%s", SMK_BASE, path_str);
  return net_post_st(complete, 20, cab, fields, status);
}

static void bodyDevice(char *dst, size_t size) {
  char cid[220];
  cloud_url_escape(cloud_simkl_client(), cid, sizeof cid);
  snprintf(dst, size, "client_id=%s&scope=media%%3Aread+media%%3Awrite", cid);
}

static void bodyToken(char *dst, size_t size, const char *grant,
                       const char *code) {
  char cid[220], value[420];
  cloud_url_escape(cloud_simkl_client(), cid, sizeof cid);
  cloud_url_escape(code, value, sizeof value);
  if (!strcmp(grant, "refresh_token"))
    snprintf(dst, size, "grant_type=refresh_token&client_id=%s&refresh_token=%s",
             cid, value);
  else
    snprintf(dst, size,
             "grant_type=urn%%3Aietf%%3Aparams%%3Aoauth%%3Agrant-type%%3Adevice_code"
             "&client_id=%s&device_code=%s", cid, value);
}

// ---------------------------------------------------------------- disco

// By value, not in a static buffer: the poll thread builds its profile name
// while the main loop builds the new profile's (see fileToken in trakt_auth.c).
typedef struct { char s[40]; } SmkName;
static SmkName fpath(int p) {
  SmkName n;
  snprintf(n.s, sizeof n.s, SMK_FILE_FMT, p);
  return n;
}

static void writeEm(int p, const char *tk, const char *rf, long deadline) {
  Jsw c;
  jsw_start(&c);
  jsw_obj_ini(&c);
  jsw_cs(&c, "access_token", tk);
  jsw_cs(&c, "refresh_token", rf);
  jsw_ci(&c, "expires_at", deadline);
  jsw_obj_end(&c);
  data_write(fpath(p).s, jsw_text_final(&c));
  jsw_free(&c);
}
static void write_out(void) { writeEm(profile, token, refresh, expiresEm); }

// old simkl.txt -> simkl-p1.txt. Idempotent; see the note at the top.
static void migrateLegacy(void) {
  char *b = data_read(SMK_FILE_LEGACY), *already;
  if (!b) return;
  already = data_read(fpath(1).s);
  if (already) { free(already); data_erase(SMK_FILE_LEGACY); }
  else if (data_write(fpath(1).s, b)) {
    data_erase(SMK_FILE_LEGACY);
    printf("[simkl] simkl.txt migrated to simkl-p1.txt (profile 1 only)\n");
    fflush(stdout);
  }
  free(b);
}

int simkl_auth_load(void) {
  char *b;
  migrateLegacy();
  b = data_read(fpath(profile).s);
  if (!b) return 0;
  { char *end_pos = b + strlen(b);
    while (end_pos > b && (end_pos[-1] == '\n' || end_pos[-1] == '\r')) *--end_pos = 0; }
  if (b[0] == '{') {
    const char *end_pos = b + strlen(b);
    js_text(b, end_pos, "access_token", token, sizeof token);
    js_text(b, end_pos, "refresh_token", refresh, sizeof refresh);
    expiresEm = (long)js_num(b, end_pos, "expires_at", 0);
  } else if (b[0]) {
    // Formato anterior: token AUTH V1 sem renovacao.
    snprintf(token, sizeof token, "%s", b);
  }
  if (token[0]) state = SMK_ON;
  free(b);
  return token[0] != 0;
}

const char *simkl_auth_token(void) { return token; }

static void resetState(void) {
  token[0] = refresh[0] = deviceCode[0] = userCode[0] = url[0] = error[0] = 0;
  tokenNew = 0;
  startedMs = nextPoll = nextRefresh = 0;
  expiresEm = 0;
  state = SMK_STOPPED;
}

int simkl_auth_load_profile(int p) {
  pthread_mutex_lock(&lock);
  profile = p > 0 ? p : 1;
  gen++;
  resetState();
  pthread_mutex_unlock(&lock);
  return simkl_auth_load();
}

int simkl_auth_swap_profile(int p) {
  int before;
  if (p <= 0) p = 1;
  if (p == profile) return 0;
  before = token[0] != 0;
  simkl_auth_load_profile(p);
  printf("[simkl] profile %d: %s\n", profile,
         token[0] ? "this profile's link loaded" : "no link in this profile");
  fflush(stdout);
  return before || token[0];
}

void simkl_auth_forget(void) {
  int p;
  pthread_mutex_lock(&lock);
  gen++;
  resetState();
  // LOGOUT: all profiles and the old file.
  for (p = 0; p <= SMK_PROFILES; p++) data_erase(fpath(p).s);
  data_erase(SMK_FILE_LEGACY);
  profile = 1;
  pthread_mutex_unlock(&lock);
}

// ---------------------------------------------------------------- fluxo

static void *threadRequest(void *u) {
  char *r, body_text[320];
  int st = 0;
  char uc[48] = "", dc[300] = "", vu[300] = "";
  unsigned newLimit = 900000u, newPoll = SMK_POLL_MS;
  (void)u;

  if (!cloud_simkl_client()[0]) {
    pthread_mutex_lock(&lock);
    if (gerThread == gen) {
      snprintf(error, sizeof error, "this build has no Simkl key");
      state = SMK_ERROR;
    }
    pthread_mutex_unlock(&lock);
    threadReady = 1;
    return NULL;
  }

  bodyDevice(body_text, sizeof body_text);
  r = postOauth("/oauth2/device", body_text, &st);
  if (r && st >= 200 && st < 300) {
    const char *end_pos = r + strlen(r);
    double expires;
    js_text(r, end_pos, "user_code", uc, sizeof uc);
    js_text(r, end_pos, "device_code", dc, sizeof dc);
    if (!js_text(r, end_pos, "verification_uri_complete", vu, sizeof vu))
      js_text(r, end_pos, "verification_uri", vu, sizeof vu);
    expires = js_num(r, end_pos, "expires_in", 0);
    if (expires > 30.0 && expires < 3600.0) newLimit = (unsigned)(expires * 1000.0);
    expires = js_num(r, end_pos, "interval", 5);
    if (expires >= 1.0 && expires < 60.0) newPoll = (unsigned)(expires * 1000.0);
  }
  pthread_mutex_lock(&lock);
  // PIN requested by a profile that already left the screen: nobody will type it.
  if (gerThread != gen) {
    pthread_mutex_unlock(&lock);
    free(r);
    threadReady = 1;
    return NULL;
  }
  error[0] = 0;
  snprintf(userCode, sizeof userCode, "%s", uc);
  snprintf(deviceCode, sizeof deviceCode, "%s", dc);
  snprintf(url, sizeof url, "%s", vu);
  limitMs = newLimit;
  pollMs = newPoll;
  if (!userCode[0] || !deviceCode[0]) {
    snprintf(error, sizeof error, i18n("could not request the code from Simkl (HTTP %d)"), st);
    state = SMK_ERROR;
  } else {
    if (!url[0]) snprintf(url, sizeof url, "https://simkl.com/pin");
    state = SMK_WAITING;
  }
  pthread_mutex_unlock(&lock);
  free(r);
  threadReady = 1;
  return NULL;
}

static int readTokens(const char *r, int st, char *tk, char *rf, long *deadline) {
  double expires;
  const char *end_pos;
  if (!r || st < 200 || st >= 300) return 0;
  end_pos = r + strlen(r);
  if (!js_text(r, end_pos, "access_token", tk, 300) || !tk[0] ||
      !js_text(r, end_pos, "refresh_token", rf, 300) || !rf[0]) return 0;
  expires = js_num(r, end_pos, "expires_in", 0);
  *deadline = time(NULL) + (long)(expires > 0 ? expires : 604800);
  return 1;
}

static void *threadPoll(void *u) {
  char body_text[800], *r, tk[300] = "", rf[300] = "", reply[60] = "";
  long deadline = 0;
  int st = 0;
  (void)u;
  bodyToken(body_text, sizeof body_text, "device_code", deviceCodeThread);
  r = postOauth("/oauth2/token", body_text, &st);
  readTokens(r, st, tk, rf, &deadline);
  if (r) js_text(r, r + strlen(r), "error", reply, sizeof reply);
  pthread_mutex_lock(&lock);
  if (gerThread != gen) {
    // Authorized after the profile switch: it belongs to the profile that asked for the PIN.
    if (tk[0] && profileThread != profile) {
      writeEm(profileThread, tk, rf, deadline);
      printf("[simkl] profile %d authorization arrived after the switch; kept in its file\n",
             profileThread);
    }
    pthread_mutex_unlock(&lock);
    free(r);
    threadReady = 1;
    return NULL;
  }
  if (tk[0]) {
    snprintf(token, sizeof token, "%s", tk);
    snprintf(refresh, sizeof refresh, "%s", rf);
    expiresEm = deadline;
    tokenNew = 1;
    state = SMK_ON;
  } else if (!strcmp(reply, "authorization_pending")) {
    /* not authorized yet */
  } else if (!strcmp(reply, "slow_down")) {
    pollMs += 5000u;
    nextPoll += 5000u;
  } else if (!strcmp(reply, "expired_token")) {
    snprintf(error, sizeof error, "the code expired");
    state = SMK_ERROR;
  } else if (st) {
    snprintf(error, sizeof error, i18n("Simkl query failed (HTTP %d)"), st);
    state = SMK_ERROR;
  }
  pthread_mutex_unlock(&lock);
  free(r);
  threadReady = 1;
  return NULL;
}

static void *threadRefresh(void *u) {
  char body_text[800], *r, tk[300] = "", rf[300] = "";
  long deadline = 0;
  int st = 0;
  (void)u;
  bodyToken(body_text, sizeof body_text, "refresh_token", refreshThread);
  r = postOauth("/oauth2/token", body_text, &st);
  readTokens(r, st, tk, rf, &deadline);
  pthread_mutex_lock(&lock);
  if (gerThread != gen) {
    if (tk[0] && profileThread != profile) writeEm(profileThread, tk, rf, deadline);
  } else if (tk[0]) {
    snprintf(token, sizeof token, "%s", tk);
    snprintf(refresh, sizeof refresh, "%s", rf);
    expiresEm = deadline;
    tokenNew = 1;
  } else if (st == 400 || st == 401) {
    token[0] = refresh[0] = 0;
    expiresEm = 0;
    state = SMK_STOPPED;
    data_erase(fpath(profile).s);
    printf("[simkl] renewal rejected (HTTP %d); needs linking again\n", st);
  }
  pthread_mutex_unlock(&lock);
  free(r);
  threadReady = 1;
  return NULL;
}

static void release(void *(*routine)(void *)) {
  if (threadLive) return;
  threadReady = 0;
  gerThread = gen;
  profileThread = profile;
  snprintf(deviceCodeThread, sizeof deviceCodeThread, "%s", deviceCode);
  snprintf(refreshThread, sizeof refreshThread, "%s", refresh);
  if (pthread_create(&thread, NULL, routine, NULL) == 0) { pthread_detach(thread); threadLive = 1; }
  else { snprintf(error, sizeof error, "no connection to reach Simkl"); state = SMK_ERROR; }
}

void simkl_auth_begin(void) {
  if (state == SMK_REQUESTING || state == SMK_WAITING) return;
  error[0] = 0;
  startedMs = 0;
  state = SMK_REQUESTING;
  release(threadRequest);
}

void simkl_auth_step(unsigned nowMs) {
  if (threadLive && threadReady) { threadLive = 0; threadReady = 0; }
  if (threadLive) return;
  // Request made with a thread from the previous profile still in flight: leaves now.
  if (state == SMK_REQUESTING) { release(threadRequest); return; }

  if (tokenNew) {
    Jsw c;
    tokenNew = 0;
    write_out();
    jsw_start(&c);
    jsw_obj_ini(&c);
    jsw_cs(&c, "access_token", token);
    jsw_cs(&c, "refresh_token", refresh);
    jsw_ci(&c, "expires_at", expiresEm);
    jsw_obj_end(&c);
    sync_push_credential("simkl", jsw_text_final(&c));
    jsw_free(&c);
    printf("[simkl] linked on this TV\n");
    fflush(stdout);
  }

  // V2 tokens last seven days. Renew before expiry and store the new
  // pair; a temporary failure retries later, without asking for a login.
  if (state == SMK_ON && refresh[0] && expiresEm > 0 &&
      time(NULL) >= expiresEm - 86400 && nowMs >= nextRefresh) {
    nextRefresh = nowMs + 60000u;
    release(threadRefresh);
    return;
  }

  if (state != SMK_WAITING) return;
  if (!startedMs) {
    startedMs = nowMs;
    nextPoll = nowMs + pollMs;
  }
  if (nowMs - startedMs > limitMs) {
    snprintf(error, sizeof error, "the code expired");
    state = SMK_ERROR;
    return;
  }
  if (nowMs >= nextPoll) {
    nextPoll = nowMs + pollMs;
    release(threadPoll);
  }
}

void simkl_auth_cancel(void) {
  if (state == SMK_REQUESTING || state == SMK_WAITING || state == SMK_ERROR) {
    pthread_mutex_lock(&lock);
    gen++;  // a response that arrives after closing does not reopen the PIN
    state = token[0] ? SMK_ON : SMK_STOPPED;
    pthread_mutex_unlock(&lock);
  }
}

SmkState   simkl_auth_state(void) { return state; }
const char *simkl_auth_code(void) { return userCode; }
const char *simkl_auth_url(void)    { return url; }
const char *simkl_auth_error(void)   { return error; }
