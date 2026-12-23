// The field typed with the TV's own keyboard (src/field.c), as Find uses it: the
// text is on the page, and what the keyboard, or the voice, delivers goes in by
// any of its three ways. Nothing is drawn here.
#include "field.h"
#include "gfx.h"
#include "text.h"
#include "settings.h"
#include "lang.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

void gfx_color(GfxRect r, float q, float a, float b, float c, float d) { (void)r; (void)q; (void)a; (void)b; (void)c; (void)d; }
void gfx_ring_outside(GfxRect r, float q, float s, float e, float a, float b, float c, float d) { (void)r; (void)q; (void)s; (void)e; (void)a; (void)b; (void)c; (void)d; }
TxtLine txt_line(TxtStyle t, const char *s, int r, int g, int b, int a) { TxtLine l; (void)t; (void)s; (void)r; (void)g; (void)b; (void)a; memset(&l, 0, sizeof l); return l; }
TxtLine txt_line_cut(TxtStyle t, const char *s, int r, int g, int b, int a, float w) { (void)w; return txt_line(t, s, r, g, b, a); }
void txt_draw_alpha(TxtLine l, float x, float y, float a) { (void)l; (void)x; (void)y; (void)a; }
float txt_block(TxtStyle t, const char *s, int r, int g, int b, float x, float y, float w, float h, float a, int n) { (void)t; (void)s; (void)r; (void)g; (void)b; (void)x; (void)y; (void)w; (void)h; (void)a; (void)n; return 0; }
int settings_animations_reduced(void) { return 1; }
const char *i18n(const char *s) { return s; }

static void key(SDL_Keycode k) {
  SDL_Event e; SDL_zero(e); e.type = SDL_KEYDOWN; e.key.keysym.sym = k; field_event(&e);
}
static void says(const char *s) {      // committed: a letter, or a whole spoken title
  SDL_Event e; SDL_zero(e); e.type = SDL_TEXTINPUT; snprintf(e.text.text, sizeof e.text.text, "%s", s); field_event(&e);
}
static void composes(const char *s) {
  SDL_Event e; SDL_zero(e); e.type = SDL_TEXTEDITING; snprintf(e.edit.text, sizeof e.edit.text, "%s", s); field_event(&e);
}
static void opens(const char *had) { field_open_on_page((SDL_Rect){ 0, 0, 100, 40 }, had, 63); }
#define IS(s) do { if (strcmp(field_live(), s)) { printf("line %d: \"%s\", expected \"%s\"\n", __LINE__, field_live(), s); return 1; } } while (0)

int main(void) {
  // What was there is selected: the first thing that arrives takes its place.
  opens("alien"); assert(field_selected()); IS("alien");
  composes(""); assert(field_selected()); IS("alien");
  says("The Prestige"); assert(!field_selected()); IS("The Prestige");
  says("."); IS("The Prestige.");
  opens("alien"); composes("br"); IS("br"); composes("bre"); says("breaking"); IS("breaking");
  opens("alien"); key(SDLK_BACKSPACE); IS("");
  // Letter by letter, both as a key and as text: one letter, not two.
  opens(""); assert(!field_selected());
  key(SDLK_l); says("l"); key(SDLK_o); says("o"); IS("lo");
  // An accent is one letter to erase, and a long text never ends in half of one.
  opens(""); says("caf\xc3\xa9"); key(SDLK_BACKSPACE); IS("caf");
  opens(""); says("1234567890123456789012345678901"); says("1234567890123456789012345678901");
  says("\xc3\xa9"); assert(strlen(field_live()) == 62);
  says("x"); assert(strlen(field_live()) == 63);
  // The OK that opened it is not its Enter; a later one is.
  opens("dune"); key(SDLK_RETURN); assert(field_is_open());
  SDL_Delay(500);
  key(SDLK_RETURN); assert(!field_is_open()); assert(field_result() == FIELD_READY); IS("dune");
  // An arrow or Back: the keyboard is gone, the text stays, also what was being composed.
  opens(""); says("el "); composes("dorado"); key(SDLK_DOWN);
  assert(!field_is_open()); assert(field_result() == FIELD_CANCELLED); IS("el dorado");
  opens("heat"); key(SDLK_AC_BACK); assert(!field_is_open()); IS("heat");
  field_result();
  opens("heat"); field_dismiss(); assert(!field_is_open()); assert(field_result() == FIELD_NOTHING);
  field_dismiss();
  // The card of Settings is still what it was: Back with text only puts the keyboard away.
  field_open("Title", "", 60, 0); SDL_StartTextInput(); says("abc");
  key(SDLK_DOWN); assert(field_is_open()); key(SDLK_RETURN);
  assert(!field_is_open()); assert(field_result() == FIELD_READY); assert(!strcmp(field_text(), "abc"));
  puts("field: ok");
  return 0;
}
