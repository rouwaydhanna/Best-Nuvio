#define _POSIX_C_SOURCE 200809L
#include "home_state.h"
#include "settings.h"
#include "session.h"
#include "profiles.h"
#include "rows.h"
#include "collections.h"
#include "cat_order.h"
#include "data.h"
#include "addons.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <limits.h>
#include <sys/wait.h>

static const char *owner = "owner-A";
static int profile = 1, config = 1;
const char *session_user(void) { return owner; }
int profiles_active(void) { return profile; }
int settings_lang_english(void) { return 0; }
int settings_cw_on(void) { return 1; }
int settings_cw_style(void) { return 0; }
int settings_posters_landscape(void) { return 0; }
int settings_labels_poster(void) { return 1; }
int settings_hero_source(void) { return config; }
const char *row_hero_source(void) { return "auto"; }
int row_limit(void) { return 20; }
int row_n(void) { return 0; }
const char *row_key(int i) { (void)i; return ""; }
int row_line_hidden(int i) { (void)i; return 0; }
int row_line_kind(int i) { (void)i; return 0; }
int row_line_size(int i) { (void)i; return 0; }
int cat_order_hidden(const char *k, const char *t) { (void)k; (void)t; return 0; }
int cat_order_has_order(void) { return 0; }
int cat_order_n(void) { return 0; }
const char *cat_order_key(int i) { (void)i; return ""; }
int cat_order_has_hide_not_released(void) { return 0; }
int cat_order_hide_not_released(void) { return 0; }
int cat_order_has_hide_underline(void) { return 0; }
int cat_order_hide_underline(void) { return 0; }
int col_n(void) { return 0; }
const ColFolder *col_folder(int i) { (void)i; return NULL; }
int addons_n(void) { return 0; }
const char *addons_base(int i) { (void)i; return ""; }
int addons_has_catalog(int i) { (void)i; return 0; }
int addons_active(int i) { (void)i; return 1; }
int row_has_order(void) { return 0; }

const char *data_dir(void) { return getenv("HOMEESTADO_TEST_DIR"); }
char *data_path(char *dst, unsigned size, const char *name_str) {
  snprintf(dst, size, "%s/%s", data_dir(), name_str); return dst;
}
int data_write(const char *name_str, const char *content) {
  char path[PATH_MAX]; FILE *f;
  data_path(path, sizeof path, name_str); f = fopen(path, "wb");
  if (!f) return 0;
  size_t n = strlen(content); int ok = fwrite(content, 1, n, f) == n;
  return fclose(f) == 0 && ok;
}
char *data_read(const char *name_str) {
  char path[PATH_MAX]; FILE *f; long n; char *p;
  data_path(path, sizeof path, name_str); f = fopen(path, "rb"); if (!f) return NULL;
  fseek(f, 0, SEEK_END); n = ftell(f); rewind(f); p = malloc((size_t)n + 1);
  if (!p) { fclose(f); return NULL; }
  if (fread(p, 1, (size_t)n, f) != (size_t)n) { free(p); fclose(f); return NULL; }
  p[n] = 0; fclose(f); return p;
}
int data_erase(const char *name_str) { char path[PATH_MAX]; data_path(path, sizeof path, name_str); return unlink(path) == 0; }

static void expect(int yes, const char *what) { if (!yes) { fprintf(stderr, "FAIL: %s\n", what); exit(1); } }
static void saveRows(const char *a, const char *b) {
  CatRow rows[2] = {0};
  snprintf(rows[0].key2, sizeof rows[0].key2, "%s", a);
  snprintf(rows[1].key2, sizeof rows[1].key2, "%s", b);
  home_state_save(rows, 2);
}
static int child(const char *mode) {
  home_state_start();
  if (!strcmp(mode, "read-A")) {
    expect(home_state_context_valid(), "restart loads valid persisted snapshot");
    expect(home_state_has_row("row-a") && home_state_has_row("row-b"), "restart restores exact rows");
    expect(!home_state_has_row("row-owner-b"), "owner A snapshot stays private");
  } else if (!strcmp(mode, "read-B")) {
    expect(home_state_context_valid(), "owner B snapshot is independently valid");
    expect(home_state_has_row("row-owner-b"), "owner B gets its own snapshot");
    expect(!home_state_has_row("row-a"), "owner B never sees owner A rows");
  } else if (!strcmp(mode, "config-invalid")) {
    expect(!home_state_context_valid(), "changed explicit config invalidates stale structure");
  } else if (!strcmp(mode, "read-profile-2")) {
    expect(home_state_context_valid() && home_state_has_row("row-profile-2"),
           "profile 2 restores its own snapshot");
    expect(!home_state_has_row("row-a"), "profile 2 does not inherit profile 1 rows");
  } else return 2;
  return 0;
}
static void restart(const char *self, const char *mode, const char *newOwner,
                    const char *newConfig, const char *newProfile) {
  pid_t pid = fork(); int status;
  if (pid == 0) {
    if (newOwner) setenv("HOMEESTADO_TEST_OWNER", newOwner, 1);
    if (newConfig) setenv("HOMEESTADO_TEST_CONFIG", newConfig, 1);
    if (newProfile) setenv("HOMEESTADO_TEST_PROFILE", newProfile, 1);
    execl(self, self, mode, (char *)NULL); _exit(127);
  }
  expect(pid > 0 && waitpid(pid, &status, 0) == pid, "child process restarted");
  expect(WIFEXITED(status) && WEXITSTATUS(status) == 0, mode);
}
int main(int argc, char **argv) {
  char dir[128];
  if (argc > 1) {
    owner = getenv("HOMEESTADO_TEST_OWNER") ? getenv("HOMEESTADO_TEST_OWNER") : "owner-A";
    profile = getenv("HOMEESTADO_TEST_PROFILE") ? atoi(getenv("HOMEESTADO_TEST_PROFILE")) : 1;
    config = getenv("HOMEESTADO_TEST_CONFIG") ? atoi(getenv("HOMEESTADO_TEST_CONFIG")) : 1;
    return child(argv[1]);
  }
  snprintf(dir, sizeof dir, "/tmp/nuvio-homeestado-%ld", (long)getpid());
  expect(mkdir(dir, 0700) == 0, "create isolated storage");
  setenv("HOMEESTADO_TEST_DIR", dir, 1); owner = "owner-A"; config = 1;
  home_state_start(); expect(!home_state_context_valid(), "first start has no stale rows");
  saveRows("row-a", "row-b");
  expect(home_state_context_valid() && home_state_amount_rows() == 2, "publish complete snapshot");
  restart(argv[0], "read-A", NULL, NULL, NULL);

  unsigned staleGeneration = home_state_gen();
  owner = "owner-B"; home_state_gen();
  expect(!home_state_context_valid(), "owner switch clears in-memory snapshot");
  CatRow stale[1] = {0}; snprintf(stale[0].key2, sizeof stale[0].key2, "stale-A");
  expect(!home_state_save_if_gen(stale, 1, staleGeneration),
         "late publisher cannot persist after an owner switch");
  saveRows("row-owner-b", "row-owner-b");
  restart(argv[0], "read-B", "owner-B", NULL, NULL);
  restart(argv[0], "read-A", "owner-A", NULL, NULL);

  owner = "owner-A"; home_state_gen();
  profile = 2; home_state_gen();
  expect(!home_state_context_valid(), "profile switch clears in-memory snapshot");
  saveRows("row-profile-2", "row-profile-2");
  restart(argv[0], "read-profile-2", "owner-A", NULL, "2");
  profile = 1; home_state_gen();
  expect(!home_state_context_valid(),
         "runtime switch does not treat saved profile 1 structure as live catalog identity");
  profile = 2; home_state_gen();
  expect(!home_state_context_valid(),
         "existing destination snapshot cannot authorize previous profile live catalog");
  restart(argv[0], "read-profile-2", "owner-A", NULL, "2");
  profile = 1; home_state_gen();
  restart(argv[0], "read-A", "owner-A", NULL, "1");

  config = 2; home_state_gen();
  expect(!home_state_context_valid(), "explicit configuration change invalidates old snapshot");
  restart(argv[0], "config-invalid", "owner-A", "2", NULL);
  printf("homeestado: process restart, explicit config invalidation, and owner isolation passed\n");
  return 0;
}
