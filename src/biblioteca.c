// Library, aligned with the web app's screen (MEASURED running, owner's profile).
//
// ------------------------------------------------------------------------
// WHAT CHANGED, AND WHY
//
// The port had three CENTERED pills ("Minha Lista" / "Comprados" /
// "Gêneros") and a grid of 6 columns of 212. With the web screen measured, the
// structure is different and has FOUR strips, all left-aligned at x=96:
//
//   .library-page-title    "Biblioteca" 56/600, letter-spacing 1, at (96,48)
//   .library-page-source   "NUVIO" badge 28/500 rgb(128,128,128) ls 4, on the RIGHT
//   .library-view-mode-row y=136: tabs, the active one highlighted and the others just text
//   .library-picker-row    y=212: compact pills in a row, 56 high, with
//                          label and value on the same line
//   .library-grid          6 columns of 268 (auto-fill with minimum 252 over the
//                          1728 usable, gutter 24), 2:3 poster = 268x402 radius 24
//                          with a 4px border INSIDE, title 32/500 at 16 from the
//                          poster; row step 487.8
//
// ------------------------------------------------------------------------
// THE 16/09/2026 REFRESH — owner's request, word for word: "send a
// subagent to the library to give it a refresh, add the option to see lists from
// traktv, simkl, nuvio, have the option to see as card or as list. and also
// search the public lists on traktv. with the option to pin it to the
// library or add it to the home".
//
// THREE THINGS CAME IN, and none of them is a new screen:
//
//   1. A THIRD MODE, "Listas". Salvos and Coleção keep showing
//      TITLES; Listas shows SETS — the Trakt lists, the five Simkl states,
//      the collection folders of the Nuvio account, the public Trakt lists
//      and what has already been pinned here. Opening one of them swaps the grid for
//      its items, on the SAME screen: pushing this to a new screen would cost an
//      entry in app.c and would gain nothing that a breadcrumb does not solve.
//
//   2. DISPLAY: poster or list. It is the third selector, and applies to the three
//      grids (titles, lists and items of a list). The choice is LOCAL and PER
//      PROFILE (bibliotecaui-p<N>.txt), for the same reason written at the top of
//      fileiras.h: the TV has no way to push this back to the account without
//      risking erasing the other devices' configuration.
//
//      MEMORY, which here is not a detail: the list requests art through
//      tex_obter_larg(url, 64) and not tex_obter. The decoding ceiling comes from
//      the drawn width (see tex_cache.h), so the 64 px thumbnail costs a
//      fraction of the 268 poster — and only the VISIBLE rows request a texture,
//      because the drawing loop already refuses what is off screen. A list
//      that kept every poster alive would be a regression in the tex_cache's
//      96 MB budget, which the owner's own report already saturates.
//
//   3. PIN and ADD TO HOME, inside an open list. Pinning saves the
//      list in the profile file (src/listas.c). Adding to home does NOT invent a
//      mechanism: the Trakt list becomes a collection folder with source
//      `prov="trakt"` + `traktLista`, which is exactly what the site's editor
//      writes and what descoberta.c already fetches at /lists/<id>/items. The Nuvio folder
//      already has its own row: what changes is its on/off switch in fileiras.c.
//
// Two decisions that came from mistakes already made on other screens of this app:
//
//   1. The CHOSEN pill stays marked when focus moves down to the grid. It was
//      the same problem as the detail's season tabs: without the choice state
//      separated from focus, the user loses sight of where they are.
//   2. Scrolling moves the MINIMUM for the focused row to fit. Aligning the focused
//      row to the top pushes the header off screen on the first descent.
#include "imdbep.h"
#include "biblioteca.h"
#include "arteausente.h"
#include "ajustes.h"
#include "contalib.h"
#include "salvos.h"
#include "artemetahub.h"
#include "extras.h"
#include "detail.h"
#include "badges.h"
#include "listas.h"
#include "teclado.h"
#include "trakt.h"
#include "simkl.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "focus.h"
#include "anim.h"
#include "revela.h"
#include "layout.h"
#include "ajustes.h"
#include "catalogo.h"
#include "dados.h"
#include "perfis.h"
#include "idioma.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <math.h>

// Focus rows: 0 = modes (or the actions, inside an open list),
// 1 = selectors, 2.. = grid. Inside an open list the grid starts at 1 —
// there are no selectors there, the actions take the top strip.
#define BIB_FIL_MODO   0
#define BIB_FIL_PICK   1
#define BIB_FIL_GRADE  2
#define BIB_MAX_LINHAS (FOCUS_MAX_FILEIRAS - BIB_FIL_GRADE)
#define BIB_GRADE_BASE (NV_TELA_H - NV_MARGEM_Y)
// Over how many px a poster fades out when going up under the header. Scissor
// clipping would solve it, but gfx_recorte assumes a 1:1 target with the screen and the
// Mac on retina delivers double; fading does not depend on the drawable.
#define BIB_FADE       90.0f

// COMPACT SELECTORS (21/09/2026, owner's photo of the Salvos tab in list view:
// "increase the size of the cards, decrease the width of the button, use the space
// to enrich with information").
//
// They were THREE BOXES of 560x110 taking the whole width, each with a label on
// top, value below and "OK: alterar" repeated three times. A selector is a
// one-line button: "Tipo · Todos" in a pill 56 high whose width
// COMES FROM THE TEXT (plus 2x24 of indent), pushed to the left one after the other. The
// OK hint is no longer repeated: it goes ONCE to the summary line, on the
// right, only while focus is in this strip. The strip drops from 110 to 56
// and the grid rises from 354 to BIB_GRADE_Y_TITULOS.
#define BIB_PICK_H      56.0f
#define BIB_PICK_RAIO   28.0f
#define BIB_PICK_PADX   24.0f
#define BIB_PICK_GAP    12.0f
// Explicit margin on both sides of the dot: the font's space alone vanishes at
// three meters, and "Display·Artwork" becomes one stuck-together word. The dot stays
// the visual separator, not a comma nor a second label.
#define BIB_PICK_SEP_GAP 7.0f
// Where the titles/lists grid starts with the compact selectors: 302 + 56 +
// 32 of breathing room. The whole header moves down 90 px to free the top menu.
#define BIB_GRADE_Y_TITULOS 390.0f

// LIST (the alternative display): one row per title, 2:3 poster on the
// left, title + rich meta in the middle and the RATING COLUMN on the right.
//
// THE HEIGHT WENT UP FROM 96 TO 168 (owner's photo, 21/09/2026). The 96 row had
// a 60x90 poster that at 3 m is a smudge, and the subtitle said only "Filme"
// for whoever came from the watchlist. With 168 a 96x144 poster fits (2:3, still
// legible as a poster and not as an icon), the title in TXT_COND_HEADLINE and a line
// of meta built from everything the CatItem already carries — and, only on the focused row,
// the synopsis on one line. 12 px separation between rows: the rows became
// surfaces with their own color and need a gap so as not to become a table.
//
// MEMORY: the poster requests tex_obter_larg with the REAL 96. capDeLargura is
// ceil32(larg * escala * 1.25) with a floor of 128, so 96 (-> 120, floor 128)
// costs the SAME as the 60 from before: MEASURED at 48 KB per art against 363 KB for the
// grid poster. The row grew without costing a byte more.
#define BIB_LIN_H       168.0f
#define BIB_LIN_GAP      12.0f
#define BIB_LIN_PASSO   (BIB_LIN_H + BIB_LIN_GAP)
#define BIB_LIN_MINI_W   96.0f
#define BIB_LIN_MINI_H  144.0f
#define BIB_LIN_PAD      12.0f
#define BIB_LIN_TX_GAP   24.0f    // from the poster to the text
// The row of a LIST (Listas mode in list display) has no poster nor
// meta: it stays at the 96 from before. Growing along just for symmetry would leave
// a text-only row floating in 168 px.
#define BIB_LL_H         96.0f
#define BIB_LL_PASSO    112.0f
// THE RATING COLUMN, anchored on the right of the row. Fixed width: it is what makes the
// eye go down the column of numbers instead of hunting for the rating in each row. The group
// is the same seal as in the detail (NV_DETW2_IMDB_*), reused measure by measure.
#define BIB_COL_DIR      30.0f    // margin between the column and the row's edge
// THE CHEVRON "›" at the right corner of the FOCUSED row, in place of the dash that
// used to be on every row without a rating. The dash held the column, but the owner read it
// as "a lost –": a sign of absence repeated on half the rows
// becomes noise. The column stays aligned because the chevron's space is
// RESERVED on every row; it is only drawn on the focused one, where it answers "OK
// opens". Without a rating the column stays empty — with a 168 px row and full meta,
// empty there reads as "no rating", no longer as a hole.
#define BIB_CHEV_W       22.0f
// Resume progress bar. Appears ONLY when there is progress — see the note
// in the drawing about why it does not reserve a column and the rating does.
#define BIB_COL_PROG_W  132.0f
#define BIB_COL_PROG_H    8.0f
#define BIB_COL_PROG_GAP 44.0f

// LIST CARD (the Listas mode in poster display): FIVE per row.
// (1728 - 4*24)/5 = 326.4, rounded to 326.
//
// THERE WERE FOUR OF 414x200 and the owner asked "could show more lists": six
// lists took two thirds of the screen and the bottom third stayed black. Density
// here was NOT shrinking everything by 20% — it was deciding what a list card needs
// in order to be CHOSEN at three meters, and letting the count come out of that:
//
//   STAYED: the name (in up to TWO lines, because "Harry Potter e o Prisioneiro de
//          Azkaban" cut to "Harry Potter…" does not distinguish anything on a
//          Harry Potter shelf) and the size of the list with the owner.
//   LEFT:  the description. It came cut to two lines ALWAYS ending in an
//          ellipsis in the middle of a sentence — a sentence that never ends is
//          decoration, not information, and cost 60 px of height per card.
//   LEFT:  the Trakt wordmark repeated on EVERY card. When every piece of the
//          grid carries the same brand, the brand stops identifying anything
//          — and the "Fonte" selector right above already says where the grid came from.
//          It comes back ONLY where the grid is MIXED (the Fixadas tab), which is the only
//          place where it answers a question.
//
// MEASURED result in the 726 px usable area: 726/156 = 4.6 rows of 5 = 20
// visible cards, against 726/224 = 3.2 rows of 4 = 12. 67% more.
#define BIB_LC_COLS       5
#define BIB_LC_W        326.0f
#define BIB_LC_H        132.0f
#define BIB_LC_PASSO    350.0f
#define BIB_LC_LINHA    156.0f
// 16 and not 20, and the number came from a CALCULATION, not taste: the support line is
// anchored at the BASE of the card to form a column with its neighbors, and with pad 20
// plus two title lines (2x32 of line spacing) the top block invaded that
// base — the guard pushed the support 5 px down and the capture showed
// long-title cards with the support misaligned from the rest of the row.
// 16 + 64 + 8 + 25 + 16 = 129 fits in the 132 without the guard firing.
#define BIB_LC_PAD       16.0f
#define BIB_LC_ENTRE     32.0f    // line spacing of the two-line title

// Where the grid starts in each state. With an open list there is no selector
// strip, so the grid rises.
#define BIB_GRADE_Y_ABERTA 354.0f

// "Salvos" = WANT TO WATCH, and it has TWO sources that land on the same mark
// (CatItem.naLista): the Trakt watchlist, put there by discovery, and the
// ACCOUNT library (sync_pull_library), put there by contalib.c.
// "Coleção" = I HAVE, and only Trakt has it. "Listas" = sets, not titles.
enum { MODO_SALVOS, MODO_NUVEM, MODO_LISTAS, BIB_N_MODOS };
static const char *ROT_MODO[BIB_N_MODOS] = { "Salvos", "Coleção", "Listas" };

// "Tipo" selector: the same values as the web.
enum { TIPO_TODOS, TIPO_FILME, TIPO_SERIE, BIB_N_TIPOS };
static const char *ROT_TIPO[BIB_N_TIPOS] = { "Todos", "Filmes", "Séries" };
// Seletor "Ordenar".
enum { ORD_ADICIONADOS, ORD_TITULO, ORD_ANO, BIB_N_ORD };
static const char *ROT_ORD[BIB_N_ORD] = { "Ordem da lista", "Título: A a Z", "Ano: mais recentes" };
// "Exibição" selector.
enum { VIS_CARTAZ, VIS_LISTA, BIB_N_VIS };
static const char *ROT_VIS[BIB_N_VIS] = { "Cartazes", "Lista" };
// "Fonte" selector, in Listas mode. "Públicas" is the search — it lives on the same
// wheel because it is one more origin of lists, not a separate place.
enum { FONTE_TRAKT, FONTE_SIMKL, FONTE_NUVIO, FONTE_FIXADAS, FONTE_PUB, BIB_N_FONTES };
static const char *ROT_FONTE[BIB_N_FONTES] =
  { "Trakt", "Simkl", "Nuvio", "Fixadas", "Públicas" };

// Which grid the focus is in. It is not one more mode: it is the same Listas mode with an
// open list on top.
enum { EST_TITULOS, EST_LISTAS, EST_ITENS };

static int modo = MODO_SALVOS;
static int tipo = TIPO_TODOS;
static int ordem = ORD_ADICIONADOS;
static int exibicao = VIS_CARTAZ;
static int fonte = FONTE_TRAKT;
static int pickSel = 0;          // which of the three selectors is in focus

static LstLista aberta;          // lista aberta (EST_ITENS)
static int  temAberta;
static char abertaMidia[8] = "MOVIE";
static int  acaoSel = 0;
static char recado[160];         // response to an action ("Fixada", the reason for the no)
static float recadoAte;

// Visible indices. >= 0 is a CATALOG index; < 0 is a title from the LOCAL
// saved list that is not in the catalog now, encoded as -(index + 1) in
// salvos_item(). See itemFiltro.
static int filtro[CAT_MAX + SALVOS_MAX];
static int nFiltro = 0;
static int totalModo = 0;
static Foco foco;
static float animModo[BIB_N_MODOS];
static float animPick[3];
static float animFoco[BIB_MAX_LINHAS][NV_BIB_COLUNAS];
// Art arriving, the same as the home (revela.h): one record per grid cell.
static RevelaArte revArte[BIB_MAX_LINHAS][NV_BIB_COLUNAS];
static float scrollY = 0.0f;
// Speed of the scroll's 2nd-order spring (anim_mola2): soft start and
// exponential tail, the SAME curve the home measures. The 1st-order one that was
// here started at maximum speed and the first frame already jumped 12%.
static float velY = 0.0f;
static int sair = 0, pedido = -1;
static int nCelulas = 0;         // cells of the grid in the current state
static unsigned buscaAberta;     // 1 while the search keyboard is on screen

// Account state. The true list is Trakt's, which marks
// ci->naLista/naColecao ON THE ITEM — there is no longer a per-index table here: the
// catalog is rebuilt from the network and a stored index points to another title
// on the next round. `comprado` survives because there is no source for it yet.
static char comprado[CAT_MAX];

// ---------------------------------------------------------------- preferencia

// THE DISPLAY CHOICE IS PER PROFILE, like fileirasui-p<N>.txt and agenda-p<N>.txt.
// Whoever switches profile on the "Quem esta assistindo?" screen does not inherit the display
// of the other, and the file without suffix keeps serving whoever never chose a profile.
static int prefPerfil = -1;
static const char *arquivoPref(void) {
  static char nome[64];
  int p = perfis_ativo();
  if (p <= 0) { snprintf(nome, sizeof nome, "bibliotecaui.txt"); return nome; }
  snprintf(nome, sizeof nome, "bibliotecaui-p%d.txt", p);
  return nome;
}
static void lerPref(void) {
  char *b;
  int p = perfis_ativo();
  if (p == prefPerfil) return;
  prefPerfil = p;
  exibicao = VIS_CARTAZ;
  b = dados_ler(arquivoPref());
  if (!b) return;
  { const char *s = strstr(b, "exibicao\t");
    if (s) exibicao = atoi(s + 9) ? VIS_LISTA : VIS_CARTAZ; }
  free(b);
}
static void gravarPref(void) {
  char txt[160];
  snprintf(txt, sizeof txt,
           "# Exibicao da Biblioteca neste perfil. 0 = cartazes, 1 = lista.\n"
           "exibicao\t%d\n", exibicao);
  dados_gravar(arquivoPref(), txt);
}

// ---------------------------------------------------------------- geometria

// THE CORNER RADIUS IS A FRACTION OF THE HEIGHT, not of the shorter side. CHECKED in
// FS_SDF (src/gfx.c): the fragment normalizes with `p = (uv - 0.5) * vec2(asp, 1.0)`, and the
// VERTICAL half-extent is always 0.5 — so `raio * h` is the radius in pixels,
// whatever the width. The comments in this repository that say
// "shorter side" are wrong; novidades11.c already recorded the same finding.
//
// WHAT THIS COST HERE, and it is not theoretical: the poster asked for `24.0f/268` (the
// WIDTH), which over 402 px of height gave a 36 px corner — half as much again as
// round as the web sheet demands. The list thumbnail asked for `8/64` and
// came out with 12. Two different shapes for the same intent, on the same screen.
static float raioPx(float px, float w, float h) {
  float r;
  if (h <= 0.0f) return 0.0f;
  r = px / h;
  if (r > 0.5f) r = 0.5f;                     // vertical capsule is the maximum
  if (w > 0.0f && r > 0.5f * w / h) r = 0.5f * w / h;   // no more than half the width
  return r;
}

static int estado(void) {
  if (modo != MODO_LISTAS) return EST_TITULOS;
  return temAberta ? EST_ITENS : EST_LISTAS;
}
// First focus row of the grid. With an open list there are no selectors.
static int gradeIni(void) { return estado() == EST_ITENS ? 1 : BIB_FIL_GRADE; }
// THE USABLE AREA COMES FROM THE RAIL (26/09, owner: "when the sidebar is in
// pinned mode it cuts the interface"). NV_BIB_X/NV_BIB_W are the web's measure with the bar
// COLLAPSED — 96 indent, 1728 usable. Pinned, the rail covers the first 144 px
// and the title, the tabs and the first column were born under it. Now everything
// starts from bibX() and the right edge stays at NV_BIB_DIR: the screen shrinks from the
// left, and what does not fit is a COLUMN, not a pixel.
static float bibX(void) {
  float x;
  ajustes_area_conteudo(NV_BIB_X, NV_TELA_W - NV_BIB_DIR, &x, NULL);
  return x;
}
static float bibW(void) {
  float w;
  ajustes_area_conteudo(NV_BIB_X, NV_TELA_W - NV_BIB_DIR, NULL, &w);
  return w;
}
// Posters: the poster stays at the measured 268 and one column goes (6 -> 5 with the rail
// fixed: 5 x 268 + 4 x 24 = 1436 in the 1584). Shrinking the poster to keep six
// would change the radius, the border and the art requested — and the owner already approved this size.
// List cards: stay FIVE and narrow (326 -> 297). The card is text
// in two lines, not art, and the density of five was his request (see
// BIB_LC_COLS).
static int colunasCartaz(void) {
  int n = (int)((bibW() + NV_BIB_CARD_GAP) / (NV_BIB_CARD_W + NV_BIB_CARD_GAP));
  return n < 1 ? 1 : n > NV_BIB_COLUNAS ? NV_BIB_COLUNAS : n;
}
static float larguraCartaoLista(void) {
  float w = (bibW() - (BIB_LC_COLS - 1) * (BIB_LC_PASSO - BIB_LC_W)) / BIB_LC_COLS;
  return w < BIB_LC_W ? w : BIB_LC_W;
}
static int colunas(void) {
  if (exibicao == VIS_LISTA) return 1;
  return estado() == EST_LISTAS ? BIB_LC_COLS : colunasCartaz();
}
static float passoColuna(void) {
  return estado() == EST_LISTAS ? larguraCartaoLista() + (BIB_LC_PASSO - BIB_LC_W)
                                : (NV_BIB_CARD_W + NV_BIB_CARD_GAP);
}
// THE ROW HEIGHT IS THE SCROLL'S: alturaLinha/passoLinha are the SINGLE source
// for the drawing loop and for the scrollY calculation in biblioteca_atualizar.
// A title row (168) and a list row (96) do not have the same height,
// and that is why the list display asks for the state.
static float alturaLinha(void) {
  if (exibicao == VIS_LISTA) return estado() == EST_LISTAS ? BIB_LL_H : BIB_LIN_H;
  if (estado() == EST_LISTAS) return BIB_LC_H;
  // poster + gap + titulo (32/500, lh 1.18 -> 37.8)
  return NV_BIB_POSTER_H + NV_BIB_TIT_GAP + 37.8f;
}
static float passoLinha(void) {
  if (exibicao == VIS_LISTA) return estado() == EST_LISTAS ? BIB_LL_PASSO : BIB_LIN_PASSO;
  if (estado() == EST_LISTAS) return BIB_LC_LINHA;
  return NV_BIB_LINHA_PASSO;
}
static float gradeY(void) {
  return estado() == EST_ITENS ? BIB_GRADE_Y_ABERTA : BIB_GRADE_Y_TITULOS;
}
static int nLinhas(void) { return (nCelulas + colunas() - 1) / colunas(); }

static int ehSerie(const CatItem *ci) {
  return ci && (!strcmp(ci->tipo, "series") || ci->nTemporadas > 0
                || ci->temporada > 0);
}

// ---------------------------------------------------------------- montagem

// How many cells the grid of the current state has. The three sources are different and
// this is where they meet, so the focus map and the scroll are one.
static int contarCelulas(void) {
  int n;
  if (estado() == EST_TITULOS) return nFiltro;
  if (estado() == EST_LISTAS)  return lst_n();
  n = lst_itens_n();
  return n > LST_ITENS_MAX * 8 ? LST_ITENS_MAX * 8 : n;
}

// Rebuilds the focus map. Called on every change of mode, source, type, order,
// display — and when the network adds items —, because the number of columns of the
// last row changes with the filter and a focus pointing to a column that does not
// exist anymore draws an empty rectangle.
// Columns with which the focus map was built. The fixed rail changes colunas() from
// outside this screen (the option lives in Ajustes); biblioteca_atualizar compares and
// rebuilds the map, otherwise the 5-wide grid would walk with the 6-wide navigation.
static int ncMapa = 0;
static void remapear(int preservar) {
  int linhas, cols[FOCUS_MAX_FILEIRAS], r, ini = gradeIni(), nc = colunas();
  ncMapa = nc;
  int fAntes = foco.fileira, cAntes = foco.coluna;
  nCelulas = contarCelulas();
  linhas = nLinhas();
  if (linhas > FOCUS_MAX_FILEIRAS - ini) linhas = FOCUS_MAX_FILEIRAS - ini;
  if (estado() == EST_ITENS) cols[0] = 3;          // as tres acoes
  else { cols[BIB_FIL_MODO] = BIB_N_MODOS; cols[BIB_FIL_PICK] = 3; }
  for (r = 0; r < linhas; r++) {
    int resto = nCelulas - r * nc;
    cols[ini + r] = resto > nc ? nc : resto;
  }
  focus_iniciar(&foco, ini + linhas, cols);
  if (preservar && fAntes < ini + linhas) {
    foco.fileira = fAntes;
    foco.coluna = cAntes < foco.nColunas[fAntes] ? cAntes
                                                 : foco.nColunas[fAntes] - 1;
    if (foco.coluna < 0) foco.coluna = 0;
    // DOES NOT RESET THE ANIMATIONS when focus is preserved. remapear(1) is called on
    // EVERY frame in which the network adds items; resetting there made the focused
    // poster's spring restart with every page that arrived, and the focus blinked
    // while the list loaded.
    return;
  }
  scrollY = 0.0f; velY = 0.0f;
  memset(animFoco, 0, sizeof animFoco); memset(revArte, 0, sizeof revArte);
}

// The item at a position of `filtro`. A local saved item outside the catalog becomes a
// CatItem assembled in `tmp` from what the local list stored (title, poster,
// meta), the same way as the item of an open list (lst_item).
static const CatItem *itemFiltro(int v, CatItem *tmp) {
  const SalvoItem *s;
  if (v >= 0) return cat_item(v);
  s = salvos_item(-v - 1);
  if (!s || !tmp) return NULL;
  memset(tmp, 0, sizeof *tmp);
  snprintf(tmp->imdb, sizeof tmp->imdb, "%s", s->id);
  snprintf(tmp->tipo, sizeof tmp->tipo, "%s", s->tipo);
  snprintf(tmp->titulo, sizeof tmp->titulo, "%s", s->titulo);
  snprintf(tmp->poster, sizeof tmp->poster, "%s", s->poster);
  snprintf(tmp->meta, sizeof tmp->meta, "%s", s->meta);
  tmp->nota = s->nota;
  tmp->naLista = 1;
  arte_metahub_preencher(tmp);
  return tmp;
}
// Only the sort keys, WITHOUT assembling a CatItem: the sort compares O(n^2)
// times and assembling 15 KB per comparison would cost gigabytes of memset.
static const char *tituloFiltro(int v) {
  const CatItem *c; const SalvoItem *s;
  if (v >= 0) { c = cat_item(v); return c ? c->titulo : ""; }
  s = salvos_item(-v - 1); return s ? s->titulo : "";
}
static const char *metaFiltro(int v) {
  const CatItem *c; const SalvoItem *s;
  if (v >= 0) { c = cat_item(v); return c ? c->meta : ""; }
  s = salvos_item(-v - 1); return s ? s->meta : "";
}
static int ehSerieSalvo(const SalvoItem *s) {
  return s && !strcmp(s->tipo, "series");
}

// 1 when an already COUNTED catalog item is the same title as `id`. Looks at the
// counted ones, and not only those in `filtro`: the type selector hides some, and the
// mode's counter must not count the same title twice either.
static int contados[CAT_MAX];
static int nContados;
static int jaNoFiltro(const char *id) {
  int i;
  if (!id || !id[0]) return 0;
  for (i = 0; i < nContados; i++) {
    const CatItem *c = cat_item(contados[i]);
    if (c && salvos_mesmo_titulo(c->imdb, id)) return 1;
  }
  return 0;
}

// Rebuilds the visible list of TITLES (Salvos and Coleção modes).
static void reconstruir(void) {
  int n = cat_n();
  if (n > CAT_MAX) n = CAT_MAX;
  nFiltro = 0;
  totalModo = 0;
  nContados = 0;
  for (int i = 0; i < n; i++) {
    const CatItem *ci = cat_item(i);
    if (!ci) continue;
    // "Salvos" = WANT TO WATCH (Trakt watchlist). "Coleção" = I HAVE.
    //
    // The two modes showed almost the SAME list: both included ci->naLista,
    // so switching pills practically changed nothing and the two had no
    // reason to exist. The split is now Trakt's own, which separates
    // watchlist (what one intends to watch) from collection (what one owns) — they are
    // different questions and each pill answers one.
    //
    // And it reads from the ITEM, no longer from the naLista[] vector indexed by position. That
    // vector was a known and documented mistake: the catalog is REBUILT from the
    // network on every discovery, so position 3 today is another title tomorrow —
    // the "saved" mark migrated by itself to a movie nobody saved.
    int entra = (modo == MODO_SALVOS) ? ci->naLista
                                      : (ci->naColecao || comprado[i]);
    if (!entra) continue;
    // ONE POSTER PER TITLE. The same title lives in several rows, each one
    // with its own marked copy, and the series with progress has id "tt123:1:2"
    // next to the "tt123" of the watchlist — the grid showed the title twice. The
    // rule is that of salvos_mesmo_titulo, the same as the Saved panel's.
    if (jaNoFiltro(ci->imdb)) continue;
    // Saved = want to watch: a series Trakt says is fully watched is done.
    if (modo == MODO_SALVOS && ehSerie(ci) && trakt_serie_concluida(ci->imdb)) continue;
    if (nContados < CAT_MAX) contados[nContados++] = i;
    totalModo++;
    if (tipo == TIPO_FILME && ehSerie(ci)) continue;
    if (tipo == TIPO_SERIE && !ehSerie(ci)) continue;
    // `hideUnreleasedContent`: without a year in `meta` the title has not yet premiered from
    // the catalog's point of view, and the preference says to hide it.
    if (ajustes_ocultar_nao_lancados() && !ci->meta[0]) continue;
    filtro[nFiltro++] = i;
  }
  // THE LOCAL SAVED ITEMS THAT THE CATALOG DOES NOT HAVE. salvos_aplicar_catalogo only MARKS
  // whoever is in the catalog, on purpose (it does not inflate the catalog with 15 KB per
  // title); but that is why the title saved ON THIS TV vanished from the Library
  // as soon as discovery republished the catalog without it — "what I add
  // now does not show up" (issue from Owlphibia29). The Saved panel already drew
  // from the local list; the Library now does too. Newest first: the local
  // list is in insertion order, and whoever just saved looks for what they saved.
  if (modo == MODO_SALVOS) {
    for (int k = salvos_n() - 1; k >= 0 && nFiltro < (int)(sizeof filtro / sizeof filtro[0]); k--) {
      const SalvoItem *s = salvos_item(k);
      if (!s || !s->id[0] || cat_indice_por_imdb(s->id) >= 0) continue;
      if (ehSerieSalvo(s) && trakt_serie_concluida(s->id)) continue;
      totalModo++;
      if (tipo == TIPO_FILME && ehSerieSalvo(s)) continue;
      if (tipo == TIPO_SERIE && !ehSerieSalvo(s)) continue;
      if (ajustes_ocultar_nao_lancados() && !s->meta[0]) continue;
      filtro[nFiltro++] = -k - 1;
    }
  }

  // Insertion sort — it is a few dozen items, once per switch.
  if (ordem != ORD_ADICIONADOS) {
    for (int i = 1; i < nFiltro; i++) {
      int v = filtro[i], j = i - 1;
      while (j >= 0) {
        int maior;
        if (ordem == ORD_TITULO)
          maior = strcmp(tituloFiltro(filtro[j]), tituloFiltro(v)) > 0;
        else /* ORD_ANO, decrescente */
          maior = strcmp(metaFiltro(filtro[j]), metaFiltro(v)) < 0;
        if (!maior) break;
        filtro[j + 1] = filtro[j]; j--;
      }
      filtro[j + 1] = v;
    }
  }
  remapear(0);
}

// Asks the lists module for the chosen source. Each one costs at most ONE
// network request (see listas.h).
static void pedirFonte(void) {
  switch (fonte) {
    case FONTE_TRAKT:   lst_pedir(LST_TRAKT); break;
    case FONTE_SIMKL:   lst_pedir(LST_SIMKL); break;
    case FONTE_NUVIO:   lst_pedir(LST_NUVIO); break;
    case FONTE_FIXADAS: lst_pedir_fixadas();  break;
    default:            lst_buscar("");       break;   // tendencias
  }
  remapear(0);
}

static int iniciado;
int biblioteca_iniciar(void) {
  // Zeroed ONCE per process, and not on every entry.
  if (!iniciado) {
    memset(comprado, 0, sizeof comprado);
    iniciado = 1;
  }
  prefPerfil = -1;
  lerPref();
  lst_iniciar();
  modo = MODO_SALVOS; tipo = TIPO_TODOS; ordem = ORD_ADICIONADOS;
  pickSel = 0; temAberta = 0; acaoSel = 0; recado[0] = 0; recadoAte = 0.0f;
  buscaAberta = 0;
  memset(animModo, 0, sizeof animModo);
  memset(animPick, 0, sizeof animPick);
  sair = 0; pedido = -1;
  reconstruir();
  // Focus is born on the modes bar: whoever enters is still choosing the cut.
  foco.fileira = BIB_FIL_MODO;
  foco.coluna = modo;
  return 1;
}

void biblioteca_encerrar(void) { }

int biblioteca_na_lista(int i) {
  // The truth is the ITEM's mark, which discovery fills with the Trakt
  // watchlist. The per-index vector that answered here pointed to another title
  // as soon as the catalog was rebuilt.
  const CatItem *c = cat_item(i);
  return c ? c->naLista : 0;
}
int biblioteca_comprado(int i) { return (i >= 0 && i < CAT_MAX) ? comprado[i] : 0; }
void biblioteca_alternar_lista(int i) {
  // Only rebuilds the list. Whoever flips the mark is cat_definir_na_lista, at the same
  // point that talks to Trakt (app.c) — having TWO owners of the same state was
  // what left the library disagreeing with the detail's "+" button.
  (void)i;
  if (modo != MODO_LISTAS) reconstruir();
}

int biblioteca_quer_sair(void) { int v = sair; sair = 0; return v; }

int biblioteca_pediu_abrir(int *indiceCatalogo) {
  if (pedido < 0) return 0;
  if (indiceCatalogo) *indiceCatalogo = pedido;
  pedido = -1;
  return 1;
}

// ---------------------------------------------------------------- acoes

static void dizer(const char *s) {
  snprintf(recado, sizeof recado, "%s", s ? s : "");
  recadoAte = 4.0f;
}

// OK on an item coming from a LIST. It is not in the catalog: whoever opens the
// detail needs an index in cat_item(), so either it already exists (same imdb) or
// it goes in at the end. It is the same path as the actor filmography and "Mais como este".
static void abrirItemDaLista(int i) {
  CatItem it;
  int idx;
  if (!lst_item(i, &it) || !it.imdb[0]) return;
  idx = cat_indice_por_imdb(it.imdb);
  if (idx < 0) idx = cat_acrescentar(&it);
  if (idx >= 0) pedido = idx;
}

static void alternarExibicao(void) {
  exibicao = (exibicao + 1) % BIB_N_VIS;
  gravarPref();
  remapear(0);
}

static void fecharAberta(void) {
  temAberta = 0;
  // The message was for the action done INSIDE the list ("Adicionada à Home"). Leaving it
  // alive in the list of lists makes it look like a response to what the person did now —
  // it appeared like this in the capture, over the Simkl tab.
  recado[0] = 0; recadoAte = 0.0f;
  remapear(0);
  foco.fileira = BIB_FIL_GRADE;
  foco.coluna = 0;
}

static void abrirLista(int i) {
  const LstLista *l = lst_lista(i);
  if (!l) return;
  aberta = *l;
  snprintf(abertaMidia, sizeof abertaMidia, "%s",
           l->midia[0] ? l->midia : "MOVIE");
  temAberta = 1;
  acaoSel = 0;
  recado[0] = 0;
  lst_abrir(&aberta, abertaMidia);
  remapear(0);
  foco.fileira = 0;
  foco.coluna = 0;
}

static void executarAcao(int a) {
  const char *porque = "";
  if (!temAberta) return;
  if (a == 0) {
    dizer(lst_alternar_fixada(&aberta) ? "Fixada na Biblioteca"
                                       : "Tirada da Biblioteca");
    return;
  }
  if (a == 1) {
    if (!lst_aceita_home(&aberta, &porque)) { dizer(porque); return; }
    dizer(lst_alternar_home(&aberta) ? "Adicionada à Home"
                                     : "Tirada da Home");
    return;
  }
  // TYPE. /lists/<id>/items asks for ONE type at a time — and that is how descoberta.c
  // builds the URL, and Simkl separates /sync/all-items/movies from /shows the same
  // way. So the switch is explicit instead of pretending to be a mixed list.
  snprintf(abertaMidia, sizeof abertaMidia, "%s",
           strcasecmp(abertaMidia, "TV") ? "TV" : "MOVIE");
  lst_abrir(&aberta, abertaMidia);
  remapear(0);
}

// ---------------------------------------------------------------- eventos

static void eventoAberta(SDL_Keycode k) {
  if (foco.fileira == 0) {
    if (k == SDLK_UP) { sair = 1; return; }
    if (k == SDLK_RIGHT && acaoSel < 2) { acaoSel++; foco.coluna = acaoSel; return; }
    if (k == SDLK_LEFT  && acaoSel > 0) { acaoSel--; foco.coluna = acaoSel; return; }
    if (k == SDLK_DOWN) { if (nCelulas) focus_mover_grade(&foco, 0, 1); return; }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) executarAcao(acaoSel);
    return;
  }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    int i = (foco.fileira - 1) * colunas() + foco.coluna;
    if (i >= 0 && i < nCelulas) abrirItemDaLista(i);
    return;
  }
  if (k == SDLK_RIGHT)     focus_mover_grade(&foco, 1, 0);
  else if (k == SDLK_LEFT) (void)focus_mover_grade(&foco, -1, 0);
  else if (k == SDLK_DOWN) {
    focus_mover_grade(&foco, 0, 1);
    // Reached the end of what was downloaded: asks for the next page. The module refuses
    // by itself when the previous one came back short.
    if (foco.fileira >= foco.nFileiras - 2) lst_itens_mais();
  } else if (k == SDLK_UP) {
    if (foco.fileira == 1) { foco.fileira = 0; foco.coluna = acaoSel; }
    else focus_mover_grade(&foco, 0, -1);
  }
}

void biblioteca_evento(const SDL_Event *e) {
  // THE SEARCH KEYBOARD IS MODAL: while it is on screen, it keeps ALL
  // the keys. Letting the grid respond underneath was the defect the friend-code
  // search already had.
  if (teclado_aberto()) { teclado_evento(e); return; }
  if (e->type != SDL_KEYDOWN) return;
  SDL_Keycode k = e->key.keysym.sym;
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE) {
    // Inside a list, Back returns TO THE LIST OF LISTS before closing
    // the screen — the inverse of the movement that led there.
    if (temAberta) fecharAberta(); else sair = 1;
    return;
  }

  if (estado() == EST_ITENS) { eventoAberta(k); return; }

  // Modes bar: left/right SWITCHES the mode, and switching rebuilds the focus
  // map. That is why the mode changes HERE and not through focus_mover — calling the two in the
  // wrong order returned focus to column 0 on every movement.
  if (foco.fileira == BIB_FIL_MODO) {
    if (k == SDLK_UP) { sair = 1; return; }
    if ((k == SDLK_RIGHT && modo < BIB_N_MODOS - 1) ||
        (k == SDLK_LEFT  && modo > 0)) {
      modo += (k == SDLK_RIGHT) ? 1 : -1;
      recado[0] = 0;
      if (modo == MODO_LISTAS) pedirFonte(); else reconstruir();
      foco.fileira = BIB_FIL_MODO; foco.coluna = modo;
      return;
    }
    if (k == SDLK_DOWN || k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
      foco.fileira = BIB_FIL_PICK; foco.coluna = pickSel;
    }
    return;
  }

  // Selector row: left/right walks BETWEEN the three; OK cycles the value of
  // the one in focus. The web opens a dropdown menu; on a D-pad, cycling on the selector itself
  // saves the round trip to the list.
  if (foco.fileira == BIB_FIL_PICK) {
    if (k == SDLK_RIGHT && pickSel < 2) { pickSel++; foco.coluna = pickSel; return; }
    if (k == SDLK_LEFT  && pickSel > 0) { pickSel--; foco.coluna = pickSel; return; }
    if (k == SDLK_UP)   { foco.fileira = BIB_FIL_MODO; foco.coluna = modo; return; }
    if (k == SDLK_DOWN) { if (nCelulas) focus_mover_grade(&foco, 0, 1); return; }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
      if (modo == MODO_LISTAS) {
        if (pickSel == 0) {
          fonte = (fonte + 1) % BIB_N_FONTES;
          pedirFonte();
        } else if (pickSel == 1) alternarExibicao();
        else {
          // The third selector in Listas mode IS the public search. It opens the
          // typing modal the app already has (src/teclado.c) instead of a
          // second grid of letters — see the note at the top of that file.
          fonte = FONTE_PUB;
          buscaAberta = 1;
          teclado_abrir("Procurar listas públicas",
                        "Listas de qualquer pessoa no Trakt", TECLADO_MAX);
        }
      } else {
        if (pickSel == 0)      { tipo = (tipo + 1) % BIB_N_TIPOS;   reconstruir(); }
        else if (pickSel == 1) { ordem = (ordem + 1) % BIB_N_ORD;   reconstruir(); }
        else                     alternarExibicao();
      }
      foco.fileira = BIB_FIL_PICK; foco.coluna = pickSel;
    }
    return;
  }

  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    int i = (foco.fileira - BIB_FIL_GRADE) * colunas() + foco.coluna;
    if (i < 0 || i >= nCelulas) return;
    if (estado() == EST_LISTAS) abrirLista(i);
    else if (filtro[i] >= 0)    pedido = filtro[i];
    else {
      // Local saved item outside the catalog: goes at the end of it so the detail has an
      // index, the same path as abrirItemDaLista.
      CatItem it;
      const CatItem *ci = itemFiltro(filtro[i], &it);
      int idx = ci ? cat_indice_por_imdb(ci->imdb) : -1;
      if (ci && idx < 0) idx = cat_acrescentar(ci);
      if (idx >= 0) pedido = idx;
    }
    return;
  }
  // The library grid is a GRID: keep the column going up and down, and
  // do not go back to the column where the cursor last was in that row.
  if (k == SDLK_RIGHT)     focus_mover_grade(&foco, 1, 0);
  else if (k == SDLK_LEFT) (void)focus_mover_grade(&foco, -1, 0);
  else if (k == SDLK_DOWN) focus_mover_grade(&foco, 0, 1);
  else if (k == SDLK_UP) {
    if (foco.fileira == BIB_FIL_GRADE) { foco.fileira = BIB_FIL_PICK; foco.coluna = pickSel; }
    else focus_mover_grade(&foco, 0, -1);
  }
}

// ---------------------------------------------------------------- atualizar

void biblioteca_atualizar(float dt, Uint32 agora) {
  int linhas, r, c, ini = gradeIni();
  (void)agora;
  lerPref();
  if (teclado_aberto()) teclado_atualizar(dt, agora);
  if (buscaAberta && !teclado_aberto()) {
    // The result is CONSUMED ON READ (teclado.h contract): asking
    // twice fired two searches for the same OK.
    int r2 = teclado_resultado();
    buscaAberta = 0;
    if (r2 == TECLADO_PRONTO) { lst_buscar(teclado_texto()); remapear(0); }
  }
  if (recadoAte > 0.0f) recadoAte -= dt;

  // THE GRID GROWS BY ITSELF when the network delivers more. Without remapear, the new rows
  // exist in the module and focus reaches none of them.
  if (contarCelulas() != nCelulas || colunas() != ncMapa) remapear(1);
  // Trakt answered whether a saved series is finished: rebuild the grid.
  {
    static unsigned gerConc;
    unsigned g = trakt_concluidos_geracao();
    if (g != gerConc) {
      gerConc = g;
      if (modo == MODO_SALVOS && estado() != EST_ITENS) {
        int fr = foco.fileira, co = foco.coluna;
        reconstruir();
        if (fr < foco.nFileiras) {
          foco.fileira = fr;
          foco.coluna = co < foco.nColunas[fr] ? co : (foco.nColunas[fr] > 0 ? foco.nColunas[fr] - 1 : 0);
        }
      }
    }
  }

  for (int a = 0; a < BIB_N_MODOS; a++) {
    float alvo = (estado() != EST_ITENS && foco.fileira == BIB_FIL_MODO
                  && foco.coluna == a) ? 1.0f : 0.0f;
    animModo[a] = anim_mola(animModo[a], alvo, dt,
                            alvo > animModo[a] ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
  }
  for (int p = 0; p < 3; p++) {
    float alvo = (foco.fileira == (estado() == EST_ITENS ? 0 : BIB_FIL_PICK)
                  && foco.coluna == p) ? 1.0f : 0.0f;
    animPick[p] = anim_mola(animPick[p], alvo, dt,
                            alvo > animPick[p] ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
  }
  linhas = nLinhas();
  if (linhas > BIB_MAX_LINHAS) linhas = BIB_MAX_LINHAS;
  for (r = 0; r < linhas; r++)
    for (c = 0; c < colunas() && c < NV_BIB_COLUNAS; c++) {
      float alvo = focus_indice(&foco, ini + r, c) ? 1.0f : 0.0f;
      animFoco[r][c] = anim_mola(animFoco[r][c], alvo, dt,
                                 alvo > animFoco[r][c] ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
    }

  // Scrolls the MINIMUM for the focused row to fit entirely in the usable area. With focus on the
  // header the target is 0 — going back to the top is part of going back to the bar.
  float alvo = scrollY;
  if (foco.fileira >= ini) {
    float topo = gradeY() + (foco.fileira - ini) * passoLinha();
    float base = topo + alturaLinha();
    if (base - alvo > BIB_GRADE_BASE)  alvo = base - BIB_GRADE_BASE;
    if (topo - alvo < gradeY())        alvo = topo - gradeY();
  } else {
    alvo = 0.0f;
  }
  if (alvo < 0.0f) alvo = 0.0f;
  scrollY = anim_mola2(&velY, scrollY, alvo, dt, NV_MOLA2_SCROLL);
}

// ---------------------------------------------------------------- desenho

// TRANSLATION: THERE IS NO i18n() IN THIS DRAWING BLOCK, and it is not an oversight. Whoever
// translates is text.c — every txt_linha/txt_linha_corta/txt_bloco passes the string through
// i18n before rasterizing (see the note at the top of idioma.h). Calling i18n here
// would translate twice. The ONLY calls to i18n in this file are
// inside snprintf: an ASSEMBLED sentence never matches a key, so there the
// PARTS have to be translated before being glued together.
//
// THIS APP'S FOCUS SURFACE, in a single function: pill FILLED in the highlight
// color with DARK text, no ring. Owner's decision on 16/09/2026, recorded
// in menu.c ("buttons when selected turn white with black text ...
// and the outline can go"). Here it applies to modes, selectors and actions.
//
// Chosen-but-unfocused stays with a #303030 background and a discreet ring: without
// this third state, moving focus down to the grid erases the indication of which cut
// is in effect — the defect of the detail's season tabs.
// THE SECONDARY INK on both sides of the surface, on DESIGN.md's text
// ladder. #9699A2 (150,153,162) is the contrast FLOOR over the dark background
// (~5.6:1) and is the spelling the document says to use in new code — this
// file had 179,179,179 and 168 pure gray, which is drift.
//
// Over the HIGHLIGHT surface the secondary ink comes from ajustes_tinta_foco2():
// 238 over colored highlight (at 3 m, 225 already read as gray over pink — owner,
// 21/09) and 60 over white highlight. The primary is ajustes_tinta_foco(), 255 or
// 20 — and only it arrives here as 255 or 20: the resting surfaces write in
// 235/200, so the primary's value says which surface the text is on.
static void tintaSecundaria(int principal, int *r, int *g, int *b) {
  if (principal == ajustes_tinta_foco()) {
    *r = *g = *b = ajustes_tinta_foco2();
    return;
  }
  *r = 150; *g = 153; *b = 162;
}

// THERE IS NO RING HERE, and this is the 16/09 fix (second pass). The owner
// looked at the capture and went straight to the point: "the selected button must be a fill
// without an outline". The house rule makes no exception for "chosen but without focus" —
// which is exactly what this file drew, a #303030 pill with a light ring
// around it, and it was the only outline left on a fillable surface.
//
// THE THREE STATES BECOME THREE FILLS of the SAME family, which is
// what allows removing the ring without losing the distinction:
//
//   chosen + focus      -> the FULL highlight color
//   chosen, no focus    -> the same color at 60%, mixed with the page background
//   not chosen          -> #222, as it always was
//
// THE TEXT INK OVER THE HIGHLIGHT IS ajustes_tinta_foco(), and not a
// local calculation. This file had its own luminance with a step at 0.42, which
// put BLACK text over pink and over yellow; the owner's rule (21/09/2026)
// is one for the whole app — white over any highlight, dark only over a
// white highlight — and lives in ajustes.c so there are not two versions of it.
//
// Over the 60% highlight (chosen without focus) the same ink is still right: 60%
// of a color is darker than the color, so white wins contrast; and 60% of white
// is gray 153, where the dark that ajustes_tinta_foco returns for the
// white highlight still reads.

// How much of the highlight remains in the "chosen, but focus is elsewhere" state.
// 0.60 measured in the capture: below that it gets too close to the #222 of the not
// chosen at 3 m; above, it gets too close to the focused one.
#define BIB_ESCOLHIDA_DIM 0.60f

// THE GLOW BEHIND THE FOCUS: the diffuse stain in the highlight color that makes the pill
// "light up" instead of just changing color — the same measure as the side menu and the
// top of the guide (0.9x the height of slack per side, 2.8x the height in total, alpha
// 0.35 x spring). GFX_SOMBRA is a radial stain, so on a wide, low pill
// it comes out stronger at the tips than in the middle, and it is like that in the
// menu too. FILL-RATE: the stain of a 1728x168 row measures ~2030x470, almost
// half a screen — and only ONE row is in focus at a time, which fits the rule
// in gfx.h of at most one extra full screen per frame.
//
// `folga` is how much the stain goes beyond the pill, as a fraction of its height: 0.9
// for the 56 pills (the menu's measure) and 0.3 for the 168 rows — with
// 0.9 the stain of a row rose 150 px over the neighbor above and went down another
// 150 over the one below, and both came out with a light band across the middle,
// seen in the capture. 0.3 (50 px) stops over the 12 gap and the rim.
static void brilhoFoco(GfxRect r, float folga, float f, float a) {
  float ar, ag, ab;
  GfxRect luz;
  if (f <= 0.01f) return;
  ajustes_acento(&ar, &ag, &ab);
  luz.x = r.x - r.h * folga; luz.y = r.y - r.h * folga;
  luz.w = r.w + r.h * folga * 2.0f; luz.h = r.h * (1.0f + folga * 2.0f);
  gfx_rect(luz, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f, ar, ag, ab, 0.35f * f * a);
}

static int pilula(GfxRect r, float raio, float f, int escolhida) {
  float ar, ag, ab;
  ajustes_acento(&ar, &ag, &ab);
  brilhoFoco(r, 0.9f, f, 1.0f);
  if (escolhida) {
    // A single pill, with the color interpolating between the 60% highlight and the full
    // highlight according to the focus spring. No two overlapping layers: the lower one
    // showed through the anti-aliasing edges while the upper one rose.
    float m = anim_clamp(f, 0.0f, 1.0f);
    float k = BIB_ESCOLHIDA_DIM + (1.0f - BIB_ESCOLHIDA_DIM) * m;
    gfx_cor(r, raio, ar * k, ag * k, ab * k, 1.0f);
    return ajustes_tinta_foco();
  }
  if (f > 0.01f) gfx_cor(r, raio, ar, ag, ab, f);
  gfx_cor(r, raio, 0.133f, 0.133f, 0.133f, 1.0f - f);
  // The light -> dark switch is in the MIDDLE of the spring: already rasterized text does not change
  // color, and switching at the end would leave light text on a light pill for half
  // the way — which is the "light-on-light" defect already seen in this app.
  return f > 0.5f ? ajustes_tinta_foco() : 200;
}

// THE SURFACE OF A LIST ROW: at rest 0.10/0.11/0.13 (a blue-gray
// one step above the #0D0D0D background, and not the #222 of the buttons — the row is
// content, not a control, and the #222 at 168 px of height weighed like a
// shelf); in focus the full highlight color with the glow behind. Returns the
// main ink of the text, by the same rule as pilula().
static int superficieLinha(GfxRect r, float raio, float f, float a) {
  float ar, ag, ab;
  ajustes_acento(&ar, &ag, &ab);
  brilhoFoco(r, 0.3f, f, a);
  if (f > 0.01f) gfx_cor(r, raio, ar, ag, ab, f * a);
  if (f < 0.99f) gfx_cor(r, raio, 0.10f, 0.11f, 0.13f, (1.0f - f) * a);
  return f > 0.5f ? ajustes_tinta_foco() : 235;
}

// THE TRAKT WORDMARK, in place of the word "TRAKT" set in the interface font.
// Owner's request: "let's use the trakt logo, the one written
// trakt". The art is already versioned in art/marcas/trakt_wordmark.png.
//
// GFX_MARCA, and not ordinary image drawing, and the file justifies it: MEASURED, it
// has a SINGLE opaque color (255,255,255) over alpha — it is a monochrome cutout,
// which is how Trakt distributes the wordmark. In such a cutout the shape comes from the
// ALPHA and the color comes from whoever draws, so it can receive the INK OF THE SURFACE
// it is on. This is not recoloring a brand on a whim: without tinting, the white wordmark
// over the light focus pill VANISHES — it is the same light-on-light that this
// app has already suffered twice. With the file's RGB (GFX_CARD) it would be even worse: the
// card mode ignores alpha and paints a BOX behind the letters, which is the
// defect detail.c already recorded.
//
// THE HEIGHT RULES and the width comes from the file's REAL aspect — hardcoding both
// would distort the drawing if the art is swapped. Returns the drawn width, or 0
// when the texture has not arrived yet: then the caller writes the word, because a
// seal that blinks while decoding is worse than a text seal.
// Width the wordmark occupies at a given height, or 0 while the texture has not
// arrived. Separate from the drawing because the header seal is aligned to the RIGHT:
// it needs the width before knowing where to start drawing.
static float marcaTraktLargura(float h) {
  const char *cam = extras_caminho_marca_nome("trakt_wordmark");
  float ap;
  if (!cam || !cam[0] || !tex_obter_larg(cam, 220.0f)) return 0.0f;
  ap = tex_aspecto(cam);
  if (ap <= 0.0f) ap = 320.0f / 122.0f;
  return h * ap;
}

static float marcaTrakt(float x, float y, float h, int tinta, float alpha) {
  const char *cam = extras_caminho_marca_nome("trakt_wordmark");
  GLuint t;
  float w, c;
  if (!cam || !cam[0]) return 0.0f;
  t = tex_obter_larg(cam, 220.0f);
  if (!t) return 0.0f;
  w = marcaTraktLargura(h);
  c = (float)tinta / 255.0f;
  gfx_tex_aspect_atual = 0.0f;
  gfx_rect((GfxRect){ x, y, w, h }, t, GFX_MARCA, 0, 0, 0, 0.0f, c, c, c, alpha);
  return w;
}

static void desenhaModo(int a, float f) {
  float centro = bibX() + a * NV_BIB_MODO_PASSO + NV_BIB_MODO_W * 0.5f;
  int sel = (a == modo);
  TxtLinha l = txt_linha(TXT_COND_CALLOUT, ROT_MODO[a], 235, 235, 235, 255);
  if (sel) {
    float ar, ag, ab, k = 0.60f + 0.40f * anim_clamp(f, 0.0f, 1.0f);
    GfxRect r = { centro - ((float)l.w + 40.0f) * 0.5f, NV_BIB_MODO_Y,
                  (float)l.w + 40.0f, NV_BIB_MODO_H };
    ajustes_acento(&ar, &ag, &ab);
    brilhoFoco(r, 0.9f, f, 1.0f);
    gfx_cor(r, 0.5f, ar * k, ag * k, ab * k, 1.0f);
    l = txt_linha(TXT_COND_CALLOUT, ROT_MODO[a], ajustes_tinta_foco(),
                  ajustes_tinta_foco(), ajustes_tinta_foco(), 255);
    txt_desenhar_alpha(l, r.x + (r.w - l.w) * 0.5f,
                       r.y + (r.h - l.h) * 0.5f, 1.0f);
  } else {
    // Inactive tab is loose text: no gray pill competes with the active one.
    txt_desenhar_alpha(l, centro - l.w * 0.5f,
                       NV_BIB_MODO_Y + (NV_BIB_MODO_H - l.h) * 0.5f, 0.92f);
  }
}

static void pickerTexto(int p, const char **rot, const char **val) {
  if (modo == MODO_LISTAS) {
    *rot = p == 0 ? "Fonte" : p == 1 ? "Exibição" : "Listas públicas";
    *val = p == 0 ? ROT_FONTE[fonte] : p == 1 ? ROT_VIS[exibicao] : "Procurar";
  } else {
    *rot = p == 0 ? "Tipo" : p == 1 ? "Ordenar" : "Exibição";
    *val = p == 0 ? ROT_TIPO[tipo] : p == 1 ? ROT_ORD[ordem] : ROT_VIS[exibicao];
  }
}

static float pickerLargura(int p) {
  const char *rot, *val;
  TxtLinha tr, tv, sep;
  pickerTexto(p, &rot, &val);
  tr = txt_linha(TXT_COND_CAPTION2, rot, 0, 0, 0, 255);
  tv = txt_linha(TXT_COND_CALLOUT, val, 0, 0, 0, 255);
  sep = txt_linha(TXT_COND_CAPTION2, "·", 0, 0, 0, 255);
  return (float)tr.w + (float)sep.w + (float)tv.w + BIB_PICK_PADX * 2.0f
       + BIB_PICK_SEP_GAP * 2.0f;
}

static float pickerX(int p) {
  float x = bibX();
  int i;
  for (i = 0; i < p; i++) x += pickerLargura(i) + BIB_PICK_GAP;
  return x;
}

// Selector: real width of the label + separator + value + 48 px of breathing room.
// The two texts share the same line; the OK hint stays only once below
// the strip, and not inside each pill.
static void desenhaPicker(int p, float f) {
  const char *rot, *val;
  float w = pickerLargura(p);
  GfxRect r = { pickerX(p), NV_BIB_PICK_Y, w, BIB_PICK_H };
  (void)pilula(r, raioPx(BIB_PICK_RAIO, r.w, r.h), f, 0);
  { int valor = f > 0.5f ? ajustes_tinta_foco() : 235;
    int rotulo = f > 0.5f ? ajustes_tinta_foco2() : 150;
    int sepCor = f > 0.5f ? ajustes_tinta_foco2() : 150;
    TxtLinha tr, tv, sep;
    float x, y;
    pickerTexto(p, &rot, &val);
    tr = txt_linha(TXT_COND_CAPTION2, rot, rotulo, rotulo, rotulo, 255);
    sep = txt_linha(TXT_COND_CAPTION2, "·", sepCor, sepCor, sepCor, 255);
    tv = txt_linha(TXT_COND_CALLOUT, val, valor, valor, valor, 255);
    x = r.x + BIB_PICK_PADX;
    y = r.y + (r.h - (float)tv.h) * 0.5f;
    txt_desenhar_alpha(tr, x, r.y + (r.h - (float)tr.h) * 0.5f, 1.0f);
    x += tr.w + BIB_PICK_SEP_GAP;
    txt_desenhar_alpha(sep, x, r.y + (r.h - (float)sep.h) * 0.5f, 1.0f);
    x += sep.w + BIB_PICK_SEP_GAP;
    txt_desenhar_alpha(tv, x, y, 1.0f); }
}

// Action bar of an open list. Three wide pills: pin, take to the
// Home and switch the media type.
static void desenhaAcoes(void) {
  static const float W[3] = { 520.0f, 520.0f, 300.0f };
  float x = bibX();
  int a;
  for (a = 0; a < 3; a++) {
    GfxRect r = { x, NV_BIB_MODO_Y, W[a], 72.0f };
    const char *rot;
    int ligada;
    int cor;
    if (a == 0)      { ligada = lst_fixada(&aberta);
                       rot = ligada ? "Fixada na Biblioteca" : "Fixar na Biblioteca"; }
    else if (a == 1) { const char *porque;
                       ligada = lst_na_home(&aberta);
                       rot = !lst_aceita_home(&aberta, &porque) ? "Adicionar à Home"
                           : ligada ? "Na Home" : "Adicionar à Home"; }
    else             { ligada = 0;
                       rot = strcasecmp(abertaMidia, "TV") ? "Filmes" : "Séries"; }
    cor = pilula(r, NV_RAIO_PILL, animPick[a], ligada);
    { TxtLinha l = txt_linha(TXT_COND_CAPTION2, rot, cor, cor, cor, 255);
      txt_desenhar_alpha(l, r.x + (r.w - l.w) * 0.5f, r.y + (r.h - l.h) * 0.5f, 1.0f); }
    x += W[a] + 24.0f;
  }
}

// The origin seal is drawn in UPPERCASE (letter-spacing 4, as on the web).
// "TRAKT" and "LOCAL" are already uppercase in any language; "Conta" is not.
//
// WHY NOT WRITE "CONTA" DIRECTLY. The key of the translation table is
// Portuguese as it is written, and "Conta" is already there (idioma_tab.h -> the
// "Account"). A literal "CONTA" would be a SECOND key for the same word,
// which someone would have to remember to translate again — and tools/varredura-i18n.py
// flags exactly that. Translate first, uppercase afterwards.
//
// The uppercasing is only a..z: today's two translations are ASCII, and an
// accented letter that does not go up stays lowercase instead of turning into another letter — which
// is what would happen by touching UTF-8 bytes one by one.
static const char *seloCaixaAlta(const char *chave) {
  static char buf[32];
  const char *s = i18n(chave);
  size_t k = 0;
  for (; s[k] && k + 1 < sizeof buf; k++)
    buf[k] = (s[k] >= 'a' && s[k] <= 'z') ? (char)(s[k] - 'a' + 'A') : s[k];
  buf[k] = 0;
  return buf;
}

// Empty state: 46/500 white and 28/400 rgb(179,179,179), centered in the usable
// width. A blank grid looks like a broken screen.
static void desenhaVazio(void) {
  const char *l1, *l2, *dica = "↑ Voltar aos filtros   ·   Voltar: menu";
  if (estado() == EST_ITENS) {
    // INSIDE A LIST the SOURCE's notice does not apply: it talks about the request
    // that brings the lists, not about the items of this one. Reusing it here said "connect your
    // Trakt account" inside a public list that needs no account
    // at all — seen in the capture, not deduced.
    dica = "↑ Voltar às ações   ·   Voltar: lista de listas";
    if (lst_itens_carregando()) { l1 = "Carregando os títulos"; l2 = "Um instante."; }
    else { l1 = "Nada nesta lista";
           l2 = "Uma lista do Trakt vem por tipo: experimente trocar entre Filmes e Séries."; }
  } else if (estado() == EST_LISTAS) {
    // THE SOURCE'S NOTICE COMES FROM THE MODULE and says what is missing (no Trakt account, no
    // Simkl link, nothing pinned). A generic sentence here would hide
    // exactly the information that solves it.
    const char *av = lst_aviso();
    if (lst_carregando()) { l1 = "Carregando listas"; l2 = "Um instante."; }
    else if (av[0])       { l1 = "Nada para mostrar aqui"; l2 = av; }
    else                  { l1 = "Nada para mostrar aqui";
                            l2 = "Escolha outra fonte no seletor acima."; }
  } else {
    // "Salvos" with the "+" pointed at Simkl and no link (issue #110): the empty
    // tab says what is missing, and not "your next session starts here".
    const char *semSimkl = modo == MODO_SALVOS && !totalModo
        ? simkl_aviso_sem_vinculo(ajustes_salvos_no_simkl()) : NULL;
    l1 = semSimkl ? semSimkl
        : totalModo ? "Nenhum título neste filtro"
        : modo == MODO_NUVEM ? "Sua coleção aparece aqui" : "Sua próxima sessão começa aqui";
    l2 = semSimkl
        ? "O + salva no Plan to Watch do Simkl, e ele ainda não está vinculado nesta TV."
        : totalModo
        ? "Em Tipo, escolha Todos. Confira também os filtros em Ajustes."
        : modo == MODO_NUVEM
          ? "Os filmes e séries da sua coleção no Trakt ficam reunidos nesta aba."
          : "Abra um filme ou série e escolha Adicionar à lista para guardar.";
  }
  { TxtLinha t1 = txt_linha(TXT_COND_TITULO2, l1, 255, 255, 255, 255);
    TxtLinha t2 = txt_linha_corta(TXT_COND_CALLOUT, l2, 150, 153, 162, 255, bibW());
    float cx = bibX() + bibW() * 0.5f;
    float y = gradeY() + 190.0f;
    gfx_icone((GfxRect){cx - 32.0f, y - 100.0f, 64.0f, 64.0f},
               "menu_library", 0.70f, 0.70f, 0.72f, 1.0f);
    txt_desenhar_alpha(t1, cx - t1.w * 0.5f, y, 0.96f);
    txt_desenhar_alpha(t2, cx - t2.w * 0.5f, y + t1.h + 18.0f, 0.85f);
    { TxtLinha d = txt_linha(TXT_COND_CAPTION2, dica, 150, 153, 162, 255);
      txt_desenhar(d, cx - d.w * 0.5f, y + t1.h + t2.h + 58.0f); } }
}

// A TITLE, in poster display. It is still what the screen has always
// drawn: the focus outline is INSIDE the poster and obeys Ajustes.
static void desenhaCartaz(const CatItem *ci, GfxRect base, float f, float a,
                          RevelaArte *rv, Uint32 agora) {
  float esc = 1.0f + NV_BIB_FOCO_ESCALA * f;
  float bw = base.w * esc, bh = base.h * esc;
  GfxRect card = { base.x - (bw - base.w) * 0.5f, base.y, bw, bh };
  // 24 px corner, as the web sheet demands — and NOT `24/NV_BIB_CARD_W`, which
  // was the old calculation. Dividing by the WIDTH over a 268x402 poster asked for
  // 0.0896 of the HEIGHT, that is 36 px: half as much again as round as measured, and
  // different from the corner of every neighboring piece. See raioPx.
  float raio = raioPx(24.0f, base.w, base.h);
  const char *arte = (ci && ci->poster[0]) ? ci->poster : NULL;
  GLuint tex = arte ? tex_obter_larg(arte, NV_BIB_CARD_W) : 0;
  // Arriving art fades in over the skeleton (revela.h), as on the home.
  float aArte = rv ? revela_arte(rv, tex != 0, agora) : 1.0f;
  if (tex) {
    if (aArte < 0.999f)
      gfx_cor(card, raio, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G,
              NV_COR_ESQUELETO_B, a);
    gfx_tex_aspect_atual = tex_aspecto(arte);
    gfx_rect(card, tex, GFX_CARD, f, 0.0f, 0.0f, raio, 0, 0, 0, a * aArte);
    gfx_tex_aspect_atual = 0.0f;
  } else {
    // VISIBLE skeleton, the same as the home's: #2C2C2C. A placeholder in the background's
    // tone reads as a broken card, not as loading. With the light passing while
    // the art may still arrive.
    if (arte && !tex_falhou(arte))
      gfx_esqueleto(card, raio, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G,
                    NV_COR_ESQUELETO_B, a);
    else if (ajustes_estilo16())
      arte_ausente_desenhar(card, raio, ci ? ci->titulo : NULL, 0, a);
    else
      gfx_cor(card, raio, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G,
              NV_COR_ESQUELETO_B, a);
  }
  // The web's focus border is 4px INSIDE the poster, and not a halo
  // outside. Art is the only place where the outline survives the 16/09 rule: a
  // poster cannot be filled. It obeys Ajustes > Foco no cartaz and comes out in the
  // highlight color, as at the other thirteen points of the app.
  if (f > 0.01f && ajustes_borda_foco()) {
    float ar, ag, ab;
    ajustes_acento(&ar, &ag, &ab);
    // Thickness in PIXELS: it was NV_BIB_POSTER_BORDA / card.w, but the ring measures
    // as a fraction of the HEIGHT, and on a 2:3 poster that gave 6 px and not 4.
    gfx_anel(card, raio, NV_BIB_POSTER_BORDA, ar, ag, ab, f * a);
  }
  if (ci) {
    TxtLinha tl = txt_linha_corta(TXT_COND_CALLOUT, ci->titulo, 255, 255, 255, 255,
                                  base.w);
    txt_desenhar_alpha(tl, base.x, base.y + base.h + NV_BIB_TIT_GAP, a * 0.98f);
  }
}

// THE META LINE, assembled from FIELDS and not by gluing `meta` with `genero`.
//
// THE DEFECT, seen in the owner's capture: two lines said "2025 · Movie ·
// Action · Crime · Thriller · Drama" and the next three said only "Movie". It is not
// a reading bug — it is ABSENCE of data, and the cause is in trakt.c: an item that
// arrives through the watchlist gets `genero` = "Filme"/"Programa de TV" and NO
// `meta`, because trakt_lista does not query Cinemeta item by item (decision
// documented there: one query per item cost ~0.3 s and limited the list to
// ten). Whoever was enriched by discovery has the six fields; whoever was not
// has one.
//
// Gluing the two strings propagated that whole difference to the screen. Assembling
// from fields, the line has a STABLE SHAPE:
//   - the TYPE is derived (ehSerie), so it ALWAYS exists — the minimum is "Filme";
//   - the year comes from `meta` when there is one;
//   - genres go in at MOST TWO, and the segment that only repeats the type
//     ("Movie", "Programa de TV") is discarded.
// The maximum becomes "2025 · Filme · Ação · Crime" and the minimum "Filme": the line varies
// in length, not in nature, and none of them looks broken.
static int ehPalavraDeTipo(const char *seg) {
  static const char *T[] = { "Filme", "Movie", "Série", "Serie", "Series",
                             "Programa de TV", "TV Show", "Show" };
  size_t i;
  for (i = 0; i < sizeof T / sizeof T[0]; i++)
    if (!strcasecmp(seg, T[i])) return 1;
  return 0;
}

// The metadata separators are the UTF-8 middle dot. Do not use strtok: it
// treats the two bytes of "·" as separate delimiters and can cut an
// accented character in the middle.
static int proximoMeta(const char **cursor, char *dst, size_t n) {
  const char *p = *cursor, *sep, *fim;
  size_t m = 0;
  if (!p || !*p || !n) return 0;
  sep = p;
  while (*sep && !((unsigned char)sep[0] == 0xC2 &&
                   (unsigned char)sep[1] == 0xB7)) sep++;
  // The cursor advances from the SEPARATOR, not from the trimmed end: trimming the space
  // before the "·" moved `fim` back one byte, and `fim + 2` landed on the B7 — every segment
  // after the first came out with a loose continuation byte in front, which the
  // font draws as tofu. Seen in the capture ("▯ Drama").
  fim = sep;
  while (p < fim && *p == ' ') p++;
  while (fim > p && fim[-1] == ' ') fim--;
  while (p < fim && m + 1 < n) dst[m++] = *p++;
  dst[m] = 0;
  *cursor = *sep ? sep + 2 : sep;
  return dst[0] != 0;
}

static int ehAnoMeta(const char *s) {
  int i;
  if (!s || strlen(s) != 4) return 0;
  for (i = 0; i < 4; i++) if (s[i] < '0' || s[i] > '9') return 0;
  return s[0] == '1' || s[0] == '2';
}

static int ehTemporadasMeta(const char *s) {
  return s && (strstr(s, "season") || strstr(s, "temporada"));
}

static int numeroMeta(const char *s) {
  const char *p;
  if (!s) return 0;
  for (p = s; *p; p++)
    if (*p >= '0' && *p <= '9') return atoi(p);
  return 0;
}

static void acrescentarMeta(char *dst, size_t n, size_t *k, const char *s) {
  int escreveu;
  if (!s || !s[0] || !n || *k >= n - 1) return;
  if (*k) {
    escreveu = snprintf(dst + *k, n - *k, "   ·   ");
    *k += (size_t)(escreveu > 0 ? escreveu : 0);
    if (*k >= n - 1) { *k = n - 1; dst[*k] = 0; return; }
  }
  escreveu = snprintf(dst + *k, n - *k, "%s", s);
  *k += (size_t)(escreveu > 0 ? escreveu : 0);
  if (*k >= n) *k = n - 1;
  dst[*k] = 0;
}

static void linhaMeta(const CatItem *ci, char *dst, size_t n) {
  char ano[8] = "", complemento[96] = "", item[96], temporadas[64];
  int nGen = 0, nTemporadas = 0;
  size_t k = 0;
  const char *p, *g;
  if (!n) return;
  dst[0] = 0;
  if (!ci) return;
  // First reads what the catalog already brought: year, seasons and a real duration
  // when it exists. The field is optional; do not invent "1 h" when we only have
  // progresso or restanteMin.
  for (p = ci->meta; proximoMeta(&p, item, sizeof item); ) {
    if (ehAnoMeta(item)) snprintf(ano, sizeof ano, "%s", item);
    else if (ehTemporadasMeta(item) && !nTemporadas) nTemporadas = numeroMeta(item);
    else if (!ehPalavraDeTipo(item) && !complemento[0])
      snprintf(complemento, sizeof complemento, "%s", item);
  }
  if (!nTemporadas && ci->nTemporadas > 0) nTemporadas = ci->nTemporadas;

  acrescentarMeta(dst, n, &k, i18n(ehSerie(ci) ? "Série" : "Filme"));
  if (ano[0]) acrescentarMeta(dst, n, &k, ano);
  if (nTemporadas > 0) {
    snprintf(temporadas, sizeof temporadas, i18n(nTemporadas == 1
                                                  ? "%d temporada"
                                                  : "%d temporadas"),
             nTemporadas);
    acrescentarMeta(dst, n, &k, temporadas);
  } else if (complemento[0]) acrescentarMeta(dst, n, &k, complemento);

  // Genres come after the technical part, at most two so the line
  // stays scannable. Trakt's first segment usually repeats the type.
  g = ci->genero;
  while (proximoMeta(&g, item, sizeof item) && nGen < 2) {
    if (!ehPalavraDeTipo(item)) {
      acrescentarMeta(dst, n, &k, i18n(item));
      nGen++;
    }
  }
  // RestanteMin only goes in with the right label. Progress without remaining becomes a
  // percentage, never an invented duration.
  if (ci->restanteMin > 0 && ci->progresso > 0 && ci->progresso < 100) {
    snprintf(item, sizeof item, i18n("%d min restantes"), ci->restanteMin);
    acrescentarMeta(dst, n, &k, item);
  } else if (ci->progresso > 0 && ci->progresso < 100) {
    snprintf(item, sizeof item, i18n("%d%% assistido"), ci->progresso);
    acrescentarMeta(dst, n, &k, item);
  }
}

// The IMDb seal is the same helper used on the other screens. Without a rating, the column
// does not get a decorative dash: the focused row receives only a chevron, which
// answers visually to OK to open; at rest the space stays clean.
static float larguraNota(const CatItem *ci) {
  return ci && imdbep_nota_item(ci) > 0 ? badge_imdb_largura(imdbep_nota_item(ci)) : BIB_CHEV_W;
}

static void desenhaNota(const CatItem *ci, float xDir, float yCentro,
                        int tinta, float f, float a) {
  if (ci && imdbep_nota_item(ci) > 0) {
    float w = badge_imdb_largura(imdbep_nota_item(ci));
    badge_imdb(xDir - w, yCentro - BADGE_H * 0.5f, imdbep_nota_item(ci),
               f > 0.5f, a);
    return;
  }
  if (f > 0.5f) {
    int c = ajustes_tinta_foco2();
    TxtLinha t = txt_linha(TXT_COND_HEADLINE, "›", c, c, c, 255);
    txt_desenhar_alpha(t, xDir - t.w, yCentro - t.h * 0.5f, a);
  } else {
    (void)tinta;
  }
}

// A TITLE, in list display. Whole row filled, thumbnail on the
// left, text in the middle and the RATING COLUMN anchored on the right.
//
// WHAT WENT IN ON THE RIGHT, and what was refused. The owner asked for "more information
// in the right corner, the ratings are missing". Everything that went in was already in hand, at
// ZERO network cost — no new field, no query:
//
//   RATING (ci->nota)    went in. It is the explicit request and is the only number that
//                        answers "is it worth it?" without opening the title.
//   PROGRESS             went in, as a bar, and ONLY when there is progress. In a
//   (ci->progresso)      library the second question is "where did I stop?".
//
//   DURATION             refused: the CatItem has no total duration, only
//                        `restanteMin`, which is "how much is left" and only exists for
//                        whoever is in progress. Showing "remaining" as if it were
//                        duration would be data with the label swapped.
//   WATCHED (check)      refused: there is no per-item "watched" mark in the
//                        CatItem — only progress. A check derived from
//                        progresso >= 100 is inference, not data.
//   SEASONS              refused: it already lives in `meta`, and goes into the meta line
//                        when the field exists. The same thing twice.
//   AGE RATING           REFUSED AND IT IS THE MOST IMPORTANT CASE: trakt.c writes
//                        `classificacao = "14"` FIXED on every list item. It is a
//                        constant disguised as data, the defect that
//                        PRODUCT.md forbids and that descoberta.c already fixed on
//                        its side. It does not go to the screen.
//   SOURCE ADDON         refused: it does not travel with the item, and it is provenance of the
//                        CATALOG, not of the title. Repeated on every row it becomes
//                        noise, for the same reason that took the wordmark off the
//                        cards.
//
// WHY THE RATING RESERVES A COLUMN AND THE PROGRESS DOES NOT: the rating is to be READ IN
// A COLUMN, going down the list — it has a fixed position and a dash where it is missing. The
// progress is a state of few items; reserving 132 px on every row to
// show nothing on most of them would be the emptiness this fix came to remove.
//
// MEMORY: the thumbnail requests tex_obter_larg(96), not tex_obter — the
// decoding ceiling comes from the drawn width, and only the VISIBLE row gets here.
static void desenhaLinhaTitulo(const CatItem *ci, float y, float f, float a) {
  GfxRect r = { bibX(), y, bibW(), BIB_LIN_H };
  int cor = superficieLinha(r, raioPx(18.0f, r.w, r.h), f, a);
  int sr, sg, sb;
  float yc = y + BIB_LIN_H * 0.5f;
  float xNotaDir = r.x + bibW() - BIB_COL_DIR;
  float xNotaIni = xNotaDir - larguraNota(ci);
  float xProgDir = xNotaIni - BIB_COL_PROG_GAP;
  GfxRect mini = { r.x + BIB_LIN_PAD, y + (BIB_LIN_H - BIB_LIN_MINI_H) * 0.5f,
                   BIB_LIN_MINI_W, BIB_LIN_MINI_H };
  const char *arte = (ci && ci->poster[0]) ? ci->poster : NULL;
  GLuint tex = arte ? tex_obter_larg(arte, BIB_LIN_MINI_W) : 0;
  float raioMini = raioPx(8.0f, mini.w, mini.h);
  tintaSecundaria(cor, &sr, &sg, &sb);
  if (tex) {
    gfx_tex_aspect_atual = tex_aspecto(arte);
    gfx_rect(mini, tex, GFX_CARD, 0.0f, 0.0f, 0.0f, raioMini, 0, 0, 0, a);
    gfx_tex_aspect_atual = 0.0f;
  } else gfx_cor(mini, raioMini, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G,
                 NV_COR_ESQUELETO_B, a);
  if (!ci) return;

  // RESUME BAR.
  //
  // THE TRACK CONTRASTS WITH THE ROW, NOT WITH THE PAGE — it is the fix the
  // capture forced. I had put the #202124 that DESIGN.md calls "trough", but
  // that value was measured against the PAGE background (#0D0D0D); over the
  // resting row (#222) it is DARKER than the surface, vanishes, and the bar
  // becomes a white stump floating. The document states the right rule ("the bed
  // must be visibly lighter than the panel"), and the rule is only met by
  // deriving the track from the surface it sits on.
  //
  // 100% DRAWS NOTHING: a finished title is not "in progress", and a full
  // bar would be read as progress stalled at the end.
  if (ci->progresso > 0 && ci->progresso < 100) {
    GfxRect calha = { xProgDir - BIB_COL_PROG_W, yc - BIB_COL_PROG_H * 0.5f,
                      BIB_COL_PROG_W, BIB_COL_PROG_H };
    GfxRect ativo = calha;
    float raioB = raioPx(BIB_COL_PROG_H * 0.5f, calha.w, calha.h);
    float c = (float)cor / 255.0f;
    float t = (cor > 128) ? 0.26f : 0.62f;   // linha escura: trilho mais claro
    ativo.w = calha.w * (float)ci->progresso / 100.0f;
    if (ativo.w < BIB_COL_PROG_H) ativo.w = BIB_COL_PROG_H;
    gfx_cor(calha, raioB, t, t, t * 1.04f, a * 0.9f);
    gfx_cor(ativo, raioPx(BIB_COL_PROG_H * 0.5f, ativo.w, ativo.h), c, c, c, a);
  }

  desenhaNota(ci, xNotaDir, yc, cor, f, a);

  { float tx = mini.x + mini.w + BIB_LIN_TX_GAP;
    float larg = xProgDir - BIB_COL_PROG_W - 28.0f - tx;
    char sub[220];
    TxtLinha t, sl, ss = { 0, 0, 0 };
    linhaMeta(ci, sub, sizeof sub);
    if (larg < 80.0f) larg = 80.0f;
    t = txt_linha_corta(TXT_COND_HEADLINE, ci->titulo, cor, cor, cor, 255, larg);
    sl = txt_linha_corta(TXT_COND_CAPTION2, sub, sr, sg, sb, 255, larg);
    if (f > 0.5f && ci->sinopse[0])
      ss = txt_linha_corta(TXT_COND_CAPTION, ci->sinopse, sr, sg, sb, 255, larg);
    { float hBloco = (float)t.h + 7.0f + (float)sl.h;
      if (ss.h) hBloco += 6.0f + (float)ss.h;
      // The block is centered on the row: the synopsis only appears when the row
      // is really in focus, without stealing height from the resting rows.
      float ty = yc - hBloco * 0.5f;
      txt_desenhar_alpha(t, tx, ty, a);
      txt_desenhar_alpha(sl, tx, ty + (float)t.h + 7.0f, a * 0.95f);
      if (ss.h)
        txt_desenhar_alpha(ss, tx, ty + (float)t.h + 7.0f + (float)sl.h + 6.0f,
                           a * 0.90f); } }
}

static const char *rotuloFonte(int f) {
  return f == LST_TRAKT ? "TRAKT" : f == LST_SIMKL ? "SIMKL" : "NUVIO";
}

// THE SOURCE MARK ONLY APPEARS WHEN IT INFORMS SOMETHING.
//
// It was on EVERY card of the grid, always the same. A mark repeated on
// each piece of a homogeneous grid identifies nothing — it is wallpaper — and
// the "Fonte" selector right above already says where that grid came from. What remains is the only
// case where it answers a question: the FIXADAS tab, which mixes lists from
// Trakt, Simkl and Nuvio in the same grid. Only there does the card need to say
// where it is from.
//
// The rule is "is the grid mixed?", and not "is the source Trakt?": if tomorrow another tab
// mixes origins, it gets the mark by itself.
static int gradeMista(void) {
  return !temAberta && modo == MODO_LISTAS && fonte == FONTE_FIXADAS;
}

// Support line of a list card: who made it and how many items it has. The
// count ONLY APPEARS when the source informs it (-1 = does not inform) — writing
// "0 títulos" where the data does not exist is inventing data.
static void subtituloLista(const LstLista *l, char *dst, size_t n) {
  char qt[48] = "";
  if (l->itens >= 0)
    snprintf(qt, sizeof qt, "%d %s", l->itens,
             i18n(l->itens == 1 ? "título" : "títulos"));
  if (l->autor[0] && qt[0]) snprintf(dst, n, "%s   ·   %s", l->autor, qt);
  else if (l->autor[0])     snprintf(dst, n, "%s", l->autor);
  else                      snprintf(dst, n, "%s", qt);
}

// The source mark, drawn in the corner of the card/row when the grid is mixed.
// Returns the width occupied (0 when there is no mark to draw).
static float seloFonte(const LstLista *l, float x, float y, float h,
                       int tinta, float a) {
  int sr, sg, sb;
  if (!gradeMista()) return 0.0f;
  if (l->fonte == LST_TRAKT) {
    float w = marcaTrakt(x, y, h, tinta, a * 0.95f);
    if (w > 0.0f) return w;
  }
  tintaSecundaria(tinta, &sr, &sg, &sb);
  { TxtLinha t = txt_linha(TXT_COND_CAPTION2, rotuloFonte(l->fonte), sr, sg, sb, 255);
    txt_desenhar_alpha(t, x, y + (h - (float)t.h) * 0.5f, a * 0.95f);
    return (float)t.w; }
}

// LIST CARD. See the note on the measures at the top for what left and why.
// What remains answers the only question the grid asks — "is it this one?": the NAME,
// in up to two lines, and the size of the list with the owner.
static void desenhaCartaoLista(const LstLista *l, GfxRect r, float f, float a) {
  int cor = pilula(r, raioPx(20.0f, r.w, r.h), f, 0);
  int sr, sg, sb;
  char sub[220];
  float larg = r.w - BIB_LC_PAD * 2.0f;
  float y = r.y + BIB_LC_PAD;
  if (!l) return;
  tintaSecundaria(cor, &sr, &sg, &sb);
  subtituloLista(l, sub, sizeof sub);
  { float wMarca = seloFonte(l, r.x + BIB_LC_PAD, y, 22.0f, cor, a);
    if (wMarca > 0.0f) y += 28.0f; }
  // TITLE IN UP TO TWO LINES. With four cards of 414 the name already came out cut
  // ("Harry Potter…"), and narrowing to five would make it worse — so the
  // density was only possible AFTER the title could wrap. `txt_bloco`
  // returns the height used, so a one-line name leaves no hole: the
  // support rises with it.
  y += txt_bloco(TXT_COND_CALLOUT, l->titulo, cor, cor, cor,
                 r.x + BIB_LC_PAD, y, larg, BIB_LC_ENTRE, a, 2);
  // FIXADA is a WORD to be read, so it comes out in TXT_COND_CAPTION2 and not in the
  // 15 px TXT_COND_MINI — DESIGN.md is explicit: that size is for SEALS, not
  // for text, and the reading floor of this codebase is 21/22 px.
  { TxtLinha s2 = txt_linha_corta(TXT_COND_CAPTION2, sub, sr, sg, sb, 255, larg);
    float yBase = r.y + r.h - BIB_LC_PAD - (float)s2.h;
    if (yBase < y + 4.0f) yBase = y + 4.0f;
    txt_desenhar_alpha(s2, r.x + BIB_LC_PAD, yBase, a * 0.95f);
    if (lst_fixada(l)) {
      TxtLinha fx = txt_linha(TXT_COND_CAPTION2, i18n("FIXADA"), cor, cor, cor, 255);
      txt_desenhar_alpha(fx, r.x + r.w - BIB_LC_PAD - (float)fx.w, yBase, a * 0.95f);
    } }
}

static void desenhaLinhaLista(const LstLista *l, float y, float f, float a) {
  GfxRect r = { bibX(), y, bibW(), BIB_LL_H };
  int cor = superficieLinha(r, raioPx(14.0f, r.w, r.h), f, a);
  int sr, sg, sb;
  char sub[220];
  float tx = r.x + 24.0f;
  if (!l) return;
  tintaSecundaria(cor, &sr, &sg, &sb);
  subtituloLista(l, sub, sizeof sub);
  { float w = seloFonte(l, tx, y + (BIB_LL_H - 26.0f) * 0.5f, 26.0f, cor, a);
    if (w > 0.0f) tx += w + 26.0f; }
  { TxtLinha s2 = txt_linha_corta(TXT_COND_CAPTION2, sub, sr, sg, sb, 255, 340.0f);
    float xDir = r.x + bibW() - 24.0f;
    TxtLinha t = txt_linha_corta(TXT_COND_CALLOUT, l->titulo, cor, cor, cor, 255,
                                 xDir - (float)s2.w - 60.0f - tx);
    txt_desenhar_alpha(t, tx, y + (BIB_LL_H - (float)t.h) * 0.5f, a);
    txt_desenhar_alpha(s2, xDir - (float)s2.w,
                       y + (BIB_LL_H - (float)s2.h) * 0.5f, a * 0.95f);
    if (lst_fixada(l)) {
      TxtLinha fx = txt_linha(TXT_COND_CAPTION2, i18n("FIXADA"), cor, cor, cor, 255);
      txt_desenhar_alpha(fx, xDir - (float)s2.w - (float)fx.w - 32.0f,
                         y + (BIB_LL_H - (float)fx.h) * 0.5f, a * 0.95f);
    } }
}

// Screen header. With an open list it becomes a path back ("Listas ›
// name"), and no longer the screen's title: whoever is three levels deep needs to see
// where they are, not the name of the app.
static void desenhaCabecalho(void) {
  char caminho[260];
  const char *tit = "Biblioteca";
  if (temAberta) {
    snprintf(caminho, sizeof caminho, "%s  ›  %s", i18n("Listas"), aberta.titulo);
    tit = caminho;
  }
  { TxtLinha t = txt_linha_corta(TXT_COND_TITULO2, tit,
                                 255, 255, 255, 255, bibW() - 320.0f);
    txt_desenhar(t, bibX(), NV_BIB_Y); }

  // Origin seal, aligned to the right of the usable area. Spaced on purpose: on the
  // web it has letter-spacing 4 and reads as a label, not as a word.
  //
  // THE SEAL SAYS THE TRUE ORIGIN. It was hardcoded to "NUVIO", which is the name of the
  // app and not the source of the data. Without Trakt credentials the library is local,
  // and the seal says so. With an account AND Trakt at the same time, "Salvos" is a MIX
  // of the two lists and no single label is complete: the account stays in front,
  // which is the one that answers the question the seal exists to answer — "does this
  // follow my other devices?".
  { const char *f =
        temAberta ? rotuloFonte(aberta.fonte)
      : modo == MODO_LISTAS ? (fonte == FONTE_NUVIO ? "NUVIO"
                             : fonte == FONTE_SIMKL ? "SIMKL"
                             : fonte == FONTE_FIXADAS ? "LOCAL"
                             : "TRAKT")
      : modo == MODO_NUVEM ? (trakt_ativo() ? "TRAKT" : "LOCAL")
      : (contalib_tem_conta() ? seloCaixaAlta("Conta")
                              : ajustes_salvos_no_simkl() && simkl_ativo() ? "SIMKL"
                              : trakt_ativo() ? "TRAKT" : "LOCAL");
    // TRAKT COMES OUT AS A LOGO, not as a word. The other origins stay spaced
    // text because there is no wordmark of theirs in the package — "SIMKL" and "NUVIO"
    // written out are what exists, and inventing a drawing would be worse.
    //
    // 38 px OF BOX, and not the ~19 of the text seal. The number came from looking at the
    // enlarged capture: the file has ascender and descender slack, so the
    // 30 box I tried first left the letters with ~17 px of visible height
    // — less than the "LOCAL" it replaces. With 38 the letters
    // come out at ~22 px, with the same presence as the old text, and the ~100 px of
    // width still fit comfortably in the right margin.
    //
    // White, which is the color of the FILE itself, over the page's dark background.
    if (!strcmp(f, "TRAKT")) {
      float w = marcaTraktLargura(38.0f);
      if (w > 0.0f) {
        marcaTrakt(NV_BIB_DIR - w, NV_BIB_Y + 4.0f, 38.0f, 255, 0.92f);
        return;
      }
    }
    { float w = txt_tracking(TXT_COND_CALLOUT, f, 128, 128, 128, -1.0f, 0.0f, 0.0f, 4.0f);
      txt_tracking(TXT_COND_CALLOUT, f, 128, 128, 128,
                   NV_BIB_DIR - w, NV_BIB_Y + 10.0f, 0.9f, 4.0f); } }
}

// Summary on the right of the modes bar, and the message of the last action when there is one.
static void desenhaResumo(void) {
  char resumo[220];
  const char *txt = resumo;
  if (recadoAte > 0.0f && recado[0]) txt = recado;
  else if (temAberta) {
    snprintf(resumo, sizeof resumo, "%d %s   ·   %s", nCelulas,
             i18n(nCelulas == 1 ? "título" : "títulos"),
             i18n(lst_itens_carregando() ? "Carregando" : "Voltar: lista de listas"));
  } else if (modo == MODO_LISTAS) {
    snprintf(resumo, sizeof resumo, "%d %s", nCelulas,
             i18n(nCelulas == 1 ? "lista" : "listas"));
  } else {
    // THE PARTS go through i18n, and not the finished sentence: the table key is the
    // WHOLE Portuguese of a string, and "0 títulos   ·   Sua lista para
    // assistir" will never exist as a key. This was the defect seen in the
    // library with the interface in English (issue #3).
    snprintf(resumo, sizeof resumo, "%d %s   ·   %s", nFiltro,
             i18n(nFiltro == 1 ? "título" : "títulos"),
             i18n(modo == MODO_SALVOS ? "Sua lista para assistir"
                                      : "Sua coleção no Trakt"));
  }
  // THE GRID CEILING IS NEVER SILENT. With the list display (one column) the
  // grid stops at BIB_MAX_LINHAS titles; the counter above still says
  // how many exist, and this part says where the rest is.
  if (txt == resumo && nCelulas > BIB_MAX_LINHAS * colunas()) {
    size_t k = strlen(resumo);
    snprintf(resumo + k, sizeof resumo - k, "   ·   %s",
             i18n("o resto na exibição em grade"));
  }
  // THE OK HINT, ONLY ONCE. It was repeated inside the three selector boxes;
  // now it goes in front of the summary, and ONLY while focus is on the selector
  // strip — which is when it answers something. A line of its own below the
  // strip (tried first) landed on top of the grid's top.
  if (!temAberta && foco.fileira == BIB_FIL_PICK && txt == resumo) {
    char comDica[260];
    snprintf(comDica, sizeof comDica, "%s   ·   %s",
             i18n(modo == MODO_LISTAS && pickSel == 2 ? "OK: digitar" : "OK: alterar"),
             resumo);
    snprintf(resumo, sizeof resumo, "%s", comDica);
  }
  { float linhaY = temAberta ? NV_BIB_MODO_Y : NV_BIB_PICK_Y;
    float linhaH = temAberta ? 72.0f : BIB_PICK_H;
    // The summary shares the strip with the selectors (or the actions): with the fixed rail
    // they moved 144 to the right and the previous 760 fell on top of the
    // last one. The ceiling is now what remains up to the edge, with a 40 gap.
    float fim = temAberta ? bibX() + 520.0f + 520.0f + 300.0f + 2.0f * 24.0f
                          : pickerX(2) + pickerLargura(2);
    float teto = NV_BIB_DIR - fim - 40.0f;
    TxtLinha info = txt_linha_corta(TXT_COND_CAPTION2, txt, 150, 153, 162, 255,
                                    teto < 760.0f ? (teto > 0.0f ? teto : 0.0f) : 760.0f);
    txt_desenhar(info, NV_BIB_DIR - info.w,
                 linhaY + (linhaH - info.h) * 0.5f); }
}

void biblioteca_desenhar(Uint32 agora) {
  int linhas, r, c, nc = colunas();
  float passoC, passoL, gy;
  // Same adjustment, same discipline as the home: the light rim of GFX_CARD is
  // turned on here and RETURNED at the end, because the variable is global and the other
  // screens draw cards too.
  gfx_borda_foco_atual = ajustes_borda_foco() ? 1.0f : 0.0f;
  (void)agora;
  // The screen was already cleared with the background color by glClearColor/glClear in main.c
  // before app_desenhar. Painting over it was a full-screen layer thrown
  // away per frame — and the dominant cost on this GPU is fill rate (gfx.c records
  // that TWO full-screen layers dropped the Mali-G71 to ~40fps).

  desenhaCabecalho();
  if (temAberta) desenhaAcoes();
  else {
    for (int a = 0; a < BIB_N_MODOS; a++) desenhaModo(a, animModo[a]);
    for (int p = 0; p < 3; p++)           desenhaPicker(p, animPick[p]);
  }
  desenhaResumo();

  if (nCelulas == 0) {
    desenhaVazio();
    if (teclado_aberto()) teclado_desenhar(agora);
    gfx_borda_foco_atual = 1.0f;
    return;
  }

  linhas = nLinhas();
  if (linhas > BIB_MAX_LINHAS) linhas = BIB_MAX_LINHAS;
  passoC = passoColuna(); passoL = passoLinha(); gy = gradeY();

  // Two passes: the focused item scales 2% and needs to be drawn LAST,
  // otherwise the neighbor on the right cuts its border.
  for (int passe = 0; passe < 2; passe++)
    for (r = 0; r < linhas; r++) {
      float topo = gy + r * passoL - scrollY;
      float a;
      if (topo > NV_TELA_H || topo + alturaLinha() < -80.0f) continue;
      // What goes up under the header fades before crossing it: without the
      // fade, poster and selector read as one over the other.
      //
      // THE THRESHOLD IS `gy - BIB_FADE`, and this matters: with any other value the
      // FIRST row is born already faded with the screen still at the top. That is
      // exactly what the capture showed — the CODA row gray while the ones
      // below were white, with no scrolling happening.
      a = anim_clamp((topo - (gy - BIB_FADE)) / BIB_FADE, 0.0f, 1.0f);
      if (a <= 0.005f) continue;

      for (c = 0; c < nc; c++) {
        int i = r * nc + c;
        float f;
        if (i >= nCelulas) break;
        f = (c < NV_BIB_COLUNAS) ? animFoco[r][c] : 0.0f;
        if ((passe == 0) == (f > 0.01f)) continue;

        if (estado() == EST_LISTAS) {
          const LstLista *l = lst_lista(i);
          if (exibicao == VIS_LISTA) desenhaLinhaLista(l, topo, f, a);
          else desenhaCartaoLista(l, (GfxRect){ bibX() + c * passoC, topo,
                                                larguraCartaoLista(), BIB_LC_H }, f, a);
          continue;
        }
        { CatItem tmp;
          const CatItem *ci;
          if (estado() == EST_ITENS) ci = lst_item(i, &tmp) ? &tmp : NULL;
          else                       ci = itemFiltro(filtro[i], &tmp);
          if (exibicao == VIS_LISTA) desenhaLinhaTitulo(ci, topo, f, a);
          else desenhaCartaz(ci, (GfxRect){ bibX() + c * passoC, topo,
                                            NV_BIB_CARD_W, NV_BIB_POSTER_H }, f, a,
                             (r < BIB_MAX_LINHAS && c < NV_BIB_COLUNAS)
                               ? &revArte[r][c] : NULL, agora); }
      }
    }
  if (teclado_aberto()) teclado_desenhar(agora);
  gfx_borda_foco_atual = 1.0f;
}
