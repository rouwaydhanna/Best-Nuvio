// Bridge to the addons (Stremio protocol) — the real sources.
//
// An addon is a base URL; a title's sources come from
// <base>/stream/<movie|series>/<id>.json as
// {"streams":[{name,title|description,url,behaviorHints},...]}. There's no auth
// of its own: the key, when there is one, is already embedded in the addon URL
// path (that's why addons.txt is the owner's sensitive content and must not go
// to any repository).
//
// The search BLOCKS and runs on its own thread. The result comes in via
// stream_set_list, and the screen only needs to look at addons_state().
#ifndef NV_ADDONS_H
#define NV_ADDONS_H
#include <stddef.h>
#include <stdint.h>

// Limit shared by the account reader and the in-memory list. Keeping both equal
// avoids dropping addons at the end of the order before resolving the sources
// of the collections that point to them.
#define ADD_LIST_MAX 32
#define ADD_URL_MAX 4096
#define ADD_REQUEST_URL_MAX (ADD_URL_MAX + 1024)

typedef enum { ADD_STOPPED = 0, ADD_FETCHING, ADD_READY, ADD_EMPTY } AddState;

// Reads art/addons.txt (name<TAB>url per line). Without it the list is empty.
int  addons_load(const char *dirArt);

// List from the ACCOUNT, replacing the file. This is what makes the package
// distributable: while the list comes from art/addons.txt, the .ipk carries the
// debrid keys of whoever built it embedded in the URLs.
//
// An EMPTY list is ignored on purpose. The server may answer empty because of a
// wrong profile, a mishandled 401 or an outage — and none of those is "the user
// removed all addons". Swapping for empty would leave the person with no source
// at all and no idea why.
typedef struct { char name_str[64]; char url[ADD_URL_MAX]; int active; } AddonRemote;
// Returns 1 when the list CHANGED and was applied; 0 when nothing changed, it
// came empty, or nothing in it was usable. The caller uses this to decide
// whether to rebuild the catalog — not to know how many addons there are.
int  addons_set_list(const AddonRemote *list, int n);
// Kind of the title in the current source search (movie, series, tv, channel).
// The sheet uses it to show the movie/series installs even without sources.
const char *addons_kind_target(void);

// WHOSE LIST THIS IS NOW. Sync calls addons_mark_da_account(profile) every time
// the account answer for the ACTIVE profile was applied — whether the list
// changed or not —; addons_load (the package's art/addons.txt) and
// addons_forget go back to 0. addons_profile_da_list returns that profile, 0
// when the list didn't come from the account.
//
// It exists for row pruning (row_prune_catalogs): at startup the first
// discovery pass runs with the PACKAGE list, and pruning with it erased the
// profile's choices about addons only its account has.
void addons_mark_da_account(int profile);
int  addons_profile_da_list(void);

// Current list, so sync can push back what this device has.
int  addons_export(AddonRemote *out2, int max);

// Forgets the account list. Called on SIGN-OUT: without this, the next person
// using this TV browses with the previous person's addons — and since debrid
// keys are embedded in the URLs, they also use the previous person's
// subscription — until the first sync finishes. Having no sources for a few
// seconds is the right behaviour for "nobody signed in".
void addons_forget(void);
int  addons_n(void);
// Number that bumps on every addon list change (account, on/off, add). app.c
// redoes the source search for the open title when it changes — the title
// opened before the account list arrived used to stay without sources.
unsigned addons_version(void);
const char *addons_base(int i);   // Base URL, without /manifest.json
// Monta recurso Stremio e recoloca a query configurada apos o caminho.
int addons_build_url(int i, const char *resource, char *dst, size_t size);
const char *addons_id_manifest(int i);   // manifest "id"; "" until the probe reads it
const char *addons_name_by_id(const char *id);   // display name; "" if none
const char *addons_base_by_id(const char *idManifest);   // "" until the probe knows the id
int  addons_has_catalog(int i);  // 1 when the addon provides a catalog
int  addons_has_meta(int i);      // 1 when the manifest declares meta
// 1 when it also says it knows titles of this kind with an id like this one. Asking an
// add-on that doesn't uses up its patience: see the note in addons.c.
int  addons_meta_takes(int i, const char *kind, const char *id);

// Starts the source search for `imdb` ("tt1234567", or "tt1234567:1:2" for an
// episode). Returns at once; the result arrives via stream_set_list.
//
// CHECKS THE CACHE BEFORE THE NETWORK (source_cache.h): a channel the guide
// primed answers with no thread, and a channel whose prefetch is on the network
// now is waited for instead of repeated. The network path is the usual one.
// Origin of the next target (base of the addon that published the channel). With
// it the search asks ONLY that addon; empty, it asks all. See targetBase in
// addons.c.
void addons_set_origin(const char *base);
void addons_fetch(const char *imdb, const char *kind);

// The same query, SYNCHRONOUS AND REENTRANT, is addons_query — declared in
// source_cache.h, not here, because its signature needs Stream (streams.h,
// which pulls in SDL) and this header is included by modules the tests build
// without SDL (tests/collections_module.sh). Defined in addons.c.

// --- external subtitles (OpenSubtitles) ------------------------------------ A
// subtitle addon answers at /subtitles/<type>/<id>.json with
// {"subtitles":[{lang,url,subtitleFileName,...}]}. There are dozens per title;
// the UI virtualizes the list. We reserve entries for all providers, even when
// the first returns dozens of files.
#define SUB_MAX 1024

typedef struct {
  char label2[64];   // "Portugues (BR)  ·  Silo.S01E05.WEB"
  char lang[16];
  char provider[64];
  char id[512];     // provider ID / release shown by the Enhanced menu
  char url[4096];
  char headers[2048];
  char file[256]; // full name, not cut to the visual label
  char release[256]; // release version, when different from the subtitle name
  double fps;        // 0 when the addon doesn't declare the rate
} Subtitle;

void addons_fetch_subtitles(const char *imdb, const char *kind);
void addons_fetch_subtitles_source(const char *id,const char *kind,
  const char *filename,const char *videoHash,uint64_t videoSize);

// REDOES the search for the title loaded now, dropping the current list.
//
// addons_fetch_subtitles DECLINES when the requested id is the one already in
// memory — the right call, or every frame of the detail page would redo dozens
// of requests. But the list ALSO depends on the preferred language
// (gruposIdioma), and changing the language in Settings changed no id: the
// subtitles sheet kept showing exactly what the previous language left, which
// from the couch reads as "I changed the setting and nothing changes" (issue
// #9). Calling this makes the setting visible without weakening the guard.
//
// With no title loaded it does nothing.
void addons_subtitles_restart(void);

int  addons_n_subtitles(void);
unsigned addons_subtitles_version(void);
// 1 when the search for the requested title FINISHED (the list won't grow). 0
// while the thread runs and also when nothing was requested: without a request,
// the list in memory may belong to another title. Whoever turns subtitles on
// automatically (tracks.c, #129) needs that distinction; the sheet doesn't, it
// just shows what there is.
int  addons_subtitles_ready(void);
const Subtitle *addons_subtitle(int i);


// --- list for the addons screen ---------------------------------------------
//
// The account may have a TURNED-OFF addon, and it stays in the list: it's left
// out of queries but shows on screen, so it can be turned back on without
// picking up the phone.
enum { ADD_CATALOG = 0, ADD_STREAM, ADD_SUBTITLE };

const char *addons_name(int i);
int  addons_active(int i);
int  addons_toggle(int i);          // devolve o estado NOVO
// Adds an addon without rebuilding the list (see the note in addons.c). 1 =
// added, 0 = list full or already installed. The caller must call
// sync_dirty_addons().
int  addons_add(const char *name_str, const char *urlManifest);
// Does the addon provide this resource? Until the probe answers it's an
// optimistic guess; addons_probed() says which case it is.
int  addons_provides(int i, int what);
int  addons_probed(int i);
// Reads each addon's manifest on its own thread, once per list.
//
// ONLY A FALLBACK today, and the distinction matters: it was called from one
// place only — the addons screen in Settings (addons_ui.c) — so anyone who never
// opened that screen spent the WHOLE session with an empty `addon[].id`. Since
// the manifest id is the key addons_base_by_id uses, and the account's
// collection sources store that id and no URL, EVERY account collection opened
// empty. That's the root cause of issue #10, and it wasn't in any of the
// functions that looked guilty. The normal path now is addons_manifest_read,
// below.
void addons_probe_manifests(void);

// THE MANIFEST OF ADDON `i`, ALREADY DOWNLOADED BY SOMEONE ELSE. Fills id, name
// and capabilities from `corpo`.
//
// Exists so the same file isn't downloaded twice: discovery.c already reads
// every addon's manifest at startup to list the catalogs. Before this function
// there were two readers of the same file with different purposes, and the one
// that always ran (discovery's) threw away exactly the data the other was
// missing.
//
// CONCURRENCY, stated not hidden: writes to `addon[i]` from the caller's
// thread, and other threads read that array without a lock — already true of
// the probe. The worst case is a half-read `id` for one frame; whoever depends
// on it (see_all.c) rechecks each frame. `base`, the field the search threads
// use, isn't touched here.
void addons_manifest_read(int i, const char *body_text);

// THE CHANNEL CATALOGS THE MANIFEST DECLARES (type tv/channel/channels/
// live/iptv), read in the same pass as addons_manifest_read. Exists so the TV
// Guide does NOT download the manifest again: discovery already read them all
// at startup, in parallel, and the guide redid the same GETs serially —
// MEASURED as most of the wait for the guide to open. Returns how many it
// copied into `saida`; -1 when this addon's manifest hasn't been read yet (then
// the guide downloads it itself, as before).
typedef struct { char kind[16], id[96], name_str[96]; } AddCatChannel;
#define ADD_CHANNEL_MAX 4
int addons_catalogs_channel(int i, AddCatChannel *out2, int max);

// WHY THE LAST SEARCH BROUGHT NO SOURCE, as a short translated sentence ("4
// add-ons answered: none has this title", "Comet didn't answer", "No source
// add-on installed"). Returns 1 and writes to `dst`; 0 when the cause isn't
// known (list from cache, search running, or some addon brought sources). Call
// from the UI thread, after addons_state() leaves ADD_FETCHING.
int addons_reason_empty(char *dst, unsigned n);

AddState addons_state(void);
// IS A SOURCE SEARCH RUNNING? Pure read, without addons_state's side effects
// (it joins the thread and PUBLISHES the list — app.c avoids calling it during
// the source check, and whoever only wants to know if it can use the network
// shouldn't get that effect along). It's what source_cache.c asks before
// starting a prefetch.
int  addons_busy(void);
void addons_end(void);

#endif
