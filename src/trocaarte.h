// "TROCAR ARTE" (change artwork): the screen where the person chooses the background and logo of a title
// (#142). Opened by the frame circular button in the title page's action row
// (detail.c, ACAO_ARTE); the choice lives in arteescolha.h and applies to
// the home highlight, full screen, the detail and the player (artehero.h).
//
// HOW IT IS USED: two tabs, "Fundos" (16:9 thumbnails) and "Logos". The first
// thumbnail of each tab is "Automatico" — the usual rule, and choosing it
// erases the choice. Moving through the thumbnails CHANGES THE PAGE BACKGROUND live
// (the page text goes away, leaving the artwork and the logo): what you see is the result.
// OK chooses and closes; Back closes without changing anything.
//
// WHERE EACH THUMBNAIL COMES FROM, in order:
//   Fundos  Automatico, catalog (the addon's `background`), metahub by the
//           IMDb id, Apple TV key art and the TMDB /images list — without a
//           language first, then by rating.
//   Logos   Automatico, catalog, metahub and the TMDB logos in the interface
//           language, without a language and in English (include_image_language).
// Apple enters as a VIRTUAL url (artereserva.h): the query only goes out when the
// thumbnail is requested, on tex_cache's network thread. A source without artwork vanishes from the
// grid when the texture fails. Without a TMDB key its list doesn't come.
//
// COST: nothing happens before opening. Once open, a thread queries TMDB (one
// or two round trips) and the thumbnails request w300 (artetamanho.h rewrites the
// size on the network thread); the preview's full-screen artwork is only requested after
// the focus stays ~200 ms on a thumbnail, so a held arrow doesn't fire
// a 1920 backdrop per step.
#ifndef NV_TROCAARTE_H
#define NV_TROCAARTE_H
#include <SDL2/SDL.h>
#include "catalogo.h"

void trocaarte_abrir(const CatItem *item);
void trocaarte_fechar(void);
int  trocaarte_aberto(void);
// 0..1, the entry/exit spring: the page fades its text out through it.
float trocaarte_visivel(void);
void trocaarte_evento(const SDL_Event *e);
void trocaarte_atualizar(float dt);
// `logoPagina` is the logo the page is using (for the backgrounds tab, where
// the logo doesn't change). Draws over the artwork, below everything else.
void trocaarte_desenhar(const char *logoPagina);

// The BACKGROUND url the page must draw now (the already-loaded preview), or
// NULL to follow the normal rule. Only valid with the screen open on the Fundos tab.
const char *trocaarte_previa_fundo(void);
// 1 once after an OK that changed the choice: the page drops the artwork it
// had frozen on opening (arteFixa/logoFixo) and requests again.
int  trocaarte_consumir_mudanca(void);

// --- test ---------------------------------------------------------------
// Puts a thumbnail in the tab (0 backgrounds, 1 logos) without network. `rotulo` is copied.
void trocaarte_teste_candidato(int aba, const char *url, const char *rotulo);
// Tab and focus (index in the visible list) directly, as if the D-pad had moved.
void trocaarte_teste_foco(int aba, int pos);
int  trocaarte_n(int aba);

#endif
