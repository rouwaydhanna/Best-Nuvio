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
//   - SCREEN: guide_open(), opaque background, back exits to the home.
//   - OVERLAY (the "mini guide", since 25/09/2026): guide_overlay_open(), a
//     STRIP at the bottom over the full-screen video — the on-air channel and
//     two on each side, now/up next. OK on another channel switches; Blue opens
//     the full guide with the channel shrinking to the preview; it disappears
//     by itself in 6 s.
//
// CATEGORIES PANEL: holding UP or DOWN (~1.1 s) or the header's "Categorias"
// chip opens a drawer with the sections; with FrostView's 768 channels, going
// down row by row to "Canais Sportv" would be minutes of D-pad.
#ifndef NV_GUIDE_H
#define NV_GUIDE_H
#include <SDL2/SDL.h>
#include "catalog.h"

void guide_open(void);           // full screen
void guide_overlay_open(void);   // por cima do player (video continua atras)
int  guide_is_open(void);          // full screen standing
int  guide_overlay_is_open(void);  // overlay em pe
int  guide_overlay_shows(void);    // open, or still fading out
void guide_overlay_draw(Uint32 now);
int  guide_visible(void);         // either of the two

// Focuses the channel with this id if it exists in the list. Used by the home
// screen (the channel row's "see all" already opens on the focused channel)
// and by the player (the overlay opens on the channel that is playing).
void guide_focus_id(const char *id);

// Triggers the channel load without opening anything — the remote's CH+/-
// works even if the guide was never opened, and needs the list to know which
// channel comes next.
void guide_load(void);

// ZAP: the channel `dir` positions after (1) or before (-1) `idCurrent` in the
// guide's order, already as a CatItem ready to play. 0 = list not loaded yet —
// call guide_load and try again on the next key press.
int  guide_zap(const char *idCurrent, int dir, CatItem *out2);

void guide_event(const SDL_Event *e);
void guide_update(float dt, Uint32 now);
void guide_draw(Uint32 now);

// 1 exactly once when the user asked to leave full screen.
int  guide_wants_quit(void);

// 1 exactly once when OK picked a channel: `saida` receives the CatItem ready
// for cat_append/player_open (full id, type "channel").
int  guide_asked_channel(CatItem *out2);
// Base of the addon that published the channel just requested ("" for a
// Stalker portal). app.c passes it to addons_set_origin before fetching
// the source.
const char *guide_channel_origin(void);

// The id of the focused channel, or "" — the player uses it to know whether
// the overlay is pointing at the channel that is on air.
const char *guide_id_focused(void);

// --- the preview and the on-air channel (25/09/2026) -----------------------
// The guide preview is a "mini in the guide" session of the player (player.h).
// The guide only ASKS; the app executes, because opening a session and
// fetching a source is the app's job:
//   guide_asked_preview        play this channel in the preview (player_mini_no_guide
//                             + player_keep_mini + the usual playChannel);
//   guide_asked_stop_preview  close the preview session (left the guide,
//                             turned the preview off);
//   guide_asked_restore      OK on the channel that is already playing: full
//                             screen, same flow;
//   guide_asked_guide_full     Blue on the strip: full guide with the on-air channel.
// guide_adopt_channel: the on-air channel came to the preview (shrunk by the
// app); the guide focuses its row and stops following focus until the next OK.
int  guide_asked_preview(CatItem *it);
int  guide_asked_stop_preview(void);
int  guide_asked_restore(void);
int  guide_asked_guide_full(void);
void guide_adopt_channel(const char *id);
void guide_preview_rect(float *x, float *y, float *w, float *h);
// The CatItem of a reminder's channel (and the origin for the source lookup):
// the guide's one when the list is loaded, otherwise only the stored id + name.
// 0 without an id.
int  guide_item_of_channel(const char *id, const char *name_str, const char *base, CatItem *it);

#endif
