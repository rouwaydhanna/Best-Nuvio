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
// Only the saved choice: 0, with `out` untouched, when none was made.
int showcase_region_chosen(char out[3]);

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
  unsigned genres;             // TMDB: bit i = it is of showcase_genre(i)
  char because[96];            // a recommendation: the watched title it comes from
  char date[12];               // TMDB: "2026-12-22"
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
// One title of a TMDB list, between `p` and `f`: 0 = not one, or without a poster.
int showcase_tmdb_item(const char *p, const char *f, const char *kindDefault, ShowcaseItem *d);
void showcase_resolve(ShowcaseItem *v, int n);   // fills in the IMDb ids. BLOCKS
int showcase_has_key(void);                  // 0 = only the addons' catalogs
const char *showcase_genre(int i);           // NULL past the end
int  showcase_genre_of(int i, const char *text);   // does this genre text name genre i?
int  showcase_genre_shows(int i);            // does TMDB have it for shows?
void showcase_genre_color(int i, float *r, float *g, float *b);

// ---------------------------------------------------------------------------
// THE ROWS of Find's browsing page (browse.c). Each row is one angle on the same
// choice of kind, genre and service, and goes on for as long as there are pages.
// ---------------------------------------------------------------------------
enum {
  FEED_PICKS,                  // recommended by several of the latest things watched
  FEED_BECAUSE,                // by one of them: `arg` = which, 0 = the latest
  FEED_TODAY,                  // the ten of the day, in order
  FEED_MINE,                   // just arrived on the person's own services
  FEED_POPULAR, FEED_NEW, FEED_GEMS, FEED_TOP, FEED_SOON,
  FEED_THEME,                  // `arg` = index of showcase_theme()
  FEED_ADDON                   // without a TMDB key: `arg` = the catalog of that `kind`
};
typedef struct {
  int  feed, arg;
  int  kind;                   // 0 both, 1 movies, 2 shows
  int  genre_name;             // index of showcase_genre(), -1 = any
  long service;                // TMDB provider id, WALL_MY_SERVICES, 0 = any
  int  page;                   // 1, 2, 3...
  int  plain;                  // 1 = for its pictures only: without the IMDb ids, a request each
} ShowcaseFeed;
// BLOCKS, like showcase_wall, but may run on several threads at once.
int showcase_feed(const ShowcaseFeed *q, ShowcaseItem **out);
const char *showcase_theme(int i);           // NULL past the end
int  showcase_theme_fits(int i, int kind);   // 0 = it has nothing of that kind

// What the page says about the title in focus besides what the lists bring.
#define SHOWCASE_SERVICES 4
typedef struct {
  char genres[96], age[12], cast[160], tagline[160];
  int  minutes, seasons;
  char service[SHOWCASE_SERVICES][48];       // where it is included, in the region
  char logo[SHOWCASE_SERVICES][160];
  int  nServices;
} ShowcaseDetails;
int showcase_details(const ShowcaseItem *v, ShowcaseDetails *d);   // BLOCKS; 1 = `d` holds them
int showcase_details_read(const char *body_text, int shows, const char *country, ShowcaseDetails *d);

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
