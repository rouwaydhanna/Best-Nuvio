#ifndef NV_EPISODIOS_H
#define NV_EPISODIOS_H
#include <SDL2/SDL.h>
#include "vistoep.h"
void episodios_abrir(int titulo, int temporada, int episodio);
int episodios_aberto(void);
void episodios_evento(const SDL_Event *e);
void episodios_atualizar(float dt);
void episodios_desenhar(void);
int episodios_escolheu(int *temporada, int *episodio);

// FOR TESTING: the focused row and the scroll already applied. Issue #102 — the
// sheet opening on the first episode of the season and going back to it by
// itself — could not be proven by assertion without these two: the only
// observable was the screenshot, which doesn't fail on its own.
int   episodios_foco_linha(void);
float episodios_rolagem(void);

// THE WATCHED MENU, ALONE, over the screen of whoever calls.
//
// It was born inside the episodes sheet and could only be used there — and the
// sheet only opens from INSIDE THE PLAYER (episodios_abrir is called from
// player.c and nothing else). That is: "mark this / up to here / the whole
// season" existed and was unreachable for whoever was on the detail page, which
// is where anyone would go looking. This opens the same thing from outside.
//
// `temporada` is the season NUMBER, not a tab's index.
void episodios_menu_visto(int idxCat, int temporada, int episodio, const char *nome);
int  episodios_menu_aberto(void);
void episodios_menu_evento(const SDL_Event *e);
void episodios_menu_desenhar(void);
// 1 once, when the person chose "Fontes deste episodio" (Sources for this
// episode) in the menu. The caller decides what to open — the menu doesn't know
// the sources sheet.
int  episodios_menu_pediu_fontes(void);
// The menu was opened while OK is still held (detail page hold threshold):
// ignore OK until that key is released.
void episodios_menu_consumir_ok(void);
// THE SEASON MENU (issue #108), alone over the screen of whoever calls — the
// detail page opens it with a long press on the tab. Two rows: "Marcar
// temporada como assistida" and "Desmarcar temporada". `temporada` is the
// NUMBER. Events and drawing through the same episodios_menu_evento/desenhar.
void episodios_menu_temporada(int idxCat, int temporada);
// 1 with the menu open in season mode (for testing).
int  episodios_menu_modo_temporada(void);
// The batch that "whole season" applies: catalog + map, without what hasn't
// aired. Null `saida` counts. Public for the test.
int  episodios_lote(int idxCat, int temporada, VistoPar *saida, int max);
void episodios_fechar(void);
// The watched menu is open, whether it came from the sheet or from the detail
// page. For testing; the detail page uses episodios_menu_aberto, which only
// sees its own.
int  episodios_menu_aberto_qualquer(void);

#endif
