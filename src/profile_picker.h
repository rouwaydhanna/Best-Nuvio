// Profile choice at startup and profile entry from Settings.
//
// WHEN IT APPEARS is written in profiles_needs_choose() (profiles.h), which is
// where the rule can be tested. In one line: once per session, only when
// there is more than one profile (or only one, locked by PIN), and never for someone with
// no account. It used not to appear at every startup; it appeared once per INSTALLATION, and
// on a living-room TV that makes the app silently inherit the profile of whoever turned off the
// device yesterday.
//
// IT DOES NOT DELAY STARTUP. The home was already built from the cache inside
// app_start (the "catalog from cache on screen" milestone, 844 ms measured on the TV) before
// this screen exists, and app.c keeps calling home_update behind it
// — when the person chooses, the home is already ready. The profile list also
// comes from a disk cache, so the screen draws on the first frame instead of
// waiting for the network.
//
// The PIN is verified ON THE SERVER (verify_profile_pin). Keeping the PIN here
// to compare locally would be keeping the secret on the device — and a locked profile
// exists precisely so the device can't open it by itself. The typed PIN
// goes to no log, and must never start to.
#ifndef NV_PROFILE_PICKER_H
#define NV_PROFILE_PICKER_H
#include <SDL2/SDL.h>
#include "profiles.h"

void profile_picker_start(void);
// Entry via Settings: uses the same screen, without dismissing accounts with one profile.
void profile_picker_start_manage(void);
// Voluntary entry via the menu avatar: doesn't close by itself with one profile.
void profile_picker_start_swap(void);
// Directly opens the profile chosen in the compact menu; asks for a PIN if there is one.
void profile_picker_start_swap_to(int slot);
int  profile_picker_mode_manage(void);
void profile_picker_event(const SDL_Event *e);
void profile_picker_update(float dt, Uint32 now);
void profile_picker_draw(Uint32 now);
int  profile_picker_done(void);
// Going back keeping the already saved profile ends this session's question. The
// rule of being able to dismiss remains in profiles_can_dismiss(); this helper
// merely publishes the same conclusion that an explicit choice publishes.
void profile_picker_resume_active(void);
int  profile_picker_wants_quit(void);
int  profile_picker_asked_repeat(void);

#ifdef NV_PROFILE_PICKER_TEST
typedef struct {
  float focus[ACCOUNT_PROFILE_MAX + 1];
  float pin;
  int info_add;
  int options_profile;
} ProfileSelTestState;
void profile_picker_test_state(ProfileSelTestState *state);
#endif

#endif
