// AGENDA: when the next episode of the series the owner follows comes out, and
// the reminder for the day it comes out.
//
// ---------------------------------------------------------------------------
// WHERE THE DATE COMES FROM, and why it costs no new request on the detail page
//
// The /tv/<id> body from TMDB — the SAME one that extras.c already downloads to
// build networks, "more like this" and the season list — always brings three
// fields that the old parse read and threw away:
//
//   "status": "Returning Series" | "Ended" | "Canceled" | "In Production" | ...
//   "next_episode_to_air": { season_number, episode_number, name, air_date }
//   "last_episode_to_air": { ... }
//
// That is: on the title screen the agenda is FREE, by the same argument that
// extras.h already records for the movie's fact sheet ("Nenhum pedido de rede
// novo" — No new network request). The only adjustment was to take the series
// out of the toggles guard: see the note in extras.c.
//
// WHY TMDB AND NOT TRAKT. Trakt has /shows/<id>/next_episode, and the app
// already talks to it by IMDb id with no translation. It loses on three
// measured points:
//   1. It is ONE MORE request — the TMDB body is already in hand.
//   2. Without `?extended=full` it does not return the date; with it, it is two
//      requests (one for the episode, another for the series `status`).
//   3. Trakt's `first_aired` is a UTC instant; the premiere date of an episode
//      is a calendar DATE. Converting UTC->local with the device's time zone
//      (which on a TV is not always right) shifts the premiere by one day.
// Trakt's `status` is still read by extras.c when it exists, and this module
// accepts both spellings (Trakt writes in lowercase).
//
// ---------------------------------------------------------------------------
// THE REMINDER ON A TV WITHOUT PUSH
//
// There is no notification. Neither webOS nor Tizen delivers anything to a
// closed app, and this app has no background service. Saying "we will notify
// you" would be a lie.
//
// What the reminder DOES, and it is real:
//   - it stores the intent in lembretes-p<N>.txt, per profile, through the same
//     atomic dados_gravar as the session (fileirasui-p<N>.txt pattern);
//   - the series goes to the top of the Agenda screen, with the day marked;
//   - when the day ARRIVES, agenda_devidos() returns the reminders that are due
//     and not yet notified, once per episode — the same content-mark discipline
//     as atualizacao.c and recintro.c. Whoever opens the app sees the notice;
//     whoever does not sees nothing, and the interface does not promise otherwise.
//
// ---------------------------------------------------------------------------
// WHAT LIST IS "THE SERIES I FOLLOW"
//
// Two sources, joined:
//   1. CatItem.naLista — the SINGLE mark that the three "want to watch"
//      surfaces already fall into (local salvos.h, Trakt watchlist, account
//      library). See the note in salvos.h: there is ONE read destination, on purpose.
//   2. progresso.h — series with a stored position in the ACTIVE PROFILE.
//      Someone in the middle of season 3 follows the series even without ever
//      having pressed "+".
//   3. Movies on the watchlist (or with a reminder) that have a release still
//      to come: theatrical or streaming (see AgLanc).
// ENDED and CANCELED series stay followed (looked up now and then, in case of
// a revival) but are not on the Schedule; neither is a "returning" series with
// no new episode in two years. See agenda_montar.
#ifndef NV_AGENDA_H
#define NV_AGENDA_H

#include <stddef.h>

#define AG_MAX 200

// Status of the series. The order matters for the screen's grouping.
typedef enum {
  AG_DESCONHECIDA = 0,
  AG_VOLTANDO,      // "Returning Series" / "returning series"
  AG_PRODUCAO,      // "In Production", "Planned", "Pilot"
  AG_ENCERRADA,     // "Ended"
  AG_CANCELADA      // "Canceled" / "Cancelled"
} AgSituacao;

typedef struct {
  char imdb[24];
  char titulo[160];
  char poster[512];
  int  situacao;          // AgSituacao
  int  temporada, episodio;
  char nomeEp[120];
  char dataProx[12];      // ISO "2026-09-18"; "" = nao ha data
  char dataUlt[12];       // ISO date of the last episode that aired
  int  lembrete;          // 1 = the owner asked to be reminded
  // --- WHAT CAME IN THE SAME BODY AND WAS THROWN AWAY -----------------------
  //
  // The five fields below come out of the SAME /tv/<id> that this module already
  // downloads to read `status` and `next_episode_to_air`. Zero new requests —
  // the same math the note at the top of this file already does for the date.
  // They were read because the Agenda screen needed more than "title + day"
  // and the alternative was to make things up (news, quotes) or pay for a new
  // lookup.
  //
  // Empty/zero = TMDB does not have the field for this series, and whoever
  // draws OMITS the line. Never a fallback value: see PRODUCT.md.
  char sinopse[400];      // overview of the next episode; of the LAST one when there is no next
  char tipoEp[24];        // episode_type cru: "premiere", "finale", "mid_season", "standard"
  char rede[64];          // networks[0].name — "Apple TV+", "HBO"
  int  duracao;           // minutes of the episode; 0 = none
  int  temporadas;        // number_of_seasons
  // First genre (TMDB genres[0].name or Cinemeta genres[0]). The screen only
  // uses it when the catalog does not have the item: with a catalog, its genre wins.
  char genero[48];
  // UTC seconds when the next episode airs (Trakt's first_aired), for the Home's
  // Schedule row. 0 = only the day is known. Only filled while it belongs to
  // the same S/E as temporada/episodio.
  long long estreia;
  // A MOVIE on the Schedule (Roro, 12/08/2026: "only shows, not movies"). A
  // followed movie (watchlist or reminder) enters with its next RELEASE:
  // dataProx = the day, `lanc` = which release (AgLanc). temporada/episodio
  // stay 0 and `situacao` is AG_PRODUCAO only for a movie still being made
  // with no date at all.
  int filme;
  int lanc;
  // 1 = some source answered for this title (a record exists). The filter that
  // hides "no date, and never will be" needs it: a title nobody has looked up
  // yet is "looking up", not "never".
  int conhecido;
  // 1 = a source proves the owner started the show (Continue watching, local
  // progress, Trakt history). Without Trakt it decides "caught up".
  int comecou;
} AgItem;

// Which release of a movie dataProx is.
typedef enum {
  AG_LANC_NENHUM = 0,
  AG_LANC_CINEMA,      // theatrical release (TMDB types 2/3, Trakt "theatrical")
  AG_LANC_DIGITAL,     // digital / streaming release (TMDB type 4)
  AG_LANC_EM_CARTAZ    // in theaters now, no digital date yet (dataProx empty)
} AgLanc;

// Reads the active profile's cache and reminders. Call after dados_iniciar.
// Repeating with the same profile costs nothing; with another profile, it reloads.
void agenda_iniciar(void);

// Classifies the raw `status` from TMDB OR from Trakt. Recognizes both
// spellings because extras.c overwrites the TMDB status with Trakt's when there is a token.
AgSituacao agenda_situacao_de(const char *cru);

// Stores what the parse read. Safe across threads. `titulo`/`poster` may come
// empty: what was already stored is not erased by an empty field.
void agenda_registrar(const char *imdb, const char *titulo, const char *poster,
                      const char *statusCru, int temporada, int episodio,
                      const char *nomeEp, const char *dataProx,
                      const char *dataUlt);

// The rest of the /tv/<id> body, stored in the SAME record. Separate from
// agenda_registrar on purpose: extras.c only calls the first (the title page
// already has this data in other sections) and this module's thread calls
// both. An empty or zero field does not erase what was already there.
void agenda_registrar_extra(const char *imdb, const char *sinopse,
                            const char *tipoEp, const char *rede,
                            const char *genero, int duracao, int temporadas);

// Stored record, or NULL. The pointer is valid until the next write — copy
// it if it will cross a frame.
const AgItem *agenda_registro(const char *imdb);

// ONE LINE for the title page, already translated and ready to draw.
// Returns 0 and writes "" when there is nothing honest to say (series with no
// record, or a record with no date and no known status) — the line then
// DISAPPEARS, instead of showing a fallback value. See PRODUCT.md.
int agenda_frase(const char *imdb, char *dst, size_t tam);

// 1 when there is a FUTURE (or today's) date to remind about. It is the
// condition for the "Lembrar-me" (Remind me) button: an ended series or one with no date gets no button.
int agenda_pode_lembrar(const char *imdb);

int agenda_lembrete(const char *imdb);            // 1 = ligado
// Turns on/off and STORES. Returns the new state. Ignores whoever cannot be reminded.
int agenda_alternar_lembrete(const char *imdb);

// --- calendar ---------------------------------------------------------------
// Rebuilds the list of followed series from the catalog, the progress and the
// cache. Returns how many. MAIN THREAD.
int agenda_montar(void);
int agenda_n(void);
const AgItem *agenda_lista(int i);
// Goes up on every agenda_montar. The Home's Schedule row rebuilds when it moves.
unsigned agenda_lista_revisao(void);

// --- dates ------------------------------------------------------------------
// "today" in ISO ("2026-09-16"). Replaceable for testing; passing NULL or ""
// returns the system clock.
void agenda_definir_hoje(const char *iso);
const char *agenda_hoje(void);

#define AG_SEM_DATA (-100000)
// Days from today to `iso`. 0 = today, 1 = tomorrow, negative = already passed.
// AG_SEM_DATA when the input is not an ISO date.
int agenda_dias(const char *iso);

// "hoje", "amanhã", "em 6 dias", "18 de setembro de 2026" — the short form when
// it is near, the full date (desc_data_extenso, the same as the rest of the
// app) when it is far. Empty for invalid input.
void agenda_quando(const char *iso, char *dst, size_t tam);

// --- the calendar pieces ----------------------------------------------------
// The Agenda screen draws a TIMELINE: day as a numeral, month as a section
// header and day of the week as support. None of these three pieces comes out
// of agenda_quando (which returns the whole phrase), and formatting a date in
// two places is how this repository has already lost an afternoon: see the
// note about desc_data_extenso right above. So the pieces come from here.
int agenda_dia(const char *iso);      // 1..31; 0 = entrada invalida
int agenda_mes(const char *iso);      // 1..12; 0 = invalida
int agenda_ano(const char *iso);      // 2026; 0 = invalida
// 0 = Sunday ... 6 = Saturday. -1 when the input is not a date.
int agenda_semana(const char *iso);
// Month name and abbreviation of the day of the week, already as a translation
// KEY — whoever draws passes it straight to txt_linha, which translates (see
// idioma.h). The month names are the SAME as desc_data_extenso, on purpose: two
// month tables diverge on the first translation review.
const char *agenda_mes_nome(int mes);
const char *agenda_semana_nome(int dia);

// How much is LEFT, always in short form, for any distance: "hoje",
// "amanhã", "em 6 dias", "em 7 semanas", "em 5 meses". Different from
// agenda_quando, which from one week on returns the full date — on the
// timeline the date is already drawn in the numeral beside it, and repeating
// it in full is ink that this redesign was spending without saying anything new.
void agenda_falta(const char *iso, char *dst, size_t tam);

// The episode's MILESTONE: "Estreia da temporada" (Season premiere), "Final da
// temporada" (Season finale), "Final da meia temporada" (Mid-season finale).
// It comes from TMDB's `episode_type`, which is a field of the same body and
// says exactly this — it is not inferred from the episode number, which would
// be wrong for every series with irregular season sizes.
// Returns 0 and writes "" when the type is "standard" or unknown: an ordinary
// episode has no milestone, and writing "episodio" (episode) there would be noise.
int agenda_marco(const AgItem *it, char *dst, size_t tam);

// The Agenda screen's SUPPORT LINE: network, duration and number of seasons, in
// that order, separated by "·", skipping what does not exist. "" when none of
// the three exists — and then the line disappears, instead of showing empty separators.
void agenda_apoio(const AgItem *it, char *dst, size_t tam);

// --- due reminders ----------------------------------------------------------
// Reminders whose date has arrived and that have not yet been notified. Fills
// `saida` with pointers into the built list. Call agenda_montar first.
int agenda_devidos(const AgItem **saida, int max);
// Marks as notified and STORES: the same episode does not notify twice.
void agenda_marcar_avisado(const char *imdb);

// NEW EPISODES OF EVERY FOLLOWED SERIES (no reminder needed), for the
// notification bell. An episode that aired in the last `dias` days: the next
// episode's date has arrived, or the last episode's date is that recent.
// Series with a reminder are left out (agenda_devidos covers them). `quando`
// receives, per item, the ISO date that aired (pointer into the item). Call
// agenda_montar first. Dedup is the caller's: the date goes in its id.
int agenda_estreias(const AgItem **saida, const char **quando, int max, int dias);

// Season/episode of the last aired episode, stored with the record (the three
// sources all give it). Called by the background update; 0/0 is ignored.
void agenda_registrar_ult(const char *imdb, int temporada, int episodio);
// The episode of `imdb` that aired in the last `dias` days (today included),
// or 0. Reads the cache only, so it is cheap and needs no agenda_montar. For
// the Home's "New episode" tag (novoep.c).
int agenda_ep_recente(const char *imdb, int dias, int *temporada, int *episodio);

// --- update of the followed series -----------------------------------------
// Starts a thread that fetches the followed series whose record is missing or
// old (> 12 h). THIS IS A NEW NETWORK REQUEST, and it is the module's only one:
// without it the calendar only knows the series the owner opened.
//
// THREE SOURCES, in this order, and each following one only fills in what the
// previous left empty (see the note in agenda.c, "AS TRES FONTES"):
//   1. TMDB /tv/<id>             — only with the key (TMDB setting on);
//   2. Trakt next/last_episode   — only with Trakt linked (trakt_ativo);
//   3. Cinemeta /meta/series     — always: no key, and it is what is left for
//                                  whoever arrives from the web app with TMDB off.
// Before this revision it was TMDB only, and without a key the function returned immediately.
void agenda_atualizar_seguidas(void);
int  agenda_atualizando(void);
// How many series of the built list still have no record or a stale one
// (what agenda_atualizar_seguidas would fetch). MAIN THREAD.
int  agenda_pendentes(void);
// Goes up by 1 on every thread that FINISHES. The screen stores the number it
// saw and rebuilds when it changes — a counter and not an edge of
// agenda_atualizando(), because a thread that ends before the first frame
// (everything in the network cache, or everything failed fast) would leave no
// edge to see.
int  agenda_versao(void);

// FOR TESTING ONLY: swaps the thread's GET. Same shape as rede_baixar_st (body +
// HTTP code in *status). NULL goes back to the real network. It exists because
// tests/agenda_shot.c compiles all of src/agenda.c and opens the screen, which
// fires the thread — without this the capture would go out to the internet.
typedef char *(*AgBaixar)(const char *url, int segundos,
                          const char *const *cab, int *status);
void agenda_rede_teste(AgBaixar f);

// Erases the cache and reminders of all profiles. For logout.
void agenda_esquecer(void);

#endif
