// CONSENT CARD FOR AUTOMATIC LOG SENDING (Tizen).
//
// The owner (20/09/2026): "we have to get all the logs to fix Samsung".
// The app never sends a log without the person knowing (avisos.h): here they are
// asked ONCE, on the first opening of this version, and the answer becomes the
// setting "Enviar registros sozinho" (About), which they can change later. OK =
// yes, Back = not now. It only exists on the Tizen target: that is where data is missing.
#ifndef NV_TELEMETRIA_H
#define NV_TELEMETRIA_H
#include <SDL2/SDL.h>

void telemetria_primeira_vez(void);
int  telemetria_aberto(void);
void telemetria_evento(const SDL_Event *e);
void telemetria_atualizar(float dt, Uint32 agora);
void telemetria_desenhar(Uint32 agora);

#endif
