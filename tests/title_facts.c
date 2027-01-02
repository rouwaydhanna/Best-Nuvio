// What the pause screen tells about a title (src/title_facts.c). Run by title_facts.sh.
#include "../src/title_facts.h"
#include <stdio.h>
#include <string.h>

static int failures;
static void is(const char *got, const char *want, const char *what) {
  int ok = !strcmp(got, want);
  printf("  %-52s %s\n", what, ok ? "ok" : "FAILED");
  if (!ok) { printf("    got '%s', wanted '%s'\n", got, want); failures++; }
}

int main(void) {
  const char *film =
    "{\"id\":603,\"genres\":[{\"id\":28,\"name\":\"Action\"},{\"id\":878,\"name\":\"Science Fiction\"}],"
    "\"credits\":{\"cast\":[{\"name\":\"Keanu Reeves\"}],\"crew\":[{\"job\":\"Original Music Composer\",\"name\":\"Don Davis\"},"
    "{\"job\":\"Director\",\"name\":\"Lana Wachowski\"},{\"job\":\"Director\",\"name\":\"Lilly Wachowski\"}]},"
    "\"release_dates\":{\"results\":[{\"iso_3166_1\":\"US\",\"release_dates\":[{\"certification\":\"\"},{\"certification\":\"R\"}]},"
    "{\"iso_3166_1\":\"DE\",\"release_dates\":[{\"certification\":\"16\"}]}]}}";
  const char *show =
    "{\"id\":106379,\"created_by\":[{\"id\":1,\"name\":\"Geneva Robertson-Dworet\"},{\"id\":2,\"name\":\"Graham Wagner\"}],"
    "\"genres\":[{\"id\":1,\"name\":\"Drama\"}],\"content_ratings\":{\"results\":[{\"iso_3166_1\":\"US\",\"rating\":\"TV-MA\"}]}}";
  TitleFacts f;
  char g[96];
  if (!title_facts_read(film, 0, "DE", &f)) failures++;
  is(f.director, "Lana Wachowski, Lilly Wachowski", "a film's two directors");
  is(f.music, "Don Davis", "who wrote the music");
  is(f.genres, "Action, Science Fiction", "genres");
  is(f.age, "R", "the American age rating, whatever the country");
  title_facts_read(film, 0, "SE", &f);
  is(f.age, "R", "the American one from Sweden");
  title_facts_read(show, 1, "SE", &f);
  is(f.director, "Geneva Robertson-Dworet, Graham Wagner", "who created a series");
  is(f.age, "TV-MA", "a series' age rating");
  if (title_facts_read(NULL, 0, "US", &f)) failures++;
  is(f.age, "", "no answer: nothing");
  title_facts_genres("TV Show  \xc2\xb7  Drama  \xc2\xb7  Crime", 3, g, sizeof g);
  is(g, "Drama, Crime", "the catalog's line, without the kind");
  title_facts_genres("Action \xc2\xb7 Adventure \xc2\xb7 Drama \xc2\xb7 War", 2, g, sizeof g);
  is(g, "Action, Adventure", "two genres at most");
  title_facts_genres("Movie", 3, g, sizeof g);
  is(g, "", "a kind alone is no genre");
  printf("%s\n", failures ? "FAILED" : "PASS");
  return failures != 0;
}
