// "SALVOS" PANEL: the layer that slides in from the right on the BLUE key.
//
// It REPLACES the "Sua atividade" panel that perfil.c drew in the same place
// (perfil_abrir_lateral / perfil_lateral, removed). The swap was requested
// that way: the remote's fastest shortcut now answers "what have I saved to
// watch?" instead of "how many minutes did I watch this month?" — the first is
// a question that leads to an action, the second is a report, and a report has
// its own screen (MENU_PERFIL, now opening TELA_PERFIL directly).
//
// It is not a screen: it is a layer over the content, and while it is
// visible it takes the D-pad. Same discipline as menu.h — no exit (it uses the
// caches of text.c/tex_cache.c) and no quer_sair (closing the panel never
// closes the app).
#ifndef NV_SALVOSPAINEL_H
#define NV_SALVOSPAINEL_H
#include <SDL2/SDL.h>

void spainel_abrir(void);
void spainel_fechar(void);
// 1 while the layer owns the D-pad. Drops to 0 at the instant of the choice,
// with the exit animation still running — and that is the signal for the
// content to respond to keys again, otherwise the D-pad is dead during the
// collapse (the same rule as menu_aberto).
int  spainel_aberto(void);
// 1 while there are still pixels to draw, including the exit.
int  spainel_visivel(void);
int  spainel_pode_opcoes_titulo(void); // foco numa linha de Salvos

void spainel_evento(const SDL_Event *e);
void spainel_atualizar(float dt, Uint32 agora);
void spainel_desenhar(Uint32 agora);

// What stays BEHIND the panel. Call it instead of drawing the background
// directly: with the whole panel on screen and `podeParar`, `fundo` is painted
// once into an FBO with the veil on top and the following frames only copy;
// a `rev` different from the last one redoes the copy. Otherwise, `fundo` is
// drawn directly. See the note in salvospainel.c.
void spainel_fundo(int podeParar, unsigned rev, void (*fundo)(void *), void *ctx);
// How many times the list has been built since startup (tests/salvospainel.sh).
int  spainel_n_reconstrucoes(void);
// How many times the still background has been painted into the FBO.
int  spainel_n_fundos(void);

// IMDb of the title the owner chose, or NULL. Consumed once. The one who
// resolves the id in the catalog and opens the detail is the router (app.c) —
// the panel knows neither detail.c nor discovery, exactly as perfil.c didn't.
const char *spainel_pediu_abrir(void);

#endif
