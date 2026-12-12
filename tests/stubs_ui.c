/* Neutral stand-ins for UI/video modules (they need SDL headers), for unit
 * tests that include home.c or the player pieces without linking trailer.c,
 * tex_cache.c or video.c. Weak, like tests/stubs_modules.c: a real module or a
 * test's own double wins. "Nothing playing, nothing loaded." */
#include <stddef.h>
#include "gfx.h"
#include "trailer.h"
#include "tex_cache.h"
#include "video.h"

#define W __attribute__((weak))

/* trailer.c: no trailer ever opens. */
W void trailer_open(const char *source2, GfxRect r, int sound, int full) { (void)source2; (void)r; (void)sound; (void)full; }
W void trailer_set_sound(int sound) { (void)sound; }
W int  trailer_sound(void) { return 0; }
W int  trailer_sound_available(void) { return 0; }
W int  trailer_event(const SDL_Event *e) { (void)e; return 0; }
W void trailer_close(void) {}
W const char *trailer_source(void) { return ""; }
W int  trailer_image(void) { return 0; }

/* tex_cache.c: aspect unknown until the art is seen. */
W float tex_aspect(const char *path_str) { (void)path_str; return 0.0f; }

/* video.c: no stream open, so no HTTP headers. */
W const char *video_headers_current(void) { return ""; }
