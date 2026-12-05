// Catalog of titles coming from a file, in place of the lists fixed in code.
//
// It exists because testing layout with invented names hides real problems: the real
// titles have very different lengths ("CODA" versus "Assassinos
// da Lua das Flores"), accents, and synopses that do not fit in three lines. Each
// item also carries the title's LOGO, which is what Apple's app draws in
// place of the name in text.
#ifndef NV_CATALOGO_H
#define NV_CATALOGO_H

// 40 titles today (14 from the owner's history + 26 from the catalogs). The
// headroom avoids the silent truncation that already happened: with 32 the last
// eight vanished without warning.
// There is no catalog cap anymore: the vector grows as the network delivers. A
// fixed number here was always arbitrary — it started at 32, became 48, 160, 260,
// and the owner's watchlist kept hitting the limit. What really limits is the
// TEXTURE cache, which has its own cap and only keeps what is on screen; the
// item itself costs ~3.5 KB of text.
//
// CAT_MAX survives only as a safety cap against an absurd response.
#define CAT_MAX 2000
#define CAT_TEMP_MAX 64
// Cast stored per title. Cinemeta brings 3-5 names in the meta's `cast` and that
// is what the screen showed (issue #94); TMDB completes the row, which
// fotosDoElenco adds after enriching the ones that already came. The detail
// page draws up to NV_DETF_EL_MAX (18), so 12 still does not fill the whole
// row — it is the cap that fits without bloating the CatItem the cache writes to disk.
#define CAT_ELENCO_MAX 12

typedef struct {
  char backdrop[512];
  // Art variants preserved for the hero. `backdrop` remains the effective
  // catalog art, while these three keep the origins when they arrive
  // separately — without forcing the TV to query the network when switching
  // the source in Settings.
  char backdropCatalogo[512]; // background vindo do addon/Cinemeta
  char backdropTmdb[512];     // backdrop vindo do TMDB
  char backdropTrakt[512];    // fanart vindo do Trakt
  char poster[512];
  char logo[512];      // empty when the title has no logo
  char titulo[160];
  char genero[160];    // "Programa de TV · Drama · Misterio"
  char meta[96];       // "2022 · 3 temporadas"
  char classificacao[8];
  char sinopse[900];
  // Real cast: name, role and the photo (when TMDB has it). Without this the
  // "Cast and crew" section ends up with made-up names, and made-up names do not
  // test the layout — the real ones have lengths that break the column.
  // `tmdb` is the PERSON's id on TMDB, not the title's: it is the key to open
  // their filmography (/person/<id>?append_to_response=combined_credits), which
  // is what the web does in `openCastDetail`. Without it the only path would be
  // searching by name, which fails on namesakes and on accented names.
  struct { char nome[64]; char papel[64]; char foto[512]; long tmdb; } elenco[CAT_ELENCO_MAX];
  int nElenco;
  char direcao[128];
  // Critic score as a percentage and the logo of the service where the title is.
  // They are the two things the Apple app's technical line shows besides the
  // year and the duration — without them the line has half the information.
  int  nota;              // 0 = desconhecida
  // Production countries, for the detail's last meta line (the web shows
  // 'United States of America' there). Comes from /meta, not from the catalog.
  char pais[64];
  char provLogo[512];
  char provNome[64];
  // Where to watch besides the subscription: rental and purchase in TMDB's BR region.
  // Empty = the service does not offer the title that way here. The detail
  // shrinks the section accordingly — a card with no data is worse than its absence.
  char alugLogo[512];
  char alugNome[64];
  char compLogo[512];
  char compNome[64];
  // The title's IMDb identifier ("tt11280740") and the type the addons use
  // ("movie"/"series"). Comes from art/ids.txt, resolved by Cinemeta — without it
  // there is no way to ask any addon for sources.
  // How much of the title the owner has already watched, 0..100. Comes from the web app (key
  // watchProgressItems), fourth column of extra.txt. 0 = not started.
  int  progresso;
  // Card caption in "Continue Watching". A series shows "S1, E8 · 16 min";
  // a movie shows only the time remaining. Season/episode stay 0 for a movie,
  // and that is what tells the two cases apart when drawing.
  int  temporada, episodio;
  int  restanteMin;
  char nomeEpisodio[120]; // title of the episode in progress, never the file name
  // Seasons the series has, in order. Comes from Cinemeta's `videos` field,
  // fetched when the title opens. 0 = not known yet (or it is a movie), and the
  // tabs fall back to the default of 3 that used to be hardcoded.
  //
  // 64 AND NOT 12 (#79, Owlphibia: South Park and The Simpsons stopped at S12).
  // 12 was what fit in the tab row without scrolling; South Park has 27
  // seasons, The Simpsons 37, SNL 50. The row scrolls; the cap only needs to
  // fit in the struct. Changing the size invalidates the disk cache on its own (see
  // the note about sizeof(CatItem) below).
  int  temporadas[CAT_TEMP_MAX];
  int  nTemporadas;
  // Comes from Trakt: 1 if it is on the owner's watchlist, 1 if it is in their collection.
  // They live on the item and not in a separate library table because the catalog is
  // rebuilt from the network — an index-based table would point to another title
  // after the first refresh.
  int  naLista, naColecao;
  // 64 AND NOT 16. The field was born for "tt11280740", and 16 was enough. A
  // channel addon's id is "cs:channel:globo-tv-integracao-ituiutaba" — 16 bytes
  // cut EVERY Globo channel at "cs:channel:glob": they all became the same
  // item (clicking one opened another), and /stream/channel/cs:channel:glob.json
  // came back empty ("source error"). Measured on the Mac with the owner's account, #37.
  // The disk cache carries sizeof(CatItem) in the header and invalidates itself
  // with this change.
  char imdb[64];
  char tipo[8];
  // Some catalogs publish an anthology season as its own title.
  // `imdb` remains the card's identity; the main series' ID is used
  // only to query episodes, sources and progress for that season.
  char imdbFonte[24];
  int temporadaFonte;
  // Social feed authorship, separate from the movie's metadata.
  char socialNome[96], socialSlug[128], socialAvatar[768], socialAcao[64];
  // The title's id on TMDB, when the search by imdb_id has already resolved it (see
  // fotosDoElenco in descoberta.c). It used to be discarded; it is how we get to the
  // movie's COLLECTION, which TMDB only exposes by its own id.
  long tmdb;
  // WHEN this was last seen, in ms since the epoch. 0 = unknown.
  //
  // It exists to sort the "Continue watching" row, which now merges TWO
  // sources (Trakt's /sync/playback and the Nuvio account's progress, which is what
  // arrives from the phone). Without a timestamp that travels WITH the item there is no way to decide
  // which of the two versions of the same work is current, and the row would come out in the order
  // of whoever answered first.
  //
  // It has to live in the CatItem, and not in a parallel vector, because
  // trakt_enfeitar_lote COMPACTS the batch (drops whatever ended up without a poster or
  // "up next" without confirmation): a vector of timestamps indexed by position
  // goes out of sync there, silently.
  long long retomadoMs;
} CatItem;

static inline const char *cat_id_fonte(const CatItem *item) {
  return item && item->imdbFonte[0] ? item->imdbFonte : item ? item->imdb : "";
}

// A series episode. Comes from art/episodios.txt, generated from Cinemeta's
// `videos` field (/meta/series/<id>.json) — the same episodes the addons
// index, so what the screen lists is what you can ask a source for.
typedef struct {
  int  temporada, episodio;
  char nome[120];
  char duracao[16];    // "38 min"; empty when Cinemeta does not report it
  // Date spelled out IN FULL, like the web: "27 de janeiro de 2023". It uses
  // toLocaleDateString with {month:"long", day:"numeric", year:"numeric"}
  // (metaDetailsScreen.js:1387) — "27/01/2023" was the port's invention. 16 bytes
  // did not fit: "15 de novembro de 2024" has 22.
  //
  // Whoever draws it shortens it to just the year when `showFullReleaseDate` is
  // off (ajustes_data_completa()); the year is the last 4 characters.
  char data[40];
  char sinopse[420];
  char thumb[512];     // episode still; empty falls back to the title's art
  // Episode rating x10 (83 = 8.3), 0 = unknown. Cinemeta has no vote
  // per episode; TMDB fills it in (/tv/<id>/season/<n>), one trip per
  // season, on the desc_episodios thread (issue #87). The field does NOT invalidate
  // any cache: the only binary dump is the CatItem one (catalogo-rede.bin) and
  // episodios.txt is text, field by field — both read what they know how to read.
  int  nota;
} CatEp;

// Reads <dir>/catalogo.txt. Returns how many items it loaded (0 = none, and the
// caller must carry on with whatever it has).
int  cat_carregar(const char *dirArte);

// --- DISK CACHE OF THE NETWORK-BUILT CATALOG ---------------------------------
//
// Measured on the TV: 14.5 s between opening the app and the network catalog being complete, and
// EVERY launch redid the ~30 requests. The PACKAGE catalog (catalogo.txt)
// covered that gap with 40 static titles that are not the owner's.
//
// Here what discovery built is written as it is in memory and read back on the
// next launch, before any network. The network keeps running on top and
// replaces it when it arrives — the cache is not the truth, it is what to show while
// the truth does not arrive.
//
// BINARY format and not text: CatItem is POD (only char vectors and integers,
// no pointers), so writing in bulk is correct and avoids a serializer
// that would have to be kept in sync with the struct with every new field. The
// header stores `sizeof(CatItem)` and a version: if the struct changes, the file
// is REJECTED instead of being read crooked. Reading garbage here would be worse than having no cache.
//
// WHERE THE FILE LIVES. `dirArte` stays as a parameter for compatibility with
// the callers, but it is the LAST resort: both functions prefer dados_dir(),
// the writable folder discovered at startup. On the Tizen target `dirArte` is /app/art,
// which comes from --preload-file and is therefore MEMFS — RAM wiped on every reload —,
// and there the cache NEVER survived closing the app: every launch redid the ~30
// requests and the 14.5 s measured above. The choice stays inside catalogo.c, and not
// in the callers, because the reader (home.c) and the writer (descoberta.c) are
// different files and have to agree. See the long note in caminhoCache.
int  cat_gravar_cache(const char *dirArte);
int  cat_gravar_cache_se_identidade(const char *dirArte, const char *donoEsperado,
                                    int perfilEsperado);
// Returns 1 if it loaded. Call AFTER cat_carregar: it replaces the package
// catalog when the cache exists and is valid.
int  cat_ler_cache(const char *dirArte);

// DELETES THE CATALOG CACHE. 1 if there was a file and it was removed.
//
// MUST BE CALLED ON LOGOUT, in sync_esquecer_usuario, along with the other eleven
// things that are already forgotten there. Without it, the first launch after
// switching accounts shows the PREVIOUS account's home — watchlist, continue
// watching, friends feed with name and avatar — until the network replaces it.
//
// And the damage does not stop at cosmetic: each CatFileira stores `base[600]`, a field of that
// size because Xperience embeds a JWT in the addon's PATH (see the field's
// note). A cache that survives logout is the previous user's credential
// left on disk, the same kind that got collections.json excluded from
// the package in tools/arm.sh.
//
// The header also stores the identity (the JWT's `sub` and the active profile) and
// cat_ler_cache REJECTS AND DELETES whatever does not match — but that is the safety
// net, not the front door: as long as the file is there, it will be
// there. The check covers a case that logout does not see, switching PROFILE within
// the same account, which does not go through sync_esquecer_usuario.
int  cat_apagar_cache(void);
// 1 while what is on screen came from the CACHE, and not from this session's network.
//
// Discovery publishes each row as soon as it arrives, which is right on an empty
// screen and WRONG over the cache: the home would go from 16 rows to 1 and
// grow back in front of the owner. With the cache up, it waits for the
// complete catalog. Without a cache, it publishes in parts as before.
int  cat_do_cache(void);
void cat_cache_substituido(void);

int  cat_n(void);
// The returned pointer (and its fields: backdrop, poster, logo) is valid until the
// END OF THE FRAME in which it was requested, even if discovery swaps the catalog
// any number of times in the meantime. Do not keep it from one frame to the next:
// keep the index, or copy. See cat_quadro.
const CatItem *cat_item(int i);
// FRAME TURNOVER, called by the draw thread at the start of each frame
// (main.c), at a point where no cat_item() pointer is in hand.
//
// It decides when a swapped-out block can be freed. Before, it died on the
// NEXT swap — and two swaps within one frame (per-row publishing,
// or the assembly alongside the "Continue watching" thread) freed the
// block the drawing was still reading: `item->backdrop` reached the texture cache as
// binary garbage ("[tex] decode falhou (Couldn't open ���̑C)").
// Now the block is only freed after the frame following the swap STARTED.
void cat_quadro(void);
// How many swapped-out blocks are still waiting for the frame turnover. For testing.
int  cat_blocos_aposentados(void);

// Index of the title with this IMDb id, or -1. The catalog id may carry an
// episode ("tt123:2:1"); the comparison stops at the first ':' on both sides.
//
// It exists to open a title from an id that came from OUTSIDE the catalog —
// an actor's filmography and the "More like this" tab return tt..., and without this
// lookup there would be no way to know whether that title is one we already have meta for.
// Where progresso.txt is written. It became necessary with login: the
// progress is the USER's data and cannot live in the package folder, which is the
// same for everyone who uses the device. Call after cat_carregar.
void cat_dir_gravacao(const char *dir);

int cat_indice_por_imdb(const char *imdb);

// Appends a title at the END and returns the index, or -1. For a title that came
// from outside the catalog (actor filmography, "More like this"). See the note about
// the block swap in catalogo.c.
int cat_acrescentar(const CatItem *item);

// Appends `qtd` items in a SINGLE block swap and writes the indices to
// `saidaIdx` (may be NULL). Returns how many went in.
//
// Use this, and not cat_acrescentar in a loop, whenever there is more than one: that one
// copies the whole catalog per call, and search ended up moving tens of MB
// on the draw thread on every keystroke.
int cat_acrescentar_lote(const CatItem *v, int qtd, int *saidaIdx);
// The Trakt watchlist/collection on top of the screen's block, WITHOUT swapping rows:
// a title already in the catalog only gets the mark (naLista/naColecao, in all
// copies), the rest goes at the end, like cat_acrescentar_lote. Nothing leaves — the
// full discovery publish is what prunes whatever left the list. Returns
// how many went in.
int cat_mesclar_listas(const CatItem *v, int qtd);

// Updates the local mirror of "is on the watchlist". The truth is Trakt, but
// waiting for the next discovery cycle for the button to change its look would make the
// tap seem to have no effect.
void cat_definir_na_lista(int i, int naLista);
// By TITLE, in all copies of the catalog (see catalogo.c).
int  cat_definir_na_lista_imdb(const char *imdb, int naLista);
int  cat_imdb_na_lista(const char *imdb);   // some copy of the title is saved

// Records where the owner stopped IN THIS app: writes to progresso.c (pending, with the
// web's key) and updates the item. It is the player's path.
// Erases the resume position of ONE item, only in the in-memory catalog. Whoever
// erases the persisted record is prog_remover; this function exists so the card
// leaves the "Continue watching" row in the same frame, without waiting for the
// next catalog rebuild.
// Removes an item from the window of the row that contains it, without touching the others (the
// windows are disjoint). Returns 1 if found. See the note in catalogo.c: zeroing
// the progress erases the caption but leaves the card in the row, and that is what made
// the removal from "Continue watching" only show up on the next launch (#22).
int cat_tirar_item_da_fileira(int indice);
// Removes from "Continue watching" all the cards of the WORK with `imdb` (composite or
// not), by identity and under the publishers' lock — the index kept by the
// modal may have changed owner with a refactor in flight. Bumps cat_revisao, so
// the home reassembles in the same frame. Returns how many cards left.
int cat_tirar_continuar(const char *imdb);
void cat_zerar_progresso(int indice);

void cat_salvar_progresso(int indice, double posSeg, double durSeg);
void cat_salvar_progresso_ep(int indice, double posSeg, double durSeg, int temporada, int episodio);

// ONLY the item's MEMORY (bar, minutes remaining, episode in progress), without
// touching any file. It is what sync uses for what came from the account — the decision to
// write or not was already made in progresso.c.
void cat_aplicar_progresso(int indice, double posSeg, double durSeg, int temporada, int episodio);

// The item now points to another episode, without touching progress. Post-play
// uses it when skipping to the next: the player's label comes from it.
void cat_apontar_episodio(int indice, int temporada, int episodio);

// Episodes of the title `indiceItem`. A movie returns 0 — it is what the screen uses
// to decide whether to show the episodes section.
// Replaces the whole catalog with what came from the network. The art paths
// become URLs — tex_cache downloads and stores them on disk by itself.
void cat_definir(const CatItem *lista, int n);

// --- HOME ROWS ---------------------------------------------------------------
// The web app has no fixed row. Each row is ONE CATALOG of ONE addon, and the
// list comes from `homeCatalogPrefs` (per profile), applied in
// `sortAndFilterRowsInternal` (js/ui/screens/home/homeScreen.js:9856):
//
//   1. gathers catalogs and collections into a map indexed by `homeCatalogKey`
//   2. `ensureOrderKeysWithPrefs` returns the saved order with the NEW keys
//      appended at the END — a catalog that appeared later goes last
//   3. removes the disabled ones, checking TWO keys: `homeCatalogDisableKey`
//      (<baseUrl>_<tipo>_<catalogoId>_<nome>) and `homeCatalogKey`
//   4. applies `customTitles[homeCatalogKey]` over the catalog name
//   5. collections with `pinToTop` go in front and are never cut
//   6. cuts the total at `getHomeRowLimit()`
//
// The cap for US is 16: `HOME_MAX_ROWS_LEGACY_TV` in homeConstants.js, the branch
// that `isLegacyTvRuntime()` picks — and this TV is exactly that case. The 40 in
// `HOME_MAX_ROWS_DEFAULT` is for the desktop browser.
#define CAT_FIL_MAX 16

typedef struct {
  char chave[192];   // homeCatalogKey: <addonId>_<tipo>_<catalogoId>
  char titulo[96];   // already formatted, with the type suffix
  char tipo[16];     // "movie" | "series" | tipos de canal ("channels" tem 9)
  // WHERE THE ROW CAME FROM. The key above identifies the catalog but is no good
  // for CALLING it again: it carries the ADDON's id, not its address.
  // Without these two there is no way to request the continuation of the list, which is what the
  // "See all" screen does — it calls the same catalog with `skip`.
  // 600 and not 300: Xperience embeds a JWT in the PATH and its base is 367
  // characters. With 300 it was silently truncated, the URL built here became
  // something else and the catalog answered without `metas` — the "See all" screen opened
  // empty with no error at all. addons.c already uses 600 for the same reason.
  char base[600];
  char catId[96];
  // Window into the items vector. The rows do NOT have their own vector: they point to
  // the single catalog, which is what the library and search sweep. Duplicating the
  // items per row would cost ~3.5 KB per repeated title.
  int  ini, n;
  // 1 = valid response that is explicitly empty. The row stays in the
  // structure so that a partial response does not shift the following ones.
  int estado;
} CatFileira;

int cat_n_fileiras(void);
const CatFileira *cat_fileira(int r);   // NULL fora da faixa
int cat_copiar_fileira(const char *chave, CatItem *itens, int max,
                       CatFileira *meta);

// Rebuilds ONLY the "continue_watching" row (issue #38): the new items take
// the place of its window in the single vector, the other rows slide in `ini` and
// the revision goes up so the home reassembles. Called by discovery's dedicated
// thread — montarContinuar does network and cannot run on the draw thread.
void cat_trocar_continuar(const CatItem *lista, int qtd);

// Swaps items AND rows at once. It has to be a single call: with two, the draw
// thread catches a frame with the new rows pointing to the old items, and the
// window (ini,n) falls outside the vector.
// SWAPS ONLY THE LIST OF ROWS, keeping the items where they are.
//
// The rows are windows (ini,n) into the items vector, so reordering them, filtering
// some or changing the limit does NOT require touching the items — and therefore does not require
// fetching anything again from the network. It exists to separate "refetch" from "reassemble":
// a change of order, collection or limit is only a reassembly, and triggering a whole
// discovery cycle because of it was what made the home load one catalog,
// swap it for another and only then settle into the right order.
//
// Same discipline as cat_definir_tudo to avoid needing a lock: zero the
// count first (the draw sees zero rows for a frame), fill in, and only
// then raise the count. The items do not move, so the windows stay
// valid the whole time.
void cat_republicar_fileiras(const CatFileira *fils, int nNovas);

// Signature of what the home draws (rows + identity of the items). Discovery
// compares the candidate's with the screen's and ONLY publishes if it changed.
unsigned long cat_assinatura(void);
unsigned long cat_assinatura_de(const CatItem *lista, int qtd,
                                const CatFileira *fl, int nf);
void cat_definir_tudo(const CatItem *lista, int qtd,
                      const CatFileira *fils, int nFils);


// Replaces the episodes of ONE title. Called when the detail opens.
void cat_definir_episodios(int indiceItem, const CatEp *lista, int n);

// Replaces ONE item, preserving the rest. Used when the detail opens and brings
// cast, direction and seasons that the row's catalog did not have.
void cat_atualizar_item(int indice, const CatItem *novo);

// Titles similar to `indice`'s: same type (movie/series) and at least one
// genre in common, highest-rated first. Returns how many it wrote.
//
// There is no "similar" endpoint in the addon protocol — Cinemeta does not have one and
// Xperience only offers "More Like X" for the owner's recent titles, not
// for an arbitrary one. Crossing genres within the catalog that is already loaded
// answers instantly, without network, and is accurate enough for the row to be worthwhile.
int           cat_similares(int indice, int *saida, int max);

// How many times the WHOLE catalog was swapped. Changes => every index kept
// outside here stopped being valid, and the episode ranges were zeroed.
unsigned      cat_revisao(void);
// Goes up with every change to ANY item (list mark, progress, new item,
// replaced or removed), besides every swap of the block. Cheap to read per
// frame; whoever derives a list from the catalog rebuilds only when it changes.
unsigned      cat_revisao_itens(void);
int           cat_n_episodios(int indiceItem);
const CatEp  *cat_episodio(int indiceItem, int i);   // circular index; NULL if the catalog is empty

#endif
