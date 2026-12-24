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
  is(f.age, "16", "the country's own age rating");
  title_facts_read(film, 0, "SE", &f);
  is(f.age, "R", "the American one where the country has none");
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
  { // The list comes in no order, with a clip and a film without a date in it.
    const char *saga = "{\"id\":9,\"name\":\"Saga\",\"parts\":["
      "{\"id\":3,\"title\":\"Three\",\"poster_path\":null,\"release_date\":\"2026-12-18\",\"video\":false},"
      "{\"id\":5,\"title\":\"Someday\",\"poster_path\":null,\"release_date\":\"\",\"video\":false},"
      "{\"id\":1,\"title\":\"One\",\"genre_ids\":[28,3],\"poster_path\":\"/one.jpg\",\"release_date\":\"2021-09-15\",\"video\":false},"
      "{\"id\":4,\"title\":\"The making of One\",\"poster_path\":\"/m.jpg\",\"release_date\":\"2021-12-01\",\"video\":true},"
      "{\"id\":2,\"title\":\"Two\",\"original_title\":\"Deux\",\"poster_path\":\"/two.jpg\",\"release_date\":\"2024-02-27\",\"video\":false}]}";
    NextFilm n;
    title_facts_next_read(saga, 1, &n);
    is(n.title, "Two", "the film that came out next, not the clip");
    is(n.day, "2024-02-27", "its day");
    is(n.poster, "https://image.tmdb.org/t/p/w342/two.jpg", "its poster");
    title_facts_next_read(saga, 2, &n);
    is(n.title, "Three", "and the one after that");
    is(n.poster, "", "without a poster");
    is(title_facts_next_read(saga, 3, &n) ? n.title : "", "", "nothing after the last one");
    is(title_facts_next_read(saga, 5, &n) ? n.title : "", "", "nor after one without a date");
    is(title_facts_next_read(saga, 77, &n) ? n.title : "", "", "nor for a film that isn't in it");
    is(title_facts_next_read(NULL, 1, &n) ? n.title : "", "", "no answer: none");
  }
  printf("%s\n", failures ? "FAILED" : "PASS");
  return failures != 0;
}
