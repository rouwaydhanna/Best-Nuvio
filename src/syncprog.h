// Playback progress <-> account (sync_pull_watch_progress /
// sync_push_watch_progress). Separate from sync.c to have a test without bringing up the
// whole cycle: the three functions only depend on sessao_rpc, progresso.c and the
// catalog, and all three can be doubled.
//
// Row format, the SAME as the web app (watchProgressSyncService.js):
//   content_id (bare title), content_type movie|series,
//   video_id ("__nuvio_episode__:S:E" for a series, content_id for a movie),
//   season/episode (null for a movie), position/duration in MS,
//   last_watched in ms, progress_key "tt123_s4e9" | "tt123".
// This is where this app diverged (PLANO-PROGRESSO.md 1.1, 1.2, 1.7).
#include "vistoep.h"
#ifndef NV_SYNCPROG_H
#define NV_SYNCPROG_H

// SYNC THREAD. Pulls the active profile's rows into an internal box. Applies
// nothing: applying touches progresso.c and the catalog, which belong to the main
// thread. Returns how many rows came; -1 on a network error.
int  syncprog_puxar(void);

// SYNC THREAD. Pushes the active profile's PENDING rows. Empty never becomes a
// push. On 2xx, marks the sent keys as pushed. Returns how many it
// sent; -1 on error.
int  syncprog_empurrar(void);

// MAIN THREAD. Applies the pulled box: prog_aplicar_remoto decides (local pending
// wins; otherwise the newest), and what it accepted goes to the catalog item
// when the title is there. Empties the box. Returns how many rows the
// progress accepted; `casaram`, if not NULL, receives how many of those found
// an item in the catalog.
int  syncprog_aplicar(int *casaram);

// How many rows are in the box (for the settings screen summary).
int  syncprog_puxadas(void);

// Empties the box without applying (logout).
// Deletes a progress entry IN THE ACCOUNT (sync_delete_watch_progress), by the
// prog_chave key. See the long note in syncprog.c.
int  syncprog_remover(const char *chave);
// Marks (visto=1) or unmarks (0) a batch of episodes IN THE ACCOUNT, in a single RPC.
// Push carries full items, delete carries keys — different forms, see the note
// in syncprog.c. SYNCHRONOUS, like the rest of this module.
int  syncep_empurrar(const char *imdb, const char *tipo,
                     const VistoPar *pares, int qtd, int visto);
// The whole title (movie, or series without episode) in the account: row with
// null season/episode. SYNCHRONOUS. See the note in syncprog.c.
int  syncvisto_titulo(const char *imdb, const char *tipo, int visto);
void syncprog_esquecer(void);

#endif
