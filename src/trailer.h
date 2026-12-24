// TRAILER INSIDE THE APP. The owner's request, 20/09/2026, and rawldon's #82:
// "when I open a trailer it takes me into a browser view and I can't get
// back". Two engines, one interface:
//
//   Samsung  the app is a page, and the YouTube player exists as an <iframe>
//            embed with the IFrame API — controllable by postMessage and
//            positionable BEHIND the canvas. `fonte` is the YouTube id.
//   LG       native app, no web view. The trailer is the IMDb MP4
//            (trailer_imdb.h) on the TV's video plane, the same as the player's.
//            `fonte` is the MP4's URL.
//
// On both the canvas opens a hole (gfx_hole, the same as the player's) where the
// video should appear and the app's text stays on top.
//
// TWO USES:
//   autoplay   muted, in the background area of the title page, after the page
//              settles (setting "Trailer automático");
//   full screen through the trailer button — OK pauses/resumes, Back closes.
//              With sound only on the LG; on Samsung always muted
//              (trailer_source.h, trailer_source_with_sound). Before, the button opened
//              the TV's browser.
//
// WHICH SOURCE (Apple, IMDb, YouTube) is decided by trailer_source.h, through the
// "Fonte do trailer" setting; here we only play whatever comes.
//
// On the Mac there is neither a page nor a pipeline: trailer_supported() is 0
// and the button still opens the browser (extras_trailer_open).
#ifndef NV_TRAILER_H
#define NV_TRAILER_H
#include <SDL2/SDL.h>
#include "gfx.h"

int  trailer_supported(void);
// Opens (or repositions) trailer `fonte` in rectangle `r` (1920x1080 screen
// coordinates). `som` 0 = muted (autoplay; on Samsung it is forced to 0 always).
// `cheia` marks the full-screen
// mode with its own keyboard.
void trailer_open(const char *source2, GfxRect r, int sound, int full);
// Asked before any trailer opens: 1 = it must not (a film is in the corner and the
// TV has one media element). `wanted` is 1 for a trailer the person asked for.
void trailer_set_guard(int (*guard)(int wanted));
void trailer_rect(GfxRect r);
void trailer_close(void);
int  trailer_is_open(void);
int  trailer_full(void);
// Sound of the open trailer. Every trailer opens muted; in full screen UP turns
// the sound on and DOWN off (trailer_player.h). trailer_sound_available is 0 where
// the source never has sound (Samsung, trailer_source_with_sound).
int  trailer_sound(void);
int  trailer_sound_available(void);
void trailer_set_sound(int sound);
// SOUND KEYS for a trailer playing inside the page (poster, hero, title page),
// Roro 07/12: CH+ turns the sound on, CH- off, GREEN (and M on a keyboard)
// toggles. 1 when the key was taken. Full screen keeps UP/DOWN as well.
int  trailer_key_sound(const SDL_Event *e);
// 1 when there is a video actually playing: only then does the page open the
// hole — before that, showing a black hole would be worse than the art.
int  trailer_playing(void);
// The sound swap (twin playlist reload) is under way: trailer_playing stays 1
// through it, trailer_image is 0 (the video plane is empty: show the art).
int  trailer_swapping(void);
int  trailer_image(void);
// 1 once the playing trailer has its cropped window (whole frame before).
int  trailer_cropped(void);
// The open trailer's source as trailer_open took it ("" when closed).
const char *trailer_source(void);
// Where it is, and moving it: the trailer player's bar (trailer_player.h). Seconds; the
// duration is 0 while it is not known.
double trailer_pos(void);
double trailer_duration(void);
void trailer_seek(double sec);
int  trailer_paused(void);
void trailer_pause(int stop);
// 1 when the last element closed by the updater ended in error. It lets the
// hero try the next source (Apple -> YouTube) exactly once, without confusing a
// voluntary close with a network failure.
int  trailer_failed(void);
// Raw state of the element, only for the LOG: -2 no element, -1 created, 1
// playing, 3 buffering, 0 end, -3 error (Samsung). On the LG it returns -9
// (there is no element).
int  trailer_state(void);
// Current rectangle, for whoever draws the hole.
GfxRect trailer_rect_box(void);
// Keyboard for full-screen mode: Back closes, the rest is trailer_player.h's. 1 when it consumed.
int  trailer_event(const SDL_Event *e);
void trailer_update(Uint32 now);

// The small speaker cue after a sound toggle on a page; drawn last, over everything.
void trailer_draw_sound(Uint32 now);
#endif
