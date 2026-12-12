// "MARK AS WATCHED" FOR ALL LINKED DESTINATIONS.
//
// The owner's request: "o mark as watch tem que funcionar tanto no nuvio, como no
// simkl. parece que sem o traktv nao ta dando o watched". It was true in two
// places, measured in the code of 226af57:
//   - ctxmenu.c (OP_WATCHED) called only trakt_watched_kind, which without Trakt
//     returns 0 ("[trakt] historico recusado: Trakt desligado") and the modal
//     went to CTX_CRASH: nothing local, nothing on the account, nothing on Simkl;
//   - the episode batch (episodes.c) went to Trakt and the account, never to Simkl, and
//     the "whole season" came out of the vistoep map — which without Trakt only knows
//     what has already been watched, so the season became "0 episodios".
//
// This module is the only place that knows WHICH destinations exist. Each screen changes
// the local state at once and calls from here; the send goes on a thread because the three writes
// are synchronous and each one can take a 20 s timeout.
//
// DESTINATIONS:
//   Trakt  POST /sync/history[/remove]           (trakt.c, if enabled)
//   Simkl  POST /sync/history[/remove]           (simkl.c, if linked)
//   Account  sync_push|delete_watched_items          (sync_progress.c, if logged in)
// With more than one linked it goes to all of them. The WHOLE TITLE's Trakt remains in
// trakt_watched_kind (ctxmenu.c depends on its state); here Trakt only
// enters the episode batch, with the same function and the same body as before.
#ifndef NV_WATCHED_H
#define NV_WATCHED_H
#include "watched_ep.h"

enum { WATCHED_TRAKT = 1, WATCHED_SIMKL = 2, WATCHED_ACCOUNT = 4 };

// Bits of what is linked RIGHT NOW.
int watched_dests(void);

// Episode batch, on a thread. 1 when the thread left (or there was no destination); 0 on
// an invalid argument. `destinos` is a mask of VISTO_*.
int watched_episodes(const char *imdb, const char *kind, const WatchedPair *pairs,
                    int n, int watched, int dests);
// The same, SYNCHRONOUS — for the test and for whoever is already on a thread.
int watched_episodes_already(const char *imdb, const char *kind, const WatchedPair *pairs,
                       int n, int watched, int dests);

// Whole title (movie or series), on a thread. WATCHED_TRAKT is IGNORED here: see the
// header. `temporadas` (numbers) only matters for unmarking a series on Simkl.
int watched_title(const char *imdb, const char *kind, const int *seasons,
                 int nt, int watched, int dests);
int watched_title_already(const char *imdb, const char *kind, const int *seasons,
                    int nt, int watched, int dests);

#endif
