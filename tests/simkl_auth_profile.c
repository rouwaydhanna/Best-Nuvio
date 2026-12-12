// THE SIMKL LINK IS PER PROFILE, like Trakt's (see trakt_auth_profile.c).
//
// simkl.txt used to be one per device: profile 2 read profile 1's Simkl lists
// and "continue". Here: the old file becomes profile 1's and only its, the
// switch leaves no token behind, authorizing on 2 writes only 2's, logging out
// erases all of them. Disk and network are in-memory doubles; fake tokens.
#include "simkl_auth.h"
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define FILE_MAX 32
static struct { char name_str[48]; char *content; } files[FILE_MAX];
static pthread_mutex_t lockFile = PTHREAD_MUTEX_INITIALIZER;
static int find(const char *name_str) {
  int i;
  for (i = 0; i < FILE_MAX; i++) if (files[i].content && !strcmp(files[i].name_str, name_str)) return i;
  return -1;
}
char *data_read(const char *name_str) {
  char *r = NULL; int i;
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
static int exists(const char *n) { char *b = data_read(n); free(b); return b != NULL; }
static int contains(const char *n, const char *t) {
  char *b = data_read(n); int s = b && strstr(b, t); free(b); return s;
}

const char *cloud_simkl_client(void) { return "cliente-teste"; }
const char *cloud_simkl_app(void)     { return "nuvio"; }
void cloud_url_escape(const char *v, char *d, unsigned t) { snprintf(d, t, "%s", v); }
int  sync_push_credential(const char *p, const char *j) { (void)p; (void)j; return 0; }
const char *i18n(const char *s) { return s; }
static int polls;
char *net_post_st(const char *url, int sec, const char *const *cab,
                     const char *body_text, int *st) {
  (void)sec;
  assert(cab && cab[1] && strstr(cab[1], "application/x-www-form-urlencoded"));
  assert(strstr(body_text, "client_id=cliente-teste"));
  if (strstr(url, "/oauth2/device")) {
    assert(strstr(body_text, "media%3Aread+media%3Awrite"));
    *st = 200;
    return strdup("{\"device_code\":\"SEGREDO-DEVICE\",\"user_code\":\"PIN1-23AB\","
                  "\"verification_uri_complete\":\"https://simkl.com/pin?user_code=PIN1-23AB\","
                  "\"expires_in\":900,\"interval\":5}");
  }
  assert(strstr(url, "/oauth2/token"));
  if (strstr(body_text, "grant_type=refresh_token")) {
    assert(strstr(body_text, "refresh_token=simkl_rt_TEST_P2"));
    *st = 200;
    return strdup("{\"access_token\":\"simkl_at_RENOVADO\","
                  "\"refresh_token\":\"simkl_rt_TEST_P2\",\"expires_in\":604800}");
  }
  assert(strstr(body_text, "device_code=SEGREDO-DEVICE"));
  if (!polls++) {
    *st = 400;
    return strdup("{\"error\":\"authorization_pending\"}");
  }
  *st = 200;
  return strdup("{\"access_token\":\"simkl_at_TEST_P2\","
                "\"refresh_token\":\"simkl_rt_TEST_P2\",\"expires_in\":604800}");
}

static unsigned clock_ = 1000;
static int runsUntil(int (*c)(void), int ms) {
  int t;
  for (t = 0; t < ms; t += 5) {
    clock_ += 5000;   // the Simkl poll is 5 s; the clock moves by it
    simkl_auth_step(clock_);
    if (c()) return 1;
    usleep(5000);
  }
  return c();
}
static int onP2(void) { return contains("simkl-p2.txt", "simkl_at_TEST_P2"); }
static int renewedP2(void) { return contains("simkl-p2.txt", "simkl_at_RENOVADO"); }

int main(void) {
  simkl_auth_forget();
  data_write("simkl.txt", "SIMKL-FALSO-P1\n");
  assert(simkl_auth_load_profile(2) == 0);
  assert(!exists("simkl.txt") && contains("simkl-p1.txt", "SIMKL-FALSO-P1"));
  assert(!exists("simkl-p2.txt") && !simkl_auth_token()[0]);
  printf("ok  old simkl.txt migrates to profile 1 and profile 2 doesn't inherit\n");

  assert(simkl_auth_swap_profile(1) == 1);
  assert(!strcmp(simkl_auth_token(), "SIMKL-FALSO-P1") && simkl_auth_state() == SMK_ON);
  assert(simkl_auth_swap_profile(1) == 0);
  assert(simkl_auth_swap_profile(2) == 1);
  assert(!simkl_auth_token()[0] && simkl_auth_state() == SMK_STOPPED);
  printf("ok  switching profile takes and brings back each one's link\n");

  simkl_auth_begin();
  assert(runsUntil(onP2, 3000));
  assert(!strcmp(simkl_auth_token(), "simkl_at_TEST_P2"));
  assert(contains("simkl-p2.txt", "simkl_rt_TEST_P2"));
  assert(contains("simkl-p1.txt", "SIMKL-FALSO-P1"));
  assert(simkl_auth_swap_profile(1) == 1 && !strcmp(simkl_auth_token(), "SIMKL-FALSO-P1"));
  printf("ok  authorizing on profile 2 writes only simkl-p2.txt\n");

  data_write("simkl-p2.txt", "{\"access_token\":\"simkl_at_VENCIDO\","
              "\"refresh_token\":\"simkl_rt_TEST_P2\",\"expires_at\":1}");
  simkl_auth_load_profile(2);
  assert(runsUntil(renewedP2, 1000));
  assert(!strcmp(simkl_auth_token(), "simkl_at_RENOVADO"));
  printf("ok  expired V2 token is renewed and saved on the right profile\n");

  simkl_auth_forget();
  assert(!exists("simkl-p1.txt") && !exists("simkl-p2.txt") && !simkl_auth_token()[0]);
  printf("ok  signing out erases the link of all profiles\n");
  printf("simklauth_perfil: tudo ok\n");
  return 0;
}
