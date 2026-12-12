// Simkl as the source of "Continuar assistindo" and destination of the "+"
// (issue #110), against a FAKE network that answers in the format of the
// official documentation (api.simkl.org / simkl.docs.apiary.io). No SDL, no
// network.
//
// The fake network DISPATCHES BY ROUTE and counts each one: it is what proves
// that resuming does not download all-items when /sync/activities did not change
// (the doc threatens to suspend the client_id of whoever does that on a timer),
// and that the "-" outside the known Plan to Watch sends NOTHING —
// /sync/history/remove would erase the title's history.
//
// STDOUT IS CAPTURED and checked at the end: the token must not appear in what
// the module prints. The test's own progress goes to stderr.
#include "../src/simkl.h"
#include "../src/settings.h"
#include "../src/net.h"
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define TOKEN "TOKEN-SIMKL-SEGREDO-110"
#define OK(s) fprintf(stderr, "ok  %s\n", s)

// THE STORED INDICES do not change meaning. The ajustes.txt of whoever already
// uses the app has "cwFonteLocal 2" (Trakt) and "salvosDestino 1" (Trakt); the
// new value can only have been added at the end. The label of each index is
// checked in the .sh, against V_CW_SOURCE and V_SAVED in settings.c.
_Static_assert(AJ_CWF_BOTH == 0 && AJ_CWF_ACCOUNT == 1 && AJ_CWF_TRAKT == 2 &&
               AJ_CWF_SIMKL == 3, "indices de cwFonteLocal mudaram de sentido");
_Static_assert(AJ_SAVED_LOCAL == 0 && AJ_SAVED_TRAKT == 1 && AJ_SAVED_SIMKL == 2,
               "indices de salvosDestino mudaram de sentido");

// ---------------------------------------------------------------- stubs

static const char *tokenCurrent = "";
const char *simkl_auth_token(void) { return tokenCurrent; }
const char *cloud_simkl_client(void) { return "cid-teste"; }
const char *cloud_simkl_app(void) { return "nuvio"; }
void cloud_url_escape(const char *v, char *dst, unsigned size) { snprintf(dst, size, "%s", v); }
const char *i18n(const char *s) { return s; }
// The real decoration goes to Cinemeta; here it returns the batch as it came.
int trakt_decorate_batch(CatItem *out2, int n) { (void)out2; return n; }

// ---------------------------------------------------------------- rede falsa

// /sync/playback response copied from the doc's example, plus an anime with
// TVDB numbering, an anime with ONLY AniDB (must be left out) and an item
// without imdb.
static const char *PLAYBACK =
  "[{\"id\":123,\"progress\":45.5,\"paused_at\":\"2024-01-15T10:30:00.000Z\","
  "\"type\":\"episode\",\"episode\":{\"season\":1,\"episode\":5,\"title\":\"Episode 5\","
  "\"tvdb_season\":1,\"tvdb_number\":5},\"show\":{\"title\":\"Breaking Bad\",\"year\":2008,"
  "\"ids\":{\"simkl\":12345,\"slug\":\"breaking-bad\",\"tmdb\":1429,\"imdb\":\"tt0903747\"}}},"
  "{\"id\":124,\"progress\":75,\"paused_at\":\"2024-01-15T11:15:00.000Z\",\"type\":\"movie\","
  "\"movie\":{\"title\":\"Inception\",\"year\":2010,\"ids\":{\"simkl\":67890,"
  "\"slug\":\"inception\",\"tmdb\":\"27205\",\"imdb\":\"tt1375666\"}}},"
  "{\"id\":125,\"progress\":30,\"paused_at\":\"2024-01-14T09:00:00Z\",\"type\":\"episode\","
  "\"episode\":{\"season\":1,\"number\":40,\"tvdb_season\":2,\"tvdb_number\":3},"
  "\"anime\":{\"title\":\"Attack on Titan\",\"ids\":{\"mal\":16498,\"imdb\":\"tt2560140\"}}},"
  "{\"id\":126,\"progress\":20,\"paused_at\":\"2024-01-13T09:00:00Z\",\"type\":\"episode\","
  "\"episode\":{\"season\":1,\"number\":7},"
  "\"anime\":{\"title\":\"So AniDB\",\"ids\":{\"mal\":1,\"imdb\":\"tt0000001\"}}},"
  "{\"id\":127,\"progress\":50,\"paused_at\":\"2024-01-12T09:00:00Z\",\"type\":\"movie\","
  "\"movie\":{\"title\":\"Sem imdb\",\"ids\":{\"simkl\":1}}}]";

// /sync/all-items/shows/watching: Breaking Bad (already paused — it must not
// enter twice), a series with a next episode newer than everything, one up to
// date (next_to_watch null) and one without imdb.
static const char *WATCHING =
  "{\"shows\":[{\"last_watched_at\":\"2024-01-10T08:00:00Z\",\"status\":\"watching\","
  "\"next_to_watch\":\"S01E06\",\"show\":{\"title\":\"Breaking Bad\",\"year\":2008,"
  "\"ids\":{\"simkl\":12345,\"imdb\":\"tt0903747\"}}},"
  "{\"last_watched_at\":\"2024-01-20T21:00:00Z\",\"status\":\"watching\","
  "\"next_to_watch\":\"S02E03\",\"watched_episodes_count\":12,"
  "\"show\":{\"title\":\"Severance\",\"year\":2022,\"ids\":{\"simkl\":9,\"imdb\":\"tt11280740\"}}},"
  "{\"last_watched_at\":\"2024-01-19T21:00:00Z\",\"status\":\"watching\","
  "\"next_to_watch\":null,\"show\":{\"title\":\"Em dia\",\"ids\":{\"imdb\":\"tt7654321\"}}},"
  "{\"last_watched_at\":\"2024-01-18T21:00:00Z\",\"status\":\"watching\","
  "\"next_to_watch\":\"S01E02\",\"show\":{\"title\":\"Sem imdb\",\"ids\":{\"simkl\":5}}}]}";

static const char *PTW_MOVIES =
  "{\"movies\":[{\"added_to_watchlist_at\":\"2024-01-01T00:00:00Z\",\"status\":\"plantowatch\","
  "\"movie\":{\"title\":\"Dune\",\"year\":2021,\"ids\":{\"simkl\":1,\"imdb\":\"tt1160419\"}}}]}";
static const char *PTW_SERIES =
  "{\"shows\":[{\"status\":\"plantowatch\",\"next_to_watch\":\"S01E01\","
  "\"show\":{\"title\":\"Shogun\",\"year\":2024,\"ids\":{\"imdb\":\"tt2788316\"}}}]}";

static char activities[200] = "{\"all\":\"2024-01-20T21:00:00Z\"}";
static int beats[8];   // activities, playback, watching, ptw filmes, ptw series, post, delete, outro
static char lastRoute[64], lastBody[300], lastUrl[700];
static int  noBearer, withApiKey;

static void checkHeaders(const char *url, const char *const *cab) {
  int k, bearer = 0;
  snprintf(lastUrl, sizeof lastUrl, "%s", url);
  // The three parameters that the new doc calls mandatory, in the QUERY.
  assert(strstr(url, "client_id=cid-teste"));
  assert(strstr(url, "app-name=nuvio"));
  assert(strstr(url, "app-version="));
  for (k = 0; cab && cab[k]; k++) {
    if (!strcmp(cab[k], "Authorization: Bearer " TOKEN)) bearer = 1;
    if (!strncasecmp(cab[k], "simkl-api-key", 13)) withApiKey = 1;
  }
  if (!bearer) noBearer = 1;
}

static void route(const char *url, char *dst, size_t size) {
  const char *p = strstr(url, "api.simkl.com");
  size_t n;
  assert(p);
  p += strlen("api.simkl.com");
  n = strcspn(p, "?");
  if (n >= size) n = size - 1;
  memcpy(dst, p, n); dst[n] = 0;
}

char *net_download_st(const char *url, int s, const char *const *cab, int *st) {
  char r[64];
  (void)s;
  checkHeaders(url, cab);
  route(url, r, sizeof r);
  snprintf(lastRoute, sizeof lastRoute, "%s", r);
  *st = 200;
  if (!strcmp(r, "/sync/activities"))                   { beats[0]++; return strdup(activities); }
  if (!strcmp(r, "/sync/playback"))                     { beats[1]++; return strdup(PLAYBACK); }
  if (!strcmp(r, "/sync/all-items/shows/watching"))     { beats[2]++; return strdup(WATCHING); }
  if (!strcmp(r, "/sync/all-items/movies/plantowatch")) { beats[3]++; return strdup(PTW_MOVIES); }
  if (!strcmp(r, "/sync/all-items/shows/plantowatch"))  { beats[4]++; return strdup(PTW_SERIES); }
  beats[7]++;
  *st = 404;
  return strdup("{\"error\":\"id_err\",\"code\":404}");
}

char *net_post_st(const char *url, int s, const char *const *cab,
                     const char *body_text, int *st) {
  char r[64];
  (void)s;
  checkHeaders(url, cab);
  route(url, r, sizeof r);
  snprintf(lastRoute, sizeof lastRoute, "%s", r);
  snprintf(lastBody, sizeof lastBody, "%s", body_text ? body_text : "");
  beats[5]++;
  *st = !strcmp(r, "/sync/add-to-list") ? 201 : 200;
  return strdup("{\"added\":{},\"not_found\":{\"movies\":[],\"shows\":[]}}");
}

char *net_erase(const char *url, int s, const char *const *cab, int *st) {
  char r[64];
  (void)s;
  checkHeaders(url, cab);
  route(url, r, sizeof r);
  snprintf(lastRoute, sizeof lastRoute, "%s", r);
  beats[6]++;
  *st = 204;
  return strdup("");
}

static int totalBeats(void) {
  int i, t = 0;
  for (i = 0; i < 8; i++) t += beats[i];
  return t;
}

// The writes go out on a thread; waits for the state to leave PENDING (up to 2 s).
static int waitWrite(void) {
  int i;
  for (i = 0; i < 200 && simkl_list_state() == SMK_OP_PENDING; i++) usleep(10000);
  usleep(20000);   // the thread releases the lock right after publishing the state
  return simkl_list_state();
}

// ---------------------------------------------------------------- casos

static void noLink(void) {
  CatItem v[12];
  tokenCurrent = "";
  assert(!simkl_active());
  // The honest phrase comes out only when the option is Simkl.
  assert(simkl_notice_no_link(1) && !strcmp(simkl_notice_no_link(1), "Link Simkl in Settings"));
  assert(simkl_notice_no_link(0) == NULL);
  // And no request goes out without a token.
  assert(simkl_resume(v, 12) == 0);
  assert(simkl_plantowatch(v, 12) == 0);
  assert(simkl_list_kind("tt1375666", "movie", 1) == 0);
  assert(simkl_list_state() == SMK_OP_CRASH);
  assert(simkl_playback_remove("tt1375666") == 0);
  assert(totalBeats() == 0);
  tokenCurrent = TOKEN;
  assert(simkl_notice_no_link(1) == NULL);
  OK("opcao Simkl sem vinculo: \"Vincule o Simkl em Ajustes\" e zero pedidos");
}

static void readers(void) {
  CatItem v[12];
  long long ids[12];
  int n = simkl_read_playback(PLAYBACK, v, ids, 12);
  assert(n == 3);   // AniDB-only anime and item without imdb stay out
  assert(!strcmp(v[0].imdb, "tt0903747:1:5") && !strcmp(v[0].kind, "series"));
  assert(v[0].season == 1 && v[0].episode2 == 5 && v[0].progress == 45);
  assert(!strcmp(v[0].title_text, "Breaking Bad") && !strcmp(v[0].nameEpisode, "Episode 5"));
  assert(ids[0] == 123 && v[0].resumedMs > 0);
  assert(!strcmp(v[1].imdb, "tt1375666") && !strcmp(v[1].kind, "movie"));
  assert(v[1].progress == 75 && ids[1] == 124 && !strcmp(v[1].meta, "2010"));
  assert(v[1].resumedMs > v[0].resumedMs);   // 11:15 after 10:30
  // Anime: TVDB numbering (2x3), not AniDB's (1x40).
  assert(!strcmp(v[2].imdb, "tt2560140:2:3") && ids[2] == 125);
  OK("playback: series, movie and anime (TVDB) become items; pure AniDB and no imdb stay out");

  n = simkl_read_watching(WATCHING, v, 12);
  assert(n == 2);   // "up to date" (null) and without imdb stay out
  assert(!strcmp(v[0].imdb, "tt0903747:1:6") && v[0].progress == 0);
  assert(!strcmp(v[1].imdb, "tt11280740:2:3") && v[1].season == 2 && v[1].episode2 == 3);
  assert(!strcmp(v[1].title_text, "Severance") && v[1].resumedMs > v[0].resumedMs);
  assert(simkl_read_watching("null", v, 12) == 0);
  assert(simkl_read_watching("{}", v, 12) == 0);
  OK("watching: next_to_watch \"S02E03\" becomes the next episode at 0%");

  n = simkl_read_plantowatch(PTW_MOVIES, 0, v, 12);
  assert(n == 1 && !strcmp(v[0].imdb, "tt1160419") && v[0].inList && !strcmp(v[0].kind, "movie"));
  assert(v[0].poster[0]);   // art from metahub, no GET
  n = simkl_read_plantowatch(PTW_SERIES, 1, v, 12);
  assert(n == 1 && !strcmp(v[0].imdb, "tt2788316") && !strcmp(v[0].kind, "series"));
  OK("plantowatch: movies and series with naLista");
}

static void resumed(void) {
  CatItem v[12];
  int n, i;
  memset(beats, 0, sizeof beats);
  n = simkl_resume(v, 12);
  // 3 paused + Severance (up next). Breaking Bad from watching does NOT enter
  // again: the series is already paused at S01E05.
  assert(n == 4);
  for (i = 0; i < n; i++) assert(strncmp(v[i].imdb, "tt0903747:1:6", 13));
  // Most recent first: Severance (20/01) before Inception (15/01 11:15).
  assert(!strcmp(v[0].imdb, "tt11280740:2:3"));
  assert(!strcmp(v[1].imdb, "tt1375666"));
  assert(simkl_e_a_follow("tt11280740:2:3"));
  assert(!simkl_e_a_follow("tt1375666"));
  assert(beats[0] == 1 && beats[1] == 1 && beats[2] == 1);
  assert(!noBearer && !withApiKey);
  OK("resume: paused + up next, without repeating a series, most recent first");

  // Equal activities: no playback nor all-items again.
  n = simkl_resume(v, 12);
  assert(n == 4 && beats[0] == 2 && beats[1] == 1 && beats[2] == 1);
  // Atividade nova: rebaixa.
  snprintf(activities, sizeof activities, "{\"all\":\"2024-01-21T00:00:00Z\"}");
  n = simkl_resume(v, 12);
  assert(n == 4 && beats[0] == 3 && beats[1] == 2 && beats[2] == 2);
  OK("resume: same /sync/activities doesn't download all-items again");

  // Full list: the newest "up next" takes the place of the oldest paused.
  n = simkl_resume(v, 3);
  assert(n == 3 && !strcmp(v[0].imdb, "tt11280740:2:3"));
  for (i = 0; i < n; i++) assert(strcmp(v[i].imdb, "tt2560140:2:3"));   // the one from 14/01 left
  OK("resume: with the row full, the newest up next replaces the oldest");

  // Removing from resume: DELETE /sync/playback/<record id>.
  n = simkl_resume(v, 12);
  memset(beats, 0, sizeof beats);
  assert(simkl_playback_remove("tt1375666") == 1);
  for (i = 0; i < 200 && !beats[6]; i++) usleep(10000);
  assert(beats[6] == 1 && !strcmp(lastRoute, "/sync/playback/124"));
  assert(simkl_playback_remove("tt9999999") == 0);   // did not come from Simkl
  OK("tirar da retomada: DELETE /sync/playback/124");
}

static void moreLess(void) {
  char body_text[200];
  CatItem v[12];
  // The bodies, exactly as in the doc for add-to-list and history/remove.
  assert(simkl_body_list(body_text, sizeof body_text, "tt1375666", "movie", 1));
  assert(!strcmp(body_text, "{\"movies\":[{\"to\":\"plantowatch\",\"ids\":{\"imdb\":\"tt1375666\"}}]}"));
  assert(simkl_body_list(body_text, sizeof body_text, "tt0903747:1:5", "series", 1));
  assert(!strcmp(body_text, "{\"shows\":[{\"to\":\"plantowatch\",\"ids\":{\"imdb\":\"tt0903747\"}}]}"));
  assert(simkl_body_list(body_text, sizeof body_text, "tt0903747", "series", 0));
  assert(!strcmp(body_text, "{\"shows\":[{\"ids\":{\"imdb\":\"tt0903747\"}}]}"));
  assert(!simkl_body_list(body_text, sizeof body_text, "kitsu:123", "series", 1));
  assert(!simkl_body_list(body_text, sizeof body_text, "tt12\"}]", "movie", 1));
  assert(!strcmp(simkl_route_list(1), "/sync/add-to-list"));
  assert(!strcmp(simkl_route_list(0), "/sync/history/remove"));
  OK("+ e -: corpo e rota do Simkl");

  // The real "+", through the thread.
  memset(beats, 0, sizeof beats);
  assert(simkl_list_kind("tt1375666", "movie", 1) == 1);
  assert(waitWrite() == SMK_OP_CONFIRMED);
  assert(beats[5] == 1 && !strcmp(lastRoute, "/sync/add-to-list"));
  assert(!strcmp(lastBody, "{\"movies\":[{\"to\":\"plantowatch\",\"ids\":{\"imdb\":\"tt1375666\"}}]}"));
  assert(simkl_in_plantowatch("tt1375666"));
  // And the "-" of what the "+" just put there.
  assert(simkl_list_kind("tt1375666", "movie", 0) == 1);
  assert(waitWrite() == SMK_OP_CONFIRMED);
  assert(beats[5] == 2 && !strcmp(lastRoute, "/sync/history/remove"));
  assert(!strcmp(lastBody, "{\"movies\":[{\"ids\":{\"imdb\":\"tt1375666\"}}]}"));
  assert(!simkl_in_plantowatch("tt1375666"));
  // "-" on a title OUTSIDE the known Plan to Watch: nothing goes out.
  assert(simkl_list_kind("tt0903747", "series", 0) == 0);
  assert(beats[5] == 2);
  OK("+ puts it in Plan to Watch; - only removes what's there (history/remove would erase the history)");

  // The Plan to Watch read from the network feeds the "-" guard.
  memset(beats, 0, sizeof beats);
  assert(simkl_plantowatch(v, 12) == 2);
  assert(beats[3] == 1 && beats[4] == 1);
  assert(v[0].inList && v[1].inList);
  assert(simkl_in_plantowatch("tt2788316") && simkl_in_plantowatch("tt1160419"));
  assert(simkl_list_kind("tt2788316", "series", 0) == 1);
  assert(waitWrite() == SMK_OP_CONFIRMED);
  assert(!strcmp(lastBody, "{\"shows\":[{\"ids\":{\"imdb\":\"tt2788316\"}}]}"));
  OK("network plantowatch: naLista and the - guard know what came from there");
}

int main(void) {
  char path_str[] = "/tmp/nuvio-simkl-cw-XXXXXX";
  int fd = mkstemp(path_str), saved = dup(1);
  FILE *f;
  char line[512];
  int leaked = 0;
  assert(fd >= 0 && saved >= 0);
  fflush(stdout);
  dup2(fd, 1);

  noLink();
  readers();
  resumed();
  moreLess();
  simkl_forget();
  assert(!simkl_in_plantowatch("tt2788316"));

  fflush(stdout);
  dup2(saved, 1);
  f = fopen(path_str, "r");
  assert(f);
  while (fgets(line, sizeof line, f)) if (strstr(line, TOKEN)) leaked = 1;
  fclose(f);
  unlink(path_str);
  assert(!leaked);
  OK("o token nunca aparece no stdout do modulo");
  printf("simkl_cw: tudo ok\n");
  return 0;
}
