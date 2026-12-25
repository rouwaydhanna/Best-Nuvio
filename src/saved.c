// Local "Salvos" (Saved) list. See the long note in saved.h — in particular
// why it exists (without Trakt, the "+" saved nothing) and why it is not a
// fourth library surface.
#include "saved.h"
#include "data.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define SAVED_FILE "salvos.txt"
// Titles unsaved on this TV, "id<TAB>epoch seconds", newest last.
#define REMOVED_FILE "saved-removed.txt"
#define REMOVED_MAX  300

static SavedItem *items;
static int nItems, capItems;

// Ensures room for `n` items. Grows in blocks, doubling, up to SAVED_MAX.
static int ensure(int n) {
  SavedItem *new_one;
  int cap;
  if (n <= capItems) return 1;
  if (n > SAVED_MAX) return 0;
  cap = capItems ? capItems * 2 : 64;
  while (cap < n) cap *= 2;
  if (cap > SAVED_MAX) cap = SAVED_MAX;
  new_one = (SavedItem *)realloc(items, sizeof *items * (size_t)cap);
  if (!new_one) return 0;
  items = new_one;
  capItems = cap;
  return 1;
}
static int loaded;
// Goes up on every change to the list (file read, save, remove, forget). The
// Salvos panel rebuilds by it, and not by count: removing one and saving
// another in the same frame would leave the count the same.
static unsigned revision;
unsigned saved_revision(void) { return revision; }

// Reconciliation mark, same as account_lib.c's: how many items the catalog had and
// WHICH was the last item we touched. An equal count does not prove an equal
// catalog — discovery republishes the same number of titles with other content.
static int  brandCatN = -1;
static int  brandIdx  = -1;
static char brandId[24];

// ":<digits>:<digits>" and nothing else. Copy of ehSuffixEp in catalog.c:
// linking catalog.c here would drag discovery and network into
// tests/saved.sh.
static int suffixEp(const char *r) {
  int k = 0;
  if (*r != ':') return 0;
  r++;
  while (*r >= '0' && *r <= '9') { r++; k++; }
  if (!k || *r != ':') return 0;
  r++; k = 0;
  while (*r >= '0' && *r <= '9') { r++; k++; }
  return k && !*r;
}

int saved_same_title(const char *a, const char *b) {
  char ka[64], kb[64];
  const char *x = a, *y = b;
  if (!a || !b || !a[0] || !b[0]) return 0;
  // Two ids of one title agree up to the first ':'. Nearly every comparison ends
  // here, before cutting suffixes: the Library runs hundreds per title.
  while (*x == *y && *x && *x != ':') { x++; y++; }
  if ((*x && *x != ':') || (*y && *y != ':')) return 0;
  if (!strcmp(a, b)) return 1;
  saved_id_title(a, ka, sizeof ka);
  saved_id_title(b, kb, sizeof kb);
  return !strcmp(ka, kb);
}

void saved_id_title(const char *id, char *out, size_t size) {
  const char *c;
  size_t k;
  if (!out || size < 1) return;
  out[0] = 0;
  if (!id) return;
  k = strlen(id);
  // The suffix is the LAST TWO ':' — look for the second-to-last from back to
// front.
  c = strrchr(id, ':');
  if (c && c > id) {
    const char *d = c - 1;
    while (d > id && *d != ':') d--;
    // What is left has to be a title id: "tt..." or "<source>:<id>".
    // "kitsu:12:1" is episode 1 of anime 12, and "kitsu" is no title at all.
    if (*d == ':' && d > id && suffixEp(d) &&
        (!strncmp(id, "tt", 2) || memchr(id, ':', (size_t)(d - id))))
      k = (size_t)(d - id);
  }
  if (k >= size) k = size - 1;
  memcpy(out, id, k);
  out[k] = 0;
}

static int findLocal(const char *imdb) {
  int i;
  if (!imdb || !imdb[0]) return -1;
  for (i = 0; i < nItems; i++)
    if (saved_same_title(items[i].id, imdb)) return i;
  return -1;
}

int saved_n(void) { return nItems; }
const SavedItem *saved_item(int i) {
  return (i >= 0 && i < nItems) ? &items[i] : NULL;
}
int saved_has(const char *imdb) { return findLocal(imdb) >= 0; }

// --- FILE -------------------------------------------------------------------
//
// One line per title, fields separated by TAB. Not JSON on purpose: the app
// already carries a reader (js.c) but it is for NETWORK RESPONSES, and writing
// a generator just for this file would cost more than the whole format. TAB and
// not ";" or "|" because movie titles have both and have no tab.
//
// A field missing on read becomes empty, and the line stays valid: a future
// version that adds a column cannot invalidate the file of someone already
// using the app — that is how settings.c protected itself (see the KEY note
// there).

static struct { char id[24]; long long whenS; } removed[REMOVED_MAX];
static int nRemoved;

static int removedFind(const char *id) {
  int i;
  for (i = 0; i < nRemoved; i++)
    if (saved_same_title(removed[i].id, id)) return i;
  return -1;
}
static void removedWrite(void) {
  char *buf = (char *)malloc((size_t)nRemoved * 48u + 1u);
  size_t k = 0;
  int i;
  if (!buf) return;
  buf[0] = 0;
  for (i = 0; i < nRemoved; i++)
    k += (size_t)snprintf(buf + k, 48u, "%s\t%lld\n", removed[i].id, removed[i].whenS);
  data_write(REMOVED_FILE, buf);
  free(buf);
}
// `on` = just unsaved; otherwise saved again. The oldest leaves when full.
static void removedSet(const char *id, int on) {
  int k = removedFind(id);
  if (!on && k < 0) return;
  if (k < 0 && nRemoved >= REMOVED_MAX) k = 0;
  if (k >= 0) {
    memmove(&removed[k], &removed[k + 1], sizeof removed[0] * (size_t)(nRemoved - k - 1));
    nRemoved--;
  }
  if (on) {
    saved_id_title(id, removed[nRemoved].id, sizeof removed[0].id);
    removed[nRemoved++].whenS = (long long)time(NULL);
  }
  removedWrite();
}
static void removedRead(void) {
  char *b = data_read(REMOVED_FILE), *line, *next;
  nRemoved = 0;
  for (line = b; line && *line && nRemoved < REMOVED_MAX; line = next) {
    char *end_pos = strchr(line, '\n'), *t;
    next = end_pos ? end_pos + 1 : NULL;
    if (end_pos) *end_pos = 0;
    t = strchr(line, '\t');
    if (!t || t == line) continue;
    *t = 0;
    snprintf(removed[nRemoved].id, sizeof removed[0].id, "%s", line);
    removed[nRemoved++].whenS = atoll(t + 1);
  }
  free(b);
}
long long saved_removed_ms(const char *id) {
  int k = id && nRemoved ? removedFind(id) : -1;
  return k >= 0 ? removed[k].whenS * 1000LL : 0;
}

static void write_out(void) {
  // ~800 bytes of fields per item + slack, sized to the list AS IT IS NOW. On the
  // heap and not on the stack: the main thread's stack on webOS does not have
  // hundreds of KB to spare for a temporary buffer.
  size_t cap = (size_t)nItems * 900u + 64u;
  char *buf = (char *)malloc(cap);
  size_t k = 0;
  int i;
  if (!buf) return;
  k += (size_t)snprintf(buf + k, cap - k, "# nuvio salvos v1\n");
  for (i = 0; i < nItems && k + 1 < cap; i++)
    k += (size_t)snprintf(buf + k, cap - k, "%s\t%s\t%lld\t%d\t%s\t%s\t%s\n",
                          items[i].id, items[i].kind, items[i].whenS,
                          items[i].rating, items[i].meta, items[i].poster,
                          items[i].title_text);
  data_write(SAVED_FILE, buf);
  free(buf);
}

// Cuts the next field up to the TAB, advances `p` and returns the start. Writes
// NUL at the separator: the buffer is ours and dies at the end of
// saved_start.
static char *field(char **p) {
  char *ini = *p, *t;
  if (!ini) return (char *)"";
  t = strchr(ini, '\t');
  if (t) { *t = 0; *p = t + 1; } else { *p = NULL; }
  return ini;
}

void saved_start(void) {
  char *b, *line, *next;
  if (loaded) return;
  loaded = 1;
  nItems = 0;
  removedRead();
  b = data_read(SAVED_FILE);
  if (!b) return;
  for (line = b; line && *line && nItems < SAVED_MAX; line = next) {
    char *p, *id, *kind, *when, *rating, *meta, *poster, *title_text;
    char *end_pos = strchr(line, '\n');
    next = end_pos ? end_pos + 1 : NULL;
    if (end_pos) *end_pos = 0;
    if (line[0] == '#' || !line[0]) continue;
    p = line;
    id     = field(&p);
    kind   = field(&p);
    when = field(&p);
    rating   = field(&p);
    meta   = field(&p);
    poster = field(&p);
    // THE TITLE IS THE LAST FIELD ON PURPOSE: it is the only one that may contain
    // anything, and being last it needs no separator after it.
    title_text = p ? p : (char *)"";
    if (strncmp(id, "tt", 2)) continue;   // a line without an IMDb is of no use
    // A FILE WRITTEN BY AN EARLIER VERSION may have the same title twice: saving
    // from the "Continuar assistindo" card stored "tt123:1:2", and the same
    // title saved from the detail view came in again as "tt123". The first (the
    // oldest) stays; the other does not get in, and the next write_out() cleans up.
    if (findLocal(id) >= 0) continue;
    if (!ensure(nItems + 1)) break;
    { SavedItem *s = &items[nItems++];
      memset(s, 0, sizeof *s);
      saved_id_title(id, s->id, sizeof s->id);
      snprintf(s->kind, sizeof s->kind, "%s", kind[0] ? kind : "movie");
      snprintf(s->meta, sizeof s->meta, "%s", meta);
      snprintf(s->poster, sizeof s->poster, "%s", poster);
      snprintf(s->title_text, sizeof s->title_text, "%s", title_text);
      s->whenS = atoll(when);
      s->rating = atoi(rating); }
  }
  free(b);
  revision++;
  printf("[saved] %d titles in the local list\n", nItems);
  fflush(stdout);
}

void saved_reload(void) { loaded = 0; revision++; saved_start(); }

static SavedItem gone;     // what the last unsave took out, and from where
static int goneAt = -1;
void saved_undo(const char *imdb) {
  if (!imdb || !*imdb) return;
  removedSet(imdb, 0);
  if (goneAt >= 0 && saved_same_title(gone.id, imdb) && findLocal(imdb) < 0 &&
      nItems < SAVED_MAX && ensure(nItems + 1)) {
    int k = goneAt < nItems ? goneAt : nItems;
    memmove(&items[k + 1], &items[k], sizeof(SavedItem) * (size_t)(nItems - k));
    items[k] = gone;
    nItems++;
    write_out();
  }
  goneAt = -1;
  revision++;
}

int saved_set(const CatItem *ci, int saved) {
  int k;
  if (!ci || !ci->imdb[0]) return 0;
  // Load on demand: if someone saves before saved_start (they should not, but
  // the router has many paths), writing over an unread list would ERASE the
  // whole file. Reading first costs once.
  if (!loaded) saved_start();
  k = findLocal(ci->imdb);
  removedSet(ci->imdb, !saved);
  if (saved) {
    if (k >= 0) return 0;
    // FULL: the OLDEST goes out (the first one, the list is in insertion order) and
    // the new one comes in. Refusing the new one was the defect — the "+" lit up
    // and the title went nowhere.
    if (nItems >= SAVED_MAX || !ensure(nItems + 1)) {
      if (nItems < 1) return 0;
      printf("[saved] list full (%d); the oldest \"%s\" left for "
             "\"%s\" to come in\n", nItems, items[0].title_text, ci->title_text);
      fflush(stdout);
      memmove(&items[0], &items[1], sizeof(SavedItem) * (size_t)(nItems - 1));
      nItems--;
    }
    { SavedItem *s = &items[nItems++];
      memset(s, 0, sizeof *s);
      // THE TITLE'S ID, never the episode's: the "+" on the "Continuar
      // assistindo" card arrives with "tt123:1:2", and stored that way it did not
      // match the account's or the watchlist's "tt123".
      saved_id_title(ci->imdb, s->id, sizeof s->id);
      snprintf(s->kind, sizeof s->kind, "%s", ci->kind[0] ? ci->kind : "movie");
      snprintf(s->title_text, sizeof s->title_text, "%s", ci->title_text);
      snprintf(s->poster, sizeof s->poster, "%s", ci->poster);
      snprintf(s->meta, sizeof s->meta, "%s", ci->meta);
      s->rating = ci->rating;
      s->whenS = (long long)time(NULL); }
  } else {
    goneAt = k;
    if (k >= 0) gone = items[k];
    // Not in this TV's list, but it was in the account's or Trakt's.
    if (k < 0) { revision++; return 0; }
    // Order preserved on removal: the list is drawn in insertion order and swapping
    // the removed one for the last would reorder the panel under the finger of
    // whoever just pressed OK.
    memmove(&items[k], &items[k + 1],
            sizeof(SavedItem) * (size_t)(nItems - k - 1));
    nItems--;
  }
  revision++;
  write_out();
  return 1;
}

int saved_apply_catalog(void) {
  int i, marked = 0, last = -1;
  if (nItems < 1) return 0;
  // An empty catalog has nowhere to mark. Leaving without touching the mark makes
  // the reconciliation try again as soon as the catalog exists.
  if (cat_n() < 1) return 0;
  for (i = 0; i < nItems; i++) {
    int k = cat_index_by_imdb(items[i].id);
    if (k < 0) continue;
    cat_set_in_list(k, 1);
    marked++;
    last = k;
  }
  // DOES NOT ADD TO THE CATALOG, and the difference from
  // account_lib_apply_catalog is deliberate. There the account's items MUST get
  // into the catalog, otherwise the Library screen would have nothing to show.
  // Here the Salvos panel draws from its OWN list (title and poster are stored in
  // the file), so inflating the catalog with 300 titles just to mark them would
  // cost memory on this TV without giving anything in return. Whoever is in the
  // catalog stays marked; whoever is not shows up in the panel just the same.
  brandCatN = cat_n();
  brandIdx = last;
  brandId[0] = 0;
  if (last >= 0 && last < cat_n()) {
    const CatItem *c = cat_item(last);
    if (c) snprintf(brandId, sizeof brandId, "%s", c->imdb);
  }
  return marked;
}

void saved_reconcile(void) {
  const CatItem *c;
  if (nItems < 1 || cat_n() < 1) return;
  if (cat_n() != brandCatN) { saved_apply_catalog(); return; }
  if (brandIdx < 0 || brandIdx >= cat_n()) return;
  c = cat_item(brandIdx);
  if (c && !strcmp(c->imdb, brandId) && c->inList) return;
  saved_apply_catalog();
}

// THE UNION IN ONE PASS OVER THE CATALOG, with a hash table by title id.
//
// The previous version was quadratic and, worse, walked the catalog again for
// each local saved item (melhorCopia) and the already built union for each
// marked copy (uniaoAchar), rereading each one's CatItem. A CatItem is over
// 15 KB: with 2000 in the catalog, each read of `imdb` is a cache and TLB miss
// on the TV's ARM, and the count reached tens of thousands per rebuild of the
// Salvos panel (0.5 ms on the Mac, several ms on the C9). Here each catalog
// item is read ONCE and each id becomes a key once.
//
// THE RESULT IS THE SAME, in the same order, and tests/saved.sh enforces the
// cases:
//   - local saved: points to the FIRST copy with progress, otherwise the first
//     copy in any row (marked or not);
//   - catalog only: one entry per title, in the order of the first marked copy;
//     another marked copy only takes its place if only IT has progress.
typedef struct { unsigned h; int ent; } UnionSlot;
static UnionSlot *tabU;
static unsigned   capTabU;
static unsigned char *progU;   // entry already points to a copy with progress
static int        capProgU;

static unsigned hashTitle(const char *id, char *key2, size_t size) {
  const unsigned char *p;
  unsigned h = 2166136261u;
  saved_id_title(id, key2, size);
  for (p = (const unsigned char *)key2; *p; p++) { h ^= *p; h *= 16777619u; }
  return h ? h : 1u;   // 0 marca vaga livre
}

// Title id of entry `e` of the union, to check for hash collisions.
static const char *idDaEntry(const SavedEntry *out, int e) {
  const CatItem *c;
  if (out[e].local >= 0) return items[out[e].local].id;
  c = cat_item(out[e].cat);
  return c ? c->imdb : "";
}

// Entry with the same key, or -1; `*vaga` receives where to insert.
static int tabFind(const SavedEntry *out, unsigned h, const char *key2,
                    unsigned *slot) {
  unsigned m = capTabU - 1, i = h & m;
  while (tabU[i].h) {
    if (tabU[i].h == h) {
      char k2[64];
      saved_id_title(idDaEntry(out, tabU[i].ent), k2, sizeof k2);
      if (!strcmp(k2, key2)) return tabU[i].ent;
    }
    i = (i + 1) & m;
  }
  *slot = i;
  return -1;
}

int saved_union(SavedEntry *out, int cap) {
  int i, k = 0, n = cat_n();
  unsigned needs = 16;
  char key2[64];
  if (!out || cap < 1) return 0;
  // A table with at least twice the slots of possible entries: linear probing
  // stays short. It grows and stays (main thread only).
  while (needs < (unsigned)(nItems + n) * 2u) needs <<= 1;
  if (needs > capTabU) {
    UnionSlot *t = (UnionSlot *)realloc(tabU, sizeof *tabU * needs);
    if (!t) return 0;
    tabU = t; capTabU = needs;
  }
  if (cap > capProgU) {
    unsigned char *pp = (unsigned char *)realloc(progU, (size_t)cap);
    if (!pp) return 0;
    progU = pp; capProgU = cap;
  }
  memset(tabU, 0, sizeof *tabU * capTabU);

  for (i = 0; i < nItems && k < cap; i++) {
    unsigned slot, h = hashTitle(items[i].id, key2, sizeof key2);
    // An old file may have the same title twice; findLocal finds the first, and
    // the first is the one that answers for the title.
    if (tabFind(out, h, key2, &slot) >= 0) {
      out[k].local = i; out[k].cat = -1; progU[k] = 0; k++;
      continue;
    }
    out[k].local = i; out[k].cat = -1; progU[k] = 0;
    tabU[slot].h = h; tabU[slot].ent = k;
    k++;
  }

  for (i = 0; i < n; i++) {
    const CatItem *c = cat_item(i);
    unsigned slot, h;
    int j;
    if (!c || !c->imdb[0]) continue;
    h = hashTitle(c->imdb, key2, sizeof key2);
    j = tabFind(out, h, key2, &slot);
    if (j >= 0) {
      if (out[j].local >= 0) {
        // Copy of a local saved item, marked or not: the first with progress,
        // otherwise the first.
        if (out[j].cat < 0) { out[j].cat = i; progU[j] = c->progress > 0; }
        else if (!progU[j] && c->progress > 0) { out[j].cat = i; progU[j] = 1; }
      } else if (c->inList && c->progress > 0 && !progU[j]) {
        // Second marked copy of the same title: does not become a row. If only IT
        // has the progress, it becomes the copy of the row that already exists.
        out[j].cat = i; progU[j] = 1;
      }
      continue;
    }
    if (!c->inList || k >= cap) continue;
    out[k].local = -1; out[k].cat = i; progU[k] = c->progress > 0;
    tabU[slot].h = h; tabU[slot].ent = k;
    k++;
  }
  return k;
}

void saved_forget(void) {
  free(items);
  items = NULL;
  capItems = 0;
  nItems = 0;
  brandCatN = brandIdx = -1;
  brandId[0] = 0;
  revision++;
  data_erase(SAVED_FILE);
  nRemoved = 0;
  data_erase(REMOVED_FILE);
  // The file was deleted: reading again gives empty, and lets saved_start
  // count for the next user instead of getting stuck on "already loaded".
  loaded = 0;
}
