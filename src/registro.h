// ON-SCREEN LOG PANEL, and the notice that teaches the gesture to open it.
//
// WHY IN C AND NOT IN THE HTML SHELL. On the Tizen target there is already a
// diagnostic panel made in DOM (tools/tizen-shell.html), and it was born of a
// real need: the TV showed a black screen and there was no DevTools at hand.
// But on webOS THERE IS NO SHELL AT ALL — the app is a native ARM binary,
// printf goes to /tmp/nuvio.log because of the startup freopen, and reading
// that file requires telnet or photographing the screen. That is: without a C
// version the owner would have the log on one TV and not on the other, with two
// different gestures. This module is the SAME gesture (red key) on both.
//
// WHERE THE LINES COME FROM: from the log the app ALREADY produces, not from a
// new mechanism. The app has hundreds of printfs scattered around; rewriting
// them to go through a macro of their own would be the riskiest possible change
// and, worse, a ring fed only by the CONVERTED printfs would show half a log —
// and a diagnostic panel that hides half the lines lies about what happened.
// So:
//   - webOS (and Mac with NUVIO_LOG): reads the END of the file when the panel
//     opens. With the panel closed it costs nothing: no file is opened, no line
//     is formatted.
//   - Tizen: there is no useful file (the freopen does not even happen there).
//     printf goes to Module.print, which the shell sends to the console AND
//     keeps as plain text in window.__nvLinhas — and that is where this panel
//     reads. Same source, without a second capture mechanism.
//
// WHAT IS CUT ON DISPLAY. A video app's log carries the watched title and
// source URLs, and the addon/debrid URLs carry the debrid key embedded in the
// PATH (see debrid.c: "[debrid] %s -> %.60s"). A panel on the living room TV
// exposes that to whoever is in the room. Decision: the TITLE stays (it is
// already on the app's screen and it is the information that makes the log
// useful for anything), the URL is cut at the HOST — from
// "https://casa.exemplo/d/CHAVE/arquivo.mkv" what remains is
// "https://casa.exemplo/…". The host matters for diagnosing ("which addon
// answered"), the path is a credential.
#ifndef NV_REGISTRO_H
#define NV_REGISTRO_H
#include <SDL2/SDL.h>

// Path of the file where the app dumps stdout/stderr, or NULL when this build
// redirects nothing. main.c uses THIS in the startup freopen: one place alone
// decides the path, and it is the same one the panel reads. Without that the
// two sides would agree on "/tmp/nuvio.log" by coincidence.
const char *registro_arquivo(void);

// 1 when the event was CONSUMED. The caller must return right away — it is the
// same convention as the other layers of app.c.
int  registro_evento(const SDL_Event *e);

// Draws on top of EVERYTHING. With the panel closed and no pending notice, it
// costs an integer test: no file read and no per-frame formatting.
void registro_desenhar(void);

// Opens the first-run notice, if this installation never showed it. Can be
// called on every frame: the decision happens once and stays cached.
void registro_aviso_primeira_vez(void);

// 1 while the panel is open. app.c uses it so as not to paint the interface
// under an opaque panel.
int  registro_aberto(void);

#endif
