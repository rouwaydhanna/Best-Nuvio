// RECOMMEND A TITLE TO A FRIEND — the client side.
//
// WHY IT EXISTS AND WHY AGAINST OUR OWN SERVER: Nuvio's Supabase has nothing
// social (measured on 15/09/2026 in PostgREST's OpenAPI index: 13 tables, 52
// RPCs, none for friends, recommendations or notices) and this repository is an
// unofficial fork — creating a table there is not a decision for us. The service
// lives in servidor/recomendacoes/ and touches nothing of Nuvio's. See
// PLANO-SOCIAL-RECOMENDACOES.md.
//
// THE DISCIPLINE IS THAT OF atualizacao.c: a thread of its own for the network,
// all state behind a mutex, and the drawing loop only READS. No function here
// blocks, with one annotated exception (recomenda_enviar only QUEUES).
//
// WITHOUT A COMPILED URL THE WHOLE MODULE DOESN'T EXIST. recomenda_ativo()
// returns 0, no function opens a connection, and whoever draws hides the tab and
// the menu item. The owner publishes builds without NUVIO_REC_URL in
// local.properties, and a button that only gives an error is worse than no
// button.
//
// REALTIME HERE IS POLLING. This app only has HTTP (rede.c loads the device's
// libcurl via dlopen; there is no WebSocket nor SSE, and on Tizen the same code
// runs in WebAssembly). Polling is every 60 s with the app open, and the common
// case costs a 304 with no body because the client returns the ETag it received.
#ifndef NV_RECOMENDA_H
#define NV_RECOMENDA_H

#include "catalogo.h"
#include "gfx.h"
#include "badges.h"
#include <SDL2/SDL.h>
#include <stddef.h>

// Cap on the stored list. 60 x ~900 bytes = ~54 KB static, for the same reason
// as SALVOS_MAX: this list is walked per frame with the panel open, and the
// Tizen target has already hit WebAssembly's memory ceiling (TIZEN-MEMORIA.md).
// Sixty recommendations are more than any real person receives before the
// server's 90-day retention erases the old ones.
#define REC_MAX           60
#define REC_CONTATOS_MAX  40
// Cap on the suggestions list — the SAME SUG_MAX as the server, which already
// cuts at 20. This number here is not the rule, it is the guarantee that a
// response larger than agreed doesn't write outside the vector.
#define REC_SUGESTOES_MAX 20
// Quantos modelos prontos existem. Texto livre (modelo -1) e etapa posterior.
#define REC_MODELOS        6

typedef struct {
  long long id;        // id on the server; it is also the cursor
  long long criado;    // epoch em segundos
  char de[96];         // "trakt:<slug>" | "nuvio:<sub>"
  char deNome[64];     // display name of whoever sent it
  // PROFILE PICTURE OF THE SENDER. Empty is a NORMAL state, not a failure: the
  // Nuvio account does not expose a photo in identity verification (see idNuvio
  // on the server) and whoever signed in by code usually lands in this case.
  // Empty draws the initial on a colored disc, as perfilsel.c already does for
  // profiles without a photo.
  //
  // 256 AND NOT 512 like `poster`: that is 60 stored rows, and every byte here
  // costs 60 times in the module's static memory (the REC_MAX note explains
  // why that matters on the Tizen target). The Trakt avatar is a URL on
  // walter.trakt.tv or Gravatar — both families fit well below that.
  char deAvatar[256];
  char imdb[24];
  char tipo[8];        // "movie" | "series"
  char titulo[160];
  char poster[512];
  char ano[16];
  int  modelo;         // indice do template; -1 = texto livre
  char texto[72];      // only when modelo == -1
  // IMDb RATING IN HUNDREDTHS (83 = 8.3), the SAME unit as the `nota` of
  // CatItem — there it comes from `imdbRating * 10` (descoberta.c) and is drawn
  // as `nota/10 , nota%10`. 0 = unknown, and the badge disappears.
  //
  // IT TRAVELS WITH THE RECOMMENDATION, and is not looked up in the recipient's
  // catalog: the recommended title may not be in their catalog, which is
  // precisely the case a recommendation exists to cover.
  int  nota;
  int  visto;          // 0 = still counts toward the badge
} RecItem;

typedef struct {
  char id[96];
  char nome[64];
  char avatar[256];    // vazio = desenhar a inicial; ver RecItem.deAvatar
  char origem[8];      // "trakt" | "nuvio"
} RecContato;

// PEOPLE THE USER MAY KNOW, and how the service reached them.
//
// THE TWO SOURCES AND WHAT THEY DO NOT NEED. Neither of them sends any new data
// out of the TV:
//   "trakt" — whoever they already follow on Trakt who also uses the service.
//             The list of slugs sent in the request is the SAME one that
//             /v1/contatos/trakt already received; Trakt itself publishes it.
//   "amigo" — reachable through a contact they already have. It is a JOIN on
//             the server over the contacts table; the client sends nothing and
//             does not receive anyone's friend list — only the NAME of an
//             intermediary.
//
// IN BOTH, ONLY THOSE WHO AGREED TO APPEAR SHOW UP. The consent screen promises
// this in so many words, and an exception here would turn that sentence into a
// lie.
typedef struct {
  char id[96];
  char nome[64];
  char avatar[256];
  char origem[8];      // "trakt" | "amigo"
  char viaNome[64];    // name of the mutual contact; only for "amigo"
} RecSugestao;

// 0 when the package was built WITHOUT NUVIO_REC_URL. In that case nothing else
// here does anything, and whoever draws should hide the entire surface.
int  recomenda_ativo(void);

// Reads cursor and cache from disk. Call ONCE at startup, after
// dados_iniciar. Does not open a connection.
void recomenda_iniciar(void);

// Turns the polling on. The FIRST call creates the thread and runs an immediate
// cycle; the following ones DO NOTHING.
//
// It is idempotent because its caller is the `homePronta` block of app.c, which
// runs ONCE PER FRAME — the same position as atualizacao_verificar(), and for
// the same reason. Without this guarantee the 60 s polling would become one
// every 200 ms, which is the thread's loop step. To request a cycle out of
// schedule, use recomenda_pedir_agora.
void recomenda_verificar(void);

// Requests a cycle NOW, even with the thread already running: when opening the
// Social tab (so as not to show a stale list) and when entering the screen to
// pick the friend. Does not block — it only wakes the thread, which responds
// within 200 ms.
void recomenda_pedir_agora(void);

// How many recommendations are still unseen — the badge number.
int  recomenda_n_novas(void);

int  recomenda_n(void);
// Copy of row `i` (newest first) into `saida`. 1 when it copied.
//
// A COPY AND NOT A POINTER ON PURPOSE: the list lives behind a mutex that the
// network thread rewrites, and returning a pointer into it would hand the
// drawing code memory that changes underneath it — the same defect that brought
// down salvospainel.c when it pointed into the CatItem.
int  recomenda_item(int i, RecItem *saida);

// Marks ALL as seen: clears the badge immediately, saves, and queues the notice
// to the server so the other devices agree. Call when the Social tab opens.
void recomenda_marcar_vistas(void);

// Queues a send; the network thread dispatches it. 1 when it entered the queue
// (there is room and the data is sufficient), 0 when not even that. The real
// result comes out of recomenda_envio_estado().
int  recomenda_enviar(const CatItem *ci, const char *paraId, int modelo,
                      const char *texto);

enum { REC_ENVIO_NADA = 0, REC_ENVIO_INDO, REC_ENVIO_OK, REC_ENVIO_FALHA };
int  recomenda_envio_estado(void);
void recomenda_envio_limpar(void);

// Copia ate `max` contatos. Devolve quantos copiou.
int  recomenda_contatos(RecContato *saida, int max);

// --- APPEARING TO OTHER PEOPLE ----------------------------------------------
//
// THE DEFAULT IS NO, AND THE DEFAULT IS NOT "NO": there are THREE states, and
// the difference between the first two is the whole screen. "Not asked" is what
// makes the Social tab open with the question; "no" is an answer the person
// gave and that is not asked again. A two-valued flag would confuse "they
// refused" with "they have not seen it yet", and the second reading authorizes
// asking every time — which is how a consent becomes an obstacle to be clicked
// through without reading.
//
// THE EFFECT ON THE SERVER IS ONE ONLY: whether the person may APPEAR in other
// people's suggestion list. It does not govern receiving recommendations, does
// not govern the pairing code and does not govern the contacts they already
// have. Refusing takes nothing away from them — and that is why the screen can
// say so without qualification.
enum { REC_APARECER_NAO_PERGUNTADO = 0, REC_APARECER_NAO, REC_APARECER_SIM };
int  recomenda_aparecer(void);

// Saves the answer on the device RIGHT AWAY and queues the notice to the
// server. Saves first on purpose: the question must not come back on the next
// launch just because the network was down, and a "yes" that did not reach the
// server is a person who did not appear — which is the safe side of the error.
void recomenda_responder_aparecer(int sim);

// --- SUGESTOES ---------------------------------------------------------------
int  recomenda_n_sugestoes(void);
// Copy of suggestion `i`. 1 when it copied. A COPY and not a pointer, for the
// same reason as recomenda_item.
int  recomenda_sugestao(int i, RecSugestao *saida);

// Queues `POST /v1/contatos/sugerido`: becomes a contact in both directions.
// Removes it from the local list immediately (the response arrives on the next
// cycle) and returns 1 when it entered the queue. The server RECOMPUTES the
// suggestions before linking — an id that is not among them comes back 403, so
// this route is not "link me to anyone".
int  recomenda_adicionar_sugerido(const char *id);

// READY-MADE origin phrase of a suggestion ("Segue no Trakt", "Amigo de
// Gustavo"). Never NULL. It lives here, and not in the drawing code, because
// the rule for "origem amigo without viaNome" must have ONE answer.
void rec_sugestao_origem(char *dst, size_t tam, const RecSugestao *s);

// --- WHO AM I, AND HOW A FRIEND FINDS ME ------------------------------------
//
// THE PAIRING CODE IS THE ONLY DOOR FOR THOSE WHO DO NOT USE TRAKT, and it did
// not exist in the client: `POST /v1/eu` has always returned `{id, nome,
// codigo}` and the client read only the `id`. Without the code at hand, the
// "add friend" screen has nothing to dictate over the phone and the service is
// stuck with the Trakt follows who ALREADY installed the app — which on
// 15/09/2026 were zero.
//
// It also goes to disk (`recomendacoes-eu.txt`), for the same reason the list
// of recommendations does: the screen opens on the first frame, before the
// network thread has talked to the server, and "your code: ......" blinking
// for 2 s reads as a defect.
const char *recomenda_meu_codigo(void);

// Queues `POST /v1/contatos` with a friend's code (6 chars a-z0-9; anything
// else is discarded here, not on the server). 1 when it entered the queue. The
// result comes out of recomenda_vinculo_estado().
int  recomenda_vincular(const char *codigo);
enum { REC_VINC_NADA = 0, REC_VINC_INDO, REC_VINC_OK,
       REC_VINC_NAO_ACHOU,     // 404: ninguem tem esse codigo
       REC_VINC_EU_MESMO,      // 400: it is my own
       REC_VINC_FALHA };
int  recomenda_vinculo_estado(void);
// Name of whoever just became a contact. "" outside the REC_VINC_OK state.
const char *recomenda_vinculo_nome(void);
void recomenda_vinculo_limpar(void);

// Redoes the scan of the Trakt follows (`POST /v1/contatos/trakt`) outside
// startup. It already runs by itself in the first cycle; this is the "search
// now" for when a friend installed the app later. 1 when it queued.
int  recomenda_procurar_trakt(void);
enum { REC_TRAKT_NADA = 0, REC_TRAKT_INDO, REC_TRAKT_PRONTO,
       REC_TRAKT_SEM_CONTA };   // there is no Trakt linked on this device
int  recomenda_trakt_estado(void);
// How many became contacts in the last scan. Only makes sense in
// REC_TRAKT_PRONTO.
int  recomenda_trakt_achados(void);
void recomenda_trakt_limpar(void);

// Queues `POST /v1/contatos/remover`. Deletes the link IN BOTH DIRECTIONS and
// also the unread recommendations the person sent — it is this service's
// "block". 1 when it entered the queue.
int  recomenda_remover_contato(const char *id);

// Phrase of model `i` in Portuguese (the i18n key). NULL out of range.
const char *recomenda_modelo(int i);

// READY-MADE phrase of a recommendation: the translated model, or the free text
// as it came. Never NULL. Shared with whoever draws the Social tab, so the two
// surfaces never diverge on the rule "modelo -1 = free text".
const char *rec_frase(const RecItem *r);

// "há 2 h" — the WHOLE phrase goes through i18n as a format, not assembled
// from pieces (same rule as the "Salvo há 2 horas" of salvospainel.c).
void rec_quando_texto(char *dst, size_t tam, long long quandoS);

// --- THE ROW'S THREE MARKS, shared with whoever draws ------------------------
//
// THEY LIVE HERE, and not in salvospainel.c, because the SAME three appear on
// two surfaces: the Social tab row and the card that opens with the app.
// Duplicating the drawing would make the two diverge at the first fix — which
// is what happened to the model phrase before rec_frase existed.

// Avatar disc in `a`: the photo when there is a URL, otherwise the INITIAL of
// the name over a color derived from the id. Same recipe as perfilsel.c (dark
// socket, color on top, photo or letter), without the GIF part — the Trakt
// photo does not animate.
void rec_avatar(GfxRect a, const char *url, const char *nome, const char *id,
                float alfa);

// Single height of the two badges, and the gap between them. They live here
// because whoever draws the row needs them to center the text beside them.
// SINCE 21/09/2026 THEY ARE THOSE OF THE SINGLE TABLE (badges.h): 28 px, not
// 30 — the IMDb badge of the home, the Continue card, the Social tab and the
// detail view became the SAME drawing (badge_imdb), and the measurements live
// there.
#define REC_SELO_H    BADGE_H
#define REC_SELO_GAP  BADGE_GAP
// Width of the yellow IMDb mark and the gap up to the number. Also in the
// header because whoever anchors the badge from the RIGHT (the Continue
// watching card, issue #87) needs the total width before drawing.
#define REC_IMDB_W    BADGE_IMDB_W
#define REC_IMDB_GAP  BADGE_IMDB_GAP

// Type badge ("Filme" / "Série") at `x,y`. Returns the drawn width. `escuro`
// inverts the colors for the light focus background.
float rec_selo_tipo(float x, float y, const char *tipo, int escuro, float alfa);

// IMDb badge with the rating in hundredths. Returns the width, or 0 with
// nota <= 0 — the caller does not need to ask beforehand.
float rec_selo_imdb(float x, float y, int nota, int escuro, float alfa);

// Erases the device's cache, cursor and card mark. Call from
// sync_esquecer_usuario: a recommendation is as personal as the saved list.
void recomenda_esquecer(void);

// --- OPENING CARD ------------------------------------------------------------
//
// Same format and same rules as the card in atualizacao.c: opens once per
// recommendation, only with the home up, and NEVER on top of someone watching.
void recomenda_mostrar_se_houver(void);
int  recomenda_aberta(void);
void recomenda_evento(const SDL_Event *e);
void recomenda_atualizar(float dt, Uint32 agora);
void recomenda_desenhar(Uint32 agora);

// IMDb the owner asked to open (OK on the card), or NULL. Consumed once. The
// one that resolves the id and opens the detail is the router (app.c) — this
// module does not know detail.c, for the same reason salvospainel.c does not.
const char *recomenda_pediu_abrir(void);

#endif
