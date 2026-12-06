// ON-SCREEN KEYBOARD, the shared typing surface.
//
// WHY IT EXISTS: the search screen already had a 6x6 grid of `a-z0-9`
// (busca.c:106), made exactly for this alphabet and for the D-pad. When the
// pairing code needed typing, the obvious way out was to copy that
// grid into the friends screen — and a second grid is the start of two
// that diverge: one gets the bigger delete key, the other does not; one changes
// alphabet, the other is left behind.
//
// WHAT IS REALLY SHARED: the ALPHABET (teclado_alfabeto, which busca.c
// also uses) and this MODAL. The grid embedded in the search screen is still there
// because it is not modal — it shares focus with the result rows on the
// right, and turning that into a layer on top would change the whole search screen,
// which is not the concern of someone who just wants to type six characters.
//
// NO SPACE, on purpose. This modal was born for the pairing code: six
// characters of `a-z0-9`, no space possible. The last row is
// delete/clear/done. When the recommendation's free text comes in, the space
// comes in as a fourth key of that row — not as a second modal.
#ifndef NV_TECLADO_H
#define NV_TECLADO_H
#include <SDL2/SDL.h>

// The 36 characters of the grid, in reading order (6 rows of 6).
const char *teclado_alfabeto(void);

// 64 and not 24: an IPTV portal's address ("meu-portal.exemplo.tv:8080") does not
// fit in 24, and the text field that the modal already uses when the boxes get
// narrow scrolls from the end — long text has always been drawable here.
#define TECLADO_MAX 256

// Opens the modal. `titulo` is the top line ("Código do amigo"), `dica` the
// supporting line right below it, and `max` the character ceiling (limited to TECLADO_MAX).
// Both phrases go through i18n at draw time, like all of the app's text.
void teclado_abrir(const char *titulo, const char *dica, int max);

// Same modal with its own ALPHABET and an initial value. `alfabeto` NULL falls back to the
// default a-z0-9; an alphabet larger than 36 gains rows (up to 7 of characters)
// and, going past 42, columns (13, then up to 20 — see TE_COLS_LONGO in
// teclado.c and #88); a smaller one shrinks the grid. `inicial` NULL starts empty.
//
// It exists because a portal address needs a dot, colon and hyphen, and
// the MAC needs only 0-9a-f and a colon — different grids, one modal. See
// the note at the top: the wrong way out would be a second modal.
void teclado_abrir_com(const char *titulo, const char *dica, int max,
                       const char *alfabeto, const char *inicial);
// KEY MODE: a fixed-length hex code after a fixed prefix (an API key such as
// "sk_live_" + 64 hex). Only the hex part is typed; pasting a whole key works;
// "done" accepts exactly `digitos` characters, or none (empty = remove).
// teclado_texto() then returns prefix + code, or "" when empty.
void teclado_abrir_chave(const char *titulo, const char *dica,
                         const char *prefixo, int digitos);
int  teclado_aberto(void);
void teclado_evento(const SDL_Event *e);
void teclado_atualizar(float dt, Uint32 agora);
void teclado_desenhar(Uint32 agora);

// What happened, CONSUMED ON READ (same contract as
// recomenda_pediu_abrir): whoever asks twice gets TECLADO_NADA on the
// second, and does not act twice on the same OK.
enum { TECLADO_NADA = 0, TECLADO_PRONTO, TECLADO_CANCELOU };
int  teclado_resultado(void);
// What was typed. Stays valid after teclado_resultado(); only the
// next opening zeroes it.
const char *teclado_texto(void);

#endif
