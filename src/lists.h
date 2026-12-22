// LISTAS: the third cut of the Library, next to "Salvos" and "Coleção".
//
// WHAT A LIST IS HERE. It is not a title or an addon catalog: it is a
// NAMED SET that someone put together — a Trakt list, a collection folder
// of the Nuvio account, one of the five Simkl states. The Library already knew how to show
// TITLES; what was missing was showing the lists themselves, entering one and deciding whether
// it stays pinned here or becomes a row on the Home.
//
// WHAT EACH SOURCE REALLY GIVES, measured in the code that already exists:
//
//   TRAKT  — the owner's PERSONAL lists (/users/me/lists, needs the token) and
//            anyone's PUBLIC lists (/search/list,
//            /lists/trending, /lists/popular — these three only need the APP's
//            client id, as the web does in buildTraktHeaders and as
//            discovery.c already does in /lists/<id>/items).
//   NUVIO  — the account's collection folders (collections.c, fed by
//            sync_pull_collections). There is no network here: they are already in memory.
//   SIMKL  — Simkl HAS NO named lists in the API. What it has are the FIVE
//            tracking STATES (/sync/all-items/<type>/<state>). They are
//            real lists and they are the owner's, but they are not "Simkl lists"
//            in Trakt's sense, and this difference shows on screen instead of being
//            disguised. Without the link made in Settings there is no token and the source
//            says so, instead of showing an empty tab.
//
// REQUEST COUNT. This runs on a TV: each tab costs AT MOST ONE request
// (Trakt: one; Nuvio: zero; Simkl: zero to LIST — the five states are
// fixed and only what the person opens is downloaded). Opening a list costs one page
// request.
#ifndef NV_LISTS_H
#define NV_LISTS_H
#include "catalog.h"
#include "collections.h"

// How many lists the screen shows from a source (or from a search). Trakt returns
// up to 30 per page and there is no pagination on screen: scrolling through 60 list cards on a
// D-pad is already more than anyone does while sitting.
#define LST_MAX      64
// Pinned in the Library. Small cap on purpose: it is a shortcuts screen, not
// a second catalog, and each pinned one becomes a line in the profile's file.
#define LST_FIX_MAX  24
// Items downloaded from a Simkl list. The other two sources go through
// desc_vertudo_*, which has its own cap (VT_MAX).
#define LST_ITEMS_MAX 120

typedef enum { LST_TRAKT = 0, LST_SIMKL, LST_NUVIO, LST_SOURCE_N } LstSource;

typedef struct {
  int  source2;             // LstSource
  char title_text[128];
  char author[64];         // owner of the list on Trakt; "" for the other sources
  char description[192];
  long traktId;           // numeric id of the list on Trakt; 0 for the others
  char colId[96];         // id of the collection folder (Nuvio)
  char state[16];        // estado do Simkl ("plantowatch", "watching", ...)
  char media[8];          // "ALL" (Trakt) | "MOVIE" | "TV" — ver a nota sobre tipo em lists.c
  int  items;             // -1 when the source does not report it
  int  likes;          // only Trakt reports it; -1 otherwise
} LstList;

// --- life cycle --------------------------------------------------------------
// Reads the ACTIVE profile's pinned ones (profiles_active()) and reapplies the ones that go to the
// Home. Idempotent; call it when opening the Library.
void lst_start(void);
// Releases what is in MEMORY, without touching any file. The next read reloads
// from disk — and the lst_forget/lst_start pair is exactly what an app
// restart does, which is how the test uses it.
void lst_forget(void);
// LOGOUT: releases the memory AND DELETES the active profile's file. The pinned lists
// belong to the account that left; leaving them on disk would hand them to the next person
// who used the same profile, and their Trakt list row would stay on the
// home — the same defect trakt_forget exists to avoid.
//
// ONE LINE IS MISSING FOR THIS TO HAPPEN BY ITSELF, and it lives in the logout of
// settings.c, next to `row_forget()`:
//
//     row_forget();
//     lst_forget_account();      // <- this one
//
// I tried hooking it onto row_forget so as not to touch settings.c and it BROKE
// tests/rows.sh: that test compiles rows.c ALONE, with doubles of
// data_write/data_read, exactly so as not to drag in network or disk — and its
// header says so. A dependency from rows.c to here dismantles that
// guarantee, which is worth more than the convenience of not editing another file.
void lst_forget_account(void);

// --- list catalog ------------------------------------------------------------
// Requests the lists of `fonte`. Does not block: starts a thread when there is network
// work to do and returns right away. Repeating the same source with a result in hand does not
// redo the request.
void lst_request(int source2);
// Searches Trakt's PUBLIC lists. Empty `termo` requests /lists/trending.
void lst_fetch(const char *term);
// The profile's PINNED ones, in place of a source. No network.
void lst_request_pinned(void);

int  lst_loading(void);
int  lst_n(void);
const LstList *lst_list(int i);
// Reason the list came back empty, already in Portuguese and ready for i18n: "" =
// there is no reason to show (it came back full, or is still loading).
const char *lst_notice(void);

// --- pin and take to the Home ------------------------------------------------
int  lst_pinned(const LstList *l);
int  lst_in_home(const LstList *l);
// Pins (or unpins) in the Library. Saves right away. Returns the NEW state.
int  lst_toggle_pinned(const LstList *l);
// Turns the list on (or off) on the Home. Returns the NEW state.
//
// REUSES THE PATH THAT ALREADY EXISTS, and does not invent a second one: a Trakt list
// becomes a collection folder with source `prov="trakt"` + `traktList`, which is
// exactly what the site's editor saves (collections.c) and what
// desc_see_all_source already knows how to fetch (discovery.c, /lists/<id>/items). A
// Nuvio folder already IS a collection: what changes is only the on/off of its row
// in rows.c.
//
// SIMKL DOES NOT GO TO THE HOME and the screen says why: the collection row only
// knows how to request addon catalog, TMDB or Trakt. Pushing Simkl in there would require a
// fourth provider in discovery.c, which is not this screen's business.
int  lst_toggle_home(const LstList *l);
// 0 when this list cannot go to the Home, with the reason in `porque`.
int  lst_accepts_home(const LstList *l, const char **because);

// --- open a list -------------------------------------------------------------
// Starts loading the items of `l`. Trakt and Nuvio go through desc_see_all_source /
// desc_see_all_filter; Simkl has its own thread (there is no Simkl provider in
// vertudo). `midia` overrides l->midia ("MOVIE"/"TV") — see the note on the single
// type per request in lists.c.
void lst_open(const LstList *l, const char *media);
int  lst_items_n(void);
int  lst_item(int i, CatItem *dst);
int  lst_items_loading(void);
int  lst_items_error(void);     // the source did not answer (not "empty")
// Requests the next page, when the source paginates. No effect on Simkl (a single
// round) and when the previous one came back short.
void lst_items_more(void);

// --- JSON reading, exposed for the tests -------------------------------------
// Formats Trakt returns for lists. The three carry the SAME list object;
// only what comes around it changes.
enum { LST_JS_MY = 0,   // /users/me/lists -> [ {lista} ]
       LST_JS_ENVELOPE };   // /search/list, /lists/trending -> [ {"list":{...}} ]
// Replaces the table with whatever is in `json`. Returns how many got in.
int lst_read_trakt(const char *json, int envelope);
// Items of Simkl's /sync/all-items/<type>/<state> into `dst`. `serie` chooses
// between the "shows" vector and the "movies" one. Returns how many.
int lst_read_simkl_items(const char *json, int series2, CatItem *dst, int max);

// Name of the active profile's pinned-items file. Exposed so the test can prove WHERE
// it writes.
const char *lst_file(void);

#endif
