// THE FACTS OF THE TITLE THAT IS PLAYING. For the pause screen: who directed it, its
// genres, its age rating and who wrote the music. For the end of a film: the next one in
// the same series of films.
//
// The catalog item has some of these for some titles only (Cinemeta gives no age rating,
// and no director for a series), and extras.c has them for the title page that is open,
// which is not always the title that plays: Resume on Home opens none. So the player asks
// TMDB once per title. An episode's own director comes with its guest stars (guests.h).
#ifndef NV_TITLE_FACTS_H
#define NV_TITLE_FACTS_H

typedef struct {
  char director[96];   // "Lana Wachowski, Lilly Wachowski"; for a series who created it
  char music[96];      // who wrote a film's music; empty for a series
  char genres[96];     // "Drama, Crime"
  char age[12];        // "PG-13", "TV-MA", "16"
} TitleFacts;

typedef struct {
  long tmdb;
  char title[120];
  char poster[200];    // URL, "" when it has none
  char day[12];        // when it came out, or will: "2024-02-27"
} NextFilm;

// Asks once per title, on a thread of its own. `tmdb` is the title's TMDB id, 0 when it
// is not known (found by the IMDb id then).
void title_facts_request(const char *imdb, long tmdb, int series2);
// 1 when `out` holds the answer for exactly that title, -1 while it is on its way, 0 when
// there is none. Any thread.
int  title_facts_copy(const char *imdb, TitleFacts *out);
// The film that came out after this one in the same series (TMDB's collection): 1 when there
// is one. It may not be out yet, see `day`. Any thread.
int  title_facts_next(const char *imdb, NextFilm *out);
// TMDB's /collection answer: the one that follows film `tmdb` by release day, whatever the
// order of the list. Films nobody gave a date are left out. Pure, for tests.
int  title_facts_next_read(const char *json, long tmdb, NextFilm *out);
// TMDB's /movie or /tv answer. `country` is where the age rating should come from; the
// American one is taken when that country has none. Pure, for tests.
int  title_facts_read(const char *json, int series2, const char *country, TitleFacts *out);
// The catalog's "Movie  ·  Drama  ·  Crime" as "Drama, Crime": at most `max` genres.
void title_facts_genres(const char *catalog, int max, char *dst, unsigned size);
#endif
