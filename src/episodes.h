#ifndef NV_EPISODES_H
#define NV_EPISODES_H
#include <SDL2/SDL.h>
#include "watched_ep.h"
void episodes_open(int title_text, int season, int episode2);
// Moves the focus of the open panel to another episode, in any season.
void episodes_focus(int season, int episode2);
int episodes_is_open(void);
void episodes_event(const SDL_Event *e);
void episodes_update(float dt);
void episodes_draw(void);
int episodes_choosing(void);
int episodes_chose(int *season, int *episode2);

// FOR TESTING: the focused row and the scroll already applied. Issue #102 — the
// sheet opening on the first episode of the season and going back to it by
// itself — could not be proven by assertion without these two: the only
// observable was the screenshot, which doesn't fail on its own.
int   episodes_focus_line(void);
float episodes_scroll(void);

// THE WATCHED MENU, ALONE, over the screen of whoever calls.
//
// It was born inside the episodes sheet and could only be used there — and the
// sheet only opens from INSIDE THE PLAYER (episodes_open is called from
// player.c and nothing else). That is: "mark this / up to here / the whole
// season" existed and was unreachable for whoever was on the detail page, which
// is where anyone would go looking. This opens the same thing from outside.
//
// `temporada` is the season NUMBER, not a tab's index.
void episodes_menu_watched(int idxCat, int season, int episode2, const char *name_str);
int  episodes_menu_is_open(void);
void episodes_menu_event(const SDL_Event *e);
void episodes_menu_draw(void);
// 1 once, when the person chose "Fontes deste episodio" (Sources for this
// episode) in the menu. The caller decides what to open — the menu doesn't know
// the sources sheet.
int  episodes_menu_asked_sources(void);
// The menu was opened while OK is still held (detail page hold threshold):
// ignore OK until that key is released.
void episodes_menu_consume_ok(void);
// THE SEASON MENU (issue #108), alone over the screen of whoever calls — the
// detail page opens it with a long press on the tab. Two rows: "Marcar
// temporada como assistida" and "Desmarcar temporada". `temporada` is the
// NUMBER. Events and drawing through the same episodes_menu_event/desenhar.
void episodes_menu_season(int idxCat, int season);
// 1 when EVERY episode the catalog lists for season `season` (number, not tab
// index) is marked as watched. An episode still to air is not watched, so a
// season on the air never counts as finished. 0 while the list is not here yet.
int  episodes_season_watched(int idxCat, int season);
// 1 when every episode that has AIRED is watched (specials don't count). Only
// for the title whose page is open: the airing schedule comes from extras.h.
int  episodes_show_complete(int idxCat);
// The first episode of the open title that has not come out: TMDB's next one, past
// those that were watched and the others of the same day. 0 (and 0, 0) = none known.
int  episodes_unaired_from(int idxCat, int *season, int *episode2);
// The person marked or unmarked the WHOLE show: its episodes follow at once, on
// this TV only (the server is told by the caller). Marking needs the episode
// list, so call it from the title page; unmarking works anywhere.
void episodes_show_marked(int idxCat, int watched);
// 1 with the menu open in season mode (for testing).
int  episodes_menu_mode_season(void);
// The batch that "whole season" applies: catalog + map, without what hasn't
// aired. Null `saida` counts. Public for the test.
int  episodes_batch(int idxCat, int season, WatchedPair *out2, int max);
void episodes_close(void);
// The watched menu is open, whether it came from the sheet or from the detail
// page. For testing; the detail page uses episodes_menu_is_open, which only
// sees its own.
int  episodes_menu_is_open_any(void);

#endif
