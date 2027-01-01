/* Neutral stand-ins for UI/video modules (they need SDL headers), for unit
 * tests that include home.c or the player pieces without linking trailer.c,
 * tex_cache.c or video.c. Weak, like tests/stubs_modules.c: a real module or a
 * test's own double wins. "Nothing playing, nothing loaded." */
#include <stddef.h>
#include "gfx.h"
#include "coming_up.h"
#include "trailer.h"
#include "trailer_player.h"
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
W void trailer_player_open(const CatItem *c) { (void)c; }
W void trailer_player_draw(float a) { (void)a; }
W GfxRect trailer_rect_box(void) { GfxRect r = { 0, 0, 0, 0 }; return r; }

/* tex_cache.c: aspect unknown until the art is seen. */
W float tex_aspect(const char *path_str) { (void)path_str; return 0.0f; }

/* video.c: no stream open, so no HTTP headers. */
W const char *video_headers_current(void) { return ""; }

/* menu.c: the top bar is closed. */
W int menu_is_open(void) { return 0; }

/* undo.c: nothing is waiting to be undone. */
W void undo_offer_resume(const char *imdb, const char *key) { (void)imdb; (void)key; }
W void undo_offer_drop(const char *imdb) { (void)imdb; }
W void undo_offer_unsave(const char *imdb, const char *kind, int dests) { (void)imdb; (void)kind; (void)dests; }
/* detail.c: no title page is open. */
W float detail_progress(void) { return 0.0f; }

/* coming_up.c: the older look, without the tall row. */
W int  coming_on(void) { return 0; }
W int  coming_list(Coming *out, int max) { (void)out; (void)max; return 0; }
W void coming_set(const Coming *v, int n, int past) { (void)v; (void)n; (void)past; }
W const Coming *coming_at(int i) { (void)i; return 0; }
W void coming_update(float dt, Uint32 now, int focus, int on) { (void)dt; (void)now; (void)focus; (void)on; }
W void coming_draw(Uint32 now, int focus, const char *next, const char *kind, int row, void (*point)(int row, int i), float down) {
  (void)now; (void)focus; (void)next; (void)kind; (void)row; (void)point; (void)down;
}
W const char *coming_art(int focus) { (void)focus; return ""; }
W int  coming_card(int focus, GfxRect *r, const char **art) { (void)focus; (void)r; (void)art; return 0; }
/* card_open.c: no card is open. */
W void  card_open_from(GfxRect r, const char *art, float round_) { (void)r; (void)art; (void)round_; }
W float card_open_shift(int d) { (void)d; return 0; }
W void undo_forget(const char *imdb) { (void)imdb; }

/* The fade between two states of a page (app.c): nothing to photograph here. */
W int app_snap_sheet(void) { return 0; }
