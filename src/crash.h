// CRASH REPORT (Roro, 08/12/2026: "find the root cause ... what about logs?").
//
// crash_install: a handler for SIGSEGV/SIGBUS/SIGILL/SIGFPE/SIGABRT that
// writes falha.txt in the data folder with the signal, the faulting address,
// the thread, the registers and the code addresses found on the stack, each
// as "file offset in its mapping" (only open/read/write inside the handler).
// Then the signal is raised again with its default action.
//
// crash_start (after notices_start): if the previous session left such a report, a
// full-screen card shows it symbolized from the binary's own symbol table
// (function+offset), plus the last lines of that session's log
// (/tmp/nuvio-anterior.log). A photo of it is enough to find the cause.
//
// NO REPORT, NO CARD. A session that just stopped was ended by the TV: Back held
// down, the app list, an update, the power button. Until 2.22.0 that got the card
// too, and Roro saw a "crash" after closing the app. What is known about such an
// end goes to the log only.
#ifndef NV_CRASH_H
#define NV_CRASH_H
#include <SDL.h>
void crash_install(void);
// On screen or in the background (window events), recorded with a SIGTERM.
void crash_visible(int v);
void crash_start(int sessionPrevDied);
// 1 = the previous session left a crash report (ask before crash_start, which takes it).
// Always 1 where crashes can't be told apart (Tizen, Mac).
int  crash_reported(void);
int  crash_is_open(void);
int  crash_event(const SDL_Event *e);   // 1 = taken
void crash_draw(Uint32 now);
#endif
