#include "fila.h"
#include "ctxmenu.h"
#include "catalogo.h"
#include "descoberta.h"
#include "syncprog.h"
#include "visto.h"
#include "trakt.h"
#include "simkl.h"
#include "extras.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "layout.h"
#include "anim.h"
#include "ajustes.h"
#include "progresso.h"
#include "salvos.h"
#include "recomenda.h"
#include "recenviar.h"
#include "botoes.h"
#include "badges.h"
#include "idioma.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ponteiro.h"
#include "home.h"

// Keeps Trakt's public header stable: these reads are the internal contract
// between the modal and the port's own asynchronous writes.
extern int trakt_operacao_estado(int tipo);
extern int trakt_watchlist_tipo(const char *imdb, const char *tipo, int adicionar);
extern int trakt_assistido_tipo(const char *imdb, const char *tipo, int marcar);
extern int cat_historico_estado_item(int indice);
extern int cat_historico_estado_id(const char *imdb, const char *tipo);
extern void cat_historico_definir_id(const char *imdb, const char *tipo, int visto);

enum { CTX_OP_NENHUMA, CTX_OP_LISTA = 1, CTX_OP_HISTORICO = 2 };
enum { CTX_PENDENTE = 1, CTX_CONFIRMADA = 2, CTX_FALHA = 3 };

// MEASURED in the 1.0.4 bundle: the dialog is 37.5vw wide (720 px at 1920).
#define CTX_W      720.0f
#define CTX_PAD     44.0f
#define CTX_LINHA   BOTAO_H_PRIMARIO // same height as the detail's primary button
#define CTX_GAP     BOTAO_GAP         // the same rhythm between the app's actions
#define CTX_CAB    158.0f     // title, states and the group's label
#define CTX_RODAPE  70.0f

// SAVED IS A FACT ABOUT THE TITLE, NOT THE CARD. Holding OK on a card in
// "Trending" of a title that is in Saved offered "Save", because that
// CatItem copy does not have the mark — only the watchlist's does. It asks all the
// sources that know: the card's copy, the local list, any other copy of the
// catalog (Trakt watchlist) and Simkl's Plan to Watch.
static int tituloSalvo(const CatItem *ci) {
  if (!ci) return 0;
  if (ci->naLista) return 1;
  if (!ci->imdb[0]) return 0;
  return salvos_tem(ci->imdb) || cat_imdb_na_lista(ci->imdb) ||
         (simkl_ativo() && simkl_na_plantowatch(ci->imdb));
}

static int   aberto, idx = -1, foco, pedDetalhes = -1;
static float anim;
static int   operacao, intencao, estadoOperacao;
static int   espelhoAplicado;
// THE WRITE IN PROGRESS BELONGS TO SIMKL, and not to Trakt (issue #110): it tells
// ctx_atualizar which state to query. The numbers of the two states are the
// same (SMK_OP_* = CTX_*), so the rest of the state machinery does not change.
static int   opSimkl;
// Phrase in place of "Biblioteca atualizada" when the target is Simkl and there is no
// link: this TV's list was written, Simkl's was not — and the screen says so.
static const char *avisoOp;
static char  operacaoImdb[16];
static volatile int holdAtivo, holdCancelado, holdPronto;
// THE OK THAT OPENED THE MODAL IS STILL PRESSED DOWN.
//
// The poster's menu opens AT THE THRESHOLD, with the finger still on the button (home.c
// fires in home_atualizar, not on KEYUP) — and that is on purpose: waiting for the
// release would make the indicator complete on screen with nothing happening. The price is that the
// remote's auto-repeat keeps sending KEYDOWN of OK, and the just-
// opened modal treated them as a choice: "when the modal opens and I'm still
// holding, it clicks by itself".
//
// While this mark holds, OK chooses nothing here. It drops on the first
// KEYUP of OK — that is, it requires a NEW tap, which is what the owner expects.
static volatile int esperandoSoltura;
static Uint32 holdDesde;

// PANEL MODE: the same menu, opened by HOLDING OK on a row of the Saved
// panel (salvospainel.c, owner 25/09/2026: "hold to remove, or more
// info").
//
// WHY A COPY AND NOT THE INDEX. The panel shows titles that are NOT in the
// catalog — the local list is drawn from its own file, before discovery
// answers (see salvospainel.c) — and for those no index exists. The
// copy is the title; the catalog, when it has the same IMDb, is still what
// answers (itemAtual), because it has progress, seasons and the mark.
//
// THE REST IS THE SAME MENU: same card, same pills, same wait for Trakt's
// 2xx and the same write path of OP_LISTA (salvos_definir + Trakt or
// Simkl + mirror). A panel-specific "Remove" would be the fifth door
// writing the same mark, and the defect of the four "+" of the sibling app (salvos.h)
// started exactly like this.
static int     doPainel;
static CatItem copiaPainel;
// Removed through the panel: the menu leaves by itself when the removal CONFIRMS — the row
// no longer exists behind it, and the panel's focus went to the next one.
static int     fecharAoConfirmar;
static char    pedDetalhesImdb[24];
static float   dicaCx = -1.0f;   // center of the circular indicator; <0 = screen

static int teclaOk(SDL_Keycode k) {
  return k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE;
}

// The home is what knows the focused item, so it keeps deciding which
// index to hand to ctx_abrir on KEYUP. This observer provides the feedback
// during the hold and arms the long window; arrows/Back invalidate the gesture
// before the home can turn it into an action.
static int observarHold(void *u, SDL_Event *e) {
  (void)u;
  if (e->type == SDL_KEYDOWN) {
    SDL_Keycode k = e->key.keysym.sym;
    if (teclaOk(k) && !e->key.repeat) {
      holdAtivo = 1;
      holdCancelado = 0;
      holdPronto = 0;
      holdDesde = SDL_GetTicks();
    } else if (holdAtivo &&
               (k == SDLK_UP || k == SDLK_DOWN || k == SDLK_LEFT ||
                k == SDLK_RIGHT || k == SDLK_AC_BACK || k == SDLK_ESCAPE ||
                k == SDLK_BACKSPACE || e->key.keysym.scancode == NV_SCANCODE_BACK)) {
      holdCancelado = 1;
    }
  } else if (e->type == SDL_KEYUP && teclaOk(e->key.keysym.sym)) {
    if (holdAtivo && !holdCancelado && SDL_GetTicks() - holdDesde >= NV_HOLD_MS)
      holdPronto = 1;
    holdAtivo = 0;
    esperandoSoltura = 0;
  }
  return 0;
}

// FOUR: details, save, watched (only on movie/series) and remove from
// Continue watching (only on an item with progress).
//
// IT WAS THREE, AND THE FOURTH EXISTED ANYWAY. On a movie with progress all four
// conditions hold at the same time and montar() wrote to ops[3] — outside the
// vector. The symptom that arrived (issue #36) was the mildest possible:
// focoAnim was only animated up to CTX_MAX, so the menu's last row NEVER
// lit up ("doesn't go white to show it is selected"). The draw went up to nOps and
// read focoAnim[3], which nobody wrote.
//
// The Continue watching option came in after the other three, and the cap
// stayed where it was. That is why the append now goes through juntar(), which checks the
// cap in one place: a fifth option stops appearing, instead of corrupting
// memory.
// FIVE since "Recomendar a um amigo" came in. The cap has to go up ALONG WITH
// the new option: the fourth option existed before CTX_MAX became 4 and the
// symptom was a write outside the vector (issue #36). juntar() checks the cap in
// one place, so a sixth option stops appearing instead of corrupting
// memory — but "stops appearing" is also a defect, and that is why the number goes up
// here and not silently.
#define CTX_MAX 9
static struct { const char *rot; int acao; } ops[CTX_MAX];
static int nOps;
static float focoAnim[CTX_MAX];
static int holdObservador;
enum { OP_DETALHES, OP_LISTA, OP_ASSISTIDO, OP_TIRAR_CONTINUAR, OP_RECOMENDAR, OP_AVALIAR,
       OP_FILA, OP_DO_INICIO, OP_DISPENSAR };
// OPENED FROM THE "RESUME NOW" ROW (Roro, 2026-12-07): two more rows at the top,
// "Start from beginning" and "Dismiss from Resume". Dismiss only drops that row;
// progress stays, so the title keeps its Continue watching card. Armed by the
// home right before ctx_abrir and consumed by it.
static int daRetomada, retomadaArmada, pedDoInicio = -1;

// RATING on Trakt, one row that cycles on OK: Loved it (10) -> Liked it (7) ->
// Didn't like it (3) -> no rating. The label shows what was last sent.
static const int NOTAS[] = { 10, 7, 3, 0 };
static const char *rotuloNota(int nota) {
  return nota == 10 ? "Avaliação: Amei" : nota == 7 ? "Avaliação: Gostei"
       : nota == 3 ? "Avaliação: Não gostei" : "Avaliar no Trakt";
}
static int proximaNota(int nota) {
  for (int i = 0; i < 4; i++) if (NOTAS[i] == nota) return NOTAS[(i + 1) % 4];
  return NOTAS[0];
}

// --- RECOMMEND: THE FLOW NO LONGER LIVES HERE -------------------------------
//
// "Who to" and "what to say" were TWO PAGES INSIDE THIS MODAL until the detail
// screen asked for the same flow through the circular button. Two copies of the same
// lists would diverge at the first change — and the first change was already
// requested: pairing by code and the honest empty state. The screens became
// recenviar.c, and this file does what the detail screen also does: it opens the
// shared modal and gets out of the way.

// The remote DELETEs of "Remove from Continue watching", off the draw
// thread. Neither is mandatory: without Trakt there is no playback id, without an
// account there is no RPC. Both say in the log what they did.
typedef struct { char imdb[64]; char chave[192]; } TirarRemoto;
static void *fioTirarRemoto(void *u) {
  TirarRemoto *tr = (TirarRemoto *)u;
  trakt_playback_remover(tr->imdb);
  syncprog_remover(tr->chave);
  free(tr);
  return NULL;
}

static int indiceAtual(void) {
  int n = cat_n();
  int achado;
  // In panel mode the index is just "does the catalog have this title?" — it may not,
  // and then the copy answers (itemAtual).
  if (doPainel) return copiaPainel.imdb[0] ? cat_indice_por_imdb(copiaPainel.imdb) : -1;
  if (n < 1 || idx < 0 || idx >= n) return -1;
  if (operacaoImdb[0]) {
    achado = cat_indice_por_imdb(operacaoImdb);
    // The response may arrive after discovery swaps the block. Never
    // reuse `idx` in that case, since it may be another title.
    return achado;
  }
  return idx;
}

// The menu's title: the catalog's copy when it exists, otherwise (only in panel
// mode) the copy the panel handed over. NULL when there is no title anymore.
static const CatItem *itemAtual(void) {
  int i = indiceAtual();
  const CatItem *ci = i >= 0 ? cat_item(i) : NULL;
  if (!ci && doPainel && copiaPainel.imdb[0]) ci = &copiaPainel;
  return ci;
}

// -1 not queried, 0 not watched, 1 watched. By id, so it holds for the copy too.
// "Watched" is the same answer the Home check gives (cat_item_visto: progress
// or history under the IMDb or TMDB id); otherwise the history's own -1/0.
static int historicoDe(const CatItem *ci) {
  if (!ci) return -1;
  if (cat_item_visto(ci)) return 1;
  return cat_historico_estado_id(ci->imdb, ci->tipo) == 0 ? 0 : -1;
}

// THE ONLY PATH INTO ops[]. See the note on CTX_MAX.
static void juntar(const char *rot, int acao) {
  if (nOps >= CTX_MAX) return;
  ops[nOps].rot = rot; ops[nOps].acao = acao; nOps++;
}

static void montar(void) {
  int i = indiceAtual();
  const CatItem *ci = itemAtual();
  nOps = 0;
  if (!ci) return;
  // "Mais informações" in the panel, which is the name the owner gave when asking; the
  // effect is the same as the poster's "Ver detalhes" (the title's page).
  if (daRetomada) {
    juntar("Começar do início", OP_DO_INICIO);
    juntar("Dispensar de Retomar agora", OP_DISPENSAR);
  }
  juntar(doPainel ? "Mais informações" : "Ver detalhes", OP_DETALHES);
  // Without an IMDb there is no supported remote endpoint for this action. Do not offer
  // a button that would only seem to work and would invent local state.
  if (ci->imdb[0]) {
    // THE SAME VERB AS THE PANEL AND THE "+" BUTTON. It used to be "Adicionar à biblioteca",
    // and "Library" is the name of a SCREEN — the person read the label, went to the
    // Library screen and found no relation to the "+" they had pressed in the
    // detail. Now the three doors of the same action (the "+", this row and the BLUE
    // key's panel) use the word "save", and all of them write to the same place.
    juntar(estadoOperacao == CTX_PENDENTE && operacao == CTX_OP_LISTA
             ? (intencao ? "Salvando..." : "Removendo dos Salvos...")
             : (tituloSalvo(ci) ? "Remover dos Salvos" : "Salvar"),
           OP_LISTA);
  }
  // The web only offers "watched" on movies and series — not on channels or events,
  // which are types the owner's addons also declare.
  //
  // IN THE PANEL, SERIES ONLY WITH THE CATALOG. The local list's copy does not have the
  // seasons, and unmarking a series on Simkl without them erases the series from its
  // library there (see visto.c/simkl.c). Movies do not have this risk.
  if (ci->imdb[0] && (!strcmp(ci->tipo, "movie") || !strcmp(ci->tipo, "series")) &&
      (!doPainel || i >= 0 || !strcmp(ci->tipo, "movie"))) {
    juntar(estadoOperacao == CTX_PENDENTE && operacao == CTX_OP_HISTORICO
             ? (intencao ? "Marcando como assistido..."
                         : "Desmarcando como assistido...")
             : (historicoDe(ci) == 1 ? "Desmarcar como assistido"
                                     : "Marcar como assistido"),
           OP_ASSISTIDO);
  }
  // REMOVE FROM "CONTINUE WATCHING".
  //
  // Only shows on an item that HAS progress — it is the only case where the action
  // means anything, and offering it on every card would clutter the menu with a button
  // that does nothing. `progresso` is the field the home uses to decide whether to
  // draw the bar, so the condition here is the same one that puts the item in the row.
  //
  // Distinct from "mark as watched": that one is history on Trakt and applies to
  // the title; this one erases the local RESUME POSITION, which is what makes the
  // card appear in the row. Whoever finished a movie wants both; whoever gave up
  // midway wants only this one.
  // The panel's menu is the short one the owner asked for (remove, more info,
  // watched): this one and the one below are the home poster's actions.
  if (!doPainel && ci->progresso > 0 && ci->imdb[0]) {
    juntar("Tirar de Continuar assistindo", OP_TIRAR_CONTINUAR);
  }
  // ONLY EXISTS IF THE PACKAGE HAS THE SERVICE. Without NUVIO_REC_URL compiled in,
  // recomenda_ativo() is 0 and this row never shows — the owner publishes builds
  // like that, and a menu item that only gives an error is worse than no item.
  if (ci->imdb[0] == 't' && (!strcmp(ci->tipo, "movie") || !strcmp(ci->tipo, "series")))
    juntar(fila_tem(ci->imdb) ? "Tirar da fila" : "Adicionar à fila", OP_FILA);
  if (trakt_ativo() && ci->imdb[0] &&
      (!strcmp(ci->tipo, "movie") || !strcmp(ci->tipo, "series")))
    juntar(rotuloNota(trakt_nota_local(ci->imdb)), OP_AVALIAR);
  if (!doPainel && recomenda_ativo() && ci->imdb[0] &&
      (!strcmp(ci->tipo, "movie") || !strcmp(ci->tipo, "series"))) {
    juntar("Recomendar a um amigo", OP_RECOMENDAR);
  }
  // THE FOCUS HAS TO FIT THE LIST THAT WAS JUST BUILT.
  //
  // montar() runs again on every confirmation, and the list SHRINKS in real
  // cases: marking as watched erases the resume position, and with that
  // "Tirar de Continuar assistindo" ceases to exist. If the focus was on it,
  // `foco` now points outside — and then the draw paints no row
  // there (the loop goes up to nOps) and aplicar() exits early on `foco >= nOps`. On the TV
  // that is exactly "it jumps and does nothing".
  if (foco >= nOps) foco = nOps > 0 ? nOps - 1 : 0;
  if (foco < 0) foco = 0;
}

static void abrirComum(int indice);
void ctx_abrir(int indice) {
  if (holdCancelado) {
    holdCancelado = 0;
    holdPronto = 0;
    return;
  }
  if (indice < 0 || indice >= cat_n() || !cat_item(indice)) { retomadaArmada = 0; return; }
  doPainel = 0;
  daRetomada = retomadaArmada; retomadaArmada = 0;
  abrirComum(indice);
}
void ctx_marcar_retomada(void) { retomadaArmada = 1; }
int ctx_pediu_do_inicio(void) { int v = pedDoInicio; pedDoInicio = -1; return v; }

// What the two doors do the same. Kept separate so panel mode is not a
// second copy of the initialization that diverges at the first fix.
static void abrirComum(int indice) {
  // The long press already consumed the gesture on the home. Clearing the sentinel here keeps the
  // next KEYUP from being reused as a selection inside the modal.
  holdPronto = 0;
  esperandoSoltura = 1;   // the OK that opened it is still pressed down; see the note above
  idx = indice; foco = 0; aberto = 1; pedDetalhes = -1;
  pedDetalhesImdb[0] = 0;
  fecharAoConfirmar = 0;
  operacao = CTX_OP_NENHUMA; intencao = 0; estadoOperacao = 0;
  espelhoAplicado = 0;
  operacaoImdb[0] = 0;
  memset(focoAnim, 0, sizeof focoAnim);
  montar();
}

void ctx_abrir_salvo(const CatItem *titulo) {
  daRetomada = retomadaArmada = 0;
  if (holdCancelado) {
    holdCancelado = 0;
    holdPronto = 0;
    return;
  }
  if (!titulo || !titulo->imdb[0]) return;
  copiaPainel = *titulo;
  // THE TITLE'S ID, never the episode's: it is what the local list, the watchlist and
  // the account store (salvos.h), and what Trakt receives on the DELETE.
  salvos_id_titulo(titulo->imdb, copiaPainel.imdb, sizeof copiaPainel.imdb);
  if (!copiaPainel.tipo[0]) snprintf(copiaPainel.tipo, sizeof copiaPainel.tipo, "movie");
  doPainel = 1;
  abrirComum(-1);
}

int ctx_do_painel(void) { return aberto && doPainel; }
void ctx_centro_dica(float cx) { dicaCx = cx; }

const char *ctx_pediu_detalhes_imdb(void) {
  static char s[24];
  if (!pedDetalhesImdb[0]) return NULL;
  snprintf(s, sizeof s, "%s", pedDetalhesImdb);
  pedDetalhesImdb[0] = 0;
  return s;
}

int ctx_aberto(void) { return aberto; }
void ctx_fechar(void) {
  aberto = 0;
  pedDetalhes = -1;
  pedDetalhesImdb[0] = 0;
  holdAtivo = holdCancelado = holdPronto = esperandoSoltura = 0;
  operacao = CTX_OP_NENHUMA;
  estadoOperacao = 0;
}
int ctx_pediu_detalhes(void) { int v = pedDetalhes; pedDetalhes = -1; return v; }

// THE LOCAL MIRROR OF "WATCHED", separate from whoever confirms: with Trakt it
// runs after the 2xx (ctx_atualizar); without Trakt it runs right away (aplicar), because
// there is no response to wait for.
static void espelharAssistido(int atual, const CatItem *ci, int intencao) {
  cat_item_definir_visto(ci, intencao);
  // MARKING AS WATCHED ERASES THE RESUME POSITION.
  //
  // cat_historico_definir_id only writes to a side table of
  // history, and the "Continue watching" row does not read from it: it
  // reads progresso/restanteMin/temporada/episodio from the item itself. Without
  // this the card stayed there with a full bar after the title
  // was marked as seen — the report's "I remove it from watch and the card does
  // not leave".
  //
  // It is the SAME pair that "Tirar de Continuar assistindo" does just
  // below, and for the same reason: whoever finished has nothing to
  // resume. Only in the "watched" direction; unmarking does not invent a
  // position that nobody saved.
  if (intencao) {
    char chave[192];
    prog_chave(chave, sizeof chave, ci->imdb, ci->temporada, ci->episodio);
    prog_remover(chave);
    // The same three sources as "Tirar de Continuar assistindo": whoever
    // marked as seen also does not want the resume card back
    // on the next cycle.
    trakt_playback_remover(ci->imdb);
    simkl_playback_remover(ci->imdb);
    syncprog_remover(chave);
    cat_zerar_progresso(atual);
  } else {
    // UNMARKING DROPS A FINISHED POSITION TOO: a 100% record on this TV is
    // also "watched" (cat_item_visto), and the check would stay.
    prog_marcar_removido(ci->imdb);
    cat_zerar_progresso(atual);
  }
}

static void aplicar(void) {
  int atual = indiceAtual();
  const CatItem *ci = itemAtual();
  int acao;
  if (!ci || foco < 0 || foco >= nOps) return;
  acao = ops[foco].acao;
  // ONLY WAITING BLOCKS, and not "there has already been an operation".
  //
  // The old guard was `operacao != CTX_OP_NENHUMA && estado != FALHA`, and
  // since `operacao` never goes back to NENHUMA while the modal is open, the
  // FIRST confirmed action locked all the others: after adding to the
  // library, "Desmarcar como assistido" in the same modal simply did
  // nothing. You had to close and reopen, and nobody guesses that.
  //
  // While the request is in flight, waiting still applies: two
  // simultaneous writes to the same surface are what cannot happen.
  if (acao != OP_DETALHES && estadoOperacao == CTX_PENDENTE) return;
  switch (acao) {
    case OP_DETALHES:
      // The panel resolves by IMDb (spainel_pediu_abrir -> app.c), because its
      // title may have no index; the home keeps going by index.
      if (doPainel) snprintf(pedDetalhesImdb, sizeof pedDetalhesImdb, "%s", ci->imdb);
      else pedDetalhes = idx;
      break;
    case OP_LISTA:
      // Captures the intent BEFORE any write. The same value goes on to
      // the POST and only reaches the local mirror after a 2xx response.
      intencao = !tituloSalvo(ci);
      snprintf(operacaoImdb, sizeof operacaoImdb, "%s", ci->imdb);
      operacao = CTX_OP_LISTA;
      fecharAoConfirmar = doPainel && !intencao;
      opSimkl = 0;
      avisoOp = NULL;
      espelhoAplicado = 0;
      estadoOperacao = CTX_PENDENTE;
      // LOCAL FIRST AND ALWAYS. It is synchronous and cannot fail over the network, so it
      // happens outside the state machinery below; see salvos.h for why it
      // is the only destination that survives closing the app.
      salvos_definir(ci, intencao);
      // TRAKT CHOSEN AND NOT LINKED falls into the local branch, as Simkl without
      // a link already did. Before it was CTX_FALHA with the local list ALREADY written: the
      // title left the file, the catalog's mark stayed, and the Saved panel's
      // "Remover" (the default of "Where + saves" is Trakt) left the
      // row on screen with "Nao foi possivel". The detail's "+" (app.c) always
      // marked the local one in this case; now both doors agree.
      if (ajustes_salvos_no_trakt() && trakt_ativo()) {
        if (!trakt_watchlist_tipo(ci->imdb, ci->tipo, intencao))
          estadoOperacao = CTX_FALHA;
      } else if (ajustes_salvos_no_simkl() && simkl_ativo() &&
                 (intencao || simkl_na_plantowatch(ci->imdb))) {
        // SIMKL'S PLAN TO WATCH. The "-" only goes to Simkl when the title is
        // in the known Plan to Watch: /sync/history/remove erases the history
        // of the whole title (see simkl.h). Outside it the "-" is local only, through the
        // branch below — the same as whoever saves to the Nuvio list.
        opSimkl = 1;
        if (!simkl_lista_tipo(ci->imdb, ci->tipo, intencao))
          estadoOperacao = CTX_FALHA;
      } else {
        // Simkl chosen and not linked: the local list was already written, and the
        // modal says why Simkl did not receive it.
        avisoOp = simkl_aviso_sem_vinculo(ajustes_salvos_no_simkl());
        // WITHOUT TRAKT THERE IS NOTHING TO WAIT FOR, and leaving CTX_PENDENTE here would be a
        // modal stuck forever: ctx_atualizar only leaves the wait by querying
        // trakt_operacao_estado, and no operation was opened there. The local write
        // has already finished, so the correct state is "confirmed" — and it is what
        // makes the mirror (cat_definir_na_lista) run on the next frame.
        estadoOperacao = CTX_CONFIRMADA;
        espelhoAplicado = 1;
        cat_definir_na_lista(atual, intencao);
        cat_definir_na_lista_imdb(operacaoImdb, intencao);
        desc_remontar_fileiras();
        if (fecharAoConfirmar) { aberto = 0; fecharAoConfirmar = 0; }
      }
      montar();
      break;
    case OP_ASSISTIDO:
      // Progress and resume position, not history. Only a confirmed history
      // snapshot can flip the action to "unmark".
      intencao = historicoDe(ci) == 1 ? 0 : 1;
      snprintf(operacaoImdb, sizeof operacaoImdb, "%s", ci->imdb);
      operacao = CTX_OP_HISTORICO;
      opSimkl = 0;
      avisoOp = NULL;
      espelhoAplicado = 0;
      estadoOperacao = CTX_PENDENTE;
      // SIMKL AND NUVIO ACCOUNT, on a thread (visto.c), with or without Trakt. Before this there
      // was only Trakt, and without it this action was "[trakt] historico recusado:
      // Trakt desligado" and CTX_FALHA — the owner's "without trakt the watched
      // is not working". The seasons go along because unmarking a series on Simkl without
      // them would erase the series from its library there (see simkl.c).
      visto_titulo(ci->imdb, ci->tipo, ci->temporadas, ci->nTemporadas, intencao,
                   visto_destinos());
      if (trakt_ativo()) {
        // The Trakt path DID NOT CHANGE: same request, same wait, mirror only
        // after the 2xx in ctx_atualizar.
        if (!trakt_assistido_tipo(ci->imdb, ci->tipo, intencao))
          estadoOperacao = CTX_FALHA;
      } else {
        // WITHOUT TRAKT THERE IS NO RESPONSE TO WAIT FOR (the same reasoning as the "+" on the
        // Nuvio List, above): the local state is this TV's truth, applied now,
        // and the account gives it back on the next pull (sync.c applies the account's
        // watched items precisely when Trakt is off).
        espelharAssistido(atual, ci, intencao);
        estadoOperacao = CTX_CONFIRMADA;
        espelhoAplicado = 1;
        desc_remontar_fileiras();
      }
      montar();
      break;
    case OP_DO_INICIO:
      pedDoInicio = idx;
      aberto = 0;
      break;
    case OP_DISPENSAR:
      home_dispensar_retorno();
      aberto = 0;
      break;
    case OP_FILA:
      fila_alternar(ci->imdb, ci->tipo, ci->titulo);
      montar();
      break;
    case OP_AVALIAR:
      trakt_avaliar(ci->imdb, ci->tipo, proximaNota(trakt_nota_local(ci->imdb)));
      montar();
      break;
    case OP_RECOMENDAR:
      // CLOSES THIS MODAL AND OPENS THE SHARED ONE. The poster's menu spoke of a
      // home INDEX; from there on what rules is a copy of the CatItem, for the
      // same reason salvospainel.c copies: the catalog vector swaps its block
      // on every republish by discovery.
      if (recenviar_abrir(ci)) aberto = 0;
      break;
    case OP_TIRAR_CONTINUAR: {
      // COPY FIRST: `ci` points into the catalog's block, and
      // desc_tirar_continuar shifts that block (the next item takes its
      // place). After it, `ci->imdb` is already ANOTHER title.
      TirarRemoto *tr = (TirarRemoto *)calloc(1, sizeof *tr);
      char imdb[sizeof ci->imdb];
      int temp = ci->temporada, ep = ci->episodio;
      pthread_t t;
      snprintf(imdb, sizeof imdb, "%s", ci->imdb);
      // Local and immediate effect, BEFORE the network: zeroes what the caption draws
      // at this index (the card may be in a catalog row with a bar) and
      // desc_tirar_continuar erases the record, stamps the removal and removes the card
      // from "Continue watching" by identity, raising the revision — the home
      // reassembles in this same frame. Before, the revision did not rise and the home (short
      // guard from 1.4) kept the old count: the card was covered by its
      // neighbor and the last one showed up repeated until the next republish
      // (measured in tests/cwremover.sh; see tirarDaJanela in catalogo.c).
      cat_zerar_progresso(atual);
      desc_tirar_continuar(imdb, temp, ep);
      // THE THREE SOURCES, and not just the local one — issue #22.
      //
      // The resume row is the merge of the local record, Trakt's /sync/playback
      // (and Simkl's, #110) and the Nuvio account's progress. Erasing only the
      // local one made the entry come back on the next cycle, from any
      // of the others: "I select remove, the prompt goes away and nothing is removed".
      //
      // ON A THREAD, and not here: both requests were synchronous on the DRAW thread.
      // On Samsung that is a synchronous XHR on the browser's main thread — the screen
      // freezes until both servers answer, and the menu only closed
      // afterwards. With the desc_tirar_continuar stamp the order stopped
      // mattering: a rebuild that reads Trakt before the DELETE arrives gets
      // the old paused_at, and the removal wins (prog_removido_vence).
      if (tr) {
        snprintf(tr->imdb, sizeof tr->imdb, "%s", imdb);
        prog_chave(tr->chave, sizeof tr->chave, imdb, temp, ep);
        if (pthread_create(&t, NULL, fioTirarRemoto, tr) == 0) pthread_detach(t);
        else fioTirarRemoto(tr);   // no thread: do it here, as before
      }
      // Simkl also stores the paused state (issue #110). It already goes out on its own thread;
      // with no known id (an item that did not come from Simkl) it does nothing.
      simkl_playback_remover(imdb);
      aberto = 0;
      break;
    }
  }
  if (acao == OP_DETALHES) aberto = 0;
}

void ctx_evento(const SDL_Event *e) {
  int k;
  if (!aberto) return;
  // THE RELEASE COMES THROUGH HERE TOO, and not only through observarHold's
  // SDL_AddEventWatch: with the modal open, app.c hands the event to this function and
  // there is no guarantee the watch saw the same KEYUP (keys injected
  // from /tmp/nuvio-key, for example, do not go through SDL's queue).
  // Without this line the mark would never drop by this path and the modal would stay
  // deaf to OK.
  if (e->type == SDL_KEYUP && teclaOk(e->key.keysym.sym)) esperandoSoltura = 0;
  if (e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  // Auto-repeat is NEVER a second choice: whoever wants to click twice
  // releases and presses again.
  if (e->key.repeat && teclaOk(k)) return;
  if (esperandoSoltura && teclaOk(k)) return;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      e->key.keysym.scancode == NV_SCANCODE_BACK) { aberto = 0; return; }
  // While the request is in flight, OK does not repeat the write. The focus stays
  // the modal's and Back can always cancel the visual wait.
  //
  // AFTER it finishes, OK is OK again. Before it became "close" —
  // the modal kept its buttons on screen, responding to focus, and the only
  // effect of pressing them was vanishing. Added to the guard in aplicar() just above,
  // it was the visible half of the "does nothing" on the unmark button.
  if (operacao != CTX_OP_NENHUMA && estadoOperacao == CTX_PENDENTE) return;
  if (k == SDLK_UP)   { if (foco > 0) foco--; return; }
  if (k == SDLK_DOWN) { if (foco + 1 < nOps) foco++; return; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) { aplicar(); return; }
}

void ctx_atualizar(float dt, Uint32 agora) {
  int i;
  int atual;
  if (!holdObservador) {
    SDL_AddEventWatch(observarHold, NULL);
    holdObservador = 1;
  }
  if (holdAtivo && agora - holdDesde >= NV_HOLD_MS) holdPronto = 1;
  if (ajustes_animacoes_reduzidas())
    anim = aberto ? 1.0f : 0.0f;
  else
    anim = anim_mola(anim, aberto ? 1.0f : 0.0f, dt, NV_MOLA_TELA);
  for (i = 0; i < CTX_MAX; i++)
    focoAnim[i] = ajustes_animacoes_reduzidas()
      ? (aberto && foco == i ? 1.0f : 0.0f)
      : anim_mola(focoAnim[i], aberto && foco == i ? 1.0f : 0.0f,
                  dt, NV_MOLA_FOCO);

  atual = indiceAtual();
  if (aberto && !itemAtual()) { aberto = 0; return; }

  if (operacao != CTX_OP_NENHUMA && estadoOperacao == CTX_PENDENTE) {
    int novo = opSimkl ? simkl_lista_estado() : trakt_operacao_estado(operacao);
    if (novo == CTX_CONFIRMADA || novo == CTX_FALHA) {
      estadoOperacao = novo;
      if (!espelhoAplicado && itemAtual()) {
        const CatItem *ci = itemAtual();
        if (ci && novo == CTX_CONFIRMADA) {
          if (operacao == CTX_OP_LISTA) {
            cat_definir_na_lista(atual, intencao);
            cat_definir_na_lista_imdb(operacaoImdb, intencao);
          } else {
            espelharAssistido(atual, ci, intencao);
          }
        }
        espelhoAplicado = 1;
        // THE HOME HAS TO CHANGE ON THE SPOT.
        //
        // cat_historico_definir_id only touches the side history table, and
        // no row reads from it: whoever assembles the rows is discovery,
        // from what Trakt answered. Without this request the change only
        // showed up on the next cycle — the report's "I mark watched and the home does not
        // refresh, I have to leave and come back".
        //
        // desc_remontar_fileiras reassembles WITHOUT NETWORK, from what is already in
        // memory; it is the same door that the row-limit change uses.
        desc_remontar_fileiras();
        montar();
      }
      // Removal through the panel confirmed: the menu leaves and the list, which has already
      // reassembled by the revision, keeps the focus on the next row. Failed: the
      // menu stays, with the "Nao foi possivel" of the subtitle.
      if (fecharAoConfirmar) {
        if (novo == CTX_CONFIRMADA) aberto = 0;
        fecharAoConfirmar = 0;
      }
    }
  }
}

// POINTER (#99): hovering over an option focuses it (the same variable as
// up/down); the click is OK. Clicking outside the card closes, like Back.
static void ponteiroCtxOpcao(int i, int b) { (void)b; if (i >= 0 && i < nOps) foco = i; }
static void ponteiroCtxFora(int a, int b) { (void)a; (void)b; aberto = 0; }

void ctx_desenhar(Uint32 agora) {
  const CatItem *ci;
  const char *estados[2];
  const char *mensagem = NULL;
  float a = anim, alt, x, y;
  int i, nEstados = 1;
  if (!aberto && holdAtivo) {
    float p = (float)(agora - holdDesde) / (float)NV_HOLD_MS;
    // The center follows the Saved panel when the press happens on it.
    float cx = dicaCx >= 0.0f ? dicaCx : NV_TELA_W * 0.5f;
    GfxRect anel = { cx - 24.0f, NV_TELA_H - 124.0f, 48.0f, 48.0f };
    if (p < 0.0f) p = 0.0f;
    if (p > 1.0f) p = 1.0f;
    gfx_anel(anel, 0.5f, 5.0f, 0.78f, 0.84f, 0.96f, 0.28f);
    gfx_anel_progresso(anel, 5.0f, p, 0.92f, 0.94f, 1.0f, 0.98f);
  }
  if (a < 0.01f) return;
  ci = itemAtual();
  if (!ci) return;
  if (estadoOperacao == CTX_PENDENTE)
    mensagem = operacao == CTX_OP_LISTA ? "Atualizando biblioteca..."
                                        : (intencao ? "Marcando como assistido..."
                                                    : "Desmarcando como assistido...");
  else if (estadoOperacao == CTX_CONFIRMADA)
    mensagem = operacao == CTX_OP_LISTA ? "Biblioteca atualizada"
                                        : (intencao ? "Marcado como assistido"
                                                    : "Desmarcado como assistido");
  else if (estadoOperacao == CTX_FALHA)
    mensagem = "Não foi possível atualizar. Tente novamente.";
  if (estadoOperacao == CTX_CONFIRMADA && operacao == CTX_OP_LISTA && avisoOp)
    mensagem = avisoOp;

  estados[0] = tituloSalvo(ci) ? "Na biblioteca" : "Fora da biblioteca";
  if (!strcmp(ci->tipo, "movie") || !strcmp(ci->tipo, "series")) {
    { int historico = historicoDe(ci);
      estados[1] = historico == 1 ? "Assistido"
                   : historico == 0 ? "Não assistido"
                   : ci->progresso > 0 ? "Progresso salvo"
                   : "Histórico não consultado"; }
    nEstados = 2;
  }

  { GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
    gfx_cor(tela, 0.0f, 0, 0, 0, 0.72f * a); }

  // NINE ROWS DON'T FIT at full height (Resume now card with Trakt and a
  // recommend service): past 7 the rows tighten so the card stays on screen.
  float linha = nOps > 7 ? 62.0f : CTX_LINHA, gapL = nOps > 7 ? 10.0f : CTX_GAP;
  alt = CTX_PAD * 2.0f + CTX_CAB +
        (float)nOps * (linha + gapL) - gapL + CTX_RODAPE;
  x = (NV_TELA_W - CTX_W) * 0.5f;
  y = (NV_TELA_H - alt) * 0.5f;
  if (aberto && a > 0.5f && ponteiro_ativo()) {
    ponteiro_alvo(0, 0, NV_TELA_W, NV_TELA_H, NULL, ponteiroCtxFora, 0, 0);
    ponteiro_alvo(x, y, CTX_W, alt, NULL, NULL, 0, 0);
  }
  // Rises from the bottom as it appears, like the app's other sheets.
  y += (1.0f - a) * 40.0f;

  // FLOATING CARD (the sidebar's "new look", owner, 21/09/2026):
  // truly 28 px corners (radius normalized by the shorter side, otherwise the
  // corner changes with the number of options), translucent background and ONE diffuse light in
  // the accent color coming in from the upper left corner, pinned to the card's
  // corners (GFX_LUZ). With the full-screen veil already paid for, it is the last
  // big layer here — and it measures the card, not the screen.
  float ar_, ag_, ab_; ajustes_acento(&ar_, &ag_, &ab_);
  { GfxRect p = { x, y, CTX_W, alt };
    float menor = alt < CTX_W ? alt : CTX_W, raio = 28.0f / menor;
    gfx_cor(p, raio, 0.055f, 0.058f, 0.068f, 0.94f * a);
    gfx_luz_canto(p, raio, CTX_W * 0.1f, -CTX_W * 0.1f, CTX_W * 0.65f, ar_, ag_, ab_, 0.22f * a); }

  { TxtLinha t = txt_linha(TXT_CAPTION2, "TÍTULO SELECIONADO", 174, 178, 188, 255);
    txt_desenhar_alpha(t, x + CTX_PAD, y + CTX_PAD, a * 0.95f); }
  { TxtLinha t = txt_linha_corta(TXT_HEADLINE, ci->titulo, 245, 248, 255, 255,
                                 CTX_W - CTX_PAD * 2.0f);
    txt_desenhar_alpha(t, x + CTX_PAD, y + CTX_PAD + 28.0f, a); }
  { const char *subtitulo = mensagem ? mensagem : "Opções do título";
    TxtLinha t = txt_linha(TXT_DET_META2, subtitulo, 150, 154, 163, 255);
    txt_desenhar_alpha(t, x + CTX_PAD, y + CTX_PAD + 70.0f, a * 0.9f); }

  // THE STATE BADGES COME FROM THE TABLE (badges.h) and HAVE A HIERARCHY: the
  // POSITIVE state ("Na biblioteca", "Assistido") lights up in accent at 18 %; the
  // negative or unknown one ("Fora da biblioteca", "Historico nao
  // consultado") is gray with muted text. Before they were two identical gray
  // pills and the person had to READ to know whether the title was already theirs.
  { float sx = x + CTX_PAD;
    float sy = y + CTX_PAD + 106.0f;
    int historico = historicoDe(ci);
    for (i = 0; i < nEstados; i++) {
      int positivo = i == 0 ? tituloSalvo(ci) : historico == 1;
      // "Progresso salvo" is the only state neither positive nor negative: neutral.
      int fraco = i == 0 ? !tituloSalvo(ci) : !(historico < 0 && ci->progresso > 0);
      sx += badge_desenhar(sx, sy, estados[i],
                           positivo ? BADGE_REALCE : fraco ? BADGE_APAGADO : BADGE_NEUTRO,
                           a) + BADGE_GAP;
    } }

  for (i = 0; i < nOps; i++) {
    float by = y + CTX_PAD + CTX_CAB + (float)i * (linha + gapL);
    GfxRect r = { x + CTX_PAD, by, CTX_W - CTX_PAD * 2.0f, linha };
    float f = focoAnim[i];
    if (aberto && a > 0.5f)
      ponteiro_alvo(r.x, r.y, r.w, r.h, ponteiroCtxOpcao, NULL, i, 0);
    // The menu used its own pill: 86px, fixed gray, TXT_PLR_CORPO and a
    // hand-drawn arrow. That made the actions look like they were from another screen. The
    // shared component concentrates height, radius, light, accent and legible ink;
    // here it only receives the option as a left-aligned primary action.
    // THE ICON SAYS WHAT THE OPTION DOES before the person reads — the same PNGs
    // as the round buttons of the title screen (gfx.h), so the menu and the detail
    // speak the same vocabulary: arrow = open, "+"/eye = library,
    // crossed/open eye = history, hidden = remove from the row, plane =
    // recommend.
    const char *icone = "avancar";
    switch (ops[i].acao) {
      case OP_LISTA:     icone = tituloSalvo(ci) ? "visto" : "mais"; break;
      case OP_ASSISTIDO: icone = historicoDe(ci) == 1
                                 ? "naovisto" : "visto"; break;
      case OP_TIRAR_CONTINUAR: icone = "oculto"; break;
      case OP_DO_INICIO: icone = "plr_rotate-ccw"; break;
      case OP_DISPENSAR: icone = "plr_x"; break;
      case OP_RECOMENDAR: icone = "recomendar"; break;
      case OP_AVALIAR: icone = "aj_star"; break;
      case OP_FILA: icone = fila_tem(ci->imdb) ? "check" : "aj_list-checks"; break;
      default: break;
    }
    botao_pilula(r, ops[i].rot, icone, f, 1, 1, a);
  }

  { const char *rodape = estadoOperacao == CTX_PENDENTE
                           ? "Voltar Fechar   Aguarde..."
                           : operacao != CTX_OP_NENHUMA
                           ? "↑ ↓ Navegar   OK Fechar   Voltar Fechar"
                           : "↑ ↓ Navegar   OK Selecionar   Voltar Fechar";
    TxtLinha t = txt_linha(TXT_CAPTION2, rodape,
                           155, 159, 169, 255);
    txt_desenhar_alpha(t, x + CTX_PAD,
                       y + alt - CTX_PAD - t.h, a * 0.86f); }
}
