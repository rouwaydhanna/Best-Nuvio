#include "about.h"
#include "trakt.h"
#include "trakt_map.h"
#include "watched_ep.h"
#include "settings.h"
#include "art_metahub.h"
#include "discovery.h"
#include "jsw.h"
#include "lang.h"
#include "net.h"
#include "profiles.h"
#include "progress.h"
#include "js.h"
#include "air_date.h"
#include "cloud.h"
#include "data.h"
#include "cw_order.h"
#include "rewatch.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>

#define CINEMETA "https://v3-cinemeta.strem.io"

static char token[128], client[80];
static int  on;

// State of the last write started by the menu. A POST's body is not proof of
// success: Trakt also returns a body on 4xx. The consumer uses this state to
// only mirror the local intent after an HTTP 2xx.
enum { TK_OP_NONE, TK_OP_PENDING, TK_OP_CONFIRMED, TK_OP_CRASH };
enum { TK_OP_LIST = 1, TK_OP_HISTORY = 2 };
static volatile int listState, historyState;
static volatile int marksSoon;   // a token came: what waits for Trakt goes now, not at its hour

// Keeps the old contract (IMDb only) without losing the type when the item is
// already in the catalog. The episode suffix remains a fallback for old calls
// made before the catalog was built.
extern const char *cat_kind_by_imdb(const char *imdb);
extern void cat_history_set_id(const char *imdb, const char *kind, int watched);

static const char *kind_item(const char *kind, const char *imdb) {
  if (kind && (!strcmp(kind, "series") || !strcmp(kind, "show"))) return "series";
  if (kind && !strcmp(kind, "movie")) return "movie";
  return cat_kind_by_imdb(imdb);
}
static pthread_mutex_t lockList = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t lockHistory = PTHREAD_MUTEX_INITIALIZER;

static void stateWrite(volatile int *state, int value) {
  __atomic_store_n(state, value, __ATOMIC_RELEASE);
}

static int stateRead(const volatile int *state) {
  return __atomic_load_n(state, __ATOMIC_ACQUIRE);
}

// Small API internal to the port: the declaration stays in the consumer because
// the historical public contract of trakt_watchlist/trakt_watched is still
// void.
int trakt_op_state(int kind) {
  if (kind == TK_OP_LIST) return stateRead(&listState);
  if (kind == TK_OP_HISTORY) return stateRead(&historyState);
  return TK_OP_NONE;
}

int trakt_active(void) { return on; }

// See trakt.h. Written by the discovery thread, read by the Library.
static volatile int collectionState;
int trakt_collection_state(void) { return stateRead(&collectionState); }


// THE IDS OF THE WATCHLIST, so the Library can say where a saved title comes
// from: CatItem.inList mixes Trakt, the Nuvio account, Simkl and this TV.
// Replaced only by a complete answer, and kept in step with the "+" writes.
static pthread_mutex_t lockWl = PTHREAD_MUTEX_INITIALIZER;
typedef struct { char id[24]; char rel[12]; int noDay; long long ms; } WlId;
static WlId *wlIds;              // sorted by id
static int nWlIds, wlKnown;
static unsigned wlGen;
static char (*wlGone)[24];       // left the list since the last read, for trakt_watchlist_gone
static int nWlGone;

static int wlById(const void *a, const void *b) {
  return strcmp(((const WlId *)a)->id, ((const WlId *)b)->id);
}
static void wlForget(void) {
  pthread_mutex_lock(&lockWl);
  free(wlIds); wlIds = NULL; nWlIds = 0; wlKnown = 0;
  free(wlGone); wlGone = NULL; nWlGone = 0;
  __atomic_add_fetch(&wlGen, 1, __ATOMIC_RELEASE);
  pthread_mutex_unlock(&lockWl);
}
unsigned trakt_watchlist_gen(void) { return __atomic_load_n(&wlGen, __ATOMIC_ACQUIRE); }
// Takes ownership of `ids`.
static void wlStore(WlId *ids, int n) {
  int i;
  qsort(ids, (size_t)n, sizeof *ids, wlById);
  pthread_mutex_lock(&lockWl);
  // Only a real difference bumps the generation: this runs on every pass.
  if (!wlKnown || n != nWlIds || memcmp(ids, wlIds, sizeof *ids * (size_t)n)) {
    char (*gone)[24] = nWlIds ? realloc(wlGone, sizeof *gone * (size_t)(nWlGone + nWlIds)) : NULL;
    if (gone) {
      wlGone = gone;
      for (i = 0; i < nWlIds; i++)
        if (!bsearch(&wlIds[i], ids, (size_t)n, sizeof *ids, wlById))
          memcpy(wlGone[nWlGone++], wlIds[i].id, sizeof *wlGone);
    }
    __atomic_add_fetch(&wlGen, 1, __ATOMIC_RELEASE);
  }
  free(wlIds); wlIds = ids; nWlIds = n; wlKnown = 1;
  pthread_mutex_unlock(&lockWl);
}
// Under lockWl. "tt123:1:2" (an episode in progress) is the title "tt123".
static size_t wlIdLen(const char *imdb) {
  size_t p = !strncmp(imdb, "tmdb:", 5) ? 5 : 0;
  return p + strcspn(imdb + p, ":");
}
static int wlFind(const char *imdb) {
  WlId k, *at;
  size_t L = wlIdLen(imdb);
  if (!nWlIds || L >= sizeof k.id) return -1;
  memcpy(k.id, imdb, L); k.id[L] = 0;
  at = bsearch(&k, wlIds, (size_t)nWlIds, sizeof *wlIds, wlById);
  return at ? (int)(at - wlIds) : -1;
}
static void wlMark(const char *imdb, int add) {
  int i;
  pthread_mutex_lock(&lockWl);
  if (wlKnown) {
    i = wlFind(imdb);
    if (!add && i >= 0) {
      nWlIds--;
      memmove(&wlIds[i], &wlIds[i + 1], sizeof *wlIds * (size_t)(nWlIds - i));
    } else if (add && i < 0) {
      WlId *bigger = realloc(wlIds, sizeof *wlIds * (size_t)(nWlIds + 1));
      if (bigger) {
        wlIds = bigger;
        memset(&wlIds[nWlIds], 0, sizeof *wlIds);
        snprintf(wlIds[nWlIds].id, sizeof wlIds->id, "%.*s",
                 (int)wlIdLen(imdb), imdb);
        wlIds[nWlIds++].ms = (long long)time(NULL) * 1000LL;
        qsort(wlIds, (size_t)nWlIds, sizeof *wlIds, wlById);
      }
    }
  }
  pthread_mutex_unlock(&lockWl);
}
int trakt_in_watchlist(const char *imdb) {
  int r;
  if (!on || !imdb || !imdb[0]) return 0;
  pthread_mutex_lock(&lockWl);
  r = wlKnown ? wlFind(imdb) >= 0 : -1;
  pthread_mutex_unlock(&lockWl);
  return r;
}

int trakt_watchlist_count(void) {
  int r;
  pthread_mutex_lock(&lockWl);
  r = on && wlKnown ? nWlIds : -1;
  pthread_mutex_unlock(&lockWl);
  return r;
}

int trakt_watchlist_gone(char id[24]) {
  int r;
  pthread_mutex_lock(&lockWl);
  r = nWlGone > 0;
  if (r) memcpy(id, wlGone[--nWlGone], sizeof *wlGone);
  pthread_mutex_unlock(&lockWl);
  return r;
}

int trakt_watchlist_released(const char *imdb, char day[12]) {
  int i, r = 0;
  day[0] = 0;
  if (!on || !imdb || !imdb[0]) return 0;
  pthread_mutex_lock(&lockWl);
  i = wlFind(imdb);
  if (i >= 0) {
    snprintf(day, 12, "%s", wlIds[i].rel);
    r = day[0] ? 1 : wlIds[i].noDay ? -1 : 0;
  }
  pthread_mutex_unlock(&lockWl);
  return r;
}

long long trakt_watchlist_ms(const char *imdb) {
  long long ms = 0;
  int i;
  if (!on || !imdb || !imdb[0]) return 0;
  pthread_mutex_lock(&lockWl);
  i = wlFind(imdb);
  if (i >= 0) ms = wlIds[i].ms;
  pthread_mutex_unlock(&lockWl);
  return ms;
}


// Defined alongside trakt_social; declared here because trakt_set calls it.
void trakt_social_reevaluate(void);

// THE CREDENTIAL WAS REFUSED (HTTP 401). The 401 only reached the log — the
// screen kept saying "connected" and the owner only noticed when "Continue
// watching" did not come. The one who warns is the network layer
// (net_notify_401), because the 401 can come from any call — continue,
// history, extras. trakt_auth_step is the one that acts: it tries to renew
// through the stored refresh and, if the refresh died too, drops the state to
// invalid.
static volatile int credRefused;
static void noticeHttp401(const char *url) {
  // /oauth/* answers 401 for a bad APPLICATION credential — it is a problem of the
  // package, not of the user's session.
  //
  // .../activities IS ALSO NO PROOF OF ANYTHING. MEASURED on the LG with this
  // TV's good token: friends/activities and following/activities ALWAYS answer
  // 401 (the aggregated feed requires a scope this account does not have), while
  // sync/playback, sync/history and the lists answer 200 with the SAME token.
  // Since this warning fired on them, EVERY startup marked "credential
  // refused", spent the refresh token (which Trakt rotates on every use) and
  // even asked for a rebuild of the home. The honest fallback already exists in
  // socialByFollowed.
  if (!strstr(url, "api.trakt.tv") || strstr(url, "/oauth/") ||
      strstr(url, "/activities")) return;
  if (on && !stateRead(&credRefused)) {
    stateWrite(&credRefused, 1);
    printf("[trakt] HTTP 401: credential refused — renewal pending\n");
    fflush(stdout);
  }
}
int trakt_refused(void) { return stateRead(&credRefused); }

// The tables of the last read (defined further below, next to whoever fills
// them). The counters are here because trakt_forget zeroes them.
static int nUlt, nNextIds, nPlay;

void trakt_forget(void) {
  token[0] = 0;
  client[0] = 0;
  on = 0;
  stateWrite(&collectionState, TRAKT_COL_UNKNOWN);
  wlForget();
  // AND IT IS WHAT THE LAST READ LEFT BEHIND. Forgetting also applies on a
  // PROFILE SWITCH (trakt_auth_swap_profile), and there the "up next" and the
  // previous profile's playback ids would keep answering
  // trakt_e_a_follow/trakt_playback_remove for the new profile's cards.
  // Zeroing counters only shortens a sweep that the discovery thread may be
  // doing — it never makes it go past the end.
  nUlt = nNextIds = nPlay = 0;
  stateWrite(&credRefused, 0);
  trakt_social_reevaluate();
  printf("[trakt] credential forgotten\n");
}

int trakt_credential_same(const char *tk, const char *cli) {
  const char *c = (cli && *cli) ? cli : client;
  if (!on || !tk || !*tk || strlen(tk) >= sizeof token) return 0;
  return !strcmp(token, tk) && !strcmp(client, c);
}

int trakt_set(const char *tk, const char *cli) {
  if (!tk || !*tk) return 0;
  // Another token may be another account: its collection has not answered yet.
  if (strcmp(token, tk)) { stateWrite(&collectionState, TRAKT_COL_UNKNOWN); wlForget(); }
  snprintf(token, sizeof token, "%s", tk);
  if (cli && *cli) snprintf(client, sizeof client, "%s", cli);
  on = token[0] && client[0];
  // A NEW token clears the refusal mark — it is the same path through which the
  // renewal (traktauth) and the new pairing arrive.
  stateWrite(&credRefused, 0);
  marksSoon = 1;
  trakt_social_reevaluate();
  net_notify_401(noticeHttp401);
  printf("[trakt] account credential: %s\n",
         on ? "active" : "no app client id (see tools/env.sh)");
  return on;
}


int trakt_headers(const char **cab, char *aut, size_t nAut,
                     char *key2, size_t nKey) {
  if (!on) return 0;
  snprintf(aut, nAut, "Authorization: Bearer %s", token);
  snprintf(key2, nKey, "trakt-api-key: %s", client);
  cab[0] = aut; cab[1] = "trakt-api-version: 2"; cab[2] = key2; cab[3] = NULL;
  return 1;
}

// The APPLICATION's key, wherever it comes from. Two sources and in this order:
// this module's `cliente` (this TV's link, or art/trakt.txt) and, in its
// absence, the key compiled into the package that cloud.c keeps. The second is
// the one that matters here: it is the only one that exists in someone who never
// linked any account.
static const char *keyApp(void) {
  if (client[0]) return client;
  return cloud_trakt_client();
}

int trakt_headers_public(const char **cab, char *key2, size_t nKey) {
  const char *k = keyApp();
  if (!k || !k[0]) return 0;
  snprintf(key2, nKey, "trakt-api-key: %s", k);
  cab[0] = "trakt-api-version: 2"; cab[1] = key2; cab[2] = NULL;
  return 1;
}

int trakt_load(const char *dirArt) {
  char path_str[600], line[300], *tab;
  FILE *f;
  // A link made on THIS TV (trakt_auth_load, which runs earlier) beats the
  // package file. MEASURED: the development art/trakt.txt, with a token from
  // 08/31 already expired, overwrote the freshly authorized token on every
  // startup and everything Trakt went back to 401 — "I authorized and it still doesn't work".
  if (token[0]) { printf("[trakt] this profile's link kept; package file ignored\n"); return 1; }
  snprintf(path_str, sizeof path_str, "%s/trakt.txt", dirArt ? dirArt : ".");
  f = fopen(path_str, "r");
  if (!f) { printf("[trakt] no %s\n", path_str); return 0; }
  if (fgets(line, sizeof line, f)) {
    char *end_pos;
    tab = strchr(line, '\t');
    if (tab) {
      *tab = 0;
      snprintf(client, sizeof client, "%s", tab + 1);
      end_pos = client + strlen(client);
      while (end_pos > client && (end_pos[-1] == '\n' || end_pos[-1] == '\r')) *--end_pos = 0;
    }
    snprintf(token, sizeof token, "%s", line);
  }
  fclose(f);
  on = token[0] && client[0];
  // The 401 listener also applies to the PACKAGE credential: this path does
  // not go through trakt_set, and without the registration the dead
  // session from the file stayed invisible — exactly the case the owner reported.
  net_notify_401(noticeHttp401);
  printf("[trakt] %s\n", on ? "credential loaded" : "credential incomplete");
  return on;
}


// THE FIRST URL OF AN IMAGE LIST from Trakt's "images" block.
//
// `?extended=full` already returns, inside each movie/show, an object like this:
//   "images":{"logo":["media.trakt.tv/.../x.png.webp"],"fanart":[...],
//             "poster":[...],"thumb":[],"banner":[],"clearart":[]}
// MEASURED on the LG: the 39 items of /sync/playback brought poster and fanart,
// 37 brought logo. Each of those artworks cost a GET to Cinemeta that now
// no longer needs to happen.
//
// js_text won't do: the value is an ARRAY of strings, not a string. The URLs
// come WITHOUT a scheme ("media.trakt.tv/..."), so https:// is glued on here.
static int imageTrakt(const char *block, const char *end_pos, const char *key2,
                       char *dst, size_t n) {
  char target[24];
  const char *img, *p, *ini;
  size_t L;
  if (!block || !dst || !n) return 0;
  img = strstr(block, "\"images\"");
  if (!img || (end_pos && img >= end_pos)) return 0;
  snprintf(target, sizeof target, "\"%s\"", key2);
  p = strstr(img, target);
  if (!p || (end_pos && p >= end_pos)) return 0;
  p = strchr(p + strlen(target), '[');
  if (!p) return 0;
  // An EMPTY list ("thumb":[]) is not artwork: don't invent one.
  while (*++p && (unsigned char)*p <= ' ') { }
  if (*p != '"') return 0;
  ini = ++p;
  while (*p && *p != '"') p++;
  L = (size_t)(p - ini);
  if (!L || L + 9 >= n) return 0;
  if (!strncmp(ini, "http", 4)) snprintf(dst, n, "%.*s", (int)L, ini);
  else                          snprintf(dst, n, "https://%.*s", (int)L, ini);
  return 1;
}

// WHAT TRAKT ITSELF ALREADY SENT, used instead of downgraded.
// Fills in artwork, synopsis and the caption (year/duration/minutes left) from
// the movie/show block of `?extended=full`. Whoever leaves here with poster,
// backdrop and synopsis doesn't go back to Cinemeta — see the guard in trakt_decorate_batch.
static void ofBlockTrakt(CatItem *d, const char *block, const char *end_pos,
                         const char *kind) {
  int minutes, year;
  if (!block) return;
  // The extended=full playback already brings the movie/show's ids.tmdb. Keeping
  // the id avoids an /find-by-IMDb lookup when the Home asks for the localized title.
  { const char *ids = strstr(block, "\"ids\"");
    if (ids && (!end_pos || ids < end_pos)) {
      const char *obj = strchr(ids, '{');
      if (obj && (!end_pos || obj < end_pos))
        d->tmdb = (long)js_num(obj, js_end(obj), "tmdb", 0);
    } }
  imageTrakt(block, end_pos, "poster", d->poster, sizeof d->poster);
  imageTrakt(block, end_pos, "fanart", d->backdrop, sizeof d->backdrop);
  snprintf(d->backdropTrakt, sizeof d->backdropTrakt, "%s", d->backdrop);
  imageTrakt(block, end_pos, "logo",   d->logo,     sizeof d->logo);
  if (!d->backdrop[0]) snprintf(d->backdrop, sizeof d->backdrop, "%s", d->poster);
  if (!d->synopsis[0]) js_text(block, end_pos, "overview", d->synopsis, sizeof d->synopsis);
  minutes = (int)js_num(block, end_pos, "runtime", 0.0);
  year     = (int)js_num(block, end_pos, "year", 0.0);
  if (year > 0 || minutes > 0) {
    char a[16] = "", r[16] = "";
    if (year > 0)     snprintf(a, sizeof a, "%d", year);
    if (minutes > 0) snprintf(r, sizeof r, "%d min", minutes);
    snprintf(d->meta, sizeof d->meta, "%s%s%s", a,
             (a[0] && r[0]) ? "  \xc2\xb7  " : "", r);
  }
  // Same logic as enfeitar: the percentage is from Trakt, the duration from here.
  if (minutes > 0) {
    if (d->progress > 0 && d->progress < 100)
      d->remainingMin = minutes - (minutes * d->progress) / 100;
    else if (d->progress == 0)
      d->remainingMin = minutes;
  }
  // THE TYPE LABEL GOES THROUGH THE TABLE. This field goes straight to the screen (the
  // "Programa de TV · 2025 · 51 min" line of the highlight), and once composed it never
  // matches a key — the same reason already written in account_lib.c, which
  // fixed half of it. With the app in English the line came out in Portuguese.
  snprintf(d->genre_name, sizeof d->genre_name, "%s",
           i18n((kind && !strcmp(kind, "series")) ? "TV Show" : "Filme"));
  if (!d->age_rating[0]) snprintf(d->age_rating, sizeof d->age_rating, "14");
}

// Artwork and synopsis by IMDb id. Trakt only returns identifiers and
// progress; the one with images is Cinemeta, which is the same index the
// addons use — so what shows on screen is what can be requested from a source.
// THE LAST WATCHED EPISODE OF EACH SERIES, from the history (issue #66).
//
// /sync/playback only brings what is PAUSED midway. Someone who watches an
// episode to the end and stops there has no playback record — and the series
// vanished from "Continuar assistindo" until the next episode was started somewhere.
// That is the "missing shows" from the report. The history (/sync/history, which this cycle
// already downloads to mark watched) says which was the last episode watched of each
// series; the next one after it is the "up next". Side table rather than a field in
// CatItem, for the reason stated in `play[]`: sizeof(CatItem) is the disk
// cache header.
#define TK_ULT_MAX 64
typedef struct { char imdb[24]; int season, episode2; long long whenMs; } TkLast;
static TkLast ult[TK_ULT_MAX];   // nUlt: ver trakt_forget
// The ids ("tt:S:E") of the "up next" items in this round, so decorate() knows
// it must CHECK that the episode exists before publishing.
static char nextIds[TK_ULT_MAX][32];   // nNextIds: ver trakt_forget
static int ehNext(const char *id) {
  int i;
  for (i = 0; i < nNextIds; i++) if (!strcmp(nextIds[i], id)) return 1;
  return 0;
}
int trakt_e_a_follow(const char *id) { return id && ehNext(id); }

// MOVIES WATCHED TO THE END, from the same history read (most recent first).
// A paused movie that was later finished somewhere else can keep its
// /sync/playback record; the official app hides it (suppressKnownWatchedPlayback).
#define TK_MOVIES_MAX 4000
static struct { char imdb[24]; long long whenMs; } moviesWatched[TK_MOVIES_MAX];
static int nMoviesWatched;
static long long movieWatchedEm(const char *imdb) {
  for (int i = 0; i < nMoviesWatched; i++)
    if (!strcmp(moviesWatched[i].imdb, imdb)) return moviesWatched[i].whenMs;
  return 0;
}

// SHOWS DROPPED ON TRAKT (users/hidden/dropped): the official app keeps them
// out of Continue watching, paused episode or "up next".
#define TK_DROPPED_MAX 512
static char dropped[TK_DROPPED_MAX][24];
static int nDropped;
static void loadDropped(const char *const *cab) {
  char *body_text = net_download_with("https://api.trakt.tv/users/hidden/dropped?type=show&limit=1000", 15, cab);
  const char *p;
  nDropped = 0;
  if (!body_text) return;
  p = strchr(body_text, '[');
  p = p ? p + 1 : NULL;
  while (p && *p && nDropped < TK_DROPPED_MAX) {
    const char *f, *sh;
    while (*p && (unsigned char)*p <= ' ') p++;
    if (*p != '{') break;
    f = js_end(p);
    sh = strstr(p, "\"show\"");
    if (sh && sh < f) {
      char id[24] = "";
      js_text(sh, js_end(strchr(sh, '{')), "imdb", id, sizeof id);
      if (id[0]) snprintf(dropped[nDropped++], sizeof dropped[0], "%s", id);
    }
    p = js_next(f);
  }
  free(body_text);
}
static int kickoff(const char *imdb) {
  for (int i = 0; i < nDropped; i++) if (!strcmp(dropped[i], imdb)) return 1;
  return 0;
}
// Does the episode exist in Cinemeta's meta? The ids in videos[] are "tt:S:E".
static int episodeExists(const char *body_text, const char *series2, int t, int e) {
  char key2[48];
  snprintf(key2, sizeof key2, "\"id\":\"%s:%d:%d\"", series2, t, e);
  return strstr(body_text, key2) != NULL;
}

static int decorate(CatItem *d, const char *kind) {
  char url[300], *body_text;
  char series2[24];
  const char *dp;
  int needsCinemeta;
  // Artwork FIRST, without network: same URL that trakt_list already builds. Before, each
  // history/local item did a GET to Cinemeta just to read poster/logo —
  // measured 2.1 s on the Mac with parallelism, and worse: if Cinemeta failed the
  // item VANISHED from the row (compaction). Metahub is deterministic by tt.
  art_metahub_fill(d);
  snprintf(series2, sizeof series2, "%s", d->imdb);
  dp = strchr(series2, ':');
  if (dp) *(char *)dp = 0;
  // Cinemeta only for what metahub doesn't have: validate "up next", synopsis,
  // runtime/meta and rating. Artwork is already there; a failure here does NOT erase the item.
  needsCinemeta = ehNext(d->imdb) || !d->synopsis[0] ||
                    !d->meta[0] || d->rating <= 0;
  if (!needsCinemeta)
    return d->poster[0] != 0;

  snprintf(url, sizeof url, "%s/meta/%s/%s.json", CINEMETA, kind, series2);
  // 8 s and not 20: up to eight of these in parallel before the first row.
  // Measured on the Mac: 2.1 s in the good case; with one slow item it was 20 empty seconds.
  body_text = net_download(url, 8);
  if (!body_text) {
    // "Up next" without meta: can't confirm the episode exists.
    if (ehNext(d->imdb)) return 0;
    return d->poster[0] != 0;
  }
  // "UP NEXT" ONLY ENTERS IF THE EPISODE EXISTS. After the last one of the season the
  // next is the first of the following; after the last of the series there is no
  // next, and the series doesn't enter — it's not "continue", it's "finished".
  if (ehNext(d->imdb)) {
    if (!episodeExists(body_text, series2, d->season, d->episode2)) {
      if (episodeExists(body_text, series2, d->season + 1, 1)) {
        d->season++; d->episode2 = 1;
        snprintf(d->imdb, sizeof d->imdb, "%s:%d:%d", series2, d->season, d->episode2);
      } else { free(body_text); return 0; }
    }
    // The episode name, for the card caption.
    { char key2[48]; const char *v;
      snprintf(key2, sizeof key2, "\"id\":\"%s:%d:%d\"", series2, d->season, d->episode2);
      v = strstr(body_text, key2);
      if (v) { const char *ini = v; while (ini > body_text && *ini != '{') ini--;
               js_text(ini, js_end(ini), "name", d->nameEpisode, sizeof d->nameEpisode); } }
  }
  // THE AIR DATE OF THE "UP NEXT" EPISODE (issue #127), from the same videos[]
  // that just confirmed it exists. It separates what has already aired
  // from what is still to come — the Continue watching ordering (cw_order.h) puts
  // the future ones at the end or in a row of their own. It applies to Simkl too: its
  // batch passes through here (simkl_resume -> trakt_decorate_batch). An episode without
  // `released` has no date, and no date counts as aired, as on the web.
  if (d->progress == 0 && d->season > 0 && d->episode2 > 0 && !strcmp(kind, "series")) {
    char key2[48], when[40] = "";
    const char *v;
    snprintf(key2, sizeof key2, "\"id\":\"%s:%d:%d\"", series2, d->season, d->episode2);
    v = strstr(body_text, key2);
    if (v) {
      const char *ini = v;
      long long ms;
      while (ini > body_text && *ini != '{') ini--;
      if (!js_text(ini, js_end(ini), "released", when, sizeof when))
        js_text(ini, js_end(ini), "firstAired", when, sizeof when);
      ms = air_ms(when, air_american(body_text));
      cwo_mark_premiere(d->imdb, ms > 0 ? ms : CWO_NO_DATA);
      if (ms <= 0)
        printf("[trakt] premiere: %s without released/firstAired in Cinemeta (\"%s\")\n",
               d->imdb, when);
    } else {
      printf("[trakt] premiere: %s outside Cinemeta videos[]; no date\n", d->imdb);
    }
  }
  // Only fills gaps: don't swap metahub for empty if Cinemeta omits it.
  if (!d->poster[0])   js_text(body_text, NULL, "poster", d->poster, sizeof d->poster);
  if (!d->backdrop[0]) js_text(body_text, NULL, "background", d->backdrop, sizeof d->backdrop);
  if (!d->logo[0])     js_text(body_text, NULL, "logo", d->logo, sizeof d->logo);
  // Continue watching WITHOUT artwork: ids without "tt" (or metahub without the title).
  // TMDB fills it in. With tt, metahub
  // already filled it; this block almost never runs anymore on the hot path.
  if (settings_tmdb_on() && (!d->backdrop[0] || !d->poster[0])) {
    const char *key2 = desc_key_tmdb();
    if (key2[0]) {
      char *c2;
      snprintf(url, sizeof url,
               "https://api.themoviedb.org/3/find/%s?api_key=%s"
               "&external_source=imdb_id", series2, key2);
      c2 = net_download(url, 8);
      if (c2) {
        long idT = 0;
        const char *p = js_array(c2, NULL,
                      !strcmp(kind, "series") ? "tv_results" : "movie_results");
        if (p) idT = (long)js_num(p, js_end(p), "id", 0.0);
        free(c2);
        if (idT > 0) {
          snprintf(url, sizeof url,
                   "https://api.themoviedb.org/3/%s/%ld?api_key=%s&language=%s",
                   !strcmp(kind, "series") ? "tv" : "movie", idT, key2,
                   desc_tmdb_lang());
          c2 = net_download(url, 8);
          if (c2) {
            char pp[160] = "";
            if (!d->backdrop[0] &&
                js_text(c2, NULL, "backdrop_path", pp, sizeof pp) &&
                pp[0] == '/')
              // w1280 as in the rest of the app: w780 stretched to the hero of
              // 1421 (or 1920 in full screen) came out blurry — #54.
              snprintf(d->backdrop, sizeof d->backdrop,
                       "https://image.tmdb.org/t/p/w1280%s", pp);
            pp[0] = 0;
            if (!d->poster[0] &&
                js_text(c2, NULL, "poster_path", pp, sizeof pp) &&
                pp[0] == '/')
              snprintf(d->poster, sizeof d->poster,
                       "https://image.tmdb.org/t/p/w342%s", pp);
            free(c2);
          }
        }
      }
    }
  }
  if (!d->title_text[0]) js_text(body_text, NULL, "name", d->title_text, sizeof d->title_text);
  if (!d->synopsis[0]) js_text(body_text, NULL, "description", d->synopsis, sizeof d->synopsis);
  if (!d->backdrop[0]) snprintf(d->backdrop, sizeof d->backdrop, "%s", d->poster);
  if (!d->meta[0] || d->remainingMin <= 0) {
    char r[24] = "", year[24] = "";
    js_text(body_text, NULL, "runtime", r, sizeof r);
    js_text(body_text, NULL, "releaseInfo", year, sizeof year);
    { char *tr = strstr(year, "\xe2\x80\x93"); if (tr) *tr = 0; }
    if (!d->meta[0])
      snprintf(d->meta, sizeof d->meta, "%.20s%s%.20s", year,
               (year[0] && r[0]) ? "  \xc2\xb7  " : "", r);
    // Minutes left: Trakt gives the %, Cinemeta the duration.
    if (d->remainingMin <= 0) {
      if (d->progress > 0 && d->progress < 100) {
        int total = atoi(r);
        if (total > 0) d->remainingMin = total - (total * d->progress) / 100;
      } else if (d->progress == 0) {
        d->remainingMin = atoi(r);
      }
    }
  }
  if (!d->genre_name[0])
    snprintf(d->genre_name, sizeof d->genre_name, "%s",
             i18n(strcmp(kind, "series") ? "Filme" : "TV Show"));
  // THE RATING COMES FROM THE ROOT: in a series the meta has videos[] below, but imdbRating
  // only exists on the outer object (same field as the catalog). x10, issue #87.
  if (d->rating <= 0) {
    double rating = js_num(body_text, NULL, "imdbRating", 0.0);
    if (rating > 0.0) {
      int n10 = (int)(rating * 10.0 + 0.5);
      if (n10 > 99) n10 /= 10;
      d->rating = n10;
    }
  }
  free(body_text);
  return d->poster[0] != 0;
}

// ENFEITAR IN PARALLEL.
//
// Artwork comes from metahub (no GET). Cinemeta only comes in when synopsis/
// runtime/rating is missing or to validate "up next". Up to 8 GETs in parallel in the
// worst case; whatever already came from Trakt `extended=full` skips everything.
//
// Each `enfeitar` only writes to its own CatItem and doesn't touch shared
// state, so the parallelization is straightforward. The history order is
// preserved because each thread writes to the position that was already its own.
#define TK_THREADS 3

typedef struct { CatItem *d; char kind[8]; int ok; } TaskEnf;
static TaskEnf *enfTasks;
static int enfN, enfNext;
static pthread_mutex_t enfLock = PTHREAD_MUTEX_INITIALIZER;

static void *threadDecorate(void *u) {
  (void)u;
  for (;;) {
    int my;
    pthread_mutex_lock(&enfLock);
    if (enfNext >= enfN) { pthread_mutex_unlock(&enfLock); return NULL; }
    my = enfNext++;
    pthread_mutex_unlock(&enfLock);
    { CatItem *d = enfTasks[my].d;
      // Ready = artwork + synopsis. Artwork only (metahub) may still want
      // Cinemeta for text; `ok` 1 survives compaction.
      if (d->poster[0] && d->backdrop[0] && d->synopsis[0]) enfTasks[my].ok = 1;
      else enfTasks[my].ok = decorate(d, enfTasks[my].kind); }
  }
}

// ENFEITAR the n items in TK_THREADS threads, and only then compact. Compacts whoever
// is left without a poster (id without tt / without metahub) or an "up next" whose episode
// Cinemeta doesn't confirm — it NO LONGER compacts for a generic Cinemeta failure:
// the artwork already came from metahub.
//
// Public because the "Continuar assistindo" row built from LOCAL progress
// (discovery.c, without Trakt) needs exactly the same decoration: it has imdb,
// type and percentage, and lacks artwork, synopsis and remaining minutes.
int trakt_decorate_batch(CatItem *out2, int n) {
  int alreadyDone = 0, q0;
  if (n <= 0) return 0;
  // WHOEVER ALREADY HAS EVERYTHING DOESN'T GO BACK TO THE NETWORK. The item coming from Trakt with
  // `?extended=full` arrives with artwork and synopsis (see ofBlockTrakt); the item from
  // LOCAL progress arrives zeroed — metahub covers the artwork without Cinemeta, and
  // Cinemeta is only tried for text. Guard by CONTENT, not by origin.
  for (q0 = 0; q0 < n; q0++)
    if (out2[q0].poster[0] && out2[q0].backdrop[0] && out2[q0].synopsis[0])
      alreadyDone++;
  if (alreadyDone) { printf("[trakt] decoration: %d of %d already came ready\n", alreadyDone, n);
                  fflush(stdout); }
  if (alreadyDone == n) return n;
  enfTasks = calloc((size_t)n, sizeof(TaskEnf));
  if (enfTasks) {
    pthread_t threads[TK_THREADS];
    int created = 0, q, r, w;
    for (q = 0; q < n; q++) {
      enfTasks[q].d = &out2[q];
      snprintf(enfTasks[q].kind, sizeof enfTasks[q].kind, "%s", out2[q].kind);
    }
    enfN = n; enfNext = 0;
    for (q = 0; q < TK_THREADS; q++)
      if (pthread_create(&threads[created], NULL, threadDecorate, NULL) == 0) created++;
    if (!created) threadDecorate(NULL);      // without threads: in a series, same result
    for (q = 0; q < created; q++) pthread_join(threads[q], NULL);

    for (r = 0, w = 0; r < n; r++)
      if (enfTasks[r].ok) { if (w != r) out2[w] = out2[r]; w++; }
    n = w;
    free(enfTasks); enfTasks = NULL; enfN = 0;
  } else {
    // No memory for the queue: in a series, on the thread itself.
    int r, w;
    for (r = 0, w = 0; r < n; r++)
      if ((out2[r].poster[0] && out2[r].backdrop[0] && out2[r].synopsis[0]) ||
          decorate(&out2[r], out2[r].kind)) { if (w != r) out2[w] = out2[r]; w++; }
    n = w;
  }
  return n;
}

// THE IDS OF THE PLAYBACK RECORDS from the last read, so they can be DELETED.
// Filled in trakt_resume; consumed by trakt_playback_remove. It holds the
// same amount the row shows, with room to spare.
#define TK_PLAY_MAX 64
static struct { char key2[28]; long long id; } play[TK_PLAY_MAX];   // nPlay: ver trakt_forget

static int playbackErase(long long id, const char *imdb) {
  const char *cab[4];
  char aut[200], keyCab[140], url[96];
  char *r;
  int st = 0, ok;
  snprintf(aut, sizeof aut, "Authorization: Bearer %s", token);
  snprintf(keyCab, sizeof keyCab, "trakt-api-key: %s", client);
  cab[0] = aut;
  cab[1] = "trakt-api-version: 2";
  cab[2] = keyCab;
  cab[3] = NULL;
  snprintf(url, sizeof url, "https://api.trakt.tv/sync/playback/%lld", id);
  r = net_erase(url, 20, cab, &st);
  ok = st >= 200 && st < 300;
  free(r);
  printf("[trakt] playback remove %s (id %lld) -> %s (HTTP %d)\n",
         imdb, id, ok ? "ok" : "failed", st);
  fflush(stdout);
  return ok;
}

// Removes the item from Trakt's resume bar. `imdb` is the COMPOSITE key, the
// same way trakt_resume built it ("tt123:2:8" for a series, "tt123" for a
// movie) — which is exactly what CatItem.imdb carries in a row item.
//
// Returns 0 when there is nothing to delete: Trakt disabled, or unknown id
// because the row came from the ACCOUNT's progress and not from Trakt. It is not an error; the
// caller has its own removal to do anyway.
static void marksForget(const char *imdb);
int trakt_playback_remove(const char *imdb) {
  int i, ok;
  long long id = 0;
  if (!on || !imdb || !imdb[0]) return 0;
  marksForget(imdb);
  for (i = 0; i < nPlay; i++)
    if (!strcmp(play[i].key2, imdb)) { id = play[i].id; break; }
  if (!id) {
    printf("[trakt] playback: no id for %s (didn't come from Trakt)\n", imdb);
    fflush(stdout);
    return 0;
  }
  ok = playbackErase(id, imdb);
  // ONLY FORGET THE ID IF THE SERVER ACCEPTED. Deleting the table row on a 5xx
  // would make the second attempt say "no id" and the person could never again
  // remove that item without reopening the app.
  if (ok)
    for (i = 0; i < nPlay; i++)
      if (!strcmp(play[i].key2, imdb)) { play[i].key2[0] = 0; break; }
  return ok;
}

// "REMOVE FROM CONTINUE WATCHING" LEAVES NOTHING PAUSED THERE (2026-12-25). The
// ids in `play` are of the last read: a film stopped a moment ago has none yet,
// and it stayed on Trakt, for its other apps to offer. So this asks what is
// paused now and takes out every record of the title, all of a show's episodes
// like the local removal does. ONE GET MORE: only on a thread of its own.
int trakt_playback_clear(const char *imdb) {
  const char *cab[4], *p;
  char aut[200], keyCab[140], want[64], *body_text;
  int n = 0, i;
  long tmdb;
  size_t k;
  if (!on || !imdb || !imdb[0]) return 0;
  marksForget(imdb);
  // The title, without the episode: "tt1:2:8" is tt1 and "tmdb:5:2:8" is tmdb:5.
  k = !strncmp(imdb, "tmdb:", 5) ? 5 : 0;
  k += strcspn(imdb + k, ":");
  snprintf(want, sizeof want, "%.*s", (int)k, imdb);
  tmdb = !strncmp(want, "tmdb:", 5) ? atol(want + 5) : 0;
  snprintf(aut, sizeof aut, "Authorization: Bearer %s", token);
  snprintf(keyCab, sizeof keyCab, "trakt-api-key: %s", client);
  cab[0] = aut;
  cab[1] = "trakt-api-version: 2";
  cab[2] = keyCab;
  cab[3] = NULL;
  body_text = net_download_with("https://api.trakt.tv/sync/playback", 20, cab);
  if (!body_text || body_text[strspn(body_text, " \r\n\t")] != '[') {
    free(body_text);
    return trakt_playback_remove(imdb);   // no answer: the id of the last read, if there is one
  }
  for (p = js_root_array(body_text); p; p = js_next(js_end(p))) {
    const char *f = js_end(p), *block = strstr(p, "\"show\""), *ids, *end_pos;
    char is[24] = "";
    long long id = (long long)js_num(p, f, "id", 0.0);
    if (!block || block > f) block = strstr(p, "\"movie\"");
    if (!block || block > f || !(block = strchr(block, '{')) || block > f) continue;
    end_pos = js_end(block);
    ids = strstr(block, "\"ids\"");
    if (!ids || ids > end_pos) continue;
    js_text(ids, end_pos, "imdb", is, sizeof is);
    if (tmdb ? (long)js_num(ids, end_pos, "tmdb", 0.0) != tmdb : strcmp(is, want) != 0) continue;
    if (id > 0 && playbackErase(id, imdb)) n++;
  }
  free(body_text);
  if (n) for (i = 0; i < nPlay; i++)
    if (!strncmp(play[i].key2, want, k) && (!play[i].key2[k] || play[i].key2[k] == ':')) play[i].key2[0] = 0;
  printf("[trakt] playback: %d paused of %s taken out\n", n, want);
  fflush(stdout);
  return n;
}

// MARKS OR UNMARKS A BATCH OF EPISODES ON TRAKT.
//
// One POST, not one per episode: /sync/history and /sync/history/remove accept
// shows[{ids:{imdb}, seasons:[{number, episodes:[{number}]}]}], and it is this shape
// that makes "up to here" and "the whole season" a single request. Marking 20
// episodes one by one would be 20 round trips and 20 chances of ending halfway.
//
// SYNCHRONOUS, on the caller's thread. The screen already applied the local effect before
// getting here (watched_ep_mark_batch), so what is awaited here is the
// confirmation, not the drawing. Whoever calls from the drawing thread must hand it off to
// its own thread — today the only caller comes from episodes.c via app.c.
//
// The batch arrives ORDERED by season, but that isn't assumed: the loop groups
// by looking up each season once, which for the few episodes of one gesture
// costs less than sorting.
int trakt_episodes_mark(const char *imdb, const WatchedPair *pairs, int count,
                           int watched) {
  const char *cab[4];
  char aut[200], keyCab[140], id[24], url[64];
  Jsw w;
  char *r;
  int i, j, st = 0, ok;
  // 256 and not 64: the season batch now comes from the catalog too (watched.c),
  // and an anime season exceeds 64 — with 64 the rest was silently cut off.
  char made[256];
  if (!on || !imdb || imdb[0] != 't' || !pairs || count < 1) return 0;
  if (count > (int)sizeof made) count = (int)sizeof made;
  for (i = 0; imdb[i] && imdb[i] != ':' && i < (int)sizeof id - 1; i++) id[i] = imdb[i];
  id[i] = 0;
  if (!id[0]) return 0;
  memset(made, 0, sizeof made);
  // Episode screens use the addon's numbering; Trakt's may differ (anime).
  WatchedPair mapped[256];
  for (i = 0; i < count; i++) {
    mapped[i] = pairs[i];
    int ms, me;
    if (trakt_map_to_trakt(id, pairs[i].season, pairs[i].episode2, &ms, &me)) {
      mapped[i].season = ms; mapped[i].episode2 = me;
    }
  }
  pairs = mapped;

  jsw_start(&w);
  jsw_obj_ini(&w);
  jsw_key(&w, "shows");
  jsw_arr_ini(&w);
  jsw_obj_ini(&w);
  jsw_key(&w, "ids");
  jsw_obj_ini(&w);
  jsw_cs(&w, "imdb", id);
  jsw_obj_end(&w);
  jsw_key(&w, "seasons");
  jsw_arr_ini(&w);
  for (i = 0; i < count; i++) {
    if (made[i]) continue;
    jsw_obj_ini(&w);
    jsw_ci(&w, "number", pairs[i].season);
    jsw_key(&w, "episodes");
    jsw_arr_ini(&w);
    for (j = i; j < count; j++) {
      if (made[j] || pairs[j].season != pairs[i].season) continue;
      made[j] = 1;
      jsw_obj_ini(&w);
      jsw_ci(&w, "number", pairs[j].episode2);
      jsw_obj_end(&w);
    }
    jsw_arr_end(&w);
    jsw_obj_end(&w);
  }
  jsw_arr_end(&w);
  jsw_obj_end(&w);
  jsw_arr_end(&w);
  jsw_obj_end(&w);

  snprintf(aut, sizeof aut, "Authorization: Bearer %s", token);
  snprintf(keyCab, sizeof keyCab, "trakt-api-key: %s", client);
  cab[0] = aut;
  cab[1] = "trakt-api-version: 2";
  cab[2] = keyCab;
  cab[3] = NULL;
  snprintf(url, sizeof url, "https://api.trakt.tv/sync/history%s",
           watched ? "" : "/remove");
  r = net_post_st(url, 20, cab, jsw_text_final(&w), &st);
  jsw_free(&w);
  ok = st >= 200 && st < 300;
  free(r);
  printf("[trakt] %s %d episodes of %s -> %s (HTTP %d)\n",
         watched ? "mark" : "unmark", count, id, ok ? "ok" : "failed", st);
  fflush(stdout);
  return ok;
}

// The resume bar comes from /sync/playback and doesn't say whether the title was
// marked as watched. We query the real history once in the same discovery
// cycle so the modal doesn't treat high progress as proof of having watched.
// For series, records with `episode` are deliberately ignored: having
// watched one episode doesn't mean the whole series was marked as watched.
static void loadHistoryReal(const char *const *cab) {
  // 300 entries without extended=full: only ids, season/number and watched_at
  // are read here, and the official app looks at up to 300 recent shows.
  char *body_text = net_download_with("https://api.trakt.tv/sync/history?limit=300", 25, cab);
  const char *p;
  nUlt = 0;
  nMoviesWatched = 0;
  if (!body_text) return;
  p = strchr(body_text, '[');
  p = p ? p + 1 : NULL;
  while (p && *p) {
    const char *f, *obj;
    char id[24] = "";
    const char *kind = NULL;
    while (*p && (unsigned char)*p <= ' ') p++;
    if (*p != '{') break;
    f = js_end(p);
    { const char *ep = strstr(p, "\"episode\"");
      if (ep && ep < f) {
        // EPISODE: doesn't mark the series as watched (see above), but notes the
        // last watched of each series. The history comes from most recent to
        // oldest, so the first occurrence of each series is the last.
        const char *sh = strstr(p, "\"show\"");
        char id[24] = "";
        if (sh && sh < f) js_text(sh, js_end(strchr(sh, '{')), "imdb", id, sizeof id);
        if (id[0] && nUlt < TK_ULT_MAX) {
          int k, already = 0;
          for (k = 0; k < nUlt; k++) if (!strcmp(ult[k].imdb, id)) { already = 1; break; }
          if (!already) {
            const char *fe = js_end(strchr(ep, '{'));
            char when[40] = "";
            snprintf(ult[nUlt].imdb, sizeof ult[nUlt].imdb, "%s", id);
            ult[nUlt].season = (int)js_num(ep, fe, "season", 0);
            ult[nUlt].episode2  = (int)js_num(ep, fe, "number", 0);
            js_text(p, f, "watched_at", when, sizeof when);
            ult[nUlt].whenMs = when[0] ? js_ms_iso(when) : 0;
            nUlt++;
          }
        }
        p = js_next(f);
        continue;
      } }
    obj = strstr(p, "\"movie\"");
    if (obj && obj < f) kind = "movie";
    else {
      obj = strstr(p, "\"show\"");
      if (obj && obj < f) kind = "series";
    }
    if (obj && kind) {
      const char *fo = js_end(strchr(obj, '{'));
      js_text(obj, fo, "imdb", id, sizeof id);
      if (id[0]) cat_history_set_id(id, kind, 1);
      if (id[0] && !strcmp(kind, "movie") && nMoviesWatched < TK_MOVIES_MAX) {
        char when[40] = "";
        js_text(p, f, "watched_at", when, sizeof when);
        snprintf(moviesWatched[nMoviesWatched].imdb, sizeof moviesWatched[0].imdb, "%s", id);
        moviesWatched[nMoviesWatched].whenMs = when[0] ? js_ms_iso(when) : 0;
        nMoviesWatched++;
      }
    }
    p = js_next(f);
  }
  free(body_text);
}

// CONTINUE WATCHING FROM TRAKT, computed the way Trakt computes its own "Up next".
//
// Roro's report (06/12): the row showed The Sopranos S06E10 for a show marked
// watched to the end, and missed JoJo S06E02, Dan Da Dan S01E13, Re:Zero S01E51
// and Edgerunners S02E01. Three causes in the previous version:
// - "up next" came from /sync/history?limit=300. A binge (or "mark season as
//   watched", hundreds of entries with the same watched_at) fills 300 entries
//   in days, so older shows never became candidates, and for a show marked
//   watched in one go the "last" episode was whichever came first among equal
//   timestamps (S06E09 -> "next" S06E10);
// - the next episode was last + 1 checked against the addon's episode list,
//   whose numbering is not Trakt's for anime (Trakt has Re:Zero S01E51, the
//   addon has season 3), so those cards were dropped as "nonexistent";
// - a 60-day window, which Trakt's own Up next doesn't have.
// Now: /sync/watched/shows (one entry per show, all of them) gives the
// candidates by last_watched_at, and /shows/<id>/progress/watched gives, per
// show, Trakt's own next_episode, completion and per-episode state. A show with
// no next_episode is finished (or waiting for new episodes) and stays out;
// dropped shows (users/hidden/dropped) too. Paused records come from
// /sync/playback and are dropped when Trakt says that episode/movie was watched
// after the pause.
#define TK_CANDIDATES 48        // progress lookups per refresh (cached below)
#define TK_PLAYBACK_DAYS 365    // a paused record older than this is abandoned

typedef struct {
  long long traktId, watchedMs;    // watchedMs = show's last_watched_at (cache key)
  char imdb[24];
  char *body_text;                   // /progress/watched body, NULL if it failed
} TkProgress;
#define TK_PROG_CACHE 160
static TkProgress progCache[TK_PROG_CACHE];
static int nProgCache;
static pthread_mutex_t progLock = PTHREAD_MUTEX_INITIALIZER;

static const char *progressEmCache(long long traktId, long long watchedMs) {
  const char *r = NULL;
  pthread_mutex_lock(&progLock);
  for (int i = 0; i < nProgCache; i++)
    if (progCache[i].traktId == traktId && progCache[i].watchedMs == watchedMs) { r = progCache[i].body_text; break; }
  pthread_mutex_unlock(&progLock);
  return r;
}
static const char *storeProgress(long long traktId, long long watchedMs, const char *imdb, char *body_text) {
  pthread_mutex_lock(&progLock);
  int i;
  for (i = 0; i < nProgCache; i++) if (progCache[i].traktId == traktId) break;
  if (i == nProgCache) {
    if (nProgCache < TK_PROG_CACHE) nProgCache++;
    else { i = 0; for (int k = 1; k < nProgCache; k++) if (progCache[k].watchedMs < progCache[i].watchedMs) i = k; }
  }
  // The old body is not freed: another thread may still hold a pointer to it
  // from progressEmCache. A few KB per replaced show per session.
  progCache[i].traktId = traktId; progCache[i].watchedMs = watchedMs;
  snprintf(progCache[i].imdb, sizeof progCache[i].imdb, "%s", imdb);
  progCache[i].body_text = body_text;
  pthread_mutex_unlock(&progLock);
  return body_text;
}

typedef struct { char imdb[24]; long tmdb; long long traktId, watchedMs; int plays; const char *body_text; } TkCandidate;
typedef struct { TkCandidate *v; int n, next; const char *const *cab; pthread_mutex_t mu; } TkBatch;
static void *fetchProgresses(void *arg) {
  TkBatch *l = arg;
  for (;;) {
    pthread_mutex_lock(&l->mu); int i = l->next++; pthread_mutex_unlock(&l->mu);
    if (i >= l->n) break;
    TkCandidate *c = &l->v[i];
    c->body_text = progressEmCache(c->traktId, c->watchedMs);
    if (c->body_text) continue;
    char url[200];
    snprintf(url, sizeof url, "https://api.trakt.tv/shows/%lld/progress/watched?hidden=false&specials=false&count_specials=false", c->traktId);
    char *b = net_download_with(url, 15, l->cab);
    if (b) c->body_text = storeProgress(c->traktId, c->watchedMs, c->imdb, b);
  }
  return NULL;
}

// When S<s>E<e> was last watched, per a /progress/watched body (0 = not
// completed). Per EPISODE, not the show's last_watched_at: on a rewatch the
// show was just watched (S5E20) while the paused S5E21 was completed years
// ago, and comparing with the show dropped the pause Trakt itself lists first.
static long long tkEpisodeWatchedEm(const char *body_text, int s, int e) {
  const char *end_pos = js_end(body_text);
  for (const char *sp = js_array(body_text, end_pos, "seasons"); sp; sp = js_next(js_end(sp))) {
    const char *sf = js_end(sp);
    if ((int)js_num(sp, sf, "number", -1) != s) continue;
    for (const char *ep = js_array(sp, sf, "episodes"); ep; ep = js_next(js_end(ep))) {
      const char *ef = js_end(ep);
      if ((int)js_num(ep, ef, "number", -1) != e) continue;
      char v[8] = "", q[40] = "";
      if (!js_raw(ep, ef, "completed", v, sizeof v) || strcmp(v, "true")) return 0;
      js_text(ep, ef, "last_watched_at", q, sizeof q);
      return q[0] ? js_ms_iso(q) : 1;
    }
  }
  return 0;
}
// Trakt's next_episode: 1 and S/E/title when there is one.
static int tkNext(const char *body_text, int *s, int *e, char *title_text, size_t cap) {
  const char *end_pos = js_end(body_text);
  char raw[16] = "";
  const char *k = strstr(body_text, "\"next_episode\"");
  if (!k || k > end_pos) return 0;
  if (js_raw(body_text, end_pos, "next_episode", raw, sizeof raw) && !strcmp(raw, "null")) return 0;
  const char *o = strchr(k, '{');
  if (!o || o > end_pos) return 0;
  const char *of = js_end(o);
  *s = (int)js_num(o, of, "season", -1);
  *e = (int)js_num(o, of, "number", -1);
  if (title_text && cap) { title_text[0] = 0; js_text(o, of, "title", title_text, cap); }
  return *s >= 0 && *e > 0;
}

// EVERY PAGE OF A PAGINATED LIST, as one JSON array.
//
// Since July 2026 Trakt paginates /sync/watched/{movies,shows}: a request
// without `page` gets page 1 with at most 100 items (trakt-api discussion
// #775). Every read here was a single request, so only the 100 most recent
// titles ever arrived: Roro's Godfather, Pulp Fiction, Return of the King and
// Breaking Bad never got a watched check (2026-12-09).
//
// Stops on a short or empty page, and also when a page repeats the previous
// one: Trakt answers an out-of-range page with the same data, and a server
// that ignores `page` would loop forever. `limite` is the page size asked
// (Trakt caps it: 250, or 100 with extended=progress).
//
// NULL when the first page did not come as a list (no reply, an error body): an
// error is not an empty list. `trakt_pages_partial` tells a list that stopped
// halfway because a later page failed.
static _Thread_local int trakt_pages_partial;
char *trakt_download_pages(const char *base, int limit, const char *const *cab) {
  size_t cap = 1 << 16, n = 0;
  char *all = malloc(cap), firstAnt[160] = "";
  int page, ok = 0, full = limit;
  trakt_pages_partial = 0;
  if (!all) return NULL;
  all[n++] = '[';
  for (page = 1; page <= 400; page++) {
    char url[600];
    snprintf(url, sizeof url, "%s%spage=%d&limit=%d", base, strchr(base, '?') ? "&" : "?",
             page, limit);
    char *b = net_download_with(url, 30, cab);
    if (!b) { trakt_pages_partial = 1; break; }
    if (b[strspn(b, " \t\r\n")] != '[') { trakt_pages_partial = 1; free(b); break; }
    const char *p = js_root_array(b);
    if (!p) { ok = 1; free(b); break; }            // [] or not an array: done
    // The first element's text identifies the page (cheap repeat check).
    const char *f1 = js_end(p);
    char first[160] = "";
    if (f1) { size_t k = (size_t)(f1 - p);   /* js_end points PAST the '}' */
              if (k >= sizeof first) k = sizeof first - 1;
              memcpy(first, p, k); first[k] = 0; }
    if (page > 1 && !strcmp(first, firstAnt)) { ok = 1; free(b); break; }
    snprintf(firstAnt, sizeof firstAnt, "%s", first);
    int items = 0;
    const char *last = p;
    for (const char *q = p; q; q = js_next(js_end(q))) { items++; last = q; }
    const char *end_pos = js_end(last);
    if (!end_pos) { free(b); break; }
    size_t len = (size_t)(end_pos - p);            // js_end points past the last '}'
    if (n + len + 4 > cap) {
      while (n + len + 4 > cap) cap *= 2;
      char *x = realloc(all, cap);
      if (!x) { free(b); break; }
      all = x;
    }
    if (n > 1) all[n++] = ',';
    memcpy(all + n, p, len); n += len;
    free(b);
    ok = 1;
    // A server that caps the page below what was asked still has more: 100 is
    // Trakt's own page size.
    if (page == 1 && items == 100) full = 100;
    if (items < full) break;                      // short page: the last one
  }
  if (!ok) { free(all); return NULL; }
  all[n++] = ']';
  all[n] = 0;
  return all;
}

// /sync/watched/shows: every watched show, one entry each.
static int tkCandidates(const char *const *cab, TkCandidate *v, int max) {
  char *body_text = trakt_download_pages("https://api.trakt.tv/sync/watched/shows", 250, cab);
  int n = 0;
  if (!body_text) return -1;
  for (const char *p = js_root_array(body_text); p; p = js_next(js_end(p))) {
    const char *f = js_end(p), *sh = strstr(p, "\"show\"");
    char when[40] = "";
    TkCandidate c; memset(&c, 0, sizeof c);
    if (!sh || sh > f) continue;
    const char *so = strchr(sh, '{'), *sf = so ? js_end(so) : NULL;
    if (!so) continue;
    const char *ids = strstr(so, "\"ids\"");
    if (ids && ids < sf) {
      const char *io = strchr(ids, '{'), *iff = js_end(io);
      c.traktId = (long long)js_num(io, iff, "trakt", 0);
      js_text(io, iff, "imdb", c.imdb, sizeof c.imdb);
      c.tmdb = (long)js_num(io, iff, "tmdb", 0);
    }
    js_text(p, f, "last_watched_at", when, sizeof when);
    c.watchedMs = when[0] ? js_ms_iso(when) : 0;
    c.plays = (int)js_num(p, sh, "plays", 0);
    if (c.traktId <= 0 || !c.imdb[0] || kickoff(c.imdb)) continue;
    // Keep the `max` most recent (insertion: the list is small).
    int at = n < max ? n++ : (c.watchedMs > v[max - 1].watchedMs ? max - 1 : -1);
    if (at < 0) continue;
    while (at > 0 && v[at - 1].watchedMs < c.watchedMs) { v[at] = v[at - 1]; at--; }
    v[at] = c;
  }
  free(body_text);
  return n;
}
static const TkCandidate *candidateOf(const TkCandidate *v, int n, const char *imdb) {
  for (int i = 0; i < n; i++) if (!strcmp(v[i].imdb, imdb)) return &v[i];
  return NULL;
}
// /sync/watched/movies: last_watched_at per movie.
static void tkMoviesWatched(const char *const *cab) {
  char *body_text = trakt_download_pages("https://api.trakt.tv/sync/watched/movies", 250, cab);
  nMoviesWatched = 0;
  if (!body_text) return;
  for (const char *p = js_root_array(body_text); p && nMoviesWatched < TK_MOVIES_MAX; p = js_next(js_end(p))) {
    const char *f = js_end(p), *mv = strstr(p, "\"movie\"");
    char when[40] = "";
    if (!mv || mv > f) continue;
    const char *mo = strchr(mv, '{');
    js_text(mo, js_end(mo), "imdb", moviesWatched[nMoviesWatched].imdb, sizeof moviesWatched[0].imdb);
    if (!moviesWatched[nMoviesWatched].imdb[0]) continue;
    js_text(p, f, "last_watched_at", when, sizeof when);
    moviesWatched[nMoviesWatched++].whenMs = when[0] ? js_ms_iso(when) : 0;
  }
  free(body_text);
}

// Air date of S<s>E<e> (ms; 0 = unknown/TBA). Cached for the session: the
// same few upcoming episodes are asked on every refresh.
static struct { long long traktId, ms; int s, e; } premieres[64];
static int nPremieres;
static long long tkPremiere(const char *const *cab, long long traktId, int s, int e) {
  for (int i = 0; i < nPremieres; i++)
    if (premieres[i].traktId == traktId && premieres[i].s == s && premieres[i].e == e) return premieres[i].ms;
  char url[200], q[40] = "";
  long long ms = 0;
  snprintf(url, sizeof url, "https://api.trakt.tv/shows/%lld/seasons/%d/episodes/%d?extended=full", traktId, s, e);
  char *b = net_download_with(url, 10, cab);
  if (!b) return 0;   // not cached: try again next refresh
  if (js_text(b, js_end(b), "first_aired", q, sizeof q) && q[0]) ms = js_ms_iso(q);
  free(b);
  int i = nPremieres < 64 ? nPremieres++ : (int)(traktId % 64);
  premieres[i].traktId = traktId; premieres[i].s = s; premieres[i].e = e; premieres[i].ms = ms;
  return ms;
}

// The shows of the last trakt_resume(): written and read by the thread that builds Continue
// Watching only.
static TkCandidate cand[TK_CANDIDATES + 64];
static int nCand;
long long trakt_resume_last_ms(const char *imdb) {
  const TkCandidate *c = on && imdb ? candidateOf(cand, nCand, imdb) : NULL;
  return c && c->watchedMs > 0 ? c->watchedMs : 0;
}
int trakt_resume_seen(const char *id, int s, int e) {
  long tmdb = id && !strncmp(id, "tmdb:", 5) ? atol(id + 5) : 0;
  if (!on || !id) return 0;
  for (int i = 0; i < nCand; i++)
    if (tmdb > 0 ? cand[i].tmdb == tmdb : !strcmp(cand[i].imdb, id))
      return cand[i].body_text && tkEpisodeWatchedEm(cand[i].body_text, s, e) > 0;
  return 0;
}

// When the episode watched last was to air; 0 = not known.
static long long tkLastPremiere(const char *const *cab, const TkCandidate *c) {
  const char *end_pos = js_end(c->body_text), *k = strstr(c->body_text, "\"last_episode\"");
  const char *o = k && k < end_pos ? strchr(k, '{') : NULL;
  if (!o || o > k + 20 || o >= end_pos) return 0;
  int s = (int)js_num(o, js_end(o), "season", -1), e = (int)js_num(o, js_end(o), "number", -1);
  return s > 0 && e > 0 ? tkPremiere(cab, c->traktId, s, e) : 0;
}

int trakt_resume(CatItem *out2, int max) {
  const char *cab[4];
  char aut[200], key2[140];
  char *body_text;
  const char *p;
  int n = 0, discarded = 0, nc, resent = 0, who = profiles_active();
  long long cut;
  nCand = 0;
  if (!on) return 0;
  snprintf(aut, sizeof aut, "Authorization: Bearer %s", token);
  snprintf(key2, sizeof key2, "trakt-api-key: %s", client);
  cab[0] = aut;
  cab[1] = "trakt-api-version: 2";
  cab[2] = key2;
  cab[3] = NULL;
  nPlay = 0;
  nNextIds = 0;
  cut = (long long)time(NULL) * 1000 - (long long)TK_PLAYBACK_DAYS * 24 * 3600 * 1000;
  // History still feeds the "watched" marks elsewhere (cat_historico).
  loadHistoryReal(cab);
  loadDropped(cab);
  tkMoviesWatched(cab);
  nc = tkCandidates(cab, cand, TK_CANDIDATES);
  if (nc < 0) { printf("[trakt] watched/shows no reply\n"); nc = 0; }

  body_text = net_download_with("https://api.trakt.tv/sync/playback?extended=full", 25, cab);
  if (!body_text) { printf("[trakt] no reply\n"); return 0; }
  // Shows with a paused episode also need their progress (to drop the record
  // when that episode was watched after the pause).
  for (p = js_root_array(body_text); p; p = js_next(js_end(p))) {
    const char *f = js_end(p), *sh = strstr(p, "\"show\"");
    if (!sh || sh > f || nc >= (int)(sizeof cand / sizeof *cand)) continue;
    const char *so = strchr(sh, '{'), *sf = js_end(so), *ids = strstr(so, "\"ids\"");
    if (!ids || ids > sf) continue;
    const char *io = strchr(ids, '{'), *iff = js_end(io);
    TkCandidate c; memset(&c, 0, sizeof c);
    c.traktId = (long long)js_num(io, iff, "trakt", 0);
    js_text(io, iff, "imdb", c.imdb, sizeof c.imdb);
    c.tmdb = (long)js_num(io, iff, "tmdb", 0);
    if (c.traktId <= 0 || !c.imdb[0] || candidateOf(cand, nc, c.imdb)) continue;
    c.watchedMs = -1;   // not a watched show: cached under its own key
    cand[nc++] = c;
  }
  nCand = nc;
  { TkBatch batch = { cand, nc, 0, cab, PTHREAD_MUTEX_INITIALIZER };
    pthread_t threads[6]; int nf = 0;
    for (int i = 0; i < 6 && i < nc; i++) if (!pthread_create(&threads[nf], NULL, fetchProgresses, &batch)) nf++;
    fetchProgresses(&batch);
    for (int i = 0; i < nf; i++) pthread_join(threads[i], NULL);
    pthread_mutex_destroy(&batch.mu); }

  for (p = js_root_array(body_text); p && n < max; p = js_next(js_end(p))) {
    const char *f = js_end(p);
    CatItem *d = &out2[n];
    const char *ep = strstr(p, "\"episode\"");
    int series2 = ep && ep < f, s = 0, e = 0;
    char imdb[24] = "";
    memset(d, 0, sizeof *d);
    // Trakt sends a float percentage; anything above zero counts as 1%.
    { double pr = js_num(p, f, "progress", 0.0);
      d->progress = pr <= 0.0 ? 0 : pr < 1.0 ? 1 : (int)(pr + 0.5); }
    { char when[40];
      if (js_text(p, f, "paused_at", when, sizeof when)) d->resumedMs = js_ms_iso(when); }
    { const char *block = strstr(p, series2 ? "\"show\"" : "\"movie\"");
      if (block && block < f) js_text(block, js_end(strchr(block, '{')), "imdb", imdb, sizeof imdb); }
    if (!imdb[0]) continue;
    // TAKEN OUT ON THIS TV AND STILL PAUSED THERE: the removal never reached Trakt (no
    // network, or an older version, which only knew the ids of the last read). Sent
    // again here. Not in the first minute: until then Undo may still want it.
    { long long gone = d->resumedMs > 0 ? prog_taken_ms(imdb) : 0;
      if (gone > d->resumedMs && prog_now_ms() - gone > 60000 && who == profiles_active()) {
        long long pid = (long long)js_num(p, f, "id", 0.0);
        if (pid > 0 && resent < 3) { resent++; playbackErase(pid, imdb); }
        continue;
      } }
    if (series2) {
      const char *fe = js_end(strchr(ep, '{'));
      s = (int)js_num(ep, fe, "season", 0);
      e = (int)js_num(ep, fe, "number", 0);
    }
    // Paused at 0% is no place to resume from, and it hid the show's up next.
    { int outside = d->progress < 1 || (d->resumedMs > 0 && d->resumedMs < cut);
      if (!outside && series2 && kickoff(imdb)) outside = 1;
      if (!outside && !series2) { long long v = movieWatchedEm(imdb); outside = v > 0 && v > d->resumedMs; }
      if (!outside && series2) {
        const TkCandidate *c = candidateOf(cand, nc, imdb);
        if (c && c->body_text && tkEpisodeWatchedEm(c->body_text, s, e) > d->resumedMs) outside = 1;
        // Paused BEFORE a later episode was watched: the show moved on.
        if (!outside && c && c->body_text) {
          const char *end_pos = js_end(c->body_text), *k = strstr(c->body_text, "\"last_episode\"");
          char q[40] = "";
          js_text(c->body_text, end_pos, "last_watched_at", q, sizeof q);
          if (k && k < end_pos && q[0] && js_ms_iso(q) > d->resumedMs) {
            const char *o = strchr(k, '{');
            if (o && o < end_pos && o < k + 20) {
              const char *of = js_end(o);
              int ls = (int)js_num(o, of, "season", -1), le = (int)js_num(o, of, "number", -1);
              if (ls > s || (ls == s && le > e)) outside = 1;
            }
          }
        }
      }
      if (outside) { discarded++; continue; } }
    if (series2) {
      d->season = s; d->episode2 = e;
      snprintf(d->imdb, sizeof d->imdb, "%s:%d:%d", imdb, s ? s : 1, e ? e : 1);
      snprintf(d->kind, sizeof d->kind, "series");
    } else {
      snprintf(d->imdb, sizeof d->imdb, "%s", imdb);
      snprintf(d->kind, sizeof d->kind, "movie");
    }
    if (nPlay < TK_PLAY_MAX) {
      double pid = js_num(p, f, "id", 0.0);
      if (pid > 0.0) {
        snprintf(play[nPlay].key2, sizeof play[nPlay].key2, "%s", d->imdb);
        play[nPlay].id = (long long)pid;
        nPlay++;
      }
    }
    n++;
  }
  free(body_text);
  if (discarded) printf("[trakt] %d paused that are old, dropped or already watched\n", discarded);

  // UP NEXT: Trakt's own next_episode for each recently watched show that has
  // no paused episode in the row.
  { int next2 = 0, finished = 0, future = 0, again = 0;
    long long now = (long long)time(NULL) * 1000;
    for (int i = 0; i < nc; i++) {
      const TkCandidate *c = &cand[i];
      int s = 0, e = 0, k, already = 0, target;
      char title_text[120];
      size_t L = strlen(c->imdb);
      if (c->watchedMs < 0 || !c->body_text) continue;
      const char *end_pos = js_end(c->body_text);
      int hasNext = tkNext(c->body_text, &s, &e, title_text, sizeof title_text);
      int allSeen = (int)js_num(c->body_text, end_pos, "completed", 0) >= (int)js_num(c->body_text, end_pos, "aired", 0);
      // SEEN IN FULL AND WATCHED AGAIN: the next one in order (rewatch.h). Its name comes
      // with the episode list, as every card's does.
      int rewatch = (!hasNext || allSeen) && rewatch_next(c->body_text, c->plays, now, &s, &e);
      if (rewatch) { title_text[0] = 0; again++; }
      else if (!hasNext) { finished++; continue; }
      // NOT AIRED YET: Trakt's next_episode can be an announced episode
      // (Invincible S5E1 in months, A Knight of the Seven Kingdoms S2E1 with
      // no date). When every aired episode is watched, the next one is
      // upcoming: ask its air date and keep it only when it airs within a
      // week (it then shows with its date); no date (TBA) stays out.
      if (allSeen && !rewatch) {
        long long premiere = tkPremiere(cab, c->traktId, s, e);
        char id[48];
        if (premiere > now && cwo_same_release(tkLastPremiere(cab, c), premiere)) premiere = c->watchedMs;
        if (premiere <= 0 || premiere > now + 7LL * 24 * 3600 * 1000) { future++; continue; }
        snprintf(id, sizeof id, "%s:%d:%d", c->imdb, s, e);
        cwo_mark_premiere(id, premiere);
      }
      for (k = 0; k < n; k++)
        if (!strncmp(out2[k].imdb, c->imdb, L) && (out2[k].imdb[L] == 0 || out2[k].imdb[L] == ':')) { already = 1; break; }
      // A PAUSE OLDER THAN THE SHOW'S LAST WATCH is stale: Blue Planet III
      // S1E1 paused a month ago kept the card on Episode 1 while Trakt's next
      // episode, after watching up to E5, is E6. The more recent of the two
      // wins, as in the official app (per show, the latest activity).
      if (already && out2[k].resumedMs >= c->watchedMs) continue;
      if (already) { target = k; discarded++; }
      else if (n < max) target = n++;
      else {
        int vel = 0;
        for (k = 1; k < n; k++) if (out2[k].resumedMs < out2[vel].resumedMs) vel = k;
        if (out2[vel].resumedMs >= c->watchedMs) continue;
        target = vel;
      }
      CatItem *d = &out2[target];
      memset(d, 0, sizeof *d);
      d->season = s; d->episode2 = e;
      snprintf(d->imdb, sizeof d->imdb, "%s:%d:%d", c->imdb, s, e);
      snprintf(d->kind, sizeof d->kind, "series");
      snprintf(d->nameEpisode, sizeof d->nameEpisode, "%s", title_text);
      d->resumedMs = c->watchedMs;
      if (nNextIds < TK_ULT_MAX) snprintf(nextIds[nNextIds++], sizeof nextIds[0], "%s", d->imdb);
      next2++;
      printf("[trakt] up next: %s (%s)\n", d->imdb, title_text);
    }
    printf("[trakt] %d series looked at: %d up next, %d of them watched again, %d finished or without a new episode, %d with the next one undated or more than 7 days away\n",
           nc, next2, again, finished, future); }
  { int a, b;
    for (a = 1; a < n; a++) {
      CatItem t = out2[a];
      for (b = a - 1; b >= 0 && out2[b].resumedMs < t.resumedMs; b--) out2[b + 1] = out2[b];
      out2[b + 1] = t;
    } }
  printf("[trakt] %d in progress\n", n);
  fflush(stdout);
  return n;
}

// Some clients get 401 only on the aggregated feed. The graph and the
// profiles' public history remain accessible with the same credential.
static char *socialByFollowed(const char *const *cab, int max) {
  char *list=net_download_with("https://api.trakt.tv/users/me/following?extended=full",10,cab);
  if(!list)return NULL;
  char *out=calloc(1,262144);size_t used=1;int n=0,queried=0;
  if(!out){free(list);return NULL;}out[0]='[';
  const char *p=strchr(list,'[');p=p?p+1:NULL;
  while(p&&*p&&n<max&&queried<8) {
    while(*p&&(unsigned char)*p<=' ')p++;
    if(*p!='{')break;
    const char *f=js_end(p),*u=strstr(p,"\"user\"");
    if(!u||u>=f){p=js_next(f);continue;}
    u=strchr(u,'{');const char *uf=js_end(u);char id[128]="",url[400];
    js_text(u,uf,"slug",id,sizeof id);
    if(!id[0] || strspn(id,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_")!=strlen(id)){p=js_next(f);continue;}
    queried++;
    snprintf(url,sizeof url,"https://api.trakt.tv/users/%s/watching?extended=full",id);
    char *body=net_download_with(url,8,cab);int now=body&&strchr(body,'{');
    if(!now){free(body);snprintf(url,sizeof url,"https://api.trakt.tv/users/%s/history?limit=1&extended=full",id);body=net_download_with(url,8,cab);}
    const char *b=body?strchr(body,'{'):NULL,*bf=b?js_end(b):NULL;
    if(b&&bf&&bf>b+1) {
      size_t un=(size_t)(uf-u),bn=(size_t)(bf-b-2);
      if(used+un+bn+80<262144){
        int k=snprintf(out+used,262144-used,"%s{\"user\":%.*s,%s%.*s}",n?",":"",(int)un,u,
            now?"\"action\":\"watching\",":"",(int)bn,b+1);
        used+=(size_t)k;n++;
      }
    }
    free(body);p=js_next(f);
  }
  out[used++]=']';out[used]=0;free(list);
  printf("[trakt] social: %d follows queried, %d activities\n",queried,n);
  return out;
}

// Reset by trakt_set: a new credential may have the scope that was missing.
static volatile int socialNoFeed;
void trakt_social_reevaluate(void) { socialNoFeed = 0; }

int trakt_social(CatItem *out2, int max) {
  const char *cab[4];
  char aut[200], key2[140], *body_text;
  const char *p;
  int n = 0;
  // THE AGGREGATED FEED DOES NOT EXIST FOR THIS ACCOUNT, and that doesn't change mid-
  // session. MEASURED on the LG: both /activities always answer 401, and the app
  // paid for both on EVERY home cycle before falling back. A new token
  // (trakt_set) clears the flag, because then the response may change.
  if (!on || max < 1) return 0;
  if (!trakt_headers(cab, aut, sizeof aut, key2, sizeof key2)) return 0;
  body_text = NULL;
  if (!socialNoFeed) {
    body_text = net_download_with(
      "https://api.trakt.tv/users/me/friends/activities?extended=full&page=1&limit=12",
      20, cab);
    // Accounts without the new social scope may get 401 on the `friends` graph,
    // although the token remains valid for history. `following` is the honest
    // fallback: still people chosen by the owner, never global activity.
    if (!body_text) body_text = net_download_with(
      "https://api.trakt.tv/users/me/following/activities?extended=full&page=1&limit=12",
      20, cab);
    if (!body_text) {
      socialNoFeed = 1;
      printf("[trakt] aggregated feed unavailable on this account; using follows\n");
      fflush(stdout);
    }
  }
  if (!body_text) body_text=socialByFollowed(cab,max);
  if (!body_text) { printf("[trakt] feed social indisponivel\n"); return 0; }
  p = strchr(body_text, '['); p = p ? p + 1 : NULL;
  while (p && *p && n < max) {
    const char *f, *bu, *bm, *bs, *be, *fb;
    CatItem *d;
    char imdb[24] = "", person[64] = "", action[32] = "";
    while (*p && (unsigned char)*p <= ' ') p++;
    if (*p != '{') break;
    f = js_end(p);
    bu = strstr(p, "\"user\"");
    bm = strstr(p, "\"movie\"");
    bs = strstr(p, "\"show\"");
    be = strstr(p, "\"episode\"");
    if (!bu || bu >= f || ((!bm || bm >= f) && (!bs || bs >= f))) {
      p = js_next(f); continue;
    }
    d = &out2[n]; memset(d, 0, sizeof *d);
    fb = js_end(strchr(bu, '{'));
    js_text(bu, fb, "name", person, sizeof person);
    if (!person[0]) js_text(bu, fb, "username", person, sizeof person);
    js_text(bu, fb, "slug", d->socialSlug, sizeof d->socialSlug);
    const char *avatar = strstr(bu, "\"avatar\"");
    if (avatar && avatar < fb) js_text(avatar, fb, "full", d->socialAvatar, sizeof d->socialAvatar);
    snprintf(d->socialName, sizeof d->socialName, "%s", person[0] ? person : "Friend");
    js_text(p, f, "action", action, sizeof action);
    snprintf(d->country, sizeof d->country, "%s", person[0] ? person : "Amigo");
    snprintf(d->provName, sizeof d->provName, "%s",
             !strcmp(action,"watching") ? "watching now" :
             !strcmp(action, "watch") || !strcmp(action, "scrobble") ? "assistiu" :
             !strcmp(action, "checkin") ? "checked in" :
             !strcmp(action, "rating") ? "avaliou" : "recent activity");
    snprintf(d->socialAction, sizeof d->socialAction, "%s", d->provName);
    if (bs && bs < f) {
      fb = js_end(strchr(bs, '{'));
      js_text(bs, fb, "title", d->title_text, sizeof d->title_text);
      js_text(bs, fb, "imdb", imdb, sizeof imdb);
      snprintf(d->kind, sizeof d->kind, "series");
      ofBlockTrakt(d, bs, fb, "series");
      if (be && be < f) {
        const char *fe = js_end(strchr(be, '{'));
        d->season = (int)js_num(be, fe, "season", 0);
        d->episode2 = (int)js_num(be, fe, "number", 0);
        js_text(be, fe, "title", d->nameEpisode, sizeof d->nameEpisode);
        // i18n here, on a worker thread: it is safe. The table is const and
        // lang_register returns on the first line when NUVIO_TEXTO_DUMP is not
        // on. The label is KEPT in the item, so changing the language
        // requires a rebuild — and settings.c already calls desc_repeat() on that change.
        snprintf(d->direction, sizeof d->direction, i18n("S%dE%d%s%s"), d->season,
                 d->episode2, d->nameEpisode[0] ? "  \xc2\xb7  " : "",
                 d->nameEpisode);
      }
    } else {
      fb = js_end(strchr(bm, '{'));
      js_text(bm, fb, "title", d->title_text, sizeof d->title_text);
      js_text(bm, fb, "imdb", imdb, sizeof imdb);
      snprintf(d->kind, sizeof d->kind, "movie");
      ofBlockTrakt(d, bm, fb, "movie");
      snprintf(d->direction, sizeof d->direction, "Filme");
    }
    if (!imdb[0]) { p = js_next(f); continue; }
    snprintf(d->imdb, sizeof d->imdb, "%s", imdb);
    n++;
    p = js_next(f);
  }
  free(body_text);
  // The feed already comes ordered from most recent. Artwork is resolved in parallel,
  // with the same three-connection limit used by Continue Assistindo.
  if (n > 0) {
    TaskEnf *tasksSoc = calloc((size_t)n, sizeof *tasksSoc);
    if (tasksSoc) {
      pthread_t threads[TK_THREADS]; int created = 0, q;
      enfTasks = tasksSoc; enfN = n; enfNext = 0;
      for (q = 0; q < n; q++) {
        tasksSoc[q].d = &out2[q];
        snprintf(tasksSoc[q].kind, sizeof tasksSoc[q].kind, "%s", out2[q].kind);
      }
      for (q = 0; q < TK_THREADS; q++)
        if (pthread_create(&threads[created], NULL, threadDecorate, NULL) == 0) created++;
      if (!created) threadDecorate(NULL);
      for (q = 0; q < created; q++) pthread_join(threads[q], NULL);
      // Unavailable artwork can't erase a real person from the feed.
      free(tasksSoc); enfTasks = NULL; enfN = 0;
    }
  }
  printf("[trakt] %d friend activities\n", n); fflush(stdout);
  return n;
}

static void profileGenre(ProfileData *d, const char *name_str) {
  int i;
  if (!name_str || !*name_str) return;
  static const char *en[]={"drama","science-fiction","comedy","crime","thriller","action","mystery","history","fantasy","horror","adventure","romance","documentary","animation"};
  static const char *pt[]={"Drama","Science Fiction","Comedy","Crime","Thriller","Action","Mystery","History","Fantasy","Horror","Adventure","Romance","Documentary","Animation"};
  for (unsigned k=0;k<sizeof en/sizeof *en;k++) if(!strcmp(name_str,en[k])) {name_str=pt[k];break;}
  for (i=0;i<d->nGenres;i++) if (!strcmp(d->genres[i].name_str,name_str)) {
    d->genres[i].amount++; return;
  }
  if (d->nGenres < PROFILE_MAX_GENRES) {
    ProfileGenre *g=&d->genres[d->nGenres++];
    snprintf(g->name_str,sizeof g->name_str,"%s",name_str); g->amount=1;
  }
}

static void profileGenresJson(ProfileData *d, const char *b, const char *f) {
  const char *g = strstr(b,"\"genres\"");
  if (!g || g >= f || !(g=strchr(g,'[')) || g>=f) return;
  g++;
  while (g < f) {
    char name_str[40]; size_t n=0;
    while (g<f && *g!='\"' && *g!=']') g++;
    if (g>=f || *g==']') break;
    g++;
    while (g<f && *g!='\"' && n+1<sizeof name_str) name_str[n++]=*g++;
    name_str[n]=0; profileGenre(d,name_str);
    if (g<f) g++;
  }
}

int trakt_profile(ProfileData *d) {
  const char *cab[4]; char aut[200],key2[140],url[360],*body_text;
  time_t now=time(NULL); struct tm tmv=*localtime(&now);
  char start[48]; int daysNoMonth;
  ProfileHighlight *ranking;
  int nRanking = 0;
  if (!d || !on) return 0;
  memset(d,0,sizeof *d);
  if (!trakt_headers(cab,aut,sizeof aut,key2,sizeof key2)) return 0;
  static const char *months[]={"January","February","March","April","May","June","July","August","September","October","November","December"};
  // THE MONTH GOES THROUGH THE TABLE HERE, at composition: "Setembro 2026" is a built
  // string, and text.c's translation matches the whole string — it would never find
  // a key for it. The photo 06-profile.png showed "Setembro 2026" in the middle of
  // an English screen.
  snprintf(d->period,sizeof d->period,"%s %d",i18n(months[tmv.tm_mon]),tmv.tm_year+1900);
  struct tm first=tmv;
  first.tm_mday=1;first.tm_hour=first.tm_min=first.tm_sec=0;first.tm_isdst=-1;
  time_t limit=mktime(&first);struct tm utc;
  gmtime_r(&limit,&utc);
  strftime(start,sizeof start,"%Y-%m-%dT%H%%3A%M%%3A%SZ",&utc);
  // Profile and avatar. The avatar may be WebP on the new Trakt; the renderer only
  // requests it if the firmware accepts it, and the screen remains complete without it.
  body_text=net_download_with("https://api.trakt.tv/users/settings?extended=full",15,cab);
  if(body_text){ const char *u=strstr(body_text,"\"user\""); const char *fu=u?js_end(strchr(u,'{')):NULL;
    if(u&&fu){js_text(u,fu,"name",d->name_str,sizeof d->name_str);js_text(u,fu,"username",d->user,sizeof d->user);
      js_text(u,fu,"full",d->avatar,sizeof d->avatar);} free(body_text); }
  snprintf(url,sizeof url,
    "https://api.trakt.tv/users/me/history?start_at=%s&extended=full&page=1&limit=100",start);
  body_text=net_download_with(url,25,cab);
  if (!body_text || !strchr(body_text, '[')) { free(body_text); return 0; }
  ranking = calloc(100, sizeof *ranking);
  if (!ranking) { free(body_text); return 0; }
  d->partial = 1;
  snprintf(d->notice, sizeof d->notice,
           "A slice of the 100 most recent plays this month. Durations reported by Trakt.");
  { const char *p=strchr(body_text,'['); p=p?p+1:NULL;
    while(p&&*p){
      const char *f,*bm,*bs,*be,*obj,*fo; char watched[32]="",imdb[24]="",title_text[128]="";
      int runtime=0,t=0,e=0,hi=-1;
      while(*p&&(unsigned char)*p<=' ')p++; if(*p!='{')break; f=js_end(p);
      js_text(p,f,"watched_at",watched,sizeof watched);
      bm=strstr(p,"\"movie\""); bs=strstr(p,"\"show\""); be=strstr(p,"\"episode\"");
      obj=(bs&&bs<f)?bs:((bm&&bm<f)?bm:NULL); if(!obj){p=js_next(f);continue;}
      fo=js_end(strchr(obj,'{')); js_text(obj,fo,"title",title_text,sizeof title_text); js_text(obj,fo,"imdb",imdb,sizeof imdb);
      runtime=(int)js_num(obj,fo,"runtime",0); profileGenresJson(d,obj,fo);
      if(be&&be<f){const char *fe=js_end(strchr(be,'{'));t=(int)js_num(be,fe,"season",0);e=(int)js_num(be,fe,"number",0);
        {int re=(int)js_num(be,fe,"runtime",0);if(re>0)runtime=re;} d->episodes++;}
      else d->movies++;
      d->plays++; if (runtime > 0) d->minutes += runtime;
      { int y,m,day,h,mi,s;
        if(sscanf(watched,"%d-%d-%dT%d:%d:%d",&y,&m,&day,&h,&mi,&s)==6){
          struct tm wt={0},local;wt.tm_year=y-1900;wt.tm_mon=m-1;wt.tm_mday=day;
          wt.tm_hour=h;wt.tm_min=mi;wt.tm_sec=s;time_t stamp=timegm(&wt);
          localtime_r(&stamp,&local);
          if(local.tm_year==tmv.tm_year&&local.tm_mon==tmv.tm_mon&&local.tm_mday>=1&&local.tm_mday<=31)
            d->activity[local.tm_mday-1]++;
        }
      }
      for(int i=0;i<nRanking;i++)if(imdb[0]&&!strcmp(ranking[i].id,imdb)){hi=i;break;}
      if(hi<0&&imdb[0]&&nRanking<100){hi=nRanking++;ProfileHighlight *h=&ranking[hi];
        snprintf(h->id,sizeof h->id,"%s",imdb);snprintf(h->title_text,sizeof h->title_text,"%s",title_text);
        if(t>0&&e>0)snprintf(h->detail,sizeof h->detail,i18n("S%dE%d"),t,e);else snprintf(h->detail,sizeof h->detail,"Filme");
        if(imdb[0]){snprintf(h->poster,sizeof h->poster,"https://images.metahub.space/poster/medium/%s/img",imdb);
          snprintf(h->backdrop,sizeof h->backdrop,"https://images.metahub.space/background/medium/%s/img",imdb);}}
      if(hi>=0){ranking[hi].plays++;if(runtime>0)ranking[hi].minutes+=runtime;}
      p=js_next(f);
    }
  }
  free(body_text);
  for(int i=0;i<nRanking;i++)for(int j=i+1;j<nRanking;j++)
    if(ranking[j].plays>ranking[i].plays){ProfileHighlight x=ranking[i];ranking[i]=ranking[j];ranking[j]=x;}
  d->nHighlights=nRanking<PROFILE_MAX_HIGHLIGHTS?nRanking:PROFILE_MAX_HIGHLIGHTS;
  memcpy(d->highlights,ranking,d->nHighlights*sizeof *ranking);
  free(ranking);
  daysNoMonth=31; if(tmv.tm_mon==1) daysNoMonth=((tmv.tm_year+1900)%4==0)?29:28;
  else if(tmv.tm_mon==3||tmv.tm_mon==5||tmv.tm_mon==8||tmv.tm_mon==10)daysNoMonth=30;
  d->nDays=daysNoMonth;
  {struct tm first=tmv;first.tm_mday=1;mktime(&first);d->firstDayWeek=first.tm_wday;}
  for(int i=0;i<d->nDays;i++)if(d->activity[i])d->daysActiveMonth++;
  // A monthly slice doesn't prove annual activity.
  d->daysActiveYear=0;
  for(int i=tmv.tm_mday-1;i>=0&&i<d->nDays;i--){if(!d->activity[i])break;d->streakCurrent++;}
  // Sorts highlights and genres by volume so the visual reading is honest.
  for(int i=0;i<d->nHighlights;i++)for(int j=i+1;j<d->nHighlights;j++)if(d->highlights[j].plays>d->highlights[i].plays){ProfileHighlight x=d->highlights[i];d->highlights[i]=d->highlights[j];d->highlights[j]=x;}
  for(int i=0;i<d->nGenres;i++)for(int j=i+1;j<d->nGenres;j++)if(d->genres[j].amount>d->genres[i].amount){ProfileGenre x=d->genres[i];d->genres[i]=d->genres[j];d->genres[j]=x;}
  printf("[trakt] profile: %d plays, %d min, %d highlights\n",d->plays,d->minutes,d->nHighlights);fflush(stdout);
  return 1;
}

// --- gravar progresso -------------------------------------------------------

// WHAT TRAKT HAS NOT ACCEPTED YET. A mark used to be sent once and its answer never looked
// at: with the token expired (they last a day), the network away or Trakt down, the place was
// lost there while this TV went on showing it (Roro, 2026-12-30, "Dune: Part Two"). Now every
// mark waits here, and in a file, until Trakt answers; the newest one of a title replaces the
// older. Two days at most: later than that it would write over what another device knows.
#define MARKS_FILE "trakt-pending.txt"
#define MARKS_MAX 16
#define MARKS_KEEP_SEC (2 * 24 * 3600L)
typedef struct { char id[64]; double pos, dur; long at; int profile; unsigned serial; } Mark;
static Mark marks[MARKS_MAX];
static int nMarks, marksRead, marksAgain;   // marksAgain: failures in a row
static unsigned marksSerial;
static long marksTryAt;                     // 0 = at the next pump
static pthread_t threadBrand;
static pthread_mutex_t lockBrand = PTHREAD_MUTEX_INITIALIZER;
static int threadBrandLive;

// The four below: with lockBrand held.
static void marksWrite(void) {
  char out[MARKS_MAX * 140];
  size_t n = 0;
  out[0] = 0;
  for (int i = 0; i < nMarks; i++)
    n += (size_t)snprintf(out + n, sizeof out - n, "%d\t%s\t%.1f\t%.1f\t%ld\n", marks[i].profile, marks[i].id,
                          marks[i].pos, marks[i].dur, marks[i].at);
  if (nMarks) data_write(MARKS_FILE, out); else data_erase(MARKS_FILE);
}
static void marksDrop(int i) {
  memmove(marks + i, marks + i + 1, (size_t)(--nMarks - i) * sizeof *marks);
}
static void marksLoad(void) {
  char *text, *line, *save = NULL;
  if (marksRead) return;
  marksRead = 1;
  text = data_read(MARKS_FILE);
  for (line = text ? strtok_r(text, "\n", &save) : NULL; line && nMarks < MARKS_MAX; line = strtok_r(NULL, "\n", &save)) {
    Mark m;
    memset(&m, 0, sizeof m);
    if (sscanf(line, "%d\t%63[^\t]\t%lf\t%lf\t%ld", &m.profile, m.id, &m.pos, &m.dur, &m.at) != 5 || m.dur <= 1.0) continue;
    m.serial = ++marksSerial;
    marks[nMarks++] = m;
  }
  free(text);
}
static int marksNext(void) {
  const long now = (long)time(NULL);
  for (int i = 0; i < nMarks; i++) {
    if (now - marks[i].at > MARKS_KEEP_SEC) { marksDrop(i--); marksWrite(); continue; }
    if (marks[i].profile == profiles_active()) return i;
  }
  return -1;
}

// The HTTP status, 0 when there was no answer.
static int sendOneBrand(const char *brand, double pos, double dur) {
  const char *cab[4];
  char aut[200], key2[140], body_text[400], ids[48], *r;
  char id[64];
  int t = 0, e = 0, stop, status = 0;
  char *dp;
  double pct;
  snprintf(id, sizeof id, "%s", brand);
  // "tt123:1:2", and "tmdb:123:1:2" for a title that has no IMDb id: its own colon comes first.
  dp = strchr(id, ':');
  if (dp && !strncmp(id, "tmdb:", 5)) dp = strchr(dp + 1, ':');
  if (dp) { sscanf(dp + 1, "%d:%d", &t, &e); *dp = 0; }
  // The player speaks the addon's numbering; Trakt wants its own (anime).
  { int ms, me; if (t > 0 && e > 0 && trakt_map_to_trakt(id, t, e, &ms, &me)) { t = ms; e = me; } }
  if (!strncmp(id, "tmdb:", 5)) snprintf(ids, sizeof ids, "{\"tmdb\":%ld}", atol(id + 5));
  else snprintf(ids, sizeof ids, "{\"imdb\":\"%.32s\"}", id);
  pct = 100.0 * pos / dur;
  if (pct < 0.0) pct = 0.0;
  if (pct > 100.0) pct = 100.0;

  if (!trakt_headers(cab, aut, sizeof aut, key2, sizeof key2)) return 0;

  // Pause preserves the position; stop records completion. We keep this client's
  // conservative 90% threshold: from 80% stop would already call it watched. Trakt takes a
  // pause without a /scrobble/start before it (Roro's Dune, 2026-12-30).
  stop = pct >= 90;
  if (t > 0 && e > 0)
    snprintf(body_text, sizeof body_text,
             "{\"show\":{\"ids\":%s},"
             "\"episode\":{\"season\":%d,\"number\":%d},\"progress\":%.2f}",
             ids, t, e, pct);
  else
    snprintf(body_text, sizeof body_text,
             "{\"movie\":{\"ids\":%s},\"progress\":%.2f}",
             ids, pct);

  r = net_post_st(stop ? "https://api.trakt.tv/scrobble/stop" :
                         "https://api.trakt.tv/scrobble/pause", 20, cab, body_text, &status);
  printf("[trakt] %s %s %.1f%% -> HTTP %d\n", stop ? "stop" : "pause", brand, pct, status);
  fflush(stdout);
  free(r);
  return status;
}
// Worth another try: no answer, the token, too many requests, Trakt down. Any other answer is
// a last word (201 taken, 409 it has it already, 404 it doesn't know the title, 422).
static int markAgain(int status) {
  return !status || status == 401 || status == 408 || status == 429 || status >= 500;
}
static void *sendBrand(void *u) {
  (void)u;
  for (;;) {
    Mark m;
    int i, status;
    pthread_mutex_lock(&lockBrand);
    i = marksNext();
    if (i < 0) { threadBrandLive = 0; pthread_mutex_unlock(&lockBrand); return NULL; }
    m = marks[i];
    pthread_mutex_unlock(&lockBrand);
    status = sendOneBrand(m.id, m.pos, m.dur);
    pthread_mutex_lock(&lockBrand);
    if (markAgain(status)) {
      // One newer than this may have arrived meanwhile: it waits its turn with the others.
      static const int WAIT[] = { 15, 60, 300, 900 };
      const int s = WAIT[marksAgain < 3 ? marksAgain : 3];
      marksAgain++;
      marksTryAt = (long)time(NULL) + s;
      printf("[trakt] %d waiting for Trakt, again in %d s\n", nMarks, s); fflush(stdout);
      threadBrandLive = 0;
      pthread_mutex_unlock(&lockBrand);
      return NULL;
    }
    marksAgain = 0;
    for (i = 0; i < nMarks; i++) if (marks[i].serial == m.serial) { marksDrop(i); marksWrite(); break; }
    pthread_mutex_unlock(&lockBrand);
  }
}
static void marksStart(void) {   // with lockBrand held
  if (threadBrandLive) return;
  threadBrandLive = 1;
  if (pthread_create(&threadBrand, NULL, sendBrand, NULL) != 0) threadBrandLive = 0;
  else pthread_detach(threadBrand);
}

void trakt_mark(const char *imdb, double posSec, double durSec) {
  Mark m;
  if (!on || !imdb || !*imdb || durSec <= 1.0) return;
  memset(&m, 0, sizeof m);
  snprintf(m.id, sizeof m.id, "%s", imdb);
  m.pos = posSec; m.dur = durSec; m.at = (long)time(NULL); m.profile = profiles_active();
  pthread_mutex_lock(&lockBrand);
  marksLoad();
  for (int i = 0; i < nMarks; i++)
    if (marks[i].profile == m.profile && !strcmp(marks[i].id, m.id)) { marksDrop(i); break; }
  if (nMarks == MARKS_MAX) marksDrop(0);
  m.serial = ++marksSerial;
  marks[nMarks++] = m;
  marksWrite();
  marksStart();
  pthread_mutex_unlock(&lockBrand);
}

void trakt_mark_pump(long nowSec) {
  if (!on || stateRead(&credRefused)) return;   // the renewal comes first (trakt_auth_step)
  if (pthread_mutex_trylock(&lockBrand)) return;
  marksLoad();
  if (marksSoon) { marksSoon = 0; marksTryAt = 0; marksAgain = 0; }
  if (nMarks && !threadBrandLive && (!marksTryAt || nowSec >= marksTryAt) && marksNext() >= 0) marksStart();
  pthread_mutex_unlock(&lockBrand);
}

// Taken out of Continue Watching, or marked by hand: a place still waiting would bring it back.
static void marksForget(const char *imdb) {
  size_t k = !strncmp(imdb, "tmdb:", 5) ? 5 : 0;
  int gone = 0;
  k += strcspn(imdb + k, ":");
  pthread_mutex_lock(&lockBrand);
  marksLoad();
  for (int i = 0; i < nMarks; i++)
    if (marks[i].profile == profiles_active() && !strncmp(marks[i].id, imdb, k) && (!marks[i].id[k] || marks[i].id[k] == ':')) {
      marksDrop(i--); gone = 1;
    }
  if (gone) marksWrite();
  pthread_mutex_unlock(&lockBrand);
}

void trakt_mark_wait(int ms) {
  for (;; ms -= 10) {
    int live;
    pthread_mutex_lock(&lockBrand); live = threadBrandLive; pthread_mutex_unlock(&lockBrand);
    if (!live) return;
    if (ms <= 0) { printf("[trakt] closing with the last mark on its way; if it fails it goes at the next start\n"); return; }
    usleep(10000);
  }
}

// --- WATCHLIST: write and read ------------------------------------------------
//
// The "+" button on the title screen only touched a local vector (library.c), so
// the owner's list on other devices never knew. Now it talks to Trakt,
// which is already the source of truth for the rest of the app.
//
// THE STATE matters too: without reading it back, the button showed "+" even for a
// title that was already on the list, and a second tap would add it again.
// ci->inList is already filled in by trakt_list during discovery; what was missing was
// keeping that field up to date after a write of ours.
static char targetList[24];
static char targetListKind[8];
static int  targetAdd, threadListLive;
static pthread_t threadList;

static void *sendList(void *u) {
  const char *cab[4];
  char aut[200], key2[140], url[120], body_text[200], id[24], kindItemBuf[8];
  char *resp;
  int status = 0, confirmed;
  int add;
  (void)u;
  pthread_mutex_lock(&lockList);
  snprintf(id, sizeof id, "%s", targetList);
  snprintf(kindItemBuf, sizeof kindItemBuf, "%s", targetListKind);
  add = targetAdd;
  pthread_mutex_unlock(&lockList);
  if (!trakt_headers(cab, aut, sizeof aut, key2, sizeof key2)) {
    stateWrite(&listState, TK_OP_CRASH);
    pthread_mutex_lock(&lockList); threadListLive = 0; pthread_mutex_unlock(&lockList);
    return NULL;
  }
  // The type is part of the intent: sending movie and series together lets the API
  // resolve the IMDb in the wrong scope and makes the confirmation ambiguous.
  // A card from a TMDB-based row has no IMDb id, only "tmdb:<n>": it goes as
  // {"tmdb": n}. Before, it went as {"imdb":"tmdb"} and Trakt matched nothing.
  { char ids[64];
    if (!strncmp(id, "tmdb:", 5)) snprintf(ids, sizeof ids, "{\"tmdb\":%ld}", atol(id + 5));
    else snprintf(ids, sizeof ids, "{\"imdb\":\"%s\"}", id);
    snprintf(body_text, sizeof body_text, "{\"%s\":[{\"ids\":%s}]}",
             !strcmp(kindItemBuf, "series") ? "shows" : "movies", ids); }
  snprintf(url, sizeof url, "https://api.trakt.tv/sync/watchlist%s",
           add ? "" : "/remove");
  resp = net_post_st(url, 20, cab, body_text, &status);
  confirmed = status >= 200 && status < 300;
  if (confirmed) wlMark(id, add);
  stateWrite(&listState, confirmed ? TK_OP_CONFIRMED : TK_OP_CRASH);
  printf("[trakt] watchlist %s %s (%s) -> %s (HTTP %d)\n",
         add ? "add" : "del", id, kindItemBuf,
         confirmed ? "confirmed" : "failed", status);
  fflush(stdout);
  free(resp);
  pthread_mutex_lock(&lockList); threadListLive = 0; pthread_mutex_unlock(&lockList);
  return NULL;
}

// --- mark/unmark as WATCHED -----------------------------------------
//
// A DIFFERENT endpoint from trakt_mark: that one is /scrobble/pause ("I stopped here"),
// which the player uses on exit. This one is /sync/history ("I watched"), which is what the
// eye button means.
//
// trakt_mark couldn't be reused: it has a `durSec <= 1.0 -> return` guard
// to avoid sending a scrobble with an invalid duration, and the eye's caller passed
// exactly dur=1.0 — the function returned on the first line and NOTHING was sent. The
// button seemed to work (the local mirror changed) and Trakt never knew.
static pthread_t threadHist;
static int       threadHistLive, histAdd;
static char      targetHist[24];
static char      targetHistKind[8];

static void *sendHistory(void *u) {
  const char *cab[4];
  char aut[200], key2[140], url[120], body_text[200], id[24], kindItemBuf[8];
  char *resp;
  int status = 0, confirmed;
  int mark;
  (void)u;
  pthread_mutex_lock(&lockHistory);
  snprintf(id, sizeof id, "%s", targetHist);
  snprintf(kindItemBuf, sizeof kindItemBuf, "%s", targetHistKind);
  mark = histAdd;
  pthread_mutex_unlock(&lockHistory);
  if (!trakt_headers(cab, aut, sizeof aut, key2, sizeof key2)) {
    stateWrite(&historyState, TK_OP_CRASH);
    pthread_mutex_lock(&lockHistory); threadHistLive = 0; pthread_mutex_unlock(&lockHistory);
    return NULL;
  }
  // The command's scope is explicit. For a series, the target is the show, not an
  // episode derived from progress nor a second vector of the opposite type.
  // A card from a TMDB-based row has no IMDb id, only "tmdb:<n>": it goes as
  // {"tmdb": n}. Before, it went as {"imdb":"tmdb"} and Trakt matched nothing.
  { char ids[64];
    if (!strncmp(id, "tmdb:", 5)) snprintf(ids, sizeof ids, "{\"tmdb\":%ld}", atol(id + 5));
    else snprintf(ids, sizeof ids, "{\"imdb\":\"%s\"}", id);
    snprintf(body_text, sizeof body_text, "{\"%s\":[{\"ids\":%s}]}",
             !strcmp(kindItemBuf, "series") ? "shows" : "movies", ids); }
  snprintf(url, sizeof url, "https://api.trakt.tv/sync/history%s",
           mark ? "" : "/remove");
  resp = net_post_st(url, 20, cab, body_text, &status);
  confirmed = status >= 200 && status < 300;
  stateWrite(&historyState, confirmed ? TK_OP_CONFIRMED : TK_OP_CRASH);
  if (confirmed) cat_history_set_id(id, kindItemBuf, mark);
  printf("[trakt] history %s %s (%s) -> %s (HTTP %d)\n",
         mark ? "add" : "del", id, kindItemBuf,
         confirmed ? "confirmed" : "failed", status);
  fflush(stdout);
  free(resp);
  pthread_mutex_lock(&lockHistory); threadHistLive = 0; pthread_mutex_unlock(&lockHistory);
  return NULL;
}

int trakt_watched_kind(const char *imdb, const char *kind, int mark) {
  const char *dp;
  // EVERY REFUSAL SPEAKS. Both exits here were SILENT, and the owner's report was
  // exactly "I click and nothing shows up in the log" — without a line there's no way to
  // tell "Trakt is disabled" from "there's already a request in flight" from "the request
  // went out and the server refused". Silence can't be diagnosed.
  if (!on || !imdb || imdb[0] != 't') {
    printf("[trakt] history refused: %s (id=%s)\n",
           !on ? "Trakt off" : "id invalido", imdb ? imdb : "(null)");
    fflush(stdout);
    stateWrite(&historyState, TK_OP_CRASH);
    return 0;
  }
  pthread_mutex_lock(&lockHistory);
  if (threadHistLive) {
    pthread_mutex_unlock(&lockHistory);
    // THIS IS THE EXIT THAT MISLEADS THE MOST: the previous request is still in flight (up to
    // 20 s of timeout), the function returns 0 and the modal shows failure though nothing
    // was attempted. Now it SAYS so, and writes the state — without this the modal
    // had the same "did nothing" look as a server refusal.
    printf("[trakt] history busy: a request is already in flight, %s ignored\n", imdb);
    fflush(stdout);
    stateWrite(&historyState, TK_OP_CRASH);
    return 0;
  }
  // "tt123:2:5" (episode) becomes "tt123": the history is of the TITLE.
  // "tmdb:238" keeps its number (cut at the SECOND ':').
  dp = strchr(imdb, ':');
  if (dp && !strncmp(imdb, "tmdb:", 5)) dp = strchr(dp + 1, ':');
  { size_t k = dp ? (size_t)(dp - imdb) : strlen(imdb);
    if (k >= sizeof targetHist) k = sizeof targetHist - 1;
    memcpy(targetHist, imdb, k); targetHist[k] = 0; }
  snprintf(targetHistKind, sizeof targetHistKind, "%s", kind_item(kind, imdb));
  histAdd = mark;
  stateWrite(&historyState, TK_OP_PENDING);
  threadHistLive = 1;
  pthread_mutex_unlock(&lockHistory);
  if (pthread_create(&threadHist, NULL, sendHistory, NULL) != 0) {
    pthread_mutex_lock(&lockHistory); threadHistLive = 0; pthread_mutex_unlock(&lockHistory);
    stateWrite(&historyState, TK_OP_CRASH);
    return 0;
  }
  else pthread_detach(threadHist);
  return 1;
}

int trakt_watchlist_kind(const char *imdb, const char *kind, int add) {
  const char *dp;
  if (!on || !imdb || imdb[0] != 't') {
    stateWrite(&listState, TK_OP_CRASH);
    return 0;
  }
  pthread_mutex_lock(&lockList);
  if (threadListLive) {
    pthread_mutex_unlock(&lockList);
    return 0;
  }
  // "tmdb:238" keeps its number, as in trakt_watched_kind.
  dp = strchr(imdb, ':');
  if (dp && !strncmp(imdb, "tmdb:", 5)) dp = strchr(dp + 1, ':');
  { size_t k = dp ? (size_t)(dp - imdb) : strlen(imdb);
    if (k >= sizeof targetList) k = sizeof targetList - 1;
    memcpy(targetList, imdb, k); targetList[k] = 0; }
  snprintf(targetListKind, sizeof targetListKind, "%s", kind_item(kind, imdb));
  targetAdd = add;
  stateWrite(&listState, TK_OP_PENDING);
  threadListLive = 1;
  pthread_mutex_unlock(&lockList);
  if (pthread_create(&threadList, NULL, sendList, NULL) != 0) {
    pthread_mutex_lock(&lockList); threadListLive = 0; pthread_mutex_unlock(&lockList);
    stateWrite(&listState, TK_OP_CRASH);
    return 0;
  }
  else pthread_detach(threadList);
  return 1;
}

void trakt_watched(const char *imdb, int mark) {
  (void)trakt_watched_kind(imdb, cat_kind_by_imdb(imdb), mark);
}

void trakt_watchlist(const char *imdb, int add) {
  (void)trakt_watchlist_kind(imdb, cat_kind_by_imdb(imdb), add);
}

// --- RATINGS ----------------------------------------------------------------
typedef struct { char id[24]; char kind[12]; int rating; } TkRating;
static struct { char id[24]; int rating; } ratingsLocal[128];
static int nRatingsLocal;
static pthread_mutex_t lockRatings = PTHREAD_MUTEX_INITIALIZER;

static void storeRating(const char *id, int rating) {
  int i;
  pthread_mutex_lock(&lockRatings);
  for (i = 0; i < nRatingsLocal && strcmp(ratingsLocal[i].id, id); i++) {}
  if (i == nRatingsLocal) {
    if (nRatingsLocal < (int)(sizeof ratingsLocal / sizeof *ratingsLocal)) nRatingsLocal++;
    else i = nRatingsLocal - 1;
    snprintf(ratingsLocal[i].id, sizeof ratingsLocal[i].id, "%s", id);
  }
  ratingsLocal[i].rating = rating;
  pthread_mutex_unlock(&lockRatings);
}

int trakt_rating_local(const char *imdb) {
  int rating = -1;
  if (!imdb) return -1;
  pthread_mutex_lock(&lockRatings);
  for (int i = 0; i < nRatingsLocal; i++)
    if (!strncmp(ratingsLocal[i].id, imdb, strlen(ratingsLocal[i].id)) &&
        (imdb[strlen(ratingsLocal[i].id)] == 0 || imdb[strlen(ratingsLocal[i].id)] == ':'))
      { rating = ratingsLocal[i].rating; break; }
  pthread_mutex_unlock(&lockRatings);
  return rating;
}

static void *sendRating(void *u) {
  TkRating *n = (TkRating *)u;
  const char *cab[4];
  char aut[200], key2[140], body_text[200];
  const char *group2 = !strcmp(n->kind, "series") ? "shows" : "movies";
  int status = 0;
  if (trakt_headers(cab, aut, sizeof aut, key2, sizeof key2)) {
    if (n->rating > 0)
      snprintf(body_text, sizeof body_text, "{\"%s\":[{\"rating\":%d,\"ids\":{\"imdb\":\"%s\"}}]}",
               group2, n->rating, n->id);
    else
      snprintf(body_text, sizeof body_text, "{\"%s\":[{\"ids\":{\"imdb\":\"%s\"}}]}", group2, n->id);
    char *resp = net_post_st(n->rating > 0 ? "https://api.trakt.tv/sync/ratings"
                                            : "https://api.trakt.tv/sync/ratings/remove",
                                20, cab, body_text, &status);
    free(resp);
  }
  printf("[trakt] rating %d for %s (%s) -> HTTP %d\n", n->rating, n->id, n->kind, status);
  fflush(stdout);
  free(n);
  return NULL;
}

int trakt_rate(const char *imdb, const char *kind, int rating) {
  TkRating *n;
  pthread_t t;
  const char *dp;
  if (!on || !imdb || imdb[0] != 't') return 0;
  if (rating < 0 || rating > 10) rating = 0;
  n = (TkRating *)calloc(1, sizeof *n);
  if (!n) return 0;
  dp = strchr(imdb, ':');
  { size_t k = dp ? (size_t)(dp - imdb) : strlen(imdb);
    if (k >= sizeof n->id) k = sizeof n->id - 1;
    memcpy(n->id, imdb, k); n->id[k] = 0; }
  snprintf(n->kind, sizeof n->kind, "%s", kind_item(kind, imdb));
  n->rating = rating;
  storeRating(n->id, rating);
  if (pthread_create(&t, NULL, sendRating, n) != 0) { free(n); return 0; }
  pthread_detach(t);
  return 1;
}

// --- HOME ROWS STRAIGHT FROM TRAKT ------------------------------------------
//
// Roro's ask (2026-12-06): "more such as my saved shows and saved movies on the
// Home without relying on addons". The Library already showed the watchlist and
// collection, but as a mixed grid; these are proper Home rows that the rows
// sheet can switch on, move and restyle like any catalog. discovery.c turns
// them into synthetic catalogs (base "trakt:") — see traktDecls there.

// The movie/show object inside a list element. Searches the KEY ("show":{),
// not the word: `"type":"show"` comes before it in every sync element.
static const char *blockMedia(const char *p, const char *f, const char *key2) {
  char target[16];
  const char *q = p;
  size_t L;
  snprintf(target, sizeof target, "\"%s\"", key2);
  L = strlen(target);
  while ((q = strstr(q, target)) && q < f) {
    const char *r = q + L;
    while (*r == ' ') r++;
    if (*r == ':') {
      r++;
      while (*r == ' ') r++;
      if (*r == '{') return r;
    }
    q += L;
  }
  return NULL;
}

// An element of the raw answer: where it is and when it was added. Sorting
// these and parsing only the winners keeps a 400-title watchlist from costing
// 400 CatItem (~16 KB each) on a TV with a tight memory ceiling.
typedef struct { const char *p, *f; long long when; int seq, series2; } TkElem;

static int tkElemMoreNew(const void *a, const void *b) {
  long long x = ((const TkElem *)a)->when, y = ((const TkElem *)b)->when;
  // qsort is not stable: titles added together keep Trakt's order.
  if (x == y) return ((const TkElem *)a)->seq - ((const TkElem *)b)->seq;
  return x < y ? 1 : -1;
}

static long long tkElemWhen(const char *p, const char *f) {
  char when[40] = "";
  // Only the element's OWN keys, wherever they come: the movie/show object may
  // be written before them, and it has dates of its own.
  if (!js_text_root_em(p, f, "listed_at", when, sizeof when))
    if (!js_text_root_em(p, f, "last_collected_at", when, sizeof when))
      js_text_root_em(p, f, "collected_at", when, sizeof when);
  return when[0] ? js_ms_iso(when) : 0;
}

// One element -> CatItem. `elemEhMedia` = the element itself is the movie/show
// (recommendations); otherwise the object sits under "movie"/"show".
static int tkRowItem(const char *p, const char *f, const char *kindDefault,
                     int elemEhMedia, CatItem *d) {
  const char *b = NULL, *fb;
  const char *kind = kindDefault;
  char imdb[24] = "";
  memset(d, 0, sizeof *d);
  if (elemEhMedia) b = p;
  else {
    const char *bm = blockMedia(p, f, "movie"), *bs = blockMedia(p, f, "show");
    if (bm && (!bs || bm < bs)) { b = bm; kind = "movie"; }
    else if (bs)                { b = bs; kind = "series"; }
  }
  if (!b) return 0;
  fb = js_end(b);
  if (!fb || fb > f) fb = f;
  { const char *ids = blockMedia(b, fb, "ids");
    if (ids) js_text(ids, js_end(ids), "imdb", imdb, sizeof imdb); }
  if (strncmp(imdb, "tt", 2)) return 0;
  if (!js_text_root_em(b, fb, "title", d->title_text, sizeof d->title_text) || !d->title_text[0])
    return 0;
  snprintf(d->imdb, sizeof d->imdb, "%s", imdb);
  snprintf(d->kind, sizeof d->kind, "%s", kind);
  // The real age rating when Trakt has one; ofBlockTrakt only fills a default.
  js_text_root_em(b, fb, "certification", d->age_rating, sizeof d->age_rating);
  ofBlockTrakt(d, b, fb, kind);
  // Same art rule as everywhere else on the Home: metahub when Trakt sent none.
  art_metahub_fill(d);
  return 1;
}

// THE WHOLE WATCHLIST / COLLECTION, NEWEST FIRST.
//
// Trakt answers these in pages of 100, and one plain request only brought the
// first: the rest of the list was missing here, or showed up through the Nuvio
// account with the account's date (Roro, 2026-12-22: Saved out of order). Every
// page comes now, and what does not fit in `max` is what was added longest ago,
// not whatever the server put last (it used to be the shows, all of them).
static _Thread_local int listWhole;
int trakt_list_whole(void) { return listWhole; }
int trakt_list(const char *which, CatItem *out2, int max) {
  const char *cab[4];
  char aut[200], key2[140], url[160], tokenIni[sizeof token], *body[2] = { 0, 0 };
  int n = 0, ne = 0, capE = 256, step, k, whole = 0, isWl = !strcmp(which, "watchlist");
  TkElem *el;
  WlId *ids = NULL;
  int nIds = 0;
  listWhole = 0;
  if (!on || max < 1) return 0;
  el = malloc(sizeof *el * (size_t)capE);
  if (!el) return 0;
  snprintf(tokenIni, sizeof tokenIni, "%s", token);
  snprintf(aut, sizeof aut, "Authorization: Bearer %s", tokenIni);
  snprintf(key2, sizeof key2, "trakt-api-key: %s", client);
  cab[0] = aut; cab[1] = "trakt-api-version: 2"; cab[2] = key2; cab[3] = NULL;

  // Movies and series come from separate endpoints and end up in one list.
  for (step = 0; step < 2; step++) {
    const char *p;
    snprintf(url, sizeof url, "https://api.trakt.tv/sync/%s/%s%s", which,
             step ? "shows" : "movies",
             isWl ? "?extended=full" : "");   // for the release day
    body[step] = trakt_download_pages(url, 100, cab);
    if (!body[step]) continue;
    whole += !trakt_pages_partial;
    for (p = js_root_array(body[step]); p; ) {
      const char *f = js_end(p);
      if (!f) break;
      if (ne == capE) {
        TkElem *bigger = realloc(el, sizeof *el * (size_t)(capE * 2));
        if (!bigger) break;
        el = bigger; capE *= 2;
      }
      el[ne].p = p; el[ne].f = f; el[ne].series2 = step;
      el[ne].seq = ne;
      el[ne].when = tkElemWhen(p, f);
      ne++;
      p = js_next(f);
    }
  }
  if (ne > 1) qsort(el, (size_t)ne, sizeof *el, tkElemMoreNew);
  if (isWl) ids = calloc((size_t)(ne > 0 ? ne : 1), sizeof *ids);
  for (k = 0; k < ne; k++) {
    int series2 = el[k].series2;
    const char *block = blockMedia(el[k].p, el[k].f, series2 ? "show" : "movie"), *fb;
    char imdb[24] = "";
    CatItem *d;
    if (!block || !(fb = js_end(block)) || !js_text(block, fb, "imdb", imdb, sizeof imdb)
        || !imdb[0]) continue;
    if (ids) {
      snprintf(ids[nIds].id, sizeof ids[nIds].id, "%s", imdb);
      ids[nIds].ms = el[k].when;
      { char rel[40] = "";
        js_text_root_em(block, fb, series2 ? "first_aired" : "released", rel, sizeof rel);
        if (strlen(rel) >= 10 && rel[4] == '-')
          snprintf(ids[nIds].rel, sizeof ids[nIds].rel, "%.10s", rel);
        else ids[nIds].noDay = 1; }
      nIds++;
    }
    if (isWl) about_trakt(imdb, series2, block, fb);
    if (n >= max) continue;
    d = &out2[n++];
    memset(d, 0, sizeof *d);
    js_text(block, fb, "title", d->title_text, sizeof d->title_text);
    snprintf(d->imdb, sizeof d->imdb, "%s", imdb);
    snprintf(d->kind, sizeof d->kind, "%s", series2 ? "series" : "movie");
    if (isWl) d->inList = 1; else d->inCollection = 1;
    // Artwork WITHOUT querying: deterministic metahub by IMDb (see
    // art_metahub.h). One query per item limited the list to ten.
    art_metahub_fill(d);
    snprintf(d->genre_name, sizeof d->genre_name, "%s",
             i18n(series2 ? "TV Show" : "Filme"));
    snprintf(d->age_rating, sizeof d->age_rating, "14");
    about_fill(d);
  }
  if (isWl) about_save();
  free(el); free(body[0]); free(body[1]);
  // A profile switch during the request makes this answer someone else's.
  if (!strcmp(token, tokenIni)) {
    if (ids && whole == 2) { wlStore(ids, nIds); ids = NULL; }
    if (!isWl && n > 0)                      stateWrite(&collectionState, TRAKT_COL_FILLED);
    else if (!isWl && whole == 2 && ne == 0) stateWrite(&collectionState, TRAKT_COL_EMPTY);
  }
  free(ids);
  listWhole = whole == 2;
  printf("[trakt] %s: %d of %d%s\n", which, n, ne, whole == 2 ? "" : " (incomplete)");
  fflush(stdout);
  return n;
}

int trakt_row(const char *which, const char *kind, CatItem *out2, int max,
                  int *answered) {
  const char *cab[4];
  char aut[200], key2[140], url[320], *body_text;
  const char *p;
  int series2 = kind && !strcmp(kind, "series"), recs = 0, sort = 0;
  int n = 0, ne = 0, capE = 64, k;
  TkElem *el;
  if (answered) *answered = 0;
  if (!on || !which || max <= 0) return 0;
  snprintf(aut, sizeof aut, "Authorization: Bearer %s", token);
  snprintf(key2, sizeof key2, "trakt-api-key: %s", client);
  cab[0] = aut; cab[1] = "trakt-api-version: 2"; cab[2] = key2; cab[3] = NULL;

  if (!strcmp(which, "watchlist") || !strcmp(which, "collection")) {
    // The whole list, sorted here: the API's default is the owner's manual
    // rank, and a Home row reads as "what I saved lately".
    snprintf(url, sizeof url, "https://api.trakt.tv/sync/%s/%s?extended=full",
             which, series2 ? "shows" : "movies");
    sort = 1;
  } else if (!strcmp(which, "recommendations")) {
    snprintf(url, sizeof url,
             "https://api.trakt.tv/recommendations/%s?limit=%d&ignore_collected=true"
             "&ignore_watchlisted=true&extended=full",
             series2 ? "shows" : "movies", max > 100 ? 100 : max);
    recs = 1;
  } else if (!strncmp(which, "list:", 5) && which[5]) {
    snprintf(url, sizeof url,
             "https://api.trakt.tv/users/me/lists/%s/items/movie,show?extended=full",
             which + 5);
  } else return 0;

  // The recommendations take `limit` and are one page; the lists are paginated.
  body_text = recs ? net_download_with(url, 20, cab) : trakt_download_pages(url, 100, cab);
  if (!body_text) {
    printf("[trakt] row %s/%s: no reply\n", which, kind ? kind : "");
    fflush(stdout);
    return 0;
  }
  if (answered) *answered = 1;
  el = malloc(sizeof *el * (size_t)capE);
  if (!el) { free(body_text); return 0; }
  for (p = js_root_array(body_text); p; ) {
    const char *f = js_end(p);
    if (!f) break;
    if (ne == capE) {
      TkElem *bigger = realloc(el, sizeof *el * (size_t)(capE * 2));
      if (!bigger) break;
      el = bigger; capE *= 2;
    }
    el[ne].p = p; el[ne].f = f; el[ne].seq = ne; el[ne].series2 = series2;
    el[ne].when = sort ? tkElemWhen(p, f) : 0;
    ne++;
    p = js_next(f);
  }
  if (sort && ne > 1) qsort(el, (size_t)ne, sizeof *el, tkElemMoreNew);
  for (k = 0; k < ne && n < max; k++) {
    int dup = 0, j;
    if (!tkRowItem(el[k].p, el[k].f, series2 ? "series" : "movie", recs, &out2[n]))
      continue;
    for (j = 0; j < n && !dup; j++) if (!strcmp(out2[j].imdb, out2[n].imdb)) dup = 1;
    if (dup) continue;
    if (!strcmp(which, "watchlist")) out2[n].inList = 1;
    if (!strcmp(which, "collection")) out2[n].inCollection = 1;
    n++;
  }
  free(el);
  free(body_text);
  printf("[trakt] row %s/%s: %d of %d\n", which, kind ? kind : "", n, ne);
  fflush(stdout);
  return n;
}

static pthread_mutex_t tkListsLock = PTHREAD_MUTEX_INITIALIZER;
static TraktListInfo tkLists[TRAKT_LISTS_MAX];
static int tkNLists = -1;
static time_t tkListsWhen;
static char tkListsOwner[128];

int trakt_lists_personal(TraktListInfo *v, int max) {
  const char *cab[4];
  char aut[200], key2[140], *body_text;
  const char *p;
  TraktListInfo fresh_ones[TRAKT_LISTS_MAX];
  int n = 0, r;
  if (!on || !v || max <= 0) return 0;
  pthread_mutex_lock(&tkListsLock);
  if (tkNLists >= 0 && time(NULL) - tkListsWhen < 600 &&
      !strcmp(tkListsOwner, token)) {
    r = tkNLists < max ? tkNLists : max;
    memcpy(v, tkLists, sizeof *v * (size_t)r);
    pthread_mutex_unlock(&tkListsLock);
    return r;
  }
  pthread_mutex_unlock(&tkListsLock);
  snprintf(aut, sizeof aut, "Authorization: Bearer %s", token);
  snprintf(key2, sizeof key2, "trakt-api-key: %s", client);
  cab[0] = aut; cab[1] = "trakt-api-version: 2"; cab[2] = key2; cab[3] = NULL;
  body_text = net_download_with("https://api.trakt.tv/users/me/lists", 12, cab);
  if (!body_text) {
    // Keep showing the last good answer instead of dropping the rows.
    pthread_mutex_lock(&tkListsLock);
    r = tkNLists > 0 ? (tkNLists < max ? tkNLists : max) : 0;
    if (r) memcpy(v, tkLists, sizeof *v * (size_t)r);
    pthread_mutex_unlock(&tkListsLock);
    return r;
  }
  for (p = js_root_array(body_text); p && n < TRAKT_LISTS_MAX; ) {
    const char *f = js_end(p), *ids;
    if (!f) break;
    memset(&fresh_ones[n], 0, sizeof fresh_ones[n]);
    js_text_root_em(p, f, "name", fresh_ones[n].name_str, sizeof fresh_ones[n].name_str);
    fresh_ones[n].items = (int)js_num(p, f, "item_count", 0);
    ids = blockMedia(p, f, "ids");
    if (ids) {
      long long id = (long long)js_num(ids, js_end(ids), "trakt", 0);
      if (id > 0) snprintf(fresh_ones[n].id, sizeof fresh_ones[n].id, "%lld", id);
    }
    if (fresh_ones[n].id[0] && fresh_ones[n].name_str[0]) n++;
    p = js_next(f);
  }
  free(body_text);
  pthread_mutex_lock(&tkListsLock);
  memcpy(tkLists, fresh_ones, sizeof *fresh_ones * (size_t)n);
  tkNLists = n;
  tkListsWhen = time(NULL);
  snprintf(tkListsOwner, sizeof tkListsOwner, "%s", token);
  pthread_mutex_unlock(&tkListsLock);
  printf("[trakt] personal lists: %d\n", n);
  fflush(stdout);
  r = n < max ? n : max;
  memcpy(v, fresh_ones, sizeof *v * (size_t)r);
  return r;
}

// ---------------------------------------------------------------- library
// FINISHED SERIES. Roro (06/12): "Why is Stranger Things in my library when
// it is marked as completely finished in my Trakt?" The Saved tab mixes the
// Trakt watchlist, the Nuvio account library and titles saved on this TV, and
// none of those forget a show once it is watched. The Library now asks Trakt's
// own /progress/watched (the same body Continue watching uses, same cache) and
// hides a series whose completed >= aired. Answers live for 15 minutes.
#define TK_CONC_MAX 256
#define TK_CONC_VALIDITY 900
// resposta: 0 unknown, 1 finished, 2 not finished, 3 never watched on Trakt.
// pendente: queued/asking. aired/feitos: the /progress/watched counts.
typedef struct { char imdb[24]; int reply, pending; time_t when; int aired, made_ones; } TkConc;
static TkConc conc[TK_CONC_MAX];
static int nConc;
static volatile unsigned concGen;
static int concThreadLive;
static pthread_mutex_t concLock = PTHREAD_MUTEX_INITIALIZER;
typedef struct { char imdb[24]; long long traktId, watchedMs; } TkView;
static TkView *views;     // only the worker thread touches these three
static int nViews;
static time_t viewsEm;
// The watched-shows list for the Schedule (trakt_series_views), most recent
// first, copied under concLock. wantsViews asks the worker for a refresh.
static TkView *snap;
static int nSnap, wantsViews;
static time_t snapEm;
static int viewMoreNew(const void *a, const void *b) {
  long long x = ((const TkView *)a)->watchedMs, y = ((const TkView *)b)->watchedMs;
  return x < y ? 1 : x > y ? -1 : 0;
}

static void concViews(const char *const *cab) {
  if (views && time(NULL) - viewsEm < TK_CONC_VALIDITY) return;
  char *body_text = trakt_download_pages("https://api.trakt.tv/sync/watched/shows", 250, cab);
  if (!body_text) return;
  int cap = 0, n = 0;
  for (const char *p = js_root_array(body_text); p; p = js_next(js_end(p))) cap++;
  TkView *nv = calloc(cap ? cap : 1, sizeof *nv);
  if (!nv) { free(body_text); return; }
  for (const char *p = js_root_array(body_text); p && n < cap; p = js_next(js_end(p))) {
    const char *f = js_end(p), *sh = strstr(p, "\"show\"");
    char when[40] = "";
    if (!sh || sh > f) continue;
    const char *ids = strstr(sh, "\"ids\"");
    if (!ids || ids > f) continue;
    const char *io = strchr(ids, '{'), *iff = js_end(io);
    nv[n].traktId = (long long)js_num(io, iff, "trakt", 0);
    js_text(io, iff, "imdb", nv[n].imdb, sizeof nv[n].imdb);
    js_text(p, f, "last_watched_at", when, sizeof when);
    nv[n].watchedMs = when[0] ? js_ms_iso(when) : 0;
    if (nv[n].traktId > 0 && nv[n].imdb[0]) n++;
  }
  free(body_text);
  free(views);
  views = nv; nViews = n; viewsEm = time(NULL);
  { TkView *c = malloc((size_t)(n ? n : 1) * sizeof *c);
    if (c) {
      memcpy(c, nv, (size_t)n * sizeof *c);
      qsort(c, (size_t)n, sizeof *c, viewMoreNew);
      pthread_mutex_lock(&concLock);
      free(snap); snap = c; nSnap = n; snapEm = time(NULL);
      concGen++;
      pthread_mutex_unlock(&concLock);
    } }
}

// 1 finished, 2 not, 3 never watched, 0 could not tell (network).
static int concAnswer(const char *const *cab, const char *imdb, int *aired, int *made_ones) {
  concViews(cab);
  if (!views) return 0;
  for (int i = 0; i < nViews; i++) {
    if (strcmp(views[i].imdb, imdb)) continue;
    const char *body_text = progressEmCache(views[i].traktId, views[i].watchedMs);
    if (!body_text) {
      char url[200];
      snprintf(url, sizeof url, "https://api.trakt.tv/shows/%lld/progress/watched?hidden=false&specials=false&count_specials=false", views[i].traktId);
      char *b = net_download_with(url, 15, cab);
      if (!b) return 0;
      body_text = storeProgress(views[i].traktId, views[i].watchedMs, imdb, b);
    }
    const char *end_pos = js_end(body_text);
    *aired = (int)js_num(body_text, end_pos, "aired", 0);
    *made_ones = (int)js_num(body_text, end_pos, "completed", 0);
    return (*aired > 0 && *made_ones >= *aired) ? 1 : 2;
  }
  return 3;                                 // never watched on Trakt
}

static void *threadDone(void *arg) {
  (void)arg;
  for (;;) {
    char imdb[24] = "";
    int aired = 0, made_ones = 0;
    pthread_mutex_lock(&concLock);
    if (wantsViews) {
      const char *cab[4]; char aut[200], key2[140];
      pthread_mutex_unlock(&concLock);
      if (trakt_headers(cab, aut, sizeof aut, key2, sizeof key2)) {
        viewsEm = 0;                       // force: someone asked for a fresh list
        concViews(cab);
      }
      pthread_mutex_lock(&concLock);
      wantsViews = 0;
      if (!snap) snapEm = time(NULL);       // failed: don't ask again for 15 min
    }
    for (int i = 0; i < nConc; i++)
      if (conc[i].pending == 1) { snprintf(imdb, sizeof imdb, "%s", conc[i].imdb); conc[i].pending = 2; break; }
    if (!imdb[0]) { concThreadLive = 0; pthread_mutex_unlock(&concLock); break; }
    pthread_mutex_unlock(&concLock);
    const char *cab[4]; char aut[200], key2[140];
    int r = trakt_headers(cab, aut, sizeof aut, key2, sizeof key2) ? concAnswer(cab, imdb, &aired, &made_ones) : 2;
    pthread_mutex_lock(&concLock);
    for (int i = 0; i < nConc; i++) if (!strcmp(conc[i].imdb, imdb)) {
      conc[i].pending = 0;
      // A network failure keeps the old answer and retries in a minute, so a
      // dead connection doesn't spin this thread.
      conc[i].when = r ? time(NULL) : time(NULL) - TK_CONC_VALIDITY + 60;
      if (r && (r != conc[i].reply || aired != conc[i].aired || made_ones != conc[i].made_ones)) {
        conc[i].reply = r; conc[i].aired = aired; conc[i].made_ones = made_ones; concGen++;
      }
      break;
    }
    pthread_mutex_unlock(&concLock);
  }
  return NULL;
}

static int seriesQuery(const char *imdb, int *aired, int *made_ones) {
  int r, i;
  char base[24];
  if (!on || !imdb || strncmp(imdb, "tt", 2)) return 0;
  snprintf(base, sizeof base, "%s", imdb);
  char *dp = strchr(base, ':'); if (dp) *dp = 0;
  pthread_mutex_lock(&concLock);
  for (i = 0; i < nConc; i++) if (!strcmp(conc[i].imdb, base)) break;
  if (i == nConc) {
    if (nConc < TK_CONC_MAX) nConc++;
    else {
      i = -1;
      for (int k = 0; k < nConc; k++) if (!conc[k].pending && (i < 0 || conc[k].when < conc[i].when)) i = k;
      if (i < 0) { pthread_mutex_unlock(&concLock); return 0; }
    }
    memset(&conc[i], 0, sizeof conc[i]);
    snprintf(conc[i].imdb, sizeof conc[i].imdb, "%s", base);
    conc[i].pending = 1;
  } else if (!conc[i].pending && time(NULL) - conc[i].when > TK_CONC_VALIDITY) {
    conc[i].pending = 1;                   // refresh, keeping the old answer meanwhile
  }
  r = conc[i].reply;
  if (aired) *aired = conc[i].aired;
  if (made_ones) *made_ones = conc[i].made_ones;
  if (conc[i].pending == 1 && !concThreadLive) {
    pthread_t t;
    if (pthread_create(&t, NULL, threadDone, NULL) == 0) { pthread_detach(t); concThreadLive = 1; }
  }
  pthread_mutex_unlock(&concLock);
  return r;
}

int trakt_series_done(const char *imdb) { return seriesQuery(imdb, NULL, NULL) == 1; }

int trakt_series_progress(const char *imdb, int *aired, int *made_ones) {
  int a = 0, f = 0, r = seriesQuery(imdb, &a, &f);
  if (aired) *aired = a;
  if (made_ones) *made_ones = f;
  return r;
}

int trakt_series_views(char (*out2)[24], int max, int days) {
  int n = 0;
  long long cut = ((long long)time(NULL) - (long long)days * 86400) * 1000;
  if (!on) return -1;
  pthread_mutex_lock(&concLock);
  if (!wantsViews && (!snapEm || time(NULL) - snapEm > TK_CONC_VALIDITY)) {
    wantsViews = 1;
    if (!concThreadLive) {
      pthread_t t;
      if (pthread_create(&t, NULL, threadDone, NULL) == 0) { pthread_detach(t); concThreadLive = 1; }
    }
  }
  if (!snap) { pthread_mutex_unlock(&concLock); return -1; }
  for (int i = 0; i < nSnap && n < max; i++)
    if (snap[i].watchedMs >= cut) snprintf(out2[n++], 24, "%s", snap[i].imdb);
  pthread_mutex_unlock(&concLock);
  return n;
}

unsigned trakt_done_gen(void) { return concGen; }
