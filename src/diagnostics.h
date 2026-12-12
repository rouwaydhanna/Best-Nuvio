// On-demand diagnostic and optimization, run on the TV.
#ifndef NV_DIAGNOSTICS_H
#define NV_DIAGNOSTICS_H
#include <SDL2/SDL.h>

typedef enum {
  DIAG_QUALITY = 0,
  DIAG_PERF = 1
} DiagnosticsMode;

void diagnostics_start(void);
// Asks that the NEXT diagnostics_start open straight on the speed test,
// without a presentation or goal; the result's Back leaves the screen. Call it
// before switching to SCREEN_DIAGNOSTICS (the Settings shortcut, in app.c).
void diagnostics_open_speed(void);
void diagnostics_recover_checkpoint(void);
void diagnostics_event(const SDL_Event *e);
void diagnostics_update(float dt, Uint32 now);
void diagnostics_draw(Uint32 now);
void diagnostics_intro_first_turn(void);
int  diagnostics_intro_is_open(void);
// Removes the global presentation from this session (whoever already heard
// about the diagnostic, the 1.4.2 card). markView=1 also saves it as seen:
// the screen opens straight on the goal choice, without the "Antes de comecar"
// (Before starting).
void diagnostics_intro_dismiss(int markView);
void diagnostics_intro_event(const SDL_Event *e);
void diagnostics_intro_update(float dt, Uint32 now);
void diagnostics_intro_draw(Uint32 now);
int  diagnostics_wants_quit(void);
void diagnostics_end(void);

#endif
