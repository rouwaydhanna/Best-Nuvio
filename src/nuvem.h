// Supabase transport, knowing nothing about the session.
//
// FACT read in the web app (js/data/remote/supabase/supabaseApi.js): ALL of the sync
// goes through a single shape — POST to /rest/v1/rpc/<function> with a JSON body and
// two headers, `apikey` and `Authorization`. There is no WebSocket or SDK: what the native
// side needs is POST with headers (rede.c already has it) and JSON (js.c reads,
// jsw.c writes). That's why this module fits in dozens of lines instead of
// requiring a library.
//
// The caller chooses the Bearer. This layer deliberately does NOT know the session's
// token: sessao.c is what decides between the anonymous key and the user's token,
// and that's where the rule "401 means renew and repeat" lives.
// Separating it this way avoids the obvious circular dependency (the session needs HTTP,
// HTTP would need the session).
#ifndef NV_NUVEM_H
#define NV_NUVEM_H

// Reads the configuration. The order is: compile-time values (-DNV_SUPABASE_URL and
// -DNV_SUPABASE_ANON_KEY, generated from local.properties by tools/env.sh) and, if
// it exists, `art/nuvem.txt` overriding — the file is for development,
// not for the package. Format: three lines, url / anon key / login base.
// Returns 1 when there is a url and key.
int nuvem_configurar(const char *dirArte);

int         nuvem_pronta(void);
const char *nuvem_url(void);
const char *nuvem_anon(void);
// Base of the web page the person opens on their phone to authorize the TV
// (TV_LOGIN_WEB_BASE_URL in the web). "" when not configured.
const char *nuvem_base_login(void);
// Client id of the APP on Trakt (not the person's). It comes compiled in, as in the
// web app; the user's token comes from the sync.
const char *nuvem_trakt_cliente(void);
// Key and name of the app on Simkl. Simkl uses no secret: both go in the
// QUERY of every request, and without them the response is an unexplained error.
const char *nuvem_simkl_cliente(void);
const char *nuvem_simkl_app(void);

// POST with explicit Bearer. Returns the body (free by the caller) or NULL
// when the request didn't even go out. `status` receives the HTTP code — 0 when
// there was no response. The error body COMES BACK: it's where PostgREST says which
// function doesn't exist, and that string is the only way to tell "old server"
// from "wrong parameter".
char *nuvem_post(const char *caminho, const char *corpoJson,
                 const char *bearer, int *status);

// Atalho para /rest/v1/rpc/<funcao>.
char *nuvem_rpc_com(const char *funcao, const char *corpoJson,
                    const char *bearer, int *status);

// GET on /rest/v1/<table>?<query>. MEASURED: not every surface has an RPC —
// `sync_pull_addons` DOES NOT EXIST on this server (PGRST202), and the addon list
// only comes out by reading the `addons` table directly, as the web app does on the happy path.
char *nuvem_tabela(const char *tabela, const char *consulta,
                   const char *bearer, int *status);

// Escapes a value to go into a URL query. Without this an id with "+" or
// "&" would silently break the filter and the read would return the whole table or
// nothing — neither looks like an error.
void nuvem_url_escapar(const char *valor, char *dst, unsigned tam);

// 1 when the error response indicates that the FUNCTION or the TABLE doesn't exist on this
// server (PGRST202/PGRST205). The web uses this to fall back to a legacy table;
// here it serves to say "this surface doesn't exist" instead of retrying
// forever.
int nuvem_erro_ausente(const char *corpoErro);

// Shared brake. A network failure takes down ALL surfaces together
// for a while: without it, a server that is down becomes twelve retry loops in
// parallel, each consuming the same CPU time that drawing needs.
void nuvem_falhou(void);
void nuvem_ok(void);
int  nuvem_freio_ativo(void);

#endif
