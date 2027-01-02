#define _GNU_SOURCE 1          // strcasestr
#include "addons.h"
#include "subtitle_catalog.h"
#include "lang.h"
#include "langs.h"
#include "streams.h"
#include "settings.h"
#include "source_filter.h"
#include "home_release.h"
#include "debrid.h"
#include "net.h"
#include "js.h"
#include "milestone.h"
#include "source_cache.h"
#include "plugins.h"
// Only for the SINGLE manifest cache (desc_manifest_cache_get/store): see the
// big note in probe(), further down.
#include "discovery.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <pthread.h>
#include <stdatomic.h>

// The limit is the same as sync's. With 16, an account with 18 addons cut
// exactly the Xperience instance used by the collections at the end of the
// list: the folder showed up but said the addon wasn't installed. The shared
// limit lives in the header.
#define ADD_MAX ADD_LIST_MAX

// `fonte` marks who really delivers streams. Found via the manifest: Xperience
// declares catalog/meta/subtitles resources and NO stream, so it answered
// {"streams":[]} to everything. Asking someone who doesn't provide is a wasted
// round-trip on EVERY title open.
// `ativo` exists because the list must SHOW what is turned off. Before, an
// addon turned off in the account was dropped on read, so there was no way to
// see it or turn it back on from the TV — only from the phone.
// `sondado` says whether the capabilities came from the MANIFEST or are the
// initial guess. The difference matters on screen: "don't know yet" is not
// "doesn't provide".
static struct {
  char name_str[64], nameBase[64]; char base[ADD_URL_MAX];
  // Some addons configure the instance through the manifest query. It must
  // follow /stream and /subtitles, after the resource path.
  char query[ADD_URL_MAX];
  int source2, catalog, subtitle, meta;
  int active, probed;
  char id[96];   // manifest "id"; the account's collections point to it
  // Which titles it describes: the types and the starts of the ids, each between
  // spaces. Empty = the manifest doesn't say, so all of them (see addons_meta_takes).
  char metaKinds[96], metaIds[256];
  // Channel catalogs from the manifest (see addons_catalogs_channel).
  // `channelRead` separates "declares none" from "manifest not read yet".
  AddCatChannel channel[ADD_CHANNEL_MAX]; int nChannel, channelRead;
} addon[ADD_MAX];
static int nAddon;
static unsigned versionList;   // ver addons_version

// Two configured installs of the same addon can have the same manifest name but
// different URLs and sources. The name attached to each Stream must be unique;
// the sources sheet uses it as the filter key.
static void updateNames(void) {
  for (int i = 0; i < nAddon; i++) {
    const char *base = addon[i].nameBase[0] ? addon[i].nameBase : "Addon";
    int total = 0, order = 0;
    for (int j = 0; j < nAddon; j++)
      if (!strcmp(addon[j].nameBase, base)) {
        total++;
        if (j <= i) order++;
      }
    if (total > 1)
      snprintf(addon[i].name_str, sizeof addon[i].name_str, "%.56s (%d)", base, order);
    else snprintf(addon[i].name_str, sizeof addon[i].name_str, "%s", base);
  }
}
static _Atomic AddState state = ADD_STOPPED;
static pthread_t thread;
static char targetId[64], targetKind[16];
const char *addons_kind_target(void) { return targetKind; }
// BASE OF THE ADDON THAT PUBLISHED THE TARGET, when known (channel from the
// guide). With it, the query goes ONLY to that addon. Empty = all, as always.
//
// WHY: a "Meu Futebol" channel asked FrostView, Debridio and AIOStreams for a
// source — and FrostView, down with 408 all day, held the answer until its
// timeout. MEASURED on the C9 on 18/09, owner holding the
// remote: FrostView on, tens of seconds and an error card; off, 1.6 s from key
// to source. The channel was never FrostView's. There's no reason to ask addons
// that didn't publish the channel — the channel id belongs to the addon that
// declared it, and others don't know it (Meu Futebol answers 404 to foreign
// ids, measured today).
static char targetBase[ADD_URL_MAX];
// THE COPY THE THREAD READS. app.c calls addons_set_origin(NULL) right after
// addons_fetch, and the thread only wakes after that: reading targetBase
// directly it saw an empty origin and asked ALL addons — MEASURED on the C9 on
// 18/09 (Debridio and AIOStreams queried for a Meu Futebol channel with the
// origin set). The search copies at launch; whatever the app clears later no
// longer matters.
static char threadBase[ADD_URL_MAX];
static int threadLive;
static Stream *result;
static int nResult;
static Stream *partialResult;
static int nPartial;
static _Atomic int partialReady;
static char pendId[64], pendKind[16];
// The current target is being fetched by the guide's PREFETCH (source_cache.c),
// not by `thread`: addons_fetch found it on the way and chose to wait instead
// of repeating. addons_state collects it. See addons_fetch.
static int adopted;
static void fireSearch(void);

// An addon's BASE from the stored URL (local file or account). The URL points
// at the manifest; the base is it without the suffix, and <base>/catalog/...,
// <base>/stream/... and <base>/manifest.json come from it.
//
// THERE IS ONE RULE, AND IT LIVES HERE. There were three copies of it (local
// file, account, and the "did the list change?" comparison) and all three had
// the same hole: they only recognized "/manifest.json" at the EXACT END of the
// string. Bingecat gives the URL as .../manifest.json?ver=N — with a query
// string — and the suffix didn't match. The "base" became the whole URL, and
// EVERY request turned into .../manifest.json?ver=N/catalog/movie/<id>.json.
// Its server answers that with its own manifest (HTTP 200, body with "catalogs"
// and no "metas"), so readCatalog saw "answered, zero items" and the log said
// "empty catalog" for all 21 catalogs, including "Because you watched Silo" — a
// catalog that returns 12 titles when asked at the right base. That was all of
// issue #24: not a missing parameter, the URL.
//
// The base is split from the query so the path is built BEFORE the parameters.
// Some addons configure the instance via the query; dropping it made source and
// subtitle queries hit another configuration.
static void baseNormalized(const char *url, char *dst, size_t size) {
  size_t k;
  char *q;
  snprintf(dst, size, "%s", url);
  q = strchr(dst, '?');
  if (q) *q = 0;
  k = strlen(dst);
  if (k > 14 && !strcmp(dst + k - 14, "/manifest.json")) { k -= 14; dst[k] = 0; }
  // Trailing slash removed in both cases: "<base>//catalog" is a different URL
  // from "<base>/catalog" for more than one server.
  while (k && dst[k - 1] == '/') dst[--k] = 0;
}

static void queryDaUrl(const char *url, char *dst, size_t size) {
  const char *q = url ? strchr(url, '?') : NULL;
  snprintf(dst, size, "%s", q ? q : "");
}

int addons_build_url(int i, const char *resource, char *dst, size_t size) {
  int n;
  if (!dst || !size || i < 0 || i >= nAddon || !resource || resource[0] != '/')
    return 0;
  n = snprintf(dst, size, "%s%s%s", addon[i].base, resource, addon[i].query);
  if (n < 0 || (size_t)n >= size) { dst[0] = 0; return 0; }
  return 1;
}

// --- reading the config file ---------------------------------------------

// Profile whose account sent the current list; 0 = package or nothing. See
// addons.h.
static int profileList;
void addons_mark_da_account(int profile) { profileList = profile > 0 ? profile : 0; }
int  addons_profile_da_list(void) { return profileList; }

int addons_load(const char *dirArt) {
  char path_str[600], line[ADD_URL_MAX + 256];
  FILE *f;
  profileList = 0;
  snprintf(path_str, sizeof path_str, "%s/addons.txt", dirArt ? dirArt : ".");
  f = fopen(path_str, "r");
  if (!f) { printf("[addons] no %s\n", path_str); return 0; }
  nAddon = 0;
  while (nAddon < ADD_MAX && fgets(line, sizeof line, f)) {
    char *tab = strchr(line, '\t');
    char *end_pos;
    // TAB and not "|" as separator: addon names really contain "|" ("AIOStreams
    // | ElfHosted") and splitting at the first pipe corrupted the URL.
    if (!tab) continue;
    *tab = 0;
    end_pos = tab + 1 + strlen(tab + 1);
    while (end_pos > tab + 1 && (end_pos[-1] == '\n' || end_pos[-1] == '\r' || end_pos[-1] == ' ')) *--end_pos = 0;
    if (line[0] == '#' || !tab[1]) continue;
    // Third column (optional): 1 = provides streams. Missing means 1, so old
    // files keep working.
    addon[nAddon].source2 = 1;
    addon[nAddon].catalog = 1;
    addon[nAddon].subtitle = 0;
    addon[nAddon].meta = 1;
    { char *tab2 = strchr(tab + 1, '\t');
      if (tab2) {
        char *tab3;
        *tab2 = 0;
        tab3 = strchr(tab2 + 1, '\t');
        if (tab3) {
          char *tab4 = strchr(tab3 + 1, '\t');
          *tab3 = 0;
          if (tab4) { *tab4 = 0; addon[nAddon].subtitle = atoi(tab4 + 1); }
          addon[nAddon].catalog = atoi(tab3 + 1);
        }
        addon[nAddon].source2 = atoi(tab2 + 1);
      } }
    // ON. The file has no on/off column — whoever writes it is saying "use
    // these". This line was missing, and the entry was born with ativo=0 (the
    // array is static, zeroed): addons_query requires `ativo && fonte`, so NO
    // addon from the file was queried for sources, subtitles (fetchSubtitles
    // loop) or catalogs (addons_has_catalog) — they showed in the list and did
    // nothing. Nobody reported it only because the account list arrives right
    // after and replaces the file's on almost every device; people without an
    // account got nothing.
    addon[nAddon].active = 1;
    snprintf(addon[nAddon].nameBase, sizeof addon[nAddon].nameBase, "%s", line);
    baseNormalized(tab + 1, addon[nAddon].base, sizeof addon[nAddon].base);
    queryDaUrl(tab + 1, addon[nAddon].query, sizeof addon[nAddon].query);
    nAddon++;
  }
  fclose(f);
  updateNames();
  { int f = 0, k;
    for (k = 0; k < nAddon; k++) f += addon[k].source2;
    printf("[addons] %d configured, %d provide streams\n", nAddon, f); }
  return nAddon;
}

// Is the list that arrived EQUAL to the one in effect?
//
// Without this question, `remontar` was set every sync cycle just because the
// answer arrived — and it arrives every five minutes, identical. The result was
// a full discovery cycle (Trakt, all manifests, all catalogs) every five
// minutes, forever, with Home re-settling along. It also republished the
// catalog under anyone sitting on a title page.
static int listSame(const AddonRemote *new2, int n) {
  int i, k = 0;
  for (i = 0; i < n && k < ADD_MAX; i++) {
    char base[ADD_URL_MAX];
    if (!new2[i].url[0]) continue;
    baseNormalized(new2[i].url, base, sizeof base);
    if (k >= nAddon) return 0;
    if (strcmp(addon[k].base, base)) return 0;
    { char query[ADD_URL_MAX];
      queryDaUrl(new2[i].url, query, sizeof query);
      if (strcmp(addon[k].query, query)) return 0; }
    if (addon[k].active != (new2[i].active ? 1 : 0)) return 0;
    k++;
  }
  return k == nAddon;
}

int addons_set_list(const AddonRemote *new2, int n) {
  int i, accepted = 0;
  if (!new2 || n <= 0) {
    // Empty doesn't replace. See the header comment: an empty answer can't be
    // told apart from a deletion, and the difference between them is whether
    // the person is left with no sources at all.
    printf("[addons] account list came empty; keeping the local one (%d)\n", nAddon);
    return 0;
  }
  // NOTHING CHANGED: don't replace and report no change. Replacing would be
  // worse than useless — the loop below clears `sondado` and the manifest `id`,
  // so reapplying an identical list would throw away what the probe learned and
  // make the account's collections lose the addon URLs until the next read.
  if (listSame(new2, n)) return 0;
  for (i = 0; i < n && accepted < ADD_MAX; i++) {
    // TURNED-OFF addons go in too: they show in the list and can be turned back
    // on here. They just aren't queried (see ativoParaConsulta).
    if (!new2[i].url[0]) continue;
    // CLEAR THE WHOLE ENTRY, not just the fields the account carries.
    //
    // `id` (the manifest's) is only filled by the probe, and this loop never
    // touched it: on a second call — which happens every sync cycle — the slot
    // inherited the id of the addon that was BEFORE in that position, now with a
    // different base. addons_base_by_id then returned the WRONG base for that
    // id, and the users of that map are the account's collection sources
    // (collections.c): the folder opened another addon's catalog, or none.
    memset(&addon[accepted], 0, sizeof addon[accepted]);
    snprintf(addon[accepted].nameBase, sizeof addon[accepted].nameBase, "%s",
             new2[i].name_str[0] ? new2[i].name_str : "Addon");
    baseNormalized(new2[i].url, addon[accepted].base, sizeof addon[accepted].base);
    queryDaUrl(new2[i].url, addon[accepted].query, sizeof addon[accepted].query);
    // The account doesn't say what each addon provides; the manifest would, and
    // querying all at startup would cost one trip per addon. Assuming it
    // provides everything costs at most one extra empty query per title — the
    // opposite (assuming it doesn't) would hide real sources. Until the
    // manifest answers, assume it provides everything — including SUBTITLES,
    // which used to be 0 and contradicted the comment above. The effect of
    // subtitles=0 was worse than an extra query: fetchSubtitles skips addons
    // that don't declare subtitles, so on a synced account OpenSubtitles was
    // never queried and there were no subtitles at all.
    addon[accepted].source2 = 1;
    addon[accepted].catalog = 1;
    addon[accepted].subtitle = 1;
    addon[accepted].meta = 1;
    addon[accepted].probed = 0;
    addon[accepted].channelRead = 0; addon[accepted].nChannel = 0;
    addon[accepted].active = new2[i].active ? 1 : 0;
    accepted++;
  }
  if (accepted == 0) {
    printf("[addons] account came without usable addons; keeping the local list\n");
    return 0;
  }
  nAddon = accepted;
  updateNames();
  printf("[addons] %d from the account\n", nAddon);
  // SAY WHEN IT CUT. An addon that disappears without a log line can't be told
  // apart from one the account doesn't have.
  { int useful = 0, q;
    for (q = 0; q < n; q++) if (new2[q].url[0]) useful++;
    if (useful > accepted)
      printf("[addons] %d from the account left out: the app keeps at most %d\n",
             useful - accepted, ADD_MAX); }
  versionList++;
  return 1;
}

int addons_export(AddonRemote *out2, int max) {
  int i, k = 0;
  for (i = 0; i < nAddon && k < max; i++) {
    // The "(1)/(2)" suffix is UI only; don't write that generated name back to
    // the account, or the next sync piles up artificial nicknames.
    snprintf(out2[k].name_str, sizeof out2[k].name_str, "%s", addon[i].nameBase);
    // The account stores the manifest URL. Exporting only the base removed that
    // suffix and could overwrite a valid configuration on the next sync.
    if (snprintf(out2[k].url, sizeof out2[k].url, "%s/manifest.json%s",
                 addon[i].base, addon[i].query) >= (int)sizeof out2[k].url)
      continue;
    out2[k].active = addon[i].active;
    k++;
  }
  return k;
}

void addons_forget(void) {
  memset(addon, 0, sizeof addon);
  nAddon = 0;
  profileList = 0;
  versionList++;
  printf("[addons] list forgotten (left the account)\n");
}

int addons_n(void) { return nAddon; }
// Bumps on every LIST change (account, on/off, add, forget). Whoever queried
// sources with the old list redoes the query when it sees this change.
unsigned addons_version(void) { return versionList; }

// The manifest id ("com.frostview"), or "" while the probe hasn't read it. It's
// the prefix of the homeCatalogKey of this addon's catalogs — that's why
// rows.c's ghost pruning asks for it.
const char *addons_id_manifest(int i) {
  return (i >= 0 && i < nAddon) ? addon[i].id : "";
}
// Display name by manifest id; "" when no addon in the list has that id (addon
// removed, or probe hasn't read the manifest yet).
const char *addons_name_by_id(const char *id) {
  int i;
  if (!id || !id[0]) return "";
  for (i = 0; i < nAddon; i++) if (addon[i].id[0] && !strcmp(addon[i].id, id)) return addon[i].name_str;
  return "";
}

const char *addons_base(int i) {
  return (i >= 0 && i < nAddon) ? addon[i].base : "";
}

// Fourth column of addons.txt. Like the stream one, missing means 1 — old files
// keep working, they just make one extra query that may come back empty.
int addons_has_catalog(int i) {
  return (i >= 0 && i < nAddon) ? (addon[i].active && addon[i].catalog) : 0;
}
int addons_has_meta(int i) {
  return (i >= 0 && i < nAddon) ? (addon[i].active && addon[i].meta) : 0;
}

// MOST ADD-ONS DESCRIBE ONLY THEIR OWN TITLES, and the manifest says which. With a
// debrid key Torrentio declares "meta" for the type "other" and ids starting with
// "torbox", nothing else. Asked for tt1442437 anyway, it answered 404, for each show
// of Continue Watching, after every pause and skip: 155 times in one evening on
// Roro's C4 (2026-12-26). After that it answers 429 ("too many requests") to
// EVERYTHING, also to the film's own link, and a good source doesn't open.
int addons_meta_takes(int i, const char *kind, const char *id) {
  if (!addons_has_meta(i) || !id || !id[0]) return 0;
  if (kind && kind[0] && addon[i].metaKinds[0]) {
    char word[32];
    snprintf(word, sizeof word, " %s ", kind);
    if (!strcasestr(addon[i].metaKinds, word)) return 0;
  }
  if (!addon[i].metaIds[0]) return 1;
  for (const char *p = addon[i].metaIds + 1; *p;) {
    size_t n = strcspn(p, " ");
    if (n && !strncasecmp(p, id, n)) return 1;
    p += n;
    while (*p == ' ') p++;
  }
  return 0;
}

// The texts of the list `key` in [p, end), as " a b c ". Left empty when the list
// isn't there, is empty or doesn't fit: then nothing is ruled out.
static void wordsOf(const char *p, const char *end, const char *key, char *dst, size_t size) {
  char raw[512];
  size_t n = 0;
  dst[0] = 0;
  if (!js_raw(p, end, key, raw, sizeof raw) || raw[0] != '[') return;
  for (const char *q = raw + 1; (q = strchr(q, '"')) != NULL;) {
    const char *start = ++q;
    size_t len;
    while (*q && *q != '"') q++;
    if (!*q) break;
    len = (size_t)(q++ - start);
    if (!len) continue;
    if (memchr(start, ' ', len) || memchr(start, '\\', len) || n + len + 3 > size) { dst[0] = 0; return; }
    if (!n) dst[n++] = ' ';
    memcpy(dst + n, start, len);
    n += len;
    dst[n++] = ' ';
    dst[n] = 0;
  }
}
// Hands the answer to the list. A movie's or an episode's bad sources stay out of
// it (stream_set_found); a live channel's list goes in as it came. Returns how many
// sources are listed.
static int publishSources(const Stream *l, int n, int complete) {
  if (!strcmp(targetKind, "movie") || !strcmp(targetKind, "series"))
    return stream_set_found(l, n, complete);
  stream_set_list(l, n);
  return n;
}
AddState addons_state(void) {
  AddState e = atomic_load(&state);
  // The HTTP addons have answered, but JS plugins may still be reading
  // providers. Show the direct sources now and allow autoplay.
  if (atomic_exchange(&partialReady, 0)) {
    if (!pendId[0]) publishSources(partialResult, nPartial, 0);
    free(partialResult);
    partialResult = NULL;
    nPartial = 0;
  }
  // Publishes on the UI thread: no drawing sees a half-written list.
  if (threadLive && e != ADD_FETCHING) {
    pthread_join(thread, NULL);
    threadLive = 0;
    if (!pendId[0] && !publishSources(result, nResult, 1)) state = ADD_EMPTY;
    free(result); result = NULL; nResult = 0;
    if (pendId[0]) {
      char id[64], kind[16];
      snprintf(id, sizeof id, "%s", pendId);
      snprintf(kind, sizeof kind, "%s", pendKind);
      pendId[0] = 0;
      addons_fetch(id, kind);
      return ADD_FETCHING;
    }
    e = atomic_load(&state);
  }
  // The target is on its way via prefetch: collect when it arrives. If the
  // prefetch gave up or brought nothing, the real search starts here — the
  // request never hangs on "searching" because of a shortcut that didn't work.
  if (adopted && !threadLive) {
    Stream *l; int n;
    int r = source_cache_take(targetId, targetKind, &l, &n);
    if (r == FC_HIT) {
      adopted = 0;
      printf("[addons] %s: %d sources from prefetch\n", targetId, n);
      n = publishSources(l, n, 1);
      free(l);
      state = n ? ADD_READY : ADD_EMPTY;
      return atomic_load(&state);
    }
    if (r == FC_NOTHING) { adopted = 0; fireSearch(); }
    return ADD_FETCHING;
  }
  // Main search idle: the pending prefetch's turn, if any.
  if (e != ADD_FETCHING && !threadLive) source_cache_advance();
  return e;
}

int addons_busy(void) {
  return threadLive || adopted || atomic_load(&state) == ADD_FETCHING;
}

// --- tolerant JSON reading ------------------------------------------------- A
// full parser doesn't pay off here: the format is known and shallow, and what
// matters is never choking on a missing field. Each function returns what it
// found or nothing, and the caller decides.

static const char *skipsSpace(const char *p) {
  while (*p && (unsigned char)*p <= ' ') p++;
  return p;
}

// Copies the text value of "key" inside the object starting at `obj`, honouring
// escapes. Returns 1 if found.
static int fieldText(const char *obj, const char *endObj, const char *key2,
                      char *dst, size_t size) {
  char search[48];
  const char *p;
  size_t k = 0;
  snprintf(search, sizeof search, "\"%s\"", key2);
  p = strstr(obj, search);
  if (!p || p >= endObj) return 0;
  p = skipsSpace(p + strlen(search));
  if (*p != ':') return 0;
  p = skipsSpace(p + 1);
  if (*p != '"') return 0;
  p++;
  while (*p && *p != '"' && k + 1 < size) {
    if (*p == '\\' && p[1]) {
      p++;
      // \u..... becomes "?" on purpose: names are full of emoji and the text is
      // for display only. Decoding UTF-16 here would be work for nothing.
      if (*p == 'u') { p += 5; dst[k++] = ' '; continue; }
      if (*p == 'n' || *p == 't' || *p == 'r') { p++; dst[k++] = ' '; continue; }
    }
    dst[k++] = *p++;
  }
  dst[k] = 0;
  return k > 0;
}

// Finds the end of the JSON object starting at `p` (which points at '{').
static const char *endObject(const char *p) {
  int prof = 0, text = 0;
  for (; *p; p++) {
    if (text) { if (*p == '\\' && p[1]) p++; else if (*p == '"') text = 0; continue; }
    if (*p == '"') text = 1;
    else if (*p == '{') prof++;
    else if (*p == '}' && --prof == 0) return p + 1;
  }
  return p;
}

// --- legendas ---------------------------------------------------------------

static Subtitle legs[SUB_MAX];
static int nLegs;
static pthread_t threadSub;
static int threadSubLive, threadSubCreated, subStop;
static char subId[64], subKind[16], subFilename[512], subHash[64];
static uint64_t subSize;
static unsigned subGen, subVersion;
static pthread_mutex_t subLock = PTHREAD_MUTEX_INITIALIZER;
unsigned addons_subtitles_version(void) {pthread_mutex_lock(&subLock);unsigned v=subVersion;pthread_mutex_unlock(&subLock);return v;}

int addons_n_subtitles(void) {
  int n;
  pthread_mutex_lock(&subLock); n = nLegs; pthread_mutex_unlock(&subLock);
  return n;
}
int addons_subtitles_ready(void) {
  int r;
  pthread_mutex_lock(&subLock); r = !threadSubLive && subId[0]; pthread_mutex_unlock(&subLock);
  return r;
}
const Subtitle *addons_subtitle(int i) {
  const Subtitle *r = NULL;
  pthread_mutex_lock(&subLock);
  if (i >= 0 && i < nLegs) r = &legs[i];
  pthread_mutex_unlock(&subLock);
  return r;
}

static int requestChanged(unsigned gen) {
  int changed;
  pthread_mutex_lock(&subLock);
  changed = subStop || gen != subGen;
  pthread_mutex_unlock(&subLock);
  return changed;
}

static void episodeRequest(const char *id, int *season, int *episode2) {
  const char *p = strchr(id, ':');
  *season = *episode2 = 0;
  if (p) sscanf(p + 1, "%d:%d", season, episode2);
}

static void namesSubtitle(const char *obj, const char *end_pos,
                         char *file, size_t sizeFile,
                         char *release, size_t sizeRelease) {
  static const char *const names[] = {
    "subtitleFileName", "fileName", "filename", "name", "title"
  };
  static const char *const releases[] = {
    "movieReleaseName", "releaseName", "release"
  };
  file[0] = release[0] = 0;
  for (size_t i = 0; i < sizeof names / sizeof names[0]; i++)
    if (js_text(obj, end_pos, names[i], file, sizeFile)) break;
  for (size_t i = 0; i < sizeof releases / sizeof releases[0]; i++)
    if (js_text(obj, end_pos, releases[i], release, sizeRelease)) break;
  if (!file[0]) {
    char url[600];
    if (js_text(obj, end_pos, "url", url, sizeof url)) {
      const char *base = strrchr(url, '/');
      const char *ext;
      base = base ? base + 1 : url;
      ext = strrchr(base, '.');
      if (ext && (!strncasecmp(ext, ".srt", 4) || !strncasecmp(ext, ".ass", 4) ||
                  !strncasecmp(ext, ".ssa", 4) || !strncasecmp(ext, ".vtt", 4))) {
        size_t len = strcspn(base, "?#");
        if (len > 8 && len < sizeFile) {
          memcpy(file, base, len);
          file[len] = 0;
        }
      }
    }
  }
  if (!file[0] && release[0])
    snprintf(file, sizeFile, "%s", release);
}

static int episodeCorrect(const char *obj, const char *end_pos, int season, int episode2) {
  int t, e;
  if (season <= 0 || episode2 <= 0) return 1;
  t = (int)js_num(obj, end_pos, "season", -1);
  e = (int)js_num(obj, end_pos, "episode", -1);
  // Some old addons don't return the fields. When they do, they are
  // a guarantee: never show S2E3 in a search for S2E4.
  if ((t >= 0 && t != season) || (e >= 0 && e != episode2)) return 0;
  if (t >= 0 || e >= 0) return 1;
  // Some addons omit season/episode but return the episode in the file name.
  // Before, we accepted S02E03 in a search for S2E4 and then made up the S2E4
  // label from the request, hiding the error. If the name carries a verifiable
  // identity it must match; names without a marker are still accepted.
  { char names[2][256], low[256]; size_t i;
    namesSubtitle(obj, end_pos, names[0], sizeof names[0], names[1], sizeof names[1]);
    for (int k = 0; k < 2; k++) {
      for (i = 0; names[k][i] && i + 1 < sizeof low; i++)
        low[i] = (char)tolower((unsigned char)names[k][i]);
      low[i] = 0;
      for (i = 0; low[i]; i++) {
        int nt = -1, ne = -1;
        if (sscanf(low + i, "s%2de%2d", &nt, &ne) == 2 ||
            sscanf(low + i, "%2dx%2d", &nt, &ne) == 2)
          if (nt != season || ne != episode2) return 0;
      }
    }
  }
  return 1;
}

#define SUB_THREADS 4
#define SUB_BY_ADDON SUB_MAX
typedef struct {
  char id[64], kind[16], filename[512], hash[64];
  uint64_t size;
  unsigned gen;
  int indices[ADD_MAX], n, next;
  char *bodies[ADD_MAX];
  pthread_mutex_t lock;
} QuerySub;

static void *threadSubtitlesAddon(void *u) {
  QuerySub *c = u;
  for (;;) {
    int order, i;
    char url[ADD_REQUEST_URL_MAX];
    pthread_mutex_lock(&c->lock);
    order = c->next++;
    pthread_mutex_unlock(&c->lock);
    if (order >= c->n || requestChanged(c->gen)) return NULL;
    i = c->indices[order];
    { char resource[2048], extra[1792]="", encoded[1536];size_t used=0;
      if(c->hash[0]) {subtitle_url_encode(c->hash,encoded,sizeof encoded);used+=snprintf(extra+used,sizeof extra-used,"videoHash=%s",encoded);}
      if(c->size)used+=snprintf(extra+used,sizeof extra-used,"%svideoSize=%llu",used?"&":"",(unsigned long long)c->size);
      if(c->filename[0]) {subtitle_url_encode(c->filename,encoded,sizeof encoded);snprintf(extra+used,sizeof extra-used,"%sfilename=%s",used?"&":"",encoded);}
      snprintf(resource, sizeof resource, "/subtitles/%s/%s%s%s.json", c->kind, c->id,extra[0]?"/":"",extra);
      if (!addons_build_url(i, resource, url, sizeof url)) continue; }
    c->bodies[order] = net_download(url, 20);
  }
}

static void *fetchSubtitles(void *u) {
  (void)u;
  for (;;) {
    Subtitle *found = calloc(SUB_MAX, sizeof *found);
    Subtitle *byAddon[ADD_MAX] = {0};
    int count[ADD_MAX] = {0};
    QuerySub c = {0};
    char id[64], kind[16];
    unsigned gen;
    int nFound = 0, season, episode2, i, k;

    if (!found) {
      pthread_mutex_lock(&subLock);
      threadSubLive = 0;
      pthread_mutex_unlock(&subLock);
      return NULL;
    }

    pthread_mutex_lock(&subLock);
    if (subStop) { threadSubLive = 0; pthread_mutex_unlock(&subLock); free(found); return NULL; }
    snprintf(id, sizeof id, "%s", subId);
    snprintf(kind, sizeof kind, "%s", subKind);
    gen = subGen;
    snprintf(c.filename,sizeof c.filename,"%s",subFilename);
    snprintf(c.hash,sizeof c.hash,"%s",subHash);c.size=subSize;
    pthread_mutex_unlock(&subLock);
    episodeRequest(id, &season, &episode2);

    snprintf(c.id, sizeof c.id, "%s", id);
    snprintf(c.kind, sizeof c.kind, "%s", kind);
    c.gen = gen;
    for (i = 0; i < nAddon; i++)
      if (addon[i].active && addon[i].subtitle) c.indices[c.n++] = i;
    pthread_mutex_init(&c.lock, NULL);
    if (c.n) {
      pthread_t threads[SUB_THREADS];
      int made_ones = 0;
      for (i = 0; i < c.n && i < SUB_THREADS; i++)
        if (pthread_create(&threads[made_ones], NULL, threadSubtitlesAddon, &c) == 0) made_ones++;
      if (!made_ones) threadSubtitlesAddon(&c);
      for (i = 0; i < made_ones; i++) pthread_join(threads[i], NULL);
    }
    pthread_mutex_destroy(&c.lock);

    if (!requestChanged(gen)) for (i = 0; i < c.n; i++) {
      const char *p = c.bodies[i] ? js_array(c.bodies[i], NULL, "subtitles") : NULL;
      if (!p) continue;
      int capacity=0;
      for(const char *q=p;q && capacity<SUB_BY_ADDON;q=js_next(js_end(q)))capacity++;
      byAddon[i] = calloc(capacity?capacity:1,sizeof(Subtitle));
      if (!byAddon[i]) continue;
      for(const char *q=p;q && count[i]<capacity;q=js_next(js_end(q))) {
        const char *f=js_end(q);Subtitle *d=&byAddon[i][count[i]];
        char raw[256]="";memset(d,0,sizeof *d);
        if(!episodeCorrect(q,f,season,episode2) ||
           !js_text_root_em(q,f,"url",d->url,sizeof d->url) || !d->url[0] || strlen(d->url)>=sizeof d->url-1)continue;
        js_text_root_em(q,f,"id",d->id,sizeof d->id);
        js_text_root_em(q,f,"lang",raw,sizeof raw);
        if(!raw[0])js_text_root_em(q,f,"language",raw,sizeof raw);
        subtitle_language(raw,d->id,d->lang,sizeof d->lang);
        if(!d->id[0]) { uint32_t hash=0;for(const unsigned char *u=(const unsigned char *)d->url;*u;u++)hash=hash*31+*u;
          int64_t signedHash=(int32_t)hash;snprintf(d->id,sizeof d->id,"%s-%lld",raw[0]?raw:"unk",(long long)(signedHash<0?-signedHash:signedHash)); }
        subtitle_headers(q,f,d->headers,sizeof d->headers);
        namesSubtitle(q,f,d->file,sizeof d->file,d->release,sizeof d->release);
        if(!d->file[0] && strchr(d->id,'.'))snprintf(d->file,sizeof d->file,"%s",d->id);
        d->fps=js_num(q,f,"fps",0);
        if(d->fps<=0)d->fps=js_num(q,f,"frameRate",0);
        if(d->fps<=0)d->fps=js_num(q,f,"fpsMilli",0)/1000.0;
        if(d->fps<15 || d->fps>120)d->fps=0;
        snprintf(d->provider,sizeof d->provider,"%s",addon[c.indices[i]].name_str);
        snprintf(d->label2,sizeof d->label2,"%s",lang_name(d->lang)); // i18n-ok: fetch thread, i18n() isn't safe here; tracks.c translates when drawing
        int duplicate=0;
        for(int j=0;j<count[i];j++)if(!strcmp(d->url,byAddon[i][j].url) && !strcasecmp(d->lang,byAddon[i][j].lang)){duplicate=1;break;}
        if(!duplicate)count[i]++;
      }
      printf("[subtitles] %s: %d result(s)\n", addon[c.indices[i]].name_str, count[i]);
    }
    // The Enhanced merges by addon order; the menu sorts each language by ID.
    for(i=0;i<c.n && nFound<SUB_MAX;i++)
      for(k=0;k<count[i] && nFound<SUB_MAX;k++)found[nFound++]=byAddon[i][k];
    for (i = 0; i < c.n; i++) { free(byAddon[i]); free(c.bodies[i]); }

    pthread_mutex_lock(&subLock);
    if (subStop) { threadSubLive = 0; pthread_mutex_unlock(&subLock); free(found); return NULL; }
    if (gen != subGen) { pthread_mutex_unlock(&subLock); free(found); continue; }
    memcpy(legs, found, (size_t)nFound * sizeof *found);
    nLegs = nFound;subVersion++;
    threadSubLive = 0;
    pthread_mutex_unlock(&subLock);
    free(found);
    printf("[subtitles] %s: %d\n", id, nFound);
    fflush(stdout);
    return NULL;
  }
}


// ------------------------------------------------------------ lista e sonda

int addons_active(int i)   { return (i >= 0 && i < nAddon) ? addon[i].active : 0; }
int addons_probed(int i) { return (i >= 0 && i < nAddon) ? addon[i].probed : 0; }
int addons_catalogs_channel(int i, AddCatChannel *out2, int max) {
  int k;
  if (i < 0 || i >= nAddon || !addon[i].channelRead) return -1;
  for (k = 0; k < addon[i].nChannel && k < max; k++) out2[k] = addon[i].channel[k];
  return k;
}
const char *addons_name(int i) {
  return (i >= 0 && i < nAddon) ? addon[i].name_str : "";
}
int addons_provides(int i, int what) {
  if (i < 0 || i >= nAddon) return 0;
  if (what == ADD_CATALOG) return addon[i].catalog;
  if (what == ADD_STREAM)   return addon[i].source2;
  return addon[i].subtitle;
}
int addons_toggle(int i) {
  if (i < 0 || i >= nAddon) return 0;
  addon[i].active = !addon[i].active;
  versionList++;
  printf("[addons] %s: %s\n", addon[i].name_str, addon[i].active ? "on" : "off");
  fflush(stdout);
  return addon[i].active;
}

// ADDS ONE ADDON, without going through addons_set_list.
//
// WHY NOT REUSE addons_set_list: it REBUILDS the whole list, which clears
// `sondado` and the manifest `id` of ALL addons — including ones already probed
// and unrelated to the install. The manifest id is the key the account's
// collections use (addons_base_by_id), so losing it makes a collection open
// empty until the next probe. It also logs "[addons] N from the account", which
// would be a lie for a list that came from the guide.
//
// Capabilities start ASSUMED as in the file loader (sources and catalog yes,
// subtitles no) with `sondado` at 0: the manifest probe corrects them later,
// and until then assuming costs an empty query.
//
// Returns 1 if added, 0 if the list is full or the addon already exists.
// Compared by NORMALIZED base, not the raw URL: "<base>", "<base>/" and
// "<base>/manifest.json" are the same addon.
int addons_add(const char *name_str, const char *urlManifest) {
  char new2[ADD_URL_MAX], query[ADD_URL_MAX];
  int i;
  if (!urlManifest || !*urlManifest) return 0;
  if (nAddon >= ADD_MAX) {
    printf("[addons] didn't fit: the list already has %d\n", ADD_MAX);
    fflush(stdout);
    return 0;
  }
  baseNormalized(urlManifest, new2, sizeof new2);
  queryDaUrl(urlManifest, query, sizeof query);
  if (!new2[0]) return 0;
  for (i = 0; i < nAddon; i++) {
    char base[ADD_URL_MAX];
    baseNormalized(addon[i].base, base, sizeof base);
    if (!strcmp(base, new2) && !strcmp(addon[i].query, query)) {
      printf("[addons] already installed: %s\n", addon[i].name_str);
      fflush(stdout);
      return 0;
    }
  }
  memset(&addon[nAddon], 0, sizeof addon[nAddon]);
  snprintf(addon[nAddon].nameBase, sizeof addon[nAddon].nameBase, "%s",
           name_str && *name_str ? name_str : new2);
  snprintf(addon[nAddon].base, sizeof addon[nAddon].base, "%s", new2);
  snprintf(addon[nAddon].query, sizeof addon[nAddon].query, "%s", query);
  addon[nAddon].source2 = 1;
  addon[nAddon].catalog = 1;
  addon[nAddon].meta = 1;
  addon[nAddon].subtitle = 0;
  addon[nAddon].active = 1;
  addon[nAddon].probed = 0;
  addon[nAddon].channelRead = 0; addon[nAddon].nChannel = 0;
  nAddon++;
  updateNames();
  versionList++;
  printf("[addons] installed by the guide: %s (%s)\n",
         addon[nAddon - 1].name_str, new2);
  fflush(stdout);
  return 1;
}

// MANIFEST PROBE. Until it answers, the app assumes every addon provides
// everything — and that guess costs at most an empty query. The manifest tells
// the truth, and that's what the screen shows: without it the list could only
// repeat the guess, which is the same as saying nothing.
//
// Runs on its own thread and ONCE per list: it's N trips, and doing them at
// startup would delay the first screen per configured addon.
static pthread_t threadProbe;
static int probeLive;

static void capabilitiesOfManifest(int i, const char *body_text) {
  const char *r = strstr(body_text, "\"resources\"");
  int cat = 0, str = 0, sub = 0, meta = 0;
  // THE ID AND NAME COME FIRST, BEFORE ANY EARLY RETURN.
  //
  // They were at the end of the function, after three `return`s that depend on
  // "resources" — a field the protocol requires but real addons sometimes omit
  // or write in a way this reader can't reach. In that case the addon stayed
  // FOREVER without an id, addons_base_by_id returned "" and the account's
  // collection folders opened with no rows (issue #10). Capabilities remain an
  // optimistic guess when the field can't be read, which is what `sondado`
  // distinguishes.
  // The ROOT "id", not the first "id" in the document: a Stremio manifest also
  // has "id" inside catalogs[] and behaviorHints. See js_text_root in js.h,
  // where this reader lives now — TMDB needed the same. The HOST, redacted,
  // BEFORE the rest. Without it you can't tell where an addon talks from, and
  // "from where?" is the first question when an addon works on one device and
  // not another. The path is left out because credentials travel in it —
  // Xperience embeds a JWT there; see net_url_public in net.h.
  { char sec[120];
    printf("[addons] %s: de %s\n", addon[i].name_str,
           net_url_public(addons_base(i), sec, sizeof sec)); }
  if (js_text_root(body_text, "id", addon[i].id, sizeof addon[i].id))
    printf("[addons] %s: id do manifesto = %s\n", addon[i].name_str, addon[i].id);
  // js_text_root, not js_text: exactly the same trap the comment above
  // describes for "id", repeated in the next statement. A Stremio manifest also
  // has "name" inside each catalogs[], and the loose reader takes the FIRST in
  // the document. Bingecat declares a catalog called "search" and the whole
  // addon became "search" — in the log, the Settings rows sheet and anywhere
  // that shows where a row came from.
  { char name_str[64];
    if (js_text_root(body_text, "name", name_str, sizeof name_str) && name_str[0]) {
      size_t size = strlen(name_str);
      // The configured nickname can distinguish two instances: "AIOStreams |
      // Original language" and "AIOStreams | PT-BR". The manifest's short name
      // must not erase that. Generic or wrong names, like the old "search", are
      // corrected by the manifest.
      if (!addon[i].nameBase[0] || !strcmp(addon[i].nameBase, "Addon") ||
          !strcmp(addon[i].nameBase, "search") ||
          strncmp(addon[i].nameBase, name_str, size) ||
          (addon[i].nameBase[size] && addon[i].nameBase[size] != ' ' &&
           addon[i].nameBase[size] != '|'))
        snprintf(addon[i].nameBase, sizeof addon[i].nameBase, "%s", name_str);
      updateNames();
    } }
  // CHANNEL CATALOGS, before the early "resources" return: a manifest without
  // readable resources still declares catalogs[], and the guide needs them.
  { const char *p = js_array(body_text, NULL, "catalogs");
    addon[i].nChannel = 0;
    while (p && addon[i].nChannel < ADD_CHANNEL_MAX) {
      const char *f = js_end(p);
      AddCatChannel c;
      memset(&c, 0, sizeof c);
      js_text(p, f, "type", c.kind, sizeof c.kind);
      js_text(p, f, "id",   c.id,   sizeof c.id);
      js_text_root_em(p, f, "name", c.name_str, sizeof c.name_str);
      if (c.id[0] && (!strcasecmp(c.kind, "channel") || !strcasecmp(c.kind, "tv") ||
                      !strcasecmp(c.kind, "channels") || !strcasecmp(c.kind, "live") ||
                      !strcasecmp(c.kind, "iptv")))
        addon[i].channel[addon[i].nChannel++] = c;
      p = js_next(f);
    }
    addon[i].channelRead = 1; }
  if (!r) {
    printf("[addons] %s: manifest without readable \"resources\"; capabilities are assumed\n",
           addon[i].name_str);
    fflush(stdout);
    return;
  }
  // Skip the KEY and go to the value. MEASURED on the TV: js_end on the quote
  // of "resources" returns the same pointer, the span came out empty and EVERY
  // addon became catalog=0 stream=0 subtitles=0 — the first source search
  // (before the probe) found 38, and from the second on no addon was queried.
  r = strchr(r + 11, ':');
  if (!r) return;
  r++;
  while (*r == ' ' || *r == '\n' || *r == '\t') r++;
  // The field takes two forms in the Stremio protocol: a list of strings
  // ("catalog") and a list of objects ({"name":"stream",...}). Looking for the
  // bare NAME covers both without writing two parsers.
  //
  // CASE-INSENSITIVE (#83): some manifests use "Stream"/"Catalog". A
  // case-sensitive strstr marked stream=0 and the addon vanished from the
  // sources sheet.
  { const char *end_pos = js_end(r);
    if (!end_pos) end_pos = body_text + strlen(body_text);
    { size_t n = (size_t)(end_pos - r);
      char *span = malloc(n + 1);
      size_t k;
      if (!span) return;
      memcpy(span, r, n); span[n] = 0;
      for (k = 0; k < n; k++)
        span[k] = (char)tolower((unsigned char)span[k]);
      cat = strstr(span, "catalog")   != NULL;
      str = strstr(span, "stream")    != NULL;
      sub = strstr(span, "subtitles") != NULL;
      meta = strstr(span, "meta")     != NULL;
      free(span); }
    // Whose details it knows. The short form ("meta") says nothing: all of them.
    addon[i].metaKinds[0] = addon[i].metaIds[0] = 0;
    for (const char *p = memchr(r, '{', (size_t)(end_pos - r)); p && p < end_pos;) {
      const char *f = js_end(p);
      char name_str[24];
      if (js_text_root_em(p, f, "name", name_str, sizeof name_str) && !strcasecmp(name_str, "meta")) {
        wordsOf(p, f, "types", addon[i].metaKinds, sizeof addon[i].metaKinds);
        wordsOf(p, f, "idPrefixes", addon[i].metaIds, sizeof addon[i].metaIds);
        break;
      }
      p = f < end_pos ? memchr(f, '{', (size_t)(end_pos - f)) : NULL;
    } }
  addon[i].catalog = cat;
  addon[i].source2    = str;
  addon[i].subtitle  = sub;
  addon[i].meta     = meta;
  addon[i].probed  = 1;
  printf("[addons] %s: catalog=%d stream=%d subtitle=%d\n",
         addon[i].name_str, cat, str, sub);
  fflush(stdout);
}

// UNIFIED WITH DISCOVERY'S MANIFEST CACHE (discovery.c: maniCache).
//
// Before, this probe downloaded manifest.json on its own, not knowing that
// discovery (desc_start/desc_repeat) had often just downloaded the SAME
// manifest for the same list version — two identical GETs, sometimes in the
// same startup round. `desc_manifest_cache_get` first skips the download when
// discovery already did the work; `_store` at the end leaves the body for
// discovery to reuse if it asks later (same url + same addons_version()).
//
// THREAD: still the probe's own thread (threadProbe). The cache itself is
// protected by a lock inside discovery.c (maniLock) — both public functions
// take and release it themselves, so calling from here, on a different thread
// from discovery's, is safe by construction. No network
// happens inside the lock: just a memcpy of a small buffer.
static void *probe(void *u) {
  int i;
  unsigned version = addons_version();
  (void)u;
  for (i = 0; i < nAddon; i++) {
    char url[ADD_REQUEST_URL_MAX], *body_text;
    if (addon[i].probed) continue;
    if (!addons_build_url(i, "/manifest.json", url, sizeof url)) continue;
    body_text = desc_manifest_cache_get(url, version);
    if (body_text) {
      printf("[addons] %s: manifest from the discovery cache (no network)\n", addon[i].name_str);
    } else {
      body_text = net_download(url, 12);
      if (!body_text) {
        // No answer does NOT become "provides nothing": a good addon would be
        // wiped from the list by a network failure. It stays as it was, to be
        // probed.
        printf("[addons] manifest without reply: %s\n", addon[i].name_str);
        continue;
      }
      // Leaves the copy for discovery if it asks later. Doesn't take ownership
      // of `corpo`: the probe still owns it and frees it below, as always.
      desc_manifest_cache_store(url, version, body_text);
    }
    capabilitiesOfManifest(i, body_text);
    free(body_text);
  }
  probeLive = 0;
  return NULL;
}

void addons_manifest_read(int i, const char *body_text) {
  if (i < 0 || i >= nAddon || !body_text || !*body_text) return;
  capabilitiesOfManifest(i, body_text);
}

void addons_probe_manifests(void) {
  if (probeLive || nAddon <= 0) return;
  probeLive = 1;
  if (pthread_create(&threadProbe, NULL, probe, NULL) != 0) probeLive = 0;
  else pthread_detach(threadProbe);
}

void addons_subtitles_restart(void) {
  char id[64], tp[16],filename[512],hash[64];uint64_t size;
  pthread_mutex_lock(&subLock);
  snprintf(filename,sizeof filename,"%s",subFilename);snprintf(hash,sizeof hash,"%s",subHash);size=subSize;
  snprintf(id, sizeof id, "%s", subId);
  snprintf(tp, sizeof tp, "%s", subKind);
  // Clearing the target is what disarms the "same request" guard just below;
  // the new generation makes the live thread, if any, discard what it had
  // collected.
  subId[0] = 0; subKind[0] = 0;
  nLegs = 0;
  subGen++;
  pthread_mutex_unlock(&subLock);
  if (id[0]) addons_fetch_subtitles_source(id,tp[0]?tp:"movie",filename,hash,size);
}

void addons_fetch_subtitles(const char *imdb,const char *kind) {
  addons_fetch_subtitles_source(imdb,kind,NULL,NULL,0);
}
void addons_fetch_subtitles_source(const char *imdb,const char *kind,
    const char *filename,const char *hash,uint64_t size) {
  int series2, join = 0;
  char id[64], tp[16];
  if (!nAddon || !imdb || !*imdb) return;
  series2 = kind && !strcmp(kind, "series");
  if (series2 && !strchr(imdb, ':'))
    snprintf(id, sizeof id, "%s:1:1", imdb);
  else
    snprintf(id, sizeof id, "%s", imdb);
  snprintf(tp, sizeof tp, "%s", series2 ? "series" : "movie");

  pthread_mutex_lock(&subLock);
  int same=!strcmp(id,subId) && !strcmp(tp,subKind);
  int sourceChanged=filename && (strcmp(filename,subFilename) || strcmp(hash?hash:"",subHash) || size!=subSize);
  if(same && !sourceChanged && (threadSubLive || nLegs>0)) {
    pthread_mutex_unlock(&subLock);
    return;
  }
  if(!same || filename) {
    snprintf(subFilename,sizeof subFilename,"%s",filename?filename:"");
    snprintf(subHash,sizeof subHash,"%s",hash?hash:"");subSize=size;
  }
  snprintf(subId, sizeof subId, "%s", id);
  snprintf(subKind, sizeof subKind, "%s", tp);
  subGen++;subVersion++;
  nLegs = 0;
  if (threadSubLive) { pthread_mutex_unlock(&subLock); return; }
  join = threadSubCreated;
  pthread_mutex_unlock(&subLock);

  if (join) pthread_join(threadSub, NULL);
  pthread_mutex_lock(&subLock);
  threadSubCreated = 0;
  subStop = 0;
  threadSubLive = 1;
  if (pthread_create(&threadSub, NULL, fetchSubtitles, NULL) != 0) threadSubLive = 0;
  else threadSubCreated = 1;
  pthread_mutex_unlock(&subLock);
}

// ONE THREAD PER SOURCE ADDON.
//
// MEASURED ON THE TV, in the owner's session: 16.5 s between opening the title
// and having a source chosen (detail_open 51098 -> source chosen 67659). The
// queries were SERIAL with a 25 s timeout each; one slow addon delays all the
// others, and the screen shows "searching" the whole time.
//
// Addons are independent and `extrair` only writes to the bucket it gets, so
// each reads into its own. ORDER is preserved when merging: it decides which
// source autoplay sees first, and changing the order would change the chosen
// source.
//
// FOUR ON TIZEN TOO. In 1.3.4-rc1 it was 2 there (#72): the theory was that the
// threads/Workers froze the main thread. The data refuted it — the cause was
// image decoding, and with that off the main thread rc1 was smooth with the
// same addons. What was left of 2 threads was the side effect: with six addons
// and one stuck at 25 s, the source list only closed on the third round ("some
// streams take a very long time to open, especially the first time", rawldon on
// rc1). The network thread spends its life waiting on the socket; it isn't what
// costs.
// NV_ADD_THREADS via -D: the comparison build for #80 (rawldon: "v1.3.4, now
// it's back to freezing") goes back to 2 on Tizen to isolate whether this was
// it.
#ifdef NV_ADD_THREADS
#define ADD_THREADS NV_ADD_THREADS
#elif defined(__EMSCRIPTEN__)
// 2 ON TIZEN (1.3.5): rc1 (2 threads) was "smooth" on the AU7000 and 1.3.4 (4
// threads, together with the 3-frame GIF) froze again (#80). Which of the two
// it was isn't proven; both go back to rc1's value and the [browser] longtask
// is what tells them apart.
#define ADD_THREADS 2
#else
#define ADD_THREADS 4
#endif

typedef struct {
  int    idx;                 // qual addon
  Stream *found;
  int    n;
  int    answered;           // 1 = a body came (even with 0 sources)
  int    reconfigure;        // addon retornou um aviso no lugar de um video
} BucketSource;

// WHAT THE LAST REAL SEARCH SAW, so the empty sources sheet can say the cause
// (B6/#107 and D5). The sheet only said "No direct source available", and three
// different situations gave that same sentence:
// - id 1504 (#107): 4 source addons queried, all 4 answered
// {"streams":[]} (14 bytes) — the title doesn't exist in them;
// - id 1220 (rep. 22 §2): the account has 2 addons and NONE declares stream —
//   there was
// nobody to ask;
// - addon down (FrostView with 408, 18/09): "no answer". Each one calls for a
//   different action from the person on the couch (wait, install an addon,
//   reload), and the single sentence didn't say which.
//
// Written by the `buscar` thread BEFORE the atomic_store of `estado`, read by
// the UI after it sees the state change: the same order that already publishes
// `resultado`.
// `valido` = 0 when the list came from cache/prefetch (unknown who answered) —
// then the sheet falls back to the generic sentence.
typedef struct {
  int valid;
  int installed, withSource, onWithSource;   // from the list
  int queried, replied, noReply, withSources;   // from the query
  char mute[64], empty[64], reconfigure[64];
} Summary;
static Summary summary;

// ONE WHOLE QUERY, with everything its threads share. It used to be a handful of
// statics (buckets, nextBucket, targetId, targetKind), which tied the module to
// ONE query at a time: prefetching the guide neighbours (source_cache.c) needs to
// query without touching the real search's target, so the state now travels here
// and each query has its own. The lock is per query too: two queries at once don't
// contend for anything.
typedef struct {
  const char *id, *kind, *kindAlt;
  BucketSource *buckets;
  int nBuckets, nextBucket;
  int (*cancelled)(void *);   // NULL = never cancels
  void *ctx;
  pthread_mutex_t lock;
} Query;

// THE CHANNEL TYPE NAME THE ADDON'S MANIFEST USES: "tv", "channel" or NULL
// (manifest not read, or no channel catalog). Comes from catalogs[], which
// capabilitiesOfManifest already stores for the guide: FrostView declares
// "channel", IPTV Bridge and Meu Futebol "tv". Returns the literal, never the
// addon field, because the reading thread holds no lock.
static const char *kindChannelDeclared(int i) {
  int k;
  if (i < 0 || i >= nAddon || !addon[i].channelRead) return NULL;
  for (k = 0; k < addon[i].nChannel; k++) {
    if (!strcasecmp(addon[i].channel[k].kind, "channel")) return "channel";
    if (!strcasecmp(addon[i].channel[k].kind, "tv")) return "tv";
  }
  return NULL;
}

static int containsNoBox(const char *text, const char *span) {
  size_t n = strlen(span);
  if (!text || !n) return 0;
  for (; *text; text++)
    if (!strncasecmp(text, span, n)) return 1;
  return 0;
}

static int noticeConfigStale(const Stream *s) {
  return s && (containsNoBox(s->label2, "OBSOLETE CONFIGURATION") ||
               containsNoBox(s->title_text, "OBSOLETE CONFIGURATION") ||
               containsNoBox(s->description, "OBSOLETE CONFIGURATION"));
}

static int filterNotices(Stream *sources, int n, int *reconfigure) {
  int i, k = 0;
  for (i = 0; i < n; i++) {
    if (noticeConfigStale(&sources[i])) {
      *reconfigure = 1;
      continue;
    }
    if (k != i) sources[k] = sources[i];
    k++;
  }
  return k;
}

static void *threadSources(void *u) {
  Query *c = u;
  for (;;) {
    int my, i, n;
    char url[ADD_REQUEST_URL_MAX], *body_text;
    const char *t1, *t2;
    Stream *found;
    pthread_mutex_lock(&c->lock);
    if (c->nextBucket >= c->nBuckets) { pthread_mutex_unlock(&c->lock); return NULL; }
    my = c->nextBucket++;
    pthread_mutex_unlock(&c->lock);
    // Cancellation between one addon and the next: the download in progress
    // isn't interrupted (libcurl), but the next one doesn't even start.
    if (c->cancelled && c->cancelled(c->ctx)) continue;
    i = c->buckets[my].idx;
    // THE NAME THE MANIFEST DECLARES GOES FIRST (issue #112). See
    // kindChannelDeclared: FrostView declares "channel" and the app asked for
    // "tv" first, spending a whole trip per channel opened just to get the
    // empty list that now triggers the second name right below.
    { const char *dec = c->kindAlt && c->kindAlt[0] ? kindChannelDeclared(i) : NULL;
      t1 = c->kind; t2 = c->kindAlt;
      if (dec && !strcmp(dec, c->kindAlt)) { t1 = c->kindAlt; t2 = c->kind; } }
    { char resource[160];
      snprintf(resource, sizeof resource, "/stream/%s/%s.json", t1, c->id);
      if (!addons_build_url(i, resource, url, sizeof url)) continue; }
    // 12 s and not 25: with addons in parallel the timeouts no longer add up,
    // but it's still how long the owner waits for the slowest.
    body_text = net_download(url, 12);
    found = NULL; n = 0;
    if (body_text) n = stream_extract(body_text, addon[i].name_str, &found);
    if (n > 0) n = filterNotices(found, n, &c->buckets[my].reconfigure);
    // LIVE CHANNELS HAVE TWO TYPE NAMES IN THE PROTOCOL, and different addons
    // use different names.
    //
    // MEASURED on 18/09 against the addon from a report ("channel shows in the
    // guide and doesn't open", with "Could not open the source" on screen):
    // /stream/tv/meufutebol:premiereclubes.json       -> 200
    // /stream/channel/meufutebol:premiereclubes.json  -> 404 Its manifest
    // declares "types":["tv"]. The app ALWAYS asked for "channel" (app.c), so
    // the answer was 404, "no answer", no source, and the error showed without
    // the player ever trying.
    //
    // Swapping "channel" for "tv" only moves the bug to whoever uses the other
    // name. So the SECOND name is asked of the addon that brought no source
    // with the first — AND "BROUGHT NONE" INCLUDES THE EMPTY LIST, not just no
    // answer (issue #112). MEASURED on 22/09 with curl against FrostView TV,
    // manifest "types":["channel"]:
    // /stream/tv/cs:channel:axn.json       -> 200 {"streams":[]}  (14 bytes)
    // /stream/channel/cs:channel:axn.json  -> 200 with 4 sources The empty 200
    // got past the old `if (!corpo)`, the second name was never asked and EVERY
    // FrostView channel gave "no source works" — on both targets, because this
    // path has no platform branch (the #112 log is from a Samsung, but the URL
    // is built the same on LG). With and without
    // Origin: null and User-Agent the answer is the same, byte for byte.
    if (n <= 0 && t2 && t2[0] && !(c->cancelled && c->cancelled(c->ctx))) {
      char *alt;
      { char resource[160];
        snprintf(resource, sizeof resource, "/stream/%s/%s.json", t2, c->id);
        if (!addons_build_url(i, resource, url, sizeof url)) continue; }
      alt = net_download(url, 12);
      if (alt) {
        Stream *a2 = NULL;
        int n2 = stream_extract(alt, addon[i].name_str, &a2);
        if (n2 > 0) n2 = filterNotices(a2, n2, &c->buckets[my].reconfigure);
        // The second only replaces the first when it brings sources, or when
        // the first didn't even answer: a 404 on the second name doesn't erase
        // the first's "answered empty", which is what the error message will
        // cite.
        if (n2 > 0 || !body_text) {
          free(found); free(body_text);
          found = a2; n = n2; body_text = alt;
          printf("[addons] %s: answered as \"%s\" (not as \"%s\")\n",
                 addon[i].name_str, t2, t1);
        } else { free(a2); free(alt); }
      }
    }
    if (!body_text) { free(found); printf("[addons] %s: no reply\n", addon[i].name_str); continue; }
    c->buckets[my].answered = 1;
    c->buckets[my].n = n;
    c->buckets[my].found = found;
    printf("[addons] %s: %d sources (%u bytes)\n",
           addon[i].name_str, c->buckets[my].n, (unsigned)strlen(body_text));
    // SHORT ANSWER WITHOUT SOURCES GOES TO THE LOG. Log 1504 had "Torrentio TB:
    // 0 sources (75 bytes)": 75 bytes isn't {"streams":[]} (14), and it's
    // probably the addon saying why (invalid debrid key, limit) — but the log
    // didn't keep the text. Up to 200 bytes because above that it's a real list
    // the parser refused, and what's missing there is something else; 80 bytes
    // fit an addon error message. An addon body doesn't carry its key (it goes
    // in the URL path, which isn't printed here); line breaks become spaces to
    // keep it on one line.
    if (c->buckets[my].n == 0 && c->buckets[my].reconfigure)
      printf("[addons] %s: server asked for reconfiguration\n", addon[i].name_str);
    else if (c->buckets[my].n == 0 && strlen(body_text) <= 200) {
      char sample[81];
      size_t k;
      snprintf(sample, sizeof sample, "%s", body_text);
      for (k = 0; sample[k]; k++)
        if ((unsigned char)sample[k] < ' ') sample[k] = ' ';
      printf("[addons] %s: reply without sources: %s\n", addon[i].name_str, sample);
    }
    free(body_text);
  }
}

// The second live channel type name; "" for the rest. See threadSources.
static const char *kindAlternative(const char *kind) {
  if (!strcmp(kind, "tv"))      return "channel";
  if (!strcmp(kind, "channel")) return "tv";
  return "";
}

static int run_query(const char *id, const char *kind, const char *base, int threads,
                     int (*cancelled)(void *), void *ctx, Stream **out2,
                     Summary *rs) {
  Query c;
  Stream *found = NULL;
  int n = 0, i, q;
  *out2 = NULL;
  if (!id || !*id || !kind || !*kind || nAddon <= 0) return 0;
  memset(&c, 0, sizeof c);
  c.id = id; c.kind = kind; c.kindAlt = kindAlternative(kind);
  c.cancelled = cancelled; c.ctx = ctx;
  pthread_mutex_init(&c.lock, NULL);
  c.buckets = calloc((size_t)nAddon, sizeof(BucketSource));
  if (c.buckets) {
    // ONLY THE ORIGIN ADDON, when it's known. Compared by normalized base —
    // "<base>" and "<base>/manifest.json" are the same addon.
    if (base && *base) {
      char target[ADD_URL_MAX], mine[ADD_URL_MAX];
      baseNormalized(base, target, sizeof target);
      for (i = 0; i < nAddon; i++) {
        if (!addon[i].active || !addon[i].source2) continue;
        baseNormalized(addon[i].base, mine, sizeof mine);
        if (!strcmp(mine, target)) c.buckets[c.nBuckets++].idx = i;
      }
    }
    // No known origin, or an origin that's no longer in the list: all of them,
    // as always. Better to ask too many than nobody.
    if (c.nBuckets == 0)
      for (i = 0; i < nAddon; i++)
        if (addon[i].active && addon[i].source2) c.buckets[c.nBuckets++].idx = i;
  }

  // WHO WAS LEFT OUT, AND WHY (issue #83).
  //
  // An addon that isn't queried prints NOTHING: neither "N sources" nor "no
  // answer". In the user's log it vanishes, and "turned off in the account"
  // can't be told from "queried and didn't answer" — which is exactly the doubt
  // in #83 ("either the addons aren't being searched or frostview might be
  // overriding the two others"). MEASURED in the 1.3.12 D1 logs:
  // in id 1383 PenguPlay's manifest says stream=1 and it appears in NONE of the
  // session's seven queries; the log can't say whether `ativo` or `fonte`
  // blocked it.
  //
  // ONCE PER LIST VERSION, not per query: the same answer on every title open
  // would be noise, and the list only changes when it changes.
  //
  // ONLY ON THE BROAD SEARCH. With a known origin (guide channel) the query
  // deliberately goes to one addon, and counting "1 of 16" there would be a
  // false alarm.
  //
  // The two statics have no lock on purpose: prefetch and the real search can
  // enter here at the same time, and the worst that happens is the sheet
  // printing twice. A lock to avoid repeating a log line would cost more than
  // it's worth.
  { static unsigned lastSheet;
    static int sheetDone;
    if (!(base && *base) && (!sheetDone || lastSheet != versionList)) {
      lastSheet = versionList; sheetDone = 1;
      for (i = 0; i < nAddon; i++) {
        if (addon[i].active && addon[i].source2) continue;
        printf("[addons] left out of the source search: %s (%s)\n", addon[i].name_str,
               !addon[i].active ? "off" :
               addon[i].probed ? "the manifest doesn't declare stream"
                                : "no manifest yet");
      }
      printf("[addons] %d of %d queried for sources\n", c.nBuckets, nAddon);
      fflush(stdout);
    } }

  if (c.buckets && c.nBuckets > 0) {
    pthread_t f[ADD_THREADS];
    int created = 0;
    if (threads > ADD_THREADS) threads = ADD_THREADS;
    for (q = 0; q < threads && q < c.nBuckets; q++)
      if (pthread_create(&f[created], NULL, threadSources, &c) == 0) created++;
    if (!created) threadSources(&c);          // no threads: serial, same result
    for (q = 0; q < created; q++) pthread_join(f[q], NULL);
    // Merges IN ADDON ORDER, which is the order the owner installed them.
    for (q = 0; q < c.nBuckets; q++) {
      int k = c.buckets[q].n;
      if (rs) {
        const char *name_str = addon[c.buckets[q].idx].name_str;
        rs->queried++;
        if (!c.buckets[q].answered) {
          if (!rs->noReply++) snprintf(rs->mute, sizeof rs->mute, "%s", name_str);
        } else if (k > 0) rs->withSources++;
        else if (c.buckets[q].reconfigure && !rs->reconfigure[0])
          snprintf(rs->reconfigure, sizeof rs->reconfigure, "%s", name_str);
        else if (!rs->replied++) snprintf(rs->empty, sizeof rs->empty, "%s", name_str);
      }
      if (k > 0) {
        Stream *tmp = realloc(found, sizeof(Stream) * (size_t)(n + k));
        if (tmp) { found = tmp;
          memcpy(found + n, c.buckets[q].found, sizeof(Stream) * (size_t)k);
          n += k;
        } else printf("[addons] not enough memory for %d sources\n", k);
      }
      free(c.buckets[q].found);
    }
  }
  free(c.buckets);
  pthread_mutex_destroy(&c.lock);
  // Cancelled, the list may be half done: it's not an answer, it's garbage.
  if (cancelled && cancelled(ctx)) { free(found); return -1; }
  // Few sources that say where they come from, or a pile of recordings: is the film out at
  // all? Asked here, off the main thread, so that the answer is there when the list is
  // judged (source_filter.h).
  if (n > 0 && !strcmp(kind, "movie") && settings_hide_bad_sources() &&
      (source_home_copies(found, n, SOURCE_HOME_SURE) < SOURCE_HOME_SURE ||
       source_cams(found, n, SOURCE_CAM_PILE) >= SOURCE_CAM_PILE))
    home_release_ask(id);
  *out2 = found;
  return n;
}

int addons_query(const char *id, const char *kind, const char *base, int threads,
                     int (*cancelled)(void *), void *ctx, Stream **out2) {
  return run_query(id, kind, base, threads, cancelled, ctx, out2, NULL);
}

int addons_query_counting(const char *id, const char *kind, int threads,
                              int (*cancelled)(void *), void *ctx, Stream **out2,
                              int *replied) {
  Summary rs;
  int n;
  memset(&rs, 0, sizeof rs);
  n = run_query(id, kind, NULL, threads, cancelled, ctx, out2, &rs);
  if (replied) *replied = rs.queried - rs.noReply;
  return n;
}

// Counts from the LIST (not the query), for "nobody to ask".
static void summaryDaList(Summary *rs) {
  int i;
  memset(rs, 0, sizeof *rs);
  rs->valid = 1;
  rs->installed = nAddon;
  for (i = 0; i < nAddon; i++) {
    if (!addon[i].source2) continue;
    rs->withSource++;
    if (addon[i].active) rs->onWithSource++;
  }
}

// Short sentences, one per cause. `responderam` counts only those that answered
// WITHOUT
// sources: those that brought sources don't explain an empty list (if there are
// sources and the list is empty, the cause is dropping torrents without debrid,
// and streams.c says that).
//
// CHANNELS HAVE THEIR OWN SENTENCE (issue #112). "doesn't have this title"
// reads as if the channel didn't exist in the addon; what FrostView says with
// {"streams":[]} is that there's no link for it RIGHT NOW — the same channels
// get sources again later.
static int refused(const char *name) {      // net.c talks to its server no more (trusted.h)
  for (int i = 0; i < addons_n(); i++) if (!strcmp(addons_name(i), name)) return net_refused(addons_base(i)) != 0;
  return 0;
}
int addons_reason_empty(char *dst, unsigned n) {
  const Summary *r = &summary;
  int channel = !strcmp(targetKind, "tv") || !strcmp(targetKind, "channel");
  if (!dst || !n || !r->valid) return 0;
  if ((!r->installed || !r->withSource) && !plugins_active())
    snprintf(dst, n, "%s", i18n("No source add-on installed"));
  else if (!r->onWithSource && !plugins_active())
    snprintf(dst, n, "%s", i18n("Source add-ons are turned off"));
  else if (!r->queried || r->withSources)
    return 0;
  else if (r->reconfigure[0])
    snprintf(dst, n, i18n("Reconfigure %s on the add-on's website"), r->reconfigure);
  else if (!r->noReply && channel)
    r->replied == 1
      ? snprintf(dst, n, i18n("%s has no source for this channel right now"), r->empty)
      : snprintf(dst, n, i18n("%d add-ons answered: none has a source for this channel right now"), r->replied);
  else if (!r->noReply)
    r->replied == 1
      ? snprintf(dst, n, i18n("%s answered: it doesn't have this title"), r->empty)
      : snprintf(dst, n, i18n("%d add-ons answered: none has this title"), r->replied);
  else if (!r->replied)
    r->noReply == 1 && refused(r->mute)
      ? snprintf(dst, n, i18n("%s is blocked, because it can't prove who it is (Settings, This TV)"), r->mute)
    : r->noReply == 1
      ? snprintf(dst, n, i18n("%s didn't answer"), r->mute)
      : snprintf(dst, n, i18n("%d add-ons didn't answer"), r->noReply);
  else
    snprintf(dst, n, i18n("%d without this title · %d didn't answer"),
             r->replied, r->noReply);
  return 1;
}

static void *fetch(void *u) {
  Stream *found = NULL;
  int n;
  (void)u;
  Summary rs;
  milestone("addons: consulta inicio");
  summaryDaList(&rs);
  n = run_query(targetId, targetKind, threadBase, ADD_THREADS, NULL, NULL, &found, &rs);
  if (n < 0) n = 0;
  if ((!strcmp(targetKind,"movie") || !strcmp(targetKind,"series")) && plugins_active()) {
    if (n > 0 && found) {
      partialResult = malloc((size_t)n * sizeof *partialResult);
      if (partialResult) {
        memcpy(partialResult, found, (size_t)n * sizeof *partialResult);
        nPartial = n;
        atomic_store(&partialReady, 1);
      }
    }
    Stream *extras=NULL;
    int ne=plugins_query(targetId,targetKind,&extras);
    if(ne>0) {
      Stream *together=realloc(found,(size_t)(n+ne)*sizeof *together);
      if(together) {found=together;memcpy(found+n,extras,(size_t)ne*sizeof *extras);n+=ne;}
      free(extras);
    }
  }
  summary = rs;
  milestone(n ? "addons: fontes recebidas" : "addons: nenhuma fonte");
  // The channel that goes on air stays in the cache for zapping BACK. Movies
  // and series don't go in (source_cache_store decides by type).
  source_cache_store(targetId, targetKind, found, n);
  result = found; nResult = n;
  printf("[addons] total %d\n", n);
  fflush(stdout);
  atomic_store(&state, n ? ADD_READY : ADD_EMPTY);
  return NULL;
}

// The real search for the current target goes to the network. Called with
// threadLive == 0.
static void fireSearch(void) {
  // A real request has priority: the prefetch in progress (of ANOTHER channel —
  // this one's would have been adopted in addons_fetch) drops the remaining
  // addons.
  source_cache_yield();
  avail_yield();
  state = ADD_FETCHING;
  threadLive = 1;
  snprintf(threadBase, sizeof threadBase, "%s", targetBase);
  targetBase[0] = 0;   // consumed: origin belongs to the request, not the session
  if (pthread_create(&thread, NULL, fetch, NULL) != 0) { threadLive = 0; state = ADD_STOPPED; }
}

// Says which addon the NEXT target came from. Call BEFORE addons_fetch; the
// next search consumes and clears it — origin belongs to the request, not the
// session.
void addons_set_origin(const char *base) {
  snprintf(targetBase, sizeof targetBase, "%s", base ? base : "");
}

void addons_fetch(const char *imdb, const char *kind) {
  int series2;
  if (!imdb || !*imdb) return;
  summary.valid = 0;
  // A debrid account refusal lasts one search: the new one tries all again.
  debrid_new_search();
  if (!nAddon && !plugins_active()) {
    stream_set_list(NULL, 0); summaryDaList(&summary); state = ADD_EMPTY; return;
  }
  if (threadLive) {
    if (strcmp(imdb, targetId) || strcmp(kind ? kind : "movie", targetKind)) {
      snprintf(pendId, sizeof pendId, "%s", imdb);
      snprintf(pendKind, sizeof pendKind, "%s", kind ? kind : "movie");
      // What is in the list belongs to the previous title or episode. The sheet
      // showed it under the new name until the new answer came.
      stream_set_list(NULL, 0);
    }
    return;
  }
  // A new request cancels waiting on the previous one's prefetch; the prefetch
  // itself continues or yields according to what follows.
  adopted = 0;
  stream_set_list(NULL, 0);
  series2 = kind && !strcmp(kind, "series");
  // A series WITHOUT an episode returns an empty list, with HTTP 200 and no
  // error at all (measured: 14 bytes of answer). The id must be
  // "tt1234567:season:episode". Since the catalog doesn't carry an episode list
  // yet, assume S1E1 — the same place the real episode goes when there is one.
  if (series2 && !strchr(imdb, ':'))
    snprintf(targetId, sizeof targetId, "%s:1:1", imdb);
  else
    snprintf(targetId, sizeof targetId, "%s", imdb);
  snprintf(targetKind, sizeof targetKind, "%s", kind && *kind ? kind : "movie");
  { int t = 0, e = 0; const char *dp = strchr(targetId, ':');
    if (dp) sscanf(dp + 1, "%d:%d", &t, &e);
    debrid_set_episode(t, e); }
  // CACHE BEFORE NETWORK. A channel the guide primed (or that just went off
  // air) answers from here, with no thread; a channel whose prefetch is on the
  // network RIGHT NOW is adopted — waiting for what's already on its way is
  // shorter than repeating the same requests, and addons_state publishes when
  // it arrives.
  { Stream *l; int n;
    int r = source_cache_take(targetId, targetKind, &l, &n);
    if (r == FC_HIT) {
      printf("[addons] %s: %d sources from cache\n", targetId, n);
      n = publishSources(l, n, 1);
      free(l);
      state = n ? ADD_READY : ADD_EMPTY;
      return;
    }
    if (r == FC_EM_PROGRESS) {
      printf("[addons] %s: prefetch in progress, waiting for it\n", targetId);
      adopted = 1;
      state = ADD_FETCHING;
      return;
    } }
  fireSearch();
}

void addons_end(void) {
  int joinSub;
  source_cache_end();
  adopted = 0;
  if (threadLive) pthread_join(thread, NULL);
  threadLive = 0;
  free(partialResult); partialResult = NULL; nPartial = 0;
  atomic_store(&partialReady, 0);
  pthread_mutex_lock(&subLock);
  subStop = 1; subGen++; joinSub = threadSubCreated;
  pthread_mutex_unlock(&subLock);
  if (joinSub) pthread_join(threadSub, NULL);
  pthread_mutex_lock(&subLock);
  threadSubCreated = threadSubLive = 0; nLegs = 0;
  pthread_mutex_unlock(&subLock);
  free(result); result = NULL; nResult = 0;
  state = ADD_STOPPED;
}

// The account's collection sources carry addonId (the manifest "id"), not the
// URL. Only the probe knows the id, so the answer is empty until it has passed
// that addon — the caller tries again later.
const char *addons_base_by_id(const char *id) {
  int i;
  if (!id || !*id) return "";
  for (i = 0; i < nAddon; i++)
    if (addon[i].id[0] && !strcmp(addon[i].id, id)) return addon[i].base;
  return "";
}
