// "Salvos" panel — the right-hand layer that the BLUE key opens. See
// salvospainel.h for what it replaced and why.
//
// WHAT IT SHOWS, and the decision is not obvious: the UNION of the three "want
// to watch" sources, not just the local list. The three land on the same mark
// (`CatItem.naLista`): the Trakt watchlist (descoberta.c), the account's
// library (contalib.c) and the local list (salvos.c). The "Salvos" tab of the
// Library screen already shows that union, and two screens called "Salvos"
// showing different sets would be exactly the defect the sibling app had with
// four "+" buttons.
//
// The local list comes in outside the catalog on purpose. It keeps title,
// poster and meta in its own file (see salvos.h), so the panel draws itself on
// the first frame of startup — before discovery answers. Without that the
// remote's fastest shortcut would open empty for ~20 s every time the TV turns
// on, which is precisely when someone presses it.
#include "salvospainel.h"
#include "salvos.h"
#include "simkl.h"
#include "recomenda.h"
#include "avisos.h"
#include "recenviar.h"
#include "catalogo.h"
#include "ctxmenu.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "anim.h"
#include "layout.h"
#include "ajustes.h"
#include "idioma.h"
#include "badges.h"
#include "botoes.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// Same footprint as the "Sua atividade" panel that it replaces (perfil.c drew
// at x=1120, 776x1032): whoever already had the gesture in muscle memory finds
// the layer in the same place, only with other content.
#define SP_X          1120.0f
#define SP_W           776.0f
#define SP_Y            24.0f
#define SP_H          1032.0f
#define SP_PAD          44.0f
#define SP_INTERNO    (SP_W - SP_PAD * 2.0f)
// TABS. They only exist when the recommendations service was compiled in
// (recomenda_ativo); without it the panel is exactly what it was, without a
// line more of chrome for a feature that does not exist in that package.
// THE TABS TAKE THE PLACE OF THE BIG TITLE, and not an extra strip. The lit
// pill already says which section the person is in — repeating that in a 40px
// "Salvos" right above would spend 76px of height to say the same thing twice,
// and the list would start lower in every package with the service on.
#define SP_ABAS_Y      (SP_Y + 56.0f)
#define SP_ABAS_H        52.0f
#define SP_ABA_GAP       14.0f
// 176, and not 200: the section gained 24 px of air of its own above the label
// (see SP_SECAO_H), so the list moves up so the first label is not 90 px from
// the tabs.
#define SP_LISTA_Y     176.0f
#define SP_LISTA_BASE (SP_Y + SP_H - 24.0f)
#define SP_POSTER_W     92.0f
#define SP_POSTER_H    138.0f
// 12 px between rows (owner, 21/09/2026); the focus pill has 6 px of vertical
// slack, so two neighboring pills would touch without overlapping.
#define SP_PASSO       150.0f
#define SP_FOCO_PADY     6.0f
// SECTION LABEL: 24 px of air above, the text (26), 8 px, a 1 px line at 8 %
// white and 13 px up to the first row. The larger air on top is what separates
// "Continuar" from the previous row without needing any box.
#define SP_SECAO_AR     24.0f
#define SP_SECAO_H      72.0f
// 28, and not 20: the "unread" dot lives in this gap, and with 20 it touched
// the first letter of the title — that is what the owner saw in the enlarged
// photo.
#define SP_TEXTO_X    (SP_PAD + SP_POSTER_W + 28.0f)
#define SP_TEXTO_W    (SP_INTERNO - SP_POSTER_W - 28.0f)
// Progress bar of the resume card: the same height as the one the home uses on
// the "Continuar assistindo" cards, so the two read as the same thing.
// A 300 track and the rest of the column for "T3E4 · 43 min restantes", which
// is the data that matters and goes in primary ink beside the track; the "≈35
// min assistidos" is secondary and goes below.
#define SP_BARRA_W     300.0f
#define SP_BARRA_LABEL_GAP 16.0f
#define SP_BARRA_H       6.0f
// Entry and exit with the SAME clock as the side menu (menu.c): the two layers
// appear in the same app and different timings read as a bug, not as style.
#define SP_ABRIR_MS    230.0f
#define SP_FECHAR_MS   150.0f
#define SP_VEU           0.58f
// THE TRAIL. The focused row here is a whole block in the highlight color, and
// not a ring: with the same spring in both directions (95 % in 120 ms) and the
// key held down going at ~10 rows/s, two or three rows above the focused one
// were still half lit — a tail of pills behind the focus. It is the most likely
// explanation for the owner's "leaving a trail" (24/09/2026), together with the
// irregular rhythm of 52 fps; it was not checked on the TV. The one that loses
// focus goes out in ~50 ms (95 %);
// the one that gains it stays on the app's spring. The spring is exp(-k*dt): the
// time is the same at 60 or at 30 frames per second.
#define SP_MOLA_DESFOCO 60.0f

// Row ceiling of the panel. IT WAS 200, with the local list able to have 300
// and the account 200 more: whatever went past 200 vanished from the panel
// without warning, and since the local list comes first in insertion order, the
// newest is precisely what vanished. Now it fits everything that can exist
// (local list + the whole catalog); the row vector lives on the heap and grows
// only up to what the real list has.
#define SP_MAX (SALVOS_MAX + CAT_MAX)

// An already resolved row: drawing does not go back to the catalog or the local
// list per frame.
//
// THE TEXTS ARE COPIED, NOT POINTED TO — and this brought the app down on the
// TV.
//
// The first version kept `const char *titulo` pointing into the CatItem, with a
// comment stating that the memory was stable. It is not: the `itens` vector in
// catalogo.c is on the heap and CHANGES BLOCK on every republication
// (cat_definir_tudo/cat_acrescentar_lote malloc the new block and free the old
// one). catalogo.c itself documents this on the swap line and holds ONE old
// block in `lixo` precisely because someone already read freed memory there —
// but a one-block slack does not save whoever keeps the pointer for several
// cycles.
//
// On the TV the result was a 218 MB core dump a few seconds after startup, when
// the second sync cycle republished the catalog (the log stopped right after
// "[contalib] biblioteca da conta aplicada"). On the Mac, without an account,
// the catalog was never republished and nothing happened — the defect only
// existed with real data.
//
// Copying costs ~800 bytes per row, on the heap and the size of the real list.
// It is the price of not depending on the lifetime of a block that another
// module swaps without warning.
typedef struct {
  char  titulo[160], poster[512], meta[96];
  char  id[24];
  int   serie;
  int   nota;
  int   progresso, temporada, episodio, restanteMin;
  long long quandoS;      // 0 = came from Trakt/account, we do not know when it entered
  // The two captions of the resume bar, built at rebuild and not on every frame:
  // they depend only on the progress, which only changes with the catalog (and
  // then the list is rebuilt). Rasterization was already cached in text.c — the
  // C9 log said "texto 0.0ms em 0 linhas" with the panel open —; this saves the
  // snprintfs and the i18n lookups of every visible row.
  char  txtRestante[96], txtVisto[96];
} SPLinha;

static SPLinha *linhas;
static int nLinhas, capLinhas;

// Room for `n` rows. Grows by doubling up to SP_MAX; 0 when there is no memory,
// and the caller stops adding (the list ends up short, but does not corrupt).
static int garantirLinhas(int n) {
  SPLinha *novo;
  int cap;
  if (n <= capLinhas) return 1;
  if (n > SP_MAX) return 0;
  cap = capLinhas ? capLinhas * 2 : 64;
  while (cap < n) cap *= 2;
  if (cap > SP_MAX) cap = SP_MAX;
  novo = (SPLinha *)realloc(linhas, sizeof *linhas * (size_t)cap);
  if (!novo) return 0;
  linhas = novo;
  capLinhas = cap;
  return 1;
}
static int nCont;            // quantas das primeiras linhas sao "Continuar"

// THE SOCIAL TAB. `foco == SP_FOCO_ABAS` is the top row, where left and right
// switch tabs; from zero down the D-pad is the usual one. A "focus outside the
// list" row instead of a separate mode because the rest of the panel (scroll,
// focus animation, clipping) keeps working with no change at all.
// THE AVISOS TAB is the notices center (avisos.h) inside this panel, to open
// whenever wanted and not only on the toast. It ALWAYS exists; Social only with
// the recommendations service.
enum { SP_ABA_SALVOS = 0, SP_ABA_SOCIAL = 1, SP_ABA_AVISOS = 2 };
#define SP_FOCO_ABAS (-1)
static int aba;
static RecItem recs[REC_MAX];
static int nRecs;

// THE SOCIAL TAB STOPPED BEING JUST A LIST. It now has four kinds of row with
// DIFFERENT HEIGHTS, and that is why this vector exists instead of a direct
// index into the recommendations list: scroll, focus and drawing have to agree
// on where row `i` starts, and the only way to guarantee that is for the three
// to ask the SAME place.
//
//   SPS_CONSENT_NAO / _SIM  the two answers to the first-entry question
//   SPS_REC                 a received recommendation
//   SPS_SUG                 someone the person may know
//   SPS_ADICIONAR           "Adicionar um amigo"
//   SPS_APARECER            the "do I appear to others?" switch
//
// WITH THE QUESTION ON SCREEN THE LIST HAS ONLY TWO ROWS, the two answers. It
// is not a separate screen with its own loop: the D-pad, scroll, focus
// animation and panel clipping already work for rows, and a second state
// machine for two pills would diverge from the first at the first fix.
//   SPS_AMIGO               a contact already added (photo + name), under the
//                           "Seus amigos" header (owner, 20/09/2026)
enum { SPS_CONSENT_NAO = 0, SPS_CONSENT_SIM, SPS_REC, SPS_SUG,
       SPS_ADICIONAR, SPS_APARECER, SPS_AMIGO };
typedef struct { unsigned char tipo; short idx; } SPSocial;
#define SP_SOCIAL_MAX (REC_MAX + REC_SUGESTOES_MAX + REC_CONTATOS_MAX + 4)
static SPSocial social[SP_SOCIAL_MAX];
static int nSocial;
static RecSugestao sugs[REC_SUGESTOES_MAX];
static int nSugs;
static RecContato ctts[REC_CONTATOS_MAX];
static int nCtts;
// Snapshot of the consent state at the last rebuild. The network thread may
// adopt a "yes" answered on ANOTHER TV in the middle of a cycle (see the
// reconciliation in recomenda.c), and without this mark the question would stay
// on screen after already being answered.
static int consentEstado = -1;

// Heights of the new rows. The recommendation keeps SP_POSTER_H + SPS_GAP, which
// is exactly the SP_PASSO from before — the tab did not change pace, it only
// gained neighbors.
// A FRIEND IS MORE COMPACT: it has no poster, badge or button, only identity
// and last activity. Giving it the same 112px as the suggestion made a simple
// row look like a featured card.
#define SPS_GAP         18.0f
#define SPS_H_CONSENT   84.0f
#define SPS_H_SUG      112.0f
#define SPS_H_AMIGO     88.0f
#define SPS_H_ACAO      60.0f
#define SPS_H_APARECER  88.0f
// Heights of the two text blocks that are NOT rows and therefore do not receive
// focus: the question's statement and the explanation of the empty state. They
// are constants and not measured because scroll needs them BEFORE drawing — and
// both were checked on the capture, which is the only useful judge here.
#define SPS_CONSENT_TOPO 400.0f
#define SPS_VAZIO_TOPO   320.0f

// THE "APPEAR" SWITCH. The measurements are for THREE METERS, and not copied
// from a phone.
//
// The math: on a 55" TV at 3 m, 80 px still leave the track clearly
// distinguishable, but take away the weight of an enlarged phone control. Since
// the TV focus turns the whole row into a target, the switch can be visually
// compact without reducing the action area.
//
// The knob is 30 px with 5 px of slack on each side: it stays legible and lets
// the capsule breathe without competing with the title.
#define SPS_SW_W        80.0f
#define SPS_SW_H        40.0f
#define SPS_SW_PAD       5.0f
#define SPS_SW_BOLA    (SPS_SW_H - SPS_SW_PAD * 2.0f)
#define SPS_SW_GAP      24.0f   // from the end of the text to the track
// EXTRA GAP BEFORE THE SWITCH. The 18 px of SPS_GAP separate rows of the SAME
// kind; here the list of people and actions ends and a setting that stays
// begins. It is 10 px, and not a section header: a label there would repeat the
// row's own title, which is exactly the form-like air we want to avoid.
#define SPS_SEP_APARECER 10.0f

static int aberto, foco, marcaCatN = -1;
static float entrada, scrollY;
// Speed of the 2nd-order scroll (anim_mola2): soft start, as on the home.
static float velY;
static float animFoco[SP_MAX];
// POSITION OF THE SWITCH KNOB, 0 = off, 1 = on. It is its OWN state and not a
// direct read of recomenda_aparecer() for a reason that is the whole purpose of
// this row: the slide is the only thing on screen that answers "did the OK
// CHANGE something" instead of "did the OK OPEN something". Without it the
// drawing would jump between two snapshots and go back to being a button.
// -1 = not read yet; the first update settles without sliding from nowhere.
static float animSw = -1.0f;
static char  pedido[24];
static int   temPedido;

// HOLDING OK ON A "SALVOS" ROW opens the poster menu (ctxmenu.c, panel mode):
// remove, more information, watched. A short press still opens the title — but
// now on RELEASE, and not on KEYDOWN: only on KEYUP do you know how long the
// finger stayed. It is the same measure as the home and the Agenda
// (NV_HOLD_MS), and the menu opens AT THE THRESHOLD, with the finger still on
// the button, as on the home: waiting for the release would leave the full bar
// on screen with nothing happening.
// 0 = no OK pressed down on a row. Only the Salvos tab arms it; the other tabs
// keep deciding on KEYDOWN, because there is nothing to hold in them.
static Uint32 okDesde;
// THE FOCUS FOLLOWS THE REMOVAL. On opening the menu, the panel keeps the title
// and what comes right after it; when the list rebuilds without the title, the
// focus goes to the next one — and not to "the same index", which after a
// removal via Trakt (the local row leaves first, the catalog copy only on the
// 2xx) would point to something else along the way.
static char   menuId[24], menuProximo[24];

int spainel_aberto(void)  { return aberto; }
int spainel_visivel(void) { return aberto || entrada > 0.002f; }

const char *spainel_pediu_abrir(void) {
  if (!temPedido) return NULL;
  temPedido = 0;
  return pedido;
}

static int ehSerie(const char *tipo, int nTemporadas) {
  return (tipo && !strcmp(tipo, "series")) || nTemporadas > 0;
}

// WHAT THE BUILT LIST SAW: the catalog and local list revisions at the instant
// of the rebuild. Rebuild when one of them goes up, and only then.
//
// IT WAS `cat_n() != marcaCatN || catTrocou()` — the count and the id of item
// 0. The snapshot had two opposite defects: it did not see a MARK change (a
// title saved by the account with the panel open did not show up) and, when it
// fired, the rebuild walked the whole catalog. With revisions the per-frame
// question is comparing two integers, and the rebuild only happens when there
// is something different to show (tests/salvospainel.sh counts how many times).
static unsigned marcaRevCat, marcaRevSalvos;
static int reconstrucoes, fundosPintados;
int spainel_n_reconstrucoes(void) { return reconstrucoes; }
int spainel_n_fundos(void) { return fundosPintados; }
static int listaVelha(void) {
  return marcaCatN < 0 || cat_revisao_itens() != marcaRevCat ||
         salvos_revisao() != marcaRevSalvos || cat_n() != marcaCatN;
}

// Builds the visible list. The union (local list + catalog) comes from
// salvos_uniao, and the reordering is done here:
//   1. the LOCAL list, in insertion order (it exists even without a catalog);
//   2. each TITLE that the catalog has marked as naLista and has not yet gotten
//      in;
//   3. the items WITH progress go to the top, becoming the "Continuar" section.
// The reordering is a stable insertion: within each section the order of the two
// passes is preserved, otherwise the list would dance on every rebuild.
//
// DEDUPLICATION IS NO LONGER DONE HERE. It was a strcmp of the ids already put
// in (`jaTem`), and the catalog keeps the series with progress as "tt123:1:2"
// next to the "tt123" of the local list and the account: Widows Bay showed up
// twice, both at the same episode, because the local row pulled the progress
// from that copy and the copy came in again on its own. salvos_uniao compares by
// title, and it is the same rule that tests/salvos.sh enforces.
static void legendasDaBarra(SPLinha *l);
static void reconstruir(void) {
  static SalvosEntrada *uniao;
  static int capUniao;
  int i, n, escrita = 0;
  // The revisions are read BEFORE reading the list: if discovery changes the
  // catalog in the middle of this rebuild, the stored revision stays stale and
  // the next frame rebuilds again, instead of storing the new one and losing the
  // change.
  unsigned revCat = cat_revisao_itens(), revSalvos = salvos_revisao();
  int catN = cat_n();
  reconstrucoes++;
  nLinhas = 0;
  n = salvos_n() + cat_n();
  if (n > SP_MAX) n = SP_MAX;
  if (n > capUniao) {
    SalvosEntrada *novo = (SalvosEntrada *)realloc(uniao, sizeof *uniao * (size_t)n);
    if (novo) { uniao = novo; capUniao = n; }
  }
  n = salvos_uniao(uniao, capUniao);
  for (i = 0; i < n && nLinhas < SP_MAX; i++) {
    const SalvoItem *s = uniao[i].local >= 0 ? salvos_item(uniao[i].local) : NULL;
    const CatItem *c = uniao[i].cat >= 0 ? cat_item(uniao[i].cat) : NULL;
    SPLinha *l;
    if (!s && !c) continue;
    if (!garantirLinhas(nLinhas + 1)) break;
    l = &linhas[nLinhas++];
    memset(l, 0, sizeof *l);
    if (s) {
      snprintf(l->id, sizeof l->id, "%s", s->id);
      snprintf(l->titulo, sizeof l->titulo, "%s", s->titulo);
      snprintf(l->poster, sizeof l->poster, "%s", s->poster);
      snprintf(l->meta, sizeof l->meta, "%s", s->meta);
      l->nota   = s->nota;
      l->quandoS = s->quandoS;
      l->serie  = ehSerie(s->tipo, 0);
    } else {
      snprintf(l->id, sizeof l->id, "%s", c->imdb);
      snprintf(l->titulo, sizeof l->titulo, "%s", c->titulo);
      snprintf(l->poster, sizeof l->poster, "%s", c->poster);
      snprintf(l->meta, sizeof l->meta, "%s", c->meta);
      l->nota   = c->nota;
    }
    // THE PROGRESS ONLY EXISTS IN THE CATALOG. The local list keeps what is its own
    // (title, poster, when it entered); resume position belongs to progresso.c
    // and changes without passing through here. Keeping a copy would go stale in
    // minutes.
    if (c) {
      l->progresso = c->progresso;
      l->temporada = c->temporada;
      l->episodio  = c->episodio;
      l->restanteMin = c->restanteMin;
      if (c->nota > 0) l->nota = c->nota;
      if (c->poster[0]) snprintf(l->poster, sizeof l->poster, "%s", c->poster);
      if (c->meta[0])   snprintf(l->meta, sizeof l->meta, "%s", c->meta);
      if (ehSerie(c->tipo, c->nTemporadas)) l->serie = 1;
    }
  }
  for (i = 0; i < nLinhas; i++) legendasDaBarra(&linhas[i]);
  // Stable: walks once and moves to the front whoever has progress.
  for (i = 0; i < nLinhas; i++) {
    if (linhas[i].progresso <= 0) continue;
    if (i != escrita) {
      SPLinha t = linhas[i];
      memmove(&linhas[escrita + 1], &linhas[escrita],
              sizeof(SPLinha) * (size_t)(i - escrita));
      linhas[escrita] = t;
    }
    escrita++;
  }
  nCont = escrita;
  marcaCatN = catN;
  marcaRevCat = revCat;
  marcaRevSalvos = revSalvos;
  // THE TABS' FOCUS (-1) IS NOT A FOCUS OUT OF RANGE. Without this guard, a
  // rebuild with an empty list would throw the focus back to row 0, which does
  // not exist, and the tabs row would lose its ring under the finger.
  if (menuId[0] && foco >= 0) {
    // With the panel's menu up (or just leaving), the focus goes by IDENTITY: it
    // stays on the title while it exists, and falls to the next one when it
    // leaves. The focus animation is not zeroed — the row that arrives at the
    // place lights up by the spring, without blinking.
    int achou = -1, prox = -1;
    for (i = 0; i < nLinhas; i++) {
      if (achou < 0 && salvos_mesmo_titulo(linhas[i].id, menuId)) achou = i;
      if (prox < 0 && menuProximo[0] && salvos_mesmo_titulo(linhas[i].id, menuProximo)) prox = i;
    }
    if (achou >= 0) foco = achou;
    else if (prox >= 0) foco = prox;
  }
  if (foco >= 0 && foco >= nLinhas) foco = nLinhas > 0 ? nLinhas - 1 : 0;
}

// 1 when the package has the recommendations service. With 0 there is no tab,
// no badge and not a line of network: the owner publishes builds without
// NUVIO_REC_URL.
static int temAbas(void) { return 1; }
// Social only exists with the service; without it the tabs are Salvos and
// Avisos.
static int temSocial(void) { return recomenda_ativo(); }
static int proximaAba(int de, int dir) {
  int a = de + dir;
  if (a == SP_ABA_SOCIAL && !temSocial()) a += dir;
  if (a < SP_ABA_SALVOS) return de;
  if (a > SP_ABA_AVISOS) return de;
  return a;
}

// How many rows the current tab draws. One function for both, otherwise scroll
// and drawing diverge at the first change.
static int nVisiveis(void) {
  // THE SOCIAL TAB ALWAYS HAS ONE EXTRA ROW: "Adicionar um amigo".
  //
  // Empty, it was a sentence saying there was nothing and nothing more — the
  // D-pad had nowhere to go down to, and that is exactly the state in which the
  // owner got stuck (1 person registered, 0 contacts on the server). Full, the
  // friends screen was only reachable from a poster's menu — that is, to add
  // someone you had to pick a movie first.
  if (aba == SP_ABA_SOCIAL) return nSocial;
  if (aba == SP_ABA_AVISOS) return avisos_lista_n();
  return nLinhas;
}

static float listaTopo(void) { return SP_LISTA_Y; }

// 1 while the first-entry question is on screen.
static int consentindo(void) {
  return aba == SP_ABA_SOCIAL && nSocial > 0 && social[0].tipo == SPS_CONSENT_NAO;
}

static float socialAlt(int i) {
  if (i < 0 || i >= nSocial) return 0.0f;
  switch (social[i].tipo) {
    case SPS_REC:       return SP_POSTER_H;
    case SPS_SUG:       return SPS_H_SUG;
    case SPS_AMIGO:     return SPS_H_AMIGO;
    case SPS_ADICIONAR: return SPS_H_ACAO;
    case SPS_APARECER:  return SPS_H_APARECER;
    default:            return SPS_H_CONSENT;
  }
}

// Space BEFORE row `i`, when there is one. There are two cases, and only one of
// them carries text:
//   SPS_SUG  the header that separates the recommendations from the suggestions.
//            Without it, an unknown name would appear right below a friend's
//            recommendation and read as the sender.
//   SPS_APARECER  mute gap. See SPS_SEP_APARECER.
// Whoever draws has to look at the type to know whether to write the label — a
// mute gap with the suggestions header on top would be worse than no gap.
static float socialAntes(int i) {
  if (i < 0 || i >= nSocial) return 0.0f;
  if (social[i].tipo == SPS_APARECER) return SPS_SEP_APARECER;
  if (social[i].tipo != SPS_SUG && social[i].tipo != SPS_AMIGO) return 0.0f;
  return (i == 0 || social[i - 1].tipo != social[i].tipo) ? SP_SECAO_H : 0.0f;
}

// Height of the text block that opens the list and does not receive focus.
static float socialTopo(void) {
  if (aba != SP_ABA_SOCIAL) return 0.0f;
  if (consentindo()) return SPS_CONSENT_TOPO;
  return nRecs == 0 ? SPS_VAZIO_TOPO : 0.0f;
}

// Copies the recommendations list into the panel. A COPY, not a pointer: the
// list in recomenda.c lives behind a mutex that the network thread rewrites,
// and that is exactly the error that brought this file down before (see the
// long note in SPLinha).
static void reconstruirSocial(void) {
  int i;
  nRecs = 0;
  nSugs = 0;
  nCtts = 0;
  nSocial = 0;
  consentEstado = -1;
  if (!temAbas()) return;
  consentEstado = recomenda_aparecer();

  // THE QUESTION COMES BEFORE EVERYTHING, and it is the whole list while it
  // lasts. It is not a poster over a list that can be read underneath: the
  // request was "when they enter the first time, ask", and a question that can
  // be ignored by scrolling the screen was not asked.
  //
  // THE "NO" COMES FIRST. It is the default answer, and the first row is the one
  // that receives focus when the D-pad goes down — whoever presses OK twice
  // without reading ends up on "no", which is the only side where erring costs
  // nobody anything.
  if (consentEstado == REC_APARECER_NAO_PERGUNTADO) {
    social[nSocial].tipo = SPS_CONSENT_NAO; social[nSocial].idx = 0; nSocial++;
    social[nSocial].tipo = SPS_CONSENT_SIM; social[nSocial].idx = 0; nSocial++;
    return;
  }

  for (i = 0; i < REC_MAX && nRecs < REC_MAX; i++)
    if (recomenda_item(i, &recs[nRecs])) nRecs++;
    else break;
  for (i = 0; i < REC_SUGESTOES_MAX && nSugs < REC_SUGESTOES_MAX; i++)
    if (recomenda_sugestao(i, &sugs[nSugs])) nSugs++;
    else break;

  for (i = 0; i < nRecs && nSocial < SP_SOCIAL_MAX; i++) {
    social[nSocial].tipo = SPS_REC; social[nSocial].idx = (short)i; nSocial++;
  }
  for (i = 0; i < nSugs && nSocial < SP_SOCIAL_MAX; i++) {
    social[nSocial].tipo = SPS_SUG; social[nSocial].idx = (short)i; nSocial++;
  }
  // THE FRIENDS ALREADY ADDED, with photo, before "Adicionar um amigo": the tab
  // said the code and offered to add, but never showed WHO was already in the
  // list.
  nCtts = recomenda_contatos(ctts, REC_CONTATOS_MAX);
  for (i = 0; i < nCtts && nSocial < SP_SOCIAL_MAX; i++) {
    social[nSocial].tipo = SPS_AMIGO; social[nSocial].idx = (short)i; nSocial++;
  }
  if (nSocial < SP_SOCIAL_MAX) {
    social[nSocial].tipo = SPS_ADICIONAR; social[nSocial].idx = 0; nSocial++;
  }
  // THE SWITCH CLOSES THE TAB, and does not live in Ajustes. It answers a
  // question that only makes sense looking at this list ("who sees me?"), and
  // whoever wants to change their mind will look for it where the question was
  // asked. The alternative in Ajustes is described in the report; the two can
  // coexist.
  if (nSocial < SP_SOCIAL_MAX) {
    social[nSocial].tipo = SPS_APARECER; social[nSocial].idx = 0; nSocial++;
  }
}

static void trocarAba(int nova) {
  if (!temAbas() || nova == aba) return;
  if (aba == SP_ABA_AVISOS) avisos_marcar_lidos();
  aba = nova;
  foco = SP_FOCO_ABAS;
  scrollY = 0.0f; velY = 0.0f;
  memset(animFoco, 0, sizeof animFoco);
  if (aba == SP_ABA_SOCIAL) {
    // IMMEDIATE QUERY on entering, so as not to show a stale list; and the badge
    // goes away because the person is looking right at it.
    //
    // THE ORDER MATTERS: the copy happens BEFORE marking as seen, so the tab's
    // BADGE zeroes and the rows' DOTS stay. They are different things — the
    // badge answers "is there anything new?" and the dot answers "which one is
    // new?", and erasing both at the same instant would leave the person looking
    // at a list without knowing why they were notified. On the next opening of
    // the panel the copy already reads visto=1 and the dots go away on their own.
    recomenda_pedir_agora();
    reconstruirSocial();
    // WITH THE QUESTION ON SCREEN NOTHING IS MARKED AS READ. The list is behind it:
    // erasing the badge now would say "you have already seen it" about a list
    // nobody saw, and the notice would not come back.
    if (!consentindo()) recomenda_marcar_vistas();
  }
}

void spainel_abrir(void) {
  if (aberto) return;
  aberto = 1;
  foco = 0;
  okDesde = 0;
  menuId[0] = menuProximo[0] = 0;
  aba = SP_ABA_SALVOS;
  scrollY = 0.0f; velY = 0.0f;
  memset(animFoco, 0, sizeof animFoco);
  // THE SWITCH OPENS AT THE STATE, and not by sliding to it. The answer may have
  // been reconciled with the server (answered on ANOTHER TV) with the panel
  // closed; without this the person would open the panel and see the knob move
  // by itself, which reads as "someone just touched this".
  animSw = -1.0f;
  reconstruir();
  reconstruirSocial();
}

void spainel_fechar(void) {
  if (aberto && aba == SP_ABA_AVISOS) avisos_marcar_lidos();
  aberto = 0;
}

// Height up to the TOP of row `i`, counting each section's header. It is not
// `i * SP_PASSO`: the "Não começados" label pushes everything after it, and
// without counting that push the scroll to the focused row is off by 54px —
// enough for the focused card to end up half hidden behind the header.
static float topoDe(int i) {
  float y;
  // THE SOCIAL TAB ADDS UP ROW BY ROW, and does not multiply by a fixed step: its
  // rows have four different heights. It was `i * SP_PASSO` while all of them
  // were recommendations; with a 112px suggestion in the middle, the
  // multiplication would be wrong from there on and the scroll would leave the
  // focus half outside the window.
  if (aba == SP_ABA_SOCIAL) {
    int k;
    y = socialTopo();
    for (k = 0; k < i && k < nSocial; k++)
      y += socialAntes(k) + socialAlt(k) + SPS_GAP;
    return y + socialAntes(i);
  }
  if (aba == SP_ABA_AVISOS) return avisos_lista_y(i, foco);
  // Label of the first section, always; plus that of "Não começados" for whoever
  // comes after it. With nCont == 0 there is no second section — the only one
  // that shows up is "Sua lista", and the second term has to be zero for
  // everyone.
  y = SP_SECAO_H + (float)i * SP_PASSO;
  if (nCont > 0 && i >= nCont) y += SP_SECAO_H;
  return y;
}

// A Salvos row in focus, that is, something the long OK can hold.
static int linhaSeguravel(void) {
  return aba == SP_ABA_SALVOS && foco >= 0 && foco < nLinhas;
}

int spainel_pode_opcoes_titulo(void) { return aberto && linhaSeguravel(); }

// Opens the poster menu over the focused row. The row becomes a CatItem with
// what the panel knows about it; the menu swaps in the catalog copy when it
// exists (see panel mode in ctxmenu.c).
static void abrirMenu(void) {
  CatItem c;
  const SPLinha *l;
  if (!linhaSeguravel()) return;
  l = &linhas[foco];
  memset(&c, 0, sizeof c);
  snprintf(c.imdb, sizeof c.imdb, "%s", l->id);
  snprintf(c.tipo, sizeof c.tipo, "%s", l->serie ? "series" : "movie");
  snprintf(c.titulo, sizeof c.titulo, "%s", l->titulo);
  snprintf(c.poster, sizeof c.poster, "%s", l->poster);
  snprintf(c.meta, sizeof c.meta, "%s", l->meta);
  c.nota = l->nota;
  c.progresso = l->progresso;
  c.temporada = l->temporada;
  c.episodio = l->episodio;
  c.restanteMin = l->restanteMin;
  snprintf(menuId, sizeof menuId, "%s", l->id);
  // The next one, or the previous when the row is the last: it is where the focus
  // goes if the title leaves the list.
  menuProximo[0] = 0;
  if (foco + 1 < nLinhas) snprintf(menuProximo, sizeof menuProximo, "%s", linhas[foco + 1].id);
  else if (foco > 0) snprintf(menuProximo, sizeof menuProximo, "%s", linhas[foco - 1].id);
  ctx_abrir_salvo(&c);
}

// The usual short press: hands over the IMDb and closes, app.c opens the title.
static void abrirLinha(void) {
  if (foco >= 0 && foco < nLinhas) {
    snprintf(pedido, sizeof pedido, "%s", linhas[foco].id);
    temPedido = 1;
    aberto = 0;
  }
}

static int teclaOk(SDL_Keycode k) {
  return k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE;
}

void spainel_evento(const SDL_Event *e) {
  SDL_Keycode k;
  if (!aberto) return;
  // THE RELEASE OF OK on a Salvos row: short opens the title, long opens the
  // menu (if spainel_atualizar has not already opened it at the threshold — a
  // slow frame or a test without a frame). A release without the KEYDOWN from
  // here is not a click: it is the OK that closed the poster menu, or the one
  // that opened the panel through another door.
  if (e->type == SDL_KEYUP) {
    if (okDesde && teclaOk(e->key.keysym.sym)) {
      Uint32 dur = SDL_GetTicks() - okDesde;
      okDesde = 0;
      if (dur >= NV_HOLD_MS) abrirMenu();
      else abrirLinha();
    }
    return;
  }
  if (e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  // Any other key in the middle undoes the gesture, as on the home
  // (observarHold).
  if (!teclaOk(k)) okDesde = 0;
  // The same "back" set that the side menu accepts, plus LEFT: the panel sits
  // against the right edge of the screen, so leaving through it is going left.
  // It is the gesture that perfil.c already had in this same position.
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
    spainel_fechar(); return;
  }
  // LEFT ON THE TABS ROW DOES NOT CLOSE IF THERE IS SOMEWHERE TO GO. Outside it,
  // and outside the first tab, it is still "leave through the edge" — the
  // gesture that perfil.c already had in this position.
  if (k == SDLK_LEFT) {
    if (temAbas() && foco == SP_FOCO_ABAS && aba != SP_ABA_SALVOS) {
      trocarAba(proximaAba(aba, -1)); return;
    }
    spainel_fechar(); return;
  }
  if (k == SDLK_RIGHT) {
    if (temAbas() && foco == SP_FOCO_ABAS) trocarAba(proximaAba(aba, 1));
    return;
  }
  if (k == SDLK_DOWN) {
    if (foco == SP_FOCO_ABAS) { if (nVisiveis() > 0) foco = 0; return; }
    if (foco + 1 < nVisiveis()) foco++;
    return;
  }
  if (k == SDLK_UP) {
    // FROM THE TOP OF THE LIST IT GOES UP TO THE TABS, and not nowhere. Without
    // this the only way to switch tabs would be to close and reopen the panel.
    if (foco == 0 && temAbas()) { foco = SP_FOCO_ABAS; return; }
    if (foco > 0) foco--;
    return;
  }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    if (foco == SP_FOCO_ABAS) {
      // OK on the tabs row toggles, for whoever did not discover the arrow.
      { int p = proximaAba(aba, 1); trocarAba(p == aba ? SP_ABA_SALVOS : p); }
      return;
    }
    if (aba == SP_ABA_AVISOS) {
      if (avisos_lista_ok(foco)) spainel_fechar();
      return;
    }
    if (aba == SP_ABA_SOCIAL) {
      if (foco < 0 || foco >= nSocial) return;
      switch (social[foco].tipo) {
        case SPS_CONSENT_NAO:
        case SPS_CONSENT_SIM:
          recomenda_responder_aparecer(social[foco].tipo == SPS_CONSENT_SIM);
          reconstruirSocial();
          // THE LIST STARTS FROM THE TOP after the answer. Keeping the focus on row 1
          // would leave the finger on top of a suggestion the person did not even
          // see appear, and the next OK would add it as a contact.
          foco = 0;
          scrollY = 0.0f; velY = 0.0f;
          memset(animFoco, 0, sizeof animFoco);
          recomenda_marcar_vistas();
          return;
        case SPS_SUG:
          // ONE ACTION, as the request asked: OK links. The server recomputes
          // the suggestions before accepting, so an id that is no longer in the
          // list (the person revoked between the screen and the OK) comes back
          // refused.
          if (social[foco].idx >= 0 && social[foco].idx < nSugs)
            recomenda_adicionar_sugerido(sugs[social[foco].idx].id);
          reconstruirSocial();
          if (foco >= nSocial) foco = nSocial > 0 ? nSocial - 1 : 0;
          return;
        case SPS_ADICIONAR:
          // THE FRIENDS SCREEN. The panel STAYS OPEN behind: the modal is a layer
          // on top of it and Back returns the focus here, instead of throwing
          // the person back to the home.
          recenviar_abrir_amigos();
          return;
        case SPS_AMIGO:
          // No action for now: the row exists to show who is already in the
          // list. Falling into `default` would open a recommendation's title by
          // the contact's index.
          return;
        case SPS_APARECER:
          // CHANGING YOUR MIND COSTS ONE OK, in both directions. No confirmation on
          // purpose: turning off is the safe direction, and asking "are you sure?"
          // to leave a list is the pattern that makes people give up leaving.
          recomenda_responder_aparecer(recomenda_aparecer() != REC_APARECER_SIM);
          reconstruirSocial();
          return;
        default:
          // THE ACTION THAT MATTERS IS OPENING THE TITLE, and the contract for that
          // already exists: the panel hands over the IMDb and app.c resolves. It
          // knows neither detail.c nor discovery, exactly as before.
          if (social[foco].idx >= 0 && social[foco].idx < nRecs) {
            snprintf(pedido, sizeof pedido, "%s", recs[social[foco].idx].imdb);
            temPedido = 1;
            aberto = 0;
          }
          return;
      }
    }
    // The decision is left to the release (or to the threshold, in
    // spainel_atualizar). The remote's auto-repeat does not rearm: the clock
    // belongs to the first KEYDOWN.
    if (linhaSeguravel() && !e->key.repeat && !okDesde) {
      okDesde = SDL_GetTicks();
      if (!okDesde) okDesde = 1;
    }
    return;
  }
}

void spainel_atualizar(float dt, Uint32 agora) {
  int i;
  float alvo, topo, base;
  (void)agora;
  // The "Segure OK" bar of the poster menu, centered on the panel while it owns
  // the D-pad; outside it, at the center of the screen as always.
  ctx_centro_dica(aberto && aba == SP_ABA_SALVOS ? SP_X + SP_W * 0.5f : -1.0f);
  if (!aberto) okDesde = 0;
  if (!aberto && entrada < 0.002f) {
    if (entrada != 0.0f) entrada = 0.0f;
    return;
  }
  // The catalog may have been republished with the panel open (discovery does
  // that several times per cycle), and the account may have marked a title.
  // Without rebuilding, the list would stay the one from the moment of opening.
  // See listaVelha: the per-frame question is two revisions, and not a snapshot
  // of the catalog.
  if (aberto && listaVelha()) reconstruir();
  // THE LONG OK THRESHOLD, with the finger still on the button (see okDesde).
  if (aberto && okDesde && SDL_GetTicks() - okDesde >= NV_HOLD_MS) {
    okDesde = 0;
    abrirMenu();
  }
  // "Mais informações" in the panel's menu: the same contract as the short press.
  { const char *id = ctx_pediu_detalhes_imdb();
    if (id && aberto) {
      snprintf(pedido, sizeof pedido, "%s", id);
      temPedido = 1;
      aberto = 0;
    } }
  // The menu left and the list already rebuilt what it had to rebuild: the focus
  // goes back to being by index, as always.
  if (menuId[0] && !ctx_aberto() && !listaVelha()) menuId[0] = menuProximo[0] = 0;
  // THE SOCIAL LIST ALSO CHANGES WITH THE PANEL OPEN: the recomenda.c thread
  // polls every 60 s, and a recommendation that arrives while the tab is on
  // screen has to show up. The copy is cheap (memcpy of up to 60 records) and
  // only happens with the Social tab visible.
  // THE SOCIAL LIST ALSO CHANGES WITH THE PANEL OPEN, and now for three reasons
  // and not one: a recommendation arrived, a suggestion arrived (or left), or
  // the answer about appearing was reconciled with the server — this last one
  // happens when the person answered YES on another TV and this device's record
  // adopted the answer. Without it the question would stay on screen already
  // answered.
  if (aberto && aba == SP_ABA_SOCIAL &&
      (nRecs != recomenda_n() || nSugs != recomenda_n_sugestoes() ||
       consentEstado != recomenda_aparecer())) {
    reconstruirSocial();
    if (foco >= nVisiveis()) foco = nVisiveis() > 0 ? nVisiveis() - 1 : 0;
  }

  entrada = anim_rampa(entrada, aberto ? 1.0f : 0.0f, dt,
                       aberto ? SP_ABRIR_MS : SP_FECHAR_MS);
  for (i = 0; i < nVisiveis() && i < SP_MAX; i++) {
    float a = (aberto && i == foco) ? 1.0f : 0.0f;
    animFoco[i] = ajustes_animacoes_reduzidas()
      ? a
      : anim_mola(animFoco[i], a, dt,
                  a > animFoco[i] ? NV_MOLA_FOCO : SP_MOLA_DESFOCO);
  }
  // THE SWITCH KNOB, on the same spring as the focus (NV_MOLA_FOCO, 95% in 120
  // ms): the two things happen on the same OK and different timings would read
  // as a bug.
  //
  // WITH REDUCED ANIMATIONS IT JUMPS, and stays legible — the state is in the
  // POSITION and the fill, never in the movement. The slide only adds the
  // reading of "this CHANGED", which is a gain for whoever can see it and not a
  // condition for understanding the control.
  { float alvoSw = (temAbas() && recomenda_aparecer() == REC_APARECER_SIM)
                   ? 1.0f : 0.0f;
    if (animSw < 0.0f) animSw = alvoSw;   // primeira leitura: assenta sem deslizar
    animSw = ajustes_animacoes_reduzidas()
           ? alvoSw : anim_mola(animSw, alvoSw, dt, NV_MOLA_FOCO); }
  // Scrolls the MINIMUM for the focused row to fit entirely, like the Library
  // grid. Aligning the focused one to the top throws the header out on the first
  // descent and the person loses sight of which panel they are in.
  alvo = scrollY;
  if (foco == SP_FOCO_ABAS) alvo = 0.0f;
  else if (nVisiveis() > 0 && foco >= 0 && foco < nVisiveis()) {
    float janela = SP_LISTA_BASE - listaTopo();
    topo = topoDe(foco);
    // THE HEIGHT OF THE FOCUSED ROW, and not always SP_POSTER_H: on the Social tab
    // the row can be 84, 112 or 138px, and using the largest would push the
    // scroll 54px beyond what is needed on a 104 switch.
    base = topo + (aba == SP_ABA_SOCIAL ? socialAlt(foco) : aba == SP_ABA_AVISOS ? avisos_lista_altura_linha(foco, foco) - 10.0f : SP_POSTER_H);
    if (base - alvo > janela) alvo = base - janela;
    if (topo - alvo < 0.0f) alvo = topo;
  }
  if (alvo < 0.0f) alvo = 0.0f;
  scrollY = anim_mola2_reduzida(&velY, scrollY, alvo, dt, NV_MOLA2_SCROLL,
                                ajustes_animacoes_reduzidas());
}

// "Salvo há 2 horas". THE WHOLE PHRASE goes through i18n as a FORMAT, not
// assembled from pieces: "há" and "atrás" swap places in the translation and a
// phrase patched together here would come out "2 horas ago" in English.
static void quandoTexto(char *dst, size_t tam, long long quandoS) {
  long long agora = (long long)time(NULL);
  long long d = agora - quandoS;
  if (quandoS <= 0) { dst[0] = 0; return; }
  if (d < 0) d = 0;
  if (d < 90)            snprintf(dst, tam, "%s", i18n("Salvo agora"));
  else if (d < 5400)     snprintf(dst, tam, i18n("Salvo há %d min"), (int)(d / 60));
  else if (d < 172800)   snprintf(dst, tam, i18n("Salvo há %d h"),   (int)(d / 3600));
  else                   snprintf(dst, tam, i18n("Salvo há %d dias"),(int)(d / 86400));
}

// The catalog keeps the position as a percentage and the remainder in minutes.
// With both values present, this is an honest approximation of the part already
// seen: remaining * p / (100 - p). We do not use p=100 (division by zero) nor
// invent minutes when the source only brought the percentage.
static int minutosAssistidosAprox(const SPLinha *l) {
  int p = l ? l->progresso : 0;
  if (p <= 0 || p >= 100 || l->restanteMin <= 0) return 0;
  return (int)(((float)l->restanteMin * (float)p /
                (100.0f - (float)p)) + 0.5f);
}

static void restanteTexto(char *dst, size_t tam, const SPLinha *l) {
  if (l->temporada > 0 && l->episodio > 0 && l->restanteMin > 0)
    snprintf(dst, tam, i18n("T%dE%d · %d min restantes"),
             l->temporada, l->episodio, l->restanteMin);
  else if (l->temporada > 0 && l->episodio > 0)
    snprintf(dst, tam, i18n("T%dE%d · retomar"), l->temporada, l->episodio);
  else if (l->restanteMin > 0)
    snprintf(dst, tam, i18n("%d min restantes"), l->restanteMin);
  else
    snprintf(dst, tam, "%s", i18n("Retomar"));
}

static void legendasDaBarra(SPLinha *l) {
  int vistoMin;
  l->txtRestante[0] = l->txtVisto[0] = 0;
  if (l->progresso <= 0) return;
  restanteTexto(l->txtRestante, sizeof l->txtRestante, l);
  vistoMin = minutosAssistidosAprox(l);
  if (vistoMin > 0) {
    char mins[80];
    snprintf(mins, sizeof mins, i18n("%d min assistidos"), vistoMin);
    snprintf(l->txtVisto, sizeof l->txtVisto, "≈%s", mins);
  } else {
    snprintf(l->txtVisto, sizeof l->txtVisto, i18n("%d%% assistido"), l->progresso);
  }
}


// The focus arrives as a spring, but the surface does not need to obey a
// straight line. The smoothstep lets the first pixels settle into the dark
// background and holds the last glow of the accent — a more "material" entrance
// without creating overshoot or a longer animation.
static float focoVisual(float f) {
  f = anim_clamp(f, 0.0f, 1.0f);
  return f * f * (3.0f - 2.0f * f);
}

// A single recipe for the side: neutral at rest; on focus, solid accent fill,
// ink by contrast and a short halo to stand out without an excessive aureole.
static void superficieItem(GfxRect r, float raio, float f, float a) {
  float cr, cg, cb, v = focoVisual(f);
  ajustes_acento(&cr, &cg, &cb);
  gfx_cor(r, raio, .062f, .066f, .079f, .92f * a);
  if (v > .001f) {
    // Cards are much taller than buttons; reducing the light keeps the halo from
    // invading the row above and the one below during scroll.
    botao_luz(r, v * .5f, a);
    gfx_cor(r, raio, cr, cg, cb, v * a);
  }
}

// Both colors are already in the text cache. What changes per frame is only the
// opacity, never the rasterization key: the title and the meta make the same
// crossing as the surface, without the light/dark snap in the middle of the
// spring.
static void txt_foco_transicao(TxtLinha repouso, TxtLinha foco,
                               float x, float y, float f, float a) {
  if (f < 0.999f)
    txt_desenhar_alpha(repouso, x, y, a * (1.0f - f));
  if (f > 0.001f)
    txt_desenhar_alpha(foco, x, y, a * f);
}

// The badges need to follow the main text. The background uses the same table
// as BADGE_NEUTRO/BADGE_SOBRE_REALCE in badges.c, but interpolated in a single
// capsule so there is no second overlapping pill during the crossfade.
static float badge_foco_transicao(float x, float y, const char *texto,
                                  float f, float a) {
  TxtLinha repouso, foco;
  GfxRect p;
  // The inner badge is a neutral, opaque piece; it does not repeat the card's
  // accent nor depend on transparency to separate metadata from the background.
  repouso = txt_linha(TXT_CAPTION2, texto, 235, 235, 235, 255);
  foco = txt_linha(TXT_CAPTION2, texto, 226, 226, 226, 255);
  p.x = x; p.y = y; p.w = (float)repouso.w + BADGE_PADX * 2.0f; p.h = BADGE_H;
  gfx_cor(p, 0.5f, .095f, .102f, .116f, a);
  txt_foco_transicao(repouso, foco, x + BADGE_PADX,
                     y + (BADGE_H - (float)repouso.h) * 0.5f, f, a);
  return p.w;
}

static void badge_imdb_foco_transicao(float x, float y, int nota,
                                      float f, float a, int tintaFoco) {
  char texto[8];
  TxtLinha repouso, foco, marca;
  GfxRect p;
  if (nota <= 0) return;
  snprintf(texto, sizeof texto, ajustes_idioma_ingles() ? "%d.%d" : "%d,%d",
           nota / 10, nota % 10);
  repouso = txt_linha(TXT_CAPTION2, texto, 235, 235, 235, 255);
  foco = txt_linha(TXT_CAPTION2, texto, tintaFoco, tintaFoco, tintaFoco, 255);
  p.x = x; p.y = y; p.w = BADGE_IMDB_W; p.h = BADGE_H;
  // The yellow mark does not change state; only the rating follows the row's
  // text. That way there is no second semi-transparent yellow over the first.
  gfx_cor(p, 5.0f / BADGE_H, 0.961f, 0.773f, 0.094f, a);
  marca = txt_linha(TXT_MINI, "IMDb", 10, 10, 10, 255);
  txt_desenhar_alpha(marca, p.x + (p.w - (float)marca.w) * 0.5f,
                     p.y + (p.h - (float)marca.h) * 0.5f, a);
  txt_foco_transicao(repouso, foco,
                     x + BADGE_IMDB_W + BADGE_IMDB_GAP,
                     y + (BADGE_H - (float)repouso.h) * 0.5f, f, a);
}

// SECTION LABEL ("Continuar", "Nao comecados", "Seus amigos"): CAPTION2 at
// 165 with SP_SECAO_AR of air above and a 1 px line at 8 % white below, from
// edge to edge of the column. The line is what separates the section from the
// previous list without a box or color — the label stuck to the first row
// (owner's photo, 21/09/2026) read as part of the title. `y` is the top of the
// SP_SECAO_H block that the next row will occupy.
static void desenhaSecao(float x, float y, const char *rotulo, float a) {
  TxtLinha t = txt_linha(TXT_CAPTION2, rotulo, 165, 168, 178, 255);
  float ty = y + SP_SECAO_AR;
  txt_desenhar_alpha(t, x, ty, a * 0.95f);
  gfx_cor((GfxRect){ x, ty + (float)t.h + 8.0f, SP_INTERNO, 1.0f }, 0.0f,
          1.0f, 1.0f, 1.0f, 0.08f * a);
}

// `dx` is the entrance animation's offset. It MUST get all the way here: the
// rows are drawn in absolute coordinates, and without adding the same `dx` as
// the panel they would stay still at the final place while the frame is still
// sliding — the content would appear before the box that contains it.
static void desenhaLinha(int i, float dx, float y, float a) {
  const SPLinha *l = &linhas[i];
  float f = animFoco[i];
  float px = SP_X + dx + SP_PAD, tx = SP_X + dx + SP_TEXTO_X;
  char buf[192];
  GfxRect poster = { px, y, SP_POSTER_W, SP_POSTER_H };
  float v = focoVisual(f);
  int tintaFoco = ajustes_tinta_foco();
  int tintaFoco2 = ajustes_tinta_foco2();

  if (f > 0.01f) {
    GfxRect r = { px - 12.0f, y - SP_FOCO_PADY, SP_INTERNO + 24.0f,
                  SP_POSTER_H + SP_FOCO_PADY * 2.0f };
    superficieItem(r, 14.0f / r.h, f, a);
  } else {
    GfxRect r = { px - 12.0f, y - SP_FOCO_PADY, SP_INTERNO + 24.0f,
                  SP_POSTER_H + SP_FOCO_PADY * 2.0f };
    superficieItem(r, 14.0f / r.h, 0.0f, a);
  }

  // BY THE DRAW WIDTH (92), and not tex_obter: this one decoded each poster at
  // 640 wide (~2.4 MB) to draw it at 92: 121 scrolled saved items ask for ~290 MB
  // from a 300 cache (the C9 log of 24/09, with the panel open, showed
  // gpu-cache=221 269MB), and each frame sampled textures seven times larger
  // than the destination. tex_cache.h: "Prefira esta a tex_obter em qualquer arte
  // de lista". The Library already did it this way (96).
  { GLuint tex = l->poster[0] ? tex_obter_larg(l->poster, SP_POSTER_W) : 0;
    if (tex) {
      gfx_tex_aspect_atual = tex_aspecto(l->poster);
      gfx_rect(poster, tex, GFX_CARD, 0.0f, 0.0f, 0.0f, 0.08f, 0, 0, 0, a);
      gfx_tex_aspect_atual = 0.0f;
    } else {
      // VISIBLE skeleton (#2C2C2C), the same as the home and the library: a
      // rectangle in the background color reads as a broken card, not as loading.
      gfx_cor(poster, 0.08f, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G,
              NV_COR_ESQUELETO_B, a);
    } }

  // THE INK CROSSFADES between two fixed textures from the cache. Before, it
  // swapped in a step in the middle of the spring: over the white accent that was
  // exactly the "flash" in the capture — the card was already light, but the text
  // still looked like at-rest for one frame. The two keys are stable; only the
  // alpha varies.
  {
    // Do not add channels at 255: the cache accepts bytes and the overflow turns
    // white into red when the accent asks for light ink.
    { TxtLinha repouso = txt_linha_corta(TXT_CALLOUT, l->titulo,
                                         245, 245, 245, 255, SP_TEXTO_W);
      TxtLinha foco = txt_linha_corta(TXT_CALLOUT, l->titulo,
                                      tintaFoco, tintaFoco, tintaFoco, 255, SP_TEXTO_W);
      txt_foco_transicao(repouso, foco, tx, y + 4.0f, v, a); }
    // META: type, year and rating are badges from the same table. The loose star
    // that existed here did not say where the rating came from and even
    // duplicated the IMDb when the mark was drawn beside it.
    { float bx = tx, by = y + 42.0f;
      float w;
      w = badge_foco_transicao(bx, by, i18n(l->serie ? "Série" : "Filme"), v, a);
      bx += w + BADGE_GAP;
      if (l->meta[0]) {
        w = badge_foco_transicao(bx, by, l->meta, v, a);
        bx += w + BADGE_GAP;
      }
      if (l->nota > 0 && bx + badge_imdb_largura(l->nota) <= tx + SP_TEXTO_W)
        badge_imdb_foco_transicao(bx, by, l->nota, v, a, tintaFoco); } }

  if (l->progresso > 0) {
    float p = anim_clamp(l->progresso / 100.0f, 0.0f, 1.0f);
    GfxRect trilho = { tx, y + 90.0f, SP_BARRA_W, SP_BARRA_H };
    GfxRect cheio  = { tx, y + 90.0f, SP_BARRA_W * p, SP_BARRA_H };
    float pr, pg, pb;
    ajustes_acento(&pr, &pg, &pb);
    // Dark gray TRACK (white at 14 % over the panel) and FILL IN THE HIGHLIGHT
    // COLOR (owner, 21/09/2026) — it was white at rest and the bar did not say it
    // was the same thing as the home cards' bar. Over the focused row (surface in
    // the highlight color) the track is the ink at 22 % and the fill is the full
    // ink: highlight on highlight vanished.
    // THE SAME ink as the row's text (ajustes_acento_tinta), and not a step of
    // its own: with the step at 0.52 the bar came out dark over the blue while
    // the text beside it came out white — two criteria for the same surface.
    { float ti = ajustes_acento_tinta(NULL, NULL, NULL);
      // Two small layers, both over the same bar: the reading of the progression
      // never disappears while the row changes surface.
      gfx_cor(trilho, 0.5f, 1.0f, 1.0f, 1.0f, 0.14f * (1.0f - v) * a);
      gfx_cor(trilho, 0.5f, ti, ti, ti, 0.22f * v * a);
      if (cheio.w > SP_BARRA_H) {
        gfx_cor(cheio, 0.5f, pr, pg, pb, (1.0f - v) * a);
        gfx_cor(cheio, 0.5f, ti, ti, ti, v * a);
      } }
    // The time already watched comes from the same real position/remaining of the
    // catalog. When there is enough duration to derive minutes, the "≈" prefix
    // makes the rounding clear; without that, it falls back to a percentage
    // instead of fabricating time. The label sits beside the bar, in a fixed
    // reserved width: that way the track width does not change every frame nor
    // rasterize a new line.
    // HIERARCHY (owner, 21/09/2026): what is LEFT is the data — "T3E4 · 43 min
    // restantes" in primary ink beside the track; the "≈35 min assistidos" is
    // context and goes below, in secondary. Before, both had the same color and
    // the remainder stayed in the background.
      { int c2Repouso = 168;
        float labelX = tx + SP_BARRA_W + SP_BARRA_LABEL_GAP;
      { TxtLinha repouso = txt_linha_corta(TXT_CAPTION, l->txtRestante, 235, 235, 235, 255,
                                           SP_TEXTO_W - SP_BARRA_W - SP_BARRA_LABEL_GAP);
        TxtLinha foco = txt_linha_corta(TXT_CAPTION, l->txtRestante, tintaFoco, tintaFoco,
                                        tintaFoco, 255,
                                        SP_TEXTO_W - SP_BARRA_W - SP_BARRA_LABEL_GAP);
        txt_foco_transicao(repouso, foco, labelX,
                           y + 90.0f + (SP_BARRA_H - (float)repouso.h) * 0.5f, v, a); }
      { TxtLinha repouso = txt_linha(TXT_CAPTION2, l->txtVisto, c2Repouso, c2Repouso + 4,
                                     c2Repouso + 14, 255);
        TxtLinha foco = txt_linha(TXT_CAPTION2, l->txtVisto, tintaFoco2,
                                  tintaFoco2, tintaFoco2, 255);
        txt_foco_transicao(repouso, foco, tx, y + 108.0f, v, a * 0.95f); } }
  } else {
    quandoTexto(buf, sizeof buf, l->quandoS);
    if (buf[0]) {
      TxtLinha repouso = txt_linha_corta(TXT_CAPTION, buf, 168, 172, 183, 255, SP_TEXTO_W);
      TxtLinha foco = txt_linha_corta(TXT_CAPTION, buf, tintaFoco2,
                                      tintaFoco2, tintaFoco2, 255, SP_TEXTO_W);
      txt_foco_transicao(repouso, foco, tx, y + 92.0f, v, a * 0.9f);
    }
  }
}

// A Social tab row: poster, title, the FACE and name of whoever sent it,
// movie-or-series, the IMDb rating, the phrase — and, when not yet read, the
// accent bar on the left edge.
//
// The poster is the SAME tex_cache as the rest of the app; the recommendation
// keeps the poster URL, the avatar's and the rating in its own file
// (recomenda.h), so the row draws itself without depending on the catalog. THAT
// IS THE POINT: the recommended title is usually NOT in the recipient's catalog
// — if the rating were looked up there, it would show up precisely on the rows
// where it matters least.
//
// THE FOUR BANDS, inside the poster's 138px:
//   +0    title                        (TXT_CALLOUT, 28)
//   +38   30 disc + "Nome · há 2 h"
//   +76   badges: [Filme] [IMDb 8,3]   (REC_SELO_H = 30)
//   +108  the phrase between quotes    (TXT_CAPTION, 22)
#define SPR_AVATAR   30.0f
#define SPR_AV_GAP   12.0f
#define SPR_Y_NOME   38.0f
#define SPR_Y_SELOS  76.0f
#define SPR_Y_FRASE 108.0f
// "Not yet read" bar on the row's left edge.
#define SPR_BARRA_W   6.0f
// THE SUGGESTION ROW. 56 is the same disc as the opening card (RC_AVATAR) and
// the smallest in which the INITIAL can still be read at 3 m — a Nuvio account
// suggestion almost never has a photo, so the initial is the common case and
// not the exception.
#define SPS_SUG_AV   56.0f
#define SPS_SUG_GAP  18.0f
#define SPS_SUG_PADX 14.0f
#define SPS_AMIGO_AV 48.0f
#define SPS_AMIGO_GAP 16.0f

// `linha` is the position in the tab's list (where the focus animation comes
// from) and `idx` the position in the recommendations list. The two coincide
// today — the recommendations come first — and are separate parameters so they
// keep coinciding by construction and not by luck on the day something comes in
// before.
static void desenhaRecLinha(int linha, int idx, float dx, float y, float a) {
  const RecItem *r = &recs[idx];
  float f = (linha >= 0 && linha < SP_MAX) ? animFoco[linha] : 0.0f;
  float px = SP_X + dx + SP_PAD, tx = SP_X + dx + SP_TEXTO_X;
  char buf[320], quando[64];
  GfxRect poster = { px, y, SP_POSTER_W, SP_POSTER_H };

  { GfxRect card = { px - 12.0f, y - SP_FOCO_PADY, SP_INTERNO + 24.0f,
                     SP_POSTER_H + SP_FOCO_PADY * 2.0f };
    superficieItem(card, 14.0f / card.h, f, a); }

  if (!r->visto) {
    // THE "UNREAD" MARK IS A BAR, and no longer a 10px dot.
    //
    // The dot lived in the gap between the poster and the text, had the area of
    // a grain of rice at three meters and vanished completely when the row gained
    // the light focus pill (blue 0.42/0.72/0.98 over white 0.96). The bar takes
    // the poster's WHOLE height at the layer's edge, where nothing else draws, and
    // that is why it stays visible with and without focus.
    //
    // IN THE DEVICE'S ACCENT COLOR, and not the hardwired blue from before: the
    // owner picks the accent in Ajustes and every state mark in the app already
    // obeys it.
    //
    // AND THAT IS WHY IT STAYS OUTSIDE THE FOCUS PILL, at px-24 against the px-12
    // where the pill begins. The DEFAULT accent is WHITE: painted inside the light
    // pill, the bar would vanish precisely on the row where the finger is.
    // CHECKED in both captures — OCEANO theme (blue) and default theme (white).
    //
    // THE RADIUS IS 3px EXPRESSED IN HEIGHTS, and not 0.5: the SDF in gfx.c
    // normalizes by the rectangle's HEIGHT (uAspect = w/h), so 0.5 on a 6x138
    // rectangle asks for a 69px radius and what comes out is a pointed 50px
    // lens — which is exactly what the first capture showed.
    float ar, ag, ab;
    GfxRect barra = { px - 24.0f, y, SPR_BARRA_W, SP_POSTER_H };
    ajustes_acento(&ar, &ag, &ab);
    { float ti = anim_mistura(ar, ajustes_acento_tinta(NULL, NULL, NULL),
                              focoVisual(f));
      ar = ag = ab = ti; }
    gfx_cor(barra, SPR_BARRA_W * 0.5f / SP_POSTER_H, ar, ag, ab, a);
  }

  { GLuint tex = r->poster[0] ? tex_obter_larg(r->poster, SP_POSTER_W) : 0;
    if (tex) {
      gfx_tex_aspect_atual = tex_aspecto(r->poster);
      gfx_rect(poster, tex, GFX_CARD, 0.0f, 0.0f, 0.0f, 0.08f, 0, 0, 0, a);
      gfx_tex_aspect_atual = 0.0f;
    } else {
      gfx_cor(poster, 0.08f, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G,
              NV_COR_ESQUELETO_B, a);
    } }

  { TxtLinha repouso = txt_linha_corta(TXT_CALLOUT, r->titulo,
                                        245, 245, 245, 255, SP_TEXTO_W);
    TxtLinha foco = txt_linha_corta(TXT_CALLOUT, r->titulo,
                                     ajustes_tinta_foco(),
                                     ajustes_tinta_foco(),
                                     ajustes_tinta_foco(), 255, SP_TEXTO_W);
    txt_foco_transicao(repouso, foco, tx, y + 2.0f, focoVisual(f), a); }

  // "Gustavo · há 2 h" — the PARTS go through i18n and the join does not, for the
  // same reason as metaTexto: the table key is a whole string, and the assembled
  // phrase would never exist as a key.
  rec_quando_texto(quando, sizeof quando, r->criado);
  if (quando[0]) snprintf(buf, sizeof buf, "%s · %s", r->deNome, quando);
  else           snprintf(buf, sizeof buf, "%s", r->deNome);
  // The TWO lower lines invert together with the title: with the light pill,
  // light gray on light is illegible — that is what the capture showed before
  // this existed.
  { int esc = f > 0.5f;
    int c2 = esc ? ajustes_tinta_foco2() : 168;
    int c3 = esc ? ajustes_tinta_foco2() : 214;
    // THE PHOTO DISC BEFORE THE NAME. With four recommendations on screen, the face
    // is what tells one row from another before any reading — it was the owner's
    // request, and it is the only item in the row that does not depend on
    // reading.
    { GfxRect av = { tx, y + SPR_Y_NOME, SPR_AVATAR, SPR_AVATAR };
      rec_avatar(av, r->deAvatar, r->deNome, r->de, a); }
    { float nx = tx + SPR_AVATAR + SPR_AV_GAP;
      TxtLinha t = txt_linha_corta(TXT_CAPTION2, buf, c2, c2 + 4, c2 + 14, 255,
                                   SP_TEXTO_W - (SPR_AVATAR + SPR_AV_GAP));
      txt_desenhar_alpha(t, nx, y + SPR_Y_NOME + (SPR_AVATAR - t.h) * 0.5f,
                         a * 0.95f); }
    // MOVIE OR SERIES, AND THE RATING. `tipo` has always existed in RecItem and was
    // never drawn: the row did not say whether the friend was sending a
    // two-hour movie or eight seasons.
    { float sx = tx;
      sx += rec_selo_tipo(sx, y + SPR_Y_SELOS, r->tipo, esc, a) + REC_SELO_GAP;
      rec_selo_imdb(sx, y + SPR_Y_SELOS, r->nota, esc, a); }
    { const char *frase = rec_frase(r);
      if (frase[0]) {
        snprintf(buf, sizeof buf, "\xe2\x80\x9c%s\xe2\x80\x9d", frase);
        { TxtLinha t = txt_linha_corta(TXT_CAPTION, buf, c3, c3 + 4, c3 + 14, 255,
                                       SP_TEXTO_W);
          txt_desenhar_alpha(t, tx, y + SPR_Y_FRASE, a * 0.95f); }
      } } }
}

// THE TABS ROW. No color animation on purpose: the color is part of the key of
// text.c's line cache, and a color per frame creates a TTF rasterization and a
// GL texture per frame — with the budget exceeded, the line is simply NOT DRAWN
// (see the long note in ctxmenu.c). The focus shows in the ring, which is
// geometry and costs no text.
// Width of the tabs strip, so the header count stops before it.
static float abasLargura(void) {
  const char *rot[3]; int i; float w = 0.0f;
  int novasRec = recomenda_n_novas(), novasAv = avisos_n_novos();
  rot[SP_ABA_SALVOS] = "Salvos"; rot[SP_ABA_SOCIAL] = "Social"; rot[SP_ABA_AVISOS] = "Avisos";
  for (i = 0; i < 3; i++) {
    int ativa = (i == aba);
    int novas = i == SP_ABA_SOCIAL ? novasRec : i == SP_ABA_AVISOS ? novasAv : 0;
    TxtLinha t;
    if (i == SP_ABA_SOCIAL && !temSocial()) continue;
    t = txt_linha(TXT_CALLOUT, i18n(rot[i]), 176, 176, 176, 255);
    w += t.w + (ativa ? 20.0f : 0.0f) + ((!ativa && novas > 0) ? 34.0f : 0.0f) + SP_ABA_GAP;
  }
  return w;
}

static void desenhaAbas(float dx, float a) {
  const char *rot[3];
  float x = SP_X + dx + SP_PAD;
  int i, novasRec = recomenda_n_novas(), novasAv = avisos_n_novos();
  rot[SP_ABA_SALVOS] = "Salvos";
  rot[SP_ABA_SOCIAL] = "Social";
  rot[SP_ABA_AVISOS] = "Avisos";
  for (i = 0; i < 3; i++) {
    int ativa = (i == aba);
    int focada = ativa && foco == SP_FOCO_ABAS;
    int cor = focada ? ajustes_tinta_foco() : ativa ? 245 : 176;
    int novas = i == SP_ABA_SOCIAL ? novasRec : i == SP_ABA_AVISOS ? novasAv : 0;
    TxtLinha t;
    if (i == SP_ABA_SOCIAL && !temSocial()) continue;
    t = txt_linha(TXT_CALLOUT, i18n(rot[i]), cor, cor, cor, 255);
    // The badge only appears on the tab that is NOT open. It answers "is there
    // anything new there?"; with the Social tab on screen, the list itself
    // answers that, and the number would be repeated two centimeters from the
    // header count.
    // THE BADGE IS SMALL AND LIVES INSIDE THE PILL (owner, 20/09/2026: "o numero
    // ta feio, menos amador"): 24 px, TXT_MINI numeral, 10 px after the label,
    // and the pill grows for it — before it was 32 px stuck to the edge, and the
    // header count came right behind with no slack.
    float selo = (!ativa && novas > 0) ? 34.0f : 0.0f;
    float margem = ativa ? 20.0f : 0.0f;
    GfxRect p = { x, SP_ABAS_Y, t.w + margem + selo, SP_ABAS_H };
    // The active tab stays as a label and short indicator when the list has focus;
    // it only becomes an accent pill when the D-pad is really on the tabs strip.
    if (focada) superficieItem(p, NV_RAIO_PILL, 1.0f, a);
    else if (ativa) {
      float ar, ag, ab;
      ajustes_acento(&ar, &ag, &ab);
      gfx_cor((GfxRect){x + 6.0f, SP_ABAS_Y + SP_ABAS_H - 3.0f,
                         t.w + 8.0f, 3.0f}, 0.5f, ar, ag, ab, a);
    }
    txt_desenhar_alpha(t, x + (ativa ? 10.0f : 0.0f),
                       SP_ABAS_Y + (SP_ABAS_H - t.h) * 0.5f, a);
    if (selo > 0.0f) {
      char n[16];
      GfxRect b;
      TxtLinha tn;
      float br, bg, bb;
      snprintf(n, sizeof n, "%d", novas > 99 ? 99 : novas);
      ajustes_acento(&br, &bg, &bb);
      { int ink = ajustes_tinta_foco();
        tn = txt_linha(TXT_MINI, n, ink, ink, ink, 255); }
      b.w = 24.0f; b.h = 24.0f;
      b.x = x + t.w + 10.0f;
      b.y = SP_ABAS_Y + (SP_ABAS_H - b.h) * 0.5f;
      gfx_rect(b, 0, GFX_DISCO, 0, 0, 0, 0, br, bg, bb, a);
      txt_desenhar_alpha(tn, b.x + (b.w - tn.w) * 0.5f,
                         b.y + (b.h - tn.h) * 0.5f, a);
    }
    x += p.w + SP_ABA_GAP;
  }
}

// THE EMPTY STATE SAYS WHY IT IS EMPTY, and not only that it is.
//
// The previous version said "quando um amigo mandar um filme, ele aparece aqui",
// which is true and helps with nothing: the owner had ZERO contacts and the
// screen gave no hint that a step was missing — the Trakt link only reaches
// whoever ALREADY uses the service, and on 15/09/2026 that was zero people. Here
// the screen says the reason, shows the code they need to dictate and offers the
// door.
// Returns the y right below the text, so the button row is born stuck to it
// instead of floating at the end of the panel.
static void desenhaSocialVazio(float dx, float y0, float a) {
  float x = SP_X + dx + SP_PAD;
  float y = y0 + 8.0f;
  const char *cod = recomenda_meu_codigo();
  { TxtLinha t = txt_linha(TXT_CALLOUT, "Nenhuma recomendação ainda",
                           240, 242, 248, 255);
    txt_desenhar_alpha(t, x, y, a * 0.96f); y += t.h + 14.0f; }
  // AS A BLOCK: the panel column is 688px and the sentence has two clauses; on
  // a single line, the capture came out cut in the middle.
  y += txt_bloco(TXT_CAPTION,
      "Quando alguém da sua lista te recomendar um filme ou série, ele aparece aqui.",
      190, 194, 204, x, y, SP_INTERNO, 30.0f, a * 0.9f, 3) + 22.0f;
  if (cod[0]) {
    // THE CODE HERE TOO, and not only on the friends screen: this is the panel the
    // owner opens with one key, and dictating six characters over the phone is the
    // action that resolves an empty list without depending on anyone having
    // agreed to appear.
    TxtLinha r = txt_linha(TXT_CAPTION2, "Seu código", 160, 164, 175, 255);
    TxtLinha c = txt_linha(TXT_TITULO2, cod, 246, 248, 255, 255);
    txt_desenhar_alpha(r, x, y, a * 0.88f);
    y += r.h + 6.0f;
    txt_desenhar_alpha(c, x, y, a);
    y += c.h + 20.0f;
  }
  { TxtLinha t = txt_linha_corta(TXT_CAPTION,
        "Peça o código do seu amigo e adicione-o abaixo.",
        168, 172, 182, 255, SP_INTERNO);
    txt_desenhar_alpha(t, x, y, a * 0.85f); }
}

// THE FIRST-ENTRY QUESTION, in full.
//
// THE FOUR SENTENCES ARE THE WHOLE FUNCTION, and their order was chosen: what
// OTHERS get to see comes first, what they do NOT see comes right after, the
// price of refusing (none) comes third and reversibility closes. Whoever reads
// only the first already knows the essential; whoever reads to the end finds no
// caveat that contradicts the beginning. There is no sentence here that the
// code does not fulfill: the server only keeps name, photo and contacts, and the
// suggestion query filters by `descobrivel = 1` in BOTH branches precisely so
// that this list is true.
static void desenhaConsentimento(float dx, float y0, float a) {
  float x = SP_X + dx + SP_PAD;
  float y = y0 + 8.0f;
  // TXT_CALLOUT AND NOT TXT_TITULO2. With the big title the question came out of
  // the capture as "Aparecer para outras pessoa" — a 688px column does not fit a
  // 29-character sentence at that size, and a statement cut in half is worse
  // than a smaller statement.
  { TxtLinha t = txt_linha(TXT_CALLOUT, "Aparecer para outras pessoas?",
                           246, 247, 252, 255);
    txt_desenhar_alpha(t, x, y, a); y += t.h + 18.0f; }
  y += txt_bloco(TXT_CAPTION,
      "Se você aceitar, quem já te segue no Trakt e os amigos dos seus amigos passam a ver seu nome e sua foto numa lista de sugestões, e podem te adicionar como contato.",
      214, 218, 228, x, y, SP_INTERNO, 30.0f, a * 0.95f, 4) + 18.0f;
  y += txt_bloco(TXT_CAPTION,
      "Eles não veem o que você assiste, o que você salvou nem o que você recomendou. Nada disso sai desta TV.",
      214, 218, 228, x, y, SP_INTERNO, 30.0f, a * 0.95f, 3) + 18.0f;
  y += txt_bloco(TXT_CAPTION,
      "Se você recusar, continua recebendo e enviando recomendações do mesmo jeito. Você só não aparece na lista de ninguém.",
      190, 194, 204, x, y, SP_INTERNO, 30.0f, a * 0.9f, 3) + 18.0f;
  txt_bloco(TXT_CAPTION,
      "Dá para mudar essa resposta quando quiser, no fim desta aba.",
      160, 164, 175, x, y, SP_INTERNO, 30.0f, a * 0.85f, 2);
}

// A compact button row: a pill that inverts on focus, with an optional
// subtitle. The height is smaller than a card's because this is a list action,
// not content to consume the screen.
// Compact list action. The neutral box stays visible at rest and receives the
// same tonal focus as the cards: no thin outline and no glow, which at 1080p
// turned into a luminous ring around a small action. `sub` is kept because the
// signature serves the two old callers.
static void desenhaBotaoLinha(int i, float dx, float y, float alt, float a,
                              const char *titulo, const char *sub,
                              const char *icone, int primario) {
  float f = (i >= 0 && i < SP_MAX) ? animFoco[i] : 0.0f;
  float v = focoVisual(f), tinta = ajustes_acento_tinta(NULL, NULL, NULL);
  int tintaFoco = ajustes_tinta_foco();
  float h = primario ? BOTAO_H_PRIMARIO : BOTAO_H_SECUNDARIO;
  float w = botao_largura(titulo, icone, primario);
  GfxRect r = { SP_X + dx + SP_PAD, y + (alt - h) * 0.5f, w, h };
  float grupo, x0;
  TxtLinha repouso, foco;
  (void)sub;
  if (r.w > SP_INTERNO) r.w = SP_INTERNO;
  superficieItem(r, 0.5f, f, a);
  repouso = txt_linha(TXT_DET_BOTAO, titulo, 220, 220, 224, 255);
  foco = txt_linha(TXT_DET_BOTAO, titulo, tintaFoco, tintaFoco, tintaFoco, 255);
  grupo = (float)repouso.w + ((icone && icone[0]) ? BOTAO_ICONE + BOTAO_ICONE_GAP : 0.0f);
  x0 = r.x + (r.w - grupo) * 0.5f;
  if (icone && icone[0]) {
    float ic = anim_mistura(220.0f / 255.0f, tinta, v);
    GfxRect ir = { x0, r.y + (r.h - BOTAO_ICONE) * 0.5f,
                   BOTAO_ICONE, BOTAO_ICONE };
    gfx_icone(ir, icone, ic, ic, ic, a);
    x0 += BOTAO_ICONE + BOTAO_ICONE_GAP;
  }
  txt_foco_transicao(repouso, foco, x0,
                     r.y + (r.h - (float)repouso.h) * 0.5f, v, a);
}

// THE "APPEAR TO OTHER PEOPLE" SWITCH, and why it stopped being yet another
// desenhaBotaoLinha.
//
// THE DEFECT: it was the SAME pill, of the SAME size, with the SAME inverted
// focus as "Adicionar um amigo" and the two consent answers. But "Adicionar um
// amigo" is an ACTION — OK opens a keyboard and something happens — and this
// here is a STATE that stays, the privacy switch of the whole tab. Two kinds of
// thing with the same silhouette means that, from the couch, you cannot tell
// whether OK will DO or will CHANGE. In a privacy control that is the worst
// possible place to be ambiguous.
//
// WHAT WAS REJECTED, and why:
//
// 1. THE AJUSTES CONVENTION — label on the left and the value as text on the
//    right ("Ligado"/"Desligado", V_LIGA in ajustes.c:135). Rejected for three
//    reasons, and the first is the one that decides: there the value on the
//    right is a COLUMN — EVERY row on the screen has one, and it is the column
//    that makes a word read as a value. Here it would be a lone word on the
//    right margin of a list of posters and faces, with no other on the same
//    vertical; it would read as a piece of the subtitle. Second: in Ajustes OK
//    ENTERS EDITING and it is LEFT/RIGHT that switch the value (the `emEdicao`
//    block in ajustes.c:2051). Here OK flips right away. Dressing up as Ajustes
//    with another gesture is a worse defect than the one being fixed. Third:
//    "Ligado" does not say what is on.
// 2. TRACK ALWAYS IN A STATE COLOR, as on a phone. The off track stays neutral
//    gray and the on one uses the accent; the white knob and the position keep
//    the reading even when the focus alters the row's luminance.
// 3. LEFT = turn off, RIGHT = turn on. Rejected: LEFT already means "leave the
//    panel" in this layer (see spainel_evento), a gesture inherited from
//    perfil.c. A switch where one side flips and the other closes the whole
//    screen is worse than a switch without sides.
// 4. A WORD BESIDE THE KNOB ("Sim"/"Nao"). Rejected: if the control says the
//    state, the word is the second thing saying the same — and two things
//    saying the same is what gives a form look to a row.
//
// HOW THE STATE IS READ: the POSITION of the knob (48 px of travel, ~35' of arc
// at 3 m) and the difference between the neutral track and the accent track.
// The knob stays white so that the focus does not change the meaning of the
// color.
//
// WHICH SIDE IS SAFE, without a sermon. The default — and the answer the
// product defends — is NOT appearing, and that is the side of the EMPTY track.
// Turning on lights something up; off, nothing is lit. The asymmetry is in the
// physics of the switch, and not in a warning, an alert or a danger color: the
// owner already refused moralizing copy in this app and a switch that scolds is
// the same thing drawn.
static void desenhaAparecer(int i, float dx, float y, float alt, float a) {
  GfxRect r = { SP_X + dx + SP_PAD, y, SP_INTERNO, alt };
  GfxRect trilho, bola;
  float f = (i >= 0 && i < SP_MAX) ? animFoco[i] : 0.0f;
  float ar, ag, ab, ti = ajustes_acento_tinta(&ar, &ag, &ab);
  int esc = f >= 0.5f;
  int c1 = esc ? ajustes_tinta_foco() : 240;
  int c2 = esc ? ajustes_tinta_foco2() : 168;
  // Safety clamp: animSw is born at -1 and only settles on the first update. A
  // frame drawn before it (the panel opens and draws in the same frame) would
  // shift the knob outside the capsule.
  float lig = animSw < 0.0f ? 0.0f : anim_clamp(animSw, 0.0f, 1.0f);
  float largTexto = SP_INTERNO - 64.0f - SPS_SW_W - SPS_SW_GAP;
  const char *sub = recomenda_aparecer() == REC_APARECER_SIM
      // THE SUBTITLE STOPPED REPEATING THE STATE. It said "Sim, voce aparece
      // nas sugestoes de quem te conhece" / "Nao, voce nao aparece na lista de
      // ninguem", which was the only thing on the row saying on or off —
      // now the switch says that. What is left for the subtitle is what the
      // switch CANNOT say: on, WHO starts to find you; and off, what you do NOT
      // lose by refusing (nothing) — which is the same promise the first-entry
      // question already makes, in the same words, and the real doubt of whoever
      // has a finger on top of it.
      //
      // BOTH ARE 36 CHARACTERS, and that was measured and not estimated: the text
      // column is 520 px (688 - 32 - 32 - 80 of track - 24 of gap) and the
      // 22 px TXT_CAPTION spends ~10.8 px per character here. "Voce continua
      // recebendo e enviando recomendacoes" asked for ~511 px and came out of
      // the FIRST capture as "Voce continua recebendo e enviando…", with the word
      // that matters cut off. "Trocando" says both directions in one word and
      // keeps the noun.
      ? "Quem te conhece te acha nas sugestões"
      : "Você continua trocando recomendações";

  superficieItem(r, 14.0f / alt, f, a);

  { TxtLinha t = txt_linha_corta(TXT_CALLOUT, "Aparecer para outras pessoas",
                                 c1, c1, c1, 255, largTexto);
    TxtLinha s = txt_linha_corta(TXT_CAPTION, sub, c2, c2 + 4, c2 + 14, 255,
                                 largTexto);
    float h = t.h + 8.0f + s.h;
    txt_desenhar_alpha(t, r.x + 32.0f, y + (alt - h) * 0.5f, a);
    txt_desenhar_alpha(s, r.x + 32.0f, y + (alt - h) * 0.5f + t.h + 8.0f,
                       a * 0.95f); }

  // THE TRACK. Radius 0.5 in an 80x40 box: the 0.5*w/h cap is 1.0, so the
  // 0.5 passes through whole and the ends come out as 20 px semicircles. A
  // true capsule, not "almost".
  //
  // THE 32 px INSET IS THE SAME AS THE TEXT'S. Without it the capsule touched
  // the pill's edge — it showed up in the first capture and looked like the
  // line was clipped.
  trilho.x = r.x + SP_INTERNO - 32.0f - SPS_SW_W;
  trilho.y = y + (alt - SPS_SW_H) * 0.5f;
  trilho.w = SPS_SW_W;
  trilho.h = SPS_SW_H;
  //
  // OFF, THE TRACK IS A RING, not a flat low-alpha capsule. The first version
  // painted ink at 16% and I MEASURED the result in the capture: the capsule
  // came out at 76 over a line of 45, i.e. 1.56:1 — and when focused, 209
  // over 245, 1.41:1. In both cases the capsule practically didn't exist, and
  // without it the light knob on the left floats without saying there is a
  // path.
  //
  // THE RING IS EXACT, and it is not GFX_ANEL: that mode comes out diamond-
  // shaped (squircle) at small diameters. Two CONCENTRIC filled shapes give an
  // exact ring, 4 px thick, with the center preserved even after compaction.
  // The settled rule is simple: gray track when off, accent when on. During
  // the animation the blend avoids a luminance jump.
  // THE SWITCH (owner, 21/09/2026): track in the HIGHLIGHT COLOR when on, gray
  // when off, light knob. The rule that makes this hold in every combination
  // is "the knob contrasts with the track and the track with the line":
  //   line at rest      off: white track at 30%, white knob
  //                     on:  highlight track, knob in the highlight's INK
  //                                (white on pink, dark on white)
  //   line focused      off: ink track at 25%, ink knob
  //   (surface=highlight) on:  full ink track, knob in the highlight color
  // Without this, highlight on highlight vanished on the focused line and a
  // white knob vanished on a white track in the default theme.
  { float tr, tg, tb, ta;
    if (esc) { tr = tg = tb = ti; ta = anim_mistura(0.25f, 1.0f, lig); }
    else { tr = anim_mistura(0.30f, ar, lig); tg = anim_mistura(0.30f, ag, lig);
           tb = anim_mistura(0.30f, ab, lig); ta = 1.0f; }
    gfx_cor(trilho, 0.5f, tr, tg, tb, ta * a); }

  // THE KNOB. Square with radius 0.5 = EXACT circle via the SDF (with asp = 1 the
  // function becomes length(p) - 0.5). It is not GFX_ANEL: that comes out
  // diamond-shaped at small diameters, and here there isn't even a ring — they
  // are two filled discs, which is the output gfx.h already recommends.
  bola.w = SPS_SW_BOLA;
  bola.h = SPS_SW_BOLA;
  bola.x = trilho.x + SPS_SW_PAD +
           (SPS_SW_W - SPS_SW_PAD * 2.0f - SPS_SW_BOLA) * lig;
  bola.y = trilho.y + SPS_SW_PAD;
  // The knob is always white; the short shadow keeps it readable over the light
  // line when focus is active.
  { GfxRect sombra = { bola.x - 2.0f, bola.y - 2.0f,
                       bola.w + 4.0f, bola.h + 4.0f };
    float br, bg, bb;
    // In a STEP at the middle of the travel (a real switch flips, it doesn't
    // fade): interpolated, the knob would pass through the track's color and vanish.
    if (esc) { if (lig > 0.5f) { br = ar; bg = ag; bb = ab; } else br = bg = bb = ti; }
    else     { if (lig > 0.5f) br = bg = bb = ti; else br = bg = bb = 0.96f; }
    gfx_cor(sombra, 0.5f, 0.0f, 0.0f, 0.0f, 0.18f * a);
    gfx_cor(bola, 0.5f, br, bg, bb, a); }
}

// A suggestion: the face, the name, HOW it arrived, and the pill that says what
// OK does.
//
// THE ORIGIN LINE IS NOT DECORATION — it is what separates "someone you might
// know" from "a stranger the app decided to show". Without "Segue no Trakt" or
// "Amigo de Gustavo", the honest answer to "who is this person?" would be "I
// don't know", and the viewer's would be to refuse.
static void desenhaSugLinha(int i, int idx, float dx, float y, float a) {
  const RecSugestao *s = &sugs[idx];
  float f = (i >= 0 && i < SP_MAX) ? animFoco[i] : 0.0f;
  float px = SP_X + dx + SP_PAD;
  char origem[128];
  int esc = f > 0.5f;

  { GfxRect p = { px - 12.0f, y - SP_FOCO_PADY, SP_INTERNO + 24.0f,
                  SPS_H_SUG + SP_FOCO_PADY * 2.0f };
    superficieItem(p, 14.0f / p.h, f, a); }
  { GfxRect av = { px, y + (SPS_H_SUG - SPS_SUG_AV) * 0.5f,
                   SPS_SUG_AV, SPS_SUG_AV };
    rec_avatar(av, s->avatar, s->nome, s->id, a); }
  rec_sugestao_origem(origem, sizeof origem, s);
  { float tx = px + SPS_SUG_AV + SPS_SUG_GAP;
    // THE ACTION PILL IS MEASURED BEFORE THE NAME, and the name is cut to fit
    // beside it: without that, "Carolina Menezes" ran underneath "Adicionar"
    // and both were illegible in the capture.
    int tinta = esc ? ajustes_tinta_foco() : 222;
    TxtLinha acao = txt_linha(TXT_CAPTION2, "Adicionar", tinta, tinta, tinta, 255);
    float pw = acao.w + SPS_SUG_PADX * 2.0f;
    float larg = SP_INTERNO - (SPS_SUG_AV + SPS_SUG_GAP) - pw - 20.0f;
    int c1 = esc ? ajustes_tinta_foco() : 245;
    int c2 = esc ? ajustes_tinta_foco2() : 168;
    { TxtLinha t = txt_linha_corta(TXT_CALLOUT, s->nome, c1, c1, c1, 255,
                                   larg);
      txt_desenhar_alpha(t, tx, y + 26.0f, a); }
    { TxtLinha t = txt_linha_corta(TXT_CAPTION2, origem, c2, c2 + 4, c2 + 14,
                                   255, larg);
      txt_desenhar_alpha(t, tx, y + 62.0f, a * 0.95f); }
    // The action is an opaque quiet button, without an outline; it stays legible
    // over the neutral line and also over the solid accent when the card gets
    // focus.
    { GfxRect p = { px + SP_INTERNO - pw, y + (SPS_H_SUG - 36.0f) * 0.5f,
                    pw, 36.0f };
      gfx_cor(p, 0.5f, .095f, .102f, .116f, a);
      txt_desenhar_alpha(acao, p.x + SPS_SUG_PADX,
                         p.y + (36.0f - acao.h) * 0.5f, a); } }
}

// Row for an ALREADY ADDED FRIEND: photo (or initial), name and where they
// came from (Trakt or code). Same box and same focus as the suggestion, without
// the button — there is no action here other than acknowledging who is on the
// list.
static void desenhaAmigoLinha(int i, int idx, float dx, float y, float a) {
  const RecContato *c = &ctts[idx];
  float f = (i >= 0 && i < SP_MAX) ? animFoco[i] : 0.0f;
  float v = focoVisual(f);
  float px = SP_X + dx + SP_PAD;
  { GfxRect p = { px - 12.0f, y - SP_FOCO_PADY, SP_INTERNO + 24.0f,
                  SPS_H_AMIGO + SP_FOCO_PADY * 2.0f };
    superficieItem(p, 14.0f / p.h, f, a); }
  { GfxRect av = { px, y + (SPS_H_AMIGO - SPS_AMIGO_AV) * 0.5f,
                   SPS_AMIGO_AV, SPS_AMIGO_AV };
    rec_avatar(av, c->avatar, c->nome, c->id, a); }
  { float tx = px + SPS_AMIGO_AV + SPS_AMIGO_GAP;
    float larg = SP_INTERNO - (SPS_AMIGO_AV + SPS_AMIGO_GAP) - 20.0f;
    int tf = ajustes_tinta_foco(), tf2 = ajustes_tinta_foco2();
    const char *origem = !strcmp(c->origem, "trakt") ? "Amigo do Trakt" : "Adicionado pelo código";
    char linha2[220];
    // WHAT THEY WATCHED LAST (owner, 20/09/2026): the "Amigos
    // assistindo" row on the home already carries the latest activity of each
    // followed Trakt user (socialSlug/socialAcao/titulo); the Trakt contact has
    // id "trakt:<slug>". With no activity, the origin stays.
    snprintf(linha2, sizeof linha2, "%s", i18n(origem));
    if (!strncmp(c->id, "trakt:", 6)) {
      int r, k;
      for (r = 0; r < cat_n_fileiras(); r++) {
        const CatFileira *f = cat_fileira(r);
        if (!f || strcmp(f->chave, "social_activity")) continue;
        for (k = 0; k < f->n; k++) {
          const CatItem *it = cat_item(f->ini + k);
          if (!it || strcmp(it->socialSlug, c->id + 6)) continue;
          if (it->temporada > 0 && it->episodio > 0) {
            char te[24];
            snprintf(te, sizeof te, i18n("T%dE%d"), it->temporada, it->episodio);
            snprintf(linha2, sizeof linha2, "%s  \xc2\xb7  %s  %s", i18n(it->socialAcao),
                     it->titulo, te);
          }
          else
            snprintf(linha2, sizeof linha2, "%s  \xc2\xb7  %s", i18n(it->socialAcao), it->titulo);
          r = cat_n_fileiras(); break;
        }
      }
    }
    // THE TWO INKS CROSSFADE, as in the Salvos rows. The earlier switch on
    // `f > 0,5` gave a pop in the middle of the spring — especially visible
    // when the focus white had to turn almost black.
    { TxtLinha repouso = txt_linha_corta(TXT_BODY, c->nome, 245, 245, 245, 255, larg);
      TxtLinha foco = txt_linha_corta(TXT_BODY, c->nome, tf, tf, tf, 255, larg);
      TxtLinha subRepouso = txt_linha_corta(TXT_CAPTION2, linha2,
                                            168, 172, 182, 255, larg);
      TxtLinha subFoco = txt_linha_corta(TXT_CAPTION2, linha2,
                                         tf2, tf2, tf2, 255, larg);
      float bloco = (float)repouso.h + 6.0f + (float)subRepouso.h;
      float ty = y + (SPS_H_AMIGO - bloco) * 0.5f;
      txt_foco_transicao(repouso, foco, tx, ty, v, a);
      txt_foco_transicao(subRepouso, subFoco, tx, ty + repouso.h + 6.0f,
                         v, a * 0.95f); } }
}

static void desenhaVazio(float dx, float a) {
  float cx = SP_X + dx + SP_W * 0.5f;
  // SIMKL DESTINATION WITHOUT A LINK (issue #110): a silent empty list would be
  // read as "the Plan to Watch is empty". What is missing is the link, and that
  // is what is shown.
  const char *semSimkl = simkl_aviso_sem_vinculo(ajustes_salvos_no_simkl());
  TxtLinha t1 = txt_linha(TXT_CALLOUT, semSimkl ? semSimkl : "Nada salvo por enquanto",
                          240, 242, 248, 255);
  TxtLinha t2 = txt_linha_corta(TXT_CAPTION,
      semSimkl ? "O + salva no Plan to Watch do Simkl, e ele ainda não está vinculado nesta TV."
               : "Aperte + em um filme ou série e ele aparece aqui.",
      168, 172, 182, 255, SP_INTERNO);
  gfx_icone((GfxRect){ cx - 30.0f, listaTopo() + 140.0f, 60.0f, 60.0f },
            "mais", 0.55f, 0.57f, 0.62f, a);
  txt_desenhar_alpha(t1, cx - t1.w * 0.5f, listaTopo() + 232.0f, a * 0.96f);
  txt_desenhar_alpha(t2, cx - t2.w * 0.5f, listaTopo() + 278.0f, a * 0.85f);
}

// 1 = the veil is already in the background (the still copy was painted with it).
static int veuNoFundo;

// The veil uses the RAW ramp and the panel the smoothed one, for the same
// reason as the side menu: the reference's measure for the darkening is a
// straight line, and a block this size stopping dead at the end of the travel
// reads as a cut.
static void veuInteiro(void) {
  gfx_cor((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, 0.0f, 0, 0, 0, SP_VEU * entrada);
}

// THE STILL BACKGROUND. With the whole panel on screen (the entrance has
// finished), what is behind it — the home darkened by the veil — doesn't change
// from one frame to the next: there is no focus there, the highlight's trailer
// closes with the panel open and the highlight's art swap only happens in the
// home's draw. So it is painted ONCE into the snapshot FBO (gfx_snap), with the
// veil on top, and from then on the frame is the copy (a full-screen texture,
// no SDF) and the panel.
//
// THE REASON, MEASURED on the owner's C9 (24/09/2026): home alone at 60 fps;
// with the panel open 52-54 fps, `clr` of 21-30 ms in the worst frames (the
// glClear waiting for the GPU to finish the previous one) and fill=4.80x. The
// whole home, plus a full-screen veil, plus the panel, were redrawn every
// frame to show a still image at 42 % brightness — and gfx.c already recorded
// that two full-screen layers drop the Mali-G71 to ~40 fps.
//
// `podeParar` is the caller's (app.c: only on the home, with no menu, detail or
// other layer in between). `rev` is what invalidates the copy — app.c passes
// cat_revisao, which goes up when the rows below change. Without an FBO, or
// with the panel entering or leaving, `fundo` is drawn directly, as it always was.
// THE COPY IS REDONE THREE TIMES IN THE FIRST SECONDS (0.4 s, 1.5 s and 4 s
// after the first) and then it stays. Home art that was still loading when the
// panel opened — a poster, the highlight's background right after
// startup — would be frozen as a skeleton; three extra paints cost
// three frames at the previous pace, and only at opening.
static const Uint32 SP_FUNDO_REFAZ_MS[] = { 400, 1500, 4000 };
void spainel_fundo(int podeParar, unsigned rev, void (*fundo)(void *), void *ctx) {
  static int pronto, refeitas;
  static unsigned revPronto;
  static Uint32 desde;
  int parado = podeParar && aberto && entrada >= 0.999f && gfx_snap_ok();
  if (!parado) { pronto = 0; refeitas = 0; }
  else if (rev != revPronto) pronto = 0;
  else if (pronto && refeitas < (int)(sizeof SP_FUNDO_REFAZ_MS / sizeof *SP_FUNDO_REFAZ_MS) &&
           SDL_GetTicks() - desde >= SP_FUNDO_REFAZ_MS[refeitas]) {
    pronto = 0;
    refeitas++;
  }
  veuNoFundo = parado;
  if (parado && pronto) { gfx_snap_desenhar(); return; }
  if (parado) {
    gfx_snap_comecar();
    gfx_sem_recorte();
    glClearColor(NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
  }
  if (fundo) fundo(ctx);
  if (parado) {
    veuInteiro();
    gfx_sem_recorte();
    gfx_snap_terminar();
    gfx_snap_desenhar();
    if (!refeitas) desde = SDL_GetTicks();
    pronto = 1;
    revPronto = rev;
    fundosPintados++;
  }
}

void spainel_desenhar(Uint32 agora) {
  float a = anim_suave(entrada), x, y;
  int i;
  char buf[160];
  (void)agora;
  if (entrada < 0.002f) return;

  // Enters sliding from the RIGHT EDGE. `x` is the offset: at a=0 the panel
  // is entirely off screen.
  x = (1.0f - a) * (NV_TELA_W - SP_X);
  // With the still background the veil is already in the copy (spainel_fundo).
  //
  // THE VEIL STAYS WHOLE, and not just around the panel. I tried strips around
  // it (the panel is 94 % opaque, the veil under it is almost all waste): the
  // edge of every gfx_cor is smoothed over ~0.6 % of the rectangle's HEIGHT,
  // and on a full-screen strip that is ~6 px of half-veil glued to the panel's
  // outline — a light thread in the pixel-by-pixel comparison. With the still
  // background the veil no longer costs anything per frame; what remains are
  // the entrance, the exit and the panel over other screens.
  if (!veuNoFundo) veuInteiro();
  // Dark, neutral floating panel; the veil separates the layer from the content
  // without a decorative colored light competing with posters and badges.
  { GfxRect p = { SP_X + x, SP_Y, SP_W, SP_H };
    gfx_cor(p, 28.0f / SP_W, 0.055f, 0.058f, 0.068f, 0.94f * a);
  }

  // Everything from here down is clipped to the panel: without the clip, the
  // scrolled list draws over the header and under the bottom edge.
  gfx_recorte(SP_X + x, SP_Y, SP_W, SP_H);

  // Header: the summary line on top and the big name below, as in the
  // reference. The PARTS go through i18n; the join does not (see metaTexto).
  // recomenda_n() AND NOT nRecs: with the consent question on screen the local
  // list is empty on purpose, and writing "0 recomendações" next to a tab
  // with the badge at 2 would be the panel contradicting itself within two
  // centimeters.
  if (aba == SP_ABA_SOCIAL) {
    int n = recomenda_n();
    snprintf(buf, sizeof buf, "%d %s", n,
             i18n(n == 1 ? "recomendação" : "recomendações"));
  }
  else if (aba == SP_ABA_AVISOS) {
    int n = avisos_lista_n(), nv = avisos_n_novos();
    if (nv > 0) snprintf(buf, sizeof buf, i18n("%d avisos · %d novos"), n, nv);
    else snprintf(buf, sizeof buf, "%d %s", n, i18n(n == 1 ? "aviso" : "avisos"));
  }
  else {
    snprintf(buf, sizeof buf, "%d %s   ·   %d %s", nLinhas,
             i18n(nLinhas == 1 ? "título" : "títulos"),
             nCont, i18n("para retomar"));
  }
  // WITH TABS the count goes to the RIGHT of the tab row itself, and not on a
  // loose line above them: alone up there it read as an orphan title,
  // which was the first thing that jumped out in the enlarged photo.
  { // Never over the tabs: what doesn't fit between the strip and the edge comes out
    // with an ellipsis, instead of the count sticking to the badge (photo of 20/09).
    float sobra = SP_W - 2.0f * SP_PAD - (temAbas() ? abasLargura() + 24.0f : 0.0f);
    TxtLinha t = txt_linha(TXT_CAPTION2, buf, 160, 164, 175, 255);
    // With three tabs there is no room for the count on the same line: it
    // DISAPPEARS instead of coming out cut off ("124 titles · 2 to…" says
    // nothing). The information stays in the list itself.
    if (temAbas()) {
      if (t.w <= sobra)
        txt_desenhar_alpha(t, SP_X + x + SP_W - SP_PAD - t.w,
                           SP_ABAS_Y + (SP_ABAS_H - t.h) * 0.5f, a * 0.95f);
    }
    else
      txt_desenhar_alpha(t, SP_X + x + SP_PAD, SP_Y + 38.0f, a * 0.95f); }
  if (temAbas()) desenhaAbas(x, a);
  else {
    TxtLinha t = txt_linha(TXT_TITULO2, "Salvos", 246, 247, 252, 255);
    txt_desenhar_alpha(t, SP_X + x + SP_PAD, SP_Y + 74.0f, a);
  }

  if (aba == SP_ABA_AVISOS) {
    gfx_recorte(SP_X + x, listaTopo(), SP_W, SP_LISTA_BASE - listaTopo());
    avisos_lista_desenhar(SP_X + x + SP_PAD, listaTopo() - scrollY, SP_INTERNO, a, foco);
    gfx_sem_recorte();
    return;
  }

  if (aba == SP_ABA_SOCIAL) {
    gfx_recorte(SP_X + x, listaTopo(), SP_W, SP_LISTA_BASE - listaTopo());
    y = listaTopo() - scrollY;
    // THE TEXT BLOCK SCROLLS WITH THE LIST, and is not pinned at the top: it explains
    // the list that comes right below, and fixed text with rows passing
    // underneath it would read as two stacked screens.
    if (consentindo())    desenhaConsentimento(x, y, a);
    else if (nRecs == 0)  desenhaSocialVazio(x, y, a);
    y += socialTopo();
    for (i = 0; i < nSocial; i++) {
      float alt = socialAlt(i);
      float cab = socialAntes(i);
      if (cab > 0.0f) {
        // Only the suggestions section has a label; the switch's gap is silent.
        if ((social[i].tipo == SPS_SUG || social[i].tipo == SPS_AMIGO) &&
            y + cab >= listaTopo() && y <= SP_LISTA_BASE) {
          desenhaSecao(SP_X + x + SP_PAD, y + cab - SP_SECAO_H,
                       social[i].tipo == SPS_SUG ? "Pessoas que você talvez conheça"
                                                 : "Seus amigos", a);
        }
        y += cab;
      }
      // Outside the window it costs no text nor texture — same reason as the
      // Salvos list just below.
      if (y + alt >= listaTopo() && y <= SP_LISTA_BASE) {
        switch (social[i].tipo) {
          case SPS_REC: desenhaRecLinha(i, social[i].idx, x, y, a); break;
          case SPS_SUG: desenhaSugLinha(i, social[i].idx, x, y, a); break;
          case SPS_AMIGO: desenhaAmigoLinha(i, social[i].idx, x, y, a); break;
          case SPS_ADICIONAR:
            // The "Adicionar um amigo" row closes the list, and it is not a loose
            // button in the footer: it scrolls with the rest and gets focus like
            // any other.
            desenhaBotaoLinha(i, x, y, alt, a, "Adicionar um amigo", NULL, "mais", 0);
            break;
          case SPS_APARECER:
            // It is NOT desenhaBotaoLinha, and the difference is the whole point of this
            // row. See the long note in desenhaAparecer.
            desenhaAparecer(i, x, y, alt, a);
            break;
          case SPS_CONSENT_SIM:
            desenhaBotaoLinha(i, x, y, alt, a, "Sim, pode me mostrar", NULL, NULL, 1);
            break;
          default:
            desenhaBotaoLinha(i, x, y, alt, a, "Não, não quero aparecer", NULL, NULL, 0);
            break;
        }
      }
      y += alt + SPS_GAP;
    }
    gfx_sem_recorte();
    return;
  }

  if (nLinhas == 0) { desenhaVazio(x, a); gfx_sem_recorte(); return; }

  // The list scrolls inside its own window, with a second clip: the header
  // stays outside it and so is never covered by a card coming up.
  gfx_recorte(SP_X + x, listaTopo(), SP_W, SP_LISTA_BASE - listaTopo());
  y = listaTopo() - scrollY;

  desenhaSecao(SP_X + x + SP_PAD, y, nCont > 0 ? "Continuar" : "Sua lista", a);
  y += SP_SECAO_H;

  for (i = 0; i < nLinhas; i++) {
    if (i == nCont && nCont > 0) {
      desenhaSecao(SP_X + x + SP_PAD, y, "Não começados", a);
      y += SP_SECAO_H;
    }
    // Outside the window it costs no text nor texture: in a list of 200 titles
    // rasterizing the 195 invisible ones would blow the text.c per-frame line
    // budget and the visible ones would come out BLANK (see the note in ctxmenu.c).
    if (y + SP_POSTER_H >= listaTopo() && y <= SP_LISTA_BASE)
      desenhaLinha(i, x, y, a);
    y += SP_PASSO;
  }

  gfx_sem_recorte();
}
