// Link Trakt on the TV itself, via Trakt's DEVICE CODE flow.
//
// WHY THIS EXISTS. MEASURED on the owner's account: Nuvio's credentials RPC
// (`sync_pull_provider_credentials`) returns tmdb, mdblist, animeskip, introdb
// and the debrids — and NO `trakt`. Since `art/trakt.txt` stopped shipping in the package
// (it was the credential of whoever built it), whoever installed would be left without Trakt, and it is
// from Trakt that "Continuar assistindo" comes. Waiting for the web app to write the row to the
// account would only solve it for those who already use the web app.
//
// The flow is Trakt's own, the same the web app uses:
//   POST https://api.trakt.tv/oauth/device/code  {client_id}
//     -> {device_code, user_code, verification_url, expires_in, interval}
//   POST /oauth/device/token  {code, client_id, client_secret}
//     -> 200 with the token; 400 not yet authorized; 409 already used;
//        410 expired; 418 denied; 429 slow down.
//
// IMPORTANT DIFFERENCE FROM THE ACCOUNT LOGIN SCREEN: Trakt's `user_code` is
// SHORT (8 characters) and the address is fixed. That can be read off the TV and typed
// on the phone — no QR needed, unlike the 32 hexadecimal digits of the
// account login.
#ifndef NV_TRAKT_AUTH_H
#define NV_TRAKT_AUTH_H

typedef enum {
  TRA_STOPPED = 0,
  TRA_REQUESTING,     // buscando o codigo
  TRA_WAITING,  // code on screen, waiting for the person to authorize
  TRA_ON,      // token obtido
  TRA_ERROR,
  TRA_INVALID     // token refused (401) and refresh impossible or denied
} TraState;

// Starts the flow on its own thread. Idempotent while one is in progress.
void trakt_auth_begin(void);

// One step. Call once per frame; doesn't block. This is where the poll is
// rescheduled — the interval comes from Trakt itself, and goes up when it sends 429.
void trakt_auth_step(unsigned nowMs);

TraState   trakt_auth_state(void);
const char *trakt_auth_code(void);    // user_code, para exibir
const char *trakt_auth_url(void);       // verification_url
const char *trakt_auth_error(void);

void trakt_auth_cancel(void);

// THE LINK IS PER PROFILE (trakt-p<N>.txt). The old trakt.txt, from before
// profiles, is profile 1's and only its: it becomes trakt-p1.txt on the first read and
// is never copied to another profile. See the note at the top of trakt_auth.c.
//
// Loads the token stored for the profile in effect (1 until someone says otherwise) and
// applies it in trakt.c. 1 when there was a token.
int  trakt_auth_load(void);
// The same, choosing the profile first. Call at startup, after
// data_start and profiles_load_active, with profiles_active().
int  trakt_auth_load_profile(int profile);
// PROFILE SWITCH: forgets the credential in use (trakt_forget — including the
// one that came from the account via sync) and loads the new profile's, or none. 0 when
// the profile is the same. Returns 1 when Trakt was or became on, that is,
// when the Trakt rows on screen belong to the wrong profile and the home must be
// rebuilt. A poll or renewal thread still in flight ends up
// writing to the file of the profile that requested it, never the new one.
int  trakt_auth_swap_profile(int profile);
int  trakt_auth_profile(void);

// Forgets the link of ALL profiles (called on leaving the account).
void trakt_auth_forget(void);

#endif
