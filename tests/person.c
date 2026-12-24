// Person filmography: what TMDB's /person?append_to_response=combined_credits
// reply turns into on screen.   bash tests/person.sh
#include "../src/person.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The network side is not exercised here.
char *net_download(const char *url, int seconds) { (void)url; (void)seconds; return NULL; }
const char *desc_key_tmdb_fallback(void) { return ""; }
const char *desc_tmdb_lang(void) { return "en-US"; }
// Watched here: one of the forty small films (known_from.c is not linked).
int known_seen(const char *kind, long tmdb, int *episodes) { (void)episodes; return !strcmp(kind, "movie") && tmdb == 1003 ? 2 : 0; }

static int failures;
static void ok(int c, const char *o) { printf("  %-60s %s\n", o, c ? "ok" : "FAILED"); if (!c) failures++; }

static void credit(char *b, size_t n, int id, const char *kind, const char *title_text,
                    const char *role, const char *data, int votes, const char *gen) {
  int tv = !strcmp(kind, "tv");
  snprintf(b + strlen(b), n - strlen(b),
           "%s{\"id\":%d,\"media_type\":\"%s\",\"%s\":\"%s\",\"character\":\"%s\","
           "\"%s\":\"%s\",\"vote_count\":%d,\"popularity\":%d.5,\"genre_ids\":[%s],"
           "\"poster_path\":\"/p%d.jpg\"}",
           b[strlen(b) - 1] == '[' ? "" : ",", id, kind, tv ? "name" : "title", title_text, role,
           tv ? "first_air_date" : "release_date", data, votes, votes % 7, gen, id);
}

int main(void) {
  static char j[200000];
  int i, n;
  strcpy(j, "{\"name\":\"Julie Bowen\",\"known_for_department\":\"Acting\","
            "\"profile_path\":\"/jb.jpg\",\"biography\":\"Actress.\","
            "\"combined_credits\":{\"cast\":[");
  // TMDB lists credits by date. 40 small ones first, so the well known titles
  // come AFTER the 24th credit (the old code stopped reading there).
  for (i = 0; i < 40; i++) {
    char t[32]; snprintf(t, sizeof t, "Small %d", i);
    credit(j, sizeof j, 1000 + i, "movie", t, "Someone", "1995-01-01", i, "18");
  }
  credit(j, sizeof j, 1421, "tv", "Modern Family", "Claire Dunphy", "2009-09-23", 5000, "35");
  credit(j, sizeof j, 1421, "tv", "Modern Family", "Claire (voice)", "2009-09-23", 5000, "35");
  credit(j, sizeof j, 4607, "tv", "Lost", "Sarah Shephard", "2004-09-22", 3000, "18");
  credit(j, sizeof j, 9500, "movie", "Happy Gilmore", "Virginia Venit", "1996-02-16", 2500, "35");
  credit(j, sizeof j, 22980, "tv", "Watch What Happens Live", "Self", "2009-07-16", 9000, "10767");
  credit(j, sizeof j, 2224, "tv", "The Late Show", "Herself - Guest", "2015-09-08", 8000, "35");
  credit(j, sizeof j, 3333, "tv", "Evening News", "Reporter", "2001-01-01", 7000, "10763");
  strcat(j, "]}}");

  n = person_set_json(55, "Julie Bowen", j);
  ok(person_state() == 1, "ready after a reply");
  ok(n == PES_BEST + 1 && person_n_credits() == n, "keeps the best known ones...");
  ok(!strcmp(person_credit_title(n - 1), "Small 3"), "...and after them one that has been watched");
  ok(!strcmp(person_credit_title(0), "Modern Family"), "best known first (read past credit 24)");
  ok(!strcmp(person_credit_role(0), "Claire Dunphy"), "first character of a repeated title");
  ok(!strcmp(person_credit_title(1), "Lost") && !strcmp(person_credit_title(2), "Happy Gilmore"),
     "then by vote count");
  ok(!strcmp(person_credit_title(3), "Small 39"), "then the rest, most votes first");
  { int talk = 0, dup = 0;
    for (i = 0; i < person_n_credits(); i++) {
      const char *t = person_credit_title(i);
      if (strstr(t, "Watch What") || strstr(t, "Late Show") || strstr(t, "News")) talk++;
      if (i && !strcmp(t, "Modern Family")) dup++;
    }
    ok(talk == 0, "talk shows, news and Self/Herself cameos dropped");
    ok(dup == 0, "no title twice"); }
  ok(!strcmp(person_credit_year(0), "2009") && !strcmp(person_credit_kind(0), "tv")
     && person_credit_tmdb(0) == 1421, "year, type and TMDB id");
  ok(!strcmp(person_credit_poster(0), "https://image.tmdb.org/t/p/w342/p1421.jpg"), "poster URL");
  ok(!strcmp(person_name(), "Julie Bowen") && !strcmp(person_photo(), "https://image.tmdb.org/t/p/w342/jb.jpg"),
     "name and photo");
  ok(person_role_eh_si_same("Himself (archive footage)") && person_role_eh_si_same("Host")
     && !person_role_eh_si_same("Hostage Taker") && !person_role_eh_si_same("Selfie Guy"),
     "self-role words, not prefixes of other names");

  n = person_set_json(56, "Nobody", "{\"name\":\"Nobody\",\"combined_credits\":{\"cast\":[]}}");
  ok(n == 0 && person_state() == 1 && person_n_credits() == 0, "no credits: ready and empty");
  printf("%s\n", failures ? "FAILED" : "PASS");
  return failures != 0;
}
