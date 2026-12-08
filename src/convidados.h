// GUEST STARS of one episode (TMDB /tv/{id}/season/{s}/episode/{e}/credits,
// guest_stars): the one-off roles of that episode, shown under the show's
// main cast in the player's Cast panel. One request per episode on its own
// thread; nothing is shown when TMDB has no key, no network or no guests.
#ifndef NV_CONVIDADOS_H
#define NV_CONVIDADOS_H

#define CONVIDADOS_MAX 16

typedef struct {
  char nome[64];
  char papel[64];
  char foto[512];   // https://image.tmdb.org/t/p/w185/... or empty
  long tmdb;        // TMDB person id
} Convidado;

// Asks (idempotent) for the guest stars of `imdb` S`temp`E`ep`. `tmdbTv` is
// the show's TMDB id when the catalog knows it, else 0 (found by IMDb id).
void convidados_pedir(const char *imdb, long tmdbTv, int temp, int ep);
// Copies up to `max` guests of exactly that episode into `out`; 0 while the
// answer has not arrived or for another episode. Any thread.
int convidados_copiar(const char *imdb, int temp, int ep, Convidado *out, int max);

// Installs a ready answer for that episode, as if TMDB had sent it (tests and
// the offline preview: TMDB is not reachable there).
void convidados_definir(const char *imdb, int temp, int ep, const Convidado *g, int m);

// Parses a credits response; returns how many guests with a name it found.
// Pure, for tests.
int convidados_ler(const char *json, Convidado *out, int max);
#endif
