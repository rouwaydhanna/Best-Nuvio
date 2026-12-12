#include "watched.h"
#include "trakt.h"
#include "simkl.h"
#include "sync_progress.h"
#include "session.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Batch cap: the same as Simkl's, which is the smallest of the three (Trakt accepts 256
// since this same fix; the account has no cap on the client).
#define VT_BATCH SMK_BATCH_MAX
#define VT_TEMPS 64

int watched_dests(void) {
  return (trakt_active() ? WATCHED_TRAKT : 0) |
         (simkl_active() ? WATCHED_SIMKL : 0) |
         (session_logged_in() ? WATCHED_ACCOUNT : 0);
}

int watched_episodes_already(const char *imdb, const char *kind, const WatchedPair *pairs,
                       int n, int watched, int dests) {
  int ok = 1;
  if (!imdb || !imdb[0] || !pairs || n < 1) return 0;
  if (n > VT_BATCH) n = VT_BATCH;
  // Order: Trakt, Simkl, account. None depends on the other; one failing does not
  // stop the following ones (each says in the log what happened).
  if (dests & WATCHED_TRAKT) ok &= trakt_episodes_mark(imdb, pairs, n, watched) ? 1 : 0;
  if (dests & WATCHED_SIMKL) ok &= simkl_episodes_mark(imdb, pairs, n, watched) ? 1 : 0;
  if (dests & WATCHED_ACCOUNT) ok &= syncep_push(imdb, kind, pairs, n, watched) ? 1 : 0;
  return ok;
}

int watched_title_already(const char *imdb, const char *kind, const int *seasons,
                    int nt, int watched, int dests) {
  int ok = 1;
  if (!imdb || !imdb[0]) return 0;
  if (dests & WATCHED_SIMKL) ok &= simkl_title_mark(imdb, kind, seasons, nt, watched) ? 1 : 0;
  if (dests & WATCHED_ACCOUNT) ok &= sync_watched_title(imdb, kind, watched) ? 1 : 0;
  return ok;
}

// THE COPY BELONGS TO THE THREAD: the caller may have had the CatItem swapped out of its block by
// discovery before the thread reads it (same reason as the Envio in episodes.c).
typedef struct {
  char imdb[24], kind[12];
  WatchedPair pairs[VT_BATCH];
  int temps[VT_TEMPS];
  int n, nt, watched, dests, title_text;
} Send;

static void *thread(void *u) {
  Send *e = (Send *)u;
  if (e->title_text) watched_title_already(e->imdb, e->kind, e->temps, e->nt, e->watched, e->dests);
  else watched_episodes_already(e->imdb, e->kind, e->pairs, e->n, e->watched, e->dests);
  free(e);
  return NULL;
}

static int launch(Send *e) {
  pthread_t t;
  if (pthread_create(&t, NULL, thread, e) != 0) { free(e); return 0; }
  pthread_detach(t);
  return 1;
}

int watched_episodes(const char *imdb, const char *kind, const WatchedPair *pairs,
                    int n, int watched, int dests) {
  Send *e;
  if (!imdb || !imdb[0] || !pairs || n < 1) return 0;
  if (!dests) return 1;   // local only: there is nothing to send
  e = (Send *)calloc(1, sizeof *e);
  if (!e) return 0;
  if (n > VT_BATCH) n = VT_BATCH;
  snprintf(e->imdb, sizeof e->imdb, "%s", imdb);
  snprintf(e->kind, sizeof e->kind, "%s", kind && kind[0] ? kind : "series");
  memcpy(e->pairs, pairs, sizeof(WatchedPair) * (size_t)n);
  e->n = n; e->watched = watched; e->dests = dests;
  return launch(e);
}

int watched_title(const char *imdb, const char *kind, const int *seasons,
                 int nt, int watched, int dests) {
  Send *e;
  dests &= ~WATCHED_TRAKT;
  if (!imdb || !imdb[0]) return 0;
  if (!dests) return 1;
  e = (Send *)calloc(1, sizeof *e);
  if (!e) return 0;
  snprintf(e->imdb, sizeof e->imdb, "%s", imdb);
  snprintf(e->kind, sizeof e->kind, "%s", kind && kind[0] ? kind : "movie");
  if (seasons && nt > 0) {
    if (nt > VT_TEMPS) nt = VT_TEMPS;
    memcpy(e->temps, seasons, sizeof(int) * (size_t)nt);
    e->nt = nt;
  }
  e->watched = watched; e->dests = dests; e->title_text = 1;
  return launch(e);
}
