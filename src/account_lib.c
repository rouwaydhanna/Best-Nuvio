#include "account_lib.h"
#include "saved.h"
#include "watched_ep.h"
#include "catalog.h"
#include "js.h"
#include "lang.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// It is not in catalog.h — ctxmenu.c and trakt.c already declare it like this. Repeating the
// declaration instead of touching the header keeps the change inside the files
// of this fix; its right place is catalog.h, and that is in the report.
extern void cat_history_set_id(const char *imdb, const char *kind, int watched);

static AccountLibItem *items;
static int nItems;
static AccountWatched *watched2;
static int nWatched;
static int hasAccount;
static unsigned revision;
unsigned account_lib_revision(void) { return revision; }

// Reconciliation mark. `brandCatN` starts at -1 on purpose: a catalog with
// zero items is a real state (startup without cache), and -1 ensures that the first
// check against the already-published catalog is not mistaken for "equal".
static int applied, brandIdx = -1, brandCatN = -1;
static char brandId[24];

// ---------------------------------------------------------------- leitura

static const char *kindBase(const char *t) {
  if (t && (!strcmp(t, "series") || !strcmp(t, "show") || !strcmp(t, "tv")))
    return "series";
  return "movie";
}

static int countLines(const char *json) {
  const char *p;
  int k = 0;
  for (p = js_root_array(json); p; p = js_next(js_end(p))) k++;
  return k;
}

// `added_at` arrives in both forms. The web does `Number(row.added_at)` and falls back to
// Date.now() when it is not finite, i.e. it expects a NUMBER; but the same column
// comes out of Postgres as an ISO timestamp in several RPCs of this server (the
// progress's `watched_at` and `updated_at` already forced js_ms_iso to exist).
// Reading both costs one comparison and avoids a silently scrambled order.
static long long instant(const char *ini, const char *end_pos, const char *key2) {
  char t[48];
  double d;
  if (js_text(ini, end_pos, key2, t, sizeof t)) {
    // QUOTED VALUE, and the order of these two tests matters. js_num skips the
    // opening quote and calls atof, so for "2026-09-01T10:00:00+00:00" it
    // returns 2026 — an instant in 1970 disguised as success, which would come out as
    // a scrambled order and no error. Asking first whether the value is
    // text, and only then what it looks like, is what separates the two cases.
    if (strchr(t, '-') || strchr(t, 'T') || strchr(t, ' ')) return js_ms_iso(t);
    d = atof(t);
  } else {
    d = js_num(ini, end_pos, key2, 0.0);
  }
  if (d <= 0.0) return 0;
  // Less than 1e12 is SECONDS, not milliseconds — the same rule sync_progress.c
  // applies to `last_watched`, and for the same reason: 1e12 ms is September 2001,
  // so any value below that only makes sense in seconds.
  return (long long)(d < 1e12 ? d * 1000.0 : d);
}

// "Filme · Drama · Crime". The genres are NOT translated here: desc_genre_pt
// lives in discovery.c, and depending on it would drag the whole discovery
// into this module and its test. Whoever draws the line (the detail) already receives
// ready-made text from several English sources.
static void composeGenre(char *dst, size_t size, const char *kind,
                         const char *ini, const char *end_pos) {
  char raw[600];
  const char *p;
  int k;
  // GOES THROUGH i18n() LIKE EVERY TYPE LABEL. This field goes straight to the
  // screen (CatItem.genero, the "Programa de TV · Drama" line), and the translation that
  // exists in catalog.c only runs on the PACKAGE catalog, when reading extra.txt
  // — an item coming from the ACCOUNT does not go through there. With the app in English the line came out
  // "TV Show" for the package's titles and "Programa de TV" for the account's, on the same
  // home. It is the half of #23 that the 1.0.28 fix did not reach.
  k = snprintf(dst, size, "%s",
               i18n(strcmp(kind, "series") ? "Filme" : "TV Show"));
  if (k < 0 || (size_t)k + 1 >= size) return;
  if (!js_raw(ini, end_pos, "genres", raw, sizeof raw)) return;
  for (p = raw; *p;) {
    const char *a;
    int q;
    while (*p && *p != '"') p++;
    if (!*p) break;
    a = ++p;
    while (*p && *p != '"') { if (*p == '\\' && p[1]) p++; p++; }
    if (p > a) {
      q = snprintf(dst + k, size - (size_t)k, " · %.*s", (int)(p - a), a);
      if (q < 0 || (size_t)(k + q) + 1 >= size) { dst[size - 1] = 0; return; }
      k += q;
    }
    if (*p) p++;
  }
}

// Where line `v` goes in a vector that already has `k` of `cap` slots: -2 when the
// title is already there and the stored copy is as new as it is; the index of the slot
// to overwrite when the title repeats (a page that overlaps the previous one) or
// when the vector is full and `v` is newer than the OLDEST stored; -1
// when there is no room for it.
//
// THE OLD ONE LEAVES, NEVER THE NEW. It was the defect in Owlphibia29's issue ("the counter
// never went past 205; what I just added does not show up"): the cap
// cut the response in the ORDER THE SERVER ANSWERS, which is no contract
// at all, and the newly saved title was precisely what got left out.
static int slotTo(const AccountLibItem *new_one, int k, int cap,
                    const AccountLibItem *v) {
  int i, old = -1;
  for (i = 0; i < k; i++)
    if (!strcmp(new_one[i].id, v->id))
      return new_one[i].addedMs >= v->addedMs ? -2 : i;
  if (k < cap) return k;
  for (i = 0; i < k; i++)
    if (old < 0 || new_one[i].addedMs < new_one[old].addedMs) old = i;
  return (old >= 0 && v->addedMs > new_one[old].addedMs) ? old : -1;
}

int account_lib_read_library(const char *json) {
  AccountLibItem *new_one;
  AccountLibItem line;
  const char *p;
  int *seq;
  int total, cap, k = 0, reads_f = 0, outside = 0, i, j;

  total = countLines(json);
  // RULE 1 OF SECTION 1.6, and it is the reason this function returns -1 instead
  // of 0. An empty response with a stored list replaces NOTHING: it may be the wrong profile,
  // a mishandled 401 or the server being down, and swapping a good list
  // for nothing is the only failure in this area that the person cannot undo.
  if (total < 1) return nItems > 0 ? -1 : 0;
  // READS ALL THE LINES and keeps the most recent ACCOUNT_LIB_MAX. The vector has
  // the size of the cap, not of the response: memory stays bounded by
  // ACCOUNT_LIB_MAX, and the whole response is already in the body that sync.c downloaded
  // (bounded by ACCOUNT_LIB_PAGES pages).
  cap = total > ACCOUNT_LIB_MAX ? ACCOUNT_LIB_MAX : total;
  new_one = (AccountLibItem *)calloc((size_t)cap, sizeof *new_one);
  seq = (int *)calloc((size_t)cap, sizeof *seq);
  if (!new_one || !seq) { free(new_one); free(seq); return -1; }

  for (p = js_root_array(json); p; p = js_next(js_end(p))) {
    const char *f = js_end(p);
    AccountLibItem *d = &line;
    char t[24];
    int slot;
    // ZEROES THE ROW on every iteration. The next row must not inherit the fields
    // that it does not bring itself — the real case is a poster: a row without content_id with
    // a poster, the next row with content_id and no poster, and the title showed up
    // with the neighbor's art.
    memset(d, 0, sizeof *d);
    if (!js_text(p, f, "content_id", d->id, sizeof d->id)) continue;
    snprintf(d->kind, sizeof d->kind, "%s",
             kindBase(js_text(p, f, "content_type", t, sizeof t) ? t : NULL));
    if (!js_text(p, f, "name", d->title_text, sizeof d->title_text))
      js_text(p, f, "title", d->title_text, sizeof d->title_text);
    js_text(p, f, "poster", d->poster, sizeof d->poster);
    js_text(p, f, "background", d->backdrop, sizeof d->backdrop);
    js_text(p, f, "release_info", d->meta, sizeof d->meta);
    composeGenre(d->genre_name, sizeof d->genre_name, d->kind, p, f);
    // imdb_rating comes 0..10 (and sometimes as a string; js_num accepts both).
    // CatItem.nota is a percentage, which is what the detail's badge draws.
    d->rating = (int)(js_num(p, f, "imdb_rating", 0.0) * 10.0 + 0.5);
    if (d->rating < 0 || d->rating > 100) d->rating = 0;
    d->addedMs = instant(p, f, "added_at");
    // `poster_shape` and `addon_base_url` are READ by the web and have nowhere to
    // live here: the library grid is a fixed 2:3 (NV_BIB_POSTER_H) and the
    // detail asks all installed addons for sources, not just one.
    // Recorded so the next person does not think they were forgotten.
    reads_f++;
    slot = slotTo(new_one, k, cap, d);
    if (slot == -2) continue;                 // repeated, and the stored one stands
    if (slot == -1) { outside++; continue; }     // older than all the stored ones
    if (slot < k && strcmp(new_one[slot].id, d->id)) outside++;   // evicted the oldest
    new_one[slot] = *d;
    seq[slot] = reads_f;
    if (slot == k) k++;
  }
  if (k < 1) { free(new_one); free(seq); return nItems > 0 ? -1 : 0; }
  if (outside > 0)
    printf("[account_lib] account library has %d items; keeping the %d most "
           "recent (cap %d)\n", k + outside, k, ACCOUNT_LIB_MAX);

  // Order by `added_at` descending. The library's "Sort" selector has
  // "List order" as the default, and without this that order would be whatever the server
  // decided to return — which is no contract at all. A tie (both without
  // `added_at`) stays in the order the rows arrived.
  //
  // SORTS INDICES, not the items. With the cap at 500 an insertion over the vector
  // of items would move up to ~90 MB of struct per sync cycle on this TV; over
  // integers it is ~60 thousand swaps of 4 bytes, and the items are copied only once.
  {
    int *ord = (int *)malloc(sizeof(int) * (size_t)k);
    AccountLibItem *sorted = (AccountLibItem *)malloc(sizeof *sorted * (size_t)k);
    if (ord && sorted) {
      for (i = 0; i < k; i++) ord[i] = i;
      for (i = 1; i < k; i++) {
        int v = ord[i];
        for (j = i - 1; j >= 0 && (new_one[ord[j]].addedMs < new_one[v].addedMs
                                   || (new_one[ord[j]].addedMs == new_one[v].addedMs
                                       && seq[ord[j]] > seq[v])); j--)
          ord[j + 1] = ord[j];
        ord[j + 1] = v;
      }
      for (i = 0; i < k; i++) sorted[i] = new_one[ord[i]];
      free(new_one);
      new_one = sorted;
      sorted = NULL;
    }
    free(ord);
    free(sorted);
  }
  free(seq);

  free(items);
  items = new_one;
  nItems = k;
  hasAccount = 1;
  revision++;
  // Forces a fresh application: the list changed, and the old mark speaks of the catalog
  // as it was for the previous list.
  applied = 1;
  brandCatN = -1;
  brandIdx = -1;
  printf("[account_lib] account library: %d items\n", k);
  return k;
}

int account_lib_read_watched(const char *json) {
  AccountWatched *new_one;
  const char *p;
  int total, k = 0;

  total = countLines(json);
  if (total < 1) return nWatched > 0 ? -1 : 0;
  if (total > ACCOUNT_LIB_WATCHED_MAX) total = ACCOUNT_LIB_WATCHED_MAX;
  new_one = (AccountWatched *)calloc((size_t)total, sizeof *new_one);
  if (!new_one) return -1;

  for (p = js_root_array(json); p && k < total; p = js_next(js_end(p))) {
    const char *f = js_end(p);
    AccountWatched *d = &new_one[k];
    char t[24];
    memset(d, 0, sizeof *d);   // same reason as the library read
    if (!js_text(p, f, "content_id", d->id, sizeof d->id)) continue;
    snprintf(d->kind, sizeof d->kind, "%s",
             kindBase(js_text(p, f, "content_type", t, sizeof t) ? t : NULL));
    d->season = (int)js_num(p, f, "season", 0.0);
    d->episode2  = (int)js_num(p, f, "episode", 0.0);
    d->watchedMs   = instant(p, f, "watched_at");
    k++;
  }
  if (k < 1) { free(new_one); return nWatched > 0 ? -1 : 0; }
  free(watched2);
  watched2 = new_one;
  nWatched = k;
  printf("[account_lib] account watched: %d lines\n", k);
  return k;
}

int account_lib_n(void) { return nItems; }
const AccountLibItem *account_lib_item(int i) {
  return (i >= 0 && i < nItems) ? &items[i] : NULL;
}
int account_lib_n_watched(void) { return nWatched; }
const AccountWatched *account_lib_watched(int i) {
  return (i >= 0 && i < nWatched) ? &watched2[i] : NULL;
}
int account_lib_has_account(void) { return hasAccount && nItems > 0; }

// ---------------------------------------------------------------- catalogo

static void buildItem(CatItem *d, const AccountLibItem *s) {
  memset(d, 0, sizeof *d);
  // CatItem.imdb has 64 since #37 (a channel id is long); AccountLibItem.id
  // has 24, so it fits whole and the `%.15s` that cut here is gone.
  snprintf(d->imdb, sizeof d->imdb, "%s", s->id);
  snprintf(d->kind, sizeof d->kind, "%.7s", s->kind);
  snprintf(d->title_text, sizeof d->title_text, "%s", s->title_text);
  snprintf(d->genre_name, sizeof d->genre_name, "%s", s->genre_name);
  snprintf(d->meta, sizeof d->meta, "%s", s->meta);
  d->rating = s->rating;
  d->inList = 1;
  if (s->poster[0]) snprintf(d->poster, sizeof d->poster, "%s", s->poster);
  if (s->backdrop[0]) snprintf(d->backdrop, sizeof d->backdrop, "%s", s->backdrop);
  snprintf(d->backdropCatalog, sizeof d->backdropCatalog, "%s", d->backdrop);
  if (strstr(d->backdrop, "image.tmdb.org/t/p/"))
    snprintf(d->backdropTmdb, sizeof d->backdropTmdb, "%s", d->backdrop);
  // Fallback art by IMDb id, the same way trakt_list does it — and
  // for the same reason, with the same size: "medium" and not "small", because
  // metahub serves poster/small as WEBP and THIS TV's libSDL2_image does not load
  // libwebp. With "small" the card never decodes and the cache does not store the failure,
  // so every frame tries again.
  //
  // Only for an IMDb id: the account may store an addon item with its own id
  // (kitsu, anime), and metahub does not answer for those — building the URL like this
  // would give a 404 per frame instead of a card without art.
  if (!strncmp(s->id, "tt", 2)) {
    if (!d->poster[0])
      snprintf(d->poster, sizeof d->poster,
               "https://images.metahub.space/poster/medium/%.15s/img", s->id);
    if (!d->backdrop[0])
      snprintf(d->backdrop, sizeof d->backdrop,
               "https://images.metahub.space/background/medium/%.15s/img", s->id);
    snprintf(d->logo, sizeof d->logo,
             "https://images.metahub.space/logo/medium/%.15s/img", s->id);
  }
}

int account_lib_apply_catalog(void) {
  char missing[ACCOUNT_LIB_MAX];
  int i, marked = 0, nMissing = 0, last = -1;

  if (nItems < 1) return 0;
  // An empty catalog does not accept additions (cat_append_batch refuses with n<1) and
  // has nowhere to mark. Leaving here, without touching the mark, makes the reconciliation
  // try again as soon as the catalog exists.
  if (cat_n() < 1) return 0;

  memset(missing, 0, sizeof missing);
  for (i = 0; i < nItems && i < ACCOUNT_LIB_MAX; i++) {
    int k;
    // Unsaved on this TV after the account got it: it stays out (saved.h).
    if (saved_removed_ms(items[i].id) > items[i].addedMs) continue;
    k = cat_index_by_imdb(items[i].id);
    if (k >= 0) { cat_set_in_list(k, 1); marked++; last = k; }
    else { missing[i] = 1; nMissing++; }
  }

  if (nMissing > 0) {
    CatItem *new_ones = (CatItem *)malloc(sizeof(CatItem) * (size_t)nMissing);
    int *idx = (int *)malloc(sizeof(int) * (size_t)nMissing);
    if (new_ones && idx) {
      int q = 0, joined;
      for (i = 0; i < nItems && i < ACCOUNT_LIB_MAX; i++)
        if (missing[i]) buildItem(&new_ones[q++], &items[i]);
      joined = cat_append_batch(new_ones, q, idx);
      if (joined > 0) { marked += joined; last = idx[joined - 1]; }
      if (joined < q)
        printf("[account_lib] %d account items didn't fit in the catalog\n",
               q - joined);
    }
    free(new_ones);
    free(idx);
  }

  applied = 1;
  brandCatN = cat_n();
  brandIdx = last;
  brandId[0] = 0;
  if (last >= 0 && last < cat_n()) {
    const CatItem *c = cat_item(last);
    if (c) snprintf(brandId, sizeof brandId, "%s", c->imdb);
  }
  printf("[account_lib] account library applied: %d in the catalog (%d new)\n",
         marked, nMissing);
  return marked;
}

void account_lib_reconcile(void) {
  const CatItem *c;
  if (!applied || nItems < 1) return;
  if (cat_n() < 1) return;
  if (cat_n() != brandCatN) { account_lib_apply_catalog(); return; }
  // An equal count does not prove an equal catalog: discovery may republish the
  // same number of titles with other content. The mark is the LAST item that
  // this function touched — the one that stops matching fastest after a swap, because
  // the appended ones sit at the end of the vector.
  if (brandIdx < 0 || brandIdx >= cat_n()) return;
  c = cat_item(brandIdx);
  if (c && !strcmp(c->imdb, brandId) && c->inList) return;
  account_lib_apply_catalog();
}

int account_lib_apply_watched(void) {
  int i, k = 0, ke = 0;
  for (i = 0; i < nWatched; i++) {
    if (!watched2[i].id[0]) continue;
    // AN EPISODE ROW GOES TO THE EPISODE MAP, and not to the title
    // history. `season` and `episode` always came in this response
    // (PLANO-CONTA-SYNC.md section 1.5) and were read and discarded here: the
    // `continue` below skipped the whole row. That is why the app never
    // knew which episodes the person had watched, only which SERIES.
    if (watched2[i].season > 0 || watched2[i].episode2 > 0) {
      watched_ep_set(watched2[i].id, watched2[i].season, watched2[i].episode2, 1);
      ke++;
      continue;
    }
    cat_history_set_id(watched2[i].id, watched2[i].kind, 1);
    k++;
  }
  if (k) printf("[account_lib] %d titles marked watched by the account\n", k);
  if (ke) printf("[account_lib] %d watched episodes from the account\n", ke);
  return k;
}

void account_lib_forget(void) {
  revision++;
  free(items);
  items = NULL;
  nItems = 0;
  free(watched2);
  watched2 = NULL;
  nWatched = 0;
  hasAccount = 0;
  applied = 0;
  brandIdx = -1;
  brandCatN = -1;
  brandId[0] = 0;
}
