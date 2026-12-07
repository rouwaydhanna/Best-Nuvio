// Home rows: the choice the person makes ON THE TV.
//
// The Addons > Reorder Home screen uses this data for limit, order and
// activation of catalogs and collections. The old shape and size stay saved
// so that the screen change does not erase existing choices.
//
// NONE OF THIS IS SENT TO THE ACCOUNT, and that is not an oversight nor half-done
// work. The lock is written at the top of catordem.h: the list the TV can
// build is SMALLER than the real one whenever an addon is slow to answer, and pushing
// back would erase the person's configuration on the other devices — measured as
// `{"localItems":54,"remoteItems":43}` on every startup on the OLED65C9. That is why the
// choice made here is LOCAL, lives in dados_dir()/fileirasui.txt and BEATS the account's
// when it exists.
//
// FOR WHOEVER GOES TO "COMPLETE THE SYNC" LATER: what is missing is not the push call.
// It is a COMPLETE list of catalogs to push — while the TV only knows the
// addons that answered in this startup, every push erases what it did not see.
// Without solving that, adding the send trades a working local feature
// for silent data loss on the other devices.
#ifndef NV_FILEIRAS_H
#define NV_FILEIRAS_H

// 64 like PREF_MAX in descoberta.c and CATORD_MAX in catordem.c. Xperience
// alone declares 605 catalogs: the Addons screen lists the FIRST 64 in the
// home's effective order, which are the only ones competing for the (at most 16) drawn
// positions. Listing hundreds in a D-pad list would be unusable and
// the rest would never get close to becoming a row.
// How many rows the Addons screen can list for sorting.
//
// It was 64 and became too small when the per-addon quota (descoberta.c) started letting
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
// That is why fil_registrar started to EVICT a dispensable entry when the
// table fills up, instead of refusing the new one in silence — the rule is there.
// 768 since 20/09/2026: the owner's C9 filled the 320 with Xperience alone (283
// rows, all with a shape coming from the account and therefore "chosen"), and the
// eviction had nothing to evict. ~230 KB of table; fits on both targets.
#define FIL_MAX      768
#define FIL_CHAVE   192
#define FIL_TITULO   96

// Home row limit. 7 is the owner's request; the ceiling remains the web's
// CAT_FIL_MAX (16) for this runtime, and below 3 the home stops being
// a home.
#define FIL_LIMITE_MIN     3
#define FIL_LIMITE_MAX    16
#define FIL_LIMITE_PADRAO  7

// Card shapes the home ALREADY implements (the TipoFileira enum in home.h). The
// Settings screen only offers what the drawing knows how to do, and the translation to
// TipoFileira happens in home.c, the only place that knows the measurements.
typedef enum {
  FIL_TIPO_AUTO = 0,   // as the home decides today (catalog name + prefs)
  FIL_TIPO_CARTAZ,     // FILEIRA_NORMAL   — cartaz em pe 2:3
  FIL_TIPO_DESTAQUE,   // FILEIRA_DESTAQUE — arte deitada grande
  FIL_TIPO_COLECAO,    // FILEIRA_COLECAO  — deitada intermediaria
  FIL_TIPO_SERVICO,    // FILEIRA_SERVICO  — deitada compacta
  FIL_TIPO_TOP10,      // FILEIRA_TOP10    — ranking
  // Stays at the end so as not to change the numbers already saved for the types above.
  FIL_TIPO_DESTAQUE_QUADRADO, // FILEIRA_DESTAQUE_QUADRADO — 4:3 maior
  FIL_TIPO_N
} FilTipo;

// Size of the row's card, as a factor over the type's measurement. It is not a
// measurement in px because each shape has its own: a factor preserves the proportion
// measured in the web app instead of inventing a second set of numbers.
typedef enum {
  FIL_TAM_COMPACTO = 0, FIL_TAM_PADRAO, FIL_TAM_GRANDE, FIL_TAM_N
} FilTam;

const char *fil_tipo_rotulo(int t);
const char *fil_tam_rotulo(int t);
float       fil_tam_escala(int t);

// WHERE THE ROW CAME FROM. Without this the Settings screen lists fifteen loose names
// and there is no way to know that "A24" is a collection group, that "Popular" is a
// Cinemeta catalog and that "Entre amigos" (Among friends) comes from no addon — it was
// exactly the report ("show what is a list and what is a catalog").
//
// IT COMES FROM THE KEY, and not from a new field in the file. The three origins are already
// encoded in it and always have been: the rows the app itself builds have a
// SYNTHETIC key (fixed, written in home.c), a collection group has the prefix
// `collection_` that col_chave_grupo writes, and all the rest is the homeCatalogKey of
// a catalog declared by an addon. Deriving instead of storing means that the
// fileirasui.txt of whoever already uses the app stays valid byte for byte — and that the
// classification cannot go stale.
typedef enum {
  FIL_ORIGEM_APP = 0,   // Continuar assistindo, Entre amigos, Retomar agora
  FIL_ORIGEM_COLECAO,   // grupo de colecoes (chave collection_<id>)
  FIL_ORIGEM_CATALOGO,  // catalogo declarado por um addon
  FIL_ORIGEM_N
} FilOrigem;

// Pure: only looks at the key. An empty key counts as FIL_ORIGEM_APP, which is the same
// conservative treatment that formaFixa already gave.
int         fil_origem_de(const char *chave);
const char *fil_origem_rotulo(int origem);   // "Do app" (From the app) | "Coleção" (Collection) | "Catálogo" (Catalog)
// File name in art/icones for this origin's badge. They are REAL icons
// (the web app's SVG rasterized), not a hand-drawn shape — see gfx_icone.
const char *fil_origem_icone(int origem);
// Sentence that explains the origin in the help area, already in Portuguese.
const char *fil_origem_ajuda(int origem);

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
const char *fil_hero_fonte(void);
void        fil_definir_hero_fonte(const char *chave);

// --- limite ------------------------------------------------------------------
int  fil_limite(void);
// When the limit is LOWERED, the ON rows that ended up beyond it become "off the home"
// (hidden), not queued. Owner's decision; see the comment at the definition.
void fil_definir_limite(int n);
// Explicitly activated on this TV: beats the hiding received from the account.
int  fil_ligada_local(const char *chave);
// TRAKT HOME ROWS (descoberta.c, traktDecls): synthetic catalogs whose key
// starts with this prefix. They are offered in the rows sheet but start OFF —
// registered hidden — and only become rows once switched on on this TV.
#define FIL_TRAKT_PREFIXO "bn_trakt_"
int  fil_eh_trakt(const char *chave);
// SCHEDULE ROW (home.c): the Agenda's upcoming episodes as a timeline. An app
// row, offered in the rows sheet and starting OFF like the Trakt rows.
#define FIL_AGENDA_CHAVE "bn_schedule"
// Rows that are offered but arrive switched off: Trakt rows and the Schedule.
int  fil_opcional(const char *chave);

// --- on the home, in the queue, out ------------------------------------------
// THE ORDER IS THE QUEUE. The first `limite` ON rows, in local order, are
// the ones the home builds; the ones turned on after that are IN THE QUEUE and enter on their own
// when someone before them is removed; the hidden ones are out. There is no new
// field in the file: it is the same order and the same `oculta` as always, read
// another way — and that is how the queue survives the old file byte for byte.
typedef enum { FIL_NA_HOME = 0, FIL_NA_FILA, FIL_FORA } FilEstado;
int  fil_estado(int i);
int  fil_n_na_home(void);
int  fil_n_fila(void);
// Turns on and puts at the end of the on block. Returns the NEW index (the row moves) and
// writes into `estado` where it landed — NA_HOME when it fit, NA_FILA when the
// home was full. Whoever calls shows "home cheia" (home full) in that case.
int  fil_adicionar(int i, int *estado);
void fil_remover(int i);
// ON beyond the limit that was NOT put in the queue by the person becomes "off".
// Call when opening the sheet. See the definition for the guaranteed-slot protection.
void fil_normalizar(void);

// --- profile and pruning -----------------------------------------------------
// The choice is PER PROFILE (fileirasui-p<N>.txt; 0 = the old file, which serves
// as the seed for profile 1's first file, and only for it). Call on the
// profile switch.
void fil_definir_perfil(int perfil);
// Removes from the list the catalogs of addons that are no longer on the account. `ids` and
// `bases` are the manifest ids and the base URLs of the CURRENT addons; only valid
// after all the manifests of the round have been read. `perfilDaLista` is the
// profile whose ACCOUNT sent that list (addons_perfil_da_lista): different from the
// profile of this choice, or 0, prunes nothing. A row with a choice by the person
// (turned off, in the queue, shape, size, featured title) is never pruned. Returns
// how many were removed.
int  fil_podar_catalogos(const char *const *ids, const char *const *bases, int n,
                         int perfilDaLista);

// The addon (manifest id, or base with no id) is NEW for this profile on this TV:
// none of its rows came from the profile's file and none carries a choice. It is
// what decides the guaranteed slot (cota_vaga_garantida, cotacat.h).
int  fil_addon_novo(const char *id, const char *base);

// --- registration of the rows that EXIST ------------------------------------
// Called by whoever builds the list (descoberta.c with the declared catalogs,
// home.c with the collection groups). Idempotent, and the FIRST name registered is
// the one that stays — see the note inside fil_registrar. It exists because the Settings
// screen needs to show the turned-off rows TOO: without the registration,
// turning one off would be irreversible from the TV, since it stops showing up in
// cat_fileira().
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
//      caused. That is why none of the three marks `registroSujo`.
void fil_registrar(const char *chave, const char *titulo,
                   const char *addon, const char *conteudo, int itens);

// Same as fil_registrar, but NEVER evicts: with a full table the new key
// stays out, quietly. It is for the catalogs that descoberta.c's per-addon quota
// did not read in this round (issue #126, Ultra MAX with 174 catalogs and
// a quota of 32): they enter the list so the person can choose one, and choosing
// is what makes the next round's quota read it. They are not worth anyone's slot.
void fil_registrar_se_couber(const char *chave, const char *titulo,
                             const char *addon, const char *conteudo);

// Did the person CHOOSE this row on the TV? Returns its position among the ON rows
// (0 = first) when it is on the home by local choice — on and within the
// limit, or put in the queue by the person —, and -1 when not (unknown,
// hidden, or on only for having entered at the end). It is the question that descoberta.c's declaration
// quota asks before deciding which catalogs of a large addon to read.
int fil_escolhida(const char *chave);

// Writes what fil_registrar accumulated, if there is anything. Call ONCE at the end of the
// sweep that registers: registering 64 new keys with a write on each one is
// 64 rewrites of the file on the first startup, and on webOS each one still goes
// through dados.c's flush. The Settings screen mutations keep
// writing right away — there it is one key, one write.
void fil_gravar_registro(void);

int         fil_n(void);
const char *fil_chave(int i);
const char *fil_titulo(int i);
int         fil_linha_oculta(int i);
int         fil_linha_tipo(int i);
int         fil_linha_tam(int i);
// Origin of this row, and what goes with it. `fil_linha_addon` returns "" when
// no registrar knew how to say (addon that vanished from the account, row read only from
// the file); `fil_linha_conteudo` returns "Filmes"/"Séries"/""; `fil_linha_itens`
// returns -1 when the row has not been built yet in this session.
int         fil_linha_origem(int i);
const char *fil_linha_addon(int i);
const char *fil_linha_conteudo(int i);
int         fil_linha_itens(int i);
// `fil_linha_na_home`: the last home built had this row.
// `fil_linha_vista`: some registrar saw it in this session — a catalog that
// discovery declared but the limit cut has vista=1 and naHome=0; an addon row
// that went away has both zeroed and the sheet marks it "Fora da Home" (Off the Home).
int         fil_linha_na_home(int i);
int         fil_linha_vista(int i);
// 0 when the card shape is NOT this row's choice: "Continuar assistindo"
// takes its shape from `continueWatchingCardStyle`, the friends feed needs the
// card with authorship and a collection group draws shortcuts, not titles. Offering
// the five types on them would be offering a setting with no effect.
int         fil_aceita_tipo(int i);

// --- mutation (Settings screen) ---------------------------------------------
void fil_alternar(int i);
void fil_ciclar_tipo(int i);
void fil_ciclar_tam(int i);
// Swaps the row with its neighbor and returns its new index (the same, if it could not
// move). It is the "pick up and move" gesture of the reorder screen.
// Aligns the Settings list with the order the home draws. Without a local order
// it reorders the screen's block in its order; with a local order the person's order
// stays and new keys enter at the end. Rows the home does not have stay where
// they were and get naHome=0 — moving a collection that only builds late to the end
// would erase the position the person gave it (the sheet marks them "Fora da Home").
// A key from the screen that the list does not know (full table) takes the slot of a
// dead row with no choice. `titulos` may be NULL — without it the rescued row
// shows the key until the next registration.
void fil_espelhar_ordem(const char *const *chaves,
                        const char *const *titulos, int n);
int  fil_mover(int i, int direcao);
// Swaps two catalogs/collections without displacing the app's own rows
// that may exist between them. Includes turned-off rows.
int  fil_trocar_posicoes(int i, int j);
// Moves an addon's whole BLOCK up or down, swapping with the whole
// neighboring block. Returns the new index of row `i`, or `i` if it
// could not move.
int  fil_mover_grupo(int i, int direcao);
// Reorders the whole list by addon: app fixed rows, collections, then catalogs
// grouped by addon name. Marks ordemLocal — the sort is the
// person's choice.
void fil_ordenar_por_addon(void);

// --- consulta por chave (descoberta.c e home.c) ------------------------------
int   fil_oculta(const char *chave);
int   fil_tipo(const char *chave);    // FIL_TIPO_AUTO when not chosen
float fil_escala(const char *chave);  // 1.0 when not chosen

// 1 when a LOCAL order is saved. Without it, fil_unir is the identity and the
// account's order (catordem.c) keeps ruling on its own.
int  fil_tem_ordem(void);

// Goes up with every change of this choice. Whoever caches the row list rebuilds
// when this number changes — without it, turning off a row in Settings would only
// take effect after the network swapped the catalog, which is the same defect that the
// preferences signature in home.c already had.
unsigned fil_revisao(void);

// The rule, in the same format as catordem_unir: receives the keys in the order they
// already are in and writes into `saida` their INDICES in the final order — first
// those the local choice knows, in local order; then all the others, at the end,
// in the original order. Nothing is discarded.
int  fil_unir(const char *const *chaves, int n, int *saida, int max);

// Forgets the choice and the registration. Call on logout along with the rest: the home belongs to the
// account of whoever left.
void fil_esquecer(void);

#endif
