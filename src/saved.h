// SALVOS: the "want to watch" list that survives the next startup.
//
// THE DEFECT THIS FIXES, and it is a big one. The detail view's "+" (app.c,
// detail_asked_mark) and the poster menu's "Adicionar a biblioteca"
// (ctxmenu.c, OP_LIST) did exactly three things:
//
//   library_toggle_list(i)  -> only rebuilds the grid, stores nothing
//   trakt_watchlist(imdb, ...)    -> needs a Trakt token
//   cat_set_in_list(i, ...)  -> marks the item IN MEMORY
//
// None of the three writes to disk. And `CatItem.inList` is erased on every
// republication of the catalog (cat_set_all), which discovery does several
// times per cycle — the same reason account_lib.c needed account_lib_reconcile.
// That is: WHOEVER HAD NO TRAKT LINKED COULD NOT SAVE ANYTHING. The button lit
// up, the item entered the Library, and vanished by itself on the first
// discovery cycle or when the app closed. No log, no error.
//
// This module is the missing backing: a local list, written to salvos.txt by
// the same atomic data_write that the session uses, reapplied to the catalog
// by saved_reconcile on every frame. It does NOT replace Trakt or the
// account — it is the third source that lands on the SAME `CatItem.inList`
// mark, alongside the Trakt watchlist (discovery.c) and the account's library
// (account_lib.c).
//
// WHY NOT A FOURTH SURFACE. The owner's sibling app (tvOS) once had four "+"
// buttons writing to four different places, and the symptom was the saved
// title showing up on one screen and not on another. Here the rule is
// explicit: there is ONE read destination (`CatItem.inList`) and everyone
// writes to it. This module only guarantees that the mark survives on disk.
//
// WHERE IT STOPS: it does not talk to the network. Whoever publishes to Trakt
// is still app.c/ctxmenu.c, and whoever reads the account is still account_lib.c.
#ifndef NV_SAVED_H
#define NV_SAVED_H

#include "catalog.h"
#include <stddef.h>

// Ceiling of the local list. IT WAS 300 IN A STATIC ARRAY, and the 301st saved
// title was REFUSED — just a line in the log, with the "+" button lighting up
// all the same. The person saw exactly what Owlphibia29's issue describes:
// "what I add now doesn't show up". Now the list lives on the heap and grows
// with use (~800 bytes per title, nothing allocated for whoever does not save),
// and this number is just the safety ceiling. When it is reached THE OLDEST
// leaves the local list, never the one just saved — and the log says which one
// left.
#define SAVED_MAX 2000

typedef struct {
  char id[24];        // IMDb ("tt0111161"). Empty never enters the list.
  char kind[8];       // "movie" | "series"
  char title_text[160];
  char poster[512];
  char meta[96];      // "2002" or "2022 · 3 temporadas", as it comes from the catalog
  int  rating;          // imdb_rating em porcentagem; 0 = desconhecida
  long long whenS;  // time(NULL) of the save, for "Salvo há 2 horas"
} SavedItem;

// Reads salvos.txt. Call ONCE at startup, after data_start — without a data
// folder this is a silent no-op and the list starts empty (the log in data.c
// already explained why there is no folder).
void saved_start(void);
void saved_reload(void);     // the file was put back from a copy (backup.h)

int  saved_n(void);
// Goes up on every change to the local list. Cheap to read per frame.
unsigned saved_revision(void);
const SavedItem *saved_item(int i);        // NULL out of range

// 1 when `imdb` is in the LOCAL list. It does not answer for the Trakt
// watchlist or the account's library: for "is this title saved?" in the
// interface, the right thing is still `CatItem.inList`, which merges the three
// sources.
int  saved_has(const char *imdb);

// Puts the title in or takes it out of the local list and SAVES. Idempotent in
// both directions. Returns 1 if the list changed.
//
// It receives the whole CatItem because the list needs to keep title, poster
// and meta to be able to draw itself BEFORE discovery brings the catalog back —
// on the next startup the panel opens before any catalog exists, and a list of
// bare ids would draw eight gray rectangles with no name.
int  saved_set(const CatItem *ci, int saved);

// Undo of the last saved_set(…, 0): the title goes back to the place and date it
// had, and is no longer marked as unsaved here. Main thread only.
void saved_undo(const char *imdb);

// When this title was UNSAVED on this TV (epoch ms), or 0 if it was not, or was
// saved again since. A source that still lists the title from before that
// moment must not bring it back: the Nuvio account has no removal from here
// (see sync.c), and a Trakt read already in flight still carries it. A save on
// another device after it is newer and wins.
long long saved_removed_ms(const char *id);

// Marks in the catalog (inList) everything that is in the local list. Returns
// how many ended up marked. MAIN THREAD only.
//
// NEVER UNMARKS, for the same reason that account_lib_apply_catalog does not
// unmark: absence here does not prove absence on Trakt or in the account.
int  saved_apply_catalog(void);

// Reapplies if the catalog was REPLACED since the last application. Call per
// frame; in the common case it costs an integer comparison and a short strcmp.
// Same mechanism and same reason as account_lib_reconcile — see the long note
// there, it applies word for word to this module.
void saved_reconcile(void);

// THE SAME TITLE WITH TWO IDS. The catalog keeps the series with progress as
// "tt123:1:2" (the "Continuar assistindo" card, see discovery.c/trakt.c), and
// the local list, the account and the watchlist keep "tt123". Comparing with
// strcmp made the Salvos panel show Widows Bay TWICE, both at the same episode
// (the local row pulls the progress from the catalog's "tt123:1:2" copy, and
// the copy comes in again as a row of its own). The rule is catalog.c's
// (sameTitle): the only suffix that is ignored is ":<season>:<episode>" in
// digits. "tmdb:55" and "kitsu:12" remain whole ids — cutting at the first ':'
// once turned every "cs:channel:..." channel into the same title (#37).
int  saved_same_title(const char *a, const char *b);
// `id` without the ":<t>:<e>" suffix in `out`. An id without that suffix comes
// out the same.
void saved_id_title(const char *id, char *out, size_t size);

// THE UNION THAT THE INTERFACE SHOWS AS "SALVOS": the local list, in insertion
// order, and then each TITLE of the catalog with inList — only once, however
// many copies the catalog has of it (the same title lives in several rows, each
// with its own copy) and however many ids it uses.
//   local >= 0: index in saved_item(); `cat` is the catalog copy that has its
//               progress (-1 if none).
//   local <  0: only the catalog has it; `cat` is the index.
// Returns how many entries it wrote (at most `cap`). MAIN THREAD only.
typedef struct { int local, cat; } SavedEntry;
int  saved_union(SavedEntry *out, int cap);

// Erases the device's list. Call from sync_forget_user: the "want to
// watch" list is as personal as the token, and on a living room TV signing out
// has to really erase.
void saved_forget(void);

#endif
