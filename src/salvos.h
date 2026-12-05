// SALVOS: the "want to watch" list that survives the next startup.
//
// THE DEFECT THIS FIXES, and it is a big one. The detail view's "+" (app.c,
// detail_pediu_marcar) and the poster menu's "Adicionar a biblioteca"
// (ctxmenu.c, OP_LISTA) did exactly three things:
//
//   biblioteca_alternar_lista(i)  -> only rebuilds the grid, stores nothing
//   trakt_watchlist(imdb, ...)    -> needs a Trakt token
//   cat_definir_na_lista(i, ...)  -> marks the item IN MEMORY
//
// None of the three writes to disk. And `CatItem.naLista` is erased on every
// republication of the catalog (cat_definir_tudo), which discovery does several
// times per cycle — the same reason contalib.c needed contalib_reconciliar.
// That is: WHOEVER HAD NO TRAKT LINKED COULD NOT SAVE ANYTHING. The button lit
// up, the item entered the Library, and vanished by itself on the first
// discovery cycle or when the app closed. No log, no error.
//
// This module is the missing backing: a local list, written to salvos.txt by
// the same atomic dados_gravar that the session uses, reapplied to the catalog
// by salvos_reconciliar on every frame. It does NOT replace Trakt or the
// account — it is the third source that lands on the SAME `CatItem.naLista`
// mark, alongside the Trakt watchlist (descoberta.c) and the account's library
// (contalib.c).
//
// WHY NOT A FOURTH SURFACE. The owner's sibling app (tvOS) once had four "+"
// buttons writing to four different places, and the symptom was the saved
// title showing up on one screen and not on another. Here the rule is
// explicit: there is ONE read destination (`CatItem.naLista`) and everyone
// writes to it. This module only guarantees that the mark survives on disk.
//
// WHERE IT STOPS: it does not talk to the network. Whoever publishes to Trakt
// is still app.c/ctxmenu.c, and whoever reads the account is still contalib.c.
#ifndef NV_SALVOS_H
#define NV_SALVOS_H

#include "catalogo.h"
#include <stddef.h>

// Ceiling of the local list. IT WAS 300 IN A STATIC ARRAY, and the 301st saved
// title was REFUSED — just a line in the log, with the "+" button lighting up
// all the same. The person saw exactly what Owlphibia29's issue describes:
// "what I add now doesn't show up". Now the list lives on the heap and grows
// with use (~800 bytes per title, nothing allocated for whoever does not save),
// and this number is just the safety ceiling. When it is reached THE OLDEST
// leaves the local list, never the one just saved — and the log says which one
// left.
#define SALVOS_MAX 2000

typedef struct {
  char id[24];        // IMDb ("tt0111161"). Vazio nunca entra na lista.
  char tipo[8];       // "movie" | "series"
  char titulo[160];
  char poster[512];
  char meta[96];      // "2002" or "2022 · 3 temporadas", as it comes from the catalog
  int  nota;          // imdb_rating em porcentagem; 0 = desconhecida
  long long quandoS;  // time(NULL) of the save, for "Salvo há 2 horas"
} SalvoItem;

// Reads salvos.txt. Call ONCE at startup, after dados_iniciar — without a data
// folder this is a silent no-op and the list starts empty (the log in dados.c
// already explained why there is no folder).
void salvos_iniciar(void);

int  salvos_n(void);
// Goes up on every change to the local list. Cheap to read per frame.
unsigned salvos_revisao(void);
const SalvoItem *salvos_item(int i);        // NULL fora da faixa

// 1 when `imdb` is in the LOCAL list. It does not answer for the Trakt
// watchlist or the account's library: for "is this title saved?" in the
// interface, the right thing is still `CatItem.naLista`, which merges the three
// sources.
int  salvos_tem(const char *imdb);

// Puts the title in or takes it out of the local list and SAVES. Idempotent in
// both directions. Returns 1 if the list changed.
//
// It receives the whole CatItem because the list needs to keep title, poster
// and meta to be able to draw itself BEFORE discovery brings the catalog back —
// on the next startup the panel opens before any catalog exists, and a list of
// bare ids would draw eight gray rectangles with no name.
int  salvos_definir(const CatItem *ci, int salvo);

// Marks in the catalog (naLista) everything that is in the local list. Returns
// how many ended up marked. MAIN THREAD only.
//
// NEVER UNMARKS, for the same reason that contalib_aplicar_catalogo does not
// unmark: absence here does not prove absence on Trakt or in the account.
int  salvos_aplicar_catalogo(void);

// Reapplies if the catalog was REPLACED since the last application. Call per
// frame; in the common case it costs an integer comparison and a short strcmp.
// Same mechanism and same reason as contalib_reconciliar — see the long note
// there, it applies word for word to this module.
void salvos_reconciliar(void);

// THE SAME TITLE WITH TWO IDS. The catalog keeps the series with progress as
// "tt123:1:2" (the "Continuar assistindo" card, see descoberta.c/trakt.c), and
// the local list, the account and the watchlist keep "tt123". Comparing with
// strcmp made the Salvos panel show Widows Bay TWICE, both at the same episode
// (the local row pulls the progress from the catalog's "tt123:1:2" copy, and
// the copy comes in again as a row of its own). The rule is catalogo.c's
// (mesmoTitulo): the only suffix that is ignored is ":<season>:<episode>" in
// digits. "tmdb:55" and "kitsu:12" remain whole ids — cutting at the first ':'
// once turned every "cs:channel:..." channel into the same title (#37).
int  salvos_mesmo_titulo(const char *a, const char *b);
// `id` without the ":<t>:<e>" suffix in `out`. An id without that suffix comes
// out the same.
void salvos_id_titulo(const char *id, char *out, size_t tam);

// THE UNION THAT THE INTERFACE SHOWS AS "SALVOS": the local list, in insertion
// order, and then each TITLE of the catalog with naLista — only once, however
// many copies the catalog has of it (the same title lives in several rows, each
// with its own copy) and however many ids it uses.
//   local >= 0: index in salvos_item(); `cat` is the catalog copy that has its
//               progress (-1 if none).
//   local <  0: only the catalog has it; `cat` is the index.
// Returns how many entries it wrote (at most `cap`). MAIN THREAD only.
typedef struct { int local, cat; } SalvosEntrada;
int  salvos_uniao(SalvosEntrada *out, int cap);

// Erases the device's list. Call from sync_esquecer_usuario: the "want to
// watch" list is as personal as the token, and on a living room TV signing out
// has to really erase.
void salvos_esquecer(void);

#endif
