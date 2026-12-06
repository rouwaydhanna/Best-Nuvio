// AUDIO and SUBTITLE panels opened by the player's respective icons.
// Subtitles groups tracks by language and offers style on a separate page.
//
// In the selector, embedded tracks stay together under "Embutidas" (Embedded); addon subtitles
// are grouped by language, with the preferences before the others.
#ifndef NV_FAIXAS_H
#define NV_FAIXAS_H
#include <SDL2/SDL.h>

// Resets what belongs to the SESSION and not to the device — today, which external
// subtitle is in effect. Called by the player when a new playback starts.
void faixas_reiniciar(void);

void faixas_abrir(void);
// 0 = audio, 1 = legenda.
void faixas_abrir_em(int col);
int  faixas_aberta(void);
void faixas_evento(const SDL_Event *e);
void faixas_atualizar(float dt, Uint32 agora);
void faixas_desenhar(Uint32 agora);
// While the embedded extraction warms up, the native pipeline stays visible.
int faixas_legenda_embutida_na_tv(void);

// SUBTITLE TIMING CARD: CH +/- shift the subtitle on screen during playback
// (see faixas.c). The event hook returns 1 when it used the key.
int  faixas_tempo_evento(const SDL_Event *e);
int  faixas_tempo_aberto(void);
void faixas_tempo_desenhar(Uint32 agora);
#endif
