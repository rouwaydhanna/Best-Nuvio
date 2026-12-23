#include "rows.h"
#include "data.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

// One row of the local choice. The ORDER of the vector IS the order of the home: there is no
// position field because an order number saved next to the index always ends up
// disagreeing with it — it is what the modern format of the account blob had to
// solve with a sort, and here it is enough to move the element.
typedef struct {
  char key2[ROW_KEY];
  char title_text[ROW_TITLE];
  int  hidden;
  int  kind;    // RowKind
  int  size;     // RowSize
  // QUEUED BY CHOICE. Only what was ADDED with the home full stays on
  // beyond the limit; everything else that exceeds the limit becomes "off" when the
  // sheet opens (row_normalize). Without this mark there is no way to tell "the
  // person asked and is waiting for a slot" from "left over from the old file" or from
  // "the addon declared today and came in at the end, on". It goes to the file as the
  // fifth number, BEFORE the title; the reader accepts the line without it.
  int  queue;
  // Explicit activation on this TV beats hiding that comes from the account. A separate
  // field avoids treating every new catalog as the person's choice.
  int  onLocal;
  // MEMORY ONLY — they do not go into the file. See the header of row_register in
  // rows.h: the saved format has the title at the end of the line and adding
  // fields would make the file of whoever already uses the app be discarded entirely.
  char addon[48];      // name of the addon that declares the catalog; "" unknown
  char content[8];    // "movie" | "series" | ""
  int  items;          // titles the row has now; -1 unknown
  int  view;          // registered this session (discovery or home)
  int  inHome;         // was in the last list the home built
  int  ofDisk;        // came from the file: the profile has seen this row before
} Line;

static Line lines[ROW_MAX];
static int   nLines;
static int   limit = ROW_LIMIT_DEFAULT;
// PROFILE THAT OWNS THIS CHOICE. Until now fileirasui.txt was ONE per device:
// whoever switched profile on the "Quem esta assistindo?" (Who's watching?) screen inherited the home the
// other one arranged. Now each profile has its own (fileirasui-p<N>.txt); 0 is the
// old name, which stays valid for whoever never chose a profile and serves as the
// SEED for PROFILE 1's first file only (see carregar) — nobody loses
// the order they already had on the day the separation came in, and nobody inherits profile 1's.
static int   profile;
static const char *fileOfProfile(void) {
  static char name_str[48];
  if (profile <= 0) return "fileirasui.txt";
  snprintf(name_str, sizeof name_str, "fileirasui-p%d.txt", profile);
  return name_str;
}
static int   orderLocal;      // 1 = a pessoa MOVEU algo; ver row_has_order
static int   loaded;
static int   logDirty;   // ver row_write_log
// SOURCE OF THE FEATURED TITLE. "" = automatic (the first titles of the catalog, which is
// what the home has always done), "*" = random pick from the catalog, anything else = the
// key of the row that feeds the featured title.
//
// It lives here and not in ajustes.txt because the value IS A ROW KEY: whoever
// knows if it still exists, whoever renames it and whoever prunes it when the addon leaves the
// account is this file. In ajustes.txt it would be loose text that nobody
// revisits.
static char  heroSource[ROW_KEY];
static unsigned revision;
// Reading happens on the DISCOVERY thread (montar) and writing on the drawing
// thread (Settings screen). They are the only two, and the critical section is a scan
// of 64 strings — simple mutex, no lock-free reading: a list being
// reordered in the middle of a scan would return the same row twice.
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

// Labels in Portuguese. They go through i18n in text.c like every on-screen text; the
// en pairs are in lang_tab.h.
static const char *KIND_ROT[ROW_KIND_N] = {
  "Automatic", "Portrait poster", "Wide feature", "Collection", "Service", "Top 10",
  "4:3 spotlight"
};
static const char *SIZE_ROT[ROW_SIZE_N] = { "Compact", "Default", "Large" };
// 0.85 and 1.2 and not 0.5 and 2.0: the web card measures 212x322 and the row's step
// was sized for it. A factor larger than ~1.2 makes the lying-down row
// take more than the useful half of the screen and the one below fall out of the crop.
static const float SIZE_ESC[ROW_SIZE_N] = { 0.85f, 1.0f, 1.2f };

const char *row_kind_label(int t) {
  return (t >= 0 && t < ROW_KIND_N) ? KIND_ROT[t] : KIND_ROT[ROW_KIND_AUTO];
}
const char *row_size_label(int t) {
  return (t >= 0 && t < ROW_SIZE_N) ? SIZE_ROT[t] : SIZE_ROT[ROW_SIZE_DEFAULT];
}
float row_size_scale(int t) {
  return (t >= 0 && t < ROW_SIZE_N) ? SIZE_ESC[t] : 1.0f;
}

// ------------------------------------------------------------------ origem

// THE KEY ALREADY SAYS WHERE THE ROW CAME FROM; this function only reads what is there.
//
// The current synthetic keys do not exist in any addon:
// "continue_watching" is the resume row and "last_session" is the post-player's
// "Retomar agora" (Resume now). "social_activity" stays recognized for legacy data. The prefix
// `collection_` is what col_key_group builds, and is the same one the account uses in the
// catalog order (see collections.h). Everything else is homeCatalogKey —
// <addonId>_<type>_<catalogId> — and therefore an addon catalog.
//
// THERE IS NO "TRAKT LIST" ORIGIN, and the absence was checked: the Trakt watchlist and
// collection enter as catalog ITEMS (discovery.c, trakt_list),
// never as a row. Inventing a badge for an origin the home does not produce
// would be a lie on screen.
int row_origin_of(const char *key2) {
  if (!key2 || !key2[0]) return ROW_ORIGIN_APP;
  if (!strcmp(key2, "continue_watching") ||
      !strcmp(key2, "social_activity") ||
      !strcmp(key2, "last_session") ||
      !strcmp(key2, ROW_SCHEDULE_KEY)) return ROW_ORIGIN_APP;
  if (!strncmp(key2, "collection_", 11)) return ROW_ORIGIN_COLLECTION;
  return ROW_ORIGIN_CATALOG;
}

// SHORT labels: the badge is read at a glance, from 3 m, next to the row's name.
// The full sentence lives in row_origin_help and goes to the help area.
static const char *ORIGIN_ROT[ROW_ORIGIN_N] = { "From the app", "Collection", "Catalog" };
// REAL icons (SVG rasterized in art/icones), never a hand-drawn shape in the
// shader — see the note on gfx_icon in gfx.h. Only the Settings rows sheet
// uses this badge, so it is from the same Lucide (aj_*, tools/lucide-icons.sh) as
// the rest of the Settings: a filled "menu_home" next to the thin stroke of the
// featured-title row read as two apps on the same screen.
static const char *ORIGIN_ICON[ROW_ORIGIN_N] = {
  "aj_house",      // row built by the app itself
  "aj_folders",    // collection group (a folder of shortcuts)
  "aj_puzzle"      // addon catalog (the jigsaw-puzzle piece)
};
static const char *ORIGIN_HELP[ROW_ORIGIN_N] = {
  "A row the app builds itself from what you have watched or saved. It comes from no add-on.",
  "A collection group: a folder of catalog shortcuts, built in your account.",
  "A catalog from an add-on. Each of these rows is one network request when the Home screen builds."
};

const char *row_origin_label(int o) {
  return (o >= 0 && o < ROW_ORIGIN_N) ? ORIGIN_ROT[o] : ORIGIN_ROT[ROW_ORIGIN_APP];
}
const char *row_origin_icon(int o) {
  return (o >= 0 && o < ROW_ORIGIN_N) ? ORIGIN_ICON[o] : ORIGIN_ICON[ROW_ORIGIN_APP];
}
const char *row_origin_help(int o) {
  return (o >= 0 && o < ROW_ORIGIN_N) ? ORIGIN_HELP[o] : ORIGIN_HELP[ROW_ORIGIN_APP];
}

// ------------------------------------------------------------------ file

// SYNTHETIC keys and collection groups: their card shape is not a choice of
// this screen. See the header of row_accepts_kind in rows.h. It is the same
// question row_origin_of answers, and that is why there is no second list of
// keys here: two lists diverge the day a new key is born.
static int shapePinned(const char *key2) {
  return row_origin_of(key2) != ROW_ORIGIN_CATALOG;
}

static int limits2(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

// WRITES THROUGH data_write, AND NOT WITH A DIRECT fopen. The two things the direct
// fopen did not do are invisible on Mac and webOS and FATAL on Tizen:
//
//   1. IT DOES NOT MARK THE STORE AS DIRTY. On the Tizen target "gravar" writes to MEMFS, which
//      is RAM; what takes the file to IndexedDB is data_sync(), and it
//      only flushes when data_write signaled that a write happened. Without that
//      signal the row choice lived until the reload and vanished — which is
//      exactly the report "I change the catalogs and they don't reload or save".
//   2. IT DOES NOT TAKE THE FILE SYSTEM LOCK. Emscripten's FS is a
//      JavaScript structure shared between the workers and is NOT safe between
//      threads; this function runs on the drawing thread (the Settings screen) while
//      discovery reads on its own thread. The documented symptom of ignoring this, in
//      data.c, was the whole app FREEZING with no error at all.
//
// data_write is already atomic (temp file + rename), already takes the lock and already marks the
// dirt. Building the text and handing it over ready is less code than what was here.
static void write_out(void) {
  // The main row is an optional "ligada <key>" row per catalog.
  // Old versions ignore that row and keep reading the same format.
  size_t cap = 192 + (size_t)ROW_MAX * (ROW_KEY * 2 + ROW_TITLE + 64);
  char *txt = malloc(cap);
  size_t k;
  int i;
  if (!txt) return;
  // The comment goes IN THE FILE: whoever finds it for the first time will
  // look for where it is synced from, and the answer is "from nowhere".
  k = (size_t)snprintf(txt, cap,
        "# Fileiras da Home, escolha DESTE aparelho. Nunca e enviada para\n"
        "# a conta: ver o cabecalho de src/rows.h.\n"
        "limite %d\nordem %d\n", limit, orderLocal);
  // Own row and with a prefix, like `limite` and `ordem`: the reader ignores a
  // prefix it does not know, so a file written by this version stays
  // valid on an earlier one (it just does not see the featured title) and vice versa.
  if (heroSource[0] && k < cap)
    k += (size_t)snprintf(txt + k, cap - k, "hero %s\n", heroSource);
  for (i = 0; i < nLines && k < cap; i++) {
    // Tab and not space: a catalog title has spaces inside ("For You -
    // Filme") and Xperience's key carries the addon's whole id.
    k += (size_t)snprintf(txt + k, cap - k, "linha %s\t%d\t%d\t%d\t%d\t%s\n",
                          lines[i].key2, lines[i].hidden, lines[i].kind,
                          lines[i].size, lines[i].queue, lines[i].title_text);
    if (lines[i].onLocal && k < cap)
      k += (size_t)snprintf(txt + k, cap - k, "ligada %s\n", lines[i].key2);
  }
  if (k < cap) data_write(fileOfProfile(), txt);
  free(txt);
  revision++;
}

static void load(void) {
  char path_str[600], buf[900];
  FILE *f;
  loaded = 1;
  // CLEARS THE FEATURED-TITLE SOURCE BEFORE READING, and not only when the line is found.
  //
  // `heroSource` is static and load() runs again on the PROFILE SWITCH. Without
  // this, a profile whose choice is automatic (file without the `hero` line)
  // inherited the row chosen by the previous profile — and Gustavo's featured title
  // would show up on Henrique's home with nobody having chosen anything. The test that
  // caught this uses a file from an earlier version, which is the same case: a missing
  // line must mean "automatic", never "what was in memory".
  heroSource[0] = 0;
  if (!data_path(path_str, sizeof path_str, fileOfProfile())) return;
  f = fopen(path_str, "r");
  // Profile with no file of its own yet: ONLY PROFILE 1 starts from the old
  // device file. The first mutation writes its own.
  //
  // Before, ANY profile without a file seeded from fileirasui.txt — and that
  // file is the choice of whoever used the app before the separation, which always synced
  // profile 1 (profiles.h). Profile 2 opened with profile 1's order, limit and
  // featured title: the owner's report in C9, "profile 2 shows the same rows as 1".
  // The other profiles start from the default (automatic order).
  if (!f && profile == 1 && data_path(path_str, sizeof path_str, "fileirasui.txt"))
    f = fopen(path_str, "r");
  if (!f) return;
  while (fgets(buf, sizeof buf, f)) {
    char *end_pos = buf + strlen(buf);
    while (end_pos > buf && (end_pos[-1] == '\n' || end_pos[-1] == '\r')) *--end_pos = 0;
    if (!buf[0] || buf[0] == '#') continue;
    if (!strncmp(buf, "limite ", 7)) {
      limit = limits2(atoi(buf + 7), ROW_LIMIT_MIN, ROW_LIMIT_MAX);
    } else if (!strncmp(buf, "ordem ", 6)) {
      orderLocal = atoi(buf + 6) ? 1 : 0;
    } else if (!strncmp(buf, "hero ", 5)) {
      snprintf(heroSource, sizeof heroSource, "%s", buf + 5);
    } else if (!strncmp(buf, "ligada ", 7)) {
      if (nLines > 0 && !strcmp(lines[nLines - 1].key2, buf + 7))
        lines[nLines - 1].onLocal = 1;
    } else if (!strncmp(buf, "linha ", 6) && nLines < ROW_MAX) {
      char *p = buf + 6, *field[4];
      int c;
      for (c = 0; c < 4; c++) {
        char *tab = strchr(p, '\t');
        // A truncated line (file from another version, or hand-edited) is
        // DISCARDED instead of applied halfway: half of it would put the key
        // of one row with the type of another.
        if (!tab) break;
        *tab = 0; field[c] = p; p = tab + 1;
      }
      if (c < 4) continue;
      // The old social row is no longer part of the Home nor of the row
      // settings, including for whoever already had it saved in the local order.
      if (!strcmp(field[0], "social_activity")) continue;
      memset(&lines[nLines], 0, sizeof lines[nLines]);
      // OPTIONAL FIFTH NUMBER (queue), before the title. An old file does not have
      // it, and then `p` is already the title. A title never starts with "digit+TAB".
      { char *tab = strchr(p, '\t');
        if (tab && tab > p && tab - p <= 2 && p[0] >= '0' && p[0] <= '9') {
          lines[nLines].queue = atoi(p) ? 1 : 0;
          p = tab + 1;
        } }
      // -1 and not 0: "don't know yet" is different from "empty". A row read from the
      // file only gets a count when the home builds it in this session, and showing
      // "0 títulos" (0 titles) before that would accuse a full row of being empty.
      lines[nLines].items = -1;
      snprintf(lines[nLines].key2,  ROW_KEY,  "%s", field[0]);
      snprintf(lines[nLines].title_text, ROW_TITLE, "%s", p);
      lines[nLines].hidden = atoi(field[1]) ? 1 : 0;
      lines[nLines].kind   = limits2(atoi(field[2]), 0, ROW_KIND_N - 1);
      lines[nLines].size    = limits2(atoi(field[3]), 0, ROW_SIZE_N - 1);
      if (shapePinned(lines[nLines].key2)) lines[nLines].kind = ROW_KIND_AUTO;
      lines[nLines].ofDisk = 1;
      nLines++;
    }
  }
  fclose(f);
  printf("[rows] local pick: limit %d, %d known row(s)%s\n",
         limit, nLines, orderLocal ? ", own order" : "");
  fflush(stdout);
}

static void ensure(void) { if (!loaded) load(); }

// ------------------------------------------------------------------ limite

int row_limit(void) {
  int v;
  pthread_mutex_lock(&lock);
  ensure();
  v = limit;
  pthread_mutex_unlock(&lock);
  return v;
}

// ----------------------------------------------------------------- destaque

const char *row_hero_source(void) {
  static char copy[ROW_KEY];
  pthread_mutex_lock(&lock);
  ensure();
  snprintf(copy, sizeof copy, "%s", heroSource);
  pthread_mutex_unlock(&lock);
  return copy;
}

void row_set_hero_source(const char *key2) {
  pthread_mutex_lock(&lock);
  ensure();
  if (strcmp(heroSource, key2 ? key2 : "")) {
    snprintf(heroSource, sizeof heroSource, "%s", key2 ? key2 : "");
    write_out();
  }
  pthread_mutex_unlock(&lock);
}

// The first `limite` ON rows, in local order, are the home; the ones turned on
// after that are the QUEUE (they come in on their own when someone leaves); the hidden ones are
// out. See row_state. Returns, for row i, how many ON rows there are before it.
static int posOn(int i) {
  int k, p = 0;
  for (k = 0; k < i && k < nLines; k++) if (!lines[k].hidden) p++;
  return p;
}

void row_set_limit(int n) {
  pthread_mutex_lock(&lock);
  ensure();
  n = limits2(n, ROW_LIMIT_MIN, ROW_LIMIT_MAX);
  if (n != limit) {
    // SMALLER LIMIT: whoever was left out BECOMES "off the home", and not queued. The owner's
    // decision ("they become off the home"): the queue is for whoever the person JUST
    // asked for and did not fit; whoever was pushed out by a smaller limit asked for
    // nothing, and re-entering on their own later would be the home changing by itself.
    if (n < limit) {
      int i, p = 0;
      for (i = 0; i < nLines; i++) {
        if (lines[i].hidden) continue;
        if (p >= n) {
          lines[i].hidden = 1; lines[i].queue = 0;
          lines[i].onLocal = 0;
        }
        p++;
      }
    }
    limit = n; write_out();
  }
  pthread_mutex_unlock(&lock);
}

int row_state(int i) {
  int r = ROW_OUTSIDE;
  pthread_mutex_lock(&lock);
  ensure();
  if (i >= 0 && i < nLines && !lines[i].hidden)
    r = posOn(i) < limit ? ROW_IN_HOME : ROW_IN_QUEUE;
  pthread_mutex_unlock(&lock);
  return r;
}

int row_n_in_home(void) {
  int i, p = 0;
  pthread_mutex_lock(&lock);
  ensure();
  for (i = 0; i < nLines; i++) if (!lines[i].hidden) p++;
  pthread_mutex_unlock(&lock);
  return p < limit ? p : limit;
}

int row_n_queue(void) {
  int i, p = 0;
  pthread_mutex_lock(&lock);
  ensure();
  for (i = 0; i < nLines; i++) if (!lines[i].hidden) p++;
  pthread_mutex_unlock(&lock);
  return p > limit ? p - limit : 0;
}

// ADD TO THE HOME: turns on and goes to the END of the on block. If it still fits in the
// limit, it enters the home; otherwise it enters the queue, behind whoever was already waiting — and
// moves up on its own when someone is removed, because the queue is just the order. Returns
// the row's new index (it may have moved) and writes the state into
// `estado`. Marks orderLocal: putting something at the end is a choice of position.
int row_add(int i, int *state) {
  int j, last = -1;
  Line tmp;
  pthread_mutex_lock(&lock);
  ensure();
  if (i < 0 || i >= nLines) { pthread_mutex_unlock(&lock); if (state) *state = ROW_OUTSIDE; return i; }
  lines[i].hidden = 0;
  lines[i].onLocal = 1;
  for (j = nLines - 1; j >= 0; j--) if (!lines[j].hidden && j != i) { last = j; break; }
  // It is already after the last one on: there is nowhere to go.
  if (last >= 0 && i < last) {
    tmp = lines[i];
    memmove(&lines[i], &lines[i + 1], sizeof(Line) * (size_t)(last - i));
    lines[last] = tmp;
    i = last;
    orderLocal = 1;
  }
  lines[i].queue = posOn(i) < limit ? 0 : 1;
  if (state) *state = lines[i].queue ? ROW_IN_QUEUE : ROW_IN_HOME;
  write_out();
  pthread_mutex_unlock(&lock);
  return i;
}

// NORMALIZES: on beyond the limit WITHOUT the queue mark becomes "off"; on
// within the limit loses the mark (it has already entered). Owner's decision: "whatever is
// outside the limit, put it off the home right away, to make it easier". Runs when the
// sheet opens and after each batch of registrations — and it is what keeps the old file
// (100 on, limit 14) from turning into a queue of 86.
//
// PROTECTION: a row the home IS drawing (inHome) is never hidden by
// this, even beyond the limit — it is the "slot guaranteed per addon" case, which
// discovery promotes into the window on its own.
void row_normalize(void) {
  int i, p = 0, changed = 0;
  pthread_mutex_lock(&lock);
  ensure();
  for (i = 0; i < nLines; i++) {
    if (lines[i].hidden) continue;
    if (p < limit) { if (lines[i].queue) { lines[i].queue = 0; changed = 1; } }
    else if (!lines[i].queue && !lines[i].inHome) {
      lines[i].hidden = 1; lines[i].onLocal = 0;
      changed = 1; continue;
    }
    p++;
  }
  if (changed) write_out();
  pthread_mutex_unlock(&lock);
}

// REMOVE FROM THE HOME: turns off. The position stays — if the person turns it back on, it returns to the
// end of the block via row_add. Whoever was in the queue moves up as a consequence.
void row_remove(int i) {
  pthread_mutex_lock(&lock);
  ensure();
  if (i >= 0 && i < nLines && !lines[i].hidden) {
    lines[i].hidden = 1; lines[i].queue = 0;
    lines[i].onLocal = 0; write_out();
  }
  pthread_mutex_unlock(&lock);
}

// GHOST PRUNING. An addon removed from the account leaves its catalogs in the
// list — and on the home, until the next login (report from @rawldon: "ghost
// entries... only disappear after I sign out and back in"). Called when
// ALL the manifests of the round have been read, with the ids and bases of the addons
// that exist NOW: a catalog whose key does not start with any of them, and that
// nobody registered in this session, belongs to an addon that is no longer on the account.
//
// Catalogs only: an app row and a collection group have no addon. Only `vista == 0`:
// what was seen in this session is alive by definition, and the double condition
// protects against calling this too early. Returns how many rows were removed.
//
// TWO MORE LOCKS, and both came from the owner's report on the C9 (24/09):
// "the rows of the addons I removed come back; I always remove them and they come back".
//
//   1. THE LIST MUST BE THE ONE FROM THIS PROFILE'S ACCOUNT. The first round of
//      startup reads the addons from the PACKAGE's art/addons.txt (4 addons, from 31/08),
//      and the one from profile 1's account (12) only arrives after the sync. The pruning ran on the
//      first: "16 row(s) de addon que ja nao existe sairam da lista",
//      all from addons that profile 1 HAS — Meu Futebol, Pluto TV, FrostView,
//      Bingecat. When the right list arrived, the rows came back at the end, in the
//      factory state: on. The person's "off the home" choice was
//      erased on EVERY startup. `profileDaList` is the profile whose account sent the
//      list (addons_profile_da_list); anything else — 0 (package, no
//      account) or the previous profile — prunes nothing.
//   2. A ROW WITH A CHOICE IS NOT A GHOST. Turned off, in the queue, with shape or
//      size chosen, or featured-title source: that is the person saying something
//      about the row, and the addon may come back (or the list may be wrong in
//      a way that lock 1 did not foresee). Pruning is for the untouched row, which
//      is the only @rawldon case: an ON ghost showing up on the home. A
//      turned-off row of an addon that left does not show up anywhere on the home.
// The catalog key starts with <manifest id>_ or, with no id, <base>_.
static int ofAddon(const char *key2, const char *id, const char *base) {
  size_t li = id ? strlen(id) : 0, lb = base ? strlen(base) : 0;
  if (li && !strncmp(key2, id, li) && key2[li] == '_') return 1;
  if (lb && !strncmp(key2, base, lb) && key2[lb] == '_') return 1;
  return 0;
}

static int hasChoice(const Line *l) {
  return l->hidden || l->queue || l->onLocal || l->kind != ROW_KIND_AUTO ||
         l->size != ROW_SIZE_DEFAULT || (heroSource[0] && !strcmp(heroSource, l->key2));
}

int row_prune_catalogs(const char *const *ids, const char *const *bases, int n,
                        int profileDaList) {
  int i, w = 0, outside = 0;
  pthread_mutex_lock(&lock);
  ensure();
  if (profileDaList <= 0 || profileDaList != profile) {
    pthread_mutex_unlock(&lock);
    printf("[rows] pruning deferred: addon list %s\n",
           profileDaList <= 0 ? "didn't come from the account (package/file)"
                              : " and from another profile");
    fflush(stdout);
    return 0;
  }
  for (i = 0; i < nLines; i++) {
    int live = 1;
    if (row_origin_of(lines[i].key2) == ROW_ORIGIN_CATALOG && !lines[i].view &&
        !hasChoice(&lines[i]) && !row_eh_trakt(lines[i].key2)) {
      int k;
      live = 0;
      for (k = 0; k < n && !live; k++)
        if (ofAddon(lines[i].key2, ids[k], bases[k])) live = 1;
    }
    if (live) { if (w != i) lines[w] = lines[i]; w++; }
    else outside++;
  }
  if (outside) { nLines = w; write_out(); }
  pthread_mutex_unlock(&lock);
  if (outside) { printf("[rows] %d row(s) from an addon that no longer exists left the list\n", outside); fflush(stdout); }
  return outside;
}

// IS THE ADDON NEW FOR THIS PROFILE ON THIS TV? It is the question of the guaranteed slot
// (quota_slot_guaranteed in cat_quota.h). New = none of its rows came from this
// profile's file (it was only registered in this session) and none carries a
// choice.
int row_addon_new(const char *id, const char *base) {
  int i, new_one = 1;
  pthread_mutex_lock(&lock);
  ensure();
  for (i = 0; i < nLines && new_one; i++)
    if (row_origin_of(lines[i].key2) == ROW_ORIGIN_CATALOG &&
        ofAddon(lines[i].key2, id, base) &&
        (lines[i].ofDisk || hasChoice(&lines[i])))
      new_one = 0;
  pthread_mutex_unlock(&lock);
  return new_one;
}

// PROFILE SWITCH: drops the list and reads the new profile's file on the next
// query. Writes nothing here — the file of the profile that left is already up to date.
void row_set_profile(int p) {
  pthread_mutex_lock(&lock);
  if (p < 0) p = 0;
  if (p != profile) {
    profile = p;
    nLines = 0; orderLocal = 0; limit = ROW_LIMIT_DEFAULT;
    memset(lines, 0, sizeof lines);
    loaded = 0;
    revision++;
  }
  pthread_mutex_unlock(&lock);
}

// ------------------------------------------------------------------ registro

static int find(const char *key2) {
  int i;
  for (i = 0; i < nLines; i++) if (!strcmp(lines[i].key2, key2)) return i;
  return -1;
}

static void register_(const char *key2, const char *title_text,
                      const char *addon, const char *content, int items,
                      int canDump) {
  int i, writes = 0;
  if (!key2 || !key2[0]) return;
  pthread_mutex_lock(&lock);
  ensure();
  i = find(key2);
  if (i < 0 && !canDump && nLines >= ROW_MAX) {
    // ONLY IF IT FITS: it is the registration of the catalogs that the declaration quota
    // left out (discovery.c). They enter so they can be CHOSEN, and are not
    // worth evicting anything that is already in the list.
    pthread_mutex_unlock(&lock);
    return;
  }
  if (i < 0) {
    // A new key enters at the END, never in the middle: the same rule as the web's
    // ensureOrderKeysWithPrefs. A catalog the addon started declaring
    // today must not push down the row the person left at the top.
    // FULL TABLE: EVICT A DISPENSABLE ONE INSTEAD OF REFUSING THE NEW ONE.
    //
    // Refusing in silence was a real defect, measured on the C9 on 15/09/2026: the
    // account declares 279 catalogs, the file had the 192 rows of the ceiling at the
    // time, and SIX rows drawn on the home did not exist on the rows
    // screen — they could be neither moved nor turned off. The list must
    // always contain what the person is seeing; that is its purpose.
    //
    // WHAT MAY GO: only an entry that (a) is not on the home now, (b) was not
    // seen in this session, and (c) has everything at default — nobody turned it off,
    // nor chose shape or size. The person's configuration is never evicted
    // for lack of space; if there are only configured rows, the new one stays
    // out, but NOW WITH A LOG, which is what was missing for this to be diagnosable.
    //
    // THE LAST ELIGIBLE GOES, and not the first: position in the table carries the
    // home's order, and removing from the end is what disturbs the least what is already on top.
    //
    // FIXED on 20/09/2026, on the owner's C9: the file had 320 rows, 283
    // of them from Xperience (which declares 605 catalogs) with a chosen SHAPE
    // (type 2/3/4) and the rest hidden — NOTHING dispensable by the rule above. Two
    // consequences: (1) channels, AICat and collections that the home drew were left
    // out of the sheet ("several rows don't show up in the reorder"); (2) WORSE:
    // before filling up, the rule evicted "Continuar assistindo" (Continue watching) and "Amigos
    // assistindo" (Friends watching) — they are AUTO/default and at startup are not yet inHome nor
    // seen — and they came back in AT THE END of the list ("moved down"). Therefore:
    //   a. an APP row never goes (the social one was one of them at the time);
    //   b. second pass: with no purely dispensable one, the last one that is not
    //      on the home, was not seen and is not hidden goes EVEN with a shape/size
    //      chosen — the shape of a row that does not even show up is worth less
    //      than the person being able to touch the one that does. Hidden stays protected:
    //      evicting it would make the row come back.
    //   c. the first `limite` ON rows do not go either: they are the home by
    //      definition (row_merge emits in this order and the home cuts at `limite`),
    //      even if inHome has not yet been marked in this startup —
    //      and startup is when discovery registers hundreds of keys.
    //   d. third pass, last resort: `vista` stops protecting. On the C9
    //      ALL 283 of the Xperience ones are declared at every startup (vista=1)
    //      and none is on the home — without this pass the row the person
    //      SEES was still left out of the sheet. The last one that is not on the home,
    //      is not an app one, is not at the top and is not hidden goes.
    if (nLines >= ROW_MAX) {
      int v = -1, k, step, on = 0, top[ROW_MAX];
      for (k = 0; k < nLines; k++) {
        top[k] = !lines[k].hidden && on < limit;
        if (!lines[k].hidden) on++;
      }
      for (step = 0; step < 3 && v < 0; step++)
        for (k = nLines - 1; k >= 0 && v < 0; k--)
          if (!lines[k].inHome && (step == 2 || !lines[k].view) &&
              !lines[k].hidden && !top[k] &&
              row_origin_of(lines[k].key2) != ROW_ORIGIN_APP &&
              (step >= 1 || (lines[k].kind == ROW_KIND_AUTO &&
                              lines[k].size == ROW_SIZE_DEFAULT)))
            v = k;
      if (v < 0) {
        pthread_mutex_unlock(&lock);
        printf("[rows] table full (%d) and nothing dispensable: \"%s\" stayed "
               "outside the row list\n", ROW_MAX, key2);
        fflush(stdout);
        return;
      }
      printf("[rows] table full (%d): \"%s\" left for \"%s\" to come in\n",
             ROW_MAX, lines[v].title_text[0] ? lines[v].title_text : lines[v].key2,
             key2);
      fflush(stdout);
      if (v < nLines - 1)
        memmove(&lines[v], &lines[v + 1],
                sizeof(Line) * (size_t)(nLines - 1 - v));
      nLines--;
    }
    i = nLines++;
    memset(&lines[i], 0, sizeof lines[i]);
    snprintf(lines[i].key2, ROW_KEY, "%s", key2);
    lines[i].size = ROW_SIZE_DEFAULT;
    lines[i].items = -1;
    // Trakt rows and the Schedule are offered, not imposed: they arrive switched off.
    if (row_optional(key2)) lines[i].hidden = 1;
    writes = 1;
  }
  lines[i].view = 1;
  // THE FIRST TO REGISTER RULES THE NAME, and not the last. There are two
  // registrars: discovery with the catalog's name (already with customTitles) and
  // the home with the name it draws, which for half a dozen known keys
  // is different ("Trending Movies" in place of "trending movies - Filme"). With
  // "the last one rules", each sync cycle switched the name back, the revision
  // went up and the list was rebuilt for nothing — and the name flickered on the Settings
  // screen. The catalog's name is what IDENTIFIES the row, so it stays.
  if (title_text && title_text[0] && !lines[i].title_text[0]) {
    snprintf(lines[i].title_text, ROW_TITLE, "%s", title_text);
    writes = 1;
  }
  // NONE OF THE THREE TOUCHES `grava`. They do not go into the file (see
  // row_register in rows.h), and `itens` in particular changes on every sync
  // cycle: marking dirty here would rewrite fileirasui.txt and bump `revisao`
  // on every discovery round, which is the defect the flickering name already caused.
  //
  // Same "whoever knows first fills in" rule as the title, and for the same
  // reason: there are TWO registrars and only one of them knows the addon. Discovery
  // registers with the addon's name and the catalog type; home.c registers the final
  // list, where there are rows that no addon declared.
  if (addon && addon[0] && !lines[i].addon[0])
    snprintf(lines[i].addon, sizeof lines[i].addon, "%s", addon);
  if (content && content[0] && !lines[i].content[0])
    snprintf(lines[i].content, sizeof lines[i].content, "%s", content);
  // The count is the exception: the LAST to know rules, because it is a snapshot of
  // now. -1 means "don't know" and never erases an already known number.
  if (items >= 0) lines[i].items = items;
  // Marks, does not write: whoever sweeps registers dozens of keys in sequence and a
  // rewrite per key is flash writing for no reason. The flush is explicit, in
  // row_write_log. And it is "only when it CHANGED": discovery registers the same
  // ~16 keys on every sync cycle, and none of them is new.
  if (writes) logDirty = 1;
  pthread_mutex_unlock(&lock);
}

void row_register(const char *key2, const char *title_text,
                   const char *addon, const char *content, int items) {
  register_(key2, title_text, addon, content, items, 1);
}

void row_register_if_fits(const char *key2, const char *title_text,
                             const char *addon, const char *content) {
  register_(key2, title_text, addon, content, -1, 0);
}

int row_chosen(const char *key2) {
  int i, r = -1;
  if (!key2 || !key2[0]) return -1;
  pthread_mutex_lock(&lock);
  ensure();
  i = find(key2);
  if (i >= 0 && !lines[i].hidden) {
    int p = posOn(i);
    if (p < limit || lines[i].queue) r = p;
  }
  pthread_mutex_unlock(&lock);
  return r;
}

void row_write_log(void) {
  pthread_mutex_lock(&lock);
  if (logDirty) { logDirty = 0; write_out(); }
  pthread_mutex_unlock(&lock);
}

int row_n(void) { int v; pthread_mutex_lock(&lock); ensure(); v = nLines; pthread_mutex_unlock(&lock); return v; }

const char *row_key(int i) {
  return (i >= 0 && i < nLines) ? lines[i].key2 : "";
}
const char *row_title(int i) {
  // With no known title the screen shows the KEY, which is ugly but truthful.
  // Inventing "Fileira 3" (Row 3) would hide which catalog is being turned off.
  if (i < 0 || i >= nLines) return "";
  return lines[i].title_text[0] ? lines[i].title_text : lines[i].key2;
}
int row_line_hidden(int i) { return (i >= 0 && i < nLines) ? lines[i].hidden : 0; }
int row_line_kind(int i)   { return (i >= 0 && i < nLines) ? lines[i].kind : ROW_KIND_AUTO; }
int row_line_size(int i)    { return (i >= 0 && i < nLines) ? lines[i].size : ROW_SIZE_DEFAULT; }

int row_line_origin(int i) {
  return row_origin_of((i >= 0 && i < nLines) ? lines[i].key2 : "");
}
const char *row_line_addon(int i) {
  return (i >= 0 && i < nLines) ? lines[i].addon : "";
}
const char *row_line_content(int i) {
  // Translates the protocol code into the on-screen word. "movie"/"series" is
  // what addons speak; nobody sitting on the couch needs to see that.
  const char *t = (i >= 0 && i < nLines) ? lines[i].content : "";
  if (!strcmp(t, "movie"))  return "Movies";
  if (!strcmp(t, "series")) return "TV Shows";
  return "";
}
int row_line_items(int i) {
  return (i >= 0 && i < nLines) ? lines[i].items : -1;
}
int row_line_in_home(int i) {
  return (i >= 0 && i < nLines) ? lines[i].inHome : 0;
}
int row_line_view(int i) {
  return (i >= 0 && i < nLines) ? lines[i].view : 0;
}
int row_accepts_kind(int i)  { return (i >= 0 && i < nLines) && !shapePinned(lines[i].key2); }

// ------------------------------------------------------------------ mutacao

void row_toggle(int i) {
  pthread_mutex_lock(&lock);
  if (i >= 0 && i < nLines) {
    lines[i].hidden = !lines[i].hidden;
    lines[i].onLocal = !lines[i].hidden;
    write_out();
  }
  pthread_mutex_unlock(&lock);
}

void row_cycle_kind(int i) {
  pthread_mutex_lock(&lock);
  if (i >= 0 && i < nLines && !shapePinned(lines[i].key2)) {
    lines[i].kind = (lines[i].kind + 1) % ROW_KIND_N;
    write_out();
  }
  pthread_mutex_unlock(&lock);
}

void row_cycle_size(int i) {
  pthread_mutex_lock(&lock);
  if (i >= 0 && i < nLines) {
    lines[i].size = (lines[i].size + 1) % ROW_SIZE_N;
    write_out();
  }
  pthread_mutex_unlock(&lock);
}

// THE SETTINGS LIST FOLLOWS THE HOME UNTIL THE FIRST REORDERING.
//
// `linhas[]` used to be born in REGISTRATION order, which is the order in which each row
// first appeared — not the order in which the home draws it. While
// nobody reorders this does not show, because row_merge returns the identity. But
// on the FIRST row_move `orderLocal` becomes 1 and `linhas[]` starts to rule all at
// once: the whole home jumps from discovery order to registration order.
//
// On the TV the effect is the one in the report — "I touch the reordering and it screws up, throws
// the top one down": the fixed rows ("Continuar assistindo", "Amigos
// assistindo") are registered by home.c AFTER the catalog ones, so on the
// first move they collapsed to the end of the home.
//
// With this the Settings list already shows the real order of the home, and the first
// move moves ONE row instead of reshuffling them all.
//
// DOES NOT WRITE AND DOES NOT TOUCH `revisao`: it is called from the drawing thread on every
// rebuild, and bumping the revision here would make the home rebuild forever.
// Nothing is lost by not writing — while orderLocal is 0 this order is
// recomputed from the home on every startup.
// THE LIST FOLLOWS THE HOME UNTIL THE FIRST REORDERING — and whoever the home does not have
// is marked, not erased nor reordered.
//
// Two absences have different destinations on purpose:
//
// - ABSENT STAYS WHERE IT IS. A row outside the home may be just NOT YET
//   BUILT — at startup the home publishes in ~16 steps and collections arrive
//   last. Moving the absent ones to the end (the obvious temptation) would rewrite the
//   position the person gave them, and on every boot a late collection
//   would reappear at the end. They stay put and the sheet marks them "Fora da
//   Home" (Off the Home); the pit of #30 does not come back because visibility does not depend on
//   position — row_merge emits in the order of the list itself, absent or not.
//
// - A LIVE KEY WITHOUT A REGISTRATION ENTERS AT THE END. row_register discards when the
//   table fills up (ROW_MAX=192 and the owner's file is full of dead keys
//   that AICat generates every cycle — "because_watched_v11201192"). That is how
//   FrostView's collection appeared on the home and never on the sheet. The rescue
//   takes the slot of a dead row WITH NO choice by the person (on,
//   default shape and size) — losing that registration loses nothing.
void row_mirror_order(const char *const *keys,
                        const char *const *titles, int n) {
  static Line new_one[ROW_MAX];
  char used[ROW_MAX];
  int i, k = 0;
  if (!keys || n < 1) return;
  pthread_mutex_lock(&lock);
  ensure();
  memset(used, 0, sizeof used);
  for (i = 0; i < n; i++) {
    // "last_session" does not even enter the map: it is player context, not a row
    // — home.c does not register it and it must not become a row of the sheet.
    int p = (keys[i] && strcmp(keys[i], "last_session"))
            ? find(keys[i]) : -1;
    if (p >= 0) used[p] = 1;
  }
  // THE RESCUE. The title comes from the caller — the home has it at hand; without it the
  // row would show the raw key until the next registration. The slot comes from a dead
  // row with no choice, compacted out; with no dead one and no slot, it waits for
  // the next build.
  for (i = 0; i < n; i++) {
    int v;
    if (!keys[i] || !strcmp(keys[i], "last_session") ||
        find(keys[i]) >= 0) continue;
    if (nLines < ROW_MAX) {
      v = nLines++;
    } else {
      // Truly dead and NEVER seen in this session: a collection that only builds
      // late has vista=1 and inHome=0 in this round — without the !vista the rescue
      // stole its registration on the first partial publication of the home.
      for (v = 0; v < nLines; v++)
        if (!used[v] && !lines[v].view && !lines[v].hidden &&
            lines[v].kind == ROW_KIND_AUTO && lines[v].size == ROW_SIZE_DEFAULT)
          break;
      if (v >= nLines) continue;
      memmove(lines + v, lines + v + 1,
              sizeof(Line) * (size_t)(nLines - v - 1));
      nLines--;
      memset(used, 0, sizeof used);
      for (k = 0; k < n; k++) {
        int p = (keys[k] && strcmp(keys[k], "last_session"))
                ? find(keys[k]) : -1;
        if (p >= 0) used[p] = 1;
      }
      v = nLines++;
    }
    memset(&lines[v], 0, sizeof lines[v]);
    snprintf(lines[v].key2, ROW_KEY, "%s", keys[i]);
    if (titles && titles[i])
      snprintf(lines[v].title_text, ROW_TITLE, "%s", titles[i]);
    lines[v].size = ROW_SIZE_DEFAULT;
    lines[v].items = -1;
    lines[v].view = 1;
    used[v] = 1;
    logDirty = 1;
  }
  for (i = 0; i < nLines; i++) lines[i].inHome = used[i] ? 1 : 0;
  if (orderLocal) {
    // The order is the person's: DO NOT REORDER. The rescue above already puts the new key
    // at the end, which is where row_merge would place it on the home.
    pthread_mutex_unlock(&lock);
    return;
  }
  if (nLines > 0) {
    // ONLY REORDERS WHAT THE SCREEN KNOWS, within the positions they already
    // occupy — whoever it did not mention stays exactly where it was. It is what
    // keeps a half-built home from demoting the collection that has not arrived yet.
    int slots[ROW_MAX], m = 0;
    char placed[ROW_MAX];
    k = 0;
    for (i = 0; i < nLines && m < ROW_MAX; i++)
      if (used[i]) slots[m++] = i;
    memcpy(new_one, lines, sizeof(Line) * (size_t)nLines);
    memset(placed, 0, sizeof placed);
    for (i = 0; i < n && k < m; i++) {
      int p = (keys[i] && strcmp(keys[i], "last_session"))
              ? find(keys[i]) : -1;
      if (p >= 0 && !placed[p]) { placed[p] = 1; new_one[slots[k++]] = lines[p]; }
    }
    memcpy(lines, new_one, sizeof(Line) * (size_t)nLines);
  }
  pthread_mutex_unlock(&lock);
}

int row_move(int i, int direction) {
  int j, ret = i;
  pthread_mutex_lock(&lock);
  if (i >= 0 && i < nLines) {
    int dir = direction > 0 ? 1 : -1;
    // A HIDDEN ROW IS TRANSPARENT: moving jumps over it and swaps with the
    // next ON one. The previous rule skipped whoever was NOT ON THE HOME
    // (inHome), and that broke the sheet in two tabs: the "Na Home" (On the Home) tab lists the
    // ON ones, and a just-added ON row (or one in the queue) still has inHome=0
    // until the home rebuilds — the move jumped over it, or
    // found no neighbor at all and got stuck ("I click the row and it gets stuck and
    // doesn't move, sometimes it moves only one"). In the tab, the visible neighbor is the next
    // ON one; it is also what the home understands, because it is the first N
    // ON ones in order.
    j = i + dir;
    while (j >= 0 && j < nLines && lines[j].hidden) j += dir;
    if (j >= 0 && j < nLines) {
      Line t = lines[i]; lines[i] = lines[j]; lines[j] = t;
      // From the first move on, the local order EXISTS and starts to beat
      // the account's. Before that the file only stores on/off and shape, and the
      // order stays the web app's — which is right for whoever never
      // touched it here.
      orderLocal = 1;
      write_out();
      ret = j;
    }
  }
  pthread_mutex_unlock(&lock);
  return ret;
}

int row_swap_positions(int i, int j) {
  pthread_mutex_lock(&lock);
  ensure();
  if (i >= 0 && i < nLines && j >= 0 && j < nLines && i != j &&
      row_origin_of(lines[i].key2) != ROW_ORIGIN_APP &&
      row_origin_of(lines[j].key2) != ROW_ORIGIN_APP) {
    Line t = lines[i]; lines[i] = lines[j]; lines[j] = t;
    orderLocal = 1;
    write_out();
    i = j;
  }
  pthread_mutex_unlock(&lock);
  return i;
}

// A row's GROUP: the name of the addon that declared it, or "" for the app's fixed ones.
// Two rows with the same addon form a block, and the whole block moves
// together. See the comment on row_register about the addon field.
// A row's "group" for the purposes of move-as-a-block: it is not just the name of the
// addon. App rows have an empty addon and so do COLLECTIONS — by the raw name the
// three things would become a single block, and moving a collection would drag
// "Continuar assistindo" along. So the group follows the key's ORIGIN:
// all the app's are one block, all the collections are another, and each addon is
// its own block — the same sections the Settings sheet draws.
static const char *groupOf(int i) {
  static char app[] = "\x01" "app", col[] = "\x01" "col", empty[] = "";
  int o;
  if (i < 0 || i >= nLines) return empty;
  o = row_origin_of(lines[i].key2);
  if (o == ROW_ORIGIN_APP)      return app;
  if (o == ROW_ORIGIN_COLLECTION)  return col;
  return lines[i].addon;
}

// Extent of the block that contains row `i`: walks backward and forward
// while the addon is the same. Returns [ini, fim] inclusive.
static void blockOf(int i, int *ini, int *end_pos) {
  const char *addon = groupOf(i);
  int a = i, b = i;
  for (; a > 0 && !strcmp(groupOf(a - 1), addon); a--) {}
  for (; b < nLines - 1 && !strcmp(groupOf(b + 1), addon); b++) {}
  *ini = a; *end_pos = b;
}

// Moves an addon's whole BLOCK up or down, swapping with the whole
// neighboring block (which may have several rows). Returns the new index
// of row `i` within the block, or `i` if it could not move.
//
// A GHOST BLOCK IS NOT WORTH A SWAP. A block entirely off the home (addon that left,
// catalog not yet built) swapped with a live block changed the sheet without
// changing the home — the same defect as row_move, one layer up. A live block
// jumps over as many ghost blocks as are in the way until the next live one;
// a ghost block swaps with the direct neighbor, live or not — its order
// only counts among the ghosts.
int row_move_group(int i, int direction) {
  int ret = i;
  pthread_mutex_lock(&lock);
  ensure();
  if (i >= 0 && i < nLines) {
    int ini, end_pos, vIni, vEnd, b, q, myLive = 0;
    blockOf(i, &ini, &end_pos);
    // Same rule as row_move: a "live" block is a block with some ON row.
    for (q = ini; q <= end_pos; q++) if (!lines[q].hidden) { myLive = 1; break; }
    if (direction > 0) {
      b = end_pos + 1;
      if (b >= nLines) goto quit;
      blockOf(b, &vIni, &vEnd);
      while (myLive) {
        int live = 0;
        for (q = vIni; q <= vEnd; q++) if (!lines[q].hidden) { live = 1; break; }
        if (live) break;
        b = vEnd + 1;
        if (b >= nLines) goto quit;
        blockOf(b, &vIni, &vEnd);
      }
      // Rotates [me][what I jumped over][neighbor] -> [middle][neighbor][me].
      { int sizeMy = end_pos - ini + 1, sizeMiddle = vEnd - end_pos;
        static Line tmp[ROW_MAX];
        memcpy(tmp, lines + ini, sizeof(Line) * (size_t)sizeMy);
        memmove(lines + ini, lines + end_pos + 1, sizeof(Line) * (size_t)sizeMiddle);
        memcpy(lines + ini + sizeMiddle, tmp, sizeof(Line) * (size_t)sizeMy);
        orderLocal = 1; write_out();
        ret = ini + sizeMiddle + (i - ini); }
    } else {
      b = ini - 1;
      if (b < 0) goto quit;
      blockOf(b, &vIni, &vEnd);
      while (myLive) {
        int live = 0;
        for (q = vIni; q <= vEnd; q++) if (!lines[q].hidden) { live = 1; break; }
        if (live) break;
        b = vIni - 1;
        if (b < 0) goto quit;
        blockOf(b, &vIni, &vEnd);
      }
      // Rotates [neighbor][what I passed under][me] -> [me][neighbor][middle].
      { int sizeMy = end_pos - ini + 1, sizeMiddle = ini - vIni;
        static Line tmp[ROW_MAX];
        memcpy(tmp, lines + ini, sizeof(Line) * (size_t)sizeMy);
        memmove(lines + vIni + sizeMy, lines + vIni,
                sizeof(Line) * (size_t)sizeMiddle);
        memcpy(lines + vIni, tmp, sizeof(Line) * (size_t)sizeMy);
        orderLocal = 1; write_out();
        ret = vIni + (i - ini); }
    }
  }
quit:
  pthread_mutex_unlock(&lock);
  return ret;
}

// ------------------------------------------------------------------ consulta

void row_hide(const char *key2) {
  int i;
  pthread_mutex_lock(&lock);
  ensure();
  i = key2 && key2[0] ? find(key2) : -1;
  if (i >= 0 && !lines[i].hidden) {
    lines[i].hidden = 1; lines[i].queue = 0;
    lines[i].onLocal = 0; write_out();
  }
  pthread_mutex_unlock(&lock);
}

int row_hidden(const char *key2) {
  int i, v = 0;
  if (!key2 || !key2[0]) return 0;
  pthread_mutex_lock(&lock);
  ensure();
  i = find(key2);
  if (i >= 0) v = lines[i].hidden;
  pthread_mutex_unlock(&lock);
  return v;
}

int row_eh_trakt(const char *key2) {
  return key2 && !strncmp(key2, ROW_TRAKT_PREFIX, sizeof ROW_TRAKT_PREFIX - 1);
}

int row_optional(const char *key2) {
  return row_eh_trakt(key2) || (key2 && !strcmp(key2, ROW_SCHEDULE_KEY));
}

int row_on_local(const char *key2) {
  int i, v = 0;
  if (!key2 || !key2[0]) return 0;
  pthread_mutex_lock(&lock);
  ensure();
  i = find(key2);
  if (i >= 0) v = !lines[i].hidden && lines[i].onLocal;
  pthread_mutex_unlock(&lock);
  return v;
}

int row_kind(const char *key2) {
  int i, v = ROW_KIND_AUTO;
  if (!key2 || !key2[0]) return ROW_KIND_AUTO;
  pthread_mutex_lock(&lock);
  ensure();
  i = find(key2);
  if (i >= 0) v = lines[i].kind;
  pthread_mutex_unlock(&lock);
  return v;
}

float row_scale(const char *key2) {
  int i;
  float v = 1.0f;
  if (!key2 || !key2[0]) return 1.0f;
  pthread_mutex_lock(&lock);
  ensure();
  i = find(key2);
  if (i >= 0) v = row_size_scale(lines[i].size);
  pthread_mutex_unlock(&lock);
  return v;
}

unsigned row_revision(void) {
  unsigned v;
  pthread_mutex_lock(&lock);
  ensure();
  v = revision;
  pthread_mutex_unlock(&lock);
  return v;
}

int row_has_order(void) {
  int v;
  pthread_mutex_lock(&lock);
  ensure();
  v = orderLocal && nLines > 0;
  pthread_mutex_unlock(&lock);
  return v;
}

int row_merge(const char *const *keys, int n, int *out2, int max) {
  int q = 0, i, j;
  char used[ROW_MAX * 8];
  if (!keys || !out2 || n < 1) return 0;
  if (n > (int)sizeof used) n = (int)sizeof used;
  pthread_mutex_lock(&lock);
  ensure();
  memset(used, 0, (size_t)n);
  if (orderLocal) {
    for (i = 0; i < nLines; i++)
      for (j = 0; j < n && q < max; j++)
        if (!used[j] && keys[j] && !strcmp(keys[j], lines[i].key2)) {
          out2[q++] = j; used[j] = 1; break;
        }
  }
  // WHAT THE LOCAL CHOICE DOES NOT KNOW IS NOT LOST: it goes to the end, in the order in
  // which it already was (which is the account's, applied before this point). Same rule and
  // same reason as cat_order_merge — without this loop, a catalog installed after
  // the local order was saved would vanish from the home.
  for (j = 0; j < n && q < max; j++) if (!used[j]) out2[q++] = j;
  pthread_mutex_unlock(&lock);
  return q;
}

void row_forget(void) {
  pthread_mutex_lock(&lock);
  nLines = 0;
  orderLocal = 0;
  limit = ROW_LIMIT_DEFAULT;
  loaded = 1;   // do not re-read the file of whoever left
  memset(lines, 0, sizeof lines);
  write_out();
  pthread_mutex_unlock(&lock);
}

#ifdef ROW_TEST
// Test seam: esquecer() MUST NOT re-read the file (it erased the one of whoever
// left), but the full-table test needs truly "dead" rows —
// loaded from disk, with vista=0, which is what the rescue looks for.
void row_test_reload(void) { loaded = 0; }
// Clears the "seen in this session" mark of ONE row. The full-table eviction
// can only remove whoever was not seen, and in a test they have all just been
// registered — without this seam the path the C9 defect took cannot be exercised
// (old rows, read from disk, with vista=0).
void row_test_forget_view(int i) {
  if (i >= 0 && i < nLines) lines[i].view = 0;
}
#endif

// SORTS THE LIST BY ADDON: first the app's fixed rows, then collections, then
// the catalogs grouped by addon name. Within each addon the relative order
// is preserved — the function is a stable sort.
//
// The person calls this when the list is mixed up and they want to see "what is from
// Xperience together". Since it changes the order, `orderLocal` becomes 1 — the sort is
// their choice, not a side effect.
void row_sort_by_addon(void) {
  static Line new_one[ROW_MAX];
  int i, k = 0;
  pthread_mutex_lock(&lock);
  ensure();
  // Step 1: app and collection first, in the order they already are.
  for (i = 0; i < nLines; i++)
    if (row_origin_of(lines[i].key2) != ROW_ORIGIN_CATALOG)
      new_one[k++] = lines[i];
  // Step 2: catalogs grouped by addon, in order of first appearance.
  { char watched2[ROW_MAX][48]; int nV = 0;
    for (i = 0; i < nLines; i++) {
      const char *a = lines[i].addon;
      int j;
      if (row_origin_of(lines[i].key2) != ROW_ORIGIN_CATALOG) continue;
      for (j = 0; j < nV; j++) if (!strcmp(watched2[j], a)) break;
      if (j < nV) continue;   // addon has already had its turn
      if (nV < ROW_MAX) snprintf(watched2[nV], 48, "%s", a);
      nV++;
      for (j = i; j < nLines; j++)
        if (row_origin_of(lines[j].key2) == ROW_ORIGIN_CATALOG &&
            !strcmp(lines[j].addon, a))
          new_one[k++] = lines[j];
    }
  }
  memcpy(lines, new_one, sizeof(Line) * (size_t)k);
  nLines = k;
  orderLocal = 1;
  write_out();
  pthread_mutex_unlock(&lock);
}
