// Discover tab (top bar "Discover"): rows and categories, like the Home,
// instead of the old filter + grid (discover.c, which still serves the
// suggestions panel inside Search).
//
// Every row says where it comes from. The rows come from TMDB (trending,
// popular, new, top rated, by genre, by streaming service); streaming
// availability on TMDB is JustWatch data, per region. Without a TMDB key the
// tab falls back to the catalogs of the person's own addons.
#ifndef NV_VITRINE_H
#define NV_VITRINE_H
#include <SDL2/SDL.h>

void vitrine_iniciar(void);
void vitrine_evento(const SDL_Event *e);
void vitrine_atualizar(float dt, Uint32 agora);
void vitrine_desenhar(Uint32 agora);
int  vitrine_quer_sair(void);
// Index in the catalog (cat_item) of the title to open, consumed once.
int  vitrine_pediu_abrir(int *indice);

// Pure helper.
// Two-letter country for TMDB's watch_region from a locale like "sv_SE",
// "en-US" or "pt_BR.UTF-8". Writes "US" when it can't tell.
void vitrine_regiao_de_locale(const char *loc, char out[3]);
// The region the Discover tab uses (saved choice, NV_REGIAO, system locale),
// read fresh. Writes "US" when it can't tell. Main thread (SDL locale).
void vitrine_regiao_ler(char out[3]);
#endif
