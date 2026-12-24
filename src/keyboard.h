// ON-SCREEN KEYBOARD, the shared typing surface.
//
// WHY IT EXISTS: the search screen already had a 6x6 grid of `a-z0-9`
// (search.c:106), made exactly for this alphabet and for the D-pad. When the
// pairing code needed typing, the obvious way out was to copy that
// grid into the friends screen — and a second grid is the start of two
// that diverge: one gets the bigger delete key, the other does not; one changes
// alphabet, the other is left behind.
//
// WHAT IS REALLY SHARED: the ALPHABET (keyboard_alphabet, which search.c
// also uses) and this MODAL. The grid embedded in the search screen is still there
// because it is not modal — it shares focus with the result rows on the
// right, and turning that into a layer on top would change the whole search screen,
// which is not the concern of someone who just wants to type six characters.
//
// NO SPACE, on purpose. This modal was born for the pairing code: six
// characters of `a-z0-9`, no space possible. The last row is
// delete/clear/done. keyboard_open_words, for a search, has the space as a
// fourth key of that row.
#ifndef NV_KEYBOARD_H
#define NV_KEYBOARD_H
#include <SDL2/SDL.h>

// The 36 characters of the grid, in reading order (6 rows of 6).
const char *keyboard_alphabet(void);

// 64 and not 24: an IPTV portal's address ("meu-portal.exemplo.tv:8080") does not
// fit in 24, and the text field that the modal already uses when the boxes get
// narrow scrolls from the end — long text has always been drawable here.
#define KEYBOARD_MAX 256

// Opens the modal. `titulo` is the top line ("Código do amigo"), `dica` the
// supporting line right below it, and `max` the character ceiling (limited to KEYBOARD_MAX).
// Both phrases go through i18n at draw time, like all of the app's text.
void keyboard_open(const char *title_text, const char *hint, int max);
void keyboard_open_words(const char *title_text, const char *hint, int max);

// Same modal with its own ALPHABET and an initial value. `alfabeto` NULL falls back to the
// default a-z0-9; an alphabet larger than 36 gains rows (up to 7 of characters)
// and, going past 42, columns (13, then up to 20 — see TE_COLS_LONG in
// keyboard.c and #88); a smaller one shrinks the grid. `inicial` NULL starts empty.
//
// It exists because a portal address needs a dot, colon and hyphen, and
// the MAC needs only 0-9a-f and a colon — different grids, one modal. See
// the note at the top: the wrong way out would be a second modal.
void keyboard_open_with(const char *title_text, const char *hint, int max,
                       const char *alphabet, const char *initial);
// KEY MODE: a fixed-length hex code after a fixed prefix (an API key such as
// "sk_live_" + 64 hex). Only the hex part is typed; pasting a whole key works;
// "done" accepts exactly `digitos` characters, or none (empty = remove).
// keyboard_text() then returns prefix + code, or "" when empty.
void keyboard_open_key(const char *title_text, const char *hint,
                         const char *prefix, int digits);
int  keyboard_is_open(void);
void keyboard_event(const SDL_Event *e);
void keyboard_update(float dt, Uint32 now);
void keyboard_draw(Uint32 now);

// What happened, CONSUMED ON READ (same contract as
// recommend_asked_open): whoever asks twice gets KEYBOARD_NOTHING on the
// second, and does not act twice on the same OK.
enum { KEYBOARD_NOTHING = 0, KEYBOARD_READY, KEYBOARD_CANCELLED };
int  keyboard_result(void);
// What was typed. Stays valid after keyboard_result(); only the
// next opening zeroes it.
const char *keyboard_text(void);

#endif
