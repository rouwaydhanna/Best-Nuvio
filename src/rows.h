// Home rows: the choice the person makes ON THE TV.
//
// The Addons > Reorder Home screen uses this data for limit, order and
// activation of catalogs and collections. The old shape and size stay saved
// so that the screen change does not erase existing choices.
//
// NONE OF THIS IS SENT TO THE ACCOUNT, and that is not an oversight nor half-done
// work. The lock is written at the top of cat_order.h: the list the TV can
// build is SMALLER than the real one whenever an addon is slow to answer, and pushing
// back would erase the person's configuration on the other devices — measured as
// `{"localItems":54,"remoteItems":43}` on every startup on the OLED65C9. That is why the
// choice made here is LOCAL, lives in data_dir()/fileirasui.txt and BEATS the account's
// when it exists.
//
// FOR WHOEVER GOES TO "COMPLETE THE SYNC" LATER: what is missing is not the push call.
// It is a COMPLETE list of catalogs to push — while the TV only knows the
// addons that answered in this startup, every push erases what it did not see.
// Without solving that, adding the send trades a working local feature
// for silent data loss on the other devices.
#ifndef NV_ROWS_H
#define NV_ROWS_H

// 64 like PREF_MAX in discovery.c and CAT_ORDER_MAX in cat_order.c. Xperience
// alone declares 605 catalogs: the Addons screen lists the FIRST 64 in the
// home's effective order, which are the only ones competing for the (at most 16) drawn
// positions. Listing hundreds in a D-pad list would be unusable and
// the rest would never get close to becoming a row.
// How many rows the Addons screen can list for sorting.
//
// It was 64 and became too small when the per-addon quota (discovery.c) started letting
// every addon declare: in that measurement there were 135 declared catalogs, and those of the
// addon read last — Bingecat — did not make it into the list. That is, besides
// not showing up on the home, they could not even be TURNED ON, which is the other half
// of the report.
//
// 192 DID NOT COVER IT, and the symptom was the same with another face. Measured on the C9 on
// 15/09/2026: the account declares 279 catalogs, `fileirasui-p1.txt` had exactly
// 192 rows (the ceiling, full) and SIX rows that were drawn on the home —
// In Theaters, Dragon Ball (movie and series), Evangelion (movie and series) and Ghost
// in the Shell — did not exist on the rows screen. They could be neither moved nor
// turned off. The owner's report was exactly that: "some rows that
// show up on the home are different from the ones on the reorder screen".
//
// 320 is today's ceiling (~96 KB of table, ~38 KB of file), but the number
// alone never solves it: Xperience declares 605 catalogs on its own.
// That is why row_register started to EVICT a dispensable entry when the
// table fills up, instead of refusing the new one in silence — the rule is there.
// 768 since 20/09/2026: the owner's C9 filled the 320 with Xperience alone (283
// rows, all with a shape coming from the account and therefore "chosen"), and the
// eviction had nothing to evict. ~230 KB of table; fits on both targets.
#define ROW_MAX      768
#define ROW_KEY   192
#define ROW_TITLE   96

// Home row limit. 7 is the owner's request; the ceiling remains the web's
// CAT_ROW_MAX (16) for this runtime, and below 3 the home stops being
// a home.
#define ROW_LIMIT_MIN     3
#define ROW_LIMIT_MAX    16
#define ROW_LIMIT_DEFAULT  7

// Card shapes the home ALREADY implements (the KindRow enum in home.h). The
// Settings screen only offers what the drawing knows how to do, and the translation to
// KindRow happens in home.c, the only place that knows the measurements.
typedef enum {
  ROW_KIND_AUTO = 0,   // as the home decides today (catalog name + prefs)
  ROW_KIND_POSTER,     // ROW_NORMAL   — cartaz em pe 2:3
  ROW_KIND_HIGHLIGHT,   // ROW_HIGHLIGHT — arte deitada grande
  ROW_KIND_COLLECTION,    // ROW_COLLECTION  — deitada intermediaria
  ROW_KIND_SERVICE,    // ROW_SERVICE  — deitada compacta
  ROW_KIND_TOP10,      // ROW_TOP10    — ranking
  // Stays at the end so as not to change the numbers already saved for the types above.
  ROW_KIND_HIGHLIGHT_SQUARE, // ROW_HIGHLIGHT_SQUARE — 4:3 maior
  ROW_KIND_N
} RowKind;

// Size of the row's card, as a factor over the type's measurement. It is not a
// measurement in px because each shape has its own: a factor preserves the proportion
// measured in the web app instead of inventing a second set of numbers.
typedef enum {
  ROW_SIZE_COMPACT = 0, ROW_SIZE_DEFAULT, ROW_SIZE_BIG, ROW_SIZE_N
} RowSize;

const char *row_kind_label(int t);
const char *row_size_label(int t);
float       row_size_scale(int t);

// WHERE THE ROW CAME FROM. Without this the Settings screen lists fifteen loose names
// and there is no way to know that "A24" is a collection group, that "Popular" is a
// Cinemeta catalog and that "Entre amigos" (Among friends) comes from no addon — it was
// exactly the report ("show what is a list and what is a catalog").
//
// IT COMES FROM THE KEY, and not from a new field in the file. The three origins are already
// encoded in it and always have been: the rows the app itself builds have a
// SYNTHETIC key (fixed, written in home.c), a collection group has the prefix
// `collection_` that col_key_group writes, and all the rest is the homeCatalogKey of
// a catalog declared by an addon. Deriving instead of storing means that the
// fileirasui.txt of whoever already uses the app stays valid byte for byte — and that the
// classification cannot go stale.
typedef enum {
  ROW_ORIGIN_APP = 0,   // Continue watching, Among friends, Resume now
  ROW_ORIGIN_COLLECTION,   // grupo de colecoes (chave collection_<id>)
  ROW_ORIGIN_CATALOG,  // catalogo declarado por um addon
  ROW_ORIGIN_N
} RowOrigin;

// Pure: only looks at the key. An empty key counts as ROW_ORIGIN_APP, which is the same
// conservative treatment that shapePinned already gave.
int         row_origin_of(const char *key2);
const char *row_origin_label(int origin);   // "Do app" (From the app) | "Coleção" (Collection) | "Catálogo" (Catalog)
// File name in art/icones for this origin's badge. They are REAL icons
// (the web app's SVG rasterized), not a hand-drawn shape — see gfx_icon.
const char *row_origin_icon(int origin);
// Sentence that explains the origin in the help area, already in Portuguese.
const char *row_origin_help(int origin);

// --- featured title ----------------------------------------------------------
// WHAT FEEDS THE home's FEATURED TITLE. Three answers, and the third is the one the
// owner asked for ("being able to replace it and put whatever I want there"):
//   ""   automatic — the first titles of the catalog, as it always was
//   "*"  random pick from the catalog
//   ...  the key of ONE row: the featured title starts showing that row's titles
//
// The key may point to a row that no longer exists (addon removed).
// Whoever reads treats that as "automatic" instead of erasing the choice: the addon may
// come back, and erasing in silence would make the preference vanish with nobody asking.
const char *row_hero_source(void);
void        row_set_hero_source(const char *key2);

// --- limite ------------------------------------------------------------------
int  row_limit(void);
// When the limit is LOWERED, the ON rows that ended up beyond it become "off the home"
// (hidden), not queued. Owner's decision; see the comment at the definition.
void row_set_limit(int n);
// Explicitly activated on this TV: beats the hiding received from the account.
int  row_on_local(const char *key2);
// TRAKT HOME ROWS (discovery.c, traktDecls): synthetic catalogs whose key
// starts with this prefix. They are offered in the rows sheet but start OFF —
// registered hidden — and only become rows once switched on on this TV.
#define ROW_TRAKT_PREFIX "bn_trakt_"
int  row_eh_trakt(const char *key2);
// SCHEDULE ROW (home.c): the Agenda's upcoming episodes as a timeline. An app
// row, offered in the rows sheet and starting OFF like the Trakt rows.
#define ROW_SCHEDULE_KEY "bn_schedule"
// Rows that are offered but arrive switched off: Trakt rows and the Schedule.
int  row_optional(const char *key2);

// --- on the home, in the queue, out ------------------------------------------
// THE ORDER IS THE QUEUE. The first `limite` ON rows, in local order, are
// the ones the home builds; the ones turned on after that are IN THE QUEUE and enter on their own
// when someone before them is removed; the hidden ones are out. There is no new
// field in the file: it is the same order and the same `oculta` as always, read
// another way — and that is how the queue survives the old file byte for byte.
typedef enum { ROW_IN_HOME = 0, ROW_IN_QUEUE, ROW_OUTSIDE } RowState;
int  row_state(int i);
int  row_n_in_home(void);
int  row_n_queue(void);
// Turns on and puts at the end of the on block. Returns the NEW index (the row moves) and
// writes into `estado` where it landed — NA_HOME when it fit, NA_FILA when the
// home was full. Whoever calls shows "home cheia" (home full) in that case.
int  row_add(int i, int *state);
void row_remove(int i);
// ON beyond the limit that was NOT put in the queue by the person becomes "off".
// Call when opening the sheet. See the definition for the guaranteed-slot protection.
void row_normalize(void);

// --- profile and pruning -----------------------------------------------------
// The choice is PER PROFILE (fileirasui-p<N>.txt; 0 = the old file, which serves
// as the seed for profile 1's first file, and only for it). Call on the
// profile switch.
void row_set_profile(int profile);
// Removes from the list the catalogs of addons that are no longer on the account. `ids` and
// `bases` are the manifest ids and the base URLs of the CURRENT addons; only valid
// after all the manifests of the round have been read. `profileDaList` is the
// profile whose ACCOUNT sent that list (addons_profile_da_list): different from the
// profile of this choice, or 0, prunes nothing. A row with a choice by the person
// (turned off, in the queue, shape, size, featured title) is never pruned. Returns
// how many were removed.
int  row_prune_catalogs(const char *const *ids, const char *const *bases, int n,
                         int profileDaList);

// The addon (manifest id, or base with no id) is NEW for this profile on this TV:
// none of its rows came from the profile's file and none carries a choice. It is
// what decides the guaranteed slot (quota_slot_guaranteed, cat_quota.h).
int  row_addon_new(const char *id, const char *base);

// --- registration of the rows that EXIST ------------------------------------
// Called by whoever builds the list (discovery.c with the declared catalogs,
// home.c with the collection groups). Idempotent, and the FIRST name registered is
// the one that stays — see the note inside row_register. It exists because the Settings
// screen needs to show the turned-off rows TOO: without the registration,
// turning one off would be irreversible from the TV, since it stops showing up in
// cat_row().
//
// `addon` is the NAME of the addon that declares the catalog ("Xperience"); `conteudo` is
// the catalog's "movie"/"series"; `itens` is how many titles the row has NOW
// (-1 when whoever registers does not know yet — discovery registers the candidates
// before requesting any of them). The three are empty/-1 for what is not a
// catalog, and the three may arrive from two different registrars: whoever
// knows first fills in.
//
// THESE THREE DO NOT GO TO THE FILE, on purpose, and there are two reasons:
//   1. The format of fileirasui.txt is positional by tab with the title at the
//      end; adding fields would make the file of whoever already uses the app be
//      DISCARDED row by row (see carregar), losing order and on/off.
//   2. `itens` changes on every sync cycle. Writing here would rewrite the file and
//      bump `revisao` for nothing — the same defect the flickering name already
//      caused. That is why none of the three marks `logDirty`.
void row_register(const char *key2, const char *title_text,
                   const char *addon, const char *content, int items);

// Same as row_register, but NEVER evicts: with a full table the new key
// stays out, quietly. It is for the catalogs that discovery.c's per-addon quota
// did not read in this round (issue #126, Ultra MAX with 174 catalogs and
// a quota of 32): they enter the list so the person can choose one, and choosing
// is what makes the next round's quota read it. They are not worth anyone's slot.
void row_register_if_fits(const char *key2, const char *title_text,
                             const char *addon, const char *content);

// Did the person CHOOSE this row on the TV? Returns its position among the ON rows
// (0 = first) when it is on the home by local choice — on and within the
// limit, or put in the queue by the person —, and -1 when not (unknown,
// hidden, or on only for having entered at the end). It is the question that discovery.c's declaration
// quota asks before deciding which catalogs of a large addon to read.
int row_chosen(const char *key2);

// Writes what row_register accumulated, if there is anything. Call ONCE at the end of the
// sweep that registers: registering 64 new keys with a write on each one is
// 64 rewrites of the file on the first startup, and on webOS each one still goes
// through data.c's flush. The Settings screen mutations keep
// writing right away — there it is one key, one write.
void row_write_log(void);

int         row_n(void);
const char *row_key(int i);
const char *row_title(int i);
int         row_line_hidden(int i);
int         row_line_kind(int i);
int         row_line_size(int i);
// Origin of this row, and what goes with it. `row_line_addon` returns "" when
// no registrar knew how to say (addon that vanished from the account, row read only from
// the file); `row_line_content` returns "Filmes"/"Séries"/""; `row_line_items`
// returns -1 when the row has not been built yet in this session.
int         row_line_origin(int i);
const char *row_line_addon(int i);
const char *row_line_content(int i);
int         row_line_items(int i);
// `row_line_in_home`: the last home built had this row.
// `row_line_view`: some registrar saw it in this session — a catalog that
// discovery declared but the limit cut has vista=1 and inHome=0; an addon row
// that went away has both zeroed and the sheet marks it "Fora da Home" (Off the Home).
int         row_line_in_home(int i);
int         row_line_view(int i);
// 0 when the card shape is NOT this row's choice: "Continuar assistindo"
// takes its shape from `continueWatchingCardStyle`, the friends feed needs the
// card with authorship and a collection group draws shortcuts, not titles. Offering
// the five types on them would be offering a setting with no effect.
int         row_accepts_kind(int i);

// --- mutation (Settings screen) ---------------------------------------------
void row_toggle(int i);
void row_cycle_kind(int i);
void row_cycle_size(int i);
// Swaps the row with its neighbor and returns its new index (the same, if it could not
// move). It is the "pick up and move" gesture of the reorder screen.
// Aligns the Settings list with the order the home draws. Without a local order
// it reorders the screen's block in its order; with a local order the person's order
// stays and new keys enter at the end. Rows the home does not have stay where
// they were and get inHome=0 — moving a collection that only builds late to the end
// would erase the position the person gave it (the sheet marks them "Fora da Home").
// A key from the screen that the list does not know (full table) takes the slot of a
// dead row with no choice. `titulos` may be NULL — without it the rescued row
// shows the key until the next registration.
void row_mirror_order(const char *const *keys,
                        const char *const *titles, int n);
int  row_move(int i, int direction);
// Swaps two catalogs/collections without displacing the app's own rows
// that may exist between them. Includes turned-off rows.
int  row_swap_positions(int i, int j);
// Moves an addon's whole BLOCK up or down, swapping with the whole
// neighboring block. Returns the new index of row `i`, or `i` if it
// could not move.
int  row_move_group(int i, int direction);
// Reorders the whole list by addon: app fixed rows, collections, then catalogs
// grouped by addon name. Marks orderLocal — the sort is the
// person's choice.
void row_sort_by_addon(void);

// --- consulta por chave (discovery.c e home.c) ------------------------------
int   row_hidden(const char *key2);
void  row_hide(const char *key2);   // takes it off Home, like row_remove
int   row_kind(const char *key2);    // ROW_KIND_AUTO when not chosen
float row_scale(const char *key2);  // 1.0 when not chosen

// 1 when a LOCAL order is saved. Without it, row_merge is the identity and the
// account's order (cat_order.c) keeps ruling on its own.
int  row_has_order(void);

// Goes up with every change of this choice. Whoever caches the row list rebuilds
// when this number changes — without it, turning off a row in Settings would only
// take effect after the network swapped the catalog, which is the same defect that the
// preferences signature in home.c already had.
unsigned row_revision(void);

// The rule, in the same format as cat_order_merge: receives the keys in the order they
// already are in and writes into `saida` their INDICES in the final order — first
// those the local choice knows, in local order; then all the others, at the end,
// in the original order. Nothing is discarded.
int  row_merge(const char *const *keys, int n, int *out2, int max);

// Forgets the choice and the registration. Call on logout along with the rest: the home belongs to the
// account of whoever left.
void row_forget(void);

#endif
