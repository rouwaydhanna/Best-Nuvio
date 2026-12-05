// MAGIC REMOTE POINTER (issue #99).
//
// HOW IT ARRIVES. On webOS the pointer is a compositor wl_pointer, and the
// LG's SDL delivers it as a plain mouse: SDL_MOUSEMOTION in window
// coordinates, SDL_MOUSEBUTTONDOWN/UP on click (the remote's OK with the cursor
// on screen) and SDL_MOUSEWHEEL on the wheel. In addition, the SDK's
// SDL_webOS.h defines two SYNTHETIC KEYS that are not keys: 484
// (SDL_WEBOS_SCANCODE_CURSOR_SHOW) and 485 (..._CURSOR_HIDE), sent when the
// system shows or hides the cursor (arrow pressed, cursor went to sleep). And
// the function SDL_webOSCursorVisibility() asks the compositor to show/hide
// its cursor — RetroArch calls it with 0 on every direction key. It is looked
// up by dlsym: the device's SDL is a different binary from the SDK's, and on a
// firmware without it the app can't fail to open.
//
// THE ARROW IS THE SYSTEM'S ON webOS. The LG's SDL only delivers movement and
// click with SDL_ShowCursor on (MEASURED on the C9, see main.c), so there the
// arrow you see is the compositor's and this module draws none. On the Mac the
// system cursor stays off and the module draws a circle of its own.
//
// WHAT THIS MODULE DOES. Keeps where the pointer is (LOGICAL coordinates,
// 1920x1080, the same as the layout) and translates the pointer into what the
// interface already understands:
//   - HOVERING focuses. Each screen registers, during drawing, the focusable
//     rectangles (ponteiro_alvo); on the next movement the topmost one under
//     the cursor has its `focar` called — which sets focus through the SAME
//     variable the arrows change.
//   - CLICK is OK: focuses the target and delivers KEYDOWN RETURN on button
//     down and KEYUP on button up. The "hold" (poster menu) works by itself,
//     because the screens measure the duration between the two. A target with
//     its own `ativar` (the player's time bar, the background that closes a
//     sheet) calls it instead of OK.
//   - WHEEL becomes an arrow: up/down, and left/right on the side wheel.
//   - THE REMOTE'S ARROW hides the cursor; it comes back on the next movement.
//     Idle for a few seconds it disappears on its own.
//
// ZERO COST WITHOUT A POINTER: with the cursor hidden ponteiro_alvo() returns
// on the first line and nothing is drawn. Whoever never picks up the Magic
// Remote pays one comparison per target.
//
// LAYERS. A sheet or modal calls ponteiro_camada() before drawing: the
// targets behind it stop counting (only whoever has the keyboard can have the
// pointer). A layer with NO targets at all — a screen that doesn't register
// anything yet — receives the click as a pure OK, so the pointer never leaves
// the person stuck.
#ifndef NV_PONTEIRO_H
#define NV_PONTEIRO_H
#include <SDL2/SDL.h>

typedef void (*PonteiroFn)(int a, int b);

typedef struct {
  float x, y, w, h;
  PonteiroFn focar;    // hover (and before the click's OK). May be NULL.
  PonteiroFn ativar;   // own click in place of OK. May be NULL.
                       // Both NULL = bulkhead: absorbs the click, does nothing.
  int a, b;
} PonteiroAlvo;

void ponteiro_iniciar(void);
// Diagnostics: logs non-key events (see ponteiro.c). Every event.
void ponteiro_diag(const SDL_Event *e);

// Filters an SDL event. Returns 1 when the event was the pointer's and has
// already been handled (the caller must not pass it on). `entregar` receives
// the keys the pointer synthesizes (OK, wheel arrows).
int  ponteiro_evento(const SDL_Event *e, void (*entregar)(const SDL_Event *));

// Once per frame, BEFORE drawing: clears the list the drawing will build and
// puts the cursor to sleep on inactivity.
void ponteiro_quadro(Uint32 agora);

// Draws the cursor, last in the frame, and CLOSES the frame: the built list
// becomes the one the next loop's events consult. Always call it, even
// without a cursor (without it it is just the list swap).
void ponteiro_desenhar(void);

// Is it worth registering targets? (cursor on screen)
int  ponteiro_ativo(void);

void ponteiro_alvo(float x, float y, float w, float h,
                   PonteiroFn focar, PonteiroFn ativar, int a, int b);
void ponteiro_camada(void);

// Current logical position (for whoever activates by coordinate, like the time
// bar).
float ponteiro_x(void);
float ponteiro_y(void);

// --- pure, for tests/ponteiro.c -------------------------------------------
// Index of the TOP target (the last one registered — ponteiro_camada already
// discarded those behind) that contains (x, y); -1 if none.
int  ponteiro_achar(const PonteiroAlvo *v, int n, float x, float y);
// Relogio injetavel: 0 volta ao SDL_GetTicks.
void ponteiro_teste_relogio(Uint32 (*fn)(void));
// Window size for the window -> logical conversion (0 = SDL_GetWindowSize).
void ponteiro_teste_janela(int w, int h);

#endif
