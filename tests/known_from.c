// "Seen in Modern Family": known_from.c with a pretend TMDB and a pretend history.
//   bash tests/known_from.sh
#include "../src/known_from.h"
#include "../src/person.h"
#include "../src/watched_ep.h"
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int failures;
static void ok(int c, const char *o) { printf("  %-74s %s\n", o, c ? "ok" : "FAILED"); if (!c) failures++; }

// --- the pretend rest of the app ---------------------------------------------
static long films[16], wholeShows[16];
static int nFilms, nWhole, on = 1, requests, credits;
static unsigned changes;
const char *desc_key_tmdb_fallback(void) { return "k"; }
const char *desc_tmdb_lang(void) { return "en-US"; }
const char *i18n(const char *s) { return s; }
int settings_known_from(void) { return on; }
unsigned cat_history_revision(void) { return __atomic_load_n(&changes, __ATOMIC_ACQUIRE); }
int cat_history_state_id(const char *id, const char *kind) {
  long n = atol(id + 5);
  int series = !strcmp(kind, "series");
  for (int i = 0; i < (series ? nWhole : nFilms); i++) if ((series ? wholeShows : films)[i] == n) return 1;
  return -1;
}
static void watchFilm(long id) { films[nFilms++] = id; __atomic_add_fetch(&changes, 1u, __ATOMIC_RELEASE); }
static void watchShow(long id) { wholeShows[nWhole++] = id; __atomic_add_fetch(&changes, 1u, __ATOMIC_RELEASE); }
static void watchEpisode(long id, int s, int e) { char k[24]; snprintf(k, sizeof k, "tmdb:%ld", id); watched_ep_set(k, s, e, 1); }

#define FILM(id, t, role, order, votes) "{\"id\":" #id ",\"media_type\":\"movie\",\"title\":\"" t "\",\"character\":\"" role "\",\"order\":" #order ",\"vote_count\":" #votes ",\"genre_ids\":[18],\"credit_id\":\"aa" #id "\"}"
#define SHOW(id, t, role, eps, votes, gen) "{\"id\":" #id ",\"media_type\":\"tv\",\"name\":\"" t "\",\"character\":\"" role "\",\"episode_count\":" #eps ",\"vote_count\":" #votes ",\"genre_ids\":[" #gen "],\"credit_id\":\"bb" #id "\"}"
static const struct { int person; const char *cast; } PEOPLE_OF[] = {
  { 1, FILM(100, "Big Film", "Lead", 0, 9000) "," FILM(101, "Tiny Part", "Man in Bar (uncredited)", 60, 20000) ","
       SHOW(200, "Modern Family", "Phil Dunphy", 250, 3000, 35) "," SHOW(201, "Late Night", "Self", 9, 50000, 10767) },
  { 2, FILM(110, "Dune", "Paul Atreides", 0, 12000) "," FILM(111, "Dune: Part Two", "Paul Atreides", 0, 6000) "," FILM(112, "Wonka", "Willy Wonka", 0, 4000) },
  { 3, SHOW(210, "Partly", "The Stranger", 1, 500, 18) },
  { 4, SHOW(211, "Seasons", "Regular", 20, 500, 18) },
  { 5, FILM(120, "Cartoon", "Hero (voice)", 0, 30000) "," FILM(121, "Small Drama", "Neighbour", 15, 10) },
  { 6, FILM(120, "Cartoon", "Hero (voice)", 0, 30000) },
  { 7, FILM(130, "Not Yet", "Someone", 0, 10) },
};
char *net_download(const char *url, int seconds) {
  char *out = NULL;
  int id;
  (void)seconds;
  if (sscanf(url, "https://api.themoviedb.org/3/person/%d/combined_credits", &id) == 1) {
    __atomic_add_fetch(&requests, 1, __ATOMIC_RELAXED);
    for (size_t i = 0; i < sizeof PEOPLE_OF / sizeof *PEOPLE_OF; i++)
      if (PEOPLE_OF[i].person == id && asprintf(&out, "{\"cast\":[%s],\"crew\":[],\"id\":%d}", PEOPLE_OF[i].cast, id) > 0) return out;
    return NULL;
  }
  __atomic_add_fetch(&credits, 1, __ATOMIC_RELAXED);
  if (strstr(url, "/credit/bb210")) return strdup("{\"media\":{\"episodes\":[{\"season_number\":3,\"episode_number\":7}],\"seasons\":[]}}");
  if (strstr(url, "/credit/bb211")) return strdup("{\"media\":{\"episodes\":[],\"seasons\":[{\"season_number\":5,\"episode_count\":10},{\"season_number\":6,\"episode_count\":10}]}}");
  return NULL;
}

// Asks as the screen does, frame after frame, until the answer is `want` or 4 s went by.
static int says(long person, const CatItem *now, const char *role, const char *want) {
  const char *s = "";
  for (int i = 0; i < 400; i++) {
    s = known_from_text(person, now, role);
    if (want[0] && !strcmp(s, want)) return 1;
    if (!want[0] && (s[0] || i > 60)) break;
    usleep(10000);
  }
  if (!strcmp(s, want)) return 1;
  printf("    said \"%s\", not \"%s\"\n", s, want);
  return 0;
}
static CatItem *title(const char *kind, const char *name, long tmdb) {
  static CatItem c;
  memset(&c, 0, sizeof c);
  snprintf(c.kind, sizeof c.kind, "%s", kind); snprintf(c.title_text, sizeof c.title_text, "%s", name);
  snprintf(c.imdb, sizeof c.imdb, "tt1"); c.tmdb = tmdb;
  return &c;
}

int main(void) {
  int n;
  ok(says(1, title("movie", "Other", 1), "X", "") && !requests, "nothing watched is known: nobody is asked about");

  watchFilm(100); watchFilm(101);
  ok(says(1, title("movie", "Other", 1), "X", "Seen in Big Film"), "a leading part before an extra in a better known film");
  watchShow(200); watchShow(201);
  ok(says(1, title("movie", "Other", 1), "X", "Seen in Modern Family"), "the history grew: 250 episodes before one film, never a talk show");
  ok(requests == 1, "their credits were asked for once");
  ok(says(1, title("series", "Modern Family", 0), "Phil Dunphy", "Seen in Big Film"), "never the title on screen, by its name");
  ok(says(1, title("series", "Uma Família Moderna", 200), "Phil Dunphy", "Seen in Big Film"), "or by its number");

  watchFilm(110);
  ok(says(2, title("movie", "Dune: Part Two", 111), "Paul Atreides", "Seen in Dune"), "the film before it, when there is nothing else");
  watchFilm(112);
  ok(says(2, title("movie", "Dune: Part Two", 111), "Paul Atreides", "Seen in Wonka"), "another character before the same one");

  watchEpisode(210, 3, 6);
  ok(says(3, NULL, "", "") && credits == 1, "a show watched in part, not their episode: nothing");
  watchEpisode(210, 3, 7);
  ok(says(3, NULL, "", "Seen in Partly"), "their episode watched: there it is");
  ok(credits == 1, "without asking for the credit again");
  watchEpisode(211, 1, 1); watchEpisode(211, 4, 10);
  ok(says(4, NULL, "", ""), "joined the show after what was watched: nothing");
  watchEpisode(211, 5, 2);
  ok(says(4, NULL, "", "Seen in Seasons"), "a season of theirs begun");

  watchFilm(120);
  ok(says(6, NULL, "", "Heard in Cartoon"), "only a voice: heard");
  watchFilm(121);
  ok(says(5, NULL, "", "Seen in Small Drama"), "a face in a small film before a voice in a famous one");
  ok(says(7, NULL, "", ""), "nothing of theirs watched");
  ok(says(99, NULL, "", ""), "TMDB does not answer: nothing");
  ok(says(0, NULL, "", ""), "without a number: nothing");
  on = 0;
  ok(says(1, NULL, "", ""), "switched off in Settings");

  for (n = 0; n < 200 && !known_seen("tv", 211, NULL); n++) usleep(10000);
  ok(known_seen("movie", 100, NULL) == 2 && !known_seen("movie", 130, NULL) && !known_seen("tv", 100, NULL), "a film's mark, and not for a show with its number");
  ok(known_seen("tv", 211, &n) == 1 && n == 3 && !strcmp(known_seen_text("tv", 211), "3 episodes watched"), "a show in part: how many episodes");
  ok(known_seen("tv", 200, NULL) == 2 && !strcmp(known_seen_text("tv", 200), "Watched") && !known_seen_text("tv", 999)[0], "a whole show");
  { char k[24]; for (int i = 1000; i < 1200; i++) { snprintf(k, sizeof k, "tmdb:%d", i % 7 * 100 + i); watched_ep_set(k, 1, 1, 1); }
    WatchedShow *v = watched_ep_shows(&n); int sorted = v != NULL;
    for (int i = 1; i < n; i++) if (v[i].tmdb <= v[i - 1].tmdb) sorted = 0;
    ok(sorted, "the watched shows come sorted, each once"); free(v); }
  printf("%s\n", failures ? "FAILED" : "PASS"); fflush(stdout);
  _exit(failures != 0);
}
