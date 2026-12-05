// TV GUIDE — the channel list organized as a guide, not as a grid of
// posters.
//
// WHAT IT IS: rows by category (the order in which the addon declares them),
// each with the channels of that category; on each card, the program that IS
// ON AIR and the next one, coming from the EPG grid (epg.c); a panel on the
// right with the channel's description and the next three programs. The first
// row is "Favoritos" (Favorites), built from the marked channels — and it is
// the "personalized" part of the request.
//
// TWO MODES, a single module:
//   - SCREEN: guia_abrir(), opaque background, back exits to the home.
//   - OVERLAY (the "mini guide", since 25/09/2026): guia_overlay_abrir(), a
//     STRIP at the bottom over the full-screen video — the on-air channel and
//     two on each side, now/up next. OK on another channel switches; Blue opens
//     the full guide with the channel shrinking to the preview; it disappears
//     by itself in 6 s.
//
// CATEGORIES PANEL: holding UP or DOWN (~1.1 s) or the header's "Categorias"
// chip opens a drawer with the sections; with FrostView's 768 channels, going
// down row by row to "Canais Sportv" would be minutes of D-pad.
#ifndef NV_GUIA_H
#define NV_GUIA_H
#include <SDL2/SDL.h>
#include "catalogo.h"

void guia_abrir(void);           // tela cheia
void guia_overlay_abrir(void);   // por cima do player (video continua atras)
int  guia_aberta(void);          // tela cheia em pe
int  guia_overlay_aberta(void);  // overlay em pe
int  guia_visivel(void);         // either of the two

// Focuses the channel with this id if it exists in the list. Used by the home
// screen (the channel row's "see all" already opens on the focused channel)
// and by the player (the overlay opens on the channel that is playing).
void guia_focar_id(const char *id);

// Triggers the channel load without opening anything — the remote's CH+/-
// works even if the guide was never opened, and needs the list to know which
// channel comes next.
void guia_carregar(void);

// ZAP: the channel `dir` positions after (1) or before (-1) `idAtual` in the
// guide's order, already as a CatItem ready to play. 0 = list not loaded yet —
// call guia_carregar and try again on the next key press.
int  guia_zap(const char *idAtual, int dir, CatItem *saida);

void guia_evento(const SDL_Event *e);
void guia_atualizar(float dt, Uint32 agora);
void guia_desenhar(Uint32 agora);

// 1 exactly once when the user asked to leave full screen.
int  guia_quer_sair(void);

// 1 exactly once when OK picked a channel: `saida` receives the CatItem ready
// for cat_acrescentar/player_abrir (full id, type "channel").
int  guia_pediu_canal(CatItem *saida);
// Base of the addon that published the channel just requested ("" for a
// Stalker portal). app.c passes it to addons_definir_origem before fetching
// the source.
const char *guia_canal_origem(void);

// The id of the focused channel, or "" — the player uses it to know whether
// the overlay is pointing at the channel that is on air.
const char *guia_id_focado(void);

// --- the preview and the on-air channel (25/09/2026) -----------------------
// The guide preview is a "mini in the guide" session of the player (player.h).
// The guide only ASKS; the app executes, because opening a session and
// fetching a source is the app's job:
//   guia_pediu_preview        play this channel in the preview (player_mini_no_guia
//                             + player_manter_mini + the usual tocarCanal);
//   guia_pediu_parar_preview  close the preview session (left the guide,
//                             turned the preview off);
//   guia_pediu_restaurar      OK on the channel that is already playing: full
//                             screen, same flow;
//   guia_pediu_guia_cheio     Blue on the strip: full guide with the on-air channel.
// guia_adotar_canal: the on-air channel came to the preview (shrunk by the
// app); the guide focuses its row and stops following focus until the next OK.
int  guia_pediu_preview(CatItem *it);
int  guia_pediu_parar_preview(void);
int  guia_pediu_restaurar(void);
int  guia_pediu_guia_cheio(void);
void guia_adotar_canal(const char *id);
void guia_preview_rect(float *x, float *y, float *w, float *h);
// The CatItem of a reminder's channel (and the origin for the source lookup):
// the guide's one when the list is loaded, otherwise only the stored id + name.
// 0 without an id.
int  guia_item_do_canal(const char *id, const char *nome, const char *base, CatItem *it);

#endif
