// GUEST STARS of one episode (TMDB /tv/{id}/season/{s}/episode/{e}/credits,
// guest_stars): the one-off roles of that episode, shown under the show's
// main cast in the player's Cast panel. One request per episode on its own
// thread; nothing is shown when TMDB has no key, no network or no guests.
#ifndef NV_GUESTS_H
#define NV_GUESTS_H

#define GUESTS_MAX 16

typedef struct {
  char name_str[64];
  char role[64];
  char photo[512];   // https://image.tmdb.org/t/p/w185/... or empty
  long tmdb;        // TMDB person id
} Guest;

// Asks (idempotent) for the guest stars of `imdb` S`temp`E`ep`. `tmdbTv` is
// the show's TMDB id when the catalog knows it, else 0 (found by IMDb id).
// Two episodes are kept, the ones asked for last: the one that plays and the one after it.
void guests_request(const char *imdb, long tmdbTv, int temp, int ep);
// Copies up to `max` guests of exactly that episode into `out`; 0 while the
// answer has not arrived or for another episode. Any thread.
int guests_copy(const char *imdb, int temp, int ep, Guest *out, int max);

// Who directed exactly that episode ("" while unknown): it comes in the same answer.
void guests_director(const char *imdb, int temp, int ep, char *dst, unsigned size);
// Who did `job2` ("Director") in a credits response: "Lana Wachowski, Lilly Wachowski", two
// at most. A film's credits have the same shape. Pure, for tests.
void guests_crew_read(const char *json, const char *job2, char *dst, unsigned size);

// Installs a ready answer for that episode, as if TMDB had sent it (tests and
// the offline preview: TMDB is not reachable there).
void guests_set(const char *imdb, int temp, int ep, const Guest *g, int m);

// Parses a credits response; returns how many guests with a name it found.
// Pure, for tests.
int guests_read(const char *json, Guest *out, int max);
#endif
