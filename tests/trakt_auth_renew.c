// trakt_auth_load with an access token expired on paper.
//
// The report: "Trakt takes a while to show up". The whole chain of the delay was:
// dead token set at startup -> first discovery cycle goes out asking with it ->
// each call waits for the 401 to come back -> the refusal marks the credential ->
// the renewal only fired after 60 s of uptime (lastRenewal was born 0 and the
// guard read that as "I tried at instant zero") -> only then did desc_repeat
// reassemble the rows. Two discovery cycles plus a minute of idle waiting.
//
// The fix: expired on paper + refresh in hand = do not set the token (calls fail
// for free, locally) and renew right on the first step.
#include "trakt_auth.h"
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

// ---- dubles -----------------------------------------------------------------

static char fileTrakt[512];
static char setToken[300];
static int  nSet, nRepeat, nPost, refusedFake, activeFake;
static int  postStatus = 200;
static char postBody[400];

int trakt_set(const char *tk, const char *cli) {
  (void)cli;
  snprintf(setToken, sizeof setToken, "%s", tk ? tk : "");
  nSet++;
  activeFake = 1;
  return 1;
}
int trakt_active(void)    { return activeFake; }
int trakt_refused(void) { return refusedFake; }
void trakt_forget(void) { activeFake = 0; }

const char *cloud_trakt_client(void) { return "cliente-teste"; }
const char *cloud_trakt_secret(void) { return "segredo-teste"; }

char *data_read(const char *name_str) {
  // The link is per profile (trakt-p<N>.txt); carregar reads profile 1's.
  if (!strcmp(name_str, "trakt-p1.txt") && fileTrakt[0]) return strdup(fileTrakt);
  return NULL;
}
int data_write(const char *n, const char *c) { (void)n; (void)c; return 1; }
int data_erase(const char *n)                { (void)n; return 1; }

char *net_post_st(const char *url, int seconds, const char *const *cab,
                     const char *body_text, int *status) {
  (void)seconds; (void)cab;
  nPost++;
  (void)url;
  if (body_text && strstr(body_text, "refresh_token")) {
    char *r = malloc(512);
    snprintf(r, 512, postBody, (long)time(NULL));
    if (status) *status = postStatus;
    return r;
  }
  if (status) *status = 404;
  return strdup("{}");
}

int  session_logged_in(void)        { return 0; }
const char *session_token(void)  { return "sessao"; }   // renewals go through our own server, which wants it
int  sync_state(void)          { return 2; }   // SYNC_READY
int  sync_push_credential(const char *p, const char *j) {
  (void)p; (void)j; return 0;
}
void desc_repeat(void)         { nRepeat++; }
const char *i18n(const char *s) { return s; }

// ---- cenario ----------------------------------------------------------------

static void resets(void) {
  fileTrakt[0] = 0;
  setToken[0] = 0;
  nSet = nRepeat = nPost = 0;
  refusedFake = activeFake = 0;
  postStatus = 200;
  snprintf(postBody, sizeof postBody,
           "{\"access_token\":\"NEW\",\"refresh_token\":\"R2\","
           "\"created_at\":%%ld,\"expires_in\":7776000}");
  trakt_auth_forget();
}

static void runsUntil(int (*cond)(void), int ms) {
  int t;
  for (t = 0; t < ms; t += 10) {
    trakt_auth_step(1000 + (unsigned)t);
    if (cond()) return;
    usleep(10000);
  }
}

static int set(void)  { return nSet > 0; }
static int renewed(void)  { return nPost > 0; }

int main(void) {
  long now = (long)time(NULL);

  // 1. EXPIRED TOKEN + REFRESH: does not set the dead one, renews on the first step
  //    (nowMs=1000 — well before the 60 s that the old guard required).
  resets();
  snprintf(fileTrakt, sizeof fileTrakt,
           "MORTO\tcliente-teste\tR1\t%ld\t60\t0", now - 3600);
  assert(trakt_auth_load() == 1);
  assert(nSet == 0);                       // dead token does not go to the network
  runsUntil(renewed, 3000);
  assert(nPost == 1);                        // refresh went out without waiting for the 401
  runsUntil(set, 3000);
  assert(nSet == 1 && !strcmp(setToken, "NEW"));
  assert(nRepeat == 1);                       // home rebuilt with live Trakt
  assert(trakt_auth_state() == TRA_ON);
  printf("ok  expired token: renews on the first step, without setting the dead one\n");

  // 2. TOKEN STILL VALID: the usual path, with no renewal request.
  resets();
  snprintf(fileTrakt, sizeof fileTrakt,
           "VIVO\tcliente-teste\tR1\t%ld\t7776000\t0", now);
  assert(trakt_auth_load() == 1);
  assert(nSet == 1 && !strcmp(setToken, "VIVO"));
  runsUntil(renewed, 300);
  assert(nPost == 0);                        // no post went out
  printf("ok  valid token: sets it right away, without renewing\n");

  // 3. EXPIRED BUT WITHOUT REFRESH: sets it anyway — the first cycle's 401 is what
  //    knocks it down to INVALIDO, as before.
  resets();
  snprintf(fileTrakt, sizeof fileTrakt,
           "MORTO\tcliente-teste\t\t%ld\t60\t0", now - 3600);
  assert(trakt_auth_load() == 1);
  assert(nSet == 1);                       // without a refresh, there is nothing to anticipate
  printf("ok  expired without refresh: sets it and lets the 401 bring it down\n");

  // 4. OLD FILE (2 columns): no dates, no refresh — old behavior.
  resets();
  snprintf(fileTrakt, sizeof fileTrakt, "VELHO\tcliente-teste");
  assert(trakt_auth_load() == 1);
  assert(nSet == 1 && !strcmp(setToken, "VELHO"));
  printf("ok  2-column file: sets it, no proactive renewal\n");

  printf("traktauth_renov: tudo ok\n");
  return 0;
}
