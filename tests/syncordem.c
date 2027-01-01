// THE HOME ORDER COMES BACK FROM THE CACHE IN THE REAL FLOW, and not just in the unit.
//
// Issue #125 ("metadata is delayed, messing up my home screen order"). The
// local cache of cat_order_cache.c already passed its own test
// (tests/cat_order_cache.sh) and even so the line "ordem restaurada do cache
// local" almost never showed up in the field logs: the defect was in WHEN
// sync.c calls the cache, not in the cache. This test runs the REAL sync.c — a
// real thread, real sync_start/sync_step — with network, profiles and disk
// doubled, and reproduces the openings the app does:
//
//   1. boot with a saved profile, profile question open, the person answers
//      after the interrupted cycle, DURING it (profiles_pull in the air) or in
//      the frame between the end of the thread and the sync_step that collects it;
//   2. the same switching profiles (saved 1, chooses 2 — the case that failed);
//   3. the account's response arrives with the SAME order: nothing is redone;
//   4. the chosen profile's full cycle always runs, and not only in the
//      sync_periodic five minutes later.
//
// Each "session" is a new process (sync.c's statics do not go back to zero
// within a process); the doubled disk is a real folder, so what one session
// writes the next reads. See tests/syncordem.sh.
#include "sync.h"
#include "addons.h"
#include "cat_order.h"
#include "cat_order_cache.h"
#include "trakt_auth.h"
#include "plugins.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// ------------------------------------------------------------ disco dublado

static const char *folder(void) {
  const char *d = getenv("NV_T_DIR");
  return d && *d ? d : "/tmp";
}
static void path_str(char *dst, size_t size, const char *name_str) {
  snprintf(dst, size, "%s/%s", folder(), name_str);
}
char *data_read(const char *name_str) {
  char c[600];
  FILE *f;
  long n;
  char *b;
  path_str(c, sizeof c, name_str);
  f = fopen(c, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
  b = malloc((size_t)n + 1);
  n = (long)fread(b, 1, (size_t)n, f);
  b[n] = 0;
  fclose(f);
  return b;
}
int data_write(const char *name_str, const char *content) {
  char c[600];
  FILE *f;
  path_str(c, sizeof c, name_str);
  f = fopen(c, "wb");
  if (!f) return 0;
  fputs(content ? content : "", f);
  fclose(f);
  return 1;
}
int data_erase(const char *name_str) {
  char c[600];
  path_str(c, sizeof c, name_str);
  return remove(c) == 0;
}
const char *data_client_id(void) { return "tv-teste"; }

// ------------------------------------------------------------ doubled profiles
// Same semantics as profiles.c: `ativo` is born from perfil.txt, `escolhido` is
// per session, the question applies while there is no choice in this session.

static int active = 1, chosen;
int  profiles_active(void)          { return active; }
int  profiles_active_addons(void)   { return active; }
int  profiles_active_plugins(void)  { return active; }
void plugins_local_profile(const char *owner, int profile) {
  (void)owner; (void)profile;
}
void plugins_set_list(const PluginRepo *list, int n) {
  (void)list; (void)n;
}
void plugins_forget(void) { }
int  profiles_n(void)              { return 2; }
int  profiles_needs_choose(void) { return !chosen; }
const char *profiles_owner(void)    { return "dono-a"; }
void profiles_forget(void)       { active = 1; chosen = 0; }
static void loadActive(void) {
  char *b = data_read("perfil.txt");
  if (b) { if (atoi(b) > 0) active = atoi(b); free(b); }
}
static void choose(int idx_) {
  char l[16];
  active = idx_;
  chosen = 1;
  snprintf(l, sizeof l, "%d\n", idx_);
  data_write("perfil.txt", l);
  printf("[profiles] active profile: %d\n", idx_);
}

// The first cycle can be HELD inside profiles_pull: it is the case where the
// person answers the question (which opens from the profile cache, on the first
// frame) before the network returns the list.
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  signal_ = PTHREAD_COND_INITIALIZER;
static int hold, pullingProfiles;
int profiles_pull(void) {
  pthread_mutex_lock(&lock);
  pullingProfiles = 1;
  pthread_cond_broadcast(&signal_);
  while (hold) pthread_cond_wait(&signal_, &lock);
  pullingProfiles = 0;
  pthread_mutex_unlock(&lock);
  return 2;
}
static void waitPulling(void) {
  pthread_mutex_lock(&lock);
  while (!pullingProfiles) pthread_cond_wait(&signal_, &lock);
  pthread_mutex_unlock(&lock);
}
static void release(void) {
  pthread_mutex_lock(&lock);
  hold = 0;
  pthread_cond_broadcast(&signal_);
  pthread_mutex_unlock(&lock);
}

// ------------------------------------------------------------ rede dublada

static const char *ORDER_A =
  "[{\"settings_json\":{\"items\":["
  "{\"addon_id\":\"xperience\",\"type\":\"movie\",\"catalog_id\":\"foryou\",\"order\":0},"
  "{\"addon_id\":\"cinemeta\",\"type\":\"movie\",\"catalog_id\":\"top\",\"order\":1},"
  "{\"addon_id\":\"cinemeta\",\"type\":\"series\",\"catalog_id\":\"top\",\"order\":2,\"enabled\":false}]}}]";
static const char *ORDER_B =
  "[{\"settings_json\":{\"items\":["
  "{\"addon_id\":\"cinemeta\",\"type\":\"series\",\"catalog_id\":\"top\",\"order\":0},"
  "{\"addon_id\":\"xperience\",\"type\":\"movie\",\"catalog_id\":\"foryou\",\"order\":1}]}}]";

static volatile int rpcCatHome;
static int rpcCredential;
static int modeCountAddons, addonsReceived, lastAddonReceived, pushAddonsCalled;
// "Switch" mode: profile 1's collections RPC stays stuck until the person
// switches to 2 — 1's cycle ends with 2 already active.
static int holdCol, pullingCol;
char *session_rpc(const char *func, const char *body_text, int *st) {
  *st = 200;
  if (!strcmp(func, "sync_pull_collections")) {
    int p1 = strstr(body_text, "\"p_profile_id\":1") != NULL;
    pthread_mutex_lock(&lock);
    pullingCol = 1;
    pthread_cond_broadcast(&signal_);
    while (holdCol && p1) pthread_cond_wait(&signal_, &lock);
    pthread_mutex_unlock(&lock);
    return strdup(p1 ? "[{\"marca\":\"perfil1\"}]" : "[{\"marca\":\"perfil2\"}]");
  }
  if (!strcmp(func, "sync_pull_home_catalog_settings")) {
    rpcCatHome++;
    // The account keeps one order per profile: 2 has ORDER_A, 1 has ORDER_B.
    return strdup(strstr(body_text, "\"p_profile_id\":2") ? ORDER_A : ORDER_B);
  }
  if (!strcmp(func, "sync_push_provider_credentials")) {
    // Field server response (tapmal5, 1.4.3) for trakt and simkl.
    rpcCredential++;
    *st = 400;
    return strdup("{\"code\":\"22023\",\"message\":\"Unsupported provider credential\"}");
  }
  if (!strcmp(func, "sync_push_addons")) pushAddonsCalled++;
  return strdup("[]");
}
char *session_table(const char *t, const char *q, int *st) {
  (void)q;
  *st = 200;
  if (modeCountAddons && !strcmp(t, "addons")) {
    char *r = malloc(4096);
    int n = 0;
    if (!r) return NULL;
    n += snprintf(r + n, 4096 - n, "[");
    for (int i = 0; i < modeCountAddons; i++)
      n += snprintf(r + n, 4096 - n,
                    "%s{\"url\":\"https://addon-%d.test/manifest.json\",\"enabled\":true}",
                    i ? "," : "", i + 1);
    snprintf(r + n, 4096 - n, "]");
    return r;
  }
  return strdup("[]");
}
int  session_logged_in(void)          { return 1; }
const char *session_user(void)  { return "conta-a"; }
int  cloud_brake_active(void)      { return 0; }
int  cloud_error_missing(const char *c) { (void)c; return 0; }
const char *cloud_trakt_client(void) { return ""; }
void cloud_url_escape(const char *v, char *d, unsigned t) { snprintf(d, t, "%s", v); }

// ------------------------------------------------------------ doubled home
// desc_rebuild_rows is what reorders the home. Keeping the FIRST key of the
// order at the moment of reassembly proves in what order the rows came out.

static int rebuilds;
static char firstInRebuild[200];
void desc_rebuild_rows(void) {
  rebuilds++;
  snprintf(firstInRebuild, sizeof firstInRebuild, "%s", cat_order_key(0));
}
static int repetitions;
void desc_repeat(void) { repetitions++; }
void desc_repeat_addons(void) { repetitions++; }
void desc_redo_resume(void) {}
void desc_forget(void) {}
void desc_tmdb_set(const char *c) { (void)c; }

// ------------------------------------------------------------ o resto, mudo

int  addons_set_list(const AddonRemote *l, int n) {
  if (modeCountAddons == 18) {
    addonsReceived = n;
    lastAddonReceived = n == 18 && strstr(l[17].url, "addon-18.test") != NULL;
  }
  return 0;
}
void addons_mark_da_account(int profile) { (void)profile; }
int addons_profile_da_list(void) { return 0; }
void addons_forget(void) {}
void dropped_forget(void) {}
int  addons_export(AddonRemote *s, int m) {
  if (modeCountAddons == 33 && m > 0) {
    memset(s, 0, sizeof *s);
    snprintf(s[0].url, sizeof s[0].url, "https://addon-1.test");
    s[0].active = 1;
    return 1;
  }
  return 0;
}
void schedule_forget(void) {}
void reminder_forget_all(void) {}
int  settings_apply_blob(const char *j) { (void)j; return 0; }
int  settings_lang_english(void) { return 1; }
void settings_set_hide_not_released(int l) { (void)l; }
int  settings_merge_blob(const char *b, char **s) { (void)b; *s = NULL; return 0; }
void recent_searches_forget(void) {}
void art_pick_forget(void) {}
void art_cache_clear_refs(void) {}
int  cat_erase_cache(void) { return 0; }
static int colOfOther, colOfRight;
int  col_set_json(const char *j) {
  if (j && strstr(j, "perfil1")) colOfOther++;
  if (j && strstr(j, "perfil2")) colOfRight++;
  return 0;
}
int  account_lib_apply_catalog(void) { return 0; }
int  account_lib_apply_watched(void) { return 0; }
void account_lib_forget(void) {}
int  account_lib_read_library(const char *j) { (void)j; return 0; }
int  account_lib_read_watched(const char *j) { (void)j; return 0; }
void account_lib_reconcile(void) {}
void debrid_set_key(const char *s, const char *c) { (void)s; (void)c; }
void debrid_forget(void) {}
void extras_set_key(const char *c) { (void)c; }
void source_pref_forget(void) {}
void home_state_forget(void) {}
void map_forget(void) {}
void prog_forget_all(void) {}
void recommend_forget(void) {}
void saved_forget(void) {}
void stalker_forget(void) {}
int  sync_progress_apply(int *c) { (void)c; return 0; }
int  sync_progress_push(void) { return 0; }
void sync_progress_forget(void) {}
int  sync_progress_pulled(void) { return 0; }
int  sync_progress_pull(void) { return 0; }
int  trakt_active(void) { return 0; }
int  trakt_set(const char *t, const char *c) { (void)t; (void)c; return 0; }
int  trakt_credential_same(const char *t, const char *c) { (void)t; (void)c; return 0; }
void trakt_forget(void) {}
TraState trakt_auth_state(void) { return TRA_ON; }
void watched_ep_forget(void) {}
void xtream_forget(void) {}

// ------------------------------------------------------------ roteiro

static int failures;
static void check(const char *d, int ok) {
  printf("  %-66s %s\n", d, ok ? "ok" : "FALHOU");
  if (!ok) failures++;
}

// The main loop during the profile question: app.c calls sync_step every frame
// in SCREEN_CHOICE_PROFILE too.
static void frames(int n) {
  static unsigned t = 1000;
  while (n-- > 0) { sync_step(t += 16); usleep(2000); }
}
static void untilFinish(void) {
  int i;
  for (i = 0; i < 2000 && sync_state() == SYNC_RUNNING; i++) frames(1);
  frames(3);
}

// argv[1] = profile the person chooses; argv[2] = "segura" to answer with the
// first cycle still in the air, "tarde" to answer after it ends and before
// sync_step collects it; argv[3] = what is expected ("frio" when there is no
// cache: first time for this profile on this TV).
int main(int argc, char **argv) {
  int target = argc > 1 ? atoi(argv[1]) : 2;
  int holds = argc > 2 && !strcmp(argv[2], "segura");
  // "tarde": the interrupted thread HAS ALREADY ended, but sync_step has not
  // seen it yet — the answer falls in the same frame, between the end of the
  // thread and the next step.
  int late = argc > 2 && !strcmp(argv[2], "tarde");
  int cold = argc > 3 && !strcmp(argv[3], "frio");
  const char *expected = target == 2 ? "xperience_movie_foryou" : "cinemeta_series_top";
  int remBefore, rpcBefore;

  setvbuf(stdout, NULL, _IOLBF, 0);
  if (argc > 1 && !strcmp(argv[1], "credencial")) {
    // The server refuses the credential: the first attempt goes out, the following
    // ones (token renewal, next cycle) do not ask again.
    int a, b, c;
    printf("-- session: server refuses trakt/simkl credential\n");
    a = sync_push_credential("trakt", "{\"access_token\":\"x\"}");
    b = sync_push_credential("trakt", "{\"access_token\":\"y\"}");
    c = sync_push_credential("simkl", "{\"access_token\":\"z\"}");
    if (a != -1 || b != -1 || c != -1 || rpcCredential != 2) {
      printf("  FAILED: returns %d %d %d, %d RPCs (expected -1 -1 -1, 2)\n", a, b, c, rpcCredential);
      return 1;
    }
    printf("  refused credential asked once per provider\n");
    return 0;
  }
  if (argc > 1 && !strcmp(argv[1], "addons18")) {
    printf("-- session: the collection's source is the 18th addon\n");
    modeCountAddons = 18;
    choose(1);
    sync_start();
    untilFinish();
    check("sync entrega os 18 addons", addonsReceived == 18);
    check("last account addon arrives whole", lastAddonReceived);
    printf("%s\n", failures ? "FALHOU" : "PASSOU");
    return failures ? 1 : 0;
  }
  if (argc > 1 && !strcmp(argv[1], "addons33")) {
    printf("-- session: a list bigger than the limit can't be sent partially\n");
    modeCountAddons = 33;
    choose(1);
    sync_dirty_addons();
    sync_start();
    untilFinish();
    check("push parcial bloqueado", pushAddonsCalled == 0);
    printf("%s\n", failures ? "FALHOU" : "PASSOU");
    return failures ? 1 : 0;
  }
  if (argc > 1 && !strcmp(argv[1], "troca")) {
    // Profile 1 already chosen; the person goes back to 2 with 1's cycle in the air.
    // Nothing from 1's cycle may be applied to 2 (owner's C9, 24/09: collections,
    // library, Trakt and 103 progress rows of 1 inside 2).
    printf("-- session: on profile 1, switches to 2 with profile 1's cycle in the air\n");
    choose(1);
    holdCol = 1;
    sync_start();
    pthread_mutex_lock(&lock);
    while (!pullingCol) pthread_cond_wait(&signal_, &lock);
    pthread_mutex_unlock(&lock);
    choose(2);
    sync_start();                    // app.c, pick branch: live thread
    pthread_mutex_lock(&lock);
    holdCol = 0;
    pthread_cond_broadcast(&signal_);
    pthread_mutex_unlock(&lock);
    untilFinish();
    untilFinish();
    check("profile 1's collections not applied to 2", colOfOther == 0);
    check("profile 2's cycle ran and applied its own", colOfRight > 0);
    check("final order is profile 2's", !strcmp(cat_order_key(0), "xperience_movie_foryou"));
    printf("%s\n", failures ? "FALHOU" : "PASSOU");
    return failures ? 1 : 0;
  }
  loadActive();                     // main.c: profiles_load_active()
  printf("-- session: saved=%d, picks=%d%s%s\n", active, target,
         holds ? ", answers with the 1st cycle in the air" :
         late ? ", answers before sync_step sees the thread finish" : "",
         cold ? ", no cache" : "");
  hold = holds;
  sync_start();                      // app_start, with a saved session
  if (holds) waitPulling();
  else if (late) { int i; for (i = 0; i < 2000 && sync_state() == SYNC_RUNNING; i++) usleep(1000); }
  else { untilFinish(); frames(2); }  // "[sync] cycle interrupted: "

  choose(target);                      // profile_picker_done()
  sync_start();                      // app.c, pick branch

  if (!cold) {
    // BEFORE any network response for the chosen profile.
    check("the chosen profile's order already in memory before the network",
            rpcCatHome == 0 && !strcmp(cat_order_key(0), expected));
    check("home rebuilt in that order before the network",
            rebuilds > 0 && !strcmp(firstInRebuild, expected));
  }
  remBefore = rebuilds;
  rpcBefore = rpcCatHome;
  if (holds) release();
  untilFinish();
  // The interrupted cycle cannot swallow the chosen profile's cycle: if the
  // thread was still alive when the person answered, the full cycle has to
  // start when it ends, and not five minutes later (sync_periodic). It is
  // sync_step that starts it, so the loop has to turn once more.
  frames(3);
  untilFinish();
  check("the chosen profile's full cycle ran", rpcCatHome > rpcBefore);
  check("final order is the account's", !strcmp(cat_order_key(0), expected));
  if (cold)
    check("no cache: the account reply rebuilds home", rebuilds > remBefore);
  else
    check("same order in the account reply: no extra rebuild",
            rebuilds == remBefore);
  printf("%s\n", failures ? "FALHOU" : "PASSOU");
  return failures ? 1 : 0;
}
