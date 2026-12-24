// WHAT A TITLE IS ABOUT: genres, length, year, rating and synopsis by IMDb id, for the
// titles that come with none of it. The watch history and the watchlist arrive as ids and a
// name, so Yours had only a year to say about them, and the Library nothing to filter by.
//
// Most of it is already in Trakt's answers (extended=full): whoever downloads one hands the
// title over with about_trakt. The rest is asked of Cinemeta, one title at a time, in the
// background. Everything but the synopsis stays on disk (title-about.txt).
#ifndef NV_TITLE_ABOUT_H
#define NV_TITLE_ABOUT_H
#include "catalog.h"

typedef struct {
  char genres[80];             // "Drama, Sci-Fi", in English like Cinemeta's
  char synopsis[600];          // "" = not known yet
  int  minutes, year, rating;  // a show's episode; rating is IMDb's x10; 0 = not known
} TitleAbout;

// `imdb` may be an episode's ("tt1:2:3"). Any thread.
int  about_get(const char *imdb, TitleAbout *out);          // 0 = nothing known
// Asks for what is missing: the synopsis too, or only the genres and the length. Costs
// nothing when it is known or was asked for. `first` = before the ones already waiting.
void about_ask(const char *imdb, const char *kind, int synopsis, int first);
// "movie": {...} or "show": {...} of a Trakt answer with extended=full.
void about_trakt(const char *imdb, int series2, const char *block, const char *end_pos);
void about_save(void);         // after a batch of those. Not for the drawing thread
unsigned about_gen(void);      // changes when something new is known

// Fills in what the item does not say: genre, year and length, synopsis, rating. 1 = it did.
int  about_fill(CatItem *c);
// The minutes at the end of a catalog's "2024  ·  1h 52min", "48 min", "112 min". 0 = none. Pure.
int  about_minutes(const char *meta);
#endif
