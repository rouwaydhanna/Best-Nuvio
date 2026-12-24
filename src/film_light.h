// THE LIGHT OF THE FILM: what the new player's screens are painted with.
//
// Every moment of a film has a color (seekr_colors: the average of its thumbnail, top,
// middle and bottom). Side by side they are the player's bar, and the color of the
// moment on screen lights the rest: `lit` is what is read (light, a hint of the
// color), `acc` what glows, `deep` the shadow under the text. Without thumbnails the
// bar takes the colors of the title's picture; Settings can ask for that, or for white.
//
// Used by deck.c (the controls), pause_screen.c, posplay.c and, for the player's long
// lists, tracks.c and streams.c. The title page's words (title_word.c) borrow the pieces.
#ifndef NV_FILM_LIGHT_H
#define NV_FILM_LIGHT_H
#include "catalog.h"
#include "gfx.h"
#include "text.h"

void film_light_reset(void);                    // another title, or the player closed
// Once per frame with the player open: `sec` is the moment on screen, the one being
// chosen while seeking. `art` is the title's picture (hero_art_url).
void film_light_step(float dt, const char *art, double sec, double dur);
enum { FILM_LIT, FILM_ACC, FILM_DEEP };
const float *film_light(int which);             // sRGB 0..1; also sets gfx_light_current
// Another screen's own color (the title page: the highlight color) as the light of what
// is drawn until film_light_back(). The player may be playing in the corner meanwhile.
void film_light_lend(const float rgb[3]);
void film_light_back(void);
// The bar, played up to 0..1; `round_` in pixels.
void film_bar(GfxRect r, float played, float round_, float a);
// Light around a piece, `reach` pixels far; `strength` as at its edge in a CSS shadow.
void film_glow(GfxRect r, float round_, float reach, float strength);

// THE PIECES the player's screens share. `round_` in pixels, `f` = how much it is focused.
void film_card(GfxRect r, float round_, float dim, float a);        // the ground of a card
void film_frame(GfxRect r, float round_, float f, float a);         // its edge: focus lights it
void film_fill(GfxRect r, float round_, float f, float a);          // a word or a line in focus
void film_shade(float a);                                           // the film under a long list
// A round button of a list, 64 high: `icon` may be NULL, `on` = chosen. film_pill_w measures it.
float film_pill_w(const char *icon, const char *label);
void film_pill(float x, float y, const char *icon, const char *label, float f, float on, float a);
void film_between(float out[3], const float from[3], const float to[3], float t);

// TEXT IN THE LIGHT'S COLOR. The letters are kept in white and take the color when they
// are drawn: a color that changes every frame would fill the text cache.
TxtLine film_line(TxtStyle style, const char *s, float maxW);       // maxW 0 = no limit
TxtLine film_name(const char *s, float maxW);   // smaller letters before a cut
void film_ink(TxtLine l, float x, float y, const float rgb[3], float a);
// The same line, placed by the bottom of its box of `box` pixels (as the design page does).
void film_ink_on(TxtLine l, float x, float bottom, float box, const float rgb[3], float a);
// The large figures, digit by digit: they change every second. Returns the width;
// a = 0 only measures. `steady` gives every digit the same width.
float film_figures(const char *s, float x, float y, float scale, int steady, const float rgb[3], float a);
float film_figures_h(float scale);
void film_initials(const char *name, float cx, float cy, float scale, float a);   // nobody's photo
extern const float FILM_WHITE[3], FILM_SOFT[3], FILM_INK[3];
#endif
