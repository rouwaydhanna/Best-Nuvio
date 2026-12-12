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
#endif
