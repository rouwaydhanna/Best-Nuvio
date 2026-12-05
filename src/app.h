// Screen router.
//
// Until now main.c decided alone between home and detail, with an if. With
// menu, search, library, settings and player, that if would become a tangle
// where each screen needs to know about the others. Here the rule lives in one
// place: there is a CURRENT screen, a return STACK, and each screen just says
// "I want out" or "open this title".
#ifndef NV_APP_H
#define NV_APP_H
#include <SDL2/SDL.h>

// TELA_LOGIN and TELA_ESCOLHA_PERFIL are the exception to the priority order:
// when either of them is active NOTHING else draws or receives keys. Without an
// account there is no user catalog, no addons and no progress — letting the home
// show up behind would be showing the package's sample content as if it were
// theirs.
//
// TELA_ESCOLHA_PERFIL is the ACCOUNT's profile choice; TELA_PERFIL, which
// already existed, is the Trakt statistics screen. Similar names, different
// things.
typedef enum {
  TELA_LOGIN, TELA_ESCOLHA_PERFIL,
  TELA_HOME, TELA_EXPLORAR, TELA_GUIA, TELA_BUSCA, TELA_BIBLIOTECA, TELA_PERFIL, TELA_AJUSTES, TELA_DIAGNOSTICO,
  TELA_PLAYER, TELA_SOCIAL, TELA_ADDONS, TELA_AGENDA, TELA_DESCOBRIR
} Tela;

int  app_iniciar(const char *dirArte);
void app_evento(const SDL_Event *e);
void app_atualizar(float dt, Uint32 agora);
void app_desenhar(Uint32 agora);
int  app_quer_sair(void);
void app_encerrar(void);

// Test door: opens the title (imdb) as if it came from a recommendation.
void app_abrir_titulo(const char *imdb);
#endif
