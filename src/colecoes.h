#ifndef NV_COLECOES_H
#define NV_COLECOES_H
// The reporter's profile has 296 folders in 14 collections. Cutting at 256 removes whole groups
// from the end of the account and from the Reorder Home screen.
#define COL_MAX 512
#define COL_SOURCE_MAX 32
typedef struct {
  char title[128], base[600], type[8], catId[96], genre[96]; char addonId[96];
  // NON-ADDON PROVIDER (issue #44). Empty = addon catalog, identified by
  // base/type/catId as it always was. The site's collection editor also saves
  // "tmdb" and "trakt" sources, which have no equivalent addon catalog: whoever
  // resolves them is vertudo, asking TMDB or Trakt directly — see
  // desc_vertudo_fonte in descoberta.c.
  char prov[8];
  char tmdbTipo[16];   // LIST|COLLECTION|PERSON|DIRECTOR|COMPANY|NETWORK; vazio = discover
  long tmdbId;         // id da lista/colecao/pessoa/empresa/rede; 0 = discover puro
  char midia[8];       // "MOVIE" | "TV" — picks the endpoint and the item's type
  char ordenar[48];    // TMDB's sort_by / the Trakt list's sort_by
  char ordem[8];       // sort_how do Trakt: "asc" | "desc"
  long traktLista;     // list id on Trakt
  char filtros[384];   // raw "filters" object; the URL builder translates it
} ColSource;
typedef struct {
  char id[96], title[128], group[64], cover[512], hero[512], logo[512];
  char groupId[64];   /* collection id on the web; the account's order key is collection_<groupId> */
  char frameDir[600];
  char detailHero[512];
  /* Focus GIF that the ACCOUNT sends (focusGifUrl). The PACKAGE does not keep a URL:
     tools/import-collections.mjs already converts the GIF into 001.jpg..090.jpg at
     import, and what is left of it here is frames+frameDir. Empty when the
     account did not send the field or sent focusGifEnabled:false. See src/gif.h
     for where this animates (Tizen) and where it does not (webOS). */
  char focusGif[512];
  int editorial; /* 1: legacy vector export; 2: approved cinematic image pair */
  int local;     /* 1: came from the package's collections.json (curated art and settings here) */
  /* 1: folder ADDED BY THE APP, neither from the account nor from the package. See
     col_extra_definir: it is the mark that allows re-injecting it after each
     rebuild without duplicating. */
  int extra;
  int frames, hideTitle, nSources;
  ColSource sources[COL_SOURCE_MAX];
} ColFolder;
int col_carregar(const char *dir);
/* Folders that the APP ITSELF adds (today: the Trakt lists that the
   Library brought to the Home — see src/listas.c).

   WHY IT HAS TO EXIST. col_definir_json REBUILDS folders[] from scratch on every
   account pull. A folder added from outside vanishes on the first sync, and the
   symptom would be the pinned list's row disappearing from the home by itself a few
   seconds after startup — a silent, intermittent defect, of the same kind as
   #18. Kept here, they are RE-INJECTED after each rebuild.

   Replaces the whole set (n=0 clears). Returns how many remained. */
#define COL_EXTRA_MAX 24
int col_extra_definir(const ColFolder *v, int n);
// The ACCOUNT's collections (sync_pull_collections), in the shape of the web's collectionsStore.js:
// collections[{id,title,backdropImageUrl,folders[{id,title,coverImageUrl,
// heroBackdropUrl,titleLogoUrl,hideTitle,sources[{provider,addonBaseUrl,type,
// catalogId,title,genre}]}]}]. Accepts the array, the {collections} object, the
// RPC row ({collections_json}) and collections_json as an escaped STRING. Empty
// does not erase the local ones (same rule as the addons). Returns how many folders went in.
int col_definir_json(const char *json);
// A group's row key: collection_<collection id> when the collection
// has an id (web and catordem use the id), otherwise collection_<group title>.
void col_chave_grupo(const char *group, char *dst, unsigned n);
// Collections actually received from the account; the local art may replace them
// without changing this answer. Used when the profile chose only collections on the Home.
int col_tem_conta(void);
int col_tem_chave_grupo(const char *chave);
int col_n(void);
// Changes whenever the set of folders changes. Whoever decides to reassemble the screen should
// look at THIS and not col_n(): swapping N folders for another N keeps the number.
unsigned col_revisao(void);
const ColFolder *col_folder(int i);
int col_grupo(const char *nome, int *indices, int max);
// the group's dominant addonId (1) or "" when the sources are from different
// addons / are not addon sources (0). See the definition.
int col_grupo_addon(const char *nome, char *dst, unsigned n);
const ColFolder *col_por_catalogo(const char *base, const char *type, const char *id);
// Collection sources still without a resolved base. See the note in colecoes.c: zero
// means every collection can already swallow its catalog.
int col_fontes_sem_base(void);
// Dumps up to `max` sources with the base REDACTED, to compare the two sides.
void col_despejar_fontes(int max);
// How far the row (base,type,id) got when looking for a collection: 0 no equal
// base, 1 only the base, 2 base+type, 3 all three (and then the group is what is
// hidden). Fills `grupo` with the group name of the best match.
int col_diagnostico(const char *base, const char *type, const char *id,
                    char *grupo, unsigned n);
void col_cor(const ColFolder *f, float *r, float *g, float *b);
#endif
