// Link Simkl on the TV through the OAuth 2.0 Device Flow (AUTH V2).
// POST /oauth2/device returns a short code and a full URL for the QR; the TV
// polls POST /oauth2/token until approval. The access/refresh pair is kept in
// the profile's private file and the access token is renewed before it expires.
//
// WHAT CONSUMES THIS TODAY: the Library's "Lists" tab (src/listas.c), which reads
// the FIVE WATCH STATES of Simkl (/sync/all-items/<type>/<state>) with the
// token from here. Simkl has no named lists in its API — there is no
// equivalent of Trakt's /users/me/lists —, so "Simkl lists" means those five
// states, and the screen says so instead of pretending otherwise.
// Since issue #110 the token also feeds src/simkl.c: the "Continue watching"
// row (source "Simkl", or "Both" when linked) and the "+" with
// "Where + saves" set to "Simkl Plan to Watch".
// Linking here also still serves to GET THE CREDENTIAL TO THE ACCOUNT, and
// from there to the web app and the phone.
// The pending request still lives only in memory: restarting during
// authorization requires asking for a new code.
#ifndef NV_SIMKLAUTH_H
#define NV_SIMKLAUTH_H

typedef enum {
  SMK_PARADO = 0,
  SMK_PEDINDO,
  SMK_AGUARDANDO,
  SMK_LIGADO,
  SMK_ERRO
} SmkEstado;

void simklauth_comecar(void);
void simklauth_passo(unsigned agoraMs);

SmkEstado   simklauth_estado(void);
const char *simklauth_codigo(void);
const char *simklauth_url(void);
const char *simklauth_erro(void);

void simklauth_cancelar(void);
int  simklauth_carregar(void);    // reads the stored token; 1 when there was one
// Access token, or "" when there is no link. It exists since the Library
// started reading Simkl lists (src/listas.c) — until then nothing in this app
// consumed Simkl and the token only served to reach the account.
const char *simklauth_token(void);
// Forgets the link for ALL profiles (logout).
void simklauth_esquecer(void);
// PER PROFILE, like Trakt (simkl-p<N>.txt; the old simkl.txt becomes profile
// 1's). carregar_perfil picks the profile and reads it; trocar_perfil does the
// same only when the profile changed and returns 1 when Simkl was or became
// linked — the caller forgets simkl.c's caches and rebuilds the home.
int  simklauth_carregar_perfil(int perfil);
int  simklauth_trocar_perfil(int perfil);

#endif
