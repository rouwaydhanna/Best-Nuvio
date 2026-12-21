// The account: tokens on disk, TV login by code, renewal and sign-out.
//
// This is the module that swaps the owner's secret files (art/trakt.txt,
// art/addons.txt) for a real session. Until it exists, the .ipk
// cannot be distributed: it hands over the Trakt token and the debrid keys of
// whoever built it.
//
// FLOW, read from js/core/auth/qrLoginService.js. It is not the web's email and
// password login, and not by preference: search.c's keyboard only has "a-z0-9",
// without uppercase, without "@" and without a dot. An email is not typeable in this app today.
//   1. ANONYMOUS session (POST /auth/v1/signup; if refused, /auth/v1/token?
//      grant_type=anonymous). Without it the server answers 401 to the next two
//      RPCs.
//   2. start_tv_login_session -> returns a CODE.
//   3. the person opens the URL on their phone and types the code.
//   4. poll_tv_login_session until authorized.
//   5. /functions/v1/tv-logins-exchange -> access_token + refresh_token.
//
// Step 1 is the most surprising: it looks like login starts from scratch, but the TV
// already needs to be authenticated as SOMEONE to request a code.
#ifndef NV_SESSION_H
#define NV_SESSION_H

typedef enum {
  SES_LOGGED_OUT = 0,
  SES_REQUESTING,      // buscando codigo
  SES_WAITING,   // code on screen, waiting for the person to authorize
  SES_SWAPPING,     // authorized, exchanging for the token
  SES_LOGGED,
  SES_ERROR
} SesState;

// Loads the stored session, if any. Call after data_start and
// cloud_configure.
void session_start(void);

SesState   session_state(void);
int         session_logged_in(void);          // 1 only with a USER session
const char *session_code(void);          // code to display; "" outside the flow
const char *session_url_login(void);       // URL a exibir
const char *session_error(void);            // last failure, for the screen to show
const char *session_user(void);         // JWT `sub`; "" when logged out

// RAW ACCESS TOKEN, for whoever needs to authenticate with a server that is NOT
// the Nuvio Supabase. Today only the recommendations service (recommend.c), which
// sends `Authorization: Bearer <this>` and asks Supabase itself whose
// it is — and that is why it needs the token and not the `sub`.
//
// Returns "" when there is no USER session: an anonymous session (see step 1
// of the flow above) has a token and no owner, and sending that token to another
// server would create a new "person" on every startup. The caller must never
// write the value to disk nor to a log.
const char *session_token(void);

// Starts the login flow on its own thread (the calls block). Idempotent
// while a flow is in progress.
void session_login_begin(void);

// Performs one step of the flow. Call once per frame; doesn't block. This is where the
// poll is rescheduled — there is no hidden timer inside the module.
void session_step(unsigned nowMs);

void session_cancel(void);

// Erases tokens from disk and memory. After this the app goes back to having no account
// at all — and that is what the user expects from "sign out".
void session_quit(void);

// RPC AUTHENTICATED as the user. Returns the body (freed by the caller) or NULL.
// On 401 it renews the token and repeats ONCE; if the renewal fails, the session drops
// to SES_LOGGED_OUT instead of staying in a limbo where the app seems logged in and
// nothing syncs. BLOCKS — call from a sync thread, never from the draw
// loop.
char *session_rpc(const char *func, const char *bodyJson, int *status);

// Same thing for /functions/v1/<name>.
char *session_func(const char *name_str, const char *bodyJson, int *status);

// READ of a table as the user. It exists because not every surface has an RPC:
// the addons list only comes out of the `addons` table, and reading with the anonymous key
// returns 401 "permission denied for table addons" — RLS needs the token of
// whoever is asking to know which rows are theirs.
char *session_table(const char *table, const char *query, int *status);

#endif
