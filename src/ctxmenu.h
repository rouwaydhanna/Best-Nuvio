// CONTEXT MENU of the poster, opened by HOLDING OK on a home card.
//
// It is the web app's `posterHoldMenu`, and the options are its own, measured in the 1.0.4
// bundle (getPosterHoldMenuOptions): "Ver detalhes", "Adicionar/Remover da
// biblioteca" and, only on movies and series, "Marcar como assistido/nao assistido".
// The labels are the app's own pt-BR ones.
//
// It exists because the two library actions only had a path INSIDE the title
// screen: to mark a movie as watched you had to open the detail, wait for
// the network and go down to the button. Holding OK on the poster it is two taps.
#ifndef NV_CTXMENU_H
#define NV_CTXMENU_H
#include <SDL2/SDL.h>
#include "catalogo.h"

// `indice` is the position in the global catalog.
// The long-press integration lives in home.c: it measures NV_HOLD_MS on KEYUP and
// calls ctx_abrir only when the threshold was reached. This module does not measure the
// key nor open on KEYDOWN; that way a short tap still opens the detail and
// the modal only receives D-pad focus after it is visible.
void ctx_abrir(int indice);
// Call right before ctx_abrir when the card is in the "Resume now" row: the menu
// then offers "Start from beginning" and "Dismiss from Resume".
void ctx_marcar_retomada(void);
// Catalog index whose "Start from beginning" was chosen, or -1. Consumed once.
int  ctx_pediu_do_inicio(void);
int  ctx_aberto(void);
// Discards the menu and any pending OK when the owner switches profile.
void ctx_fechar(void);
void ctx_evento(const SDL_Event *e);
void ctx_atualizar(float dt, Uint32 agora);
void ctx_desenhar(Uint32 agora);
// Index of the title whose detail the owner asked for, or -1. Consumed once.
int  ctx_pediu_detalhes(void);

// THE SAME MENU, opened by the Saved panel (salvospainel.c). The long press
// there is also measured by whoever knows the row, with the same NV_HOLD_MS, and the
// panel calls this at the threshold. `titulo` is COPIED: the panel's row may have no
// index in the catalog (it came only from the local list). Options: "Mais informações",
// "Remover dos Salvos" (the same OP_LISTA as the poster: local list + Trakt or
// Simkl + mirror) and, when possible, "Marcar como assistido".
void ctx_abrir_salvo(const CatItem *titulo);
// 1 while the open menu is the panel's: app.c draws it OVER the panel and
// hands it the keys that would reach the panel.
int  ctx_do_painel(void);
// IMDb of the "Mais informações" requested in panel mode, or NULL. Consumed once.
const char *ctx_pediu_detalhes_imdb(void);
// Horizontal center of the long-press indicator; negative = screen center.
void ctx_centro_dica(float cx);
#endif
