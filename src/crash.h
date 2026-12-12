// CRASH REPORT (Roro, 08/12/2026: "find the root cause ... what about logs?").
//
// crash_install: a handler for SIGSEGV/SIGBUS/SIGILL/SIGFPE/SIGABRT that
// writes falha.txt in the data folder with the signal, the faulting address,
// the thread, the registers and the code addresses found on the stack, each
// as "file offset in its mapping" (only open/read/write inside the handler).
// Then the signal is raised again with its default action.
//
// crash_start (after notices_start): if the previous session ended without
// saying goodbye, a full-screen card shows that report symbolized from the
// binary's own symbol table (function+offset), or "no signal: the system closed
// the app" when there was none, plus the last lines of the previous session's
// log (/tmp/nuvio-anterior.log). A photo of it is enough to find the cause.
#ifndef NV_CRASH_H
#define NV_CRASH_H
#include <SDL.h>
void crash_install(void);
// On screen or in the background (window events), recorded with a SIGTERM.
void crash_visible(int v);
void crash_start(int sessionPrevDied);
int  crash_is_open(void);
int  crash_event(const SDL_Event *e);   // 1 = taken
void crash_draw(Uint32 now);
#endif
