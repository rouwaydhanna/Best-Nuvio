// CRASH REPORT (Roro, 08/12/2026: "find the root cause ... what about logs?").
//
// falha_instalar: a handler for SIGSEGV/SIGBUS/SIGILL/SIGFPE/SIGABRT that
// writes falha.txt in the data folder with the signal, the faulting address,
// the thread, the registers and the code addresses found on the stack, each
// as "file offset in its mapping" (only open/read/write inside the handler).
// Then the signal is raised again with its default action.
//
// falha_iniciar (after avisos_iniciar): if the previous session ended without
// saying goodbye, a full-screen card shows that report symbolized from the
// binary's own symbol table (function+offset), or "no signal: the system closed
// the app" when there was none, plus the last lines of the previous session's
// log (/tmp/nuvio-anterior.log). A photo of it is enough to find the cause.
#ifndef NV_FALHA_H
#define NV_FALHA_H
#include <SDL.h>
void falha_instalar(void);
// On screen or in the background (window events), recorded with a SIGTERM.
void falha_visivel(int v);
void falha_iniciar(int sessaoAnteriorMorreu);
int  falha_aberta(void);
int  falha_evento(const SDL_Event *e);   // 1 = taken
void falha_desenhar(Uint32 agora);
#endif
