// Title catalog from a file, instead of lists hardcoded in the code.
//
// It exists because testing layout with made-up names hides real problems: real
// titles have very different lengths ("CODA" vs "Killers of the Flower Moon"),
// accents, and synopses that don't fit in three lines. Each item also carries
// the title's LOGO, which is what Apple's app draws instead of the text name.
#ifndef NV_CATALOG_H
#define NV_CATALOG_H

#include <string.h>

// 40 titles today (14 from the owner's history + 26 from the catalogs). The
// slack avoids the silent cut that already happened: with 32 the last eight
// vanished without warning. There's no catalog ceiling any more: the array
// grows as the network delivers. A fixed number here was always arbitrary — it
// started at 32, became 48, 160, 260, and the owner's watchlist kept hitting
// the limit. What really limits is the TEXTURE cache, which has its own ceiling
// and only keeps what's on screen; the item itself costs ~3.5 KB of text.
//
// CAT_MAX survives only as a safety ceiling against absurd answers.
#define CAT_MAX 2000
#define CAT_TEMP_MAX 64
// Cast stored per title. Cinemeta brings 3-5 names in the meta's `cast` and
// that's what the screen showed (issue #94); TMDB completes the row, which
// photosOfCast adds after enriching those that came. The detail page draws up
// to NV_DETF_EL_MAX (18), so 12 still doesn't fill the whole row — it's the
// ceiling that fits without bloating the CatItem the cache writes to disk.
#define CAT_CAST_MAX 12

typedef struct {
  char backdrop[512];
  // Art variants kept for the hero. `backdrop` stays the catalog's effective
  // art, while these three keep the origins when they arrive separately —
  // without making the TV query the network when the source is changed in
  // Settings.
  char backdropCatalog[512]; // background vindo do addon/Cinemeta
  char backdropTmdb[512];     // backdrop vindo do TMDB
  char backdropTrakt[512];    // fanart vindo do Trakt
  char poster[512];
  char logo[512];      // empty when the title has no logo
  char title_text[160];
  char genre_name[160];    // "Programa de TV · Drama · Misterio"
  char meta[96];       // "2022 · 3 temporadas"
  char age_rating[8];
  char synopsis[900];
  // Real cast: name, role and photo (when TMDB has it). Without this the "Cast
  // and crew" section has made-up names, and made-up names don't test the
  // layout — real ones have lengths that break the column.
  // `tmdb` is the PERSON's TMDB id, not the title's: it's the key to open their
  // filmography (/person/<id>?append_to_response=combined_credits), which is
  // what the web does in `openCastDetail`. Without it the only path would be
  // searching by name, which fails on namesakes and accented names.
  struct { char name_str[64]; char role[64]; char photo[512]; long tmdb; } cast[CAT_CAST_MAX];
  int nCast;
  char direction[128];
  // Critics score as a percentage and the logo of the service where the title
  // is. They're the two things Apple's app's tech line shows besides year and
  // runtime — without them the line has half the information.
  int  rating;              // 0 = desconhecida
  // Production country, for the detail page's last meta line (the web shows
  // 'United States of America' there). Comes from /meta, not the catalog.
  char country[64];
  char provLogo[512];
  char provName[64];
  // Where to watch besides subscription: rent and buy, in the same country.
  // Empty = the service doesn't offer the title that way here. The detail page
  // shrinks the section accordingly — a card with no data is worse than none.
  char rentLogo[512];
  char rentName[64];
  char compLogo[512];
  char compName[64];
  // The title's IMDb id ("tt11280740") and the type addons use
  // ("movie"/"series"). Comes from art/ids.txt, resolved by Cinemeta — without
  // it there's no way to ask any addon for sources.
  // How much of the title the owner has watched, 0..100. Comes from the web app
  // (watchProgressItems key), fourth column of extra.txt. 0 = not started.
  int  progress;
  // Card caption in "Continue Watching". A series shows "S1, E8 · 16 min"; a
  // movie shows only the time left. Season/episode stay 0 for a movie, and
  // that's what separates the two cases in drawing.
  int  season, episode2;
  int  remainingMin;
  char nameEpisode[120]; // title of the episode in progress, never a file name
  // The series' seasons, in order. Comes from Cinemeta's `videos` field,
  // fetched when the title opens. 0 = not known yet (or a movie), and the tabs
  // fall back to the default of 3 that used to be fixed.
  //
  // 64 AND NOT 12 (#79, Owlphibia: South Park and The Simpsons stopped at S12).
  // 12 was what fit in the tab row without scrolling; South Park has 27
  // seasons, The Simpsons 37, SNL 50. The row scrolls; the ceiling only needs
  // to fit in the struct. Changing the size invalidates the disk cache by
  // itself (see the note on sizeof(CatItem) below).
  int  seasons[CAT_TEMP_MAX];
  int  nSeasons;
  // From Trakt: 1 if it's in the owner's watchlist, 1 if it's in their
  // collection. They live on the item and not in a separate library table
  // because the catalog is rebuilt from the network — a table by index would
  // point at another title after the first update.
  int  inList, inCollection;
  // 64 AND NOT 16. The field was born for "tt11280740", and 16 was enough. A
  // channel addon's id is "cs:channel:globo-tv-integracao-ituiutaba" — 16 bytes
  // cut EVERY Globo channel to "cs:channel:glob": all became the same item
  // (clicking one opened another), and /stream/channel/cs:channel:glob.json
  // came back empty ("source error"). Measured on the Mac with the owner's
  // account, #37. The disk cache carries sizeof(CatItem) in the header and
  // invalidates itself with this change.
  char imdb[64];
  char kind[8];
  // Some catalogs publish an anthology season as its own title.
  // `imdb` stays the card's identity; the main series ID is used only to query
  // that season's episodes, sources and progress.
  char imdbSource[24];
  int seasonSource;
  // Social feed authorship, separate from the movie metadata.
  char socialName[96], socialSlug[128], socialAvatar[768], socialAction[64];
  // The title's TMDB id, when the search by imdb_id already resolved it (see
  // photosOfCast in discovery.c). It used to be discarded; it's how you reach
  // the movie's COLLECTION, which TMDB only exposes by its own id.
  long tmdb;
  // WHEN this was last watched, in ms since the epoch. 0 = unknown.
  //
  // Exists to order the "Continue watching" row, which now merges TWO sources
  // (Trakt's /sync/playback and the Nuvio account progress, which is what comes
  // from the phone). Without an instant that travels WITH the item there's no
  // way to decide which of two versions of the same work is current, and the row
  // would come out in order of who answered first.
  //
  // It has to live in CatItem, not in a parallel array, because
  // trakt_decorate_batch COMPACTS the batch (drops those left without a poster
  // or unconfirmed "up next"): an array of instants indexed by position desyncs
  // there, silently.
  long long resumedMs;
  // Absolute account position, even when duration=0.
  double posSec;
  double durationSec;
  int resumeFollowing;
  int resumeManaged; /* Watch-service snapshot; catalog cannot reproject it. */
} CatItem;

// Watched check of a card (catalog.c): finished progress or watched history
// under its IMDb or TMDB id. And the matching setter for mark/unmark.
int  cat_item_watched(const CatItem *c);
// Only the history half of the answer above: on a series `progress` is the
// episode being watched, which says nothing about the whole show.
int  cat_item_history(const CatItem *c);
void cat_item_set_watched(const CatItem *c, int watched);
int  cat_history_state_id(const char *imdb, const char *kind);   // 1 = watched; "tmdb:<n>" works too
unsigned cat_history_revision(void);                             // changes when any title's answer does

static inline const char *cat_id_source(const CatItem *item) {
  return item && item->imdbSource[0] ? item->imdbSource : item ? item->imdb : "";
}

static inline int cat_id_lizzie(const char *id) {
  return id && !strncmp(id, "tmdb:299939", 11) && (!id[11] || id[11] == ':');
}

// A series episode. Comes from art/episodios.txt, generated from Cinemeta's
// `videos` field (/meta/series/<id>.json) — the same episodes addons index, so
// what the screen lists is what you can ask sources for.
typedef struct {
  int  season, episode2;
  char name_str[120];
  char duration[16];    // "38 min", from TMDB's season; empty when it doesn't say
  // Date IN FULL, like the web: "January 27, 2023". It uses toLocaleDateString
  // with {month:"long", day:"numeric", year:"numeric"}
  // (metaDetailsScreen.js:1387) — "27/01/2023" was the port's invention. 16
  // bytes
  // didn't fit: "15 de novembro de 2024" has 22.
  //
  // The drawer shortens to just the year when `showFullReleaseDate` is off
  // (settings_data_complete()); the year is the last 4 characters.
  char data[40];
  char synopsis[420];
  char thumb[512];     // episode still; empty falls back to the title art
  // Episode rating x10 (83 = 8.3), 0 = unknown. Cinemeta has no per-episode
  // votes; TMDB fills it (/tv/<id>/season/<n>), one trip per season, on the
  // desc_episodes thread (issue #87). The field does NOT invalidate
  // any cache: the only binary dump is CatItem's (catalogo-rede.bin) and
  // episodios.txt is text, field by field — both read what they know how to
  // read.
  int  rating;
} CatEp;

// Reads <dir>/catalogo.txt. Returns how many items it loaded (0 = none, and the
// caller should carry on with what it has).
int  cat_load(const char *dirArt);

// --- DISK CACHE OF THE NETWORK-BUILT CATALOG --------------------------------
//
// Measured on the TV: 14.5 s between opening the app and the network catalog
// being complete, and EVERY launch redid the ~30 requests. The PACKAGE catalog
// (catalogo.txt) covered that gap with 40 static titles that aren't the
// owner's.
//
// Here what discovery built is written as it is in memory and read back on the
// next launch, before any network. The network keeps running on top and
// replaces it when it arrives — the cache isn't the truth, it's what to show
// until the truth arrives.
//
// BINARY format and not text: CatItem is POD (only char arrays and integers, no
// pointers), so writing it as a block is correct and avoids a serializer that
// would have to be kept in sync with the struct on every new field. The header
// stores `sizeof(CatItem)` and a version: if the struct changes, the file is
// REJECTED instead of misread. Reading garbage here would be worse than having
// no cache.
//
// WHERE THE FILE LIVES. `dirArt` stays in the parameter for caller
// compatibility, but it's the LAST resort: both functions prefer data_dir(),
// the writable folder found at startup. On the Tizen target `dirArt` is
// /app/art, which comes from --preload-file and so is MEMFS — RAM wiped on
// every reload —, and there the cache NEVER survived closing the app: every
// launch redid the ~30 requests and the 14.5 s measured above. The choice stays
// inside catalog.c, not in the callers, because the reader (home.c) and the
// writer (discovery.c) are different files and must agree. See the long note in
// pathCache.
int  cat_write_cache(const char *dirArt);
int  cat_write_cache_if_identity(const char *dirArt, const char *ownerExpected,
                                    int profileExpected);
// Returns 1 if it loaded. Call AFTER cat_load: it replaces the package catalog
// when the cache exists and is valid.
int  cat_read_cache(const char *dirArt);

// ERASES THE CATALOG CACHE. 1 if there was a file and it went.
//
// MUST BE CALLED ON LOGOUT, in sync_forget_user, along with the other eleven
// things already forgotten there. Without it, the first launch after switching
// account shows the PREVIOUS account's Home — watchlist, continue watching,
// friends feed with name and avatar — until the network replaces it.
//
// And the damage isn't just cosmetic: each CatRow stores `base[600]`, a field
// that size because Xperience embeds a JWT in the addon PATH (see the field's
// note). A cache that survives logout is the previous user's credential left on
// disk, the same kind that got collections.json excluded from the package in
// tools/arm.sh.
//
// The header also stores the identity (the JWT `sub` and the active profile)
// and cat_read_cache REJECTS AND DELETES what doesn't match — but that's the
// safety net, not the front door: while the file is there, it's there. The
// check covers a case logout doesn't see, switching PROFILE within the same
// account, which doesn't go through sync_forget_user.
int  cat_erase_cache(void);
// 1 while what's on screen came from the CACHE, not this session's network.
//
// Discovery publishes each row as soon as it arrives, which is right on an
// empty screen and WRONG over the cache: Home would go from 16 rows to 1 and
// grow again in front of the owner. With the cache up, it waits for the full
// catalog. Without cache, it publishes in parts as before.
int  cat_of_cache(void);
void cat_cache_replaced(void);

int  cat_n(void);
// The returned pointer (and its fields: backdrop, poster, logo) is valid until
// the END OF THE FRAME it was requested in, however many times discovery swaps
// the catalog meanwhile. Don't keep it from one frame to the next:
// keep the index, or copy. See cat_frame.
const CatItem *cat_item(int i);
// FRAME TURN, called by the drawing thread at the start of each frame (main.c),
// at a point where no cat_item() pointer is in hand.
//
// It decides when a swapped-out block may be freed. Before, it died on the NEXT
// swap — and two swaps within a frame (the per-row publish, or the build along
// with the "Continue watching" thread) freed the block drawing was still
// reading: `item->backdrop` reached the texture cache as binary garbage ("[tex]
// decode failed (Couldn't open ���̑C)"). Now the block is only freed after the
// frame following the swap has STARTED.
void cat_frame(void);
// The frame is drawn and about to be shown (main.c, right before the swap): from
// here to the next cat_frame the network may publish. A publish that comes during
// a frame waits for this, so indexes stay good from update to drawing.
void cat_frame_end(void);
// How many swapped-out blocks still wait for the frame turn. For tests.
int  cat_blocks_retired(void);

// Index of the title with this IMDb id, or -1. The catalog id may carry an
// episode ("tt123:2:1"); the comparison stops at the first ':' on both sides.
//
// Exists to open a title from an id that came from OUTSIDE the catalog — an
// actor's filmography and the "More like this" tab return tt..., and without
// this lookup there'd be no way to know whether that title is one we already
// have meta for. Where progresso.txt is written. It became necessary with
// login: progress is the USER's data and can't live in the package folder,
// which is the same for everyone using the device. Call after cat_load.
void cat_dir_recording(const char *dir);

int cat_index_by_imdb(const char *imdb);
// Minutes in a running time as Cinemeta writes it ("1 h 54 min"). 0 = none.
int cat_minutes(const char *txt);

// Appends a title at the END and returns its index, or -1. For titles from
// outside the catalog (actor filmography, "More like this"). See the block-swap
// note in catalog.c.
int cat_append(const CatItem *item);

// Appends `qtd` items in a SINGLE block swap and writes the indexes to `outIdx`
// (may be NULL). Returns how many went in.
//
// Use this, not cat_append in a loop, whenever there's more than one: that
// copies the whole catalog per call, and search ended up moving dozens of MB on
// the drawing thread on every key.
int cat_append_batch(const CatItem *v, int count, int *outIdx);
// The Trakt watchlist/collection over the on-screen block, WITHOUT swapping
// rows:
// a title already in the catalog only gets the mark (inList/inCollection, on all
// copies), the rest goes at the end, like cat_append_batch. Nothing leaves —
// discovery's full publish prunes what left the list. Returns how many went in.
int cat_merge_lists(const CatItem *v, int count);

// Updates the local "in the watchlist" mirror. Trakt is the truth, but waiting
// for the next discovery cycle for the button to change would make the press
// seem to do nothing.
void cat_set_in_list(int i, int inList);
// Por TITULO, em todas as copias do catalogo (ver catalog.c).
int  cat_set_in_list_imdb(const char *imdb, int inList);
int  cat_imdb_in_list(const char *imdb);   // alguma copia do titulo esta salva

// Stores where the owner stopped IN THIS app: writes to progress.c (pending,
// with the web key) and updates the item. It's the player's path.
// Erases ONE item's resume position, only in the in-memory catalog. prog_remove
// erases the persisted record; this function exists so the card leaves the
// "Continue watching" row on the same frame, without waiting for the next
// catalog rebuild.
// Removes an item from the window of the row that holds it, without touching
// the others (windows are disjoint). Returns 1 if found. See the note in
// catalog.c: zeroing progress erases the caption but leaves the card in the
// row, which is why removing from "Continue watching" only showed on the next
// launch (#22).
int cat_remove_item_da_row(int idx_);
// Removes from "Continue watching" all cards of the WORK `imdb` (composite or
// not), by identity and under the publishers' lock — the index kept by the modal
// may have changed owner with an in-flight rebuild. Bumps cat_revision, so Home
// rebuilds on the same frame. Returns how many cards left.
int cat_remove_resume(const char *imdb);
void cat_reset_progress(int idx_);

void cat_reapply_progress(void);
void cat_save_progress(int idx_, double posSec, double durSec);
void cat_save_progress_ep(int idx_, double posSec, double durSec, int season, int episode2);

// Only the item's MEMORY (bar, remaining minutes, episode in progress), without
// touching files. It's what sync uses for what came from the account — the
// decision to write or not was already taken in progress.c.
void cat_apply_progress(int idx_, double posSec, double durSec, int season, int episode2);

// The item now points at another episode, without touching progress. Post-play
// uses it when skipping to the next: the player's label comes from it.
void cat_point_episode(int idx_, int season, int episode2);

// Episodes of title `indexItem`. A movie returns 0 — that's what the screen
// uses to decide whether to show the episodes section.
// Replaces the whole catalog with what came from the network. Art paths become
// URLs — tex_cache downloads and stores them on disk by itself.
void cat_set(const CatItem *list, int n);

// --- HOME ROWS --------------------------------------------------------------
// The web app has no fixed rows. Each row is ONE CATALOG from ONE addon, and
// the list comes from `homeCatalogPrefs` (per profile), applied in
// `sortAndFilterRowsInternal` (js/ui/screens/home/homeScreen.js:9856):
//
// 1. merges catalogs and collections into a map keyed by `homeCatalogKey`
// 2. `ensureOrderKeysWithPrefs` returns the saved order with NEW keys
// added at the END — a catalog that appeared later goes last
// 3. drops the disabled ones, checking TWO keys: `homeCatalogDisableKey`
// (<baseUrl>_<type>_<catalogId>_<name>) and `homeCatalogKey`
// 4. applies `customTitles[homeCatalogKey]` over the catalog name
// 5. collections with `pinToTop` go first and are never cut
// 6. cuts the total at `getHomeRowLimit()`
//
// The ceiling for US is 16: `HOME_MAX_ROWS_LEGACY_TV` in homeConstants.js, the
// branch `isLegacyTvRuntime()` picks — and this TV is exactly that case. The 40
// of `HOME_MAX_ROWS_DEFAULT` is for the desktop browser.
#define CAT_ROW_MAX 16

typedef struct {
  char key2[192];   // homeCatalogKey: <addonId>_<tipo>_<catalogoId>
  char title_text[96];   // already formatted, with the type suffix
  char kind[16];     // "movie" | "series" | tipos de canal ("channels" tem 9)
  // WHERE THE ROW CAME FROM. The key above identifies the catalog but can't be
  // used
  // to CALL it again: it carries the ADDON's id, not its address. Without these
  // two there's no way to ask for the rest of the list, which is what the "See
  // all" screen does — it calls the same catalog with `skip`.
  // 600 and not 300: Xperience embeds a JWT in the PATH and its base has 367
  // characters. With 300 it was silently truncated, the URL built here became
  // something else and the catalog answered without `metas` — the "See all"
  // screen opened empty with no error. addons.c already uses 600 for the same
  // reason.
  char base[600];
  char catId[96];
  // Window into the item array. Rows have NO array of their own: they point
  // into the single catalog, which is what the library and search scan.
  // Duplicating items per row would cost ~3.5 KB per repeated title.
  int  ini, n;
  // 1 = valid, explicitly empty answer. The row stays in the structure so a
  // partial answer doesn't shift the following ones.
  int state;
} CatRow;

int cat_n_rows(void);
const CatRow *cat_row(int r);   // NULL out of range
int cat_copy_row(const char *key2, CatItem *items, int max,
                       CatRow *meta);

// Rebuilds ONLY the "continue_watching" row (issue #38): the new items take its
// window's place in the single array, the other rows slide in `ini` and the
// revision bumps so Home rebuilds. Called by discovery's dedicated thread —
// montarContinuar does network and can't run on drawing.
void cat_swap_resume(const CatItem *list, int count);

// Swaps items AND rows at once. It must be a single call: with two, the drawing
// thread catches a frame with the new rows pointing at the old items, and the
// (ini,n) window falls outside the array.
// SWAPS ONLY THE ROW LIST, keeping items where they are.
//
// Rows are (ini,n) windows into the item array, so reordering them, filtering
// some or changing the limit does NOT require touching the items — and so
// doesn't require fetching anything new from the network. Exists to separate
// "refetch" from "rebuild":
// an order, collection or limit change is only a rebuild, and triggering a whole
// discovery cycle for it was what made Home load one catalog, swap for another
// and only then settle in the right order.
//
// Same discipline as cat_set_all to avoid a lock: zero the count first (drawing
// sees zero rows for a frame), fill, and only then raise the count. Items don't
// move, so windows stay valid the whole time.
void cat_republish_rows(const CatRow *rows_, int nNew);

// Signature of what Home draws (rows + item identity). Discovery compares the
// candidate's with the screen's and ONLY publishes if it changed.
unsigned long cat_signature(void);
unsigned long cat_signature_of(const CatItem *list, int count,
                                const CatRow *fl, int nf);
void cat_set_all(const CatItem *list, int count,
                      const CatRow *rows_, int nRows_);


// Replaces ONE title's episodes. Called when the detail page opens.
void cat_set_episodes(int indexItem, const CatEp *list, int n);

// Replaces ONE item, keeping the rest. Used when the detail page opens and
// brings cast, direction and seasons the row's catalog didn't have.
void cat_update_item(int idx_, const CatItem *new_one);

// Titles similar to `indice`'s: same type (movie/series) and at least one genre
// in common, highest rated first. Returns how many it wrote.
//
// There's no "similar" endpoint in the addon protocol — Cinemeta has none and
// Xperience only offers "More Like X" for the owner's recent titles, not for
// any title. Crossing genres within the already loaded catalog answers at once,
// with no network, and is accurate enough for the row to be worth it.
int           cat_similar(int idx_, int *out2, int max);

// Quantas vezes o catalogo INTEIRO foi trocado. Muda => todo indice guardado
// fora daqui deixou de valer, e as faixas de episodio foram zeradas.
unsigned      cat_revision(void);
// Bumps on every change to ANY item (list mark, progress, new, replaced or
// removed item), besides every block swap. Cheap to read per frame; whoever
// derives a list from the catalog rebuilds only when it changes.
unsigned      cat_revision_items(void);
int           cat_n_episodes(int indexItem);
const CatEp  *cat_episode(int indexItem, int i);   // circular index; NULL if the catalog is empty

#endif
