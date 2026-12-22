// The ACCOUNT's library and watched items — the two surfaces that sync used to download
// and throw away.
//
// THE DEFECT THIS FIXES (@Haylefal's issue, LG webOS 4): "Library is
// empty and not carrying over from other instances running on other devices.
// Top right of library says 'Local'." It was right: `pullSoRead` in sync.c
// called `sync_pull_library` and `sync_pull_watched_items`, COUNTED the rows and
// freed the body. The account answered, the number went into the settings summary,
// and the Library screen kept showing only what Trakt had brought.
// Without Trakt linked it stayed empty with the "LOCAL" badge — which was the only
// honest part of the screen.
//
// THE CONTRACT, READ FROM THE WEB APP and not assumed (NuvioWeb-0.3.38-beta,
// js/core/profile/savedLibrarySyncService.js and watchedItemsSyncService.js):
//
//   library:    RPC `sync_pull_library`, parameters
//               { p_profile_id, p_limit, p_offset } — paginated, the web uses
//               p_limit=500 and adds up pages until one comes back incomplete.
//               Row: { content_id, content_type, name, poster, poster_shape,
//               background, description, release_info, imdb_rating, genres,
//               addon_base_url, added_at }.
//   watched:    RPC `sync_pull_watched_items`, parameters
//               { p_profile_id, p_page, p_page_size } — p_page starts at 1.
//               Row: { content_id, content_type, title, season, episode,
//               watched_at }.
//
// AND THE MOST IMPORTANT CORRECTION OF ALL: `sync_pull_saved_library` DOES NOT EXIST,
// and it is not just "this server does not have it" — the function does not exist anywhere. The
// web service called savedLibrarySyncService calls `sync_pull_library`.
// Section 1.4 of PLANO-CONTA-SYNC.md lists "Library" and "Saved library"
// as two surfaces; they are the SAME, and the paginated parameters that the table
// attributes to the second (`p_limit`/`p_offset`) are the first's. The old code
// had the two halves separate and both wrong: it called
// `sync_pull_library` WITHOUT p_limit/p_offset and `sync_pull_saved_library` (which
// answers PGRST202) WITH them.
//
// WHERE THIS MODULE STOPS: it reads and stores, and knows how to apply to the catalog. It does NOT
// talk to the network — whoever fetches is sync.c, on its own thread, and hands the raw body
// here on the main thread (same discipline as colBlob/catHomeBlob). That way this
// file compiles and is tested without SDL, without network and without discovery.
#ifndef NV_ACCOUNT_LIB_H
#define NV_ACCOUNT_LIB_H

// Cap on stored items. It is NOT arbitrary: each item below costs ~1.5 KB, and
// each one that is missing from the catalog becomes a CatItem of ~15 KB (contalib_aplicar_
// catalogo). This TV has already hit the WebAssembly 128 MiB ceiling with the published
// catalog (TIZEN-MEMORIA.md). 500 items are ~750 KB here, allocated ONLY
// when there is an account, and it is the web app's page size (p_limit=500).
//
// IT WAS 200, AND IT WAS Owlphibia29's ISSUE: "the counter never went past 205; what
// I add now does not show up nor replace the old ones". 200 from the account + the
// few local/Trakt saved ones that were in the catalog = 205, and the cut was made
// in the response order, which is not the order of addition — the new title was what fell.
// Now the cut, when it exists, keeps the MOST RECENT by `added_at` and the log
// says how many were left out.
#define ACCOUNT_LIB_MAX        500
// Pagination of `sync_pull_library`, as the web does: pages of ACCOUNT_LIB_PAGE
// until one comes back incomplete. Only that way can we know which are the most recent
// when the account has more than the cap — the server does not promise an order. Up to
// ACCOUNT_LIB_PAGES pages (2000 rows, ~2 MB of transient body on the sync
// thread); what goes past that is not downloaded, and the log says so.
#define ACCOUNT_LIB_PAGE     500
#define ACCOUNT_LIB_PAGES    4
// Watched items cost 48 bytes each; the cap here can be generous.
#define ACCOUNT_LIB_WATCHED_MAX  2000

typedef struct {
  char id[24];        // content_id, "tt0111161"
  char kind[8];       // "movie" | "series", already normalized
  char title_text[160];
  char poster[512];
  char backdrop[512];
  char meta[96];      // release_info ("1994", "2008–2013")
  char genre_name[160];   // "Movie · Drama · Crime", already composed
  long long addedMs;  // added_at, for the "List order" sort
  int  rating;          // imdb_rating em porcentagem; 0 = desconhecida
} AccountLibItem;

typedef struct {
  char id[24];
  char kind[8];
  int  season, episode2;   // 0 when the row is for the whole TITLE
  long long watchedMs;
} AccountWatched;

// Reads the response of `sync_pull_library`. Returns how many items went in.
//
// -1 WHEN THE RESPONSE WAS REFUSED, and refusing is part of the contract: rule 1
// of section 1.6 of PLANO-CONTA-SYNC.md ("an empty remote list is not a deletion") is
// implemented here. A response that is not an array, or an empty array with items already
// stored, replaces NOTHING — an empty response may be the wrong profile,
// a mishandled 401 or the server being down, and the web does exactly this
// (`if (!remoteItems.length && localItems.length) return localItems;`).
int account_lib_read_library(const char *json);

// Same for `sync_pull_watched_items`, with the same refusal of an empty list.
int account_lib_read_watched(const char *json);

int account_lib_n(void);
const AccountLibItem *account_lib_item(int i);   // NULL out of range
int account_lib_n_watched(void);
const AccountWatched *account_lib_watched(int i);

// 1 when the ACCOUNT has already answered with at least one library item. It is what
// decides the origin badge of the Library screen: without it the badge would say "ACCOUNT"
// while the account has not answered yet, which is the same family of lie as the
// hardcoded "NUVIO" it had before.
int account_lib_has_account(void);

// Marks the account's items in the catalog (inList) and appends the missing ones.
// Returns how many catalog items ended up marked. MAIN THREAD only —
// it touches the vector the draw reads.
//
// NEVER UNMARKS. It only turns `inList` on; an empty account list does not erase what
// Trakt marked, and the reverse also holds. Unmarking would require knowing that the
// response was complete and correct, and an empty response never proves that.
int account_lib_apply_catalog(void);

// Reapplies if the catalog was SWAPPED since the last application. Call it per
// frame; it costs an integer comparison and a 16-byte strcmp in the common
// case.
//
// WHY IT HAS TO EXIST. Discovery republishes the whole catalog
// (cat_set_all) several times per cycle, and each republish erases everything
// that did not come from it — including the account items this module appended. Without
// reconciliation the library worked for ~20 s at startup and went back to being
// empty when discovery finished, which is the worst possible defect:
// intermittent and without a log.
void account_lib_reconcile(void);

// Feeds the catalog's history (cat_history_set_id) with the account's
// watched items. Returns how many titles were marked. MAIN THREAD only.
//
// ONLY WHOLE-TITLE ROWS, without season/episode. It is the same rule that
// trakt.c already applies when reading /sync/history (it skips the row that has "episode"):
// the history here answers "is this work marked as watched?", and one
// episode does not answer that for an eight-season series.
int account_lib_apply_watched(void);

void account_lib_forget(void);

// Bumps when the library list is read or forgotten.
unsigned account_lib_revision(void);

#endif
