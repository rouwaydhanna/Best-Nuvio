// THE TRAKT LINK IS PER PROFILE.
//
// Owner's report (LG C9, account with 2 profiles): "profile 2 shows the same
// rows, the Trakt, everything from profile 1". The switch log said "[trakt] vinculo
// desta TV mantido": the token lived in a trakt.txt per DEVICE, and profile 2 —
// which has no Trakt credential on the account — kept using 1's.
//
// Here: profile 1 linked and 2 not; switching to 2 leaves no token or state;
// going back to 1 restores; authorizing on 2 writes only 2's file; the old
// trakt.txt becomes profile 1's and nobody else's; a renewal that comes back
// after the switch goes to the file of the profile that asked for it; logging out
// erases all.
//
// No SDL, no network and no disk: the "disk" is an in-memory table and the
// network returns fixed responses. The tokens are fake.
#include "trakt_auth.h"
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

// ---- disco em memoria ---------------------------------------------------------

#define FILE_MAX 32
static struct { char name_str[48]; char *content; } files[FILE_MAX];
static pthread_mutex_t lockFile = PTHREAD_MUTEX_INITIALIZER;

static int find(const char *name_str) {
  int i;
  for (i = 0; i < FILE_MAX; i++) if (files[i].content && !strcmp(files[i].name_str, name_str)) return i;
  return -1;
}
char *data_read(const char *name_str) {
  char *r = NULL;
  int i;
  pthread_mutex_lock(&lockFile);
  i = find(name_str);
  if (i >= 0) r = strdup(files[i].content);
  pthread_mutex_unlock(&lockFile);
  return r;
}
int data_write(const char *name_str, const char *c) {
  int i;
  pthread_mutex_lock(&lockFile);
  i = find(name_str);
  if (i < 0) for (i = 0; i < FILE_MAX && files[i].content; i++) { }
  assert(i < FILE_MAX);
  free(files[i].content);
  snprintf(files[i].name_str, sizeof files[i].name_str, "%s", name_str);
  files[i].content = strdup(c);
  pthread_mutex_unlock(&lockFile);
  return 1;
}
int data_erase(const char *name_str) {
  int i;
  pthread_mutex_lock(&lockFile);
  i = find(name_str);
  if (i >= 0) { free(files[i].content); files[i].content = NULL; }
  pthread_mutex_unlock(&lockFile);
  return i >= 0;
}
static int exists(const char *name_str) {
  char *b = data_read(name_str);
  free(b);
  return b != NULL;
}
static int contains(const char *name_str, const char *span) {
  char *b = data_read(name_str);
  int yes = b && strstr(b, span);
  free(b);
  return yes;
}

// ---- trakt.c and the rest -----------------------------------------------------

static char set[300];
static int  active, nForget, nSet;
int trakt_set(const char *tk, const char *cli) {
  (void)cli;
  snprintf(set, sizeof set, "%s", tk ? tk : "");
  active = 1;
  nSet++;
  return 1;
}
void trakt_forget(void) { set[0] = 0; active = 0; nForget++; }
int  trakt_active(void)    { return active; }
int  trakt_refused(void) { return 0; }

const char *cloud_trakt_client(void) { return "cliente-teste"; }
const char *cloud_trakt_secret(void) { return "segredo-teste"; }
int  session_logged_in(void)  { return 0; }
const char *session_token(void) { return "sessao"; }   // the token comes through our own server, which wants it
int  sync_state(void)    { return 2; }
int  sync_push_credential(const char *p, const char *j) { (void)p; (void)j; return 0; }
static int nRepeat;
void desc_repeat(void)   { nRepeat++; }
const char *i18n(const char *s) { return s; }

// The network: device code, the code's token and renewal. `segurar` holds the
// response until the test releases it — which is how the profile switch happens
// with a thread in the air.
static volatile int hold, noAr;
static char tokenOfCode[64] = "FALSO-P2";
char *net_post_st(const char *url, int seconds, const char *const *cab,
                     const char *body_text, int *status) {
  char *r = malloc(512);
  (void)seconds;
  // The code is asked of Trakt itself; tokens go through our own server, which
  // knows the app's secret and wants the person's session.
  if (strstr(url, "/oauth/device/code"))
    assert(!strncmp(url, "https://auth.trakt.tv/oauth/", strlen("https://auth.trakt.tv/oauth/")) &&
           cab && cab[0] && cab[1] && !strcmp(cab[1], "trakt-api-key: cliente-teste"));
  else assert(cab && cab[0] && !strcmp(cab[0], "Authorization: Bearer sessao") && !cab[1]);
  noAr = 1;
  while (hold) usleep(1000);
  if (strstr(url, "/oauth/device/code")) {
    snprintf(r, 512, "{\"device_code\":\"DC-FALSO\",\"user_code\":\"ABCD1234\","
                     "\"verification_url\":\"https://trakt.tv/activate\","
                     "\"expires_in\":600,\"interval\":1}");
    *status = 200;
  } else if (body_text && !strstr(body_text, "refresh_token")) {
    snprintf(r, 512, "{\"access_token\":\"%s\",\"refresh_token\":\"R-%s\","
                     "\"created_at\":%ld,\"expires_in\":7776000}",
             tokenOfCode, tokenOfCode, (long)time(NULL));
    *status = 200;
  } else if (body_text) {
    snprintf(r, 512, "{\"access_token\":\"RENOVADO-P1\",\"refresh_token\":\"R-NOVO\","
                     "\"created_at\":%ld,\"expires_in\":7776000}", (long)time(NULL));
    *status = 200;
  } else {
    snprintf(r, 512, "{}");
    *status = 404;
  }
  noAr = 0;
  return r;
}

// ---- utilidades ---------------------------------------------------------------

static unsigned clock_ = 1000;
static int runsUntil(int (*cond)(void), int ms) {
  int t;
  for (t = 0; t < ms; t += 5) {
    clock_ += 5;
    trakt_auth_step(clock_);
    if (cond()) return 1;
    usleep(5000);
  }
  return cond();
}
static int waiting(void) { return trakt_auth_state() == TRA_WAITING; }
static int onP2(void)   { return !strcmp(set, "FALSO-P2"); }
static int p1Renewed(void) { return contains("trakt-p1.txt", "RENOVADO-P1"); }

static void lineToken(char *dst, size_t n, const char *tk, long created, long expires) {
  snprintf(dst, n, "%s\tcliente-teste\tR-%s\t%ld\t%ld\t0\n", tk, tk, created, expires);
}

int main(void) {
  char line[256];
  long now = (long)time(NULL);

  // 1. MIGRATION: the old trakt.txt is profile 1's, and only its. The app opens on
  //    profile 2 (saved from yesterday): the old file becomes trakt-p1.txt, 2
  //    stays WITHOUT a link and no trakt-p2.txt appears.
  trakt_auth_forget();
  lineToken(line, sizeof line, "FALSO-P1", now, 7776000);
  data_write("trakt.txt", line);
  assert(trakt_auth_load_profile(2) == 0);
  assert(!exists("trakt.txt"));
  assert(contains("trakt-p1.txt", "FALSO-P1"));
  assert(!exists("trakt-p2.txt"));
  assert(!active && !set[0] && nSet == 0);
  assert(trakt_auth_state() == TRA_STOPPED);
  assert(trakt_auth_profile() == 2);
  printf("ok  old trakt.txt migrates to profile 1 and profile 2 doesn't inherit\n");

  // 2. GOING BACK TO PROFILE 1 restores its link.
  assert(trakt_auth_swap_profile(1) == 1);
  assert(active && !strcmp(set, "FALSO-P1"));
  assert(trakt_auth_state() == TRA_ON);
  // Switching to the SAME profile touches nothing.
  nForget = 0;
  assert(trakt_auth_swap_profile(1) == 0);
  assert(nForget == 0 && active);
  printf("ok  profile 1 comes back with its link; same profile is a no-op\n");

  // 3. PROFILE 1 LINKED -> PROFILE 2: nothing of 1 stays. Neither the token in
  //    trakt.c (trakt_forget), nor the state, nor a pending code.
  nForget = 0;
  assert(trakt_auth_swap_profile(2) == 1);   // estava ligado: home remonta
  assert(nForget == 1);
  assert(!active && !set[0]);
  assert(trakt_auth_state() == TRA_STOPPED);
  assert(!trakt_auth_code()[0] && !trakt_auth_error()[0]);
  // The ACCOUNT's credential applied on top (sync.c calls trakt_set) goes out on
  // the next switch the same way: trocar_perfil forgets whatever is in use.
  trakt_set("DA-CONTA-P2", "cliente-teste");
  assert(trakt_auth_swap_profile(1) == 1);
  assert(!strcmp(set, "FALSO-P1"));
  assert(trakt_auth_swap_profile(2) == 1);
  assert(!active);
  printf("ok  switching to profile 2 leaves no token or state from profile 1\n");

  // 4. AUTHORIZING ON PROFILE 2 writes only 2's file.
  trakt_auth_begin();
  assert(runsUntil(waiting, 3000));
  assert(!strcmp(trakt_auth_code(), "ABCD1234"));
  assert(exists("trakt-fluxo-p2.txt") && !exists("trakt-fluxo-p1.txt"));
  assert(runsUntil(onP2, 5000));
  assert(trakt_auth_state() == TRA_ON);
  assert(contains("trakt-p2.txt", "FALSO-P2"));
  assert(contains("trakt-p1.txt", "FALSO-P1") && !contains("trakt-p1.txt", "FALSO-P2"));
  assert(!exists("trakt-fluxo-p2.txt"));
  assert(!exists("trakt.txt"));
  printf("ok  authorizing on profile 2 writes trakt-p2.txt and doesn't touch profile 1\n");

  // And each one comes back with its own.
  assert(trakt_auth_swap_profile(1) == 1 && !strcmp(set, "FALSO-P1"));
  assert(trakt_auth_swap_profile(2) == 1 && !strcmp(set, "FALSO-P2"));
  printf("ok  each profile loads its own link\n");

  // 5. RENEWAL IN THE AIR DURING THE SWITCH. Profile 1 with a token expired on
  //    paper: the renewal goes out on the first step, stays stuck on the network,
  //    and the person switches to profile 3. The response is 1's: it goes to
  //    trakt-p1.txt (the old refresh died in it) and 3 sees nothing.
  lineToken(line, sizeof line, "VENCIDO-P1", now - 9000, 60);
  data_write("trakt-p1.txt", line);
  assert(trakt_auth_swap_profile(1) == 1);
  assert(!active);                          // expired: not set, renews first
  hold = 1;
  clock_ += 5; trakt_auth_step(clock_);  // releases the renewal thread
  { int t; for (t = 0; t < 2000 && !noAr; t++) usleep(1000); }
  assert(noAr);
  nSet = 0;
  assert(trakt_auth_swap_profile(3) == 1);   // o 1 tinha vinculo: remonta
  assert(!active && trakt_auth_state() == TRA_STOPPED);
  hold = 0;
  assert(runsUntil(p1Renewed, 3000));
  { int t; for (t = 0; t < 50; t++) { clock_ += 5; trakt_auth_step(clock_); usleep(2000); } }
  assert(nSet == 0 && !active);         // nothing applied on profile 3
  assert(!exists("trakt-p3.txt"));
  assert(trakt_auth_state() == TRA_STOPPED);
  assert(nRepeat == 1);                   // only the reassembly of 2's link
  assert(trakt_auth_swap_profile(1) == 1 && !strcmp(set, "RENOVADO-P1"));
  printf("ok  renewal that comes back after the switch goes to the profile that asked\n");

  // 6. OLD FILE WITH PROFILE 1 ALREADY SEPARATED: the old one is stale and goes
  //    out, without overwriting 1's.
  data_write("trakt.txt", "VELHO\tcliente-teste\n");
  assert(trakt_auth_load_profile(1) == 1);
  assert(!exists("trakt.txt"));
  assert(contains("trakt-p1.txt", "RENOVADO-P1"));
  printf("ok  old trakt.txt doesn't override trakt-p1.txt\n");

  // 7. LOGGING OUT erases the link of ALL profiles.
  trakt_auth_forget();
  assert(!exists("trakt-p1.txt") && !exists("trakt-p2.txt") && !exists("trakt.txt"));
  assert(trakt_auth_state() == TRA_STOPPED && trakt_auth_profile() == 1);
  printf("ok  signing out erases the link of all profiles\n");

  printf("traktauth_perfil: tudo ok\n");
  return 0;
}
