// Profile of a cast PERSON and their filmography.
//
// It's the web app's `openCastDetail` (metaDetailsScreen.js:6165), which opens the screen
// castDetailScreen with TMDB's /person/<id>?append_to_response=combined_credits.
// The port showed the cast and stopped there: clicking a face led
// nowhere.
#ifndef NV_PERSON_H
#define NV_PERSON_H

#define PES_BEST 24   // the best known of them...
#define PES_MAX  48   // ...and after those whatever else has been watched here

// One acting credit, as TMDB lists it. `episodes`: in how many of a show's they appear.
// `order`: the place in a film's cast, 0 = the lead, -1 = not said. `id`: the credit's own.
typedef struct {
  char t[120], p[80], y[8], po[160], im[16];   // title, character, year, poster, IMDb id
  long tmdb;
  char kind[8];                                // "movie" or "tv"
  double pop;
  int votes, episodes, order;
  char id[26];
} PersonCredit;
// Reads /person/{id}/combined_credits (or a /person with them inside): every role that is
// one, in TMDB's order. Talk shows, news and "Self" are left out; a title with two
// characters is there twice. Returns how many. Pure.
int person_credits_read(const char *json, PersonCredit *out, int max);

// Requests the profile of `tmdbId`. Doesn't block. Repeating with the same id doesn't redo it.
void person_request(long tmdbId, const char *nameKnown, const char *photo);

// 1 when there is already something to draw.
int  person_ready(void);
// 1 ready, 0 still loading, -1 the lookup failed (asking again retries).
int  person_state(void);
// Tests and preview: reads a TMDB /person?append_to_response=combined_credits
// reply as if it had come from the network. Returns the credits kept.
int  person_set_json(long tmdbId, const char *nameKnown, const char *json);
// 1 when a credit's character is the person themself ("Self", "Herself - Guest").
int  person_role_eh_si_same(const char *role);
const char *person_name(void);
const char *person_photo(void);
const char *person_bio(void);
// "Atuacao", "Direcao"... TMDB's known_for_department, translated.
const char *person_area(void);

// Filmography, already sorted by popularity (the same order as the web).
int  person_n_credits(void);
const char *person_credit_title(int i);
const char *person_credit_role(int i);
const char *person_credit_year(int i);
const char *person_credit_poster(int i);
// The title's IMDb id, when TMDB provides it; empty when not. Without it there is no
// way to open the title page, so the card stays as information only.
const char *person_credit_imdb(int i);
// The title's id on TMDB and "movie"/"tv". The combined_credits credit does NOT bring
// imdb_id; it's by these two that one gets to the id Cinemeta understands.
long person_credit_tmdb(int i);
const char *person_credit_kind(int i);

#endif
