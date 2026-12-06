#ifndef NV_BADGES_H
#define NV_BADGES_H
#include <stdint.h>
#include <stddef.h>
void badges_carregar(const char *dir);
uint64_t badges_detectar(const char *metadata);
// Source label, without asserting the HDR mode active on the panel. NULL without HDR.
const char *badges_fonte_hdr(uint64_t mask);
uint64_t badges_provedor(const char *name);
// 1 when `mask` carries the badge with this id ("r-4k", "a-atmos-dv", ...).
int badges_tem(uint64_t mask,const char *id);
float badges_desenhar(uint64_t mask,float x,float y,float maxW,float height,float alpha);
// THE SAME row in DARK ink, to draw OVER a light surface
// (selected row). See the note in badges.c.
float badges_desenhar_escura(uint64_t mask,float x,float y,float maxW,float height,float alpha);

// --- TEXT SEALS (the SINGLE TABLE of badges, 21/09/2026) ---------------------
//
// "Novo", "Up next", "1h 46min restantes", "14", "Na biblioteca", "Filme":
// each one was drawn with its own numbers (34, 32, 30 and 28 px of height,
// radii 0.22/0.18/0.5, backgrounds 0.13 to 0.16). A seal is always the SAME thing:
// a PILL of BADGE_H, TXT_CAPTION2 (21/400), BADGE_PADX margin. Only the COLOR
// changes, and it changes by STYLE, never by a value hardcoded in the caller:
//
//   BADGE_NEUTRO        background 0.10/0.11/0.13 at 85 %, text 235 — plain meta
//   BADGE_APAGADO       the same background, text 170 — absent/negative state
//                       ("Fora da biblioteca", "Nao assistido")
//   BADGE_REALCE        highlight at 18 % with text 235 — positive state
//                       ("Na biblioteca", "Assistido")
//   BADGE_REALCE_CHEIO  full highlight with the ajustes_tinta_foco ink —
//                       real emphasis ("Novo")
//   BADGE_SOBRE_REALCE  for a seal INSIDE a focused row (surface in the
//                       highlight color): ink at 12 % and text ajustes_tinta_foco2
//
// IMDb is a BRAND and not a seal: yellow #F5C518 with black "IMDb" in TXT_MINI, and
// the rating in text right after. badge_imdb returns the width of the pair.
typedef enum {
  BADGE_NEUTRO = 0, BADGE_APAGADO, BADGE_REALCE, BADGE_REALCE_CHEIO,
  BADGE_SOBRE_REALCE
} BadgeEstilo;
#define BADGE_H      28.0f
#define BADGE_PADX   12.0f
#define BADGE_GAP    10.0f    // entre selos lado a lado
#define BADGE_IMDB_W 50.0f    // the yellow mark; the rating comes after
#define BADGE_IMDB_R 5.0f
#define BADGE_IMDB_GAP 8.0f
// Width that badge_desenhar will occupy (same calculation), to anchor from the
// right or cut the text beside it.
float badge_largura(const char *texto);
// Draws the seal with the top-left corner at (x, y) and returns the width.
float badge_desenhar(float x, float y, const char *texto, BadgeEstilo estilo, float a);
// IMDb mark + rating (hundredths, "8,4" / "8.4" by language). `escuro` = the
// rating in dark ink (over a light surface). 0 width with rating <= 0.
float badge_imdb(float x, float y, int nota, int escuro, float a);
float badge_imdb_largura(int nota);
// 0 when Settings > Ratings hides IMDb; the badge functions then draw nothing.
int   badge_imdb_visivel(void);
// One EPISODE's IMDb rating: outlined yellow box with `etiqueta` ("S6 E6")
// inside, then the rating. 0 width with rating <= 0.
float badge_imdb_ep(float x, float y, const char *etiqueta, int nota, int escuro, float a);
float badge_imdb_ep_largura(const char *etiqueta, int nota);
void  badge_imdb_ep_etiqueta(char *dst, size_t n, int temporada, int episodio);
#endif
