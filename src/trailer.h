// TRAILER INSIDE THE APP. The owner's request, 20/09/2026, and rawldon's #82:
// "when I open a trailer it takes me into a browser view and I can't get
// back". Two engines, one interface:
//
//   Samsung  the app is a page, and the YouTube player exists as an <iframe>
//            embed with the IFrame API — controllable by postMessage and
//            positionable BEHIND the canvas. `fonte` is the YouTube id.
//   LG       native app, no web view. The trailer is the IMDb MP4
//            (trailerimdb.h) on the TV's video plane, the same as the player's.
//            `fonte` is the MP4's URL.
//
// On both the canvas opens a hole (gfx_furo, the same as the player's) where the
// video should appear and the app's text stays on top.
//
// TWO USES:
//   autoplay   muted, in the background area of the title page, after the page
//              settles (setting "Trailer automático");
//   full screen through the trailer button — OK pauses/resumes, Back closes.
//              With sound only on the LG; on Samsung always muted
//              (trailerfonte.h, trailerfonte_com_som). Before, the button opened
//              the TV's browser.
//
// WHICH SOURCE (Apple, IMDb, YouTube) is decided by trailerfonte.h, through the
// "Fonte do trailer" setting; here we only play whatever comes.
//
// On the Mac there is neither a page nor a pipeline: trailer_suportado() is 0
// and the button still opens the browser (extras_trailer_abrir).
#ifndef NV_TRAILER_H
#define NV_TRAILER_H
#include <SDL2/SDL.h>
#include "gfx.h"

int  trailer_suportado(void);
// Opens (or repositions) trailer `fonte` in rectangle `r` (1920x1080 screen
// coordinates). `som` 0 = muted (autoplay; on Samsung it is forced to 0 always).
// `cheia` marks the full-screen
// mode with its own keyboard.
void trailer_abrir(const char *fonte, GfxRect r, int som, int cheia);
void trailer_rect(GfxRect r);
void trailer_fechar(void);
int  trailer_aberto(void);
int  trailer_cheia(void);
// Sound of the open trailer. Every trailer opens muted; in full screen UP turns
// the sound on and DOWN off (trailer_evento). trailer_som_disponivel is 0 where
// the source never has sound (Samsung, trailerfonte_com_som).
int  trailer_som(void);
int  trailer_som_disponivel(void);
void trailer_definir_som(int som);
// SOUND KEYS for a trailer playing inside the page (poster, hero, title page),
// Roro 07/12: CH+ turns the sound on, CH- off, GREEN (and M on a keyboard)
// toggles. 1 when the key was taken. Full screen keeps UP/DOWN as well.
int  trailer_tecla_som(const SDL_Event *e);
// 1 when there is a video actually playing: only then does the page open the
// hole — before that, showing a black hole would be worse than the art.
int  trailer_tocando(void);
// The sound swap (twin playlist reload) is under way: trailer_tocando stays 1
// through it, trailer_imagem is 0 (the video plane is empty: show the art).
int  trailer_trocando(void);
int  trailer_imagem(void);
// 1 once the playing trailer has its cropped window (whole frame before).
int  trailer_recortado(void);
// The open trailer's source as trailer_abrir took it ("" when closed).
const char *trailer_fonte(void);
// Full-screen help pill: sound state, UP/DOWN, Back. Nothing when not full.
void trailer_desenhar_ajuda(float a);
// 1 when the last element closed by the updater ended in error. It lets the
// hero try the next source (Apple -> YouTube) exactly once, without confusing a
// voluntary close with a network failure.
int  trailer_falhou(void);
// Raw state of the element, only for the LOG: -2 no element, -1 created, 1
// playing, 3 buffering, 0 end, -3 error (Samsung). On the LG it returns -9
// (there is no element).
int  trailer_estado(void);
// Current rectangle, for whoever draws the hole.
GfxRect trailer_retangulo(void);
// Keyboard for full-screen mode. 1 when it consumed.
int  trailer_evento(const SDL_Event *e);
void trailer_atualizar(Uint32 agora);

// The small speaker cue after a sound toggle; drawn last, over everything.
void trailer_desenhar_som(Uint32 agora);
#endif
