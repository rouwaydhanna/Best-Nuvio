#include "live_title.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int bad, n;
#define IS(a, b) do { long x = (long)(a), y = (long)(b); n++; if (x != y) { bad++; printf("line %d: %ld, not %ld\n", __LINE__, x, y); } } while (0)
const char *desc_key_tmdb(void) { return "k"; }
static char asked[1100]; static const char *answer;
char *net_download(const char *url, int s) { (void)s; snprintf(asked, sizeof asked, "%s", url); return answer && strstr(url, "themoviedb") ? strdup(answer) : NULL; }

static const char *FILMS = "{\"page\":1,\"results\":["
  "{\"id\":11,\"title\":\"Heat\",\"original_title\":\"Heat\",\"release_date\":\"2013-06-28\"},"
  "{\"id\":12,\"title\":\"Heat\",\"original_title\":\"Heat\",\"release_date\":\"1995-12-15\"},"
  "{\"id\":13,\"title\":\"A Man Called Ove\",\"original_title\":\"En man som heter Ove\",\"release_date\":\"2015-12-25\"},"
  "{\"id\":14,\"title\":\"Alien: Covenant\",\"original_title\":\"Alien: Covenant\",\"release_date\":\"2017-05-09\"}]}";
static const char *LOCAL = "{\"results\":[{\"id\":21,\"title\":\"Shrek the Third\",\"original_title\":\"Shrek the Third\",\"release_date\":\"2007-05-17\"}]}";
static const char *SHOWS = "{\"results\":[{\"id\":31,\"name\":\"The Bridge\",\"original_name\":\"Bron/Broen\",\"first_air_date\":\"2011-09-21\"}]}";
static const char *METAS = "{\"metas\":[{\"id\":\"tt1\",\"imdb_id\":\"tt0113277\",\"type\":\"movie\",\"name\":\"Heat\",\"releaseInfo\":\"1995\"},"
  "{\"id\":\"tt2\",\"type\":\"movie\",\"name\":\"Heat\",\"releaseInfo\":\"1986\"}]}";

int main(void) {
  char id[24];
  long t;
  IS(live_title_pick_tmdb(FILMS, "Heat", 1995, 1), 12);
  IS(live_title_pick_tmdb(FILMS, "HEAT", 1996, 1), 12);             // a year off
  IS(live_title_pick_tmdb(FILMS, "Heat", 0, 1), 11);                // no year: the likeliest
  IS(live_title_pick_tmdb(FILMS, "Heat", 1972, 1), 0);              // another Heat
  IS(live_title_pick_tmdb(FILMS, "En man som heter Ove", 2015, 1), 13);
  IS(live_title_pick_tmdb(FILMS, "Alien", 1979, 1), 0);
  IS(live_title_pick_tmdb(LOCAL, "Shrek den tredje", 2007, 1), 21); // its name here, and the year agrees
  IS(live_title_pick_tmdb(LOCAL, "Shrek den tredje", 0, 1), 0);
  IS(live_title_pick_tmdb(SHOWS, "Bron/Broen", 2018, 0), 31);       // the year of an episode is not the show's
  IS(live_title_pick_tmdb("{\"results\":[]}", "Heat", 0, 1), 0);
  IS(live_title_pick_tmdb("<html>", "Heat", 0, 1), 0);
  live_title_pick_meta(METAS, "Heat", 1995, id, sizeof id); IS(strcmp(id, "tt0113277"), 0);
  live_title_pick_meta(METAS, "Heat", 1986, id, sizeof id); IS(strcmp(id, "tt2"), 0);
  live_title_pick_meta(METAS, "Cold", 0, id, sizeof id); IS(id[0], 0);
  answer = FILMS; live_title_look("H\xc3\xa9" "at & more", 1995, 1);
  while (!(t = 0, live_title_found(&t, id, sizeof id)) && n < 100000) { usleep(1000); if (asked[0] && strstr(asked, "cinemeta")) break; }
  IS(strstr(asked, "%C3%A9at%20%26%20more") != NULL, 1);
  live_title_look("Heat", 1995, 1);
  { int r = 0; for (int i = 0; i < 3000 && !r; i++) { r = live_title_found(&t, id, sizeof id); usleep(1000); } IS(r, 1); IS(t, 12); }
  live_title_look("Heat", 1995, 1); live_title_forget(); usleep(50000);
  IS(live_title_found(&t, id, sizeof id), 0);
  if (bad) printf("%d of %d wrong\n", bad, n); else printf("all %d fine\n", n);
  return bad != 0;
}
