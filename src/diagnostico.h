// On-demand diagnostic and optimization, run on the TV.
#ifndef NV_DIAGNOSTICO_H
#define NV_DIAGNOSTICO_H
#include <SDL2/SDL.h>

typedef enum {
  DIAG_QUALIDADE = 0,
  DIAG_DESEMPENHO = 1
} DiagnosticoModo;

void diagnostico_iniciar(void);
// Asks that the NEXT diagnostico_iniciar open straight on the speed test,
// without a presentation or goal; the result's Back leaves the screen. Call it
// before switching to TELA_DIAGNOSTICO (the Settings shortcut, in app.c).
void diagnostico_abrir_velocidade(void);
void diagnostico_recuperar_checkpoint(void);
void diagnostico_evento(const SDL_Event *e);
void diagnostico_atualizar(float dt, Uint32 agora);
void diagnostico_desenhar(Uint32 agora);
void diagnostico_intro_primeira_vez(void);
int  diagnostico_intro_aberto(void);
// Removes the global presentation from this session (whoever already heard
// about the diagnostic, the 1.4.2 card). marcarVista=1 also saves it as seen:
// the screen opens straight on the goal choice, without the "Antes de comecar"
// (Before starting).
void diagnostico_intro_dispensar(int marcarVista);
void diagnostico_intro_evento(const SDL_Event *e);
void diagnostico_intro_atualizar(float dt, Uint32 agora);
void diagnostico_intro_desenhar(Uint32 agora);
int  diagnostico_quer_sair(void);
void diagnostico_encerrar(void);

#endif
