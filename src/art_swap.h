// "TROCAR ARTE" (change artwork): the screen where the person chooses the background and logo of a title
// (#142). Opened by the frame circular button in the title page's action row
// (detail.c, ACTION_ART); the choice lives in art_choice.h and applies to
// the home highlight, full screen, the detail and the player (hero_art.h).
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
// Apple enters as a VIRTUAL url (art_fallback.h): the query only goes out when the
// thumbnail is requested, on tex_cache's network thread. A source without artwork vanishes from the
// grid when the texture fails. Without a TMDB key its list doesn't come.
//
// COST: nothing happens before opening. Once open, a thread queries TMDB (one
// or two round trips) and the thumbnails request w300 (art_size.h rewrites the
// size on the network thread); the preview's full-screen artwork is only requested after
// the focus stays ~200 ms on a thumbnail, so a held arrow doesn't fire
// a 1920 backdrop per step.
#ifndef NV_ART_SWAP_H
#define NV_ART_SWAP_H
#include <SDL2/SDL.h>
#include "catalog.h"

void art_swap_open(const CatItem *item);
void art_swap_close(void);
int  art_swap_is_open(void);
// 0..1, the entry/exit spring: the page fades its text out through it.
float art_swap_visible(void);
void art_swap_event(const SDL_Event *e);
void art_swap_update(float dt);
// `logoPage` is the logo the page is using (for the backgrounds tab, where
// the logo doesn't change). Draws over the artwork, below everything else.
void art_swap_draw(const char *logoPage);

// The BACKGROUND url the page must draw now (the already-loaded preview), or
// NULL to follow the normal rule. Only valid with the screen open on the Fundos tab.
const char *art_swap_preview_bg(void);
// 1 once after an OK that changed the choice: the page drops the artwork it
// had frozen on opening (artPinned/logoFixed) and requests again.
int  art_swap_consume_change(void);

// --- test ---------------------------------------------------------------
// Puts a thumbnail in the tab (0 backgrounds, 1 logos) without network. `rotulo` is copied.
void art_swap_test_candidate(int tab, const char *url, const char *label2);
// Tab and focus (index in the visible list) directly, as if the D-pad had moved.
void art_swap_test_focus(int tab, int pos);
int  art_swap_n(int tab);

#endif
