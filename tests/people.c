// Search by actor or director: which people a name finds and in what order, and what
// the list of a person's titles holds.   bash tests/people.sh
#include "../src/people.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The network side is not exercised here.
char *net_download(const char *url, int seconds) { (void)url; (void)seconds; return NULL; }
const char *desc_key_tmdb_fallback(void) { return ""; }
const char *desc_tmdb_lang(void) { return "en-US"; }
int known_seen(const char *kind, long tmdb, int *episodes) { (void)kind; (void)tmdb; (void)episodes; return 0; }
void showcase_resolve(ShowcaseItem *v, int n) { (void)v; (void)n; }
// One title of a TMDB list, as showcase.c reads it, with only what matters here.
int showcase_tmdb_item(const char *p, const char *f, const char *kindDefault, ShowcaseItem *d) {
  const char *i = strstr(p, "\"id\":"), *t = strstr(p, "\"title\":\"");
  int tv = 0;
  (void)kindDefault;
  memset(d, 0, sizeof *d);
  if (!t || t > f) { t = strstr(p, "\"name\":\""); tv = 1; }
  if (!i || i > f || !t || t > f || !strstr(p, "poster_path") || strstr(p, "poster_path") > f) return 0;
  d->tmdb = atol(i + 5);
  snprintf(d->kind, sizeof d->kind, "%s", tv ? "series" : "movie");
  t = strchr(t + 8, '"') + 1;
  snprintf(d->title_text, sizeof d->title_text, "%.*s", (int)strcspn(t, "\""), t);
  return 1;
}

static int failures;
static void ok(int c, const char *o) { printf("  %-66s %s\n", o, c ? "ok" : "FAILED"); if (!c) failures++; }

int main(void) {
  static const char FOUND[] =
    "{\"page\":1,\"results\":["
    "{\"id\":1,\"name\":\"Pedro Pascal\",\"known_for_department\":\"Acting\",\"profile_path\":\"/pp.jpg\",\"known_for\":["
      "{\"id\":10,\"media_type\":\"tv\",\"name\":\"The Last of Us\",\"vote_count\":6000,\"poster_path\":\"/a.jpg\"},"
      "{\"id\":11,\"media_type\":\"movie\",\"title\":\"Gladiator II\",\"vote_count\":4000,\"poster_path\":\"/b.jpg\"}]},"
    "{\"id\":2,\"name\":\"Pedro Pascal Junior\",\"known_for_department\":\"Directing\",\"profile_path\":null,\"known_for\":[]}"
    "],\"total_results\":2}";
  static const char CREDITS[] =
    "{\"cast\":["
    "{\"id\":20,\"title\":\"Small Film\",\"character\":\"Man\",\"vote_count\":12,\"poster_path\":\"/1.jpg\",\"genre_ids\":[18]},"
    "{\"id\":21,\"title\":\"Big Film\",\"character\":\"Hero\",\"vote_count\":9000,\"poster_path\":\"/2.jpg\",\"genre_ids\":[28]},"
    "{\"id\":22,\"name\":\"Late Show\",\"character\":\"Self\",\"vote_count\":7000,\"poster_path\":\"/3.jpg\",\"genre_ids\":[10767]}],"
    "\"crew\":["
    "{\"id\":21,\"title\":\"Big Film\",\"job\":\"Director\",\"vote_count\":9000,\"poster_path\":\"/2.jpg\",\"genre_ids\":[28]},"
    "{\"id\":23,\"title\":\"Made Film\",\"job\":\"Director\",\"vote_count\":500,\"poster_path\":\"/4.jpg\",\"genre_ids\":[18]},"
    "{\"id\":24,\"title\":\"Thanked Film\",\"job\":\"Thanks\",\"vote_count\":800,\"poster_path\":\"/5.jpg\",\"genre_ids\":[18]}]}";
  PersonHit h[PEOPLE_HITS];
  ShowcaseItem *v = NULL;
  int n;

  ok(people_rank("pedro pascal", "pedro pascal") == 0, "the whole name is the name");
  ok(people_rank("pedro pascal", "pedro") == 1, "the first name is a beginning");
  ok(people_rank("pedro pascal", "pascal") == 2, "the last name is a later word");
  ok(people_rank("pedro pascal", "asca") == 3, "the middle of a word is not a match");
  ok(people_rank("j.j. abrams", "jj abrams") == 0, "dots do not count");
  ok(people_rank("j.j. abrams", "jj ab") == 1, "nor while it is being typed");

  n = people_read(FOUND, h, PEOPLE_HITS);
  ok(n >= 1 && h[0].tmdb == 1 && !strcmp(h[0].name, "Pedro Pascal"), "the person is read");
  ok(n >= 1 && !strcmp(h[0].job, "Actor"), "what they do");
  ok(n >= 1 && !strcmp(h[0].known, "The Last of Us") && h[0].votes == 6000, "their best known title");
  ok(people_read("{\"results\":[]}", h, PEOPLE_HITS) == 0, "nobody is nobody");
  ok(people_read("", h, PEOPLE_HITS) == 0, "an empty answer too");

  n = people_credits(CREDITS, &v);
  ok(n == 3, "three titles: played in or made, each once");
  ok(n == 3 && v[0].tmdb == 21 && v[1].tmdb == 23 && v[2].tmdb == 20, "the best known first");
  free(v);
  printf(failures ? "%d FAILED\n" : "people: all ok\n", failures);
  return failures != 0;
}
