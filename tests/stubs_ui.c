/* Neutral stand-ins for UI/video modules (they need SDL headers), for unit
 * tests that include home.c or the player pieces without linking trailer.c,
 * tex_cache.c or video.c. Weak, like tests/stubs_modulos.c: a real module or a
 * test's own double wins. "Nothing playing, nothing loaded." */
#include <stddef.h>
#include "gfx.h"
#include "trailer.h"
#include "tex_cache.h"
#include "video.h"

#define W __attribute__((weak))

/* trailer.c: no trailer ever opens. */
W void trailer_abrir(const char *fonte, GfxRect r, int som, int cheia) { (void)fonte; (void)r; (void)som; (void)cheia; }
W void trailer_definir_som(int som) { (void)som; }
W int  trailer_som(void) { return 0; }
W int  trailer_som_disponivel(void) { return 0; }
W int  trailer_evento(const SDL_Event *e) { (void)e; return 0; }
W void trailer_fechar(void) {}
W const char *trailer_fonte(void) { return ""; }
W int  trailer_imagem(void) { return 0; }

/* tex_cache.c: aspect unknown until the art is seen. */
W float tex_aspecto(const char *caminho) { (void)caminho; return 0.0f; }

/* video.c: no stream open, so no HTTP headers. */
W const char *video_cabecalhos_atual(void) { return ""; }
