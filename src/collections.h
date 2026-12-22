#ifndef NV_COLLECTIONS_H
#define NV_COLLECTIONS_H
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
  // desc_see_all_source in discovery.c.
  char prov[8];
  char tmdbKind[16];   // LIST|COLLECTION|PERSON|DIRECTOR|COMPANY|NETWORK; empty = discover
  long tmdbId;         // list/collection/person/company/network id; 0 = plain discover
  char media[8];       // "MOVIE" | "TV" | "ALL" (Trakt only) — picks the endpoint and the item's type
  char sort[48];    // TMDB's sort_by / the Trakt list's sort_by
  char order[8];       // sort_how do Trakt: "asc" | "desc"
  long traktList;     // list id on Trakt
  char filters[384];   // raw "filters" object; the URL builder translates it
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
     col_extra_set: it is the mark that allows re-injecting it after each
     rebuild without duplicating. */
  int extra;
  int frames, hideTitle, nSources;
  ColSource sources[COL_SOURCE_MAX];
} ColFolder;
int col_load(const char *dir);
/* Folders that the APP ITSELF adds (today: the Trakt lists that the
   Library brought to the Home — see src/lists.c).

   WHY IT HAS TO EXIST. col_set_json REBUILDS folders[] from scratch on every
   account pull. A folder added from outside vanishes on the first sync, and the
   symptom would be the pinned list's row disappearing from the home by itself a few
   seconds after startup — a silent, intermittent defect, of the same kind as
   #18. Kept here, they are RE-INJECTED after each rebuild.

   Replaces the whole set (n=0 clears). Returns how many remained. */
#define COL_EXTRA_MAX 24
int col_extra_set(const ColFolder *v, int n);
// The ACCOUNT's collections (sync_pull_collections), in the shape of the web's collectionsStore.js:
// collections[{id,title,backdropImageUrl,folders[{id,title,coverImageUrl,
// heroBackdropUrl,titleLogoUrl,hideTitle,sources[{provider,addonBaseUrl,type,
// catalogId,title,genre}]}]}]. Accepts the array, the {collections} object, the
// RPC row ({collections_json}) and collections_json as an escaped STRING. Empty
// does not erase the local ones (same rule as the addons). Returns how many folders went in.
int col_set_json(const char *json);
// A group's row key: collection_<collection id> when the collection
// has an id (web and catordem use the id), otherwise collection_<group title>.
void col_key_group(const char *group, char *dst, unsigned n);
// Collections actually received from the account; the local art may replace them
// without changing this answer. Used when the profile chose only collections on the Home.
int col_has_account(void);
int col_has_key_group(const char *key2);
int col_n(void);
// Changes whenever the set of folders changes. Whoever decides to reassemble the screen should
// look at THIS and not col_n(): swapping N folders for another N keeps the number.
unsigned col_revision(void);
const ColFolder *col_folder(int i);
int col_group(const char *name_str, int *indices, int max);
// the group's dominant addonId (1) or "" when the sources are from different
// addons / are not addon sources (0). See the definition.
int col_group_addon(const char *name_str, char *dst, unsigned n);
const ColFolder *col_by_catalog(const char *base, const char *type, const char *id);
// Collection sources still without a resolved base. See the note in collections.c: zero
// means every collection can already swallow its catalog.
int col_sources_no_base(void);
// Dumps up to `max` sources with the base REDACTED, to compare the two sides.
void col_dump_sources(int max);
// How far the row (base,type,id) got when looking for a collection: 0 no equal
// base, 1 only the base, 2 base+type, 3 all three (and then the group is what is
// hidden). Fills `grupo` with the group name of the best match.
int col_diagnostics(const char *base, const char *type, const char *id,
                    char *group2, unsigned n);
void col_color(const ColFolder *f, float *r, float *g, float *b);
#endif
