// OPENING (opening.c). Roro, 2026-12-22: "a small opening animation playing
// when opening the app, similar to Netflix but with its own style and sound".
//
// Three seconds over the first screen when the process starts: two sleeping
// eyes (the same picture as splash.png, so the launch picture and the app's
// first frame are one) wake up on "ro", "ro", jump into the name on "flix",
// wink, and the camera dives through a pupil into whatever screen is there.
// The app underneath keeps loading and drawing the whole time, so the opening
// covers the wait instead of adding to it. Any key or click skips it.
//
// The timeline is the one in tools/brand/looks.js (Eyes.frame), and the art and
// numbers come from it through tools/brand/make-brand.cjs.
//
// THE SOUND IS PCM THROUGH SDL, never the video pipeline (uMS): the TV allows
// one media per app and the opening must not be it. The device is opened on a
// thread, closed as soon as the sound ends or a key is pressed, and if a start
// dies while opening it the next ones stay silent (see OP_MARK).
#ifndef NV_OPENING_H
#define NV_OPENING_H
#include <SDL.h>

// After gfx_start and the settings. `dirArt` is the package's art folder.
void opening_start(const char *dirArt);
// Every event, before anyone else: 1 = swallowed (it skipped the opening).
int  opening_event(const SDL_Event *e);
// Last thing drawn in the frame, on top of everything.
void opening_draw(void);
int  opening_active(void);   // 1 while it covers the screen
// 1 until the sound has ended too (it rings on over Home). Loading a video closes
// the sound, so nothing may start one by itself meanwhile: the trailer behind Home
// did, and cut the opening off halfway (Roro on the C4, 2.0.12).
int  opening_busy(void);

#endif
