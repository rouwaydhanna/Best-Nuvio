// THE PLACE OF A FILM REACHES TRAKT, also when the first try fails.
//
// It was sent once and nobody looked at the answer: with the token expired, no network or
// Trakt down, this TV said "2h 6m left" and Trakt knew nothing (2026-12-30).
#include "../src/trakt.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static char sent[2048], url[128], body[512];
static int posts, answer = 201, profile = 1;
static void (*on401)(const char *url);
char *net_post_st(const char *u, int s, const char *const *c, const char *b, int *st) {
  (void)s;
  size_t n = strlen(sent);
  assert(c[0] && strstr(c[0], "Bearer "));
  snprintf(url, sizeof url, "%s", u); snprintf(body, sizeof body, "%s", b);
  snprintf(sent + n, sizeof sent - n, "%s %s\n", strrchr(u, '/') + 1, b);
  posts++; *st = answer;
  if (answer == 401 && on401) on401(u);
  return answer ? strdup("{}") : NULL;
}
char *net_post(const char *u, int s, const char *const *c, const char *b) { int st; return net_post_st(u, s, c, b, &st); }
char *net_download_with(const char *u, int s, const char *const *c) { (void)u; (void)s; (void)c; return strdup("[]"); }
char *net_erase(const char *u, int s, const char *const *c, int *st) { (void)u; (void)s; (void)c; *st = 204; return strdup(""); }
void net_notify_401(void (*f)(const char *url)) { on401 = f; }
const char *cloud_trakt_client(void) { return "client"; }
const char *cloud_simkl_client(void) { return ""; }
const char *cloud_simkl_app(void) { return ""; }
void cloud_url_escape(const char *v, char *dst, unsigned size) { snprintf(dst, size, "%s", v); }
const char *i18n(const char *s) { return s; }
int profiles_active(void) { return profile; }
const char *cat_kind_by_imdb(const char *imdb) { (void)imdb; return "movie"; }
void cat_history_set_id(const char *i, const char *t, int v) { (void)i; (void)t; (void)v; }
const char *desc_key_tmdb(void) { return ""; }
const char *desc_tmdb_lang(void) { return "en-US"; }
static char *disk;
char *data_read(const char *n) { return disk && !strcmp(n, "trakt-pending.txt") ? strdup(disk) : NULL; }
int data_write(const char *n, const char *c) { if (!strcmp(n, "trakt-pending.txt")) { free(disk); disk = strdup(c); } return 1; }
int data_erase(const char *n) { if (!strcmp(n, "trakt-pending.txt")) { free(disk); disk = NULL; } return 1; }

static void clean(void) { sent[0] = 0; posts = 0; }
static void mark(const char *id, double pos, double dur) { clean(); trakt_mark(id, pos, dur); trakt_mark_wait(3000); }
static void pump(long later) { clean(); trakt_mark_pump((long)time(NULL) + later); trakt_mark_wait(3000); }

int main(void) {
  // Left behind by the last run: one of today, one of five days ago, one of another profile.
  char left[400];
  long now = (long)time(NULL);
  snprintf(left, sizeof left, "1\ttt0000007\t600.0\t6000.0\t%ld\n1\ttt0000008\t600.0\t6000.0\t%ld\n2\ttt0000009:1:2\t600.0\t6000.0\t%ld\nbroken\n",
           now - 3600, now - 5 * 86400, now - 60);
  disk = strdup(left);

  trakt_mark("tt1", 10, 100); trakt_mark_pump(now);
  assert(!posts);                                  // not linked: nothing goes, the file stays
  trakt_set("token", "client");
  pump(0);
  assert(posts == 1 && strstr(sent, "tt0000007") && disk && !strstr(disk, "tt0000008") && strstr(disk, "tt0000009"));
  profile = 2; pump(0);
  assert(posts == 1 && strstr(body, "\"season\":1,\"number\":2") && !disk);
  profile = 1; pump(0); assert(!posts);
  puts("ok what the last run left behind goes at the next start, with its own profile, two days at most");

  mark("tt15239678", 2400, 9960);                  // Dune: Part Two, 2h 6m left
  assert(posts == 1 && strstr(url, "/scrobble/pause") && strstr(body, "{\"movie\":{\"ids\":{\"imdb\":\"tt15239678\"}},\"progress\":24.10}") && !disk);
  mark("tt1", 850, 1000); assert(strstr(url, "/scrobble/pause"));     // stop would call it watched
  mark("tt1", 1000, 1000); assert(strstr(url, "/scrobble/stop") && strstr(body, "100.00"));
  mark("tmdb:693134", 100, 1000); assert(strstr(body, "{\"tmdb\":693134}"));
  puts("ok the place goes as paused, and only a finished film as watched");

  // No network, then Trakt down, then back: the newest place, once.
  answer = 0; mark("tt2", 100, 1000);
  assert(posts == 1 && disk && strstr(disk, "tt2"));
  pump(1); assert(!posts);                         // not every frame
  answer = 503; pump(20); assert(posts == 1 && disk);
  pump(20); assert(!posts);                        // it waits longer each time
  mark("tt2", 300, 1000); assert(posts == 1 && disk && !strstr(disk, "\t100.0\t"));
  answer = 201; pump(3600); assert(posts == 1 && strstr(body, "30.00") && !disk);
  pump(7200); assert(!posts);
  puts("ok no network or Trakt down: it goes again, later each time, the newest place only");

  // The token expired: nothing goes until the renewed one comes, and then at once.
  answer = 401; mark("tt3", 100, 1000); assert(posts == 1 && disk && trakt_refused());
  answer = 201; pump(3600); assert(!posts);
  trakt_set("renewed", "client"); pump(0); assert(posts == 1 && strstr(body, "tt3") && !disk);
  puts("ok an expired token: it goes as soon as the new one is there");

  for (int k = 0; k < 3; k++) {
    answer = (int[]){ 404, 409, 422 }[k];
    mark("tt4", 100, 1000); assert(posts == 1 && !disk); pump(3600); assert(!posts);
  }
  puts("ok a last word from Trakt is not asked again");

  answer = 0; mark("tt5:1:2", 100, 1000); mark("tt55", 100, 1000); assert(strstr(disk, "tt5:1:2"));
  trakt_playback_clear("tt5"); assert(disk && !strstr(disk, "tt5:1:2") && strstr(disk, "tt55"));
  trakt_playback_remove("tt55"); assert(!disk);
  answer = 201; pump(3600); assert(!posts);
  puts("ok taken out of Continue Watching: its waiting place goes too");
  return 0;
}
