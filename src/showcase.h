// Discover tab (top bar "Discover"): rows and categories, like the Home,
// instead of the old filter + grid (discover.c, which still serves the
// suggestions panel inside Search).
//
// Every row says where it comes from. The rows come from TMDB (trending,
// popular, new, top rated, by genre, by streaming service); streaming
// availability on TMDB is JustWatch data, per region. Without a TMDB key the
// tab falls back to the catalogs of the person's own addons.
#ifndef NV_SHOWCASE_H
#define NV_SHOWCASE_H
#include <SDL2/SDL.h>

void showcase_start(void);
void showcase_event(const SDL_Event *e);
void showcase_update(float dt, Uint32 now);
void showcase_draw(Uint32 now);
int  showcase_wants_quit(void);
// Index in the catalog (cat_item) of the title to open, consumed once.
int  showcase_asked_open(int *idx_);

// Pure helper.
// Two-letter country for TMDB's watch_region from a locale like "sv_SE",
// "en-US" or "pt_BR.UTF-8". Writes "US" when it can't tell.
void showcase_region_of_locale(const char *loc, char out[3]);
// The region the Discover tab uses (saved choice, NV_REGIAO, system locale),
// read fresh. Writes "US" when it can't tell. Main thread (SDL locale).
void showcase_region_read(char out[3]);

// ---------------------------------------------------------------------------
// THE WALL — what the 2.0 "Find" page (find.c) shows when nothing is typed: ONE
// list of titles narrowed by a few choices, from the same sources as the rows
// above (TMDB with a key, the addons' own catalogs without one).
// ---------------------------------------------------------------------------
typedef struct {
  char id[40], kind[8], title_text[128], poster[300], bg[300], year[8];
  char synopsis[480];
  char genre_name[64];         // only from the addons' catalogs
  int rating;
  long tmdb;
  char imdb[16];               // "tt..." resolved from TMDB, "" = unknown
} ShowcaseItem;

enum { WALL_POPULAR, WALL_FOR_YOU, WALL_NEW, WALL_TOP, WALL_GEMS, WALL_SOON, WALL_ORDERS };
#define WALL_MY_SERVICES (-1L)
typedef struct {
  int  order;                  // WALL_*
  int  kind;                   // 0 both, 1 movies, 2 shows
  int  genre_name;             // index of showcase_genre(), -1 = any
  long service;                // TMDB provider id, WALL_MY_SERVICES, 0 = any
  int  page;                   // 1, 2, 3...
} ShowcaseAsk;
// Both BLOCK on the network: call them off the drawing thread. They return how
// many items `*out` holds (free() it); 0 = nothing (more).
int showcase_wall(const ShowcaseAsk *q, ShowcaseItem **out);
int showcase_services(ShowcaseItem **out);   // of the region: tmdb = provider id, poster = logo
int showcase_has_key(void);                  // 0 = only the addons' catalogs
const char *showcase_genre(int i);           // NULL past the end
int  showcase_genre_of(int i, const char *text);   // does this genre text name genre i?
int  showcase_genre_shows(int i);            // does TMDB have it for shows?
// The services marked as the person's own (kept in the same file as Discover's).
int  showcase_my(long id);
int  showcase_my_n(void);
void showcase_my_toggle(long id);
// The country the services are looked up in.
const char *showcase_region_name(int i);     // NULL past the end
int  showcase_region_index(void);            // the current one, -1 if it is not in the list
void showcase_region_choose(int i);
// Adds the item to the catalog and returns its index there (-1 = no room).
int  showcase_item_index(const ShowcaseItem *v);
#endif
