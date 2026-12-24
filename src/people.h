// PEOPLE BY NAME, for Find's search (Roro, 2026-12-24): "Pedro Pascal" or "Nolan" finds the
// person, and everything they play in or made. The lookups are TMDB's.
//
// people_ask is for the drawing thread and never waits: the answer is in people_found some
// moments later. people_titles BLOCKS and is for Find's worker.
#ifndef NV_PEOPLE_H
#define NV_PEOPLE_H
#include "showcase.h"

#define PEOPLE_HITS 12
typedef struct {
  long tmdb;
  char name[80], photo[200];
  char job[12];                // "Actor", "Director"..., in English: goes through i18n
  char known[128];             // the title they are best known for
  int  votes;                  // of that title: how well known the person is
} PersonHit;

// `term` as search_normalize leaves it; "" forgets. The same text again costs nothing.
void people_ask(const char *term);
int  people_waiting(void);                   // 1 while the last thing asked has no answer yet
unsigned people_gen(void);                   // changes with every answer
int  people_found(PersonHit *out, int max);  // of the last answer

// How well a name fits what was typed, both normalized: 0 it is the name, 1 the name
// begins with it, 2 a later word of the name does, 3 no. Dots, hyphens and spaces do not count:
// there are none on the keyboard for "J.J. Abrams".
int  people_rank(const char *name, const char *term);

// Page 1, 2, 3... of what the person plays in or made, the best known first, with the IMDb
// ids. `kind`: 0 both, 1 movies, 2 shows. BLOCKS; returns how many `*out` holds (free() it).
// `total`: how many there are in all. `later`: how many of those after this page were watched here.
#define PEOPLE_PAGE 30
int  people_titles(long tmdb, int kind, int page, ShowcaseItem **out, int *total, int *later);

// Pure, for the tests: /search/person and /person/{id}/combined_credits.
int  people_read(const char *json, PersonHit *out, int max);
int  people_credits(const char *json, ShowcaseItem **out);
#endif
