// SIMKL AS A SOURCE OF "CONTINUE WATCHING" AND DESTINATION OF THE "+" (issue #110).
//
// The report: "consigo vincular o Simkl em Ajustes, mas ele nao e usado no
// Continuar assistindo nem na watchlist — so aparecem Nuvio e Trakt". It was
// true: simklauth.c stored the token and the only consumer was the Lists tab of
// the Library. This module is the parallel of trakt.c for the two things the
// report asks for, and only them.
//
// ROUTES, ALL CHECKED IN THE OFFICIAL DOCUMENTATION on 22/09/2026
// (https://simkl.docs.apiary.io, frozen, and https://api.simkl.org, the new one):
//   GET  /sync/activities                 timestamps per list; "call first"
//   GET  /sync/playback                   paused (<80%) of all types —
//                                         "Useful for Continue Watching rails"
//   DEL  /sync/playback/{id}              deletes a paused item by record id
//   GET  /sync/all-items/shows/watching   series in "watching", with the field
//                                         next_to_watch ("S01E05")
//   GET  /sync/all-items/{movies|shows}/plantowatch
//   POST /sync/add-to-list                {"movies":[{"to":"plantowatch",
//                                          "ids":{"imdb":".."}}]}
//   POST /sync/history                    mark watched (checked on 22/09 in
//                                         api.simkl.org/api-reference/simkl/
//                                         add-to-history and guides/mark-as-
//                                         watched): shows[{ids,seasons[{number,
//                                         episodes[{number}]}]}]; movie in
//                                         movies[{ids}]; series with ids only marks
//                                         all episodes
//   POST /sync/history/remove             unmark, SAME shape (remove-from-
//                                         history). Without seasons it takes the title
//                                         out of Simkl's library;
//                                         the new doc says it is the canonical path
//                                         of "Remove from list" (the
//                                         `to:"remove"` of add-to-list exists
//                                         but is NOT documented — not used)
// Every call carries client_id, app-name and app-version IN THE QUERY (the new doc
// calls all three mandatory) and Authorization: Bearer. The `simkl-api-key` in
// a header is a documented alternative to the query's client_id; it is NOT sent
// because on Samsung the request goes out through the browser's fetch, and one more
// header is one more name that the server's CORS has to accept. User-Agent comes
// from rede.c.
//
// WHAT WAS LEFT OUT, and why:
//   - anime in "watching": anime's next_to_watch comes in AniDB numbering
//     ("E12", without a season), and the rest of the app (Cinemeta, addons) speaks
//     TVDB season/episode. Converting would require /anime/episodes per
//     title. PAUSED anime comes in, because /sync/playback sends tvdb_season and
//     tvdb_number along.
//   - scrobble: watching here doesn't write to Simkl. Simkl only creates playback from
//     /scrobble/pause|stop, so Simkl's "continue" shows what
//     other Simkl clients paused. Writing is another job (another issue).
//
// THREAD MODEL: trakt.c's. Reads BLOCK and are only called from the discovery
// thread (montarContinuar, montar); writes of the "+" and of "remove from resume" go out on a
// thread of their own and the draw thread only reads a state.
#ifndef NV_SIMKL_H
#define NV_SIMKL_H
#include "catalogo.h"
#include "vistoep.h"
#include <stddef.h>

// 1 when there is a Simkl token on this TV (link made in Ajustes).
int simkl_ativo(void);

// The honest sentence for when the chosen option is Simkl and there is no link.
// Key of idioma_tab.h; whoever draws goes through i18n like any text.
#define SIMKL_VINCULE "Vincule o Simkl em Ajustes"
// SIMKL_VINCULE when the option asks for Simkl and there is no token; NULL when
// everything is fine (or when the option is not Simkl — `querSimkl` 0).
const char *simkl_aviso_sem_vinculo(int querSimkl);

// --- PURE readers (no network), public for the test ---------------------------

// GET /sync/playback -> items for the row. `ids` receives the playback RECORD id
// (what DELETE asks for), at the same position as the item; may be NULL.
// An item without ids.imdb doesn't come in: without imdb there is no art, source nor resume.
int simkl_ler_playback(const char *json, CatItem *dst, long long *ids, int max);

// GET /sync/all-items/shows/watching -> the NEXT episode of each series
// (next_to_watch "S02E05"), with progress 0 and last_watched_at as the instant.
// A series without next_to_watch (caught up with what has aired) doesn't come in.
int simkl_ler_assistindo(const char *json, CatItem *dst, int max);

// GET /sync/all-items/<movies|shows>/plantowatch -> itens com naLista = 1.
int simkl_ler_plantowatch(const char *json, int serie, CatItem *dst, int max);

// Body and route of the "+" (add = 1) and of the "-" (0). 1 when it assembled; 0 for an id
// that is not an IMDb tt (the body would go with garbage in it).
int simkl_corpo_lista(char *dst, size_t tam, const char *imdb,
                      const char *tipo, int adicionar);
const char *simkl_rota_lista(int adicionar);

// --- network reads: BLOCK, only from the discovery thread ---------------------

// Paused + "up next", most recent first, already with art. Returns 0 without
// a link. Skips the network when /sync/activities answers the same as last time
// (the doc says not to download all-items "on a timer").
int simkl_continuar(CatItem *saida, int max);
// The id ("tt:S:E") is a Simkl "up next" from the last read (progress 0).
int simkl_e_a_seguir(const char *id);

// The whole Plan to Watch (movies and series), with naLista = 1.
int simkl_plantowatch(CatItem *saida, int max);
// 1 when `imdb` was in Plan to Watch on the last read (or was put there
// by this app after it). It is the "-" GUARD: see simkl_lista_tipo.
int simkl_na_plantowatch(const char *imdb);

// --- escritas: NAO bloqueiam --------------------------------------------------

// States of a write, with the SAME numbers that ctxmenu.c uses for
// Trakt (CTX_PENDENTE = 1, CONFIRMADA = 2, FALHA = 3).
enum { SMK_OP_NENHUMA = 0, SMK_OP_PENDENTE, SMK_OP_CONFIRMADA, SMK_OP_FALHA };

// Puts (1) or takes (0) the title out of Plan to Watch, on a thread. 1 when the write
// went out; 0 without a link, with another write in flight, or — on the "-" — when the title
// is not in the known Plan to Watch. In that last case nothing is sent ON
// PURPOSE: /sync/history/remove without seasons deletes the title from Simkl's WHOLE
// library, watched-episode history included. A "-" on a title that
// is in Salvos because of Trakt or the local list, and that on Simkl is
// "completed", would erase what the person watched.
int simkl_lista_tipo(const char *imdb, const char *tipo, int adicionar);
int simkl_lista_estado(void);

// DELETE /sync/playback/<id> of the row's item, on a thread. `imdb` is the row's
// composite key ("tt:S:E" or "tt"). 0 when there is no known id — the
// item didn't come from Simkl.
int simkl_playback_remover(const char *imdb);

// --- historico ("marcar como assistido") --------------------------------------

// Cap of the batch per request. An anime season exceeds 64; 256 covers
// any real season and still fits in a body of ~5 KB.
#define SMK_LOTE_MAX 256

// Body of /sync/history (and /remove, same shape) for a batch of episodes,
// grouped by season. 0 for an id that is not a tt, an empty batch or a short buffer.
int simkl_corpo_historico_eps(char *dst, size_t tam, const char *imdb,
                              const VistoPar *pares, int qtd);
// Corpo do titulo inteiro. Filme: movies[{ids}]. Serie marcada: shows[{ids}].
// Serie DESMARCADA precisa de `temporadas` (numeros), senao 0 — ver simkl.c.
int simkl_corpo_historico_titulo(char *dst, size_t tam, const char *imdb,
                                 const char *tipo, const int *temporadas,
                                 int nt, int visto);
const char *simkl_rota_historico(int visto);

// SYNCHRONOUS, they block up to 20 s: only from a thread (visto.c). 1 = 2xx without
// not_found; 0 without a link, without a body or refused.
int simkl_episodios_marcar(const char *imdb, const VistoPar *pares, int qtd, int visto);
int simkl_titulo_marcar(const char *imdb, const char *tipo, const int *temporadas,
                        int nt, int visto);

// Forgets caches and tables (logout, unlink). The token belongs to simklauth.c.
void simkl_esquecer(void);

#endif
