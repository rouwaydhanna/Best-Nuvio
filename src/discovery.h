// Builds the catalog AT RUNTIME, from the network.
//
// Before, everything came from hand-generated files (catalogo.txt, ids.txt,
// episodios.txt) with the art downloaded together with the package. It worked,
// but it froze: yesterday's recommendation, yesterday's season episode, and
// each change required regenerating and reinstalling. Now the rows come from
// the catalogs of the owner's addons and the episodes come from Cinemeta at
// the moment the title opens.
//
// The files still serve as a FALLBACK: without network, the app opens with
// what came in the package instead of opening empty.
#ifndef NV_DISCOVERY_H
#define NV_DISCOVERY_H
#include <stddef.h>
#include "catalog.h"
#include "collections.h"

// Drops the manifest-body cache between cycles and resets the discovery
// state. Call on logout, together with addons_forget/row_forget: the cache
// belongs to the account that left and must not leak into the next one.
void desc_forget(void);
// Reads the Trakt watchlist again and puts it over the catalog on screen: what
// was saved on the phone is marked (and there) without starting the app again.
// 1 when Trakt gave the whole list. BLOCKS: never on the drawing thread.
int desc_refresh_watchlist(void);
// Release date ("YYYY-MM-DD") of the title whose /meta was read last, from
// Cinemeta's `released`; empty when `imdb` is another title or has none.
void desc_release(const char *imdb, char *dst, size_t size);

// SINGLE MANIFEST CACHE (body of manifest.json), by url + addon list version
// (addons_version()). There used to be TWO paths downloading the same
// manifest.json: discovery (here) and the addons.c capability probe
// (addons_probe_manifests). Each had its own copy and neither saw what the
// other had already downloaded — two GETs for the same addon, sometimes in the
// same startup round. These two functions are the single cache: whoever
// downloads first stores it, whoever asks later reuses it, both sides knowing
// nothing about each other.
//
// Callable from ANY THREAD: the lock is the same one that protects mani[]
// internally (maniLock in discovery.c). Neither of them touches the network.

// Returns a COPY (malloc) of the cached body for `url`+`versao`, or NULL if
// there is no valid entry. The caller owns the return value and must free()
// it after use.
char *desc_manifest_cache_get(const char *url, unsigned version);

// Stores a COPY of `corpo` in the cache, tied to `url`+`versao`. Does NOT take
// ownership: the caller remains the owner of `corpo` and must release it as
// usual (this function changes nothing about the lifetime of the pointer it
// receives). Bodies larger than the cache memory ceiling (see
// MANI_CACHE_BYTES in discovery.c) are silently ignored — the caller keeps
// working, it just gets no cache for that manifest.
void desc_manifest_cache_store(const char *url, unsigned version, const char *body_text);

// Starts building the catalog on its own thread. Returns immediately.
void desc_start(void);

// Rebuilds the catalog because a CREDENTIAL changed. Unlike desc_start():
// if a cycle is already running, the request is kept and runs when it ends,
// instead of being discarded. Call from the main thread.
void desc_repeat(void);
// Rebuilds because the ADDON LIST changed (sync). Cheaper than desc_repeat:
// if the build in progress has not yet read the list, it will already read the
// new one, and the request is served by it — without throwing away the Trakt
// data it has already fetched. If it has already read it, it is the same as
// desc_repeat. Call from the main thread.
void desc_repeat_addons(void);
// Rebuilds only the "Continuar assistindo" row, outside the full cycle (issue
// #38). Own thread: rebuilding the row hits the network. A repeated request
// while a thread is already running becomes ONE extra round at the end, not a
// queue.
void desc_redo_resume(void);
// The profile's first row has already been rebuilt with the account's addon
// list. Used by the profile-selection transition so it does not show stale
// metadata.
int desc_resume_ready(int profile, unsigned versionAddons);
// The LOCAL half of "Tirar de Continuar assistindo": progress, removal stamp
// and the card out of the row in the same frame. No network. See discovery.c.
int desc_remove_resume(const char *imdb, int season, int episode2);
int desc_restore_resume(const char *imdb);   // undo of the call above

// How many MORE rows the home would show if the limit were at its maximum. 0
// when the limit is not cutting anything.
//
// It is not the raw count of what is left over: addons declare hundreds of
// catalogs and "240 more available" would be true and useless, because the cap
// of the row array (CAT_ROW_MAX) limits what raising the setting can deliver.
// It also does not count what the person turned off on purpose — that is not
// a surprise.
//
// It exists so the home can SAY that there is more catalog than it is showing.
// Without it the limit is invisible: whoever had a recommendation row below
// the seventh simply stopped seeing it, with nothing on screen linking the
// absence to the setting — that was exactly the report in issue #11
// ("recommended no longer showing up like before").
int desc_catalogs_outside(void);

// Reorders and filters the rows ALREADY BUILT, without touching the network.
// For a change of order, collection or limit — see the long note in
// discovery.c. Call from the main thread.
void desc_rebuild_rows(void);

// Reads the TMDB key (art/tmdb.txt). Without it the cast has only names, with
// no photo or character.
void desc_tmdb(const char *dirArt);

// TMDB key coming from the ACCOUNT, in place of art/tmdb.txt. MEASURED on the
// owner's account: `sync_pull_provider_credentials` returns the "tmdb"
// provider with an `api_key` field. As long as the key comes from the file, it
// ships inside the .ipk and is the key of whoever built the package — their
// quota, for everyone who installs it.
void desc_tmdb_set(const char *key2);
// "pt-BR" or "en-US", according to the interface language: synopsis, biography
// and collection name come from TMDB already translated, and in English they
// used to come in Portuguese.
const char *desc_tmdb_lang(void);

// The TMDB key already loaded. Returns "" when art/tmdb.txt does not exist.
// The `pessoa` module needs it for the filmography, and reading the file twice
// would give two sources of truth for the same secret.
const char *desc_key_tmdb(void);
const char *desc_key_tmdb_fallback(void);   // for art_fallback.c: ignores the "TMDB" setting
// Attaches TMDB photos (and missing character names) to the cast the item
// already lists, by name, from a credits/aggregate_credits response. Exposed
// for tests/cast_photos.sh.
void desc_match_photos_by_name(CatItem *d, const char *body_text);
// Decodes HTML entities (&apos; &amp; &#39; ...) in place.
void desc_undo_entities(char *s);

// "2026-07-29" -> "29 de julho de 2026". Lives here because discovery already
// needed it for the episode date; the "Detalhes do Filme" table is the second
// consumer, and duplicating the month list was asking for the two to diverge.
// Input outside the ISO pattern comes out as it came in.
void desc_data_long(const char *iso, char *dst, size_t size);

// Genre name in Portuguese ("Action" -> "Ação"). Cinemeta and the package
// catalog store genres in ENGLISH, and they showed up raw in a Portuguese
// interface. A genre not in the table comes out as it came in.
const char *desc_genre_pt(const char *g);

// --- search by title ---------------------------------------------------------
// Queries Cinemeta for movies and series. DOES NOT BLOCK: it fires a thread and
// returns immediately; calling again with the same term does not redo the
// request, and with a different term makes the in-flight thread discard the old
// result and go after the new one (the owner keeps typing while the network
// responds).
//
// It exists because the search screen only filtered what was already in
// memory, and searching for anything outside the first rows of each catalog
// found nothing.
void desc_fetch(const char *term);

// How many results there are FOR THIS TERM. Returns 0 when what arrived is
// from an earlier query — so the screen never shows the result of another
// word.
int  desc_search_n(const char *term);

// Copies result `i`. 1 if it copied.
int  desc_search_item(int i, CatItem *dst);

// --- search across SEVERAL catalogs -----------------------------------------
//
// A "target" is a catalog that declares search in its manifest. Cinemeta is
// used only when there is no active catalog addon; addons may declare (today 8:
// Xperience, AIOStreams by
// TMDB and by TVDB, and Akashi TV — movie and series in each one).
//
// The screen draws ONE ROW PER TARGET, in the order the targets were
// registered, skipping those that have not yet responded or came back empty.
// That way the first catalog to respond already appears, instead of the screen
// waiting for the slowest of ten.
int  desc_search_n_targets(void);
// 1 while the searchable catalogs or their results are still arriving.
int  desc_search_loading(void);
const char *desc_search_target_title(int target);   // "Filmes", "Séries"
const char *desc_search_target_addon(int target);    // "Cinemeta", "Xperience"
// The NAME the manifest gives a catalog (base without /manifest.json, type,
// id); "" while the manifest has not gone through discovery. For the
// collection tab when the account sends the source without a title (#76).
const char *desc_name_catalog(const char *base, const char *kind, const char *id);

// Movie/series catalogs declared by the active addons. The Discover tab uses
// this snapshot, independent of the row limit chosen for the Home.
typedef struct {
  int addon;
  char kind[8], id[96], name_str[96], nameAddon[64];
  int acceptsGenre;
} DescCatalog;
int desc_discover_n(const char *kind);
int desc_discover_item(const char *kind, int idx_, DescCatalog *dst);
int  desc_search_target_n(int target, const char *term);
int  desc_search_target_item(int target, int i, CatItem *dst);
// Goes up with every new term. Whoever keeps a focus position between frames
// should readjust when this number changes.
int  desc_search_gen(void);

// Registry of the targets, called by the manifest loading. `zerar` uses
// Cinemeta only when there is no active catalog addon.
void desc_targets_search_reset(void);
void desc_target_search(const char *base, const char *kind, const char *id,
                     const char *title_text, const char *addon);

// 1 while searching; the home can use this for an indicator.
int  desc_fetching(void);

// Requests the episodes of title `indexItem` in season `temporada`
// (0 = the season where the owner stopped, or the first). Idempotent: asking
// twice for the same thing does not redo the search.
// --- VER TUDO: a whole catalog, in pages ------------------------------------
//
// The home shows 12 items per row (MAX_BY_ROW). The catalog has more, and
// the Stremio protocol paginates by `skip`:
//   <base>/catalog/<tipo>/<id>/skip=<n>.json
// It is the same path as search, with another filter in place of the term.
//
// Asynchronous, like everything else: it fires and returns immediately. Whoever
// draws asks how many have already arrived.
#define VT_MAX 1000

// Starts (or continues) reading the catalog. `pagina` 0 is the beginning; each
// following page requests skip = pagina * VT_STEP. Repeating the same page
// does not redo the request.
void desc_see_all_open(const char *base, const char *kind, const char *catId);
void desc_see_all_filter(const char *base, const char *kind, const char *catId, const char *genre);
// Non-addon source of a collection folder (issue #44): provider "tmdb" or
// "trakt" coming from the site. The items are requested directly from those
// services — it does not go through an addon catalog.
void desc_see_all_source(const ColSource *s);
int desc_see_all_error(void);
// Requests the next page, if there is one. Nothing happens if the last one
// came back short — the end-of-list signal in the protocol.
void desc_see_all_more(void);
int  desc_see_all_n(void);
int  desc_see_all_item(int i, CatItem *dst);
int  desc_see_all_loading(void);
// 1 when the last page came back short: there is nothing more to request.
int  desc_see_all_end(void);
void desc_see_all_close(void);

void desc_episodes(int indexItem, int season);
// Drops the episode request that arrived while another was loading. Call it
// per frame; without this a season change made during a load is left hanging
// and the list never reaches the chosen season.
void desc_episodes_pending(void);
int desc_episodes_loading(int indexItem);
// Fills in name, synopsis and/or rating (x10) of the season's episodes from
// TMDB's /tv/<id>/season/<n>. Pure; returns how many episodes changed.
int  desc_tmdb_enrich_season(const char *json, CatEp *eps, int n,
                                    int season, int text, int ratings);
// Completes the texts of videos[] from the addon's /meta by season/episode.
int  desc_addon_enrich_episodes(const char *json, CatEp *eps, int n);
// Type(s) in which to query Cinemeta's /meta, in order (1 or 2). Uncertain type
// ("anime" etc.) tries series and then movie. Pure.
int  desc_meta_kinds(const char *kind, const char *out2[2]);
void desc_meta_key(char *dst, size_t n, const char *kind, const char *id);
int  desc_meta_has_seasons(const char *body_text);

// Fetches the meta of a title that the catalog does NOT have and appends it at
// the end. Does not block. Serves an actor's credit and the "Mais como este"
// item: without this, everything outside the owner's catalog would not open.
void desc_request_title(const char *imdb);
// Same thing from the TMDB id, which is what an actor's credit carries.
// `tipo` is "movie" or "tv". Resolves the IMDb via external_ids before asking
// for the meta — one extra call, only when the owner opens the credit.
void desc_request_title_tmdb(long tmdbId, const char *kind);
// Index of the title that just came in, or -1. CONSUMES the result.
int  desc_title_ready(void);
int  desc_title_fetching(void);

#endif
