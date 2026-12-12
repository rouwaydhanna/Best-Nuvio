// WATCH HISTORY for the Schedule screen (agendaui.c): what the owner watched
// most recently, movies and episodes, newest first, from Trakt's history
// (/sync/history, the same list as the "History" page on trakt.tv).
//
// Roro, 12/12/2026: "history tracking ... part of the vertical schedule flow:
// instead of scrolling down for upcoming movies and episodes you can scroll up
// for movies and episodes you've seen most recently". Not a Home row.
//
// One worker thread, started by historico_pedir() (the Schedule calls it on
// opening). The UI reads a snapshot with historico_copiar() whenever
// historico_versao() changes. No Trakt link = HIST_SEM_CONTA and no request.
#ifndef NV_HISTORICO_H
#define NV_HISTORICO_H
#include <stddef.h>

#define HIST_MAX 40

typedef struct {
  int  filme;             // 1 = movie, 0 = episode
  char imdb[24];          // movie or SHOW id: "tt..." or "tmdb:<n>"
  char titulo[160];       // movie title / show title
  char nomeEp[120];       // episode title ("" for movies)
  int  temporada, episodio;
  int  ano;               // movie/show year, 0 = unknown
  int  duracao;           // runtime in minutes, 0 = unknown
  char data[12];          // LOCAL day it was watched, ISO "2026-12-11"
  char hora[8];           // LOCAL time, "21:40"
  long long quandoMs;     // watched_at, UTC ms
} HistItem;

typedef enum {
  HIST_SEM_CONTA = 0,     // Trakt not linked
  HIST_CARREGANDO,        // first read in flight
  HIST_PRONTO,
  HIST_ERRO               // last read failed (the previous list, if any, stays)
} HistEstado;

// Starts a read when Trakt is linked and the last one is older than 2 minutes.
void historico_pedir(void);
int  historico_versao(void);
int  historico_estado(void);
int  historico_copiar(HistItem *v, int max);

// Parser of one /sync/history page (pure; exposed for tests). Repeats of the
// same movie / episode keep only the newest play. Returns the count.
int historico_ler(const char *corpo, HistItem *v, int max);

// Captures/tests only: installs the list parsed from `corpo` as if Trakt had
// answered (no network).
void historico_definir_teste(const char *corpo);

#endif
