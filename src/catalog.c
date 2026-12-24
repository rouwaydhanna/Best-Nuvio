#include "catalog.h"
#include "series_alias.h"
#include "art_fallback.h"
// WEAK: the light tests compile catalog.c alone (tests/catcache.sh and five
// siblings). In the whole app art_fallback.c defines the real one and wins over this.
__attribute__((weak)) int art_fallback_register(const char *url, const char *imdb, int poster) { (void)url; (void)imdb; (void)poster; return 1; }
#include "lang.h"
#include "discovery.h"
#include "progress.h"
// The disk cache depends on these three: data.h says WHERE it may write,
// session.h and profiles.h say WHOSE it is and what's stored. See the long note
// on pathCache further down.
#include "data.h"
#include "session.h"
#include "profiles.h"
#include <pthread.h>
#include <time.h>
#include <stdio.h>

static int sameTitle(const char *a, const char *b);
static int applyProgressOfDisk(void);
static int applyRecordsLocked(const ProgLog *records, int total);
static ProgLog *recordsOfDisk(int *total);

// --- WHO MAY SWAP THE ARRAY ------------------------------------------------
// Two publishers can meet: the discovery thread (cat_set_all) and the thread
// that rebuilds only the "Continue watching" row (cat_swap_resume, see
// desc_redo_resume). The lock is only BETWEEN publishers — drawing never takes
// it and keeps reading by the write-order protocol: `n` goes to zero before the
// pointer swaps, and the old block isn't freed right away.
static pthread_mutex_t pubLock = PTHREAD_MUTEX_INITIALIZER;
#include <string.h>
#include <stdlib.h>

// --- WHEN THE OLD BLOCK MAY DIE ---------------------------------------------
// The swapped-out block used to die on the NEXT swap. That protected a reader
// from ONE swap, and drawing needs more: it takes `cat_item(i)->backdrop` at
// the start of the frame and only hands it to tex_obter_* later, and a C9 frame
// can exceed 100 ms. Two swaps in that window — the per-row publish at startup,
// the build publishing along with the "Continue watching" thread, or a
// cat_append* from another thread — and the block was freed under it.
//
// Worse: there were THREE garbage slots (lixoTroca, lixoLote, lixoAcr), each
// freed by the next swap OF ITS KIND, and the "one swap" guard didn't always
// hold.
//
// The symptom in the field (1.3.3, 1.4.1, 1.4.3, always right after Home
// rebuilt with the addon catalogs):
// [tex] decode failed (Couldn't open ���̑C) size=-1 magic=00000000: ���̑C
// `backdrop` is the FIRST field of CatItem, so item 0's backdrop — the
// spotlight, the first "Continue watching" card — is the block's first byte,
// where the allocator writes its pointers after free. The texture cache copied
// those bytes as a path. tests/catvida.sh reproduces it with ASan.
//
// Now the block goes to a single list and is only freed by cat_frame(), on the
// drawing thread, once the frame in which it was swapped has FINISHED. The most
// recent one is always kept, so readers outside drawing keep the one-swap slack
// they had. The ceiling exists so memory doesn't grow if drawing stops
// producing frames; hitting it is a sign of something very wrong.
#define CAT_RETIRED_MAX 16
static CatItem *retired[CAT_RETIRED_MAX];
static int nRetired;

// Sob pubLock.
static void retire(CatItem *block) {
  if (!block) return;
  if (nRetired == CAT_RETIRED_MAX) {
    static int warned;
    if (!warned) {
      warned = 1;
      printf("[cat] %d blocks swapped without a frame flip; freeing the oldest\n",
             CAT_RETIRED_MAX);
      fflush(stdout);
    }
    free(retired[0]);
    memmove(retired, retired + 1,
            sizeof retired[0] * (size_t)(CAT_RETIRED_MAX - 1));
    nRetired--;
  }
  retired[nRetired++] = block;
}

// --- A SWAP WAITS FOR THE END OF THE FRAME (2.0.1) --------------------------
// Home keeps INDEXES from its update to its drawing. A publish landing between
// the two moved the items under them, and for one frame the cards showed the
// titles of other places: seen on film while a slow start brings the catalogs in
// one by one. So a publish from the network waits until the frame being drawn is
// handed to the screen, and the next frame waits for the publish to finish.
//
// Never longer than CAT_GAP_MS: whoever publishes may hold something drawing
// wants, and one wrong frame is better than a frozen app. Without a drawing loop
// (the light tests) nobody is ever in a frame and nothing waits.
// Lock order: gapLock, then pubLock.
#define CAT_GAP_MS 100
static pthread_mutex_t gapLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t gapOpen = PTHREAD_COND_INITIALIZER;
static int inFrame;
static pthread_t drawer;      // valid while inFrame

static void lockBetweenFrames(void) {
  pthread_mutex_lock(&gapLock);
  if (inFrame && !pthread_equal(drawer, pthread_self())) {
    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_nsec += CAT_GAP_MS * 1000000L;
    if (until.tv_nsec >= 1000000000L) { until.tv_nsec -= 1000000000L; until.tv_sec++; }
    while (inFrame && !pthread_cond_timedwait(&gapOpen, &gapLock, &until)) { }
  }
  pthread_mutex_lock(&pubLock);
  pthread_mutex_unlock(&gapLock);
}

void cat_frame_end(void) {
  pthread_mutex_lock(&gapLock);
  inFrame = 0;
  pthread_cond_broadcast(&gapOpen);
  pthread_mutex_unlock(&gapLock);
}

// Runs at the start of the frame, so everything in the list was swapped during
// a frame that already ended. Only the most recent stays (the one-swap slack).
void cat_frame(void) {
  int k;
  pthread_mutex_lock(&gapLock);
  inFrame = 1; drawer = pthread_self();
  pthread_mutex_unlock(&gapLock);
  pthread_mutex_lock(&pubLock);
  if (nRetired > 1) {
    for (k = 0; k < nRetired - 1; k++) free(retired[k]);
    retired[0] = retired[nRetired - 1];
    nRetired = 1;
  }
  pthread_mutex_unlock(&pubLock);
}

int cat_blocks_retired(void) {
  int q;
  pthread_mutex_lock(&pubLock);
  q = nRetired;
  pthread_mutex_unlock(&pubLock);
  return q;
}

// Allocated as it arrives, not sized by a guessed number.
static CatItem *items;
static CatRow rows_[CAT_ROW_MAX];
static int nRows_;
static int nAllocated;
// 1 while the catalog on screen came from the disk cache, not this session's
// network. See the note in catalog.h.
static int cameOfCache;

// Ensures room for `quero` items. Returns 0 if it couldn't (and the caller
// carries on with what it had, which beats losing everything).
static void ensureTracks(int howmany);
static void resetTracks(int howmany);

static int ensureSpace(int want) {
  CatItem *new_one;
  int target;
  if (want <= nAllocated) return 1;
  if (want > CAT_MAX) want = CAT_MAX;
  target = nAllocated ? nAllocated * 2 : 64;
  while (target < want) target *= 2;
  new_one = realloc(items, sizeof(CatItem) * (size_t)target);
  if (!new_one) return 0;
  memset(new_one + nAllocated, 0, sizeof(CatItem) * (size_t)(target - nAllocated));
  items = new_one;
  nAllocated = target;
  return 1;
}
static char dirRecording[512];

// Episodes of all titles in one array, with a range per title. A
// [title][episode] matrix would spend memory for the worst case on 40 titles,
// most of which are movies with no episodes at all.
// 1200 and not 600: a long series (soap, anime) overflowed the array and the
// overflow response was to CLEAR the episode range of ALL titles — opening a
// big series erased the episodes of the other screens visited. It's ~200 B per
// CatEp: doubling costs ~120 KB, half the problem solved.
#define CAT_EP_MAX 1200
static CatEp eps[CAT_EP_MAX];
// Episode ranges per title. FIXED arrays, although the item array grows: they
// used to be realloc'ed along with it, and both the network's publish and the
// Continue Watching rebuild did that after letting go of pubLock. Two reallocs
// of the same pointer at once corrupt the heap, and drawing could read a range
// from the block that had just moved. 16 KB that never move end all of it.
// Written only under pubLock.
static int epIni[CAT_MAX], epCount[CAT_MAX], nEps;
// BUMPS ON EVERY WHOLE-CATALOG SWAP. Whoever keeps an index (the detail page
// does) needs to know it stopped being valid — and, for episodes, that its
// range was CLEARED with it and nobody will re-request it on their own.
static unsigned catRevision;
// BUMPS ON EVERY ITEM CHANGE, not just on block swap: list mark (inList),
// progress, item added or replaced. Exists so whoever shows a LIST DERIVED from
// the catalog (the Saved panel) can ask "did anything change?" in O(1) per
// frame, instead of comparing the count and first item — the snapshot the panel
// used didn't see mark changes and, when it fired, the rebuild walked the whole
// catalog (2000 items of 15 KB each, a cache miss per item on the TV's ARM).
// Atomic: discovery writes from another thread. See cat_revision_items in
// catalog.h.
static unsigned catChanges;
static void changed(void) { __atomic_add_fetch(&catChanges, 1u, __ATOMIC_RELEASE); }

// Playback progress is a position, not proof the title was marked watched.
// Trakt history is kept separately, by stable identity, so a catalog swap
// doesn't turn an index into an identity and high progress doesn't mask a known
// real history.
typedef struct {
  char imdb[32];
  char kind[8];
  int known;
  int watched;
} CatHistory;

// 2026-12-09: its own cap, no longer CAT_MAX. The table now holds the WHOLE
// Trakt watched history (trakt_watched.c: every watched movie and every finished
// show), which has nothing to do with how many items the catalog shows.
#define CAT_HIST_MAX 12000
#define CAT_HIST_SLOTS 32768   /* hash index, power of two, > 2x the cap */
static CatHistory history[CAT_HIST_MAX];
static int nHistory;
static unsigned historyChanges;   // goes up when a title becomes watched, or no longer is
// Index by (id, tipo): the Home asks this for every poster on every frame (the
// watched check), and a linear sweep over thousands of titles per card was
// too much for the TV's ARM. 0 = empty slot, else position + 1. Entries are
// only ever appended, so no deletion. Writers (the Trakt worker and the UI
// thread) take the lock; readers don't, because a slot is published only
// after its entry is complete.
static int historyIx[CAT_HIST_SLOTS];
static pthread_mutex_t historyLock = PTHREAD_MUTEX_INITIALIZER;

static void id_base(const char *origin, char *dest, size_t size) {
  if (!dest || size == 0) return;
  prog_content_id(dest, (unsigned)size, origin, NULL, NULL);
}

static const char *kind_base(const char *kind) {
  if (kind && (!strcmp(kind, "series") || !strcmp(kind, "show"))) return "series";
  return "movie";
}

static unsigned history_hash(const char *id, const char *kind) {
  unsigned h = 2166136261u;
  for (; *id; id++) { h ^= (unsigned char)*id; h *= 16777619u; }
  h ^= (unsigned char)kind[0];
  h *= 16777619u;
  return h & (CAT_HIST_SLOTS - 1);
}

static int history_pos(const char *imdb, const char *kind, int create) {
  char id[32];
  const char *tb = kind_base(kind);
  unsigned h;
  int k, pos = -1;
  id_base(imdb, id, sizeof id);
  if (!id[0]) return -1;
  if (create) pthread_mutex_lock(&historyLock);
  for (h = history_hash(id, tb); (k = __atomic_load_n(&historyIx[h], __ATOMIC_ACQUIRE)) != 0;
       h = (h + 1) & (CAT_HIST_SLOTS - 1))
    if (!strcmp(history[k - 1].imdb, id) && !strcmp(history[k - 1].kind, tb)) { pos = k - 1; break; }
  if (pos < 0 && create && nHistory < CAT_HIST_MAX) {
    pos = nHistory;
    snprintf(history[pos].imdb, sizeof history[pos].imdb, "%s", id);
    snprintf(history[pos].kind, sizeof history[pos].kind, "%s", tb);
    history[pos].known = 0;
    nHistory++;
    __atomic_store_n(&historyIx[h], pos + 1, __ATOMIC_RELEASE);
  }
  if (create) pthread_mutex_unlock(&historyLock);
  return pos;
}

// Internal read for the modal: -1 = history not queried yet, 0 = confirmed not
// watched, 1 = confirmed watched.
void cat_history_set_id(const char *imdb, const char *kind, int watched);
int cat_history_state_item(int idx_) {
  const CatItem *it = cat_item(idx_);
  if (!it || !it->imdb[0]) return -1;
  return cat_history_state_id(it->imdb, it->kind);
}

// THE SAME READ BY ID, for whoever has no index: the menu opened from the Saved
// panel is about a title that may not be in the catalog (it came only from the
// local list, see saved_panel.c). The table is already by IMDb + type; the
// index above only served to reach those two fields.
int cat_history_state_id(const char *imdb, const char *kind) {
  int p;
  if (!imdb || !imdb[0]) return -1;
  p = history_pos(imdb, kind ? kind : "movie", 0);
  return p >= 0 && history[p].known ? history[p].watched : -1;
}

// IS THIS CARD WATCHED? One answer for the Home check, the title page's eye
// and the poster menu. Finished progress on this TV, or the watched history
// (Trakt, the Nuvio account, a mark made here) under the card's id or its
// TMDB id: TMDB-based rows key their cards "tmdb:<n>", and Roro's The
// Godfather / Breaking Bad had no check on 1.5.99 because only the IMDb id
// was looked up.
int cat_item_watched(const CatItem *c) {
  if (!c || !c->imdb[0]) return 0;
  return c->progress >= 90 || cat_item_history(c);
}
int cat_item_history(const CatItem *c) {
  if (!c || !c->imdb[0]) return 0;
  if (cat_history_state_id(c->imdb, c->kind) == 1) return 1;
  if (c->imdbSource[0] && cat_history_state_id(c->imdbSource, c->kind) == 1) return 1;
  if (c->tmdb > 0 && strncmp(c->imdb, "tmdb:", 5)) {
    char alt[32];
    snprintf(alt, sizeof alt, "tmdb:%ld", c->tmdb);
    if (cat_history_state_id(alt, c->kind) == 1) return 1;
  }
  return 0;
}

// Sets the history under the card's id and its TMDB id, right away. Used by
// the mark/unmark gestures so the check follows the press at once.
void cat_item_set_watched(const CatItem *c, int watched) {
  if (!c || !c->imdb[0]) return;
  cat_history_set_id(c->imdb, c->kind, watched);
  if (c->tmdb > 0 && strncmp(c->imdb, "tmdb:", 5)) {
    char alt[32];
    snprintf(alt, sizeof alt, "tmdb:%ld", c->tmdb);
    cat_history_set_id(alt, c->kind, watched);
  }
}

// Updates the history snapshot only after a 2xx answer from Trakt. The key is
// the IMDb id without an episode suffix, never the array index.
void cat_history_set_id(const char *imdb, const char *kind, int watched) {
  int p = history_pos(imdb, kind, 1);
  if (p < 0) return;
  if (history[p].watched != (watched ? 1 : 0)) __atomic_add_fetch(&historyChanges, 1u, __ATOMIC_RELEASE);
  history[p].watched = watched ? 1 : 0;
  history[p].known = 1;
}
unsigned cat_history_revision(void) { return __atomic_load_n(&historyChanges, __ATOMIC_ACQUIRE); }

// Compatibility for old callers that only know the IMDb id. The series is
// inferred from the catalog itself when possible; the episode suffix is the
// fallback for items not yet in the array.
const char *cat_kind_by_imdb(const char *imdb) {
  int i = cat_index_by_imdb(imdb);
  if (i >= 0 && cat_item(i)) return cat_item(i)->kind;
  return (imdb && strchr(imdb, ':')) ? "series" : "movie";
}

// How many ranges exist. Without this number you can't clear ONLY the new tail,
// and its absence is why the function below cleared everything.
static int nTracks;

// GROWING THE ARRAY MUST NOT ERASE THE EPISODES OF WHAT WAS ALREADY IN IT.
//
// This function did a memset on the WHOLE array, and it's called by cat_append
// and the batch append — two paths that only ADD at the end and DON'T touch
// anyone's index. The effect, measured on the C9: the "Os Aspones" detail page
// published its 7 episodes at 13.8 s (`[desc] ... 7 episodes published`, `[t]
// episodes on screen`), the next title discovery appended cleared everyone's
// epCount, and the episodes section vanished from the page — with the D-pad
// jumping from "Seasons" straight to the tabs, because a section with zero
// columns can't be entered (focus.c). The owner saw a series page with nowhere
// to see the episodes.
//
// What NEEDS to invalidate everything is cat_set_all, where the indexes really
// change — and there the call is explicit, just below `nEps = 0`.
static void ensureTracks(int howmany) {
  // ensureSpace doubles, so the item array may be larger than CAT_MAX.
  if (howmany > CAT_MAX) howmany = CAT_MAX;
  if (howmany < 1) return;
  // The new tail may hold what an older, longer catalog left there, and a
  // stale epCount makes cat_episode show another title's episodes.
  if (howmany > nTracks) {
    size_t new_ones = (size_t)(howmany - nTracks);
    memset(epIni + nTracks, 0, sizeof(int) * new_ones);
    memset(epCount + nTracks, 0, sizeof(int) * new_ones);
  }
  nTracks = howmany;
}

// Catalog swap: indexes changed and no old range is valid. Under pubLock, and
// BEFORE the new count is published, or drawing sees the new titles with the
// old ranges.
static void resetTracks(int howmany) {
  nEps = 0;
  nTracks = 0;
  memset(epIni, 0, sizeof epIni);
  memset(epCount, 0, sizeof epCount);
  ensureTracks(howmany);
}
static int n = 0;

// Copies the field up to the next '|' (or end of line), without overflowing the
// destination.
static const char *field(const char *p, char *dest, size_t size) {
  size_t k = 0;
  while (*p && *p != '|' && *p != '\n') {
    if (k + 1 < size) dest[k++] = *p;
    p++;
  }
  dest[k] = 0;
  return (*p == '|') ? p + 1 : p;
}

int cat_load(const char *dirArt) {
  char path_str[600];
  snprintf(path_str, sizeof path_str, "%s/catalogo.txt", dirArt);
  FILE *f = fopen(path_str, "r");
  if (!f) { printf("catalog: %s missing, going on without it\n", path_str); return 0; }

  char line[2048];
  n = 0;
  while (n < CAT_MAX && ensureSpace(n + 1) && fgets(line, sizeof line, f)) {
    if (line[0] == '\n' || line[0] == '#') continue;
    CatItem *it = &items[n];
    char rel[512];
    const char *p = line;
    p = field(p, rel, sizeof rel);
    // paths in the file are relative to the art folder
    if (rel[0]) snprintf(it->backdrop, sizeof it->backdrop, "%s/%s", dirArt, rel);
    else it->backdrop[0] = 0;
    snprintf(it->backdropCatalog, sizeof it->backdropCatalog, "%s", it->backdrop);
    p = field(p, rel, sizeof rel);
    if (rel[0]) snprintf(it->poster, sizeof it->poster, "%s/%s", dirArt, rel);
    else it->poster[0] = 0;
    p = field(p, rel, sizeof rel);
    if (rel[0]) snprintf(it->logo, sizeof it->logo, "%s/%s", dirArt, rel);
    else it->logo[0] = 0;
    p = field(p, it->title_text, sizeof it->title_text);
    p = field(p, it->genre_name, sizeof it->genre_name);
    // The package catalog stores the genre ALREADY COMPOSED and in English
    // ("Movie  ·  Science Fiction  ·  Action"). Translates each piece between
    // the separators; the first ("Filme"/"Programa de TV") already comes in
    // Portuguese and goes through the table unchanged. Done here, at read time,
    // because `genero` is read by several screens and translating at draw time
    // would leave each one to sort it out alone.
    { char out2[sizeof it->genre_name]; size_t o = 0;
      const char *q = it->genre_name;
      const char *SEP = "  \xc2\xb7  ";
      while (*q && o + 1 < sizeof out2) {
        const char *sp = strstr(q, SEP);
        char part[64]; size_t n = sp ? (size_t)(sp - q) : strlen(q);
        const char *pt;
        if (n >= sizeof part) n = sizeof part - 1;
        memcpy(part, q, n); part[n] = 0;
        // THE FIRST PIECE IS NOT A GENRE, and so it can't go through
        // desc_genre_pt. It's the type label, and the package already stores it
        // in PORTUGUESE ("Filme  ·  Science Fiction"): desc_genre_pt only knows
        // English->Portuguese and, with English on, returns everything intact.
        // The result was "Programa de TV  ·  Action  ·  Adventure" in an
        // all-English UI — right genres, only the type in Portuguese. Reported
        // on an OLED48A2PUA and reproduced here. i18n() has the keys
        // Filme->Movie and Programa de TV->TV Show.
        pt = o ? desc_genre_pt(part) : i18n(part);
        o += (size_t)snprintf(out2 + o, sizeof out2 - o, "%s%s",
                              o ? SEP : "", pt);
        if (!sp) break;
        q = sp + strlen(SEP);
      }
      if (o) snprintf(it->genre_name, sizeof it->genre_name, "%s", out2); }
    p = field(p, it->meta, sizeof it->meta);
    p = field(p, it->age_rating, sizeof it->age_rating);
    field(p, it->synopsis, sizeof it->synopsis);
    it->imdb[0] = 0;
    snprintf(it->kind, sizeof it->kind, "movie");
    n++;
  }
  fclose(f);

  // ids.txt is a SEPARATE file, one line "tt1234567<TAB>movie|series" per
  // title, in the same order. It was kept out of catalogo.txt so as not to
  // touch the column order of a file that already has a parser and data.
  // Without it the app runs the same, it just can't ask addons for sources.
  snprintf(path_str, sizeof path_str, "%s/ids.txt", dirArt);
  f = fopen(path_str, "r");
  if (f) {
    int i = 0;
    while (i < n && fgets(line, sizeof line, f)) {
      char *tab = strchr(line, '\t');
      char *end_pos;
      if (tab) {
        *tab = 0;
        snprintf(items[i].kind, sizeof items[i].kind, "%s", tab + 1);
        end_pos = items[i].kind + strlen(items[i].kind);
        while (end_pos > items[i].kind && (end_pos[-1] == '\n' || end_pos[-1] == '\r')) *--end_pos = 0;
      }
      snprintf(items[i].imdb, sizeof items[i].imdb, "%s", line);
      { char *e = items[i].imdb + strlen(items[i].imdb);
        while (e > items[i].imdb && (e[-1] == '\n' || e[-1] == '\r')) *--e = 0; }
      i++;
    }
    fclose(f);
    printf("catalog: %d ids\n", i);
  }

  // Cast comes in a separate file, one line per title, in the same order:
  // "name~role~photo;name~role~photo|direction". Separate because its size is
  // very different from the rest and it would change the catalog line with each
  // extra actor.
  snprintf(path_str, sizeof path_str, "%s/elenco.txt", dirArt);
  FILE *fe = fopen(path_str, "r");
  if (fe) {
    for (int i = 0; i < n && fgets(line, sizeof line, fe); i++) {
      char *bar = strchr(line, '|');
      if (bar) {
        *bar = 0;
        char *d = bar + 1, *end_pos = d + strlen(d);
        while (end_pos > d && (end_pos[-1] == '\n' || end_pos[-1] == '\r')) *--end_pos = 0;
        snprintf(items[i].direction, sizeof items[i].direction, "%s", d);
      }
      char *p2 = line;
      while (*p2 && items[i].nCast < CAT_CAST_MAX) {
        char *pv = strchr(p2, ';');
        if (pv) *pv = 0;
        char *t1 = strchr(p2, '~');
        if (t1) {
          *t1 = 0;
          char *t2 = strchr(t1 + 1, '~');
          if (t2) *t2 = 0;
          int k = items[i].nCast;
          snprintf(items[i].cast[k].name_str, 64, "%s", p2);
          desc_undo_entities(items[i].cast[k].name_str);
          snprintf(items[i].cast[k].role, 64, "%s", t1 + 1);
          if (t2 && t2[1] && t2[1] != '\n')
            snprintf(items[i].cast[k].photo, 512, "%s/%s", dirArt, t2 + 1);
          items[i].nCast++;
        }
        if (!pv) break;
        p2 = pv + 1;
      }
    }
    fclose(fe);
  }

  // extra.txt:
  // "rating|providerLogo|providerName|progress|season|episode|remainingMin", in the
  // same order. Progress went in as the FOURTH column so as not to invalidate
  // old files: missing, the field is 0 and the bar disappears, which is right for
  // someone who never started the title.
  snprintf(path_str, sizeof path_str, "%s/extra.txt", dirArt);
  FILE *fx = fopen(path_str, "r");
  if (fx) {
    for (int i = 0; i < n && fgets(line, sizeof line, fx); i++) {
      char c1[32] = "", c2[512] = "", c3[64] = "", c4[16] = "";
      char c5[16] = "", c6[16] = "", c7[16] = "";
      const char *q = line;
      q = field(q, c1, sizeof c1);
      q = field(q, c2, sizeof c2);
      q = field(q, c3, sizeof c3);
      q = field(q, c4, sizeof c4);
      q = field(q, c5, sizeof c5);
      q = field(q, c6, sizeof c6);
      field(q, c7, sizeof c7);
      items[i].rating = atoi(c1);
      // PROGRESS AND REMAINING MINUTES ARE NOT READ, and the columns stay so as
      // not to invalidate the file for whoever still generates it.
      //
      // extra.txt is a snapshot of the library of WHOEVER PACKAGED IT, and the
      // fourth column is how much THEY watched of each title. In a distributed
      // package that becomes a progress bar on movies the person never opened —
      // and, together with Home's fallback row, "Continue watching" full of a
      // stranger's titles on first startup. That's issue #19, the same class as
      // the art/collections.json that left the .ipk: packager data shown as if
      // it were the user's.
      //
      // Real progress arrives just below, from progress.c, and later from the
      // account and Trakt via sync. Season and episode stay: they're title
      // metadata (which episode the package describes), not anyone's
      // consumption.
      (void)c4; (void)c7;
      items[i].season = atoi(c5);
      items[i].episode2  = atoi(c6);
      if (c2[0]) snprintf(items[i].provLogo, sizeof items[i].provLogo, "%s/%s", dirArt, c2);
      snprintf(items[i].provName, sizeof items[i].provName, "%s", c3);
    }
    fclose(fx);
  }

  // Progress recorded IN THIS app (progress.c). Comes after extra.txt on
  // purpose — what was watched here is newer than the snapshot brought from the
  // web app.
  { int applied = applyProgressOfDisk();
    if (applied) printf("catalog: %d progresses from this app\n", applied); }

  // episodios.txt: "index|season|episode|name|duration|date|synopsis". Index
  // first because only some titles have episodes — one line per title, as in
  // the other files, would waste most lines.
  snprintf(path_str, sizeof path_str, "%s/episodios.txt", dirArt);
  { FILE *fe2 = fopen(path_str, "r");
    pthread_mutex_lock(&pubLock);
    resetTracks(nAllocated);   // fresh load: no old range is valid
    pthread_mutex_unlock(&pubLock);
    if (fe2) {
      while (nEps < CAT_EP_MAX && fgets(line, sizeof line, fe2)) {
        char c1[8], c2[8], c3[8];
        const char *q = line;
        int target;
        CatEp *ep = &eps[nEps];
        memset(ep, 0, sizeof *ep);
        q = field(q, c1, sizeof c1);
        target = atoi(c1);
        if (target < 0 || target >= n) continue;
        q = field(q, c2, sizeof c2);
        q = field(q, c3, sizeof c3);
        ep->season = atoi(c2);
        ep->episode2  = atoi(c3);
        q = field(q, ep->name_str, sizeof ep->name_str);
        q = field(q, ep->duration, sizeof ep->duration);
        q = field(q, ep->data, sizeof ep->data);
        q = field(q, ep->synopsis, sizeof ep->synopsis);
        { char rel[512] = "";
          field(q, rel, sizeof rel);
          if (rel[0]) snprintf(ep->thumb, sizeof ep->thumb, "%s/%s", dirArt, rel); }
        if (!epCount[target]) epIni[target] = nEps;
        epCount[target]++;
        nEps++;
      }
      fclose(fe2);
      printf("catalog: %d episodes\n", nEps);
    }
  }

  int withCast = 0;
  for (int i = 0; i < n; i++) if (items[i].nCast) withCast++;
  printf("catalog: %d titles, %d with cast (item0: %d actors, dir='%s')\n",
         n, withCast, n ? items[0].nCast : 0, n ? items[0].direction : "");
  return n;
}

// --- DISK CACHE
// ---------------------------------------------------------------
//
// See the note in catalog.h. The header carries the version AND
// sizeof(CatItem):
// the sizeof is what really protects, because adding a field to the struct
// changes the layout without anyone remembering to bump the version by hand.
// ONLY THE PROTOTYPE, not #include "settings.h": that header pulls in
// <SDL2/SDL.h>, and catalog.c is compiled without SDL by tests/catcache.sh —
// which is precisely this cache's test. Including the header swaps a light test
// for one that needs the whole graphics library to check an fwrite.
int settings_lang_english(void);

#define CACHE_MAGIC  0x4E56434Bu   /* "NVCK" */
// VERSION 2: the header started carrying the owner's identity. Bumping the
// version isn't a formality — a version 1 file read with this struct would give
// a garbage user and a garbage profile, and the comparison below would reject
// it by chance instead of by rule.
// VERSION 3: the header started carrying the LANGUAGE. `CatItem.genero` stores
// the type label ALREADY TRANSLATED ("Programa de TV · Drama"), built at parse
// time — and the cache stores the whole CatItem. Without this field, a Home
// saved in Portuguese kept saying "Programa de TV" and "Filme" after the person
// switched to English, forever, while the rest of the screen (which goes
// through i18n on every draw) was already translated. Reported on an
// OLED48A2PUA.
// VERSION 4: CatItem.elenco grew from 6 to CAT_CAST_MAX (12) in issue #94. The
// header already stores sizeof(CatItem) and would reject the file by size — the
// version goes up anyway so the rejection reason is the new field, not a
// "different size" nobody remembers the origin of.
// VERSION 6: the Trakt link became PER PROFILE (trakt_auth.c). Up to 5, profile
// 2 without its own Trakt used profile 1's, and the cache saved with profile 2
// holds profile 1's watchlist, "continue" and Trakt lists with the header
// saying "profile 2" — the identity matches and profile 2's Home would open
// with profile 1's Trakt until the network replaced it. The format did NOT
// change: a version 5 file with profile 1 is still right (it was that Trakt's
// owner) and is accepted, so profile 1 doesn't pay a cacheless startup for
// nothing; any other profile's is rejected and deleted.
#define CACHE_VERSION 6
#define CACHE_VERSION_SO_P1 5

typedef struct {
  unsigned magic, version, sizeItem, sizeRow;
  int nItems, nRows;
  // WHOSE CACHE THIS IS. See the cat_erase_cache note in catalog.h: without
  // these two fields, the first launch after switching account or profile
  // showed the PREVIOUS one's Home — watchlist, continue watching and the
  // friends feed with name and avatar — until the network replaced it. And it's
  // not just
  // cosmetic: each CatRow carries `base[600]`, a field that size because
  // Xperience embeds a JWT in the PATH (see catalog.h). The file carries the
  // previous user's addon credential.
  char user[64];   // JWT `sub`; "" when signed out
  int  profile;        // profiles_active()
  int  english;        // settings_lang_english() when the file was written
} CacheCab;

// Who is signed in NOW. Called at both ends — write and read — so the file is
// only accepted by whoever wrote it.
//
// `sub` and not the token: the access_token ROTATES on renewal, and keying by
// it would make the same person lose the cache every time the session renewed.
static void identityCurrent(char *usr, size_t size, int *profile) {
  const char *u = session_user();
  snprintf(usr, size, "%s", u ? u : "");
  *profile = profiles_active();
}

// Last folder where the cache was looked for or written. Exists only for
// cat_erase_cache, which is called on logout and has no `dirArt` at hand.
//
// No lock, on purpose: data_dir() doesn't change after data_start, so the
// discovery thread always rewrites here the SAME bytes the main thread already
// wrote at startup. A lock would protect a write that changes nothing — and the
// only case where the value differs, an empty data_dir(), is the device where
// nothing is writable and so there's no cache to fight over.
static char dirCache[512];

// THE WRITABLE FOLDER WINS OVER `dirArt`, AND THE CHOICE LIVES HERE, NOT IN THE
// CALLERS.
//
// `dirArt` is the PACKAGE. On the Tizen target it's /app/art, which comes from
// --preload-file (tools/tizen.sh) and is therefore MEMFS: RAM, wiped on every
// reload. Writing there does NOT FAIL — fopen returns a FILE*, fwrite writes,
// rename works, and none of it survives closing the app. The measured effect is
// that on Tizen this cache never really existed: every launch redid the ~30
// requests and waited the 14.5 s the catalog.h note records.
//
// The app already solved this once for the ART cache — src/main.c points
// tex_cache_dir at data_dir()/cache for the same reason and with the same note.
//
// Here the rule stays INSIDE the module, not in the callers, because the reader
// (home.c) and the writer (discovery.c) are different files: fixing only one,
// they'd disagree about where the file is, which is worse than the bug. This
// way both ends change together by construction.
//
// STARTUP ORDER, which is what makes this work: data_start runs in main.c
// BEFORE app_start, and app_start calls home_start and so cat_read_cache.
// data_dir() is already valid at read time.
//
// `data_dir()` can be "" when no candidate accepted writes (see src/data.h) —
// then it falls back to the usual behaviour.
static void pathCache(const char *dirArt, char *dst, size_t size) {
  const char *d = data_dir();
  if (!d || !*d) d = (dirArt && *dirArt) ? dirArt
                                           : (dirCache[0] ? dirCache : ".");
  if (d != dirCache) snprintf(dirCache, sizeof dirCache, "%s", d);
  snprintf(dst, size, "%s/catalogo-rede.bin", d);
}

// WRITING BINARY OUTSIDE data_write, ON PURPOSE AND WITH THE MATH DONE.
//
// data_write measures content with strlen (see src/data.h) and so stops at the
// first zero — useless for a struct dump. But it isn't just an fwrite:
// it also takes the filesystem lock and marks the flush. Whoever writes outside
// it owes both, and both matter exactly on the target this file is moving to:
//
// LOCK — cat_write_cache runs on the DISCOVERY THREAD. In WASM the filesystem
// is a JavaScript structure shared between workers and is NOT thread-safe; the
// symptom measured in data.c of ignoring this was the whole app FREEZING, with
// no error at all, with the sync thread writing while the main loop flushed.
// Dumping 1.7 MB of catalog is that scenario.
//
// FLUSH — in Emscripten fclose only touches IDBFS in RAM. What takes the file
// to IndexedDB is data_sync(), on the main loop, and it only does something
// when someone marked it dirty. Without data_mark_dirty here, switching folders
// would solve nothing: the cache would keep dying on close, just in a different
// folder.
//
// These three public data.h functions had NO callers until now (tex_cache.c
// writes without them); the equivalent internal locks already run inside
// data_write and data_sync, so the mechanism is alive — what was missing was
// someone outside using it.
//
// HEAVY dirty (0) and not light (1), unlike the image cache: this file is
// written ONCE per session, when the full catalog arrives (~14.5 s after
// opening), not every frame. The light delay is 15 s — enough for the owner to
// close the app right after Home settles and lose exactly what this cache
// exists to keep. One extra flush per session is the price, and it still
// piggybacks on sync's next write.
//
// Outside Emscripten all three are no-ops inside data.c; keeping them out of
// the native build avoids dragging data.c into tests that only want the
// catalog.
#ifdef __EMSCRIPTEN__
#define CACHE_FS_LOCK()   data_fs_lock()
#define CACHE_FS_FREE()  data_fs_free()
#define CACHE_MARK_DIRTY() data_mark_dirty(0)
#else
#define CACHE_FS_LOCK()   ((void)0)
#define CACHE_FS_FREE()  ((void)0)
#define CACHE_MARK_DIRTY() ((void)0)
#endif

int cat_erase_cache(void) {
  char path_str[600];
  int was;
  pathCache(NULL, path_str, sizeof path_str);
  CACHE_FS_LOCK();
  was = (remove(path_str) == 0);
  CACHE_FS_FREE();
  // REMOVAL MUST BE FLUSHED TOO. On Tizen deleting only from IDBFS in RAM
  // leaves the file intact in IndexedDB, and it comes back whole on the next
  // launch — a logout that deleted nothing, looking like it did.
  if (was) {
    CACHE_MARK_DIRTY();
    printf("[cat] catalog cache erased\n");
    fflush(stdout);
  }
  return was;
}

// Called by discovery when the FULL network catalog replaces the cached one.
// From here on the screen is this session's.
void cat_cache_replaced(void) { cameOfCache = 0; }

int cat_write_cache_if_identity(const char *dirArt, const char *ownerExpected,
                                   int profileExpected) {
  char path_str[600], tmp[620];
  CacheCab c;
  FILE *f;
  CatItem *copy;
  static CatRow copyRows[CAT_ROW_MAX];   // only the discovery thread writes the cache
  int nCopy, nCopyRows, ok;
  pathCache(dirArt, path_str, sizeof path_str);
  // Writes to a temp file and renames: whoever reads on the next launch never
  // gets a half file if the app is closed mid-write.
  snprintf(tmp, sizeof tmp, "%s.tmp", path_str);
  // Zero the WHOLE header before filling it: `usuario` is 64 bytes and `sub`
  // uses 36. Without this the rest would be stack garbage, and the file would
  // stop being identical for the same state — which makes any byte-for-byte
  // check impossible and leaks bits of stack to disk.
  memset(&c, 0, sizeof c);
  c.magic = CACHE_MAGIC; c.version = CACHE_VERSION;
  c.english = settings_lang_english();
  c.sizeItem = (unsigned)sizeof(CatItem);
  c.sizeRow = (unsigned)sizeof(CatRow);
  identityCurrent(c.user, sizeof c.user, &c.profile);
  if (!ownerExpected || strcmp(c.user, ownerExpected) || c.profile != profileExpected)
    return 0;
  // FROM A COPY, taken in one go. Continue Watching is rebuilt on the drawing
  // thread at any moment: reading the live block while writing let the header
  // promise one count and the file hold another (a mangled Home on the next
  // launch), or read past a block that had just shrunk.
  pthread_mutex_lock(&pubLock);
  nCopy = n; nCopyRows = nRows_;
  copy = (nCopy > 0 || nCopyRows > 0)
             ? malloc(sizeof(CatItem) * (size_t)(nCopy > 0 ? nCopy : 1)) : NULL;
  if (copy) {
    if (nCopy > 0) memcpy(copy, items, sizeof(CatItem) * (size_t)nCopy);
    memcpy(copyRows, rows_, sizeof(CatRow) * (size_t)nCopyRows);
  }
  pthread_mutex_unlock(&pubLock);
  if (!copy) return 0;
  c.nItems = nCopy; c.nRows = nCopyRows;
  CACHE_FS_LOCK();
  f = fopen(tmp, "wb");
  if (!f) { CACHE_FS_FREE(); free(copy); return 0; }
  ok = fwrite(&c, sizeof c, 1, f) == 1 &&
       fwrite(copy, sizeof(CatItem), (size_t)nCopy, f) == (size_t)nCopy &&
       fwrite(copyRows, sizeof(CatRow), (size_t)nCopyRows, f) == (size_t)nCopyRows;
  if (fclose(f) != 0) ok = 0;
  free(copy);
  if (!ok) { remove(tmp); CACHE_FS_FREE(); return 0; }
  // A profile/account switch during serialization must not publish the old
  // catalogue under the new private identity.
  { char ownerNow[sizeof c.user]; int profileNow;
    identityCurrent(ownerNow, sizeof ownerNow, &profileNow);
    if (strcmp(ownerNow, ownerExpected) || profileNow != profileExpected) {
      remove(tmp); CACHE_FS_FREE(); return 0;
    }
  }
  if (rename(tmp, path_str) != 0) { remove(tmp); CACHE_FS_FREE(); return 0; }
  CACHE_FS_FREE();
  CACHE_MARK_DIRTY();
  printf("[cat] cache written to %s: %d titles, %d rows\n",
         path_str, nCopy, nCopyRows);
  fflush(stdout);
  return 1;
}

int cat_write_cache(const char *dirArt) {
  char owner[64]; int profile;
  identityCurrent(owner, sizeof owner, &profile);
  return cat_write_cache_if_identity(dirArt, owner, profile);
}

int cat_read_cache(const char *dirArt) {
  char path_str[600];
  char user[64];
  int profile = 0;
  CacheCab c;
  FILE *f;
  CatItem *new_one;
  CatRow reads_f[CAT_ROW_MAX];
  int nRead = 0;
  pathCache(dirArt, path_str, sizeof path_str);
  f = fopen(path_str, "rb");
  if (!f) return 0;
  if (fread(&c, sizeof c, 1, f) != 1) { fclose(f); return 0; }
  // REJECTS instead of misreading. Different struct = file from another build.
  if (c.magic != CACHE_MAGIC ||
      !(c.version == CACHE_VERSION ||
        (c.version == CACHE_VERSION_SO_P1 && c.profile == 1)) ||
      c.sizeItem != sizeof(CatItem) || c.sizeRow != sizeof(CatRow) ||
      c.nItems < 0 || c.nItems > CAT_MAX ||
      c.nRows < 0 || c.nRows > CAT_ROW_MAX) {
    fclose(f);
    printf("[cat] cache discarded (format from another build)\n");
    remove(path_str);
    return 0;
  }
  // SOMEONE ELSE'S CACHE IS REJECTED AND DELETED, not just ignored.
  //
  // Ignoring would leave the file on disk, and it carries the previous
  // account's catalogs with each row's `base` — which on Xperience holds a JWT
  // inside the path itself. A leftover cache is a leftover credential.
  //
  // Deleting here is the safety net, not the front door: logout must call
  // cat_erase_cache (see catalog.h). This check also covers the case logout
  // doesn't see — switching PROFILE within the same account, which doesn't go
  // through sync_forget_user.
  c.user[sizeof c.user - 1] = 0;
  identityCurrent(user, sizeof user, &profile);
  // LANGUAGE GOES INTO THE SAME COMPARISON, for the same reason as the other
  // two:
  // the file carries text already built for one language. Bumping the version
  // invalidates old files ONCE; without this line, switching language after
  // that would invalidate nothing and Home would again say "Programa de TV" in
  // English.
  if (strcmp(c.user, user) != 0 || c.profile != profile ||
      c.english != settings_lang_english()) {
    fclose(f);
    printf("[cat] cache discarded (was from another user/profile/language)\n");
    fflush(stdout);
    CACHE_FS_LOCK();
    remove(path_str);
    CACHE_FS_FREE();
    CACHE_MARK_DIRTY();
    return 0;
  }
  new_one = malloc(sizeof(CatItem) * (size_t)(c.nItems > 0 ? c.nItems : 1));
  if (!new_one) { fclose(f); return 0; }
  if (fread(new_one, sizeof(CatItem), (size_t)c.nItems, f) != (size_t)c.nItems) {
    free(new_one); fclose(f); remove(path_str); return 0;
  }
  if (c.nRows > 0) {
    if (fread(reads_f, sizeof(CatRow), (size_t)c.nRows, f)
        != (size_t)c.nRows) {
      free(new_one); fclose(f); remove(path_str); return 0;
    }
    nRead = c.nRows;
  }
  fclose(f);
  // Reuses the block-swap path, which is already the safe one for the drawing
  // thread — and which cuts the row windows to the real size.
  cat_set_all(new_one, c.nItems, reads_f, nRead);
  cameOfCache = 1;
  free(new_one);
  printf("[cat] cache read: %d titles, %d rows\n", c.nItems, nRead);
  fflush(stdout);
  return 1;
}

int cat_of_cache(void) { return cameOfCache; }

// A CATALOG'S SIGNATURE: what Home DRAWS from it — rows (key, title, window)
// and each item's identity (imdb, type). FNV-1a over that. Art, synopsis and
// counts don't go in: they change without Home changing shape. Lets discovery
// know whether what it just built is the SAME as what's on screen, and in that
// case not publish — publishing the same thing rebuilds Home for nothing, which
// is the owner's "it keeps reloading".
unsigned long cat_signature_of(const CatItem *list, int count,
                                const CatRow *fl, int nf) {
  unsigned long h = 2166136261UL;
  int i;
  const char *p;
#define MIX(str) for (p = (str); p && *p; p++) { h ^= (unsigned char)*p; h *= 16777619UL; }
  for (i = 0; i < nf; i++) {
    MIX(fl[i].key2); MIX(fl[i].title_text); MIX(fl[i].kind);
    // The effective URL is part of the visual contract: changing the origin
    // while keeping the same id must force the new row to reach Home.
    MIX(fl[i].base); MIX(fl[i].catId);
    h ^= (unsigned long)fl[i].ini * 31UL + (unsigned long)fl[i].n; h *= 16777619UL;
    h ^= (unsigned long)fl[i].state; h *= 16777619UL;
  }
  for (i = 0; i < count; i++) {
    MIX(list[i].imdb); MIX(list[i].kind); MIX(list[i].title_text);
    MIX(list[i].poster); MIX(list[i].backdrop); MIX(list[i].logo);
    MIX(list[i].backdropCatalog); MIX(list[i].backdropTmdb);
    MIX(list[i].backdropTrakt); MIX(list[i].genre_name); MIX(list[i].meta);
    MIX(list[i].age_rating); MIX(list[i].synopsis);
  }
#undef MIX
  return h;
}

unsigned long cat_signature(void) {
  unsigned long h;
  pthread_mutex_lock(&pubLock);
  h = cat_signature_of(items, n, rows_, nRows_);
  pthread_mutex_unlock(&pubLock);
  return h;
}

int cat_n(void) { return __atomic_load_n(&n, __ATOMIC_ACQUIRE); }

// POINTER AND COUNT FROM THE SAME SWAP. The swap publishes `n = 0`, the pointer
// and the new `n`, in that order — but the TV's ARM doesn't guarantee another
// thread sees writes in order without a barrier, and reading the new (larger)
// `n` with the old pointer indexes past the end of the old block. With
// release/acquire, re-reading the pointer after the count and finding the same
// one proves both are from the same block; if it changed in between, read
// again.
const CatItem *cat_item(int i) {
  for (;;) {
    CatItem *p = __atomic_load_n(&items, __ATOMIC_ACQUIRE);
    int k = __atomic_load_n(&n, __ATOMIC_ACQUIRE);
    if (!p || k <= 0) return NULL;
    if (__atomic_load_n(&items, __ATOMIC_ACQUIRE) == p)
      return &p[((i % k) + k) % k];
  }
}

// ":<digits>:<digits>" and nothing else — the season/episode suffix.
static int ehSuffixEp(const char *r) {
  int n = 0;
  if (*r != ':') return 0;
  r++;
  while (*r >= '0' && *r <= '9') { r++; n++; }
  if (!n || *r != ':') return 0;
  r++; n = 0;
  while (*r >= '0' && *r <= '9') { r++; n++; }
  return n && !*r;
}

// It WAS "compare only up to the first ':'", because a series with progress is
// stored as "tt123:2:1" and the searcher only has "tt123". The blind cut cost
// dearly on
// ids that AREN'T IMDb: a channel is "cs:channel:<hash>", and the first ':'
// falls right after the two-letter prefix — every channel became "cs", any of
// them "found" the first in the list, and clicking one opened another (#37,
// report after
// 1.0.42: "jumps to a different channel"). The same went for "kitsu:12345".
//
// The rule now doesn't guess from the prefix: either both ids are equal, or
// what's left on one side is EXACTLY ":<season>:<episode>". It's the only
// suffix this code itself creates.
static int sameTitle(const char *a, const char *b) {
  size_t in, nb;
  if (!strcmp(a, b)) return 1;
  // What may be left on one side is ONLY ":<season>:<episode>", which is how
  // series progress is keyed. The searcher has the title id; the stored one may
  // have the episode attached. Any other difference is another title.
  in = strlen(a); nb = strlen(b);
  { const char *lon = in > nb ? a : b, *cur = in > nb ? b : a;
    size_t nc = in > nb ? nb : in;
    const char *r = lon + nc;
    if (strncmp(lon, cur, nc)) return 0;
    return ehSuffixEp(r); }
}

void cat_dir_recording(const char *dir) {
  if (dir && *dir) snprintf(dirRecording, sizeof dirRecording, "%s", dir);
}

int cat_index_by_imdb(const char *imdb) {
  int i;
  if (!imdb || !imdb[0]) return -1;
  for (i = 0; i < cat_n(); i++) {
    const CatItem *c = cat_item(i);
    if (c && c->imdb[0] && sameTitle(c->imdb, imdb)) return i;
  }
  return -1;
}

static int normalizeIndex(int idx_) {
  int i = cat_n();
  if (i < 1) return -1;
  return ((idx_ % i) + i) % i;
}

// WRITING INTO items[] TAKES pubLock. The network publishes and the Continue
// Watching rebuild swap the block from different threads: an index checked
// against the old count could write past the end of a smaller new block. The
// ...Locked versions are for whoever already holds it.
static void pointEpisodeLocked(int idx_, int season, int episode2) {
  int e;
  idx_ = normalizeIndex(idx_);
  if (idx_ < 0 || !(season > 0 && episode2 > 0)) return;
  if (items[idx_].season != season || items[idx_].episode2 != episode2)
    items[idx_].nameEpisode[0] = 0;
  items[idx_].season = season;
  items[idx_].episode2  = episode2;
  changed();
  for (e = 0; e < cat_n_episodes(idx_); e++) {
    const CatEp *ep = cat_episode(idx_, e);
    if (ep && ep->season == season && ep->episode2 == episode2) {
      snprintf(items[idx_].nameEpisode, sizeof items[idx_].nameEpisode, "%s", ep->name_str);
      break;
    }
  }
}

void cat_point_episode(int idx_, int season, int episode2) {
  pthread_mutex_lock(&pubLock);
  pointEpisodeLocked(idx_, season, episode2);
  pthread_mutex_unlock(&pubLock);
}

static void applyProgressLocked(int idx_,double pos,double dur,int season,int episode) {
  idx_=normalizeIndex(idx_);if(idx_<0)return;
  ProgLog r={0};r.posSec=pos;r.durSec=dur;r.percent=-1;
  items[idx_].posSec=pos;items[idx_].durationSec=dur;
  items[idx_].progress=(int)(100*prog_fraction(&r));
  items[idx_].remainingMin=dur>pos?(int)((dur-pos)/60+.5):0;
  pointEpisodeLocked(idx_,season,episode);changed();
}

void cat_apply_progress(int idx_,double pos,double dur,int season,int episode) {
  pthread_mutex_lock(&pubLock);
  applyProgressLocked(idx_,pos,dur,season,episode);
  pthread_mutex_unlock(&pubLock);
}

// Reapplies what's in progress.c onto itens[]. Records come newest to oldest,
// and each title takes only the first that matches: on a series with several
// episodes recorded, the latest episode is what the row and "Resume" want to
// show.
static int applyRecordsLocked(const ProgLog *records,int total) {
  int applied=0;
  for(int j=0;j<n;j++) {
    // A Continue Watching card keeps what the watch service gave it, except a film that this
    // TV has watched since: its page said "47 min left" after the end (Ray Gunn, 2026-12-24).
    if(items[j].resumeManaged&&!strcmp(items[j].kind,"series"))continue;
    char id[64];prog_content_id(id,sizeof id,items[j].imdb,NULL,NULL);
    if(!*id)continue;
    int found=0;
    for(int i=0;i<total;i++) {
      if(strcmp(id,records[i].contentId))continue;
      found=1;
      if(items[j].resumedMs>records[i].lastWatchedMs)break;
      if(items[j].resumeManaged&&items[j].resumedMs==records[i].lastWatchedMs)break;
      applyProgressLocked(j,records[i].posSec,records[i].durSec,records[i].season,records[i].episode2);
      items[j].progress=(int)(100*prog_fraction(&records[i]));
      items[j].resumedMs=records[i].lastWatchedMs;applied++;
      break;
    }
    if(!found&&!items[j].resumeManaged&&items[j].resumedMs>0&&!items[j].resumeFollowing) {
      items[j].posSec=items[j].durationSec=0;items[j].progress=items[j].remainingMin=0;items[j].resumedMs=0;changed();
    }
  }
  return applied;
}
// The records are read BEFORE pubLock: that read may touch the disk.
static ProgLog *recordsOfDisk(int *total) {
  ProgLog *records=calloc(PROG_MAX,sizeof *records);
  *total=records?prog_read(records,PROG_MAX):0;
  return records;
}
static int applyProgressOfDisk(void) {
  int total,applied;
  ProgLog *records=recordsOfDisk(&total);
  if(!records)return 0;
  pthread_mutex_lock(&pubLock);
  applied=applyRecordsLocked(records,total);
  pthread_mutex_unlock(&pubLock);
  free(records);return applied;
}
void cat_reapply_progress(void) { applyProgressOfDisk(); }


// REMOVES THE ITEM FROM THE WINDOW OF THE ROW THAT HOLDS IT. Issue #22.
//
// cat_reset_progress, just below, erases what the caption draws — but the card
// STAYS in the row, now without a bar, until the next catalog rebuild. That's
// what the reporter described after the three-sources fix: "it really is
// removed, but only disappears when I close the app and open it again".
//
// HOW, without breaking the other rows: windows are disjoint and contiguous (see
// CatRow in catalog.h), so an item belongs to ONE row only. Shrinking `n` and
// shifting the rest WITHIN the window moves no index of another row — what's
// left is an orphan slot at the end that no row references. Compacting the item
// array, the obvious reflex, would do the
// opposite: it would change the `ini` of all following rows.
//
// ORDER OF THE TWO WRITES, and it matters because the drawing thread reads
// without a lock:
// `n` goes down FIRST. A reader in the middle sees the row one shorter with the
// old content — at worst one frame with a repeated card —, never an index
// outside the window. In the reverse order it would read the orphan slot.
//
// THE REVISION BUMPS HERE TOO (measured 22/09, tests/cwremover.sh). Home
// (syncRows) got a short counter guard in 1.4: with cat_revision, row_revision,
// col_revision and the number of rows equal it leaves without looking at
// windows. This function shrank `n` without bumping anything, so Home kept the
// OLD count: the removed card was covered by its neighbour and the last one
// showed twice (the orphan slot), and only the next republish fixed the row.
// Only when the row emptied — nRows_ changed — did Home see it at once. It's the
// same contract as cat_swap_resume, which does the same operation by block swap
// and always bumped.
//
// EPISODE RANGES MOVE ALONG with the items: epIni/epCount are per index, and
// shifting only the items left each title after the removed one with its
// neighbour's episodes on the detail page.
//
// Call with pubLock held. `r` is the row that holds `indice`.
static void removeDaWindow(int r, int idx_) {
  CatRow *f = &rows_[r];
  int howmany, orphan;
  f->n--;
  howmany = f->ini + f->n - idx_;
  orphan = f->ini + f->n;
  if (howmany > 0) {
    memmove(&items[idx_], &items[idx_ + 1], sizeof(CatItem) * (size_t)howmany);
    if (orphan < nTracks) {
      memmove(&epIni[idx_], &epIni[idx_ + 1], sizeof(int) * (size_t)howmany);
      memmove(&epCount[idx_], &epCount[idx_ + 1], sizeof(int) * (size_t)howmany);
    }
  }
  if (orphan < nTracks) epCount[orphan] = 0;
  // A row that emptied leaves the list, otherwise Home draws a title with
  // nothing under it. Same protocol: zero the count before touching the array.
  if (f->n < 1) {
    int k, total = nRows_;
    nRows_ = 0;
    for (k = r; k + 1 < total; k++) rows_[k] = rows_[k + 1];
    nRows_ = total - 1;
  }
  catRevision++; changed();
}

// Devolve 1 se achou e tirou.
int cat_remove_item_da_row(int idx_) {
  int r;
  if (idx_ < 0 || idx_ >= n) return 0;
  pthread_mutex_lock(&pubLock);
  for (r = 0; r < nRows_; r++) {
    CatRow *f = &rows_[r];
    char name_str[sizeof f->key2];
    if (idx_ < f->ini || idx_ >= f->ini + f->n) continue;
    // COPIES THE NAME FIRST, because the compaction in removeDaWindow
    // overwrites fils[r] with the next row — reading f->chave after it prints
    // the WRONG name. The test caught it: removing the three "resume" items,
    // the third line said "popular".
    snprintf(name_str, sizeof name_str, "%s", f->key2);
    removeDaWindow(r, idx_);
    printf("[cat] item %d removed from row \"%s\"\n", idx_, name_str);
    fflush(stdout);
    pthread_mutex_unlock(&pubLock);
    return 1;
  }
  pthread_mutex_unlock(&pubLock);
  return 0;
}

// WEAK for the same reason as tend_register at the top: the light tests compile
// catalog.c without progress.c. In the app progress.c defines the real one.
__attribute__((weak)) int prog_removed_wins(const char *imdb, long long instantMs) {
  (void)imdb; (void)instantMs; return 0;
}

static int rowResume(void) {
  int r;
  for (r = 0; r < nRows_; r++) if (!strcmp(rows_[r].key2, "continue_watching")) return r;
  return -1;
}

// Removes from the "Continue watching" window the items for which `quer`
// answers 1. End to start, so the next index doesn't move under the loop.
// pubLock held. Returns how many left.
static int pruneResume(int (*wants)(const CatItem *, const void *), const void *u) {
  int r = rowResume(), i, taken_out = 0;
  if (r < 0) return 0;
  for (i = rows_[r].ini + rows_[r].n - 1; r >= 0 && i >= rows_[r].ini; i--) {
    if (!wants(&items[i], u)) continue;
    { int was = nRows_;
      removeDaWindow(r, i);
      taken_out++;
      if (nRows_ != was) break; }   // emptied: the row no longer exists
  }
  return taken_out;
}

static int sameWorkThat(const CatItem *c, const void *u) {
  char a[32], b[32];
  id_base(c->imdb, a, sizeof a);
  id_base((const char *)u, b, sizeof b);
  return a[0] && !strcmp(a, b);
}

// Removal beats the item: see prog_removed_wins. resumedMs is Trakt/Simkl's
// paused_at or the account's lastWatched; 0 loses, and the function itself
// checks the local record for the "watched again here" case.
static int removedWins(const CatItem *c, const void *u) {
  (void)u;
  return c->imdb[0] && prog_removed_wins(c->imdb, c->resumedMs);
}

// "REMOVE FROM CONTINUE WATCHING", AT ONCE AND BY IDENTITY.
//
// By imdb, not by the index the modal kept: the desc_redo_resume thread swaps
// the block (cat_swap_resume) at any moment, and an index from before the swap
// would remove ANOTHER title. Under pubLock the lookup and the removal see the
// same block. Removes ALL cards of the same work in the window — different
// episodes of the same series are one card to the viewer.
int cat_remove_resume(const char *imdb) {
  int k;
  if (!imdb || !imdb[0]) return 0;
  pthread_mutex_lock(&pubLock);
  k = pruneResume(sameWorkThat, imdb);
  pthread_mutex_unlock(&pubLock);
  printf("[cat] %s removed from Continue watching: %d card(s)\n", imdb, k);
  fflush(stdout);
  return k;
}

void cat_reset_progress(int idx_) {
  pthread_mutex_lock(&pubLock);
  if (idx_ < 0 || idx_ >= n) { pthread_mutex_unlock(&pubLock); return; }
  // The four fields Home reads to decide whether the card goes into "Continue
  // watching" and what to write in its caption. Clearing only `progresso` would
  // leave the "S1, E8 · 16 min" line drawn over a card with no bar.
  items[idx_].progress   = 0;
  items[idx_].remainingMin = 0;
  items[idx_].season   = 0;
  items[idx_].episode2    = 0;
  changed();
  pthread_mutex_unlock(&pubLock);
}

void cat_save_progress(int idx_, double posSec, double durSec) {
  cat_save_progress_ep(idx_,posSec,durSec,0,0);
}

void cat_save_progress_ep(int idx_,double pos,double dur,int season,int episode) {
  ProgLog r={0};r.percent=-1;
  pthread_mutex_lock(&pubLock);
  idx_=normalizeIndex(idx_);
  if(idx_<0){pthread_mutex_unlock(&pubLock);return;}
  const CatItem *item=&items[idx_];
  prog_content_id(r.contentId,sizeof r.contentId,item->imdb,NULL,NULL);
  snprintf(r.kind,sizeof r.kind,"%s",item->kind);
  /* Source coordinates are mapped back to this card, for every season card. */
  if(item->imdbSource[0] && item->seasonSource>0 && season==item->seasonSource)season=1;
  r.season=season;r.episode2=episode;r.posSec=pos;r.durSec=dur;
  snprintf(r.title_text,sizeof r.title_text,"%s",item->title_text);
  snprintf(r.nameEpisode,sizeof r.nameEpisode,"%s",item->nameEpisode);
  snprintf(r.poster,sizeof r.poster,"%s",item->poster);snprintf(r.backdrop,sizeof r.backdrop,"%s",item->backdrop);
  snprintf(r.logo,sizeof r.logo,"%s",item->logo);
  pthread_mutex_unlock(&pubLock);
  if(prog_write_log_local(&r))cat_apply_progress(idx_,pos,dur,season,episode);
}

unsigned cat_revision(void) { return catRevision; }
unsigned cat_revision_items(void) { return __atomic_load_n(&catChanges, __ATOMIC_ACQUIRE); }

int cat_n_episodes(int indexItem) {
  int m = cat_n();
  if (m < 1) return 0;
  indexItem = ((indexItem % m) + m) % m;
  return epCount[indexItem];
}

const CatEp *cat_episode(int indexItem, int i) {
  int m = cat_n();
  int at;
  if (m < 1) return NULL;
  indexItem = ((indexItem % m) + m) % m;
  if (i < 0 || i >= epCount[indexItem]) return NULL;
  // Read without the lock: a range changed in between can mix the old count
  // with the new start.
  at = epIni[indexItem] + i;
  return at < CAT_EP_MAX ? &eps[at] : NULL;
}

int cat_n_rows(void) { return nRows_; }
const CatRow *cat_row(int r) {
  return (r >= 0 && r < nRows_) ? &rows_[r] : NULL;
}

int cat_copy_row(const char *key2, CatItem *out2, int max,
                       CatRow *meta) {
  int r, count;
  if (!key2 || !*key2 || !out2 || max < 1) return 0;
  pthread_mutex_lock(&pubLock);
  for (r = 0; r < nRows_; r++) {
    CatRow *f = &rows_[r];
    if (strcmp(f->key2, key2) || f->n < 1) continue;
    count = f->n < max ? f->n : max;
    if (f->ini < 0 || f->ini + count > n || !items) break;
    memcpy(out2, items + f->ini, sizeof(CatItem) * (size_t)count);
    if (meta) *meta = *f;
    pthread_mutex_unlock(&pubLock);
    return count;
  }
  pthread_mutex_unlock(&pubLock);
  return 0;
}

// APPENDS a title to the end of the catalog and returns its index.
//
// Exists for titles that came from OUTSIDE: a credit in an actor's filmography
// or a "More like this" item the owner's catalog doesn't have. Without this the
// item stayed greyed out and didn't open, which made the filmography
// decorative.
//
// Uses the SAME block swap as cat_set_all, for the same reason (a reader on the
// drawing thread inside the old block), with two differences:
// - appends at the END, so the rows' (ini,n) windows stay
// valid and don't need to be dropped;
// - `n` is NOT zeroed: raising the count after the new block is already
// published is safe, and zeroing would make Home flicker on every title opened.
void cat_set_in_list(int i, int inList) {
  pthread_mutex_lock(&pubLock);
  // ONLY BUMPS THE REVISION IF SOMETHING REALLY CHANGED: the reconcilers
  // (saved.c, account_lib.c) re-mark what was already marked, and a revision
  // bumping without change would make the Saved panel rebuild for nothing.
  if (items && i >= 0 && i < n && items[i].inList != (inList ? 1 : 0)) {
    items[i].inList = inList ? 1 : 0;
    changed();
  }
  pthread_mutex_unlock(&pubLock);
}

// THE SAME TITLE LIVES IN SEVERAL ROWS, each with its own copy of the CatItem
// (Trakt watchlist, "Trending", a collection). Marking only the held card's
// copy left the others saying the opposite: saving from Trending didn't light
// up the watchlist one, and removing from Trending left the watchlist copy
// marked — the next menu offered "Remove" again for something already removed.
int cat_set_in_list_imdb(const char *imdb, int inList) {
  int i, k = 0;
  if (!imdb || !imdb[0]) return 0;
  pthread_mutex_lock(&pubLock);
  for (i = 0; items && i < n; i++)
    if (!strcmp(items[i].imdb, imdb)) {
      if (items[i].inList != (inList ? 1 : 0)) { items[i].inList = inList ? 1 : 0; changed(); }
      k++;
    }
  pthread_mutex_unlock(&pubLock);
  return k;
}
int cat_imdb_in_list(const char *imdb) {
  int i, yes = 0;
  if (!imdb || !imdb[0]) return 0;
  pthread_mutex_lock(&pubLock);
  for (i = 0; items && i < n && !yes; i++)
    if (items[i].inList && !strcmp(items[i].imdb, imdb)) yes = 1;
  pthread_mutex_unlock(&pubLock);
  return yes;
}

// Updates an item mirror only when the index still belongs to the currently
// published block. The modal may get the worker's answer after discovery
// swapped the catalog; then ignoring is safe, writing through an old index
// could change another title.
void cat_update_item(int i, const CatItem *item) {
  if (!item) return;
  pthread_mutex_lock(&pubLock);
  if (items && i >= 0 && i < n) { items[i] = *item; changed(); }
  pthread_mutex_unlock(&pubLock);
}

// Appends N AT ONCE. cat_append copies the whole catalog on every call, and
// search called it PER RESULT: with 300 titles in the library that's ~2.3 MB
// per copy, times 40 results, on the DRAWING thread, on every key. That was the
// freeze that showed up as "search stutters when I type".
//
// A single block swap, following the same order as cat_set: zero `n` before
// swapping the pointer (drawing sees an empty catalog for a frame instead of
// reading freed memory) and don't free the old block here — a reader may be
// inside it; it dies in cat_frame, after the current frame.
int cat_append_batch(const CatItem *v, int count, int *outIdx) {
  CatItem *new_one;
  int newN, k;
  if (!v || count < 1) return 0;
  // The size is worked out UNDER the lock: a publish between the malloc and the
  // copy could leave a larger catalog than the new block has room for.
  pthread_mutex_lock(&pubLock);
  if (n + count > CAT_MAX) count = CAT_MAX - n;
  if (n < 1 || count < 1) { pthread_mutex_unlock(&pubLock); return 0; }
  newN = n + count;
  new_one = malloc(sizeof(CatItem) * (size_t)newN);
  if (!new_one) { pthread_mutex_unlock(&pubLock); return 0; }
  memcpy(new_one, items, sizeof(CatItem) * (size_t)n);
  memcpy(&new_one[n], v, sizeof(CatItem) * (size_t)count);
  { int k; for (k = 0; k < count; k++) {
      if (v[k].poster[0])   art_fallback_register(v[k].poster,   v[k].imdb, 1);
      if (v[k].backdrop[0]) art_fallback_register(v[k].backdrop, v[k].imdb, 0); } }
  if (outIdx) for (k = 0; k < count; k++) outIdx[k] = n + k;
  retire(items);
  __atomic_store_n(&items, new_one, __ATOMIC_RELEASE);
  nAllocated = newN;
  __atomic_store_n(&n, newN, __ATOMIC_RELEASE);
  ensureTracks(nAllocated);
  changed();
  pthread_mutex_unlock(&pubLock);
  return count;
}

// See catalog.h. Same block swap as cat_append_batch (appends at the END,
// windows stay valid, `n` isn't zeroed), done entirely under pubLock:
// the caller is the discovery thread, and the "Continue watching" one may be
// swapping the block at the same time.
int cat_merge_lists(const CatItem *v, int count) {
  CatItem *new_one;
  int m, k, i, marked = 0, new_ones = 0;
  if (!v || count < 1) return 0;
  pthread_mutex_lock(&pubLock);
  // NOTHING CHANGES, NOTHING IS COPIED. It's the common case of the quiet pass
  // (the same list as five minutes ago): each block swap copies the whole
  // catalog, and CatItem is over 15 KB.
  { int missing = 0;
    for (k = 0; k < count && !missing; k++) {
      int found = 0;
      if (!v[k].imdb[0]) continue;
      for (i = 0; i < n && !found; i++)
        if (!strcmp(items[i].imdb, v[k].imdb) &&
            (!v[k].inList || items[i].inList) &&
            (!v[k].inCollection || items[i].inCollection)) found = 1;
      if (!found) missing = 1;
    }
    if (!missing) { pthread_mutex_unlock(&pubLock); return 0; } }
  new_one = malloc(sizeof(CatItem) * (size_t)(n + count > 0 ? n + count : 1));
  if (!new_one) { pthread_mutex_unlock(&pubLock); return 0; }
  if (n > 0) memcpy(new_one, items, sizeof(CatItem) * (size_t)n);
  m = n;
  for (k = 0; k < count; k++) {
    int found = 0;
    if (!v[k].imdb[0]) continue;
    for (i = 0; i < m; i++) {
      if (strcmp(new_one[i].imdb, v[k].imdb)) continue;
      if (v[k].inList)   new_one[i].inList = 1;
      if (v[k].inCollection) new_one[i].inCollection = 1;
      found = 1;
    }
    if (found) { marked++; continue; }
    if (m >= CAT_MAX) continue;
    new_one[m] = v[k];
    if (v[k].poster[0])   art_fallback_register(v[k].poster,   v[k].imdb, 1);
    if (v[k].backdrop[0]) art_fallback_register(v[k].backdrop, v[k].imdb, 0);
    m++; new_ones++;
  }
  retire(items);
  __atomic_store_n(&items, new_one, __ATOMIC_RELEASE);
  nAllocated = m;
  __atomic_store_n(&n, m, __ATOMIC_RELEASE);
  ensureTracks(nAllocated);
  changed();
  pthread_mutex_unlock(&pubLock);
  printf("[cat] Trakt lists on screen: %d marked, %d new\n", marked, new_ones);
  fflush(stdout);
  return new_ones;
}

int cat_append(const CatItem *item) {
  CatItem *new_one;
  ProgLog last;
  char key2[96];
  int newN, fresh = 0;
  if (!item) return -1;
  // A FILM'S PAGE KEEPS A COPY of the card it was opened from, and that copy is as old as the
  // page: what this TV has watched since comes from the disk.
  if (item->imdb[0] && !strcmp(item->kind, "movie")) {
    prog_key(key2, sizeof key2, item->imdb, 0, 0);
    fresh = prog_by_key(key2, &last) && last.lastWatchedMs > item->resumedMs;
  }
  // Sized under the lock: see cat_append_batch.
  pthread_mutex_lock(&pubLock);
  if (n < 1 || n >= CAT_MAX) { pthread_mutex_unlock(&pubLock); return -1; }
  newN = n + 1;
  new_one = malloc(sizeof(CatItem) * (size_t)newN);
  if (!new_one) { pthread_mutex_unlock(&pubLock); return -1; }
  memcpy(new_one, items, sizeof(CatItem) * (size_t)n);
  memcpy(&new_one[n], item, sizeof(CatItem));
  retire(items);
  __atomic_store_n(&items, new_one, __ATOMIC_RELEASE);
  nAllocated = newN;
  __atomic_store_n(&n, newN, __ATOMIC_RELEASE);
  ensureTracks(nAllocated);
  if (fresh) {
    applyProgressLocked(newN - 1, last.posSec, last.durSec, 0, 0);
    new_one[newN - 1].progress = (int)(100 * prog_fraction(&last));
    new_one[newN - 1].resumedMs = last.lastWatchedMs;
  }
  changed();
  if (new_one[newN - 1].poster[0]) art_fallback_register(new_one[newN - 1].poster, new_one[newN - 1].imdb, 1);
  if (new_one[newN - 1].backdrop[0]) art_fallback_register(new_one[newN - 1].backdrop, new_one[newN - 1].imdb, 0);
  pthread_mutex_unlock(&pubLock);
  return newN - 1;
}

void cat_set(const CatItem *list, int count) {
  cat_set_all(list, count, NULL, 0);
}

void cat_republish_rows(const CatRow *newRows, int nNew) {
  int k, q, v = 0;
  if (!newRows || nNew < 1 || n < 1) return;
  q = nNew > CAT_ROW_MAX ? CAT_ROW_MAX : nNew;
  lockBetweenFrames();
  // THE PUBLISHED WINDOW WINS OVER THE BUILT ONE, for the same key. The caller
  // (desc_rebuild_rows) republishes the snapshot of the last full build, and it
  // doesn't know what changed since WITHOUT NETWORK: a card removed from
  // "Continue watching" (cat_remove_resume) or a row rebuild (cat_swap_resume,
  // which slides the following `ini`s). Without this the next sync that
  // rebuilds rows gave n=3 back to a window that was already n=2 — the card
  // "came back" as the first item of the row below.
  { static CatRow adjust[CAT_ROW_MAX];
    int r;
    for (k = 0; k < q; k++) {
      adjust[k] = newRows[k];
      for (r = 0; r < nRows_; r++)
        if (!strcmp(rows_[r].key2, adjust[k].key2)) {
          adjust[k].ini = rows_[r].ini; adjust[k].n = rows_[r].n; break;
        }
      // A key that left the published list because it EMPTIED (the last
      // "Continue watching" card removed) doesn't come back with the old
      // window.
      if (r == nRows_ && !strcmp(adjust[k].key2, "continue_watching")) adjust[k].n = 0;
    }
    // And one BORN after the build (cat_swap_resume creates the row when the
    // first title goes into progress) doesn't vanish: it goes in front, where
    // build() and cat_swap_resume put it.
    { int cw = rowResume(), has = 0;
      for (k = 0; k < q; k++) if (!strcmp(adjust[k].key2, "continue_watching")) has = 1;
      if (cw >= 0 && !has && q < CAT_ROW_MAX) {
        memmove(adjust + 1, adjust, sizeof *adjust * (size_t)q);
        adjust[0] = rows_[cw];
        q++;
      } }
    newRows = adjust; }
  // SAME AS WHAT'S THERE: don't touch. The no-network rebuild runs on every
  // sync and every row setting; when the result is the same set in the same
  // order, zeroing and rewriting the rows makes Home rebuild for nothing.
  if (q == nRows_) {
    int same = 1;
    for (k = 0; k < q && same; k++)
      if (strcmp(newRows[k].key2, rows_[k].key2) ||
          strcmp(newRows[k].base, rows_[k].base) ||
          strcmp(newRows[k].catId, rows_[k].catId) ||
          newRows[k].ini != rows_[k].ini || newRows[k].n != rows_[k].n ||
          newRows[k].state != rows_[k].state) same = 0;
    if (same) { pthread_mutex_unlock(&pubLock); return; }
  }
  nRows_ = 0;                 // see the note in catalog.h: zero before touching
  for (k = 0; k < q; k++) {
    CatRow f = newRows[k];
    if (f.ini < 0 || f.ini > n || (f.n < 1 && !f.state)) continue;
    if (f.ini + f.n > n) f.n = n - f.ini;
    rows_[v++] = f;
  }
  nRows_ = v;
  // BUMPS THE REVISION whenever the rows changed. cat_set_all and
  // cat_swap_resume already do this; without it here, cat_republish_rows (used
  // by desc_rebuild_rows on no-network order/collection/limit changes) swapped
  // fils[] without telling anyone — and Home only noticed on discovery's next
  // publish. Now cat_revision() is a correct guard of the row state, used by
  // syncRows in home.c.
  catRevision++; changed();
  pthread_mutex_unlock(&pubLock);
}

void cat_set_all(const CatItem *list, int count,
                      const CatRow *newRows, int nNew) {
  if (count < 0 || count > CAT_MAX || (count > 0 && !list)) return;
  // BLOCK SWAP, no in-place realloc.
  //
  // cat_set runs on the discovery thread while drawing reads itens[] on the
  // main thread. With realloc, the old block is FREED and drawing reads dead
  // memory — that's how the app started dying in home_draw as soon as the
  // catalog grew from 40 to 303. While it was a static array the address never
  // changed and the problem didn't exist.
  //
  // The order of the three lines below is what makes this safe without a lock:
  // zeroing `n` first makes drawing treat the catalog as empty for a frame
  // (draws nothing), and only then do the pointer and count go up. The old
  // block is NOT freed here: a reader may be inside it right now. It dies in
  // cat_frame, when the current frame ends (see aposentar, at the top).
  {
    int newN = count > CAT_MAX ? CAT_MAX : count;
    CatItem *new_one = malloc(sizeof(CatItem) * (size_t)(newN > 0 ? newN : 1));
    if (!new_one) return;
    if (newN > 0) memcpy(new_one, list, sizeof(CatItem) * (size_t)newN);
    // Art from an addon host -> imdb, for the art fallback (#67).
    { int k; for (k = 0; k < newN; k++) {
        if (new_one[k].poster[0])   art_fallback_register(new_one[k].poster,   new_one[k].imdb, 1);
        if (new_one[k].backdrop[0]) art_fallback_register(new_one[k].backdrop, new_one[k].imdb, 0); } }
    // Rows drop TOGETHER with `n`. They're (ini,n) windows into the item array;
    // leaving the old ones standing for a frame while the array swaps makes
    // drawing read out of range.
    int nRecords;
    ProgLog *records = recordsOfDisk(&nRecords);
    lockBetweenFrames();
    __atomic_store_n(&n, 0, __ATOMIC_RELEASE);
    nRows_ = 0;
    retire(items);
    __atomic_store_n(&items, new_one, __ATOMIC_RELEASE);
    nAllocated = newN;
    // The previous catalog's episodes aren't valid for the new one: the indexes
    // changed.
    resetTracks(newN);
    __atomic_store_n(&n, newN, __ATOMIC_RELEASE);
    if (newRows && nNew > 0) {
      int k, q = nNew > CAT_ROW_MAX ? CAT_ROW_MAX : nNew;
      int v = 0;
      for (k = 0; k < q; k++) {
        CatRow f = newRows[k];
        // Cuts the window to what's really left. A catalog that answered fewer
        // items than expected would leave the row pointing at its neighbour.
        if (f.ini < 0 || f.ini > n || (f.n < 1 && !f.state)) continue;
        if (f.ini + f.n > n) f.n = n - f.ini;
        rows_[v++] = f;
      }
      nRows_ = v;
    }
    // THE FULL CYCLE DOESN'T BRING IT BACK EITHER. build() calls
    // montarContinuar at the start and publishes here tens of seconds later
    // (the manifests): a removal made in between would slip through. See the
    // same pruning in cat_swap_resume.
    pruneResume(removedWins, NULL);
    // Already with its progress bars: without this the first frame of the new
    // catalog had none.
    if (records) applyRecordsLocked(records, nRecords);
    catRevision++; changed();
    pthread_mutex_unlock(&pubLock);
    free(records);
  }
  // Progress is by imdb and lives in progress.c, so it survives the swap — but
  // must be reapplied, because the new items were born zeroed. This is where an
  // account line that didn't match anything before starts matching, when its
  // title enters the catalog.
  applyProgressOfDisk();
}

// SWAPS ONLY THE "CONTINUE WATCHING" WINDOW (issue #38).
//
// The row was only rebuilt inside build(), in discovery's full cycle. Outside
// it, nothing recomposed it: leaving the player updated the item's progress in
// place (cat_save_progress_ep), but a title that STARTED progress didn't show
// in the row and one that FINISHED didn't leave it until the next cycle — the
// report's "doesn't update or takes long". Account progress, which arrives via
// sync outside any cycle, fell into the same gap.
//
// The surgery is a block swap like cat_set_all's: the row window is always at
// ini=0 (both publish points put it there), so the new array is [new
// items][rest of the library from the end of the old window]. Following rows
// move `delta` positions in `ini` — windows are disjoint, so no other changes
// content. An emptied row leaves the list; a row that didn't exist goes in at
// position 0, where build() would put it.
//
// Runs under pubLock: discovery may be swapping the catalog at this very
// moment, and two simultaneous swaps would free the same block twice.
void cat_swap_resume(const CatItem *list, int count) {
  CatRow fresh_ones[CAT_ROW_MAX];
  CatItem *new_one;
  int r, cw = -1, cwIni = 0, cwN = 0, delta, newN, nv = 0;
  if (count < 0) count = 0;
  int nRecords;
  ProgLog *records = recordsOfDisk(&nRecords);
  lockBetweenFrames();
  for (r = 0; r < nRows_; r++)
    if (!strcmp(rows_[r].key2, "continue_watching")) {
      cw = r; cwIni = rows_[r].ini; cwN = rows_[r].n; break;
    }
  delta = count - cwN;
  newN = n + delta;
  if (newN > CAT_MAX) { count -= newN - CAT_MAX; delta = count - cwN; newN = CAT_MAX; }
  if (newN < 0) { pthread_mutex_unlock(&pubLock); free(records); return; }
  new_one = malloc(sizeof(CatItem) * (size_t)(newN > 0 ? newN : 1));
  if (!new_one) { pthread_mutex_unlock(&pubLock); free(records); return; }
  if (cwIni) memcpy(new_one, items, sizeof(CatItem) * (size_t)cwIni);
  if (count) memcpy(new_one + cwIni, list, sizeof(CatItem) * (size_t)count);
  if (n - cwIni - cwN > 0)
    memcpy(new_one + cwIni + count, items + cwIni + cwN,
           sizeof(CatItem) * (size_t)(n - cwIni - cwN));
  for (r = 0; r < nRows_; r++) {
    CatRow f = rows_[r];
    if (r == cw) { f.n = count; }
    else if (f.ini >= cwIni + cwN) f.ini += delta;
    if (f.n < 1 && !f.state) continue;
    fresh_ones[nv++] = f;
  }
  if (cw < 0 && count > 0 && nv < CAT_ROW_MAX) {
    memmove(fresh_ones + 1, fresh_ones, sizeof *fresh_ones * (size_t)nv);
    memset(&fresh_ones[0], 0, sizeof fresh_ones[0]);
    snprintf(fresh_ones[0].key2,  sizeof fresh_ones[0].key2,  "continue_watching");
    snprintf(fresh_ones[0].title_text, sizeof fresh_ones[0].title_text, "Continue Watching");
    snprintf(fresh_ones[0].kind,   sizeof fresh_ones[0].kind,   "movie");
    fresh_ones[0].ini = 0; fresh_ones[0].n = count;
    nv++;
  }
  __atomic_store_n(&n, 0, __ATOMIC_RELEASE);
  nRows_ = 0;
  retire(items);
  __atomic_store_n(&items, new_one, __ATOMIC_RELEASE);
  nAllocated = newN;
  // Indexes moved: no episode range is valid for the new item.
  resetTracks(newN);
  __atomic_store_n(&n, newN, __ATOMIC_RELEASE);
  memcpy(rows_, fresh_ones, sizeof *fresh_ones * (size_t)nv);
  nRows_ = nv;
  // THE REBUILD DOESN'T BRING BACK WHAT WAS REMOVED. montarContinuar already
  // filters, but a thread that built BEFORE the removal and publishes AFTER it
  // would let the old item through; under the same lock as cat_remove_resume,
  // either the removal already marked it (and the pruning catches it here) or
  // it comes after (and removes by imdb).
  { int pruned = pruneResume(removedWins, NULL);
    count -= pruned; }
  if (records) applyRecordsLocked(records, nRecords);
  catRevision++; changed();
  pthread_mutex_unlock(&pubLock);
  free(records);
  applyProgressOfDisk();
  printf("[cat] continue watching rebuilt: %d item(s)\n", count);
  fflush(stdout);
}

void cat_set_episodes(int indexItem, const CatEp *list, int count) {
  int m;
  if (!list || count < 1) return;
  if (count > CAT_EP_MAX) count = CAT_EP_MAX;
  pthread_mutex_lock(&pubLock);
  m = n;
  if (m < 1) { pthread_mutex_unlock(&pubLock); return; }
  indexItem = ((indexItem % m) + m) % m;
  // Appends at the end of the shared array. Switching seasons several times
  // accumulates, but the CAT_EP_MAX ceiling holds and compacting doesn't pay
  // off.
  if (nEps + count > CAT_EP_MAX) {
    nEps = 0;
    // Invalidate the indexes before reusing the storage: otherwise another
    // series starts showing the episodes of the work just loaded.
    memset(epCount, 0, sizeof epCount);
    memset(epIni, 0, sizeof epIni);
  }
  memcpy(&eps[nEps], list, sizeof(CatEp) * (size_t)count);
  epIni[indexItem] = nEps;
  epCount[indexItem] = count;
  nEps += count;
  pthread_mutex_unlock(&pubLock);
}

// An item's genres, as a list of pieces separated by " · ". The first field is
// always "Filme"/"Programa de TV" and doesn't count as a genre.
static int sharesGenre(const CatItem *a, const CatItem *b) {
  const char *p = a->genre_name;
  int first = 1;
  while (p && *p) {
    const char *sep = strstr(p, "\xc2\xb7");
    char term[64];
    size_t n;
    if (!sep) break;
    p = sep + 2;
    while (*p == ' ') p++;
    sep = strstr(p, "\xc2\xb7");
    n = sep ? (size_t)(sep - p) : strlen(p);
    while (n && (p[n - 1] == ' ')) n--;
    if (n && n < sizeof term) {
      memcpy(term, p, n);
      term[n] = 0;
      if (strstr(b->genre_name, term)) return 1;
    }
    first = 0;
    if (!sep) break;
  }
  (void)first;
  return 0;
}

int cat_similar(int idx_, int *out2, int max) {
  int m = cat_n(), i, k = 0;
  const CatItem *base;
  if (m < 1 || !out2 || max < 1) return 0;
  idx_ = ((idx_ % m) + m) % m;
  base = &items[idx_];
  for (i = 0; i < m && k < max; i++) {
    if (i == idx_) continue;
    if (base->kind[0] && items[i].kind[0] && strcmp(base->kind, items[i].kind)) continue;
    if (!sharesGenre(base, &items[i])) continue;
    out2[k++] = i;
  }
  // With no genre in common the row would be empty; then it's better to show
  // neighbours of the same type than to drop the section.
  for (i = 0; i < m && k < max; i++) {
    int j, already = 0;
    if (i == idx_) continue;
    for (j = 0; j < k; j++) if (out2[j] == i) { already = 1; break; }
    if (already) continue;
    if (base->kind[0] && items[i].kind[0] && strcmp(base->kind, items[i].kind)) continue;
    out2[k++] = i;
  }
  // Nota alta primeiro.
  { int a, b, t;
    for (a = 0; a < k; a++)
      for (b = a + 1; b < k; b++)
        if (items[out2[b]].rating > items[out2[a]].rating) {
          t = out2[a]; out2[a] = out2[b]; out2[b] = t;
        } }
  return k;
}
