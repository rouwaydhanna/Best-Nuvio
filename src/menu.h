// Top navigation: profile on the left, expanding central destinations,
// settings and clock on the right.
//
// It is not a screen: it is a layer that appears ON TOP of the content and takes the
// D-pad while visible. For that reason the API departs from the screen pattern at two
// points, on purpose:
//   - there is no menu_encerrar: text and icons use the caches of text.c and gfx.c;
//     the module owns no independent allocations.
//   - there is no menu_quer_sair: closing the menu never closes the app. Back here
//     returns focus to the content, and who decides to quit remains the home.
//
// On Home, UP on the hero enters the bar; LEFT/RIGHT walk through the
// destinations and the avatar, OK chooses and DOWN returns focus to the content.
#ifndef NV_MENU_H
#define NV_MENU_H
#include <SDL2/SDL.h>

// Stable destination IDs. Settings has its own icon on the right; the avatar
// opens the profile list. Legacy IDs remain for internal calls.
typedef enum {
  MENU_INICIO,
  MENU_EXPLORAR,
  MENU_GUIA,
  MENU_BUSCAR,
  MENU_BIBLIOTECA,
  // Agenda comes after Biblioteca in the visible bar.
  MENU_AGENDA,
  MENU_PERFIL,
  MENU_AJUSTES,
  MENU_DESCUBRIR,
  MENU_N
} MenuDestino;

// Resets destination and animation. Only needed if the app reinitializes the UI.
int  menu_iniciar(void);

// Expands the bar and hands focus to it. Calling it when already open does nothing.
void menu_abrir(void);
// Closes without choosing: the highlight goes back to the current destination.
void menu_fechar(void);

// 1 while the bar owns the D-pad. Becomes 0 the instant of the choice, still with
// the collapse animation in progress.
int  menu_aberto(void);
// Os destinos compactos permanecem visiveis nas telas principais.
int  menu_visivel(void);

// Destination in effect (a MenuDestino). menu_definir_destino exists for the app
// to impose the initial state or react to a navigation that did not come from the bar.
int  menu_destino(void);
void menu_definir_destino(int destino);
// 1 only once, in the frame in which the user chose a DIFFERENT destination from
// the one in effect. Consumes the flag: whoever reads it, handles it. Without this the app would have to
// store the previous destination just to find out it changed.
int  menu_mudou_destino(void);
// Selecionar outro perfil no menu devolve slot+1 (zero = nenhum pedido).
int  menu_pediu_trocar_perfil(void);
int  menu_pediu_gerenciar_perfis(void);

const char *menu_rotulo(int destino);

void menu_evento(const SDL_Event *e);
void menu_atualizar(float dt, Uint32 agora);
// Draw last: the bar floats over the content.
void menu_desenhar(Uint32 agora);

#endif
