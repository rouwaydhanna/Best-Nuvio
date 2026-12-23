// "SALVOS" PANEL: the layer that slides in from the right on the BLUE key.
//
// It REPLACES the "Sua atividade" panel that profile.c drew in the same place
// (perfil_abrir_lateral / perfil_lateral, removed). The swap was requested
// that way: the remote's fastest shortcut now answers "what have I saved to
// watch?" instead of "how many minutes did I watch this month?" — the first is
// a question that leads to an action, the second is a report, and a report has
// its own screen (MENU_PROFILE, now opening SCREEN_PROFILE directly).
//
// It is not a screen: it is a layer over the content, and while it is
// visible it takes the D-pad. Same discipline as menu.h — no exit (it uses the
// caches of text.c/tex_cache.c) and no quer_sair (closing the panel never
// closes the app).
#ifndef NV_SAVED_PANEL_H
#define NV_SAVED_PANEL_H
#include <SDL2/SDL.h>

void spanel_open(void);
void spanel_reopen(void);   // on the row whose title was opened last
void spanel_close(void);
// 1 while the layer owns the D-pad. Drops to 0 at the instant of the choice,
// with the exit animation still running — and that is the signal for the
// content to respond to keys again, otherwise the D-pad is dead during the
// collapse (the same rule as menu_is_open).
int  spanel_is_open(void);
// 1 while there are still pixels to draw, including the exit.
int  spanel_visible(void);
int  spanel_can_options_title(void); // focus on a Saved line

void spanel_event(const SDL_Event *e);
void spanel_update(float dt, Uint32 now);
void spanel_draw(Uint32 now);

// What stays BEHIND the panel. Call it instead of drawing the background
// directly: with the whole panel on screen and `canStop`, `fundo` is painted
// once into an FBO with the veil on top and the following frames only copy;
// a `rev` different from the last one redoes the copy. Otherwise, `fundo` is
// drawn directly. See the note in saved_panel.c.
void spanel_snapshot(void (*bg)(void *), void *ctx, Uint32 now);
void spanel_bg(int canStop, unsigned rev, void (*bg)(void *), void *ctx);
// How many times the list has been built since startup (tests/saved_panel.sh).
int  spanel_n_rebuilds(void);
// How many times the still background has been painted into the FBO.
int  spanel_n_bgs(void);
// Row `i` of the built list: its id and its section (0 Continue, 1 Not started,
// 2 Watched), or NULL past the end (tests/saved_sections.sh).
const char *spanel_row(int i, int *section);

// IMDb of the title the owner chose, or NULL. Consumed once. The one who
// resolves the id in the catalog and opens the detail is the router (app.c) —
// the panel knows neither detail.c nor discovery, exactly as profile.c didn't.
const char *spanel_asked_open(void);

#endif
