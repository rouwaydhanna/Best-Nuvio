#include "syncprog.h"
#include "vistoep.h"
#include "progresso.h"
#include "catalogo.h"
#include "sessao.h"
#include "perfis.h"
#include "dados.h"
#include "js.h"
#include "jsw.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define SP_MAX PROG_MAX
#define PREFIXO_EPISODIO "__nuvio_episode__:"
// The web does not sync a title shorter than one minute (MIN_PROGRESS_SYNC_DURATION_MS).
#define DUR_MINIMA_SEG 60.0

static ProgRegistro caixa[SP_MAX];
static int nCaixa;

static int ok2xx(const char *r, int st) { return r && st >= 200 && st < 300; }


// updated_at beats last_watched, as in the web's rowFreshness. A number may
// come in seconds or in ms (mapProgressRow handles both); text is ISO.
static long long lerInstanteMs(const char *p, const char *f) {
  static const char *chaves[] = { "updated_at", "last_watched", "last_watched_at" };
  unsigned i;
  for (i = 0; i < sizeof chaves / sizeof *chaves; i++) {
    char txt[64];
    double v;
    // Text first: js_num accepts a quoted value and would read "2026-09-04T..."
    // as 2026. An ISO date has '-' or 'T'; a quoted number does not.
    if (js_texto(p, f, chaves[i], txt, sizeof txt) && txt[0]) {
      if (strchr(txt, '-') || strchr(txt, 'T')) { long long ms = js_ms_iso(txt); if (ms > 0) return ms; continue; }
      v = strtod(txt, NULL);
    } else {
      v = js_num(p, f, chaves[i], -1.0);
    }
    if (v > 0) return v > 1000000000000.0 ? (long long)v : (long long)(v * 1000.0);
  }
  return 0;
}

static int lerInteiroAlternativo(const char *p, const char *f,
                                const char *principal, const char *alternativo) {
  int v = (int)js_num(p, f, principal, -1);
  return v >= 0 ? v : (int)js_num(p, f, alternativo, -1);
}

int syncprog_puxar(void) {
  Jsw w;
  char *r;
  int st = 0, k = 0;
  const char *p;

  jsw_iniciar(&w);
  jsw_obj_ini(&w);
  jsw_ci(&w, "p_profile_id", perfis_ativo());
  jsw_obj_fim(&w);
  r = sessao_rpc("sync_pull_watch_progress", jsw_texto_final(&w), &st);
  jsw_livre(&w);
  if (!ok2xx(r, st)) { free(r); return -1; }

  for (p = js_raiz_array(r); p && k < SP_MAX; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p);
    ProgRegistro *d = &caixa[k];
    double pos, dur, legadoDur;
    char id[40];
    if ((!js_texto(p, f, "content_id", id, sizeof id) || !id[0]) &&
        (!js_texto(p, f, "contentId", id, sizeof id) || !id[0])) continue;
    // Nuvio accepts position_ms/duration_ms and position/duration. The fields
    // without a suffix already came in ms and, in historical rows, also in seconds.
    pos = js_num(p, f, "position_ms", -1.0);
    dur = js_num(p, f, "duration_ms", -1.0);
    legadoDur = js_num(p, f, "duration", 0);
    if (pos < 0) {
      pos = js_num(p, f, "position", 0);
      // Nuvio also reads historical rows in seconds. Infer the unit
      // from the whole pair, so as not to turn 30 s into 30 ms.
      if (dur < 0 && legadoDur > 0 && legadoDur <= 8.0 * 60.0 * 60.0)
        pos *= 1000.0;
    }
    if (dur < 0) {
      dur = legadoDur;
      if (dur > 0 && dur <= 8.0 * 60.0 * 60.0) dur *= 1000.0;
    }
    pos /= 1000.0;
    dur /= 1000.0;
    memset(d, 0, sizeof *d);
    // content_id may come composite from an old client ("tt123:4:9"): cut it,
    // and take the season/episode from there if the columns do not come.
    { int tI = 0, eI = 0;
      prog_content_id(d->contentId, sizeof d->contentId, id, &tI, &eI);
      d->temporada = lerInteiroAlternativo(p, f, "season", "season_number");
      d->episodio  = lerInteiroAlternativo(p, f, "episode", "episode_number");
      { char video[72] = "", idVideo[40] = "";
        int tV = 0, eV = 0;
        js_texto(p, f, "video_id", video, sizeof video);
        prog_content_id(idVideo, sizeof idVideo, video, &tV, &eV);
        // Some clients save the arc's card as content_id (tmdb:...),
        // but the episode played uses the main series in video_id.
        // The latter is the identity the addons accept for /meta and /stream.
        if (tV >= 0 && eV > 0 && !strncmp(idVideo, "tt", 2) &&
            strlen(idVideo) > 6 &&
            strspn(idVideo + 2, "0123456789") == strlen(idVideo + 2) &&
            strcmp(idVideo, d->contentId)) {
          snprintf(d->contentId, sizeof d->contentId, "%s", idVideo);
          d->temporada = tV; d->episodio = eV;
        } else if (d->episodio <= 0) {
          if (sscanf(video, "__nuvio_episode__:%d:%d", &tV, &eV) == 2 && eV > 0) {
            d->temporada = tV; d->episodio = eV;
          } else { d->temporada = tI; d->episodio = eI; }
        }
      } }
    if (d->episodio <= 0) { d->temporada = 0; d->episodio = 0; }
    if (d->temporada < 0) d->temporada = 0;
    // Nuvio may store a paused episode with a position but without duration.
    // We do not know the percentage until the runtime arrives from the metadata; the absolute
    // position still lets us resume exactly where the person stopped.
    if (dur <= 1.0 && !(d->episodio > 0 && pos >= 60.0 && pos < 4.0 * 3600.0))
      continue;
    snprintf(d->tipo, sizeof d->tipo, "%s", d->episodio > 0 ? "series" : "movie");
    // The key is ALWAYS recomputed, never copied from the server: an old row
    // written by this same app carried "tt123:4:9" in progress_key, and adopting
    // that would perpetuate the duplicate we are fixing.
    prog_chave(d->chave, sizeof d->chave, d->contentId, d->temporada, d->episodio);
    d->posSeg = pos;
    d->durSeg = dur;
    d->lastWatchedMs = lerInstanteMs(p, f);
    d->pendente = 0;
    k++;
  }
  free(r);
  // Empty erases nothing: whoever consumes only applies what came.
  nCaixa = k;
  return k;
}

int syncprog_empurrar(void) {
  static ProgRegistro pend[PROG_MAX];
  static const char *chaves[PROG_MAX];
  Jsw w;
  char *r;
  int n, i, k = 0, st = 0;

  n = prog_pendentes(pend, PROG_MAX);
  if (n <= 0) return 0;   // vazio nunca vira push; delecao tem RPC propria

  jsw_iniciar(&w);
  jsw_obj_ini(&w);
  jsw_ci(&w, "p_profile_id", perfis_ativo());
  jsw_cs(&w, "p_origin_client_id", dados_cliente_id());
  jsw_chave(&w, "p_entries");
  jsw_arr_ini(&w);
  for (i = 0; i < n; i++) {
    const ProgRegistro *p = &pend[i];
    char video[64];
    if (p->durSeg < DUR_MINIMA_SEG) continue;   // noise: the web does not send it either
    if (p->episodio > 0) snprintf(video, sizeof video, PREFIXO_EPISODIO "%d:%d", p->temporada, p->episodio);
    else                 snprintf(video, sizeof video, "%s", p->contentId);
    jsw_obj_ini(&w);
    jsw_cs(&w, "content_id", p->contentId);
    jsw_cs(&w, "content_type", p->tipo);
    jsw_cs(&w, "video_id", video);
    if (p->episodio > 0) { jsw_ci(&w, "season", p->temporada); jsw_ci(&w, "episode", p->episodio); }
    else                 { jsw_chave(&w, "season"); jsw_nulo(&w);
                           jsw_chave(&w, "episode"); jsw_nulo(&w); }
    jsw_ci(&w, "position", (long long)(p->posSeg * 1000.0));
    jsw_ci(&w, "duration", (long long)(p->durSeg * 1000.0));
    jsw_ci(&w, "last_watched", p->lastWatchedMs > 0 ? p->lastWatchedMs : prog_agora_ms());
    jsw_cs(&w, "progress_key", p->chave);
    jsw_obj_fim(&w);
    chaves[k++] = p->chave;
  }
  jsw_arr_fim(&w);
  jsw_obj_fim(&w);
  if (k == 0) { jsw_livre(&w); return 0; }
  r = sessao_rpc("sync_push_watch_progress", jsw_texto_final(&w), &st);
  jsw_livre(&w);
  if (!ok2xx(r, st)) {
    printf("[sync] push de progresso falhou (HTTP %d)\n", st);
    free(r);
    return -1;
  }
  free(r);
  // Only the keys that went: the player may have written another during the trip.
  prog_marcar_empurrados(chaves, k);
  return k;
}

// DELETES A PROGRESS ENTRY IN THE ACCOUNT. The other half of issue #22: without
// this, removing an item from "Continue watching" erased the local record and the
// account's entry brought it back on the next cycle, exactly as Trakt's
// did.
//
// `p_keys` is the progress key (prog_chave), the same one the push sends in
// `progress_key` — and not the content_id. Sending the id would delete all of the
// series' episodes.
int syncprog_remover(const char *chave) {
  Jsw w;
  char *r;
  int st = 0, ok;
  if (!chave || !chave[0]) return 0;
  jsw_iniciar(&w);
  jsw_obj_ini(&w);
  jsw_chave(&w, "p_keys");
  jsw_arr_ini(&w);
  jsw_str(&w, chave);
  jsw_arr_fim(&w);
  jsw_obj_fim(&w);
  r = sessao_rpc("sync_delete_watch_progress", jsw_texto_final(&w), &st);
  jsw_livre(&w);
  ok = ok2xx(r, st);
  free(r);
  printf("[sync] progresso removido da conta: %s -> %s (HTTP %d)\n",
         chave, ok ? "ok" : "falhou", st);
  fflush(stdout);
  return ok;
}

// MARKS OR UNMARKS A BATCH OF EPISODES IN THE ACCOUNT.
//
// The other half of the gesture: Trakt is optional, the Nuvio account not always, and whoever
// uses only the account also has to be able to mark an episode. One RPC for the
// whole batch, the same way as Trakt.
//
// THE TWO FORMS ARE DIFFERENT, and the contract rules (PLANO-CONTA-SYNC
// section 1.5): the push carries full ITEMS ({content_id, content_type, season,
// episode, watched_at}) and the delete carries KEYS ({content_id, season, episode}).
// Sending the push form in the delete would silently delete nothing.
int syncep_empurrar(const char *imdb, const char *tipo,
                    const VistoPar *pares, int qtd, int visto) {
  Jsw w;
  char *r, id[24];
  int i, st = 0, ok;
  long long agora;
  if (!imdb || !imdb[0] || !pares || qtd < 1) return 0;
  for (i = 0; imdb[i] && imdb[i] != ':' && i < (int)sizeof id - 1; i++) id[i] = imdb[i];
  id[i] = 0;
  if (!id[0]) return 0;
  agora = prog_agora_ms();

  jsw_iniciar(&w);
  jsw_obj_ini(&w);
  // THE PROFILE GOES IN THE BODY, as in the web (watchedItemsSyncService.js sends
  // p_profile_id in the push AND in the delete). Without it the row fell on the server's
  // default profile, not on the profile of the person who marked.
  jsw_ci(&w, "p_profile_id", perfis_ativo());
  jsw_chave(&w, visto ? "p_items" : "p_keys");
  jsw_arr_ini(&w);
  for (i = 0; i < qtd; i++) {
    jsw_obj_ini(&w);
    jsw_cs(&w, "content_id", id);
    if (visto) {
      jsw_cs(&w, "content_type", tipo && tipo[0] ? tipo : "series");
      jsw_ci(&w, "watched_at", agora);
    }
    jsw_ci(&w, "season", pares[i].temporada);
    jsw_ci(&w, "episode", pares[i].episodio);
    jsw_obj_fim(&w);
  }
  jsw_arr_fim(&w);
  jsw_obj_fim(&w);

  r = sessao_rpc(visto ? "sync_push_watched_items" : "sync_delete_watched_items",
                 jsw_texto_final(&w), &st);
  jsw_livre(&w);
  ok = ok2xx(r, st);
  free(r);
  printf("[sync] %s %d episodios de %s na conta -> %s (HTTP %d)\n",
         visto ? "marcar" : "desmarcar", qtd, id, ok ? "ok" : "falhou", st);
  fflush(stdout);
  return ok;
}

// THE WHOLE TITLE IN THE ACCOUNT: the watched_items row with null
// season/episode, which is what the web writes for a movie (toRemoteItem) and what
// contalib_aplicar_vistos reads as "watched title" (season and episode 0).
// Same table and same two RPCs as the episodes; no new table. Delete is
// just {content_id}, the form of toDeleteKey for a row without season.
int syncvisto_titulo(const char *imdb, const char *tipo, int visto) {
  Jsw w;
  char *r, id[24];
  int i, st = 0, ok;
  if (!imdb || imdb[0] != 't') return 0;
  for (i = 0; imdb[i] && imdb[i] != ':' && i < (int)sizeof id - 1; i++) id[i] = imdb[i];
  id[i] = 0;
  jsw_iniciar(&w);
  jsw_obj_ini(&w);
  jsw_ci(&w, "p_profile_id", perfis_ativo());
  jsw_chave(&w, visto ? "p_items" : "p_keys");
  jsw_arr_ini(&w);
  jsw_obj_ini(&w);
  jsw_cs(&w, "content_id", id);
  if (visto) {
    jsw_cs(&w, "content_type", tipo && !strcmp(tipo, "series") ? "series" : "movie");
    jsw_cs(&w, "title", "");
    jsw_chave(&w, "season");  jsw_nulo(&w);
    jsw_chave(&w, "episode"); jsw_nulo(&w);
    jsw_ci(&w, "watched_at", prog_agora_ms());
  }
  jsw_obj_fim(&w);
  jsw_arr_fim(&w);
  jsw_obj_fim(&w);
  r = sessao_rpc(visto ? "sync_push_watched_items" : "sync_delete_watched_items",
                 jsw_texto_final(&w), &st);
  jsw_livre(&w);
  ok = ok2xx(r, st);
  free(r);
  printf("[sync] %s titulo %s na conta -> %s (HTTP %d)\n",
         visto ? "marcar" : "desmarcar", id, ok ? "ok" : "falhou", st);
  fflush(stdout);
  return ok;
}

int syncprog_aplicar(int *casaram) {
  int i, aceitos = 0, noCatalogo = 0;
  for (i = 0; i < nCaixa; i++) {
    if (!prog_aplicar_remoto(&caixa[i])) continue;
    aceitos++;
    { int idx = cat_indice_por_imdb(caixa[i].contentId);
      if (idx >= 0) {
        cat_aplicar_progresso(idx, caixa[i].posSeg, caixa[i].durSeg,
                              caixa[i].temporada, caixa[i].episodio);
        noCatalogo++;
      } }
  }
  if (nCaixa)
    printf("[sync] progresso: %d linhas, %d aceitas, %d no catalogo\n", nCaixa, aceitos, noCatalogo);
  nCaixa = 0;
  if (casaram) *casaram = noCatalogo;
  return aceitos;
}

int  syncprog_puxadas(void) { return nCaixa; }
void syncprog_esquecer(void) { nCaixa = 0; }
