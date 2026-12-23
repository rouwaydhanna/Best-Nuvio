// ONE PLAIN TEXT FIELD typed with the TV's own keyboard (LG's on-screen
// keyboard via SDL_StartTextInput), for long values such as an API key where
// the app's D-pad grid (keyboard.c) is the wrong tool. Roro asked for exactly
// this after the grid kept popping LG's keyboard up without taking its text.
//
// The field accepts typed text by every path SDL may use on the TV:
// SDL_TEXTINPUT, SDL_TEXTEDITING (text still being composed) and plain
// printable key presses, plus Ctrl+V from a USB keyboard. The log line
// "[campo] teclado entrega por ..." tells which one the TV really used.
#ifndef NV_FIELD_H
#define NV_FIELD_H
#include <SDL2/SDL.h>

#define FIELD_MAX 200
enum { FIELD_NOTHING = 0, FIELD_READY, FIELD_CANCELLED };

// `ocultar`: a secret; only its start and end are drawn.
void field_open(const char *title_text, const char *hint, int max, int hide);
// ON THE PAGE: the same input with nothing drawn here, for a page that shows the
// text itself and answers while it is typed (Find). `area` is where that text
// is. `initial` starts SELECTED: the first letter, or a whole spoken title, takes
// its place. An arrow or Back closes it as FIELD_CANCELLED, and the text stays:
// the page reads field_live() as it goes.
void field_open_on_page(SDL_Rect area, const char *initial, int max);
const char *field_live(void);        // typed, plus what is still being composed
int  field_selected(void);           // the initial text is still to be replaced
void field_dismiss(void);            // the page is going away
int  field_is_open(void);
// Every event of the app passes here first (app_event). THE TV'S KEYBOARD ONLY
// COMES UP WHEN OK IS RELEASED: it takes the remote as soon as it is there, so an
// OK still down would never be seen to end, and SDL would then report the
// keyboard's own Enter as that same OK, repeating. The first Enter was lost.
void field_saw(const SDL_Event *e);
void field_event(const SDL_Event *e);
void field_update(float dt);
void field_draw(Uint32 now);
int  field_result(void);      // consumed on read, like keyboard_result
const char *field_text(void);
#endif
