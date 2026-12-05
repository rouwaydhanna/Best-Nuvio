// Profile choice at startup and profile entry from Settings.
//
// WHEN IT APPEARS is written in perfis_precisa_escolher() (perfis.h), which is
// where the rule can be tested. In one line: once per session, only when
// there is more than one profile (or only one, locked by PIN), and never for someone with
// no account. It used not to appear at every startup; it appeared once per INSTALLATION, and
// on a living-room TV that makes the app silently inherit the profile of whoever turned off the
// device yesterday.
//
// IT DOES NOT DELAY STARTUP. The home was already built from the cache inside
// app_iniciar (the "catalog from cache on screen" milestone, 844 ms measured on the TV) before
// this screen exists, and app.c keeps calling home_atualizar behind it
// — when the person chooses, the home is already ready. The profile list also
// comes from a disk cache, so the screen draws on the first frame instead of
// waiting for the network.
//
// The PIN is verified ON THE SERVER (verify_profile_pin). Keeping the PIN here
// to compare locally would be keeping the secret on the device — and a locked profile
// exists precisely so the device can't open it by itself. The typed PIN
// goes to no log, and must never start to.
#ifndef NV_PERFILSEL_H
#define NV_PERFILSEL_H
#include <SDL2/SDL.h>
#include "perfis.h"

void perfilsel_iniciar(void);
// Entry via Settings: uses the same screen, without dismissing accounts with one profile.
void perfilsel_iniciar_gerenciar(void);
// Voluntary entry via the menu avatar: doesn't close by itself with one profile.
void perfilsel_iniciar_trocar(void);
// Directly opens the profile chosen in the compact menu; asks for a PIN if there is one.
void perfilsel_iniciar_trocar_para(int slot);
int  perfilsel_modo_gerenciar(void);
void perfilsel_evento(const SDL_Event *e);
void perfilsel_atualizar(float dt, Uint32 agora);
void perfilsel_desenhar(Uint32 agora);
int  perfilsel_concluido(void);
// Going back keeping the already saved profile ends this session's question. The
// rule of being able to dismiss remains in perfis_pode_dispensar(); this helper
// merely publishes the same conclusion that an explicit choice publishes.
void perfilsel_continuar_ativo(void);
int  perfilsel_quer_sair(void);
int  perfilsel_pediu_repetir(void);

#ifdef NV_PERFILSEL_TEST
typedef struct {
  float foco[CONTA_PERFIL_MAX + 1];
  float pin;
  int info_adicionar;
  int opcoes_perfil;
} PerfilSelTesteEstado;
void perfilsel_teste_estado(PerfilSelTesteEstado *estado);
#endif

#endif
