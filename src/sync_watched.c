#include "sync_progress.h"
#include "watched_ep.h"
#include "progress.h"
#include "session.h"
#include "profiles.h"
#include "jsw.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int ok2xx(const char *r,int st){return r && st>=200 && st<300;}
int syncep_push(const char *imdb, const char *kind,
                    const WatchedPair *pairs, int count, int watched) {
  Jsw w;
  char *r, id[24];
  int i, st = 0, ok;
  long long now;
  if (!imdb || !imdb[0] || !pairs || count < 1) return 0;
  for (i = 0; imdb[i] && imdb[i] != ':' && i < (int)sizeof id - 1; i++) id[i] = imdb[i];
  id[i] = 0;
  if (!id[0]) return 0;
  now = prog_now_ms();

  jsw_start(&w);
  jsw_obj_ini(&w);
  // O PERFIL VAI NO CORPO, como no web (watchedItemsSyncService.js manda
  // p_profile_id no push E no delete). Sem ele a linha caia no perfil padrao
  // do servidor, nao no da pessoa que marcou.
  jsw_ci(&w, "p_profile_id", profiles_active());
  jsw_key(&w, watched ? "p_items" : "p_keys");
  jsw_arr_ini(&w);
  for (i = 0; i < count; i++) {
    jsw_obj_ini(&w);
    jsw_cs(&w, "content_id", id);
    if (watched) {
      jsw_cs(&w, "content_type", kind && kind[0] ? kind : "series");
      jsw_ci(&w, "watched_at", now);
    }
    jsw_ci(&w, "season", pairs[i].season);
    jsw_ci(&w, "episode", pairs[i].episode2);
    jsw_obj_end(&w);
  }
  jsw_arr_end(&w);
  jsw_obj_end(&w);

  r = session_rpc(watched ? "sync_push_watched_items" : "sync_delete_watched_items",
                 jsw_text_final(&w), &st);
  jsw_free(&w);
  ok = ok2xx(r, st);
  free(r);
  printf("[sync] %s %d episodes of %s in the account -> %s (HTTP %d)\n",
         watched ? "mark" : "unmark", count, id, ok ? "ok" : "failed", st);
  fflush(stdout);
  return ok;
}

// O TITULO INTEIRO NA CONTA: a linha de watched_items com season/episode
// nulos, que e o que o web grava para filme (toRemoteItem) e o que
// account_lib_apply_watched le como "titulo visto" (temporada e episodio 0).
// Mesma tabela e mesmas duas RPCs dos episodios; nenhuma tabela nova. Delete e
// so {content_id}, a forma de toDeleteKey para linha sem temporada.
int sync_watched_title(const char *imdb, const char *kind, int watched) {
  Jsw w;
  char *r, id[24];
  int i, st = 0, ok;
  if (!imdb || imdb[0] != 't') return 0;
  for (i = 0; imdb[i] && imdb[i] != ':' && i < (int)sizeof id - 1; i++) id[i] = imdb[i];
  id[i] = 0;
  jsw_start(&w);
  jsw_obj_ini(&w);
  jsw_ci(&w, "p_profile_id", profiles_active());
  jsw_key(&w, watched ? "p_items" : "p_keys");
  jsw_arr_ini(&w);
  jsw_obj_ini(&w);
  jsw_cs(&w, "content_id", id);
  if (watched) {
    jsw_cs(&w, "content_type", kind && !strcmp(kind, "series") ? "series" : "movie");
    jsw_cs(&w, "title", "");
    jsw_key(&w, "season");  jsw_null(&w);
    jsw_key(&w, "episode"); jsw_null(&w);
    jsw_ci(&w, "watched_at", prog_now_ms());
  }
  jsw_obj_end(&w);
  jsw_arr_end(&w);
  jsw_obj_end(&w);
  r = session_rpc(watched ? "sync_push_watched_items" : "sync_delete_watched_items",
                 jsw_text_final(&w), &st);
  jsw_free(&w);
  ok = ok2xx(r, st);
  free(r);
  printf("[sync] %s title %s in the account -> %s (HTTP %d)\n",
         watched ? "mark" : "unmark", id, ok ? "ok" : "failed", st);
  fflush(stdout);
  return ok;
}

