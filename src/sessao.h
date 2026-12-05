// The account: tokens on disk, TV login by code, renewal and sign-out.
//
// This is the module that swaps the owner's secret files (art/trakt.txt,
// art/addons.txt) for a real session. Until it exists, the .ipk
// cannot be distributed: it hands over the Trakt token and the debrid keys of
// whoever built it.
//
// FLOW, read from js/core/auth/qrLoginService.js. It is not the web's email and
// password login, and not by preference: busca.c's keyboard only has "a-z0-9",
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
#ifndef NV_SESSAO_H
#define NV_SESSAO_H

typedef enum {
  SES_DESLOGADO = 0,
  SES_PEDINDO,      // buscando codigo
  SES_AGUARDANDO,   // code on screen, waiting for the person to authorize
  SES_TROCANDO,     // autorizado, trocando pelo token
  SES_LOGADO,
  SES_ERRO
} SesEstado;

// Loads the stored session, if any. Call after dados_iniciar and
// nuvem_configurar.
void sessao_iniciar(void);

SesEstado   sessao_estado(void);
int         sessao_logada(void);          // 1 only with a USER session
const char *sessao_codigo(void);          // code to display; "" outside the flow
const char *sessao_url_login(void);       // URL a exibir
const char *sessao_erro(void);            // last failure, for the screen to show
const char *sessao_usuario(void);         // JWT `sub`; "" when logged out

// RAW ACCESS TOKEN, for whoever needs to authenticate with a server that is NOT
// the Nuvio Supabase. Today only the recommendations service (recomenda.c), which
// sends `Authorization: Bearer <this>` and asks Supabase itself whose
// it is — and that is why it needs the token and not the `sub`.
//
// Returns "" when there is no USER session: an anonymous session (see step 1
// of the flow above) has a token and no owner, and sending that token to another
// server would create a new "person" on every startup. The caller must never
// write the value to disk nor to a log.
const char *sessao_token(void);

// Starts the login flow on its own thread (the calls block). Idempotent
// while a flow is in progress.
void sessao_login_comecar(void);

// Performs one step of the flow. Call once per frame; doesn't block. This is where the
// poll is rescheduled — there is no hidden timer inside the module.
void sessao_passo(unsigned agoraMs);

void sessao_cancelar(void);

// Erases tokens from disk and memory. After this the app goes back to having no account
// at all — and that is what the user expects from "sign out".
void sessao_sair(void);

// RPC AUTHENTICATED as the user. Returns the body (freed by the caller) or NULL.
// On 401 it renews the token and repeats ONCE; if the renewal fails, the session drops
// to SES_DESLOGADO instead of staying in a limbo where the app seems logged in and
// nothing syncs. BLOCKS — call from a sync thread, never from the draw
// loop.
char *sessao_rpc(const char *funcao, const char *corpoJson, int *status);

// Mesma coisa para /functions/v1/<nome>.
char *sessao_funcao(const char *nome, const char *corpoJson, int *status);

// READ of a table as the user. It exists because not every surface has an RPC:
// the addons list only comes out of the `addons` table, and reading with the anonymous key
// returns 401 "permission denied for table addons" — RLS needs the token of
// whoever is asking to know which rows are theirs.
char *sessao_tabela(const char *tabela, const char *consulta, int *status);

#endif
