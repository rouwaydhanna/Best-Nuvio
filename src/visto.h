// "MARK AS WATCHED" FOR ALL LINKED DESTINATIONS.
//
// The owner's request: "o mark as watch tem que funcionar tanto no nuvio, como no
// simkl. parece que sem o traktv nao ta dando o watched". It was true in two
// places, measured in the code of 226af57:
//   - ctxmenu.c (OP_ASSISTIDO) called only trakt_assistido_tipo, which without Trakt
//     returns 0 ("[trakt] historico recusado: Trakt desligado") and the modal
//     went to CTX_FALHA: nothing local, nothing on the account, nothing on Simkl;
//   - the episode batch (episodios.c) went to Trakt and the account, never to Simkl, and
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
//   Account  sync_push|delete_watched_items          (syncprog.c, if logged in)
// With more than one linked it goes to all of them. The WHOLE TITLE's Trakt remains in
// trakt_assistido_tipo (ctxmenu.c depends on its state); here Trakt only
// enters the episode batch, with the same function and the same body as before.
#ifndef NV_VISTO_H
#define NV_VISTO_H
#include "vistoep.h"

enum { VISTO_TRAKT = 1, VISTO_SIMKL = 2, VISTO_CONTA = 4 };

// Bits of what is linked RIGHT NOW.
int visto_destinos(void);

// Episode batch, on a thread. 1 when the thread left (or there was no destination); 0 on
// an invalid argument. `destinos` is a mask of VISTO_*.
int visto_episodios(const char *imdb, const char *tipo, const VistoPar *pares,
                    int n, int visto, int destinos);
// The same, SYNCHRONOUS — for the test and for whoever is already on a thread.
int visto_episodios_ja(const char *imdb, const char *tipo, const VistoPar *pares,
                       int n, int visto, int destinos);

// Whole title (movie or series), on a thread. VISTO_TRAKT is IGNORED here: see the
// header. `temporadas` (numbers) only matters for unmarking a series on Simkl.
int visto_titulo(const char *imdb, const char *tipo, const int *temporadas,
                 int nt, int visto, int destinos);
int visto_titulo_ja(const char *imdb, const char *tipo, const int *temporadas,
                    int nt, int visto, int destinos);

#endif
