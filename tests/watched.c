// "Mark as watched" for the three destinations (watched.c), against a FAKE network.
//
// The owner's request: "mark as watched has to work both on nuvio and on
// simkl ... and I have to be able to mark watched all season straight from the
// season button" (issue #108). Four questions, in the order of the request:
//   (a) without Trakt, the gesture saves locally and builds the Nuvio account body;
//   (b) with Simkl, the body and the /sync/history route are the official doc's;
//   (c) the whole season is ONE request per destination, with all episodes;
//   (d) with Trakt on, the Trakt request is the same as before, byte for byte.
//
// The REAL modules go in: watched.c, simkl.c, sync_progress.c (+progress.c),
// trakt.c, watched_ep.c, js.c and jsw.c. Only the edge is stubbed: network,
// session, token, cloud, catalog. STDOUT IS CAPTURED and checked at the end:
// no token may appear in what the modules print. The test's progress goes to stderr.
#include "../src/watched.h"
#include "../src/watched_ep.h"
#include "../src/simkl.h"
#include "../src/trakt.h"
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define TK_SIMKL "TOKEN-SIMKL-SEGREDO-108"
#define TK_TRAKT "TOKEN-TRAKT-SEGREDO-108"
#define OK(s) fprintf(stderr, "ok  %s\n", s)

// ---------------------------------------------------------------- stubs
static const char *tokenSimkl = "";
static int logged_in = 1;
const char *simkl_auth_token(void) { return tokenSimkl; }
const char *cloud_simkl_client(void) { return "cid-teste"; }
const char *cloud_simkl_app(void) { return "nuvio"; }
const char *cloud_trakt_client(void) { return "cli-trakt"; }
void cloud_url_escape(const char *v, char *dst, unsigned size) { snprintf(dst, size, "%s", v); }
const char *i18n(const char *s) { return s; }
int session_logged_in(void) { return logged_in; }
int profiles_active(void) { return 2; }
const char *data_client_id(void) { return "cliente-teste"; }
char *data_read(const char *n) { (void)n; return NULL; }
int data_write(const char *n, const char *c) { (void)n; (void)c; return 1; }
int data_erase(const char *n) { (void)n; return 1; }
int cat_index_by_imdb(const char *imdb) { (void)imdb; return -1; }
void cat_apply_progress(int i, double p, double d, int t, int e) { (void)i; (void)p; (void)d; (void)t; (void)e; }
void cat_history_set_id(const char *i, const char *t, int v) { (void)i; (void)t; (void)v; }
const char *cat_kind_by_imdb(const char *imdb) { (void)imdb; return "series"; }
int settings_tmdb_cw(void) { return 0; }
const char *desc_key_tmdb(void) { return ""; }
const char *desc_tmdb_lang(void) { return "pt-BR"; }
void net_notify_401(void (*f)(const char *url)) { (void)f; }

// ---------------------------------------------------------------- fake network
// One record per request. Only POST matters here; GET/DELETE count as "other"
// and the test requires zero of them.
#define MAXP 16
static struct { char url[400], body_text[8192]; } post[MAXP];
static int nPost, nOther, bearerSimkl, bearerTrakt;
static const char *replySimkl = "{\"added\":{\"episodes\":3},\"not_found\":{\"movies\":[],\"shows\":[]}}";

char *net_post_st(const char *url, int s, const char *const *cab, const char *body_text, int *st) {
  int k;
  (void)s;
  assert(nPost < MAXP);
  snprintf(post[nPost].url, sizeof post[nPost].url, "%s", url);
  snprintf(post[nPost].body_text, sizeof post[nPost].body_text, "%s", body_text ? body_text : "");
  nPost++;
  for (k = 0; cab && cab[k]; k++) {
    if (!strcmp(cab[k], "Authorization: Bearer " TK_SIMKL)) bearerSimkl++;
    if (!strcmp(cab[k], "Authorization: Bearer " TK_TRAKT)) bearerTrakt++;
  }
  *st = 201;
  return strdup(strstr(url, "api.simkl.com") ? replySimkl : "{}");
}
char *net_post(const char *u, int s, const char *const *c, const char *b) { int st; return net_post_st(u, s, c, b, &st); }
char *net_erase(const char *u, int s, const char *const *c, int *st) { (void)u; (void)s; (void)c; nOther++; *st = 204; return strdup(""); }
char *net_download_st(const char *u, int s, const char *const *c, int *st) { (void)u; (void)s; (void)c; nOther++; *st = 200; return strdup("[]"); }
char *net_download_with(const char *u, int s, const char *const *c) { (void)u; (void)s; (void)c; nOther++; return strdup("[]"); }
char *net_download(const char *u, int s) { (void)u; (void)s; nOther++; return strdup("[]"); }

static struct { char fn[64], body_text[8192]; } rpc[MAXP];
static int nRpc;
char *session_rpc(const char *func, const char *body_text, int *status) {
  assert(nRpc < MAXP);
  snprintf(rpc[nRpc].fn, sizeof rpc[nRpc].fn, "%s", func);
  snprintf(rpc[nRpc].body_text, sizeof rpc[nRpc].body_text, "%s", body_text);
  nRpc++;
  if (status) *status = 200;
  return strdup("null");
}

static void reset(void) { nPost = nOther = nRpc = 0; }
static int account(const char *s, const char *sub) {
  int k = 0; for (s = strstr(s, sub); s; s = strstr(s + 1, sub)) k++; return k;
}

// sync_progress.c refreshes the catalog after applying progress; no catalog here.
void cat_reapply_progress(void) {}

int main(void) {
  static char out2[1 << 16];
  char tmpl[] = "/tmp/nuvio-visto-XXXXXX";
  int fd = mkstemp(tmpl), saved = dup(1);
  WatchedPair three[3] = { {1, 1}, {1, 2}, {1, 3} };
  assert(fd >= 0);
  fflush(stdout);
  dup2(fd, 1);

  // ---------- (a) no Trakt, no Simkl, account logged in
  assert(watched_dests() == WATCHED_ACCOUNT);
  reset();
  assert(watched_ep_mark_batch("tt0903747", three, 3, 1) == 3);
  assert(watched_ep_state("tt0903747", 1, 2) == 1);
  assert(watched_episodes_already("tt0903747", "series", three, 3, 1, watched_dests()));
  assert(nPost == 0 && nOther == 0 && nRpc == 1);
  assert(!strcmp(rpc[0].fn, "sync_push_watched_items"));
  assert(strstr(rpc[0].body_text, "\"p_profile_id\":2"));
  assert(strstr(rpc[0].body_text, "\"p_items\":["));
  assert(account(rpc[0].body_text, "\"content_id\":\"tt0903747\"") == 3);
  assert(strstr(rpc[0].body_text, "\"season\":1,\"episode\":3"));
  assert(strstr(rpc[0].body_text, "\"content_type\":\"series\""));
  OK("(a) no Trakt: local marked and batch on the account (sync_push_watched_items, p_profile_id)");

  reset();
  assert(watched_episodes_already("tt0903747", "series", three, 1, 0, watched_dests()));
  assert(nRpc == 1 && !strcmp(rpc[0].fn, "sync_delete_watched_items"));
  assert(strstr(rpc[0].body_text, "\"p_keys\":[{\"content_id\":\"tt0903747\",\"season\":1,\"episode\":1}]"));
  OK("(a) unmarking goes through sync_delete_watched_items with KEYS");

  reset();
  assert(watched_title_already("tt1375666", "movie", NULL, 0, 1, watched_dests()));
  assert(nRpc == 1 && !strcmp(rpc[0].fn, "sync_push_watched_items"));
  assert(strstr(rpc[0].body_text, "\"content_id\":\"tt1375666\",\"content_type\":\"movie\""));
  assert(strstr(rpc[0].body_text, "\"season\":null,\"episode\":null"));
  reset();
  assert(watched_title_already("tt1375666", "movie", NULL, 0, 0, watched_dests()));
  assert(!strcmp(rpc[0].fn, "sync_delete_watched_items"));
  assert(strstr(rpc[0].body_text, "\"p_keys\":[{\"content_id\":\"tt1375666\"}]"));
  OK("(a) whole movie on the account: null season/episode in the push, only content_id in the delete");

  // The season batch without Trakt: the map only knows S1E1..3 (marked above);
  // the catalog lists S1E1..S1E10 and S2E1; the schedule says S1E9 isn't out yet.
  { WatchedPair cat[11], batch[64]; int i, n;
    for (i = 0; i < 10; i++) { cat[i].season = 1; cat[i].episode2 = (short)(i + 1); }
    cat[10].season = 2; cat[10].episode2 = 1;
    n = watched_ep_batch("tt0903747", 0, 1, 0, cat, 11, 1, 9, batch, 64);
    assert(n == 8);
    for (i = 0; i < n; i++) assert(batch[i].season == 1 && batch[i].episode2 <= 8);
    assert(watched_ep_batch("tt0903747", 0, 1, 0, cat, 11, 0, 0, NULL, 0) == 10);
    // Empty map (series never watched) and NO catalog: nothing, as before.
    assert(watched_ep_batch("tt9999999", 0, 1, 0, NULL, 0, 0, 0, NULL, 0) == 0);
    OK("(a) season without Trakt leaves catalog+map, without repeating and without what didn't air"); }

  // ---------- (b) Simkl vinculado
  tokenSimkl = TK_SIMKL;
  assert(watched_dests() == (WATCHED_SIMKL | WATCHED_ACCOUNT));
  reset();
  assert(watched_episodes_already("tt0903747", "series", three, 3, 1, WATCHED_SIMKL));
  assert(nPost == 1 && nRpc == 0);
  assert(!strncmp(post[0].url, "https://api.simkl.com/sync/history?client_id=cid-teste&app-name=nuvio&app-version=", 82));
  assert(!strcmp(post[0].body_text,
    "{\"shows\":[{\"ids\":{\"imdb\":\"tt0903747\"},\"seasons\":[{\"number\":1,"
    "\"episodes\":[{\"number\":1},{\"number\":2},{\"number\":3}]}]}]}"));
  reset();
  assert(watched_episodes_already("tt0903747", "series", three, 3, 0, WATCHED_SIMKL));
  assert(strstr(post[0].url, "/sync/history/remove?"));
  OK("(b) Simkl: POST /sync/history e /sync/history/remove, shows[{ids,seasons[{episodes}]}]");

  { char c[400];
    assert(simkl_body_history_title(c, sizeof c, "tt1375666", "movie", NULL, 0, 1));
    assert(!strcmp(c, "{\"movies\":[{\"ids\":{\"imdb\":\"tt1375666\"}}]}"));
    assert(simkl_body_history_title(c, sizeof c, "tt0903747", "series", NULL, 0, 1));
    assert(!strcmp(c, "{\"shows\":[{\"ids\":{\"imdb\":\"tt0903747\"}}]}"));
    // Unmarking a series without seasons would erase the series from the library: refuse.
    assert(!simkl_body_history_title(c, sizeof c, "tt0903747", "series", NULL, 0, 0));
    { int t[2] = { 1, 2 };
      assert(simkl_body_history_title(c, sizeof c, "tt0903747", "series", t, 2, 0));
      assert(!strcmp(c, "{\"shows\":[{\"ids\":{\"imdb\":\"tt0903747\"},\"seasons\":[{\"number\":1},{\"number\":2}]}]}")); }
    assert(!simkl_body_history_eps(c, sizeof c, "123", three, 3));
    reset();
    assert(!watched_title_already("tt0903747", "series", NULL, 0, 0, WATCHED_SIMKL));
    assert(nPost == 0);
    OK("(b) title on Simkl: movies/shows only with ids; unmarking a series requires seasons"); }

  // not_found with ids: 201 is not success (the doc says to look at not_found).
  replySimkl = "{\"added\":{},\"not_found\":{\"movies\":[],\"shows\":[{\"ids\":{\"imdb\":\"tt0903747\"}}]}}";
  reset();
  assert(!simkl_episodes_mark("tt0903747", three, 3, 1));
  replySimkl = "{\"added\":{\"episodes\":3},\"not_found\":{\"movies\":[],\"shows\":[]}}";
  OK("(b) 201 with not_found filled counts as a failure");

  // ---------- (c) whole season with the three destinations: ONE request each
  assert(trakt_set(TK_TRAKT, "cli-trakt"));
  assert(watched_dests() == (WATCHED_TRAKT | WATCHED_SIMKL | WATCHED_ACCOUNT));
  { WatchedPair temp[12]; int i; char ep[32];
    for (i = 0; i < 12; i++) { temp[i].season = 2; temp[i].episode2 = (short)(i + 1); }
    reset();
    assert(watched_episodes_already("tt0903747", "series", temp, 12, 1, watched_dests()));
    assert(nPost == 2 && nRpc == 1 && nOther == 0);
    assert(strstr(post[0].url, "https://api.trakt.tv/sync/history") == post[0].url);
    assert(strstr(post[1].url, "https://api.simkl.com/sync/history?") == post[1].url);
    for (i = 1; i <= 12; i++) {
      snprintf(ep, sizeof ep, "{\"number\":%d}", i);
      assert(strstr(post[0].body_text, ep) && strstr(post[1].body_text, ep));
    }
    assert(account(post[0].body_text, "\"number\":2,\"episodes\"") == 1);
    assert(account(post[1].body_text, "\"number\":2,\"episodes\"") == 1);
    assert(account(rpc[0].body_text, "\"season\":2,\"episode\"") == 12);
    OK("(c) season of 12: 1 POST to Trakt, 1 to Simkl, 1 RPC to the account, all with the 12"); }

  // ---------- (d) Trakt path: same URL and same body as 226af57
  { WatchedPair crosses[3] = { {2, 5}, {1, 9}, {2, 6} };
    reset();
    assert(watched_episodes_already("tt0903747", "series", crosses, 3, 1, WATCHED_TRAKT));
    assert(nPost == 1 && nRpc == 0);
    assert(!strcmp(post[0].url, "https://api.trakt.tv/sync/history"));
    assert(!strcmp(post[0].body_text,
      "{\"shows\":[{\"ids\":{\"imdb\":\"tt0903747\"},\"seasons\":["
      "{\"number\":2,\"episodes\":[{\"number\":5},{\"number\":6}]},"
      "{\"number\":1,\"episodes\":[{\"number\":9}]}]}]}"));
    reset();
    assert(watched_episodes_already("tt0903747:2:5", "series", crosses, 1, 0, WATCHED_TRAKT));
    assert(!strcmp(post[0].url, "https://api.trakt.tv/sync/history/remove"));
    // watched_title NEVER talks to Trakt: the title goes through
    // trakt_watched_kind, untouched, with the state ctxmenu expects.
    reset();
    assert(watched_title_already("tt1375666", "movie", NULL, 0, 1, WATCHED_TRAKT));
    assert(nPost == 0 && nRpc == 0);
    OK("(d) Trakt linked: /sync/history with the old body; title stays out of here"); }

  assert(bearerSimkl > 0 && bearerTrakt > 0);   // the tokens are gone, in the header

  fflush(stdout);
  dup2(saved, 1);
  { ssize_t r; lseek(fd, 0, SEEK_SET); r = read(fd, out2, sizeof out2 - 1);
    out2[r > 0 ? r : 0] = 0; }
  close(fd); unlink(tmpl);
  assert(!strstr(out2, TK_SIMKL) && !strstr(out2, TK_TRAKT));
  assert(strstr(out2, "[simkl] history add 3 eps of tt0903747 -> ok"));
  OK("no token on the modules' stdout");
  fprintf(stderr, "visto: tudo ok\n");
  return 0;
}
