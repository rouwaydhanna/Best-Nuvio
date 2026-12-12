#include "trakt_auth.h"
#include "lang.h"
#include "cloud.h"
#include "data.h"
#include "net.h"
#include "trakt.h"
#include "sync.h"
#include "session.h"
#include "discovery.h"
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
// the app always synced profile 1 (profiles.h), so whoever linked Trakt
// on this TV linked profile 1. It is RENAMED to trakt-p1.txt on the first
// read (see migrateLegacy) and is not copied to any other profile — copying
// would be recreating exactly the leak this separation exists to close.
// If profile 1 already has its own file, the old one is stale and is only deleted. The
// same goes for the pending request (trakt-fluxo.txt).
#define TRA_FILE_LEGACY   "trakt.txt"
#define TRA_FLOW_LEGACY "trakt-fluxo.txt"
#define TRA_FILE_FMT      "trakt-p%d.txt"
#define TRA_FLOW_FMT    "trakt-fluxo-p%d.txt"
// How many profiles logout sweeps. Same ceiling as fontepref/buscasrec (double
// ACCOUNT_PROFILE_MAX): data_erase on a file that doesn't exist costs nothing.
#define TRA_PROFILES 16
#define TRA_BASE "https://auth.trakt.tv"
#define TRA_TOKEN_PROXY "https://betternuvio.vercel.app/api/trakt-token"
// When Trakt doesn't send `interval`, 5s is what its documentation suggests.
#define TRA_POLL_DEFAULT 5000u

static TraState state = TRA_STOPPED;
static char deviceCode[128];
static char userCode[32];
static char url[160];
static char error[200];
static char token[300], refresh[300];
// 1 when carregar found the access token expired on paper but with a valid
// refresh: renewal goes out in the first step, without waiting for the first 401 and without
// spending the discovery cycle's calls on a dead credential.
static int renewalPend;
static unsigned pollMs = TRA_POLL_DEFAULT;
static unsigned nextPoll, startedMs, limitMs;
// Deadline in WALL-CLOCK time, not in ticks: the request must survive an
// app restart, and SDL_GetTicks resets along with the process.
static long expiresEm;

static pthread_t thread;
static int threadLive, threadReady;

// WHOSE THE STATE ABOVE IS. `perfil` chooses the files; `geracao` goes up on
// each profile switch. A thread that left before the switch (code poll,
// renewal) returns with the response for the PREVIOUS profile: publishing into the variables
// here would hand profile 1's token to 2 — the same leak, only through a race.
// The thread carries the generation and profile from when it left, compares under the lock and, if
// changed, writes the result to its own profile's file without touching the live state.
// It writes rather than discards because renewal ROTATES the refresh: throwing away the
// response would kill the previous profile's link.
static int profile = 1;
static unsigned gen;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
// Copied on the main thread by release(), before pthread_create: the thread doesn't
// read the live `refresh`/`deviceCode`, which the profile switch zeroes.
static unsigned gerThread;
static int profileThread;
static char refreshThread[300], deviceCodeThread[128];
// 1 when the thread just got the token and the main loop hasn't applied it
// yet. Applying inside the thread would touch trakt.c while the UI reads from it.
static int tokenNew;
static long createdEm, expiresSec;   // of the token: the web requires both on the account
static int  pushPending;          // the account doesn't have this token yet (push failed or never went out)

static char *post(const char *path_str, const char *body_text, int *status) {
  char complete[300], key2[160], bearer[1400];
  const char *cab[3];
  if (!strcmp(path_str, "/oauth/device/token") || !strcmp(path_str, "/oauth/token")) {
    const char *session = session_token();
    if (!session[0]) { if (status) *status = 401; return NULL; }
    snprintf(bearer, sizeof bearer, "Authorization: Bearer %s", session);
    cab[0] = bearer;
    cab[1] = NULL;
    return net_post_st(TRA_TOKEN_PROXY, 20, cab, body_text, status);
  }
  snprintf(complete, sizeof complete, "%s%s", TRA_BASE, path_str);
  snprintf(key2, sizeof key2, "trakt-api-key: %s", cloud_trakt_client());
  // The authentication calls use the same headers as the Trakt API.
  cab[0] = "trakt-api-version: 2";
  cab[1] = key2;
  cab[2] = NULL;
  return net_post_st(complete, 20, cab, body_text, status);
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
typedef struct { char s[40]; } TraName;
static TraName fileToken(int p) {
  TraName n;
  snprintf(n.s, sizeof n.s, TRA_FILE_FMT, p);
  return n;
}
static TraName fileFlow(int p) {
  TraName n;
  snprintf(n.s, sizeof n.s, TRA_FLOW_FMT, p);
  return n;
}

static void writeFlow(void) {
  char buf[600];
  snprintf(buf, sizeof buf, "%s\t%s\t%s\t%ld\n", deviceCode, userCode, url, expiresEm);
  data_write(fileFlow(profile).s, buf);
}

static void forgetFlow(void) {
  deviceCode[0] = userCode[0] = 0;
  expiresEm = 0;
  data_erase(fileFlow(profile).s);
}

// An old file becomes profile 1's (see the note at the top). Idempotent: without
// the old file it does nothing, and it runs on every carregar.
static void migrateOne(const char *legacy, const char *new_one) {
  char *b = data_read(legacy), *already;
  char target[40];
  if (!b) return;
  snprintf(target, sizeof target, "%s", new_one);   // `novo` is a temporary of arq*()
  already = data_read(target);
  if (already) {
    free(already);
    data_erase(legacy);
    printf("[trakt] old %s discarded: profile 1 already has %s\n", legacy, target);
  } else if (data_write(target, b)) {
    data_erase(legacy);
    printf("[trakt] %s migrated to %s (profile 1 only)\n", legacy, target);
  }
  fflush(stdout);
  free(b);
}
static void migrateLegacy(void) {
  migrateOne(TRA_FILE_LEGACY, fileToken(1).s);
  migrateOne(TRA_FLOW_LEGACY, fileFlow(1).s);
}

static void writeLine(int p, const char *tk, const char *rf, long created,
                        long expires, int pending) {
  char buf[800];
  // Same format as the previous art/trakt.txt ("token<TAB>clientId"), so the
  // file stays readable to whoever already knew that one. The difference is the
  // LOCATION: here it is the installation folder, not the package.
  // Columns 3-6 (refresh, created_at, expires_in, pending) are new: without the
  // refresh stored the token can't be resent to the account after a
  // restart, and the failed push was lost forever.
  snprintf(buf, sizeof buf, "%s\t%s\t%s\t%ld\t%ld\t%d\n", tk, cloud_trakt_client(),
           rf, created, expires, pending);
  data_write(fileToken(p).s, buf);
}

static void write_out(void) {
  writeLine(profile, token, refresh, createdEm, expiresSec, pushPending);
}

// Zeroes what belongs to the profile in memory. Does NOT delete a file nor touch trakt.c.
static void resetState(void) {
  token[0] = refresh[0] = url[0] = error[0] = 0;
  deviceCode[0] = userCode[0] = 0;
  expiresEm = 0;
  createdEm = expiresSec = 0;
  pushPending = 0;
  renewalPend = 0;
  tokenNew = 0;
  startedMs = 0;
  pollMs = TRA_POLL_DEFAULT;
  state = TRA_STOPPED;
}

int trakt_auth_load(void) {
  char *b;
  char *col[6] = { NULL, NULL, NULL, NULL, NULL, NULL };
  migrateLegacy();
  b = data_read(fileToken(profile).s);
  if (!b) goto flow;
  { char *end_pos = b + strlen(b);
    while (end_pos > b && (end_pos[-1] == '\n' || end_pos[-1] == '\r')) *--end_pos = 0; }
  { int i; col[0] = b;
    for (i = 1; i < 6 && col[i - 1]; i++) { col[i] = strchr(col[i - 1], '\t'); if (col[i]) *col[i]++ = 0; } }
  if (!col[1] || strcmp(col[1], cloud_trakt_client())) {
    // Tokens from the previous application stop being valid after rotation.
    free(b);
    data_erase(fileToken(profile).s);
    data_erase(fileFlow(profile).s);
    goto flow;
  }
  if (col[2]) snprintf(refresh, sizeof refresh, "%s", col[2]);
  createdEm  = col[3] ? atol(col[3]) : 0;
  expiresSec = col[4] ? atol(col[4]) : 0;
  // An old file (2 columns) doesn't say whether the account received it: assume not and
  // try once — the server responds, and the response goes to the log.
  pushPending = col[5] ? atoi(col[5]) : 1;
  if (b[0]) {
    snprintf(token, sizeof token, "%s", b);
    // Expired on paper: createdEm+expiresSec have already passed. Setting this token would make
    // every call of the first discovery cycle go out to the network and come back
    // 401 — seconds per call, in the pool the rest of the home also uses. With
    // a refresh in hand, renewal resolves it first; the step applies the new token and
    // triggers a rebuild of the rows.
    if (refresh[0] && createdEm > 0 && expiresSec > 0 &&
        (long)time(NULL) >= createdEm + expiresSec - 300) {
      renewalPend = 1;
      printf("[trakt] token expired in the file — renewing before the 401\n");
    } else {
      trakt_set(token, cloud_trakt_client());
    }
    state = TRA_ON;
  }
  free(b);
  if (token[0]) return 1;

flow:
  // No token, but there may be a request in progress from before the restart.
  { char *f = data_read(fileFlow(profile).s);
    if (f) {
      char *c[4] = { f, NULL, NULL, NULL };
      int i;
      for (i = 1; i < 4 && c[i - 1]; i++) {
        c[i] = strchr(c[i - 1], '\t');
        if (c[i]) *c[i]++ = 0;
      }
      { char *end_pos = f + strlen(f);
        while (end_pos > f && (end_pos[-1] == '\n' || end_pos[-1] == '\r')) *--end_pos = 0; }
      if (c[3]) {
        long now = (long)time(NULL);
        long until = atol(c[3]);
        if (until > now + 5) {
          snprintf(deviceCode, sizeof deviceCode, "%s", c[0]);
          snprintf(userCode, sizeof userCode, "%s", c[1]);
          snprintf(url, sizeof url, "%s", c[2]);
          expiresEm = until;
          state = TRA_WAITING;
          printf("[trakt] resuming the pending request (%lds left)\n", until - now);
        } else {
          data_erase(fileFlow(profile).s);
        }
      }
      free(f);
    } }
  return 0;
}

int trakt_auth_load_profile(int p) {
  pthread_mutex_lock(&lock);
  profile = p > 0 ? p : 1;
  gen++;
  resetState();
  pthread_mutex_unlock(&lock);
  return trakt_auth_load();
}

int trakt_auth_swap_profile(int p) {
  int before;
  if (p <= 0) p = 1;
  if (p == profile) return 0;
  before = trakt_active() || token[0];
  // The credential IN USE goes out entirely, whether it comes from this file or from the account
  // (sync.c, hasTraktRem): trakt_forget zeroes trakt.c's token and the tables
  // of the last read. What the new profile has arrives through trakt_auth_load
  // (local link) or the next sync cycle (its account credential).
  trakt_forget();
  trakt_auth_load_profile(p);
  printf("[trakt] profile %d: %s\n", profile,
         token[0] ? "this profile's link loaded" : "no link in this profile");
  fflush(stdout);
  return before || trakt_active() || token[0];
}

int trakt_auth_profile(void) { return profile; }

void trakt_auth_forget(void) {
  int p;
  pthread_mutex_lock(&lock);
  gen++;
  resetState();
  // LOGOUT: the link of ALL profiles goes out, and the old file too. The
  // next one to enter starts on profile 1 of their account (profiles_forget), and a
  // leftover trakt-p1.txt would be the Trakt of whoever left.
  for (p = 0; p <= TRA_PROFILES; p++) {
    data_erase(fileToken(p).s);
    data_erase(fileFlow(p).s);
  }
  data_erase(TRA_FILE_LEGACY);
  data_erase(TRA_FLOW_LEGACY);
  profile = 1;
  pthread_mutex_unlock(&lock);
}

// 1 when the thread still speaks for the profile in effect. Call with the lock.
static int threadCurrent(void) { return gerThread == gen; }

// ---------------------------------------------------------------- fluxo

static void *threadRequest(void *u) {
  Jsw w;
  char *r;
  int st = 0;
  char dc[128] = "", uc[32] = "", vu[160] = "";
  unsigned newPoll = 0, newLimit = 600000u;
  (void)u;

  if (!cloud_trakt_client()[0] || !session_token()[0]) {
    // A COMPILATION case, not the user's: the package came out without the application
    // keys. Saying so keeps the person from trying again forever.
    pthread_mutex_lock(&lock);
    if (threadCurrent()) {
      snprintf(error, sizeof error, "sign in to connect Trakt");
      state = TRA_ERROR;
    }
    pthread_mutex_unlock(&lock);
    threadReady = 1;
    return NULL;
  }

  jsw_start(&w);
  jsw_obj_ini(&w);
  jsw_cs(&w, "client_id", cloud_trakt_client());
  jsw_obj_end(&w);
  r = post("/oauth/device/code", jsw_text_final(&w), &st);
  jsw_free(&w);

  if (r && st >= 200 && st < 300) {
    const char *end_pos = r + strlen(r);
    double interval, expires;
    js_text(r, end_pos, "device_code", dc, sizeof dc);
    js_text(r, end_pos, "user_code", uc, sizeof uc);
    js_text(r, end_pos, "verification_url", vu, sizeof vu);
    interval = js_num(r, end_pos, "interval", 0);
    expires = js_num(r, end_pos, "expires_in", 0);
    if (interval >= 1.0 && interval <= 60.0) newPoll = (unsigned)(interval * 1000.0);
    if (expires > 30.0 && expires < 3600.0) newLimit = (unsigned)(expires * 1000.0);
  }
  pthread_mutex_lock(&lock);
  // Request from a profile that is no longer on screen: the code isn't shown to
  // anyone, so there is nothing to keep.
  if (!threadCurrent()) {
    pthread_mutex_unlock(&lock);
    free(r);
    threadReady = 1;
    return NULL;
  }
  error[0] = 0;
  snprintf(deviceCode, sizeof deviceCode, "%s", dc);
  snprintf(userCode, sizeof userCode, "%s", uc);
  snprintf(url, sizeof url, "%s", vu);
  if (newPoll) pollMs = newPoll;
  limitMs = newLimit;
  if (!deviceCode[0] || !userCode[0]) {
    if (st == 429) snprintf(error, sizeof error, "Trakt asked us to wait; try again shortly");
    else snprintf(error, sizeof error, i18n("could not request the code from Trakt (HTTP %d)"), st);
    state = TRA_ERROR;
  } else {
    if (!url[0]) snprintf(url, sizeof url, "https://auth.trakt.tv/activate");
    expiresEm = (long)time(NULL) + (long)(limitMs / 1000u);
    writeFlow();
    state = TRA_WAITING;
  }
  pthread_mutex_unlock(&lock);
  free(r);
  threadReady = 1;
  return NULL;
}

static void *threadPoll(void *u) {
  Jsw w;
  char *r;
  int st = 0;
  (void)u;

  jsw_start(&w);
  jsw_obj_ini(&w);
  jsw_cs(&w, "code", deviceCodeThread);
  jsw_obj_end(&w);
  r = post("/oauth/device/token", jsw_text_final(&w), &st);
  jsw_free(&w);

  pthread_mutex_lock(&lock);
  if (!threadCurrent()) {
    // The profile changed with the poll in flight. Authorized: the link belongs to the profile that
    // requested the code, and goes to ITS file — the profile in effect sees
    // nothing. Any other response is simply discarded.
    char t[300], rf[300] = "";
    if (r && st >= 200 && st < 300 &&
        js_text(r, r + strlen(r), "access_token", t, sizeof t)) {
      js_text(r, r + strlen(r), "refresh_token", rf, sizeof rf);
      writeLine(profileThread, t, rf,
                  (long)js_num(r, r + strlen(r), "created_at", (double)time(NULL)),
                  (long)js_num(r, r + strlen(r), "expires_in", 86400), 1);
      data_erase(fileFlow(profileThread).s);
      printf("[trakt] profile %d authorization arrived after the switch; kept in its file\n",
             profileThread);
    }
    pthread_mutex_unlock(&lock);
    free(r);
    threadReady = 1;
    return NULL;
  }
  if (r && st >= 200 && st < 300) {
    char t[300];
    if (js_text(r, r + strlen(r), "access_token", t, sizeof t)) {
      snprintf(token, sizeof token, "%s", t);
      // The refresh goes along to the account: without it, the link dies on the day
      // the access token expires and the web app would have no way to renew it.
      if (!js_text(r, r + strlen(r), "refresh_token", refresh, sizeof refresh))
        refresh[0] = 0;
      // The web stores created_at and expires_in on the account and decides to renew
      // by them. Without both the server refuses the row (HTTP 400) and the link
      // stays only on this TV.
      createdEm  = (long)js_num(r, r + strlen(r), "created_at", (double)time(NULL));
      expiresSec = (long)js_num(r, r + strlen(r), "expires_in", 86400);
      tokenNew = 1;
      forgetFlow();
      state = TRA_ON;
    } else {
      snprintf(error, sizeof error, "Trakt answered without a token");
      state = TRA_ERROR;
    }
  } else if (st == 400) {
    /* not authorized yet: keep asking */
  } else if (st == 429) {
    // Trakt said to slow down. Raise the interval, with a ceiling.
    pollMs += 5000u;
    if (pollMs > 60000u) pollMs = 60000u;
  } else if (st == 409) {
    snprintf(error, sizeof error, "this code was already used");
    forgetFlow();
    state = TRA_ERROR;
  } else if (st == 410) {
    snprintf(error, sizeof error, "the code expired");
    forgetFlow();
    state = TRA_ERROR;
  } else if (st == 418) {
    snprintf(error, sizeof error, "authorization denied by Trakt");
    forgetFlow();
    state = TRA_ERROR;
  } else if (st) {
    snprintf(error, sizeof error, i18n("code exchange failed (HTTP %d)"), st);
    state = TRA_ERROR;
  }
  pthread_mutex_unlock(&lock);
  free(r);
  threadReady = 1;
  return NULL;
}

// Sends the token to the ACCOUNT, so the person's other devices inherit the
// link. The credential_json shape is the web app's (credentialJsonFromState):
// access_token, refresh_token, token_type, created_at, expires_in.
static void pushToAccount(void) {
  Jsw c;
  if (!token[0] || !session_logged_in()) return;
  jsw_start(&c);
  jsw_obj_ini(&c);
  jsw_cs(&c, "access_token", token);
  if (refresh[0]) jsw_cs(&c, "refresh_token", refresh);
  jsw_cs(&c, "token_type", "bearer");
  jsw_ci(&c, "created_at", (int)(createdEm ? createdEm : (long)time(NULL)));
  jsw_ci(&c, "expires_in", (int)(expiresSec > 0 ? expiresSec : 86400));
  jsw_obj_end(&c);
  // A 4xx refusal also ends the pending state: this server doesn't accept "trakt"
  // (400 22023, same as what the web sees) and insisting on every cycle would be noise.
  // The link remains valid on this TV, kept on disk.
  if (sync_push_credential("trakt", jsw_text_final(&c)) != 0) { pushPending = 0; write_out(); }
  jsw_free(&c);
}

// RENEW VIA REFRESH TOKEN. The refresh was always WRITTEN (column 3 of
// trakt.txt) but never used — an expired access token stayed forever,
// and the screen said "connected" with everything returning 401. Standard OAuth grant_type;
// Trakt responds with a NEW refresh (rotation), which goes along to the account.
static void *threadRenew(void *u) {
  Jsw w;
  char *r;
  int st = 0;
  (void)u;
  jsw_start(&w);
  jsw_obj_ini(&w);
  jsw_cs(&w, "refresh_token", refreshThread);
  jsw_cs(&w, "redirect_uri", "urn:ietf:wg:oauth:2.0:oob");
  jsw_cs(&w, "grant_type", "refresh_token");
  jsw_obj_end(&w);
  r = post("/oauth/token", jsw_text_final(&w), &st);
  jsw_free(&w);

  pthread_mutex_lock(&lock);
  if (!threadCurrent()) {
    // Renewal for the PREVIOUS profile. The old refresh died in this response, so
    // discarding would kill that profile's link: the new pair goes to its
    // file, with a pending push to the account (goes out when it becomes active again).
    char t[300], rf[300] = "";
    if (r && st >= 200 && st < 300 &&
        js_text(r, r + strlen(r), "access_token", t, sizeof t)) {
      js_text(r, r + strlen(r), "refresh_token", rf, sizeof rf);
      writeLine(profileThread, t, rf,
                  (long)js_num(r, r + strlen(r), "created_at", (double)time(NULL)),
                  (long)js_num(r, r + strlen(r), "expires_in", 86400), 1);
      printf("[trakt] profile %d renewal arrived after the switch; kept in its file\n",
             profileThread);
    }
    pthread_mutex_unlock(&lock);
    free(r);
    threadReady = 1;
    return NULL;
  }
  if (r && st >= 200 && st < 300) {
    char t[300];
    const char *end_pos = r + strlen(r);
    if (js_text(r, end_pos, "access_token", t, sizeof t)) {
      snprintf(token, sizeof token, "%s", t);
      // The refresh ROTATES: the old one dies in this response.
      if (!js_text(r, end_pos, "refresh_token", refresh, sizeof refresh))
        refresh[0] = 0;
      createdEm  = (long)js_num(r, end_pos, "created_at", (double)time(NULL));
      expiresSec = (long)js_num(r, end_pos, "expires_in", 86400);
      tokenNew = 1;
      state = TRA_ON;
      printf("[trakt] credential renewed by the refresh token\n");
    } else {
      snprintf(error, sizeof error, "the renewal came without a token");
      state = TRA_INVALID;
    }
  } else if (st == 400 || st == 401 || st == 403 || st == 404) {
    // invalid_grant: the refresh died too — only re-pairing helps.
    snprintf(error, sizeof error, "%s",
             i18n("the Trakt session expired — connect again"));
    state = TRA_INVALID;
  }
  // TRANSPORT failure (st==0): state doesn't change; trakt_auth_step tries
  // again, because a TV without network for a minute is not a dead session.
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
  snprintf(refreshThread, sizeof refreshThread, "%s", refresh);
  snprintf(deviceCodeThread, sizeof deviceCodeThread, "%s", deviceCode);
  if (pthread_create(&thread, NULL, routine, NULL) == 0) { pthread_detach(thread); threadLive = 1; }
  else { snprintf(error, sizeof error, "no thread to talk to Trakt"); state = TRA_ERROR; }
}

void trakt_auth_begin(void) {
  if (state == TRA_REQUESTING || state == TRA_WAITING) return;
  error[0] = 0;
  startedMs = 0;
  pollMs = TRA_POLL_DEFAULT;
  state = TRA_REQUESTING;
  release(threadRequest);
}

void trakt_auth_step(unsigned nowMs) {
  if (threadLive && threadReady) { threadLive = 0; threadReady = 0; }
  if (threadLive) return;
  // REQUESTING with no thread in flight: the request was made while a thread of the previous
  // profile was still responding, and release() refused. Goes out now.
  if (state == TRA_REQUESTING) { release(threadRequest); return; }

  // 401 IN THE SESSION: the network marked the credential as refused. With a stored
  // refresh, renews — one attempt per minute, because a transport failure
  // doesn't bring the state down. Without a refresh (package credential or one from the account
  // without it), there is no path: the state falls to INVALID and the screen finally
  // tells the truth ("expirou", not "conectado").
  //
  // The guard isn't `estado == TRA_ON`: a token loaded from the package leaves
  // the state at PARADO with trakt_active() on, and that was precisely the case
  // that showed "connected" with everything failing.
  if (((trakt_refused() && trakt_active()) || renewalPend) &&
      state != TRA_REQUESTING && state != TRA_WAITING &&
      state != TRA_INVALID) {
    // lastRenewal==0 means "never tried", not "tried at instant zero" —
    // without this case a 401 in the app's first minute only renewed after
    // 60 s of uptime, which was the "Trakt takes a while to show up".
    static unsigned lastRenewal;
    if (refresh[0]) {
      if (!lastRenewal || nowMs - lastRenewal > 60000u) {
        lastRenewal = nowMs;
        release(threadRenew);
      }
    } else {
      snprintf(error, sizeof error, "%s",
               i18n("the Trakt session expired — connect again"));
      state = TRA_INVALID;
    }
  }

  // A token the account doesn't have yet (push failed, or came from an old file):
  // one attempt per completed sync cycle, never in a loop.
  { static unsigned lastAttempt;
    if (pushPending && token[0] && state == TRA_ON && sync_state() == SYNC_READY
        && nowMs - lastAttempt > 60000u) { lastAttempt = nowMs; pushToAccount(); } }

  // Apply the token on the MAIN LOOP, never on the thread: trakt.c is read by the UI.
  if (tokenNew) {
    tokenNew = 0;
    renewalPend = 0;
    trakt_set(token, cloud_trakt_client());
    pushPending = 1;
    pushToAccount();
    write_out();
    // The catalog was built WITHOUT Trakt: continue watching, "entre amigos" and
    // his lists don't exist in the rows on screen. Without this rebuild,
    // linking only had a visible effect on the next startup.
    desc_repeat();
    printf("[trakt] linked on this TV (profile %d)\n", profile);
    fflush(stdout);
  }

  if (state != TRA_WAITING) return;
  if (!startedMs) startedMs = nowMs;
  if (expiresEm && (long)time(NULL) >= expiresEm) {
    snprintf(error, sizeof error, "the code expired");
    forgetFlow();
    state = TRA_ERROR;
    return;
  }
  if (nowMs >= nextPoll) {
    nextPoll = nowMs + pollMs;
    release(threadPoll);
  }
}

void trakt_auth_cancel(void) {
  if (state == TRA_REQUESTING || state == TRA_WAITING || state == TRA_ERROR)
    state = token[0] ? TRA_ON : TRA_STOPPED;
}

TraState   trakt_auth_state(void) { return state; }
const char *trakt_auth_code(void) { return userCode; }
const char *trakt_auth_url(void)    { return url; }
const char *trakt_auth_error(void)   { return error; }
