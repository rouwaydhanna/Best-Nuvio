// Native home compatible with the modern Nuvio 1.0.1 legacy interface:
// hero at the top, top navigation and horizontal rows of posters. The native
// infrastructure takes care of async cache, focus and transitions.
#include "home.h"
#include "corviva.h"
// NV_LEVE (tools/tizen.sh --leve): diagnostic build without the focused
// poster's animation, one of the suspects for the freeze in #72.
#ifdef NV_LEVE
#  define NV_SEM_GIF 1
#else
#  define NV_SEM_GIF 0
#endif
#include "trakt.h"
#include "simkl.h"
#include "idioma.h"
#include "catordem.h"
#include "homeestado.h"
#include "cachearte.h"
#include "fileiras.h"
#include "continuar.h"
#include "vertudo.h"
#include "ctxmenu.h"
#include "marco.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "focus.h"
#include "anim.h"
#include "revela.h"
#include "layout.h"
#include "ajustes.h"
#include "cwordem.h"
#include "catalogo.h"
#include "artehero.h"
#include "colecoes.h"
#include "addons.h"   /* addons_nome_por_id: the addon of a collection group */
#include "gif.h"
#include "gifcolecao.h"
#include "badges.h"
#include "extras.h"
#include "diretor.h"
#include "descoberta.h"
#include "homelocal.h"
#include "dados.h"
#include "tendencia.h"
#include <strings.h>
// Declared by hand instead of including detail.h: that header includes THIS
// one (because of HomeItem), and the cycle only doesn't blow up thanks to the
// include guards. A one-line function isn't worth tying the two files together.
float detail_progresso(void);
int detail_aberto(void);
int player_aberto(void);
#include <stdio.h>
#include <string.h>
#include <dirent.h>
#include <stdlib.h>
#include <math.h>
#include <ctype.h>
#include <time.h>
#include "trailer.h"
#include "trailerimdb.h"
#include "trailerapple.h"
#include "trailerfonte.h"
#include "ponteiro.h"

#define MAX_ARTE   64
// 16, the web's ceiling for THIS runtime: HOME_MAX_ROWS_LEGACY_TV in
// js/ui/screens/home/homeConstants.js, which is the branch chosen by
// isLegacyTvRuntime(). The HOME_MAX_ROWS_DEFAULT of 40 is for the desktop
// browser.
#define MAX_FIL    32
// 13 and not 12: it is 12 POSTERS plus the "Ver tudo" card column, which takes
// the position after the last artwork. With 12 here, animFoco[r][12] wrote
// outside the array — the card never lit up when receiving focus and the
// neighbor's memory was silently corrupted.
#define MAX_CARDS 33
// The editorial strip needs a third alternative so it doesn't visually end
// after only two cards. When the catalog that became the highlight delivers
// fewer than that, we fill in with titles already published in the next
// catalog — without inventing items, art or metadata.
#define DESTAQUE_OPCOES 3

typedef struct {
  char titulo[96];
  TipoFileira tipo;
  int n;
  // First item of THIS row in the catalog. Before, the drawing did `r * 8 + c`,
  // i.e. each row was a fixed window of 8 in the flat array — which only
  // worked because there were four rows, hard-coded. With the rows coming from
  // the addons' catalogs each one has its own size.
  int ini;
  // The "Ver tudo" card takes column `n` (the one after the last artwork). Kept
  // per row because only those that came from an addon catalog have it.
  int verTudo;
  char base[600], catId[96];
  // "movie" | "series" of the CATALOG. The `tipo` above is the card's shape
  // (portrait/landscape), which is a different thing — one can't be deduced
  // from the other.
  char catTipo[8];
  // Key of this row's catalog. It exists so focus survives a republication:
  // discovery now publishes with each row that arrives from the network, and
  // finding it again by INDEX doesn't work — a new row may come in the middle,
  // because the order comes from art/fileiras.txt.
  char chave[192];
  int folders[MAX_CARDS];
  int stackN;
  // Normally a row's items are contiguous in `cat[]` and `ini` is enough.
  // The highlight strip may gain an alternative from another catalog when the
  // original source has only two items; in that case we store the real
  // indices, preserving the title's identity, art and navigation.
  int itens[MAX_CARDS];
  int usaItens;
  // Format of a collection's covers: 0 no art yet, 1 portrait,
  // 2 square, 3 landscape 4:3, 4 landscape 16:9. The collection may contain
  // photos of people or wide banners; the format can't be fixed for all rows.
  int formatoColecao;
  // SIZE factor of this row, chosen in Settings (fileiras.c). It lives in the
  // Fileira and not in a lookup by key inside the drawing: larguraDe/alturaDe
  // are called several times per row per FRAME, and each lookup by key costs a
  // mutex and a scan of 64 strings. 0 = never filled in, read as 1.0 — which
  // is the case of the fallback table below and of rows built with
  // `Fileira v={0}`.
  float escala;
} Fileira;

static int fileiraItemIndice(const Fileira *f, int coluna) {
  if (!f || coluna < 0 || coluna >= f->n) return -1;
  return f->usaItens ? f->itens[coluna] : f->ini + coluna;
}

static char bd[MAX_ARTE][512];    int nBd = 0;    // backdrops 16:9
static char pst[MAX_ARTE][512];   int nPst = 0;   // posters 2:3

// FALLBACK, and only that: it is what the home shows while the network hasn't
// answered, or when it answered none. The real rows come from cat_fileira(),
// built in descoberta.c from the catalogs that the addons declare.
// NO "Continuar assistindo" (Continue watching) HERE, and the absence is the fix.
//
// This table is the fallback shown while the network hasn't answered, and it
// points to the first positions of the PACKAGE's catalog. Calling those
// positions "Continuar assistindo" told the user those were THEIR half-watched
// TITLES — when they are the forty demo titles of whoever packaged the app. On
// first launch, before the account answered, the home opened with a
// stranger's "continue watching". That is issue #19.
//
// The other three stay: "Popular" and "Em alta" are a showcase and don't claim
// to belong to anyone. The continue row is only born from real progress —
// progresso.c, the account or Trakt — in montarContinuar (descoberta.c).
static Fileira fileiras[MAX_FIL] = {
  { "Popular - Filme",      FILEIRA_NORMAL,   8, 0  },
  { "Popular - S\xc3\xa9rie", FILEIRA_NORMAL, 8, 8  },
  { "Em alta",              FILEIRA_NORMAL,   8, 16 },
};
static int nFileiras = 3;
static int retomarIndice = -1;
static char retomarId[64];
static unsigned retomarRev, retomarAplicada;
static int pedidoSocial;
static int pedidoPessoaSocial;
static CatItem pessoaSocial;
int home_pediu_pessoa_social(CatItem *saida) {
  if (!pedidoPessoaSocial) return 0;
  pedidoPessoaSocial=0; if(saida)*saida=pessoaSocial; return 1;
}
int home_pediu_social(void) { int v=pedidoSocial;pedidoSocial=0;return v; }

// Request to open the CHANNEL GUIDE: the "Ver tudo" of a channel row doesn't
// lead to the poster grid — it leads to the guide, and OK on a channel card
// opens the guide already focused on it. `guiaId` stores the id for
// guia_focar_id.
static int pedidoGuia;
static char guiaId[80];
static int fileiraEhCanal(const Fileira *f) {
  return f && (!strcmp(f->catTipo, "channel") || !strcmp(f->catTipo, "tv"));
}
int home_pediu_guia(char *id, int tam) {
  if (!pedidoGuia) return 0;
  pedidoGuia = 0;
  if (id && tam > 0) { snprintf(id, (size_t)tam, "%s", guiaId); guiaId[0] = 0; }
  return 1;
}

// Classifies only the catalog's public names. Never inspects the URL (which
// may contain tokens) nor invents awards or availability.
static int contemNome(const char *nome, const char *termo) {
  size_t n = strlen(termo);
  for (; nome && *nome; nome++) {
    size_t i;
    for (i = 0; i < n && nome[i] &&
         tolower((unsigned char)nome[i]) == (unsigned char)termo[i]; i++) {}
    if (i == n) return 1;
  }
  return 0;
}
static TipoFileira perfilCatalogo(const char *nome) {
  static const char *premios[] = {"oscar", "academy", "award", "premia", "cannes", "golden globe"};
  static const char *servicos[] = {"netflix", "disney", "prime video", "amazon", "apple tv", "hbo", "max -", "paramount", "globoplay", "mubi", "crunchyroll"};
  // Top 100 / Top 10 become the ranked stack. Detects it by the title the
  // catalog brought (e.g. "Top 100 · Movies"), not by the id — the id belongs
  // to the addon and can be anything.
  if (contemNome(nome, "top 100") || contemNome(nome, "top100") ||
      contemNome(nome, "top 10") || contemNome(nome, "top10"))
    return FILEIRA_TOP10;
  for (size_t i = 0; i < sizeof premios / sizeof premios[0]; i++)
    if (contemNome(nome, premios[i])) return FILEIRA_COLECAO;
  for (size_t i = 0; i < sizeof servicos / sizeof servicos[0]; i++)
    if (contemNome(nome, servicos[i])) return FILEIRA_SERVICO;
  return FILEIRA_NORMAL;
}
static int editorial(TipoFileira t) {
  return t == FILEIRA_DESTAQUE || t == FILEIRA_DESTAQUE_QUADRADO
      || t == FILEIRA_COLECAO || t == FILEIRA_SERVICO
      || t == FILEIRA_SOCIAL;
}


static Foco foco;
static HomeItem itemFoco;      // filled in during drawing, read by the transition
static int  temItemFoco = 0;
static float animFoco[MAX_FIL][MAX_CARDS];
// CARD MICRO-ANIMATIONS (revela.h). One record per grid slot for the art
// arriving; just one for the focus light, because there is only one focused
// card; and the instant each row started entering (0 = already entered).
static RevelaArte  revArte[MAX_FIL][MAX_CARDS];
static RevelaVarre revVarre = { -1, 0, 0 };
static Uint32      filEntraEm[MAX_FIL];
static int         filNAntes[MAX_FIL];
// Last frame in which the rows were drawn. A long absence (the home hidden
// behind the player, Settings, profile selection) makes the visible rows
// enter again, in a cascade, on return.
static Uint32      fileirasVistasEm;
static float scrollX[MAX_FIL];
static float scrollY = 0.0f;
// Speeds of the slide's 2nd-order springs. They sit next to the position
// because anim_mola2() needs both. See anim.h.
static float velX[MAX_FIL];
// Rows that the limit cut in the last assembly — collections included. See
// the comment at the cut, in remontar().
static int   cortadasPeloLimite;
static float velY = 0.0f;
static int sair = 0, pedidoAbrir = 0, pedidoTocar = 0, pedidoMenu = 0;
// BACK ON THE HOME ASKS FOR CONFIRMATION. See home_evento; the notice is drawn
// in home_desenhar while the window is open.
#define HOME_SAIR_MS 3000
static Uint32 sairPerguntadoEm;
static Uint32 okDesde = 0;
static int okPressionando = 0;
static int okLongDisparado = 0;
static int okConsumirSoltura = 0;
static float okHold = 0.0f;

// --- hero-carousel ---
// THE HIGHLIGHT IS THE HOME'S FIRST ROW, and not a decorative header.
//
// Owner's request: "the hero should be a row that we can switch sideways, with
// the play button; when going down it stays normal as it already is".
//
// The alternative was to turn the highlight into row 0 for real, inside
// `fileiras[]`. That doesn't work: that array is the list of CATALOGS (each row
// has base, catId, cards and its own horizontal scroll), and the highlight has
// none of that — it has one item at a time and takes up the screen. A state
// bit next to the focus describes what the screen does better: there is a step
// ABOVE row 0.
static int focoHero = 1;
// When the last key was seen. The highlight carousel only advances after the
// remote is QUIET: with the highlight in focus there is a counter on screen
// ("3 / 10") and an art the person chose — swapping it from under them every
// seven seconds reads as the TV disobeying, and each swap costs a 1920 texture
// (~8 MB), which on the C9 (128 MB ceiling) evicts the visible posters.
//
// NEVER stays at 0 once the home is alive: a static zero made `agora - 0 >= 12 s`
// become true as soon as startup (login + catalog) passed 12 s, and the
// carousel advanced at the SAME instant the home settled — killing the
// highlight's trailer window (#86: detail plays, hero doesn't start).
static Uint32 heroUltTecla;
#define HOME_HERO_OCIO_MS 12000
// How many titles the highlight walks through with the arrow. The automatic
// carousel crossed the whole catalog (281 titles on the owner's account) —
// invisible while nobody was counting, a lie as soon as a "3 / 281" appears on
// screen and the person tries to reach the end.
#define HOME_HERO_LISTA 10
static int heroAtual = 0, heroAnterior = 0;
// Hero candidate and since when it has been the candidate. See NV_HERO_REPOUSO_MS.
static int    heroPendente = 0;
static Uint32 heroPendenteEm = 0;
// ART ALREADY CHOSEN BUT NOT YET ON AIR.
//
// The rest of NV_HERO_REPOUSO_MS decides WHEN to swap; this decides WHETHER it
// can swap yet. Before, at the instant of the rest the old art began to fade
// and the new one only appeared when the texture became ready — in between
// there was NOTHING, and walking quickly along the row the owner saw the
// background flicker between one art and another. Now the old one stays IN
// PLACE until the new one is decoded; only then does the swap begin. Moving
// fast stops touching the background.
static int    heroDesejado = -1;
// When heroDesejado was announced. It is the clock of the NV_HERO_ESPERA_MS cap.
static Uint32 heroDesejadoEm = 0;
// Telemetry of the hero's wait — see the block that prints it, in the drawing.
static int heroEstourou, heroEsperaN, heroEsperaEstouros;
static unsigned heroEsperaSoma, heroEsperaPior;
// The item whose hero blew the deadline and still hasn't had its art decoded,
// and the instant it became desired. -1 = nobody late.
static int      heroTardeItem = -1;
static unsigned heroTardeEm;

// --- EXPANSION OF THE FOCUSED POSTER AT REST ---------------------------------
//
// `focusedPosterBackdropExpandEnabled` and `...DelaySeconds` already existed in
// art/ajustes.txt and in ajustes.c, but NOTHING in the drawing read them — the
// setting was on the Settings screen with no effect at all. It is the behavior
// the owner calls "the card growing when it's still": focus lands on a poster,
// and after a few seconds it opens into the LANDSCAPE art, pushing the
// neighbors.
//
// Stored per row/column and not just the target, because moving focus has to
// CLOSE what was open in the same frame in which the new one's clock starts.
static int    expFileira = -1, expColuna = -1;
static Uint32 expDesde = 0;
static float  expAbre = 0.0f;   // 0 fechado, 1 aberto

// MEASURED on the TCL (1920x1080, com.nuvio.tv), capturing 0.8 s and 7.8 s
// after the key: the focused card goes from 214x320 to 565x320. THE HEIGHT
// DOES NOT CHANGE and the LEFT edge stays still at x=102 — it grows only to
// the right and pushes the neighbors. 565/320 = 1.77, i.e. 16:9 at the same
// height.
#define NV_EXP_ASPECTO (16.0f / 9.0f)

// Row that can expand: only the PORTRAIT poster one. The continue-watching row
// and the landscape-poster row already show the wide art — there is nothing to
// open into.
static int podeExpandir(int r) {
  if (r < 0 || r >= nFileiras) return 0;
  if (fileiras[r].tipo != FILEIRA_NORMAL) return 0;
  return !ajustes_posteres_deitados();
}
static Uint32 heroTrocaEm = 0;
// FADE OUT -> EMPTY -> HARD CUT. See the measurement in NV_HERO_FADE_MS.
// `heroSai`   alpha of the art that is LEAVING: 1 at the instant of the swap, 0 at the end.
// `heroEntra` 0 while the new art is hidden; becomes 1 all at once, in the
//             frame in which the texture is ready AND the fade has ended.
static float heroSai   = 0.0f;
static float heroEntra = 1.0f;
// TRAILER ON THE HIGHLIGHT (trailer.h; owner, 20/09/2026: "make it play on the
// hero too"). With focus resting on the hero and the art settled, it waits
// NV_TRAILER_HERO_ESPERA_MS and swaps the art for the title's muted trailer,
// in the same rectangle. Moving focus, leaving the home or opening anything on
// top (app.c says so, via `topo`) goes back to the art. One attempt per title
// per focus stop: the trailer that ended doesn't restart.
static Uint32 heroTrailerDesde = 0;
static int    heroTrailerItem = -1, heroTrailerTentado = 0;
static char   heroTrailerImdb[24];
static Uint32 heroTrailerPreparandoAte = 0;
// 0 = no source yet, 1 = Apple, 2 = YouTube, 3 = final failure. Apple and
// YouTube count as separate attempts; an Apple error frees exactly one
// fallback attempt without going back to open the same URL.
static int    heroTrailerFonte = 0, heroTrailerAppleFalhou = 0;
// TRF_* of the open source (trailerfonte.h), only so the log says which one gave up.
static int    heroTrailerQual = 0;
static float  heroTrailerFade = 0.0f;
static char   heroTrailerYoutubeId[16];
static int heroTrailerSegurando(Uint32 agora);

static Uint32 heroTrailerPrazoPreparacao(Uint32 agora) {
  // The 3200 ms limit resolves the first source; after choosing Apple or
  // YouTube, each element needs its own window to produce `playing`. This
  // avoids opening the fallback already expired when Apple arrives at the last
  // instant of the resolution window. With at most two sources, the total
  // ceiling stays finite and is declared in layout.h.
  return agora + NV_TRAILER_HERO_PREPARA_MS;
}

static void carregaDir(const char *dir, char destino[][512], int *n, const char *sub) {
  char caminho[512];
  if (sub) snprintf(caminho, sizeof caminho, "%s/%s", dir, sub);
  else snprintf(caminho, sizeof caminho, "%s", dir);
  DIR *d = opendir(caminho);
  if (!d) return;
  struct dirent *e;
  while ((e = readdir(d)) && *n < MAX_ARTE) {
    if (!strstr(e->d_name, ".jpg") && !strstr(e->d_name, ".png")) continue;
    snprintf(destino[*n], 512, "%s/%s", caminho, e->d_name);
    (*n)++;
  }
  closedir(d);
}

// The card's shape comes from TWO preferences, and not from the row's type:
//
//   `modernLandscapePostersEnabled` swaps the 2:3 poster (212x322) for the
//   16:9 landscape card (318x182.9). MEASURED in the web app with the
//   preference on.
//
//   `continueWatchingCardStyle` decides the "Continue watching" row:
//   "card" and "largo" (wide) draw landscape, "poster" uses the same 2:3 as
//   the others.
// "Item width" (posterCardWidthDp) BECOMING A REAL SIZE.
//
// The option existed in Settings, was saved and synced with the account — and
// didn't move ONE pixel: ajustes_largura_poster_dp() had NO consumer in the
// whole app. Only the rounding (the neighboring setting) was applied. Report
// from @praveencudz in #42: "poster size increases in the settings was not working".
//
// RELATIVE SCALE, and not the web's formula. The web computes the width from
// the dp (`buildModernHomeSizingStyle`: dp * 0.84 * 1.08 * 2), and applying
// that here would give 229 px at the factory default against the 212 this app
// uses — and 212 is not a guess, it is the MEASUREMENT of the web app running
// at 1920x1080 (see NV_CARD_W in layout.h). Scaling by the default preserves
// exactly what was already measured: at 126 dp the factor is 1.0 and nothing
// changes; 200 dp gives 1.59x and 72 dp gives 0.57x, the same range the
// option offers there.
//
// THE HEIGHT FOLLOWS, otherwise the poster stops being 2:3 and the art
// distorts.
static float escalaDoAjuste(void) {
  int dp = ajustes_largura_poster_dp();
  if (dp < 72 || dp > 200) return 1.0f;    // value from another version: leave it alone
  return (float)dp / 126.0f;               // 126 = the factory default
}

static float larguraDe(TipoFileira t) {
  switch (t) {
    case FILEIRA_CONTINUE: return NV_DESTAQUE_W;
    // Existing editorial option: 16:9 panoramic card.
    case FILEIRA_DESTAQUE: return NV_DESTAQUE_EDITORIAL_W;
    // Additional option from the reference: larger and almost square, at 4:3.
    case FILEIRA_DESTAQUE_QUADRADO: return NV_DESTAQUE_QUADRADO_W;
    case FILEIRA_COLECAO: return 480.0f;
    case FILEIRA_SERVICO: return 360.0f;
    case FILEIRA_SOCIAL: return 540.0f;
    case FILEIRA_TOP10: return 212.0f;
    case FILEIRA_RETORNO: return 680.0f;
    // Initial aspect ratio while the collection's first cover loads.
    case FILEIRA_CATALOGOS: return 240.0f;
    default:               return escalaDoAjuste() *
                             (ajustes_posteres_deitados() ? NV_CARD_LAND_W
                                                          : NV_CARD_W);
  }
}
// How many titles the hero walks through. Comes from the catalog when it exists.
static int nAcervoHero(void) { int n = cat_n(); if (n) return n; return nBd ? nBd : 1; }
// THE SET OF TITLES THE HIGHLIGHT WALKS THROUGH.
//
// Three sources, chosen in the rows sheet (fil_hero_fonte):
//   ""   the first ones of the catalog, which is what the home always did
//   "*"  a random draw from the catalog
//   ...  a row's key: the highlight shows that row's titles
//
// IT STORES THE INDICES, and not a range: the chosen row can shrink, the
// catalog can be republished and the draw isn't contiguous by definition. A
// range would survive none of the three.
static int heroSet[HOME_HERO_LISTA];
static int heroSetN;
// Signature of what the list depends on. Rebuilding the list every frame would
// cost the preference's strcmp and a scan of the rows; rebuilding only when
// something changed costs three integer comparisons.
static unsigned heroSetRev, heroSetFilRev;
static int heroSetCat, heroSetNFil;

// STABLE draw within the session: the shuffle uses its own seed that only
// changes when the list is rebuilt. Drawing on every frame would give a
// different highlight per frame; drawing once per startup is what "random
// list" means for someone on the couch.
static unsigned heroSemente;

static void heroMontarSet(void) {
  const char *fonte = fil_hero_fonte();
  int total = nAcervoHero();
  int i;
  heroSetN = 0;
  if (fonte[0] == '*' && !fonte[1]) {
    // Draw without repetition: shuffles the `total` indices by partial
    // Fisher-Yates, using only the first HOME_HERO_LISTA steps.
    int n = total < HOME_HERO_LISTA ? total : HOME_HERO_LISTA;
    static int baralho[512];
    int m = total < (int)(sizeof baralho / sizeof *baralho)
          ? total : (int)(sizeof baralho / sizeof *baralho);
    unsigned x = heroSemente ? heroSemente : (heroSemente = (unsigned)SDL_GetTicks() | 1u);
    for (i = 0; i < m; i++) baralho[i] = i;
    for (i = 0; i < n && i < m; i++) {
      int j;
      x = x * 1103515245u + 12345u;
      j = i + (int)((x >> 16) % (unsigned)(m - i));
      { int t = baralho[i]; baralho[i] = baralho[j]; baralho[j] = t; }
      heroSet[heroSetN++] = baralho[i];
    }
    return;
  }
  if (fonte[0]) {
    // CHOSEN ROW. Not existing doesn't erase the choice: the addon may come back,
    // and until then the highlight falls back to automatic — which is the
    // behavior of someone who never chose anything, not an error state.
    for (i = 0; i < nFileiras; i++) {
      if (strcmp(fileiras[i].chave, fonte)) continue;
      { int k;
        for (k = 0; k < fileiras[i].n && heroSetN < HOME_HERO_LISTA; k++) {
          int idx = fileiraItemIndice(&fileiras[i], k);
          if (idx >= 0 && idx < cat_n()) heroSet[heroSetN++] = idx;
        } }
      break;
    }
    if (heroSetN) return;
  }
  for (i = 0; i < total && heroSetN < HOME_HERO_LISTA; i++) heroSet[heroSetN++] = i;
}

static void heroSetGarantir(void) {
  unsigned fr = fil_revisao();
  int cn = cat_n(), nf = nFileiras;
  if (heroSetRev && fr == heroSetFilRev && cn == heroSetCat && nf == heroSetNFil)
    return;
  heroSetFilRev = fr; heroSetCat = cn; heroSetNFil = nf; heroSetRev = 1;
  heroMontarSet();
}

// Quantos titulos o destaque oferece.
static int heroNLista(void) {
  heroSetGarantir();
  return heroSetN;
}

// Position of title `idx` (catalog index) within the set, or -1.
static int heroPosDe(int idx) {
  int i;
  heroSetGarantir();
  for (i = 0; i < heroSetN; i++) if (heroSet[i] == idx) return i;
  return -1;
}
// The catalog index at position `pos`, or -1.
static int heroIdxEm(int pos) {
  heroSetGarantir();
  return (pos >= 0 && pos < heroSetN) ? heroSet[pos] : -1;
}
// The index the arrow moves. `heroAtual` only changes when the new art is
// ready (see the swap in desenhaHero), so it does NOT work as the starting
// point for the next step: two quick taps on right would return to the same
// title. The intent lives in `heroDesejado`, which changes on the tap.
static int heroIntencao(void) {
  return heroDesejado >= 0 ? heroDesejado : heroAtual;
}

// A title's art can never be filled in by an equivalent position of another
// array. The catalog arrives in batches, and the order of the package's
// backdrops has no stable relation to the order of the network's items.
// Returning only art that belongs to the item itself leaves the no-art state
// explicit, instead of silently swapping identity.
static const char *arteDoItem(const CatItem *item, int *ehPoster) {
  if (ehPoster) *ehPoster = 0;
  if (!item) return NULL;
  if (item->backdrop[0]) return item->backdrop;
  if (item->poster[0]) {
    if (ehPoster) *ehPoster = 1;
    return item->poster;
  }
  return NULL;
}

// A poster is a good editorial fallback, but must not be cover-stretched in a
// 16:9 hero, since that cuts off precisely the face and the title. It stays
// contained on the right side, with the same hero vignette, and the rest of
// the composition remains available for the title's copy.
static int desenhaArteHero(GfxRect r, GfxModo modo, const CatItem *item,
                           const char *path, float alpha) {
  int ehPoster = 0;
  // The `path` WINS (22/09). Here it used to be `item ? arteDoItem(item) : path`,
  // and arteDoItem returns the raw item->backdrop: what arte_hero_do_item chose
  // (source from Settings, the episode's still, the Alta's `original`) was
  // requested from the cache and decoded, but what went to the screen was
  // always the catalog's backdrop. MEASURED in tests/heroarte_shot.sh with a
  // temporary printf: arteA = nuvio.invalid/arte/tmdb/w1280/tt0468569, tAtu =
  // 41 (texture ready) and in the capture the metahub background. This line is
  // the highlight's "the art source selection setting isn't working". Identity
  // is still guaranteed: `path` comes from arte_por_identidade with the SAME
  // index as `item`; arteDoItem is left for when there is no path.
  const char *arte = (path && path[0]) ? path
                   : item ? arteDoItem(item, &ehPoster) : NULL;
  GLuint tex;
  if (item && path && path[0] && item->poster[0] && !strcmp(path, item->poster))
    ehPoster = 1;
  if (!arte || !arte[0]) return 0;
  tex = tex_obter_hero(arte);
  if (!tex) return 0;
  gfx_tex_aspect_atual = tex_aspecto(arte);
  if (!ehPoster) {
    gfx_rect(r, tex, modo, 0, 0, 0, 0, 0, 0, 0, alpha);
  } else {
    float ap = gfx_tex_aspect_atual > 0.05f ? gfx_tex_aspect_atual : (2.0f / 3.0f);
    float h = r.h, w = h * ap, limite = r.w * 0.42f;
    if (w > limite) { w = limite; h = w / ap; }
    GfxRect poster = { r.x + r.w - w, r.y + (r.h - h) * 0.5f, w, h };
    gfx_rect(poster, tex, GFX_HERO, 0, 0, 0, 0, 0, 0, 0, alpha);
  }
  gfx_tex_aspect_atual = 0.0f;
  return 1;
}

// `esperando` (waiting) separates TWO THINGS THAT ARE NOT THE SAME, and the
// difference was born with the NV_HERO_ESPERA_MS cap: once the deadline
// passes the hero swaps without the art, and the art is ON ITS WAY — saying
// "Arte indisponível" there would be trading one lie (the previous title's
// art) for another (the art doesn't exist). Without the cap there was only the
// case of art that truly doesn't exist, and that's why the phrase was a single one.
static void desenhaPlaceholderHero(GfxRect r, const CatItem *item, float alpha,
                                   int esperando) {
  GfxRect bloco = { r.x + r.w * 0.58f, r.y + 32.0f,
                    r.w * 0.34f, r.h - 64.0f };
  gfx_cor(bloco, 0.035f, 0.075f, 0.082f, 0.098f, alpha * 0.92f);
  { TxtLinha t = txt_linha(TXT_COND_HERO_META,
                            esperando ? "Carregando arte…" : "Arte indisponível",
                            185, 191, 204, 255);
    txt_desenhar_alpha(t, bloco.x + 28.0f,
                       bloco.y + bloco.h * 0.5f - t.h * 0.5f,
                       alpha); }
  if (item && item->titulo[0]) {
    TxtLinha t = txt_linha_corta(TXT_COND_CAPTION, item->titulo,
                                 211, 216, 226, 255, bloco.w - 56.0f);
    txt_desenhar_alpha(t, bloco.x + 28.0f,
                       bloco.y + bloco.h * 0.5f + 20.0f, alpha * 0.76f);
  }
}

static void desenhaArteAusente(GfxRect r, float raio, const CatItem *item,
                               float alpha) {
  gfx_cor(r, raio, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G,
          NV_COR_ESQUELETO_B, alpha);
  TxtLinha estado = txt_linha_corta(TXT_COND_CAPTION, "Arte indisponível",
                                    184, 188, 198, 255, r.w - 32.0f);
  float centro = r.y + r.h * 0.5f;
  txt_desenhar_alpha(estado, r.x + (r.w - estado.w) * 0.5f,
                     centro - estado.h * 0.5f - (item && item->titulo[0] ? 8.0f : 0.0f),
                     alpha * 0.9f);
  if (item && item->titulo[0]) {
    TxtLinha nome = txt_linha_corta(TXT_MINI, item->titulo,
                                    160, 165, 178, 255, r.w - 32.0f);
    txt_desenhar_alpha(nome, r.x + (r.w - nome.w) * 0.5f,
                       centro + 12.0f, alpha * 0.78f);
  }
}

// LOADING CARD: the same surface as the skeleton, with the light passing
// (gfx_esqueleto) and only the title's name — without the unavailable notice,
// which would read as broken something that is still on its way.
static void desenhaCarregando(GfxRect r, float raio, const CatItem *item) {
  gfx_esqueleto(r, raio, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G,
                NV_COR_ESQUELETO_B, 1.0f);
  if (item && item->titulo[0]) {
    TxtLinha nome = txt_linha_corta(TXT_MINI, item->titulo,
                                    160, 165, 178, 255, r.w - 32.0f);
    txt_desenhar_alpha(nome, r.x + (r.w - nome.w) * 0.5f,
                       r.y + (r.h - nome.h) * 0.5f, 0.78f);
  }
}

// Choice of format for cards. The arteDoItem helper above reports whether it
// needed to use the poster as a fallback; here the card's visual order stays
// explicit.
// CARD ART. The url the catalog stores was already sized for it — going up to
// the large version here would mean downloading 3840 px to draw 419.
static const char *arte_por_formato(const CatItem *item, int deitado) {
  if (!item) return NULL;
  // Landscape is the stored url (w1280 on TMDB, 1920 on metahub) — the SAME
  // file the hero and the detail will promote (artehero_url): one download per
  // title. The scaled decode (jpegrapido.c) makes the card cheap.
  // THE SOURCE CHOSEN IN SETTINGS APPLIES HERE TOO (22/09): before, the card
  // read the raw item->backdrop and "Hero background" never reached it. Read
  // on every frame, so changing the setting changes the card on return to the
  // home, without restarting.
  if (deitado) {
    const char *b = artehero_url_card_fonte(item, ajustes_hero_fonte(),
                                            ajustes_hero_arte_diferente());
    if (b && !tex_falhou(b)) return b;
    if (item->poster[0] && !tex_falhou(item->poster)) return item->poster;
    return b ? b : (item->poster[0] ? item->poster : NULL);
  }
  if (item->poster[0] && !tex_falhou(item->poster)) return item->poster;
  if (item->backdrop[0] && !tex_falhou(item->backdrop)) return item->backdrop;
  return item->poster[0] ? item->poster
                         : (item->backdrop[0] ? item->backdrop : NULL);
}

// FULL-SCREEN ART, which is another question: the highlight draws 1920 and
// therefore asks for the large version of the same art (artehero.h).
//
// EPISODE FIRST. A series' "Continuar assistindo" item is an episode, and its
// still is the only image that says where the person stopped — the series art
// is the same for all ten seasons. Not every episode has a still (the TV's log
// has already shown a 404), so the choice is made with tex_falhou: while it
// isn't known, the still is requested; when the cache says it isn't coming, it
// falls back to the title's art, once and without flicker.
static const char *arte_hero_do_item(const CatItem *item) {
  int fonte = ajustes_hero_fonte();
  int diferente = ajustes_hero_arte_diferente();
  // THE HAND-PICKED ART (#142) WINS EVEN OVER THE EPISODE'S STILL: whoever
  // pointed at the photo on the "Trocar arte" (Change art) screen wants to see
  // it on the highlight, and the still is an automatic rule. Empty table = a
  // NULL return, nothing more in the frame.
  { const char *esc = artehero_url_escolhida(item); if (esc) return esc; }
  // When choosing an origin, the user is asking for the title's art — not the
  // episode's automatic still. Automatic keeps the previous behavior,
  // including the Continue watching still. The choice between source, card and
  // "another art" lives in artehero_url_destaque, which the detail also uses:
  // the two must agree, otherwise opening the title swaps the photo.
  if (fonte > 0) return artehero_url_destaque(item, fonte, diferente);
  const char *ep = artehero_url_episodio(item);
  // A SMALL STILL DOESN'T GO TO THE HIGHLIGHT (#85, pokazideia: "pixelated
  // backdrop on some Continue watching titles"). The metahub serves the still
  // at whatever size the source has, and for several episodes that is 400 px —
  // at 1920 it becomes a mosaic. Below 900 px of source, the title's background.
  if (ep && !tex_falhou(ep)) {
    int w = tex_largura_fonte(ep);
    if (w == 0 || w >= 900) return ep;
  }
  return artehero_url_destaque(item, 0, diferente);
}

// `cat_item()` wraps around for screens that walk circular lists. The home
// must not use that contract to resolve art: a stale index becomes absence,
// never another title.
static const CatItem *cat_item_exato(int i) {
  int n = cat_n();
  if (i < 0 || i >= n) return NULL;
  return cat_item(i);
}

// The art/ folder is a fallback collection only in the no-catalog mode. When
// the network has published items, no generic file may take the place of
// another title.
// `deitado` 2 means FULL SCREEN (the highlight). 1 is the landscape card.
static const char *arte_por_identidade(int indice, int deitado) {
  const CatItem *item = cat_item_exato(indice);
  const char *arte = (deitado == 2) ? arte_hero_do_item(item)
                                    : arte_por_formato(item, deitado);
  if (arte) return arte;
  if (cat_n() == 0 && indice >= 0) {
    if (!deitado && indice < nPst) return pst[indice];
    if (indice < nBd) return bd[indice];
  }
  return NULL;
}

// A series' resume card represents an episode, not the whole series. The
// thumbnail is requested only when there is a season/episode; a missing or
// failed still falls back to the title's landscape art. Movies and the other
// cards keep the normal art choice.
static const char *arte_continuar_do_item(const CatItem *item) {
  if (item && !strcmp(item->tipo, "series") &&
      ajustes_cw_thumb_episodio()) {
    const char *ep = artehero_url_episodio(item);
    if (ep && !tex_falhou(ep)) return ep;
  }
  return arte_por_formato(item, 1);
}

// ONE STEP OF THE HIGHLIGHT, by the arrow. Announces the wish the same way as
// the automatic carousel: whoever makes the swap effective is still the
// drawing, when the art is ready (or when the wait expires). That way the
// gesture gets the same visual response the automatic swap already had,
// without a second path.
static void heroPasso(int d) {
  int n = heroNLista();
  // THE STEP IS AT THE POSITION WITHIN THE SET, and the art comes from the
  // catalog index that lives there: with the "chosen row" or "random" source
  // the indices aren't contiguous, and adding 1 to the index would walk to a
  // title that isn't in the list — and the on-screen counter would stop
  // matching the art.
  int pos = heroPosDe(heroIntencao());
  int alvo;
  if (pos < 0) pos = 0;
  alvo = heroIdxEm(pos + d);
  if (n <= 0 || alvo < 0) return;
  heroPendente = alvo;
  // No rest: here the person SAID which title they want. The NV_HERO_REPOUSO_MS
  // rest exists for focus crossing a row, where each step is a path and not a
  // destination.
  heroPendenteEm = SDL_GetTicks() - NV_HERO_REPOUSO_MS;
  if (heroDesejado != alvo) heroDesejadoEm = SDL_GetTicks();
  heroDesejado = alvo;
  // The automatic carousel only starts counting again after the full interval: a
  // swap on its own right after the tap would read as "the TV ignored what I did".
  heroTrocaEm = SDL_GetTicks() + NV_HERO_INTERVALO_MS;
  { const char *quente = arte_por_identidade(alvo, 2);
    if (quente) tex_arquivo(quente); }
}

static int foco_pode_pressao_longa(void) {
  // On the highlight there is always a catalog title behind it, so the poster's
  // menu applies there just as it does on a card.
  if (focoHero) return cat_item_exato(heroAtual) != NULL;
  if (foco.fileira < 0 || foco.fileira >= nFileiras) return 0;
  const Fileira *s = &fileiras[foco.fileira];
  if (s->tipo == FILEIRA_CATALOGOS || s->tipo == FILEIRA_SOCIAL ||
      s->tipo == FILEIRA_TOP10) return 0;
  if (s->verTudo && foco.coluna == s->n) return 0;
  return foco.coluna >= 0 && foco.coluna < s->n &&
         cat_item_exato(fileiraItemIndice(s, foco.coluna)) != NULL;
}

int home_pode_opcoes_titulo(void) { return foco_pode_pressao_longa(); }


static float alturaDe(TipoFileira t) {
  switch (t) {
    case FILEIRA_CONTINUE: return NV_DESTAQUE_H;
    case FILEIRA_DESTAQUE: return NV_DESTAQUE_EDITORIAL_H;
    case FILEIRA_DESTAQUE_QUADRADO: return NV_DESTAQUE_QUADRADO_H;
    case FILEIRA_COLECAO: return 270.0f;
    case FILEIRA_SERVICO: return 203.0f;
    case FILEIRA_SOCIAL: return 240.0f;
    case FILEIRA_RETORNO: return 178.0f;
    case FILEIRA_TOP10: return 320.0f;
    case FILEIRA_CATALOGOS: return 360.0f;
    default:               return escalaDoAjuste() *
                             (ajustes_posteres_deitados() ? NV_CARD_LAND_H
                                                          : NV_CARD_H);
  }
}
static int temRotulo(TipoFileira t) {
  // The label below the poster only exists on the PORTRAIT poster. On the
  // landscape card the web puts the caption INSIDE the frame
  // (.home-poster-landscape-copy) and hides the outside block
  // (.home-poster-card.is-landscape .home-poster-copy{display:none}).
  return t == FILEIRA_NORMAL && ajustes_rotulos_poster()
      && !ajustes_posteres_deitados();
}
// The usual gap is 24px. Large editorial cards need 40px because they grow 6%
// when focused and, with the smaller gap, almost touch the neighbor.
static float gapDe(TipoFileira t) {
  return (t == FILEIRA_DESTAQUE || t == FILEIRA_DESTAQUE_QUADRADO)
       ? NV_CARD_GAP_GRANDE : NV_CARD_GAP;
}
// Vertical step between rows. `.home-modern-landscape-posters` tightens the
// `--home-row-gap` from 32 to 24 (components.css:6473) — the landscape row is
// shorter and the breathing room of the portrait poster would be excessive on it.
static float fileiraGap(void) {
  return ajustes_posteres_deitados() ? NV_FILEIRA_GAP_LAND : NV_FILEIRA_GAP;
}
// Card radius, as a fraction of the smaller side (the shader's SDF is
// normalized). This is the ONLY number of the modern card that really comes
// from `posterCardCornerRadiusDp`: 12dp x 2 = 24px, checked in the running
// app. The width does NOT come from there (see the note in ajustes.h).
// THE DIVISOR IS THE HEIGHT, and this was checked in the shader, not deduced:
// in FS_SDF (gfx.c) the fragment does `p = (uv - 0.5) * vec2(asp, 1.0)` and
// `b = vec2(0.5*asp, 0.5) - r`, i.e. the vertical half-extent is always 0.5
// and `r` is measured against it. Dividing by the SMALLER SIDE, as it was
// here, is only right for a rectangle wider than tall; on a poster (portrait)
// the smaller side is the WIDTH, and asking for 24/width over a greater height
// asked for a much tighter corner than the 24 px the comment claimed to
// guarantee. The ceiling is half the WIDTH measured on the same scale,
// otherwise a rectangle wider than tall ends up with a square corner
// horizontally and a round one vertically.
static float raioDe(float w, float h) {
  if (h <= 0.0f) return NV_RAIO_CARD;
  { float r = ajustes_raio_poster_px() / h;
    float teto = 0.5f * w / h;
    if (r > 0.5f)  r = 0.5f;
    if (r > teto)  r = teto;
    return r; }
}

// --- Card depth (`cardDepth*`) -----------------------------------------------
// The web does this with two pseudo-elements over the art: a glow on the TOP
// edge with opacity `--card-depth-edge` and a light, discreet strip —
// `--card-depth-sheen` — crossing the upper part of the card. `--card-depth-
// coverage` thickens the edge band: `12 + round(18 * coverage)` px
// (layoutPreferences.js:181). They are the same three numbers as in the
// Settings screen.
// Info strip of the OPEN CARD — see the call. `esc` is the card's focus scale
// (the measurements follow the card, not the screen).
static void desenhaFaixaAberta(const CatItem *ci, int r, float px, float py,
                               float w, float h, float esc, float abre) {
  float pad = 34.0f * esc, ch = 34.0f * esc, gap = 10.0f * esc;
  float cx = px + w - pad, cy = py + h - pad - ch;
  float a = abre;
  int delta = 0, novo = 0, temTend;
  { GfxRect veu = { px, py, w, h };
    gfx_rect(veu, 0, GFX_VEU, 0, 0, 0, NV_RAIO_CARD, 0, 0, 0, 0.72f * abre); }
  temTend = (r >= 0 && r < nFileiras)
          ? tend_delta(fileiras[r].chave, ci->imdb, &delta, &novo) : 0;

  // From right to left, each chip returns the width it took up.
  // 1. Trend.
  if (temTend && (novo || delta != 0)) {
    char rot[24];
    float cr, cg, cb;
    TxtLinha l;
    if (novo) { ajustes_acento(&cr, &cg, &cb); snprintf(rot, sizeof rot, "%s", i18n("Novo")); }
    else if (delta > 0) { cr = 0.30f; cg = 0.78f; cb = 0.45f;
                          snprintf(rot, sizeof rot, "\xe2\x86\x91 %d", delta); }
    else { cr = 0.90f; cg = 0.36f; cb = 0.36f;
           snprintf(rot, sizeof rot, "\xe2\x86\x93 %d", -delta); }
    l = txt_linha(TXT_COND_CAPTION, rot, 255, 255, 255, 255);
    { float bw = l.w + 22.0f;
      cx -= bw;
      gfx_cor((GfxRect){ cx, cy, bw, ch }, 0.5f, cr, cg, cb, 0.92f * a);
      { float lum = 0.2126f * cr + 0.7152f * cg + 0.0722f * cb;
        int c = lum > 0.55f ? 17 : 255;
        TxtLinha lt = txt_linha(TXT_COND_CAPTION, rot, c, c, c, 255);
        txt_desenhar_alpha(lt, cx + 11.0f, cy + (ch - lt.h) * 0.5f, a); }
      cx -= gap; }
  }
  // 2. Classificacao etaria.
  if (ci->classificacao[0]) {
    TxtLinha l = txt_linha(TXT_COND_CAPTION, ci->classificacao, 235, 235, 240, 255);
    float bw = l.w + 22.0f;
    cx -= bw;
    gfx_cor((GfxRect){ cx, cy, bw, ch }, 0.22f, 0.13f, 0.14f, 0.16f, 0.94f * a);
    gfx_rect((GfxRect){ cx, cy, bw, ch }, 0, GFX_ANEL, 0, 0.006f, 0, 0.22f, 1, 1, 1, 0.35f * a);
    txt_desenhar_alpha(l, cx + 11.0f, cy + (ch - l.h) * 0.5f, a);
    cx -= gap;
  }
  // 3. Year · seasons (the catalog's `meta`, already formatted).
  if (ci->meta[0]) {
    TxtLinha l = txt_linha(TXT_COND_CAPTION, ci->meta, 226, 228, 233, 255);
    cx -= l.w;
    txt_desenhar_alpha(l, cx, cy + (ch - l.h) * 0.5f, 0.95f * a);
    cx -= gap + 4.0f;
  }
  // 4. IMDb + rating (the hero's badge, at the same scale).
  // Without an ID there is no way to attribute the rating to IMDb; on `tmdb:`
  // items the rating may be TMDB's and the yellow label would be misleading.
  // The rest of the strip remains independent and keeps showing when it exists.
  if (ci->nota > 0 && ci->imdb[0] && strncmp(ci->imdb, "tmdb:", 5) != 0) {
    float bw = badge_imdb_largura(ci->nota);
    float xMin = px + pad + (ci->logo[0] ? w * 0.34f : 0.0f);
    float badgeX = cx - bw;
    // The logo takes the left of the same strip. If the other chips consume all
    // the space, omitting the pair is better than crossing the logo or the
    // card's rounded corner.
    if (badgeX >= xMin) {
      cx = badgeX;
      badge_imdb(cx, cy + (ch - BADGE_H) * 0.5f, ci->nota, 0, a);
    }
  }
  // 5. Progress in progress: a thread at the base, inside the card's radius.
  if (ci->progresso > 0 && ci->progresso < 90) {
    float fx = px + pad, fw = w - pad * 2, fy = py + h - 12.0f * esc, fh = 4.0f;
    float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
    gfx_cor((GfxRect){ fx, fy, fw, fh }, 0.5f, 1, 1, 1, 0.22f * a);
    gfx_cor((GfxRect){ fx, fy, fw * (float)ci->progresso / 100.0f, fh }, 0.5f, ar, ag, ab, a);
  }
}

static void desenhaProfundidade(GfxRect card, float raio, int ligadaAqui) {
  if (!ajustes_profundidade() || !ligadaAqui) return;
  float borda = ajustes_profundidade_borda();
  float brilho = ajustes_profundidade_brilho();
  float cobertura = ajustes_profundidade_cobertura();
  // BOTH ARE GRADIENTS, and not a flat rectangle — it was the owner's complaint:
  // "if I enable the card's glow it just puts a thick bar at the top, it looks
  // weird". It was literally that: a solid white of 12 to 30 px on top and
  // another covering 28% of the height, both with a hard edge at the bottom.
  // The note above already said the reference uses a gradient.
  //
  // The rectangle is drawn with the CARD'S HEIGHT and the ramp cuts inside it
  // (uPar.x), instead of a short rectangle with its own radius: that way the
  // highlight follows the card's rounded corners, which was the other visible
  // defect — the strip went straight over the corner.
  if (borda > 0.001f) {
    float alcance = (12.0f + 18.0f * cobertura) / (card.h > 1.0f ? card.h : 1.0f);
    gfx_rect(card, 0, GFX_BRILHO_TOPO, 0, alcance, 0, raio,
             1.0f, 1.0f, 1.0f, borda * 0.55f);
  }
  if (brilho > 0.001f) {
    // The reflection goes deeper and weaker: it is `--card-depth-sheen`, a
    // brightness that descends through the upper part, not a second edge.
    gfx_rect(card, 0, GFX_BRILHO_TOPO, 0, 0.34f, 0, raio,
             1.0f, 1.0f, 1.0f, brilho * 0.18f);
  }
}
// ZERO. MEASURED in the web app (logged-in session, the owner's profile): the
// focused card has `transform: none`, `scale: none` and the same
// getBoundingClientRect as the card next to it — 212x322 on both, same row,
// same top. The 9% scale and the 8px lift came from tvOS's Top Shelf tables,
// and not from this interface. They were what made the focused card rise 22px
// and touch the row title, which sits 15px above the cards (title 518..549,
// cards at 564).
//
// Focus in the web is marked by a 2px `#f5f5f5` RING drawn inside and outside
// the art (box-shadow inset + outset), with the card keeping its box.
//
// THAT IS WHY THE GROWTH WENT BACK TO BEING TIED TO THE RING, and not loose:
// with the border on, the card keeps its box, as in the reference; with the
// border OFF, focus would lose the only mark it had, so the size becomes what
// marks it. Owner's request: "let's make it grow on focus when we remove the
// outline". The two things never happen together.
//
// 6%, and the ceiling comes from the measurement already written here: the
// row title sits 15 px above the cards, the growth is symmetric around the
// center, and a 322 px poster rises half of 322*0.06 = 9.7 px. The tvOS 9%
// rose 14.5 px and that was what touched the title.
static float escalaDe(TipoFileira t) {
  (void)t;
  return ajustes_borda_foco() ? 0.0f : 0.06f;
}
// --- SIZE PER ROW, and not per type -----------------------------------------
//
// The type still gives the SHAPE (proportion and base size, all measured in
// the web app); the row adds the size factor the person chose in Settings ->
// Home rows (Fileiras da Home). They are two things: changing the shape swaps
// 2:3 for 16:9, changing the size keeps the proportion.
//
// The gap deliberately does NOT enter the scale. It was sized to fit the
// focus growth (the note in gapDe), and a breathing room that shrinks along
// with the card makes two large cards touch exactly when one of them grows.
static float escalaFil(int r) {
  float e = (r >= 0 && r < MAX_FIL) ? fileiras[r].escala : 0.0f;
  return e > 0.05f ? e : 1.0f;
}
static float larguraFil(int r) {
  // 680 is the width of the Top 10 STACK, which doesn't come from larguraDe: it
  // is a one-card row, with the ranking inside. It was repeated in the two
  // places that measured the row and is now in one.
  float w = (r >= 0 && r < MAX_FIL && fileiras[r].stackN)
          ? 680.0f : larguraDe(fileiras[r].tipo);
  if (fileiras[r].tipo == FILEIRA_CATALOGOS) {
    if (fileiras[r].formatoColecao == 2) w = 300.0f;
    if (fileiras[r].formatoColecao >= 3) w = 360.0f;
  }
  return w * escalaFil(r);
}
static float alturaFil(int r) {
  float h = alturaDe(fileiras[r].tipo);
  if (fileiras[r].tipo == FILEIRA_CATALOGOS) {
    if (fileiras[r].formatoColecao == 2) h = 300.0f;
    if (fileiras[r].formatoColecao == 3) h = 270.0f;
    if (fileiras[r].formatoColecao == 4) h = 203.0f;
  }
  return h * escalaFil(r);
}
// TOTAL height the row takes up: the art plus the label block, when it
// exists. Without adding the label here, the next row rises over the text —
// it was the same defect the row title had already had over the cards.
static float alturaTotalFil(int r) {
  return alturaFil(r) + (temRotulo(fileiras[r].tipo) ? NV_POSTER_COPY_H : 0.0f);
}
static float passoFil(int r)       { return larguraFil(r) + gapDe(fileiras[r].tipo); }

static int formatoCapaColecao(float aspecto) {
  if (aspecto < 0.85f) return 1;  // foto ou cartaz em pe
  if (aspecto < 1.25f) return 2;  // arte quase quadrada
  if (aspecto < 1.5f) return 3;  // capa 4:3
  return 4;                       // banner 16:9
}

// The account supplies the cover URL, but not its dimensions. The cache finds
// out the aspect ratio when the first decode finishes; only then does the row
// choose its frame. All folders of a group use the same cover style, while
// groups like Directors and What's New can use different styles. The decision
// stays stable during navigation so the scroll doesn't change on every poster.
static void atualizarFormatoColecoes(void) {
  for (int r = 0; r < nFileiras; r++) {
    Fileira *s = &fileiras[r];
    if (s->tipo != FILEIRA_CATALOGOS || s->formatoColecao) continue;
    // Only the covers in the horizontal window are usually in the cache. A
    // profile restored at column 20 won't have cover 0 loaded in this session.
    int primeiro = (int)(scrollX[r] / passoFil(r));
    if (primeiro < 0) primeiro = 0;
    if (primeiro >= s->n) primeiro = s->n - 1;
    int limite = primeiro + 8 < s->n ? primeiro + 8 : s->n;
    for (int c = primeiro; c < limite; c++) {
      const ColFolder *pasta = col_folder(s->folders[c]);
      float aspecto = pasta && pasta->cover[0] ? tex_aspecto(pasta->cover) : 0.0f;
      if (aspecto < 0.05f) continue;
      float passoAntigo = passoFil(r);
      s->formatoColecao = formatoCapaColecao(aspecto);
      // Keeps the column visible if the person was already scrolling when the cover
      // arrived; the spring takes on the new width in the next frame.
      scrollX[r] *= passoFil(r) / passoAntigo;
      velX[r] = 0.0f;
      break;
    }
  }
}

// HOW MUCH THE FOCUSED CARD EXCEEDS THE BOX AT REST, on the RIGHT (#103).
//
// The horizontal scroll target measured the resting card and added only half
// of the focus scale. The other two portions were missing, and the symptom
// was the one in the issue's photo: with focus at the end of the row the card
// grows, touches the edge and is cut off — the row doesn't move enough for it
// to fit WHOLE.
//
// The three portions, in the same computations the drawing does down below:
//
//   SCALE    lw*(esc-1)/2. These are escalaDe's 6%: on a 322 px poster, 9.7 px
//            on each side. IS ZERO with the focus border on — there focus is
//            marked by the ring and the card doesn't grow (see escalaDe).
//
//   OPENING  (w - lw*esc). With `expandir_poster` the card at rest becomes
//            16:9 from the center and, since the neighbor is PUSHED, the growth
//            is all to the right. On a 322x483 poster the open one measures
//            483*1.06*16/9 = 910 px against 341 px closed: 569 px extra,
//            FIVE TIMES the 104 px of NV_HOME_SAFE_RIGHT. This was the portion
//            missing in the photo — the card cut off there is open, not just
//            grown.
//
//   RING     NV_ANEL_FOCO, 4 px OUTSIDE the art, and it only exists precisely
//            when the scale is zero. With the old computation the row with the
//            border on reserved NOTHING.
//
// `abre` is the frame's expAbre (0 closed, 1 open) — it enters as a parameter
// instead of being read from the static so this function stays pure and the
// layout test can charge for the open card without touching the expansion clock.
static float sobraDireitaFoco(int r, float abre) {
  float lw  = larguraFil(r);
  float esc = 1.0f + escalaDe(fileiras[r].tipo);
  float w   = lw * esc;
  if (abre > 0.0f)
    w += (alturaFil(r) * esc * NV_EXP_ASPECTO - lw * esc) * abre;
  return (w - lw * esc) * 0.5f + w * 0.5f - lw * 0.5f
       + (ajustes_borda_foco() ? NV_ANEL_FOCO : 0.0f);
}

// Target of the row `r`'s horizontal scroll with column `col` in focus, from
// the scroll `atual`. Separated from home_atualizar because it is IT that #103
// got wrong, and a test without a window can't call the whole update loop (it
// drags the trailer, sync and SDL along with it).
static float alvoScrollFil(int r, int col, float atual, float abre) {
  float passo = passoFil(r);
  float esq   = (float)col * passo;
  float dir   = esq + larguraFil(r);
  float util  = NV_TELA_W - ajustes_conteudo_x() - NV_HOME_SAFE_RIGHT;
  float folga = sobraDireitaFoco(r, abre);
  float alvo  = atual;
  if (dir + folga - alvo > util) alvo = dir + folga - util;
  // The left gets the SAME slack: without it the focused card in the first
  // visible column rests its resting box on the margin and what grows (or the
  // ring) ends up under the sidebar. At column 0 the target is negative and
  // the clamp below returns it to zero, which is the row's usual start.
  if (esq - folga - alvo < 0.0f) alvo = esq - folga;
  if (alvo < 0) alvo = 0;
  return alvo;
}

// FilTipo (choice in Settings) -> TipoFileira (shape the drawing knows). The
// translation lives here because this is the only file that knows what each
// shape measures; fileiras.h can't include home.h without closing a header cycle.
static TipoFileira tipoDaEscolha(int t) {
  switch (t) {
    case FIL_TIPO_CARTAZ:   return FILEIRA_NORMAL;
    case FIL_TIPO_DESTAQUE: return FILEIRA_DESTAQUE;
    case FIL_TIPO_DESTAQUE_QUADRADO: return FILEIRA_DESTAQUE_QUADRADO;
    case FIL_TIPO_COLECAO:  return FILEIRA_COLECAO;
    case FIL_TIPO_SERVICO:  return FILEIRA_SERVICO;
    default:                return FILEIRA_TOP10;
  }
}

// --- WHERE THE PERSON WAS ON THE HOME ---------------------------------------
//
// WITHIN THE SESSION, and only within it. Going to the detail and back,
// switching profile, poking at Settings or receiving one more catalog from the
// network returns the person to the column and scroll they were at; CLOSING
// THE APP returns nothing, and the rows reopen on the first poster.
//
// The defect this fixes is number 2, and it is the only one that remained:
// `colunaLembrada[]` DIED ON EVERY REPUBLICATION. focus_iniciar does
// `memset(f, 0, sizeof *f)`, and the reassembly only returned `fileira` and
// `coluna`. After any republication — network catalog arriving (there are ~16
// in the first seconds), a change in Settings, end of playback — going down
// and up a row landed on column 0 instead of the remembered column. It is
// exactly the defect that the comment at the top of focus.h says the structure
// exists to avoid.
//
// WHAT WENT AWAY FROM HERE, and why it doesn't come back (#95): there was a
// `home-pos.txt` that saved the column and scroll of EACH row and returned
// them on the next startup. The report was direct — "I would expect the row to
// start from the first tile again after restarting the app" — and there is no
// useful middle ground: the only thing that file carried was exactly the
// column that startup must forget. With it went also the "pending read" guard
// scattered through the keyboard and the 1.2 s rest clock that existed only to
// avoid writing a file per D-pad movement — there is nothing left to write.
//
// DO NOT ADD A SETTING to choose between the two. The issue asks for the
// behavior, not the option, and a switch here would bring back the whole file
// (reading, matching by set, writing at rest) to serve the side nobody asked for.
//
// THE KEY, NEVER THE INDEX. `colunaLembrada[]` and `scrollX[]` are indexed by
// row INDEX, and the index survives nothing: the order comes from
// art/fileiras.txt and from Settings, a new row enters in the middle, the
// limit cuts the end. Storing by index would return column 11 of "Continuar
// assistindo" into "Oscars 2026". Every line here is matched by key.

// One row, the way the position knows it. `scrollX` as an INTEGER on purpose:
// sub-pixel scroll isn't information — it is what survived from the text
// format the file used to have.
typedef struct { char chave[192]; char itemId[64]; char itemTipo[8]; int coluna; int scrollX; } HomePos;

// LIVE SNAPSHOT: taken at the start of sincronizarFileiras, returned at the
// end. It is what fixes the defect above. static and not stack for the same
// reason as the `arranjo` further down: it is ~6.5 KB and the function already
// carries two arrays of that size. Only the drawing thread touches this.
static HomePos posViva[MAX_FIL];
static int     nPosViva;
static char    posVivaFoco[192];
static int     posVivaCol;

static const HomePos *posAchar(const HomePos *t, int n, const char *chave) {
  int i;
  if (!chave || !chave[0]) return NULL;
  for (i = 0; i < n; i++) if (!strcmp(t[i].chave, chave)) return &t[i];
  return NULL;
}

// "Retomar agora" (Resume now) STAYS OUT of all of this. It doesn't come from
// the catalog: it is born from a session interrupted in this run (retomarIndice
// is static, not saved) and disappears on its own. Including it in the saved
// set would make the match fail whenever the person closed the app right after
// watching something — exactly the time when reopening in the same place
// matters most.
static int posIgnora(const char *chave) {
  return !chave[0] || !strcmp(chave, "last_session");
}

static void posCapturar(void) {
  int r, antigoN = nPosViva;
  HomePos antigo[MAX_FIL];
  char antigoFoco[192];
  memcpy(antigo, posViva, sizeof antigo);
  snprintf(antigoFoco, sizeof antigoFoco, "%s", posVivaFoco);
  nPosViva = 0;
  posVivaFoco[0] = 0;
  posVivaCol = 0;
  for (r = 0; r < nFileiras && nPosViva < MAX_FIL; r++) {
    HomePos *p;
    if (posIgnora(fileiras[r].chave)) continue;
    p = &posViva[nPosViva++];
    snprintf(p->chave, sizeof p->chave, "%s", fileiras[r].chave);
    // The focus column is the NEWER of the two: colunaLembrada[r] is only written
    // when focus LEAVES row r, so for the focused row it is behind by a whole
    // crossing.
    p->coluna  = (r == foco.fileira) ? foco.coluna : foco.colunaLembrada[r];
    // For a row that isn't in focus, the last known ID is more reliable than the
    // index: the incremental publication may have already swapped the catalog
    // block by the time this snapshot is captured.
    { int a, idx = fileiraItemIndice(&fileiras[r], p->coluna);
      const CatItem *it = cat_item(idx);
      p->itemId[0] = p->itemTipo[0] = 0;
      for (a = 0; a < antigoN; a++)
        if (!strcmp(antigo[a].chave, p->chave) && antigo[a].itemId[0]) {
          if (r != foco.fileira || !strcmp(antigoFoco, p->chave)) {
            snprintf(p->itemId, sizeof p->itemId, "%s", antigo[a].itemId);
            snprintf(p->itemTipo, sizeof p->itemTipo, "%s", antigo[a].itemTipo);
            break;
          }
        }
      if (!p->itemId[0] && it) {
        snprintf(p->itemId, sizeof p->itemId, "%s", it->imdb);
        snprintf(p->itemTipo, sizeof p->itemTipo, "%s", it->tipo);
      }
    }
    p->scrollX = (int)(scrollX[r] + 0.5f);
  }
  if (foco.fileira >= 0 && foco.fileira < nFileiras
      && !posIgnora(fileiras[foco.fileira].chave)) {
    snprintf(posVivaFoco, sizeof posVivaFoco, "%s", fileiras[foco.fileira].chave);
    posVivaCol = foco.coluna;
  }
}

// Returns the index that got the focus, or -1 if the saved key isn't on screen
// — and in that case NOTHING is moved: focus stays where focus_iniciar left
// it, at (0,0). Positioning on a neighbor by approximation would be worse than
// not restoring: the person would think they had returned to the right place.
static int posAplicarTabela(const HomePos *t, int n,
                            const char *chFoco, int colFoco) {
  int r, achou = -1;
  for (r = 0; r < nFileiras; r++) {
    const HomePos *p = posAchar(t, n, fileiras[r].chave);
    int c;
    if (!p) continue;
    c = p->coluna;
    // During the session the item is the primary identity: an incremental
    // response may insert/remove cards within the same key without shifting
    // focus to another title. Column remains a fallback for the case where the
    // item legitimately left the catalog.
    //
    // COLUMN 0 FOLLOWS NO ITEM (#95, "It's back" in 1.4.3). A row at column 0
    // is a row nobody walked: its place is the START, whatever item is there.
    // Following the ID was the defect: startup first assembles with the cache
    // (yesterday's list) and then with the network, and the first item of
    // yesterday in a list that reorders every day (Top 100, trending) is today
    // at column 3 or 4 — the remembered column went along, and going down to
    // the row landed on the 3rd/4th poster after reopening the app.
    if (p->itemId[0] && p->coluna > 0) {
      int q;
      for (q = 0; q < fileiras[r].n; q++) {
        int idx = fileiraItemIndice(&fileiras[r], q);
        const CatItem *it = cat_item(idx);
        if (it && !strcmp(it->imdb, p->itemId) &&
            !strcmp(it->tipo, p->itemTipo)) { c = q; break; }
      }
    }
    // The row may have shrunk between one publication and another, or between
    // yesterday and today.
    if (c >= foco.nColunas[r]) c = foco.nColunas[r] - 1;
    if (c < 0) c = 0;
    foco.colunaLembrada[r] = c;
    scrollX[r] = (float)p->scrollX;
  }
  if (chFoco && chFoco[0])
    for (r = 0; r < nFileiras; r++)
      if (!strcmp(fileiras[r].chave, chFoco)) { achou = r; break; }
  if (achou >= 0) {
    int c = colFoco;
    const HomePos *pf = posAchar(t, n, chFoco);
    // Same rule as above: focus on the first poster stays on the first poster.
    if (pf && pf->itemId[0] && colFoco > 0) {
      int q;
      for (q = 0; q < fileiras[achou].n; q++) {
        int idx = fileiraItemIndice(&fileiras[achou], q);
        const CatItem *it = cat_item(idx);
        if (it && !strcmp(it->imdb, pf->itemId) &&
            !strcmp(it->tipo, pf->itemTipo)) { c = q; break; }
      }
    }
    if (c >= foco.nColunas[achou]) c = foco.nColunas[achou] - 1;
    if (c < 0) c = 0;
    foco.fileira = achou;
    foco.coluna  = c;
    foco.colunaLembrada[achou] = c;
    // `focoHero` IS NOT TURNED OFF HERE. This table is the SESSION's, and it is
    // reapplied on each of the ~16 republications at startup: erasing the
    // highlight here would make the home leave it on its own as soon as the
    // second catalog arrived from the network. Nothing is lost — `foco` stays
    // where the table put it, and the first tap down lands there, with the row
    // already scrolled.
  }
  return achou;
}

static void homeMarcarURL(const char *url, float largura) {
  if (!url || (strncmp(url, "http://", 7) && strncmp(url, "https://", 8))) return;
  tex_cache_marcar_larg(NV_CACHE_ARTE_GRUPO_HOME, url, largura, 1, 0);
}

static void homeAtualizarReferenciasArte(void) {
  int r, i;
  cachearte_limpar_referencias_grupo(NV_CACHE_ARTE_GRUPO_HOME);
  for (r = 0; r < nFileiras; r++) {
    int limite = fileiras[r].n < 8 ? fileiras[r].n : 8;
    float largura = larguraFil(r);
    for (i = 0; i < limite; i++) {
      int idx = fileiraItemIndice(&fileiras[r], i);
      const CatItem *it = cat_item(idx);
      if (!it) continue;
      homeMarcarURL(it->poster, largura);
      homeMarcarURL(it->logo, largura * 0.65f);
      homeMarcarURL(it->backdrop, largura);
    }
  }
  // Pin the actual source selected for the large hero request, which can use a
  // different backdrop URL and resolution from the row card.
  heroSetGarantir();
  for (i = 0; i < heroSetN; i++)
    homeMarcarURL(arte_por_identidade(heroSet[i], 2), NV_TELA_W);
  cachearte_estatisticas_pedir();
}

int home_iniciar(const char *dirArte) {
  extras_carregar(dirArte);
  col_carregar(dirArte);
  badges_carregar(dirArte);
  cat_carregar(dirArte);
  // The LAST session's cache goes on top of the package's catalog, before any
  // network. If it doesn't exist (first run) or is from another build, we go
  // on with the package's, as it always was.
  if (cat_ler_cache(dirArte)) {
    // The cache may have stored the old row with Cinemeta text. The other
    // catalogs open immediately, but Continue watching only comes back when
    // this account's addon metadata is ready.
    for (int r = 0; r < cat_n_fileiras(); r++) {
      const CatFileira *f = cat_fileira(r);
      if (f && !strcmp(f->chave, "continue_watching")) {
        cat_trocar_continuar(NULL, 0);
        break;
      }
    }
    marco("catalogo do cache na tela");
  }
  carregaDir(dirArte, bd, &nBd, NULL);
  carregaDir(dirArte, pst, &nPst, "poster");
  if (!nBd) { printf("home: nenhum backdrop em %s\n", dirArte); return 0; }
  if (!nPst) { printf("home: sem posters retrato, Top 10 usara backdrop\n"); }

  // THE HOME OPENS ON THE HIGHLIGHT. This is where the note lived saying the
  // hero is informational and navigation starts at the first row — it stopped
  // being true: it receives focus, moves sideways and has a button. Row 0
  // remains the first step BELOW it, and posAplicarTabela turns this state off
  // when there is a position from yesterday to restore.
  focoHero = 1;
  int cols[MAX_FIL];
  for (int i = 0; i < nFileiras; i++)
    cols[i] = fileiras[i].n + (fileiras[i].verTudo ? 1 : 0);
  focus_iniciar(&foco, nFileiras, cols);
  // NOTHING IS READ FROM DISK HERE (#95). The home opens on the highlight and
  // each row opens on the first poster; what the session remembers is born in
  // posCapturar, in the first reassembly.
  heroTrocaEm = SDL_GetTicks() + NV_HERO_INTERVALO_MS;
  printf("home: %d backdrops, %d posters, %d fileiras\n", nBd, nPst, nFileiras);
  return 1;
}

void home_evento(const SDL_Event *e) {
  if (e->type == SDL_QUIT) { sair = 1; return; }

  // HOLDING OK OPENS THE POSTER'S MENU.
  //
  // The time is only known when the key goes UP, so the KEYUP has to be seen
  // — and it was discarded right below, along with every event that wasn't a
  // KEYDOWN. The title screen already uses this same measure (NV_HOLD_MS) to
  // separate "Reproduzir" (Play) from "choose source".
  { SDL_Keycode kk = e->key.keysym.sym;
    int ehOk = (kk == SDLK_RETURN || kk == SDLK_KP_ENTER || kk == SDLK_SPACE);
    if (e->type == SDL_KEYDOWN && ehOk) {
      if (!okPressionando) {
        okPressionando = 1;
        okLongDisparado = 0;
        okConsumirSoltura = 0;
        okDesde = SDL_GetTicks();
      }
      return;
    } else if (e->type == SDL_KEYUP && ehOk) {
      // RELEASING WITHOUT HAVING PRESSED HERE IS NOT A CLICK — the same guard that
      // detail.c already has, and that was missing on this screen.
      //
      // The sidebar decides on KEYDOWN (menu.c: escolher()) and closes right
      // there. The KEYUP of the SAME tap arrives when menu_aberto() is already
      // 0, and app.c's router then hands it to the home — which opened the
      // focused card. Choosing "Trocar de usuário" (Switch user) in the footer,
      // the effect was that of issue #8: the app went to the profiles screen
      // and, on returning to the home, the pending open request that was left
      // fired and "opened a random Continue watching movie". It applies to every
      // sidebar item, and the same goes for the OK that closes any sheet drawn
      // above the home.
      if (!okPressionando) { okDesde = 0; okHold = 0.0f; return; }
      if (okConsumirSoltura) {
        okConsumirSoltura = 0;
        okDesde = 0;
        okPressionando = 0;
        okHold = 0.0f;
        return;
      }
      Uint32 dur = okDesde ? SDL_GetTicks() - okDesde : 0;
      // THE HIGHLIGHT RESPONDS TO OK BEFORE THE ROWS. A short tap opens the title's
      // page; holding opens the poster's menu, as on any card.
      if (focoHero) {
        okDesde = 0; okPressionando = 0; okLongDisparado = 0; okHold = 0.0f;
        if (dur >= NV_HOLD_MS) ctx_abrir(heroAtual);
        else pedidoAbrir = 1;
        return;
      }
      int noVerTudo = (foco.fileira >= 0 && foco.fileira < nFileiras &&
                       fileiras[foco.fileira].verTudo &&
                       foco.coluna == fileiras[foco.fileira].n);
      okDesde = 0;
      okPressionando = 0;
      okLongDisparado = 0;
      okHold = 0.0f;
      if (foco.fileira < 0 || foco.fileira >= nFileiras) return;
      if(fileiras[foco.fileira].tipo==FILEIRA_TOP10 && fileiras[foco.fileira].stackN) {
        Fileira *s=&fileiras[foco.fileira];
        s->n=s->stackN<10?s->stackN:10;
        s->stackN=0;s->verTudo=1;
        foco.coluna=0;foco.colunaLembrada[foco.fileira]=0;
        foco.nColunas[foco.fileira]=s->n+1;
        return;
      }
      if(fileiras[foco.fileira].tipo==FILEIRA_SOCIAL && fileiras[foco.fileira].ini<0) {
        pedidoSocial=1;return;
      }
      if(fileiras[foco.fileira].tipo==FILEIRA_SOCIAL) {
        const CatItem *ci=cat_item_exato(fileiraItemIndice(&fileiras[foco.fileira], foco.coluna));
        if(ci){pessoaSocial=*ci;pedidoPessoaSocial=1;}return;
      }
      if (fileiras[foco.fileira].tipo == FILEIRA_CATALOGOS) {
        if (foco.coluna >= 0 && foco.coluna < fileiras[foco.fileira].n) {
          vertudo_colecao(col_folder(fileiras[foco.fileira].folders[foco.coluna]));
        }
      } else if (noVerTudo) {
        if (fileiraEhCanal(&fileiras[foco.fileira])) {
          pedidoGuia = 1; guiaId[0] = 0;
        } else {
          vertudo_abrir(fileiras[foco.fileira].base, fileiras[foco.fileira].catTipo,
                        fileiras[foco.fileira].catId, fileiras[foco.fileira].titulo);
        }
      } else if (dur >= NV_HOLD_MS) {
        ctx_abrir(fileiraItemIndice(&fileiras[foco.fileira], foco.coluna));
      } else if (fileiraEhCanal(&fileiras[foco.fileira])) {
        // OK on a channel card opens the guide focused on it — the channel has no
        // detail page that helps: there are no episodes, cast or "about".
        const CatItem *ci = cat_item_exato(fileiraItemIndice(&fileiras[foco.fileira], foco.coluna));
        pedidoGuia = 1;
        snprintf(guiaId, sizeof guiaId, "%s", ci ? ci->imdb : "");
      } else {
        // OK on a resume card PLAYS from where it stopped when the setting asks for
        // it (issue #93): abrirTitulo followed by detail_pedir_reproduzir lands
        // on the same path as the Reproduzir (Play) button. With the "poster"
        // style the CW row becomes FILEIRA_NORMAL, so the KEY is what
        // identifies it; "Retomar agora" (FILEIRA_RETORNO) always responds this
        // way, because its card is already an invitation to play. Holding OK
        // still opens the menu — the NV_HOLD_MS branch above doesn't even get here.
        const Fileira *fl = &fileiras[foco.fileira];
        // "Proximos episodios" (Next episodes) (issue #127) does NOT play: the episode
        // hasn't aired yet, and no addon has a source for it. OK opens the page.
        if (ajustes_cw_ok_toca() && strcmp(fl->chave, "upcoming_section") &&
            (fl->tipo == FILEIRA_CONTINUE || fl->tipo == FILEIRA_RETORNO ||
             !strcmp(fl->chave, "continue_watching")))
          pedidoTocar = 1;
        else
          pedidoAbrir = 1;
      }
      return;
    } }

  if (e->type != SDL_KEYDOWN) return;
  SDL_Keycode k = e->key.keysym.sym;
#ifdef __APPLE__
  // Running on the Mac, Back on the home does NOT close: closing the window in
  // the middle of a test costs a recompile and reopen. On the device it exits
  // the app, as it should.
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE) return;
  if (k == SDLK_q) { sair = 1; return; }
#else
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK) {
    // ONE TAP DOES NOT CLOSE THE APPLICATION.
    //
    // The report: "on the home, if I press back, on LG it closes the app and on
    // Tizen it freezes". It did close — it was a direct `sair = 1`, on the
    // first tap, with no warning at all. On a TV, Back is the most-used key for
    // undoing, and losing the whole session over one extra tap is the worst
    // possible outcome of a corrective gesture.
    //
    // TWO STEPS, which is what the device's other screens do:
    //   1. Outside the top-left corner, Back GOES UP to it. It is the "go back
    //      one level" gesture the owner already expects, and it covers the most
    //      common case (was in the middle of the home and wanted to go back to
    //      the top).
    //   2. Already in the corner, the first Back only ASKS, for 3 s. Only the
    //      second one within the window exits.
    if (!focoHero) {
      // The top-left corner became the HIGHLIGHT: going up to row 0 and stopping
      // there would leave an invisible step between "the top" and "the real
      // top", and the second Back would close the app with the person thinking
      // there was still somewhere to go up.
      focoHero = 1;
      foco.fileira = 0;
      foco.coluna = 0;
      foco.colunaLembrada[0] = 0;
      sairPerguntadoEm = 0;
      return;
    }
    if (!sairPerguntadoEm || SDL_GetTicks() - sairPerguntadoEm > HOME_SAIR_MS) {
      sairPerguntadoEm = SDL_GetTicks();
      return;
    }
    sair = 1;
    return;
  }
#endif
  // OK NO LONGER ACTS ON KEYDOWN. Opening the title there made "holding"
  // impossible: by the time the key came up, the detail had been open for half
  // a second. The whole decision — open, "Ver tudo" (See all) or poster menu —
  // lives in the KEYUP above, which is the only point that knows the DURATION.
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) return;
  heroUltTecla = SDL_GetTicks();
  // THE HIGHLIGHT IS A STEP ABOVE ROW 0, and not a row of the array: its arrows
  // are handled here and don't reach focus_mover.
  if (focoHero) {
    if (k == SDLK_RIGHT) { heroPasso(1); return; }
    if (k == SDLK_LEFT) {
      heroPasso(-1); return;
    }
    if (k == SDLK_DOWN) { focoHero = 0; return; }
    if (k == SDLK_UP) { pedidoMenu = 1; return; }
  } else if (k == SDLK_UP && foco.fileira == 0) {
    focoHero = 1;
    return;
  }
  if (k == SDLK_RIGHT) {
    // The `&&` here was a short-circuit with a side effect: written as
    // `if (fileira == 0 && !focus_mover(...))`, focus_mover was only called
    // ON THE HERO — in any other row the right arrow moved nothing. Move first,
    // decide later.
    (void)focus_mover(&foco, 1, 0);
  } else if (k == SDLK_LEFT) {
    // On the row's first title, left opens the top navigation.
    if (foco.coluna == 0) { pedidoMenu = 1; return; }
    focus_mover(&foco, -1, 0);
  }
  else if (k == SDLK_DOWN)  focus_mover(&foco, 0, 1);
  else if (k == SDLK_UP)    focus_mover(&foco, 0, -1);
}

// Rebuilds the list from the catalog. Called every frame because discovery
// runs on another thread and may swap the catalog at any moment; it exits
// early when nothing changed, so it costs one integer comparison.
static int filsAplicadas = -1;
// Signature of the preferences that CHANGE the row list. Without this,
// turning off "Continuar assistindo" (Continue watching) in Settings only
// took effect after the network swapped the catalog — the `nCat` comparison
// exited early and the row stayed on screen.
static int prefsAplicadas = -1;
static int assinaturaPrefs(void) {
  return (ajustes_cw_ligado() ? 1 : 0)
       | (ajustes_cw_estilo() << 1)
       | (ajustes_posteres_deitados() ? 8 : 0)
       | (ajustes_rotulos_poster() ? 16 : 0)
       // The Ordering (issue #127): "Separar futuros" (Separate upcoming) splits the
       // row in two without discovery publishing anything new when the list is
       // already the same.
       | (ajustes_cw_ordem() << 5);
}

// THE UPCOMING CARDS OF "CONTINUAR ASSISTINDO" with the Ordering set to
// "Separar futuros" (issue #127, see cwordem.h): indices in the catalog, in
// the row's order (the assembly already placed them by premiere). Separated in
// the rows loop and reinserted as "upcoming_section" right below the resume
// row AFTER the arrangement by fil_unir: the row is neither the catalog's nor
// the account's, but a half of the resume row — registering it in fileiras.c
// would put it at the end of the home (a new key goes to the end) and let the
// person separate it from the other half.
static int proxHome[MAX_CARDS], nProxHome;
static void sincronizarFileiras(void) {
  int nCat = cat_n_fileiras(), r, destino = 0;
  int assin = assinaturaPrefs();
  static unsigned ultimaRevisao;
  // SHORT GUARD BY COUNTERS, before the rows' hash. The FNV hash over all the
  // keys/titles/ini/n of each CatFileira is the safety guard (right below) and
  // still exists — this one only avoids computing it when none of the relevant
  // counters changed since the last assembly. Each counter is an integer read
  // under a cheap mutex (fil_revisao, fil_limite, col_revisao) or directly
  // (cat_revisao); cat_revisao is bumped in cat_definir_tudo,
  // cat_trocar_continuar AND cat_republicar_fileiras, covering every path that
  // swaps fils[].
  static unsigned ultCatRev, ultFilRev, ultColRev, ultFilLim, ultCwoRev;
  unsigned catRev = cat_revisao(), filRev = fil_revisao();
  int filLim = fil_limite();
  unsigned colRev = col_revisao();
  // cwo_revisao too: the set of upcoming items can change without the catalog
  // changing (the same list published, only the split different), and the hash
  // below already weighs it.
  unsigned cwoRev = cwo_revisao();
  if (nCat == filsAplicadas && assin == prefsAplicadas &&
      catRev == ultCatRev && filRev == ultFilRev &&
      colRev == ultColRev && filLim == ultFilLim && cwoRev == ultCwoRev &&
      retomarAplicada == retomarRev &&
      ultCatRev) {   // ultCatRev=0: primeira chamada, cai no hash
    ultFilRev = filRev; ultColRev = colRev; ultFilLim = (unsigned)filLim;
    return;
  }
  ultCatRev = catRev; ultFilRev = filRev; ultColRev = colRev; ultFilLim = (unsigned)filLim;
  ultCwoRev = cwoRev;
  unsigned revisao = 2166136261u;
  // The LOCAL choice of rows enters the same signature as the catalog: order,
  // on/off, shape, size and limit change the list as much as a new row from
  // the network. Without this, leaving Settings would leave the home unchanged
  // until discovery's next publication — which is the defect the preferences
  // signature just above exists to not repeat. Two calls per frame, not a
  // scan: fil_revisao and fil_limite read an integer under a mutex.
  revisao = (revisao ^ filRev) * 16777619u;
  revisao = (revisao ^ (unsigned)filLim) * 16777619u;
  // THE COLLECTIONS ENTER THE SIGNATURE. Without this term the home only
  // reassembled when a CATALOG row changed — and the account's collections
  // arrive after the catalog has already settled (sync.c calls
  // col_definir_json and only then asks for the reassembly). Result: the
  // folders existed in memory and didn't make it to the screen until something
  // else touched the catalog.
  //
  // This is what the reporter of #30 worked around by turning a row off and on
  // in Settings: that bumps fil_revisao(), the signature changes, the home
  // reassembles and the collection appears. Closing and reopening returned to
  // the same place.
  revisao = (revisao ^ colRev) * 16777619u;
  // What the assembly published as upcoming (issue #127): it only weighs in on
  // "Separar futuros", but it is an integer — cheaper to always ask than to branch.
  revisao = (revisao ^ cwo_revisao()) * 16777619u;
  for (r = 0; r < nCat; r++) {
    const CatFileira *cf = cat_fileira(r);
    if (!cf) break;
    for (const unsigned char *s = (const unsigned char *)cf->chave; *s; s++)
      revisao = (revisao ^ *s) * 16777619u;
    for (const unsigned char *s = (const unsigned char *)cf->titulo; *s; s++)
      revisao = (revisao ^ *s) * 16777619u;
    revisao = (revisao ^ (unsigned)cf->ini) * 16777619u;
    revisao = (revisao ^ (unsigned)cf->n) * 16777619u;
    // The row may keep the same key/window while the incremental feed inserts or
    // replaces items. The displayed identity also takes part in the revision so
    // that focus is remapped by ID, and not by the old column.
    for (int ci = 0; ci < cf->n; ci++) {
      const CatItem *it = cat_item(cf->ini + ci);
      if (it) for (const unsigned char *s = (const unsigned char *)it->imdb; *s; s++)
        revisao = (revisao ^ *s) * 16777619u;
    }
  }
  if (nCat < 1 || (nCat == filsAplicadas && assin == prefsAplicadas
      && revisao == ultimaRevisao && retomarAplicada == retomarRev)) return;
  // Store the state by key: inserting the hub must not transfer the horizontal
  // scroll from one row to another.
  //
  // TAKEN BEFORE the loop below, which overwrites fileiras[]: after it there is
  // no way to know which row focus was in. posCapturar takes the focus key, the
  // column, the WHOLE `colunaLembrada[]` and the scrollX — before it only the
  // focus key, the column and the scrollX went out, and it was the absence of
  // colunaLembrada that made the column memory die on every republication.
  posCapturar();
  Fileira antigas[MAX_FIL];
  int nAntigas = nFileiras;
  memcpy(antigas, fileiras, sizeof antigas);
  int temDestaque = 0;
  int destaqueIndice = -1;
  nProxHome = 0;
  for (r = 0; r < nCat && destino < MAX_FIL - 1; r++) {
    const CatFileira *cf = cat_fileira(r);
    if (!cf) break;
    // `continueWatchingEnabled: false` takes the row off the home entirely — it
    // doesn't empty it, it removes it. It is what renderModernHomeLayout does
    // when computeContinueWatchingRenderState returns the row disabled.
    if (!strcmp(cf->chave, "continue_watching") && !ajustes_cw_ligado()) continue;
    // The friends row was removed from the Home. An old snapshot may still
    // contain the key until the next catalog assembly.
    if (!strcmp(cf->chave, "social_activity")) continue;
    // The row may be republished after an assembly in which the highlight used
    // composite indices. Clearing the mark prevents an ordinary row from
    // silently inheriting the indices of that earlier assembly.
    fileiras[destino].usaItens = 0;
    snprintf(fileiras[destino].titulo, sizeof fileiras[destino].titulo, "%s", cf->titulo);
    // "Continuar assistindo" is the only landscape one: it is the profile's
    // `continueWatchingCardStyle: "card"`. Everything else is a 2:3 poster.
    // `continueWatchingCardStyle`: "card" and "largo" (wide) draw landscape,
    // "poster" uses the same 2:3 as the other rows. It is the preference, not
    // the row's type, that decides the shape.
    fileiras[destino].tipo = (!strcmp(cf->chave, "continue_watching")
                              && ajustes_cw_estilo() != 2)
                           ? FILEIRA_CONTINUE : perfilCatalogo(cf->titulo);
    if (!strcmp(cf->chave, "continue_watching")) {
      if (ajustes_cw_estilo() == 2) fileiras[destino].tipo = FILEIRA_NORMAL;
    } else if (!temDestaque && cf->n > 0 && cf->base[0] && cf->catId[0]) {
      fileiras[destino].tipo = FILEIRA_DESTAQUE;
      temDestaque = 1;
      destaqueIndice = destino;
    }
    // MAX_CARDS - 1: the last column belongs to the "Ver tudo" card. Without
    // reserving it, a full row would push the card out of the animation array.
    fileiras[destino].n   = cf->n > 12 ? 12 : cf->n;
    // ONE EXTRA COLUMN: the "Ver tudo" card at the end. Only on a row that came
    // from an addon CATALOG — "Continuar assistindo" and the Trakt lists have
    // no continuation to request (the base is empty on them).
    // A catalog may validly answer empty. We keep the row's title as a visible
    // state, but don't invent a "Ver tudo" card with no item to represent the
    // query.
    fileiras[destino].verTudo = (cf->n > 0 && cf->base[0] && cf->catId[0]) ? 1 : 0;
    snprintf(fileiras[destino].base,  sizeof fileiras[destino].base,  "%s", cf->base);
    snprintf(fileiras[destino].catId, sizeof fileiras[destino].catId, "%s", cf->catId);
    snprintf(fileiras[destino].catTipo, sizeof fileiras[destino].catTipo, "%s", cf->tipo);
    fileiras[destino].ini = cf->ini;
    if (!strcmp(cf->chave, "continue_watching") && ajustes_cw_ordem() == CWO_SEPARAR) {
      Fileira *cw = &fileiras[destino];
      int c, nm = 0;
      for (c = 0; c < cw->n && nProxHome < MAX_CARDS; c++) {
        int idx = cf->ini + c;
        const CatItem *it = cat_item(idx);
        if (it && cwo_e_futuro(it->imdb)) proxHome[nProxHome++] = idx;
        else cw->itens[nm++] = idx;
      }
      if (nProxHome) { cw->usaItens = 1; cw->n = nm; }
    }
    snprintf(fileiras[destino].chave, sizeof fileiras[destino].chave,
             "%s", cf->chave);
    destino++;
  }
  // A THIRD OPTION ON THE HIGHLIGHT. The main source remains the first row
  // chosen by the account; when it has only two titles, the third position
  // comes from the next catalog that has already been loaded. That way the
  // card is real and comparable to the others (its own art, logo and
  // metadata), without fabricating a placeholder or changing the order of the
  // original rows.
  if (destaqueIndice >= 0 && destaqueIndice < destino &&
      fileiras[destaqueIndice].n < DESTAQUE_OPCOES) {
    Fileira *d = &fileiras[destaqueIndice];
    int baseN = d->n;
    int c, r;
    for (c = 0; c < baseN && c < MAX_CARDS; c++) d->itens[c] = d->ini + c;
    d->usaItens = 1;
    for (r = destaqueIndice + 1;
         r < destino && d->n < DESTAQUE_OPCOES; r++) {
      Fileira *fonte = &fileiras[r];
      if (!fonte->base[0] || !fonte->catId[0]) continue;
      for (c = 0; c < fonte->n && d->n < DESTAQUE_OPCOES; c++) {
        int idx = fonte->ini + c;
        int repetido = 0, k;
        if (idx < 0 || idx >= cat_n()) continue;
        for (k = 0; k < d->n; k++)
          if (d->itens[k] == idx) { repetido = 1; break; }
        if (repetido) continue;
        d->itens[d->n++] = idx;
      }
    }
  }
  if (col_n()) {
    // COLLECTION GROUPS go in at the end, in the order the account declared them.
    // The home's order is the order the person chose in the account (catordem)
    // or on the TV (fil_unir); this list only ADDS what the account has and
    // the home doesn't show yet. No fixed table reorders on top.
    for(int i=0;i<col_n() && destino<MAX_FIL;i++) {
      const ColFolder *folder=col_folder(i);
      int grupoVisto=0;
      if(!folder||!folder->group[0])continue;
      for(int j=0;j<destino;j++) {
        char chave[192];col_chave_grupo(folder->group,chave,sizeof chave);
        if(!strcmp(fileiras[j].chave,chave)){grupoVisto=1;break;}
      }
      if(grupoVisto)continue;
      { Fileira v={0};
        v.n=col_grupo(folder->group,v.folders,MAX_CARDS);
        if(!v.n)continue;
        v.tipo=FILEIRA_CATALOGOS;
        col_chave_grupo(folder->group,v.chave,sizeof v.chave);
        snprintf(v.titulo,sizeof v.titulo,"%s",folder->group);
        fileiras[destino++]=v;
      }
    }
  }
  // SHAPE AND SIZE CHOSEN PER ROW (legacy local preferences).
  // Applied HERE, before the Top 10 normalization right below: whoever chooses
  // "Top 10" expects the stack with the ranking, and it comes out of that
  // loop. After it, the same choice would become a row of 212 px posters — the
  // setting would seem to have no effect.
  for(int i=0;i<destino;i++) {
    int t = fil_tipo(fileiras[i].chave);
    fileiras[i].escala = fil_escala(fileiras[i].chave);
    if (t != FIL_TIPO_AUTO) fileiras[i].tipo = tipoDaEscolha(t);
  }
  for(int i=0;i<destino;i++) {
    Fileira *s=&fileiras[i];s->stackN=0;
    if(s->tipo==FILEIRA_TOP10 && s->base[0] && s->catId[0]) {
      s->stackN=s->n;s->n=1;s->verTudo=0;
    }
  }
  // A return from the player is context, not catalog: it enters above the rows
  // and disappears when there is no incomplete session. It doesn't duplicate
  // data or hit the network; it points to the item the player just updated in
  // memory.
  if (retomarId[0]) retomarIndice = cat_indice_por_imdb(retomarId);
  if (retomarIndice >= 0 && destino < MAX_FIL) {
    memmove(fileiras + 1, fileiras, sizeof(Fileira) * (size_t)destino);
    memset(&fileiras[0], 0, sizeof fileiras[0]);
    snprintf(fileiras[0].titulo, sizeof fileiras[0].titulo, "Retomar agora");
    snprintf(fileiras[0].chave, sizeof fileiras[0].chave, "last_session");
    fileiras[0].tipo = FILEIRA_RETORNO;
    fileiras[0].ini = retomarIndice; fileiras[0].n = 1;
    destino++;
  }
  // --- LOCAL CHOICE: registry, order, hiding and LIMIT -----------------------
  //
  // WHY HERE AND NOT IN DISCOVERY. Discovery already cuts what it will REQUEST
  // from the network (fewer rows = fewer GETs, and that is where the limit
  // saves real work), but it doesn't know the final list: the friends feed,
  // the collection groups and "Retomar agora" are born here. The limit the
  // person sees must apply to what the screen draws, so the final cut is at
  // this point — and it is a cut on the LIST, not on the drawing: an invisible
  // row that was drawn would keep costing frame time.
  //
  // Cutting the list is safe for focus and scroll because both are found again
  // by KEY further down, never by index.
  {
    // static, and not stack: it is ~35 KB and this function already carries two
    // arrays of that size (antigas, orig). Runs only on the drawing thread.
    static Fileira arranjo[MAX_FIL];
    const char *ch[MAX_FIL], *ti[MAX_FIL];
    int ord[MAX_FIL], q, k, w = 0, lim = fil_limite();
    for (q = 0; q < destino; q++) {
      // IT ALSO REGISTERS WHAT WILL BE LEFT OUT below. It is the registry that lets
      // the Settings screen TURN BACK ON a disabled row: once disabled, it no
      // longer exists either here or in cat_fileira(), and without the list of
      // known rows turning it off would be irreversible from the TV.
      // Empty addon: whoever knows its name is discovery, which registers the
      // same key with it (the first to know fills it in). From here come the
      // catalog's TYPE and the COUNT, which only exist after the row is built.
      if (strcmp(fileiras[q].chave, "last_session")) {
        // A COLLECTION GROUP carries the dominant addon's name, so the rows screen
        // groups it together with that addon's catalogs ("keep rows and
        // collections grouped by addon"). Mixed or without an addon it stays ""
        // and the screen labels it "Colecao" (Collection).
        const char *addonNome = "";
        if (!strncmp(fileiras[q].chave, "collection_", 11)) {
          char id[96];
          if (col_grupo_addon(fileiras[q].titulo, id, sizeof id))
            addonNome = addons_nome_por_id(id);
        }
        fil_registrar(fileiras[q].chave, fileiras[q].titulo,
                      addonNome, fileiras[q].catTipo, fileiras[q].n);
      }
      ch[q] = fileiras[q].chave;
      ti[q] = fileiras[q].titulo;
    }
    fil_gravar_registro();
    // The Settings list now mirrors THIS order as long as nobody has reordered.
    // Without this, the first move in Settings reshuffled the whole home
    // instead of moving one row — see fil_espelhar_ordem. The title goes along
    // so that the key rescued from a full table doesn't show itself.
    fil_espelhar_ordem(ch, ti, destino);
    // "Retomar agora" (Resume now) is player context, not a catalog row: it stays
    // pinned at the top, outside the order and outside the on/off. It appears
    // because of an interrupted session and disappears on its own; letting the
    // person move or turn off a row they don't control would be a phantom setting.
    if (destino > 0 && !strcmp(fileiras[0].chave, "last_session"))
      arranjo[w++] = fileiras[0];
    q = fil_unir(ch, destino, ord, MAX_FIL);
    for (k = 0; k < q && w < MAX_FIL; k++) {
      Fileira *f = &fileiras[ord[k]];
      int j, repetida = 0;
      if (!strcmp(f->chave, "last_session")) continue;
      if (fil_oculta(f->chave)) continue;
      // ONE ROW PER KEY (issue #127, "Proximos episodios" duplicated on the
      // owner's C9). The key is the row's identity everywhere else — focus,
      // scroll, registry, order —, and two with the same key would draw the
      // same content twice. No measured path produces this, but the home has
      // to be idempotent over what arrives; and the log says where it came
      // from if it happens again.
      for (j = 0; j < w && !repetida; j++) repetida = !strcmp(arranjo[j].chave, f->chave);
      if (repetida) {
        printf("[home] fileira repetida descartada: %s\n", f->chave);
        continue;
      }
      arranjo[w++] = *f;
    }
    // HOW MANY ROWS THIS CUT SWALLOWED. The notice at the end of the home only
    // counted `desc_catalogos_fora()` — catalogs that DISCOVERY never got to
    // request. The cut here is another one: it happens later, over the
    // already-assembled list, and also catches the COLLECTION rows, which don't
    // go through discovery.
    //
    // This is rawldon's report (#30): turning on Trakt made collections vanish
    // from the home. They didn't vanish — they were pushed past the limit by
    // the rows Trakt brought, and since they aren't catalogs, the notice that
    // has existed since #11 said nothing. Silence, which is exactly the defect
    // that notice was created to not let happen.
    //
    // A row the person TURNED OFF doesn't count: it already left in the loop
    // above, and announcing as "room for one more" what they sent away would
    // be noise.
    // THE LIMIT COUNTS WHAT COSTS A REQUEST, AND ONLY THAT.
    //
    // The definition is written in descoberta.c, where the same number is
    // applied: "cuts what will be REQUESTED from the network, and not the
    // drawing: seven rows must cost seven GETs, otherwise the setting saves
    // pixels and not work".
    //
    // Here it was being applied a SECOND time, over the already-assembled list,
    // and that list includes things that request nothing from the network: the
    // COLLECTION rows (folders already in memory) and the fixed ones —
    // "Continuar assistindo", "Amigos assistindo", "Retomar agora". They were
    // consuming slots of a budget that exists to spare the NETWORK, and what
    // was left of the ceiling was cut from the end — which is where the
    // collections enter (see the col_n() block above). With Trakt on, its rows
    // pushed the cut up and the collections were the first to fall. It is the
    // half of #30 that the signature fix didn't solve.
    //
    // Now it only counts those with `base` and `catId`, which is exactly the
    // pair that defines an addon catalog — the same condition that decides the
    // "Ver tudo" card further up. MAX_FIL remains the structure's hard ceiling.
    // COMPACTS, DOESN'T TRUNCATE. Truncating at the first excess catalog would
    // throw away everything that comes AFTER it — and the collection rows enter
    // precisely at the end of the list. The cut has to skip the catalog that
    // exceeded the budget and keep going, letting through whoever doesn't
    // request the network.
    { int q2, rede = 0, mantidas = 0;
      for (q2 = 0; q2 < w; q2++) {
        int pedeRede = arranjo[q2].base[0] && arranjo[q2].catId[0];
        if (pedeRede && ++rede > lim) continue;
        if (mantidas != q2) arranjo[mantidas] = arranjo[q2];
        mantidas++;
      }
      cortadasPeloLimite = w - mantidas;
      w = mantidas; }
    memcpy(fileiras, arranjo, sizeof(Fileira) * (size_t)w);
    destino = w;
  }
  // "PROXIMOS EPISODIOS" (Next episodes) RIGHT BELOW THE RESUME ROW (issue #127)
  // — which is where the web puts `upcoming_section`. Same shape, size and
  // type as the resume row (the copy carries what fil_tipo/fil_escala decided
  // for it). A resume row hidden by the person takes this one along; a resume
  // row left with ONLY upcoming items gives way to this one, instead of
  // leaving a header with no card.
  if (nProxHome) {
    int c = -1, q, ja = 0;
    for (q = 0; q < destino; q++) {
      if (c < 0 && !strcmp(fileiras[q].chave, "continue_watching")) c = q;
      if (!strcmp(fileiras[q].chave, "upcoming_section")) ja = 1;
    }
    if (c >= 0 && !ja) {
      Fileira u = fileiras[c];
      u.n = nProxHome;
      memcpy(u.itens, proxHome, sizeof(int) * (size_t)nProxHome);
      u.usaItens = 1;
      u.verTudo = 0;
      snprintf(u.titulo, sizeof u.titulo, "%s", "Pr\xc3\xb3ximos epis\xc3\xb3""dios");
      snprintf(u.chave, sizeof u.chave, "upcoming_section");
      if (fileiras[c].n < 1) fileiras[c] = u;
      else if (destino < MAX_FIL) {
        memmove(fileiras + c + 2, fileiras + c + 1, sizeof(Fileira) * (size_t)(destino - c - 1));
        fileiras[c + 1] = u;
        destino++;
      }
    }
  }
  nFileiras = destino;
  retomarAplicada = retomarRev;
  ultimaRevisao = revisao;
  filsAplicadas = nCat;
  prefsAplicadas = assin;
  memset(animFoco, 0, sizeof animFoco);
  memset(revArte, 0, sizeof revArte);
  memset(velX, 0, sizeof velX);
  memset(scrollX, 0, sizeof scrollX);
  for (r = 0; r < nFileiras; r++)
    for (int a = 0; a < nAntigas; a++)
      if (!strcmp(fileiras[r].chave, antigas[a].chave)) {
        if(fileiras[r].tipo==FILEIRA_TOP10 && antigas[a].tipo==FILEIRA_TOP10 &&
           !antigas[a].stackN && antigas[a].verTudo && fileiras[r].stackN) {
          fileiras[r].n=fileiras[r].stackN<10?fileiras[r].stackN:10;
          fileiras[r].stackN=0;fileiras[r].verTudo=1;
        }
        break;
      }
  expFileira = expColuna = -1; expAbre = 0.0f;
  homeAtualizarReferenciasArte();
  if (nFileiras < 1) return;
  {
    int cols[MAX_FIL], k;
    // PRESERVE FOCUS. focus_iniciar does a memset and zeroes row and column, and
    // discovery now publishes the catalog ON EVERY ROW that arrives from the
    // network — about 16 publications in the first seconds. With the reset,
    // the owner's focus would jump to the first card some sixteen times while
    // they try to navigate. Before, this didn't show up because the
    // publication was single.
    //
    // The row is found again by the catalog's KEY, not by index: a new row may
    // come in the middle (the order comes from art/fileiras.txt), and the old
    // index would start pointing to something else.
    for (k = 0; k < nFileiras; k++)
      cols[k] = fileiras[k].n + (fileiras[k].verTudo ? 1 : 0);
    focus_iniciar(&foco, nFileiras, cols);
    posAplicarTabela(posViva, nPosViva, posVivaFoco, posVivaCol);
  }
  // It ALSO says the limit and how many came from the catalog. With a single
  // number, a home of 5 rows couldn't tell "the limit is 5" from "only 5
  // catalogs answered" — the two questions the owner asks when the home comes
  // up short.
  printf("[home] %d fileiras na tela (limite %d, %d fileira(s) no catalogo)\n",
         nFileiras, fil_limite(), nCat);
}

int home_tem_fileiras(void) { return nFileiras > 0; }

void home_atualizar(float dt, Uint32 agora) {
  sincronizarFileiras();
  atualizarFormatoColecoes();
  // First beat of the live home: anchors the carousel's idle time at "now", not
  // at the BSS zero (see the note on heroUltTecla).
  if (!heroUltTecla) heroUltTecla = agora;

  // The Home keeps updating catalog and progress while a detail/player screen
  // is in front, but the hero can't change hidden. If the swap came due in
  // that interval, the return would show an art that was never observed and
  // the logo selection could diverge from the detail that just left. The clock
  // is re-armed on return, preserving the visible choice.
  const int heroOculto = detail_aberto() || player_aberto();
  static int heroOcultoAntes;
  if (heroOculto) {
    if (!heroOcultoAntes) {
      // A wish armed before the opening can't be made effective by the drawing
      // that is still visible underneath during the transition.
      heroDesejado = -1;
      heroPendenteEm = agora;
    }
    heroUltTecla = agora;
    heroOcultoAntes = 1;
  } else if (heroOcultoAntes) {
    heroUltTecla = agora;
    heroPendenteEm = agora;
    heroTrocaEm = agora + NV_HERO_INTERVALO_MS;
    heroDesejado = -1;
    heroOcultoAntes = 0;
  }

  const int motionReduzido = ajustes_animacoes_reduzidas();
  if (okPressionando && foco_pode_pressao_longa())
    // THE SAME NV_HOLD_MS as the circular indicator IS the trigger; both need to
    // advance in the same time. The old 110 ms feedback opened too early.
    okHold = anim_clamp((agora - okDesde) / (float)NV_HOLD_MS, 0.0f, 1.0f);
  else if (!okPressionando)
    okHold = 0.0f;
  if (okPressionando && okHold >= 1.0f && !okLongDisparado) {
    okLongDisparado = 1;
    okConsumirSoltura = 1;
    okPressionando = 0;
    okDesde = 0;
    // The context menu remains the owner of the actions and the UI. The home only
    // fires once at the threshold and consumes the following KEYUP.
    ctx_abrir(focoHero ? heroAtual : fileiraItemIndice(&fileiras[foco.fileira], foco.coluna));
  }

  // The catalog may shrink between two responses. Normalizing the carousel's
  // indices prevents a stale state from falling into cat_item()'s wrap.
  { int total = nAcervoHero();
    if (heroAtual < 0 || heroAtual >= total) heroAtual = 0;
    // START INSIDE THE SET — AND ONLY WHEN THE HIGHLIGHT IS IN COMMAND.
    //
    // `focoHero` is the condition that was missing, and its absence was a
    // whole-screen defect: in the rows the hero follows the focused CARD, and
    // the card is almost never among the ten of the set. Without this guard,
    // the frame after each movement saw `heroAtual` "outside the list" and
    // sent it back to the first item — the art went back to the same title on
    // every step, which is the "stuck on Tenet and flickering even when
    // moving" the owner reported.
    //
    // With the highlight in focus the rule still holds and is still needed:
    // there the "3 / 10" counter has to match the art, and a `heroAtual`
    // outside the set has no position to show.
    if (!heroOculto && focoHero && heroNLista() > 0 && heroPosDe(heroAtual) < 0) {
      int primeiro = heroIdxEm(0);
      if (primeiro >= 0) heroAtual = heroAnterior = heroPendente = primeiro;
    }
    if (heroAnterior < 0 || heroAnterior >= total) heroAnterior = heroAtual;
    if (heroPendente < 0 || heroPendente >= total) heroPendente = heroAtual;
  }

  // THE HERO FOLLOWS FOCUS. Owner's request, and it is a DELIBERATE DIVERGENCE
  // from the web app: I measured twice with focus really moving (the card
  // changed from "54 minutes left" to "1h 12m left") and the
  // `.home-hero-backdrop` art stayed the same — in the web it doesn't follow
  // the selection. Recorded so nobody "fixes" this back thinking it is a
  // deviation: it is a chosen improvement, not an error.
  //
  // While a card has focus, the automatic carousel doesn't run: two sources
  // touching the same art would give swaps on top of the user's choice.
  if (!heroOculto) {
  {
    int alvo = -1;
    // WITH THE HIGHLIGHT IN FOCUS, the art is chosen by it — by the arrow or by
    // the carousel — and not by the card left behind in the rows.
    if (!focoHero && foco.fileira >= 0 && foco.fileira < nFileiras) {
      int i = fileiraItemIndice(&fileiras[foco.fileira], foco.coluna);
      if (fileiras[foco.fileira].tipo == FILEIRA_CATALOGOS)
        i = -1;
      else if (foco.coluna >= fileiras[foco.fileira].n) i = -1;
      if (i >= 0 && i < cat_n()) alvo = i;
    }
    // SWAP ONLY WITH FOCUS AT REST. `heroPendente` is the candidate; while the
    // owner walks along the row it changes on every step and the clock
    // restarts, so no swap ever happens. When focus stops for
    // NV_HERO_REPOUSO_MS, the candidate becomes the hero.
    //
    // This is not just aesthetics: each swap requests a 1920 texture (~8 MB),
    // and crossing a row requested a dozen of them in two seconds — the cache
    // blew up and evicted the visible posters. See the note in layout.h.
    if (alvo >= 0 && alvo != heroPendente) {
      heroPendente = alvo;
      heroPendenteEm = agora;
      // WARMS THE FILE NOW, at the focus step and not at the swap step. The 1920
      // request only happened when the candidate became the desired hero —
      // after the rest — and the download+decode of a full-screen art doesn't
      // fit in the NV_HERO_ESPERA_MS deadline: the log of #39 measured art
      // arriving between ~700 ms and ~8.6 s AFTER the overrun. tex_arquivo
      // downloads to the disk cache via a 128 px request — pennies of texture,
      // not the hero's ~8 MB — and whoever crosses the row fast has the decode
      // discarded by pedidoObsoleto before it becomes a texture. When the swap
      // finally happens, garantirLocal finds the file on disk and only the
      // decode remains.
      { const char *quente = arte_por_identidade(alvo, 2);
        if (quente) tex_arquivo(quente); }
      // Went back to the art that is already on air: cancels the swap that hasn't
      // happened yet, otherwise it would fire later with nobody having asked.
      if (heroPendente == heroAtual) heroDesejado = -1;
    }
    if (alvo >= 0 && heroPendente != heroAtual &&
        agora - heroPendenteEm >= NV_HERO_REPOUSO_MS) {
      // It only ANNOUNCES the wish. Whoever makes the swap effective is the
      // drawing, when the new art's texture is ready — see heroDesejado.
      if (heroDesejado != heroPendente) heroDesejadoEm = agora;
      heroDesejado = heroPendente;
    } else if (alvo < 0 && agora >= heroTrocaEm &&
               (!focoHero || agora - heroUltTecla >= HOME_HERO_OCIO_MS) &&
               // With the trailer playing, preparing or still inside the finite source
               // window, the carousel waits. If the setting is turned off or the
               // deadline expires, heroTrailerSegurando releases the rotation in
               // the same frame and home_trailer_passo closes the old element.
               !heroTrailerSegurando(agora)) {
      // With no card in focus, schedules the next item and lets the drawing make
      // the swap effective only when the texture or the placeholder is ready.
      // THE SAME LIST THE ARROW WALKS. The carousel used to walk the whole
      // catalog; with the counter on screen that would become a "3 / 281" that
      // nobody crosses and that contradicts what the arrow does.
      int total = heroNLista();
      int pos = heroPosDe(heroAtual);
      int proximo = total > 0 ? heroIdxEm(((pos < 0 ? 0 : pos) + 1) % total) : 0;
      if (proximo < 0) proximo = 0;
      heroPendente = proximo;
      heroPendenteEm = agora - NV_HERO_REPOUSO_MS;
      // The carousel also gets the file warmed: the next item is already known
      // here, long before the wait deadline starts counting.
      { const char *quente = arte_por_identidade(proximo, 2);
        if (quente) tex_arquivo(quente); }
      if (heroDesejado != proximo) heroDesejadoEm = agora;
      heroDesejado = proximo;
      heroTrocaEm = agora + NV_HERO_INTERVALO_MS;
    }
  }
  }
  // Expansion clock. Resets on every movement; counts only with focus still.
  if (ajustes_expandir_poster()) {
    if (foco.fileira != expFileira || foco.coluna != expColuna) {
      expFileira = foco.fileira; expColuna = foco.coluna;
      expDesde = agora;
      expAbre = 0.0f;            // closes immediately; it is opening that is gradual
    }
    { float atraso = ajustes_expandir_poster_atraso();
      int pronto = expDesde && (agora - expDesde) >= (Uint32)(atraso * 1000.0f);
      // A LANDSCAPE row (and the continue-watching one) already shows the wide art:
      // there is nothing to expand into.
      if (pronto && podeExpandir(foco.fileira))
        expAbre = motionReduzido ? 1.0f
                   : anim_mola(expAbre, 1.0f, dt, NV_MOLA_TELA); }
  } else {
    expAbre = 0.0f; expFileira = expColuna = -1;
  }

  if (heroSai > 0.0f) {
    heroSai -= dt * (1000.0f / NV_HERO_FADE_MS);
    if (heroSai < 0.0f) heroSai = 0.0f;
    heroEntra = motionReduzido ? 1.0f : 1.0f - heroSai;
  } else {
    heroEntra = 1.0f;
  }

  // The automatic focus tour was only for watching the prototype move with
  // nobody on the remote. With the app navigable it gets in the way: it steals
  // focus in the middle of any test.

  for (int r = 0; r < nFileiras; r++) {
    int nAnim = fileiras[r].n + (fileiras[r].verTudo ? 1 : 0);
    if (nAnim > MAX_CARDS) nAnim = MAX_CARDS;
    for (int c = 0; c < nAnim; c++) {
      // ONE FOCUS AT A TIME. With the highlight in focus, the card left behind
      // kept its ring lit: the screen showed two selected places and the D-pad
      // only obeyed one of them. `foco` is not zeroed — it keeps where the
      // person was, and that is where down takes them back.
      float alvo = (!focoHero && focus_indice(&foco, r, c)) ? 1.0f : 0.0f;
      animFoco[r][c] = motionReduzido
                     ? alvo
                     : anim_mola(animFoco[r][c], alvo, dt,
                                 alvo > animFoco[r][c] ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
    }
    if (r == foco.fileira) {
      // Scrolls only as much as needed for the focused item to fit in the usable
      // area. Shifting proportionally to the column, as it was, threw the first
      // card off screen as soon as focus went to the second — content vanishes
      // on the left without the user having walked there.
      // The slack covers EVERYTHING the focused card has outside its resting
      // box — scale, 16:9 opening and ring. See sobraDireitaFoco (#103).
      // `expAbre` only applies to the column that is open: the target follows
      // the opening while it happens, and the row slides along instead of
      // letting the card grow off screen.
      float abre = (r == expFileira && foco.coluna == expColuna) ? expAbre : 0.0f;
      float alvo = alvoScrollFil(r, foco.coluna, scrollX[r], abre);
      scrollX[r] = anim_mola2_reduzida(&velX[r], scrollX[r], alvo, dt,
                                       NV_MOLA2_SCROLL, motionReduzido);
    }
  }

  // THE FOCUSED ROW ALWAYS STAYS AT THE SAME Y, and the ones above DISAPPEAR.
  //
  // Observed in the owner's two reference captures: with focus on "Continuar
  // assistindo" that title appears at the same height where, going down one
  // row, "For You - Filme" appears. The previous row doesn't go up — it stops
  // being drawn. His words: "when it goes down a line things disappear and
  // don't go up".
  //
  // What was here was a CAMERA: it kept the focused row inside a viewport and
  // scrolled the minimum necessary. That slides everything up, and it was what
  // made the hero's text pass over the row's title.
  //
  // The offset is the sum of the rows BEFORE the focused one, so the focused
  // row's top lands exactly on NV_SHELF_TOP. It still uses a spring: the hard jump
  // between rows of different heights reads as a cut, not as navigation.
  float alvoY = 0.0f;
  if (focoHero) {
    // NEGATIVE SCROLL: the rows are drawn at NV_SHELF_TOP - scrollY, so pushing
    // them down is the same movement as always with the sign flipped — the
    // spring that already exists does the round trip, and there is no second
    // clock to fall out of step with the first.
    alvoY = -NV_HOME_HERO_EMPURRA;
  } else {
    int r = foco.fileira;
    for (int i = 0; i < r && i < nFileiras; i++)
      alvoY += NV_LEGACY_ROW_HEAD_H + alturaTotalFil(i) + fileiraGap();
  }
  scrollY = anim_mola2_reduzida(&velY, scrollY, alvoY, dt,
                                NV_MOLA2_SCROLL, motionReduzido);

  // Keeps a live snapshot for the next incremental publication. The
  // synchronizer still uses posCapturar as a fallback in the tests/paths that
  // don't go through this loop, but on a normal startup this snapshot is taken
  // before a worker swaps the catalog block.
  posCapturar();

}

// ---------- Modern legacy layout hero --------------------------------------
//
// The media takes the right of the top 650px; the text stays in the left block
// and the rows scroll in an independent viewport below. The hero doesn't
// capture focus: spatial navigation starts on the first card, as in the legacy DOM.
// Rect of the hero's ART in the last frame. The detail screen reads this to
// start its backdrop EXACTLY where the art already was, instead of appearing
// out of nowhere: the background is the same as the title's, so it must
// neither flicker nor grow.
static GfxRect heroArteRect = { 0, 0, NV_TELA_W, NV_TELA_H };
void home_hero_rect(float *x, float *y, float *w, float *h) {
  *x = heroArteRect.x; *y = heroArteRect.y;
  *w = heroArteRect.w; *h = heroArteRect.h;
}

// `saida` = 0..1 of how much the detail has already taken the screen. Only the
// hero's TEXT leaves (goes down and fades); the art stays still, because it is
// the same art the detail will use. That was what was missing for the opening
// to read as a layout rearrangement and not as a screen change.
static void desenhaHero(Uint32 agora, float saida) {
  (void)agora;
  const int motionReduzido = ajustes_animacoes_reduzidas();
  float aArte = 1.0f;
  // MEASURED in the web app: .home-modern-hero-media sits at x=555, y=0, 1421x670.
  // The computation that was here (0.28*W - 56 = 481.6 of width 1438) came from
  // an estimated proportion and put the art 73px left of its place.
  // Strip or full screen, according to `modernHeroFullScreenBackdropEnabled`.
  // They are the two states of the SAME screen, not two layouts — and each has
  // its own gradient ramp, measured separately (see GFX_HERO and GFX_HERO_CHEIO
  // in gfx.c).
  int cheio = ajustes_hero_cheio();
  // In full screen the block rises 70px (see layout.h).
  GfxModo modoHero = cheio ? GFX_HERO_CHEIO : GFX_HERO;
  GfxRect r = cheio ? (GfxRect){ 0, 0, NV_TELA_W, NV_HERO_CHEIO_H }
                    : (GfxRect){ NV_HERO_ARTE_X, 0, NV_HERO_ARTE_W, NV_HERO_ARTE_H };

  if(foco.fileira>=0 && foco.fileira<nFileiras && fileiras[foco.fileira].tipo==FILEIRA_SOCIAL) {
    float x=ajustes_conteudo_x(),a=1-saida;
    gfx_rect((GfxRect){0,0,NV_TELA_W,NV_TELA_H},0,GFX_SOCIAL,0,0,0,0,1,1,1,1);
    const Fileira *s=&fileiras[foco.fileira];
    const CatItem *p=(fileiraItemIndice(s, foco.coluna) >= 0)
                    ?cat_item_exato(fileiraItemIndice(s, foco.coluna)):NULL;
    if(p) {
      const char *arte=arte_hero_do_item(p);   // tela cheia: arte grande
      GLuint ta=arte?tex_obter_hero(arte):0;
      if(arte)corviva_definir(arte,CORVIVA_HOME);
      // Activity continues with a discreet ambience, but when Trakt brought real
      // art it becomes the hero's subject. The person stays only on the social
      // profile, where the avatar has context and doesn't compete with the title.
      if(ta){gfx_tex_aspect_atual=tex_aspecto(arte);
        gfx_rect(r,ta,modoHero,0,0,0,0,0,0,0,aArte);gfx_tex_aspect_atual=0;}
      else if (!arte) desenhaArteAusente(r, 0.0f, p, aArte);

      const char *nome=p->socialNome[0]&&strcmp(p->socialNome,"Amigo")?p->socialNome:NULL;
      char autoria[240];
      // THE ACTION COMES IN PORTUGUESE FROM trakt.c ("assistiu" (watched),
      // "assistindo agora" (watching now)) and is assembled here into a single
      // phrase: without i18n() on the piece, txt_linha translated the whole
      // phrase — which isn't a key — and "Pedro · assistiu" came out in
      // Portuguese on an English home (C9, 22/09). Same defect social.c had
      // already fixed on the card.
      const char *acaoTr=p->socialAcao[0]?i18n(p->socialAcao):"";
      if(nome&&acaoTr[0])snprintf(autoria,sizeof autoria,"%s  ·  %s",nome,acaoTr);
      else if(nome)snprintf(autoria,sizeof autoria,"%s",nome);
      else snprintf(autoria,sizeof autoria,"%s",acaoTr);
      txt_desenhar_alpha(txt_linha_corta(TXT_COND_HERO_META,autoria,210,210,221,255,680),x,146,a);

      const char *urlPl=p->logo[0]?artehero_url_logo_larg(p->logo,520):NULL;
      GLuint tl=urlPl?tex_obter_larg(urlPl,520):0;
      if(tl&&tex_aspecto(urlPl)>0){
        float ap=tex_aspecto(urlPl),w=520,h=w/ap;
        if(h>104){h=104;w=h*ap;}
        gfx_rect((GfxRect){x,208,w,h},tl,tex_marca_escura(urlPl)?GFX_MARCA:GFX_TEXTO,
                 0,0,0,0,1,1,1,a);
      } else if(p->titulo[0]) {
        txt_desenhar_alpha(txt_linha_corta(TXT_COND_TITULO1,p->titulo,244,243,247,255,680),x,208,a);
      }
      if(p->direcao[0])
        txt_desenhar_alpha(txt_linha_corta(TXT_COND_CALLOUT,p->direcao,230,231,238,255,680),x,326,a);
      if(p->meta[0])
        txt_desenhar_alpha(txt_linha_corta(TXT_COND_HERO_META,p->meta,190,194,205,255,680),x,364,a);
      if(p->sinopse[0])
        txt_bloco(TXT_COND_HERO_SIN,p->sinopse,229,231,237,x,402,700,31,a,2);
    } else {
      const char *marca=extras_caminho_marca_nome("trakt_wordmark");
      GLuint logo=tex_obter(marca);
      float marcaAsp=logo?tex_aspecto(marca):2.66f;
      if(marcaAsp<=0)marcaAsp=2.66f;
      if(logo)gfx_rect((GfxRect){x,144,44*marcaAsp,44},logo,GFX_MARCA,0,0,0,0,.96f,.94f,.95f,a);
      txt_desenhar_alpha(txt_linha(TXT_COND_HERO_META,"SUA COMUNIDADE",210,191,199,255),x+44*marcaAsp+24,154,a);
      txt_desenhar_alpha(txt_linha(TXT_COND_TITULO1,"Boas histórias conectam.",244,243,247,255),x,226,a);
      txt_bloco(TXT_COND_HERO_SIN,"Descubra o que seus amigos estão vendo.\nUma nova recomendação pode começar aqui.",187,190,202,x,330,740,36,a,2);
    }
    heroArteRect=r;
    return;
  }

  if(foco.fileira>=0&&foco.fileira<nFileiras&&fileiras[foco.fileira].tipo==FILEIRA_CATALOGOS) {
    const ColFolder *folder=col_folder(fileiras[foco.fileira].folders[foco.coluna]);
    if(folder) {
      if(folder->editorial) {
        /* Art is authored for this rectangle, not cropped as a movie backdrop.
           The neutral canvas continues below it; no art behind the shelves. */
        float x=ajustes_conteudo_x(),a=1-saida;
        GLuint art=tex_obter_hero(folder->hero);
        GfxRect header={0,0,1920,500};
        if(folder->editorial==2&&tex_aspecto(folder->hero)>0) {
          float aspect=tex_aspecto(folder->hero);
          header.w=fminf(1920,header.h*aspect);header.h=header.w/aspect;
          header.x=1920-header.w;
        }
        if(art)gfx_rect(header,art,folder->editorial==2?GFX_EDITORIAL:GFX_TEXTO,0,0,0,0,1,1,1,a);
        heroArteRect=header;
        int director=!strcasecmp(folder->group,"Directors");
        const char *section=director?"DIRETORES":!strcmp(folder->group,"Streaming")?"STREAMING":!strcmp(folder->group,"Themes")?"TEMAS":!strcmp(folder->group,"Genres")?"GÊNEROS":"COLEÇÕES";
        txt_desenhar_alpha(txt_linha(TXT_COND_HERO_META,section,190,193,200,255),x,122,a);
        txt_bloco(TXT_COND_TITULO1,folder->title,244,243,247,x,183,860,72,a,2);
        char caption[160];
        snprintf(caption,sizeof caption,"%s  ·  %d %s",i18n(director?"Filmografia":"Seleção de cinema e séries"),folder->nSources,i18n(folder->nSources==1?"lista":"listas"));
        txt_desenhar_alpha(txt_linha_corta(TXT_COND_HERO_META,caption,190,193,200,255,860),x,358,a);
        txt_desenhar_alpha(txt_linha(TXT_COND_HERO_META,"OK para explorar",224,225,230,255),x,406,a);
        return;
      }
      int ehDiretor=!strcasecmp(folder->group,"Directors");
      // The collection already brings the right banner: it is a neutral background,
      // without lettering, made to receive content on top. The director's
      // portrait enters as a second layer dissolved on the right side — never as
      // a card and never as the backdrop of a known movie.
      const char *art=folder->hero[0]?folder->hero:folder->cover;
      GLuint t=0;
      if (ehDiretor) diretor_pedir(folder->title);
      if (!t && art[0]) t=tex_obter_hero(art);
      if (art[0]) corviva_definir(art, CORVIVA_HOME);
      if(t){gfx_tex_aspect_atual=tex_aspecto(art);gfx_rect(r,t,modoHero,0,0,0,0,0,0,0,aArte);gfx_tex_aspect_atual=0;}
      heroArteRect=r;
      float x=ajustes_conteudo_x(),a=1-saida;
      TxtLinha group=txt_linha(TXT_COND_HERO_META,folder->group,201,206,218,255);
      txt_desenhar_alpha(group,x,NV_COLLECTION_HERO_GROUP_Y,a);
      if (ehDiretor) {
        const char *foto=diretor_foto(folder->title);
        GLuint retrato=foto[0]
          ?tex_obter_larg(foto,cheio?1280.0f:1100.0f):0;
        if (retrato) {
          // The shader keeps the vertical proportion and dissolves the four edges.
          // The width is intentionally generous so the head has the same visual
          // presence as the approved example, without looking like a squeezed photo.
          GfxRect pr=cheio ? (GfxRect){840.0f,-20.0f,1080.0f,1120.0f}
                           : (GfxRect){980.0f,-15.0f,940.0f,700.0f};
          gfx_tex_aspect_atual=tex_aspecto(foto);
          gfx_rect(pr,retrato,GFX_RETRATO,0,0,0,0,0,0,0,aArte);
          gfx_tex_aspect_atual=0.0f;
        }
        TxtLinha name=txt_linha_corta(TXT_COND_TITULO1,folder->title,244,243,247,255,780);
        txt_desenhar_alpha(name,x,NV_COLLECTION_HERO_LOGO_Y,a);
        const char *meta=diretor_meta(folder->title);
        if (meta[0])
          txt_desenhar_alpha(txt_linha_corta(TXT_COND_HERO_META,meta,201,206,218,255,780),
                             x,NV_COLLECTION_HERO_LOGO_Y+92.0f,a);
        const char *con=diretor_conhecido(folder->title);
        if (con[0]) {
          char linha[300];
          snprintf(linha,sizeof linha,i18n("Conhecido por  %s"),con);
          txt_desenhar_alpha(txt_linha_corta(TXT_COND_HERO_META,linha,220,224,233,255,780),
                             x,NV_COLLECTION_HERO_LOGO_Y+136.0f,a);
        }
        char caption[96];
        snprintf(caption, sizeof caption, i18n("%d %s · OK para explorar"),
                 folder->nSources, i18n(folder->nSources == 1 ? "lista" : "listas"));
        txt_desenhar_alpha(txt_linha_corta(TXT_COND_HERO_SIN, caption,
                                           205, 210, 221, 255, 780),
                           x, NV_COLLECTION_HERO_CAPTION_Y, a);
        return;
      }
      // Collection logos are art, not rasterized text. The decode limit sits above
      // the drawn size to preserve sharpness when the logo's proportion asks for
      // the maximum height.
      const char *urlFl=(!ehDiretor && folder->logo[0])
        ?artehero_url_logo_larg(folder->logo,NV_COLLECTION_HERO_LOGO_MAX_W+40.0f):NULL;
      GLuint logo=urlFl?tex_obter_larg(urlFl,NV_COLLECTION_HERO_LOGO_MAX_W+40.0f):0;
      float ap=logo?tex_aspecto(urlFl):0;
      float fimTitulo=NV_COLLECTION_HERO_LOGO_Y+NV_COLLECTION_HERO_LOGO_MAX_H;
      if(logo&&ap>0){
        float w=NV_COLLECTION_HERO_LOGO_MAX_W,h=w/ap;
        if(h>NV_COLLECTION_HERO_LOGO_MAX_H){h=NV_COLLECTION_HERO_LOGO_MAX_H;w=h*ap;}
        gfx_rect((GfxRect){x,NV_COLLECTION_HERO_LOGO_Y,w,h},logo,
                 tex_marca_escura(urlFl)?GFX_MARCA:GFX_TEXTO,
                 0,0,0,0,.96f,.97f,.98f,a);
        fimTitulo=NV_COLLECTION_HERO_LOGO_Y+h;
      } else {
        TxtLinha name=txt_linha_corta(TXT_COND_TITULO1,folder->title,241,243,247,255,700);
        txt_desenhar_alpha(name,x,NV_COLLECTION_HERO_LOGO_Y,a);
        fimTitulo=NV_COLLECTION_HERO_LOGO_Y+name.h;
      }
      char caption[96];snprintf(caption,sizeof caption,i18n("%d %s · OK para explorar"),folder->nSources,i18n(folder->nSources==1?"lista":"listas"));
      float yCap=NV_COLLECTION_HERO_CAPTION_Y;
      if(ehDiretor) {
        // TMDB profile below the name: who they are, when and where they were born,
        // three lines of bio and the titles they are known for. Arrives in the
        // background; until it arrives the caption stays where it always was.
        diretor_pedir(folder->title);
        if(diretor_pronto(folder->title)) {
          // The block starts right below the name and ENDS before the row header
          // (NV_SHELF_TOP): the number of bio lines is what gives way.
          // Width 780: stays short of the cover card (which starts at 1096).
          float yy=fimTitulo+30,teto=NV_SHELF_TOP-30,larg=780;
          const char *meta=diretor_meta(folder->title),*bio=diretor_bio(folder->title),*con=diretor_conhecido(folder->title);
          float fixo=(meta[0]?38:0)+(con[0]?38:0)+34;   // meta + conhecido + legenda
          int linhas=(int)((teto-yy-fixo-12)/31);if(linhas>3)linhas=3;
          if(meta[0]){txt_desenhar_alpha(txt_linha_corta(TXT_COND_HERO_META,meta,201,206,218,255,larg),x,yy,a);yy+=38;}
          if(bio[0]&&linhas>0){yy+=txt_bloco(TXT_COND_HERO_SIN,bio,222,225,232,x,yy,larg,31,a,linhas)+12;}
          if(con[0]){char l[300];snprintf(l,sizeof l,i18n("Conhecido por  %s"),con);
            txt_desenhar_alpha(txt_linha_corta(TXT_COND_HERO_META,l,236,232,244,255,larg),x,yy,a);yy+=38;}
          yCap=yy;
        }
      }
      TxtLinha sub=txt_linha(TXT_COND_HERO_SIN,caption,205,210,221,255);txt_desenhar_alpha(sub,x,yCap,a);
      return;
    }
  }

  // SWAP ONLY WITH THE NEW ART ALREADY DECODED.
  //
  // The request is made here, in the drawing, because this is where it is known
  // which file the art is (the path comes from the catalog, with the folder as
  // fallback). While the cache doesn't return a texture, heroAtual doesn't
  // change and the screen keeps the art that was already there — which is
  // exactly what the owner asked for when walking fast.
  if (heroDesejado >= 0 && heroDesejado != heroAtual) {
    const char *arteD = arte_por_identidade(heroDesejado, 2);
    // Absence of art is also a ready state: the placeholder belongs to the
    // item and can come in without fading out the previous hero first.
    int artePronta = !arteD || tex_obter_hero(arteD);
    // ...OR THE WAIT OVERRAN. See NV_HERO_ESPERA_MS in layout.h: passing the
    // deadline swaps even without a texture, and the hero shows the new title's
    // marker instead of the previous one's art. The request above already queued
    // the decode, so the art comes in on its own as soon as it arrives.
    if (!artePronta && SDL_GetTicks() - heroDesejadoEm >= NV_HERO_ESPERA_MS) {
      artePronta = 1;
      heroEstourou = 1;
    }
    if (artePronta) {
      // THE REAL WAIT, measured and not assumed. It is the interval between focus
      // stopping (heroDesejadoEm) and the hero matching — which is exactly what
      // the reporter of #21 describes as "don't match for a moment". Without
      // this number, prefetching the neighbors would be guesswork, and
      // prefetching costs a 1920 texture (~8 MB) that can evict the screen's posters.
      unsigned esperou = (unsigned)(SDL_GetTicks() - heroDesejadoEm);
      // AN ABSURD SAMPLE DOESN'T GO INTO THE COUNT, and the first one almost always is.
      //
      // `heroDesejadoEm` is marked when the hero BECOMES desired, and at startup
      // that happens before there are people pressing keys. Measuring on the LG
      // gave "wait 122713 ms" on sample 1 — two minutes of an app standing STILL —
      // and the average was 125 real ms over 40989. A number like that is not an
      // art wait, and it drowns precisely the data the measurement exists to
      // produce. The discard ceiling is generous on purpose: a real 10 s wait
      // would already be a glaring defect and is still counted.
      if (esperou > 10000u) {
        printf("[hero] amostra de %u ms descartada (app parado, nao espera)\n",
               esperou);
        fflush(stdout);
      } else {
        heroEsperaN++;
        heroEsperaSoma += esperou;
        if (esperou > heroEsperaPior) heroEsperaPior = esperou;
        if (heroEstourou) heroEsperaEstouros++;
        printf("[hero] espera %u ms%s hash=%08lx | n=%d media=%u pior=%u estouros=%d\n",
               esperou, heroEstourou ? " (ESTOUROU, sem arte)" : "",
               tex_hash_public(arteD),
               heroEsperaN, (unsigned)(heroEsperaSoma / (unsigned)heroEsperaN),
               heroEsperaPior, heroEsperaEstouros);
      }
      fflush(stdout);
      // THE NUMBER ABOVE DOESN'T MEASURE THE DELAY, IT MEASURES OUR DEADLINE.
      //
      // The wait is interrupted at NV_HERO_ESPERA_MS (400), so it NEVER goes much
      // past 400 — the reporter of #21 sent "media=412 pior=426 estouros=5" at
      // n=6, which read from outside looks like "410 ms of delay" and actually
      // means "it overran every time, and I don't know by how much". With that
      // number there's no way to know whether the art arrives at 450 ms or at 4 s,
      // and the two call for different fixes.
      //
      // That is why the item that overran keeps being timed AFTER the swap,
      // until the texture really exists (see heroTardeItem below).
      if (heroEstourou) { heroTardeItem = heroDesejado; heroTardeEm = heroDesejadoEm; }
      heroEstourou = 0;
      heroAnterior = heroAtual;
      heroAtual = heroDesejado;
      heroDesejado = -1;
      heroSai = (motionReduzido || !arteD) ? 0.0f : 1.0f;
      heroEntra = (motionReduzido || !arteD) ? 1.0f : 0.0f;
      heroTrocaEm = SDL_GetTicks() + NV_HERO_INTERVALO_MS;
    }
  }

  const CatItem *ci = cat_item_exato(heroAtual);
  const char *tituloLocal = NULL, *sinopseLocal = NULL;
  homelocal_obter(ci, &tituloLocal, &sinopseLocal);
  const char *arteA = arte_por_identidade(heroAtual, 2);
  // LIVE COLOR: the highlight's title is what rules the home's color. heroAtual
  // only changes when the new art has already decoded (above), so the color
  // arrives together with the art, and corviva still waits 150 ms at rest
  // before changing.
  if (arteA) corviva_definir(arteA, CORVIVA_HOME);
  const CatItem *cAnt = cat_item_exato(heroAnterior);
  const char *arteB = arte_por_identidade(heroAnterior, 2);
  // Ceiling of 1920: the hero takes the screen and at 960 it came out stretched
  // to double. THE PREVIOUS one is only requested WHILE the blend happens. It
  // was being requested on EVERY frame, even with the swap already finished,
  // when it isn't drawn: if the cache had already evicted it, the request
  // brought it back — a 1920 texture (~8 MB) re-decoded to NOT be drawn,
  // pushing the visible posters out of the budget.
  GLuint tAnt = (heroSai > 0.0f && arteB) ? tex_obter_hero(arteB) : 0;
  // Request the new one NOW, during the fade: it is this request that queues the
  // decode, and that is why the emptiness lasts the loading time and no more.
  GLuint tAtu = arteA ? tex_obter_hero(arteA) : 0;
  // THE LATE ART ARRIVED — and only now can we say how long it took.
  if (heroTardeItem >= 0) {
    if (heroTardeItem != heroAtual) {
      // Focus moved again before the art arrived. Timing up to here would
      // measure the patience of whoever holds the remote, not the decode.
      heroTardeItem = -1;
    } else if (tAtu) {
      printf("[hero] arte atrasada chegou em %u ms (prazo e %d) hash=%08lx\n",
             (unsigned)(SDL_GetTicks() - heroTardeEm), NV_HERO_ESPERA_MS,
             tex_hash_public(arteA));
      fflush(stdout);
      heroTardeItem = -1;
    }
  }
  // TRAILER PLAYING BEHIND THE CANVAS in place of the art: a hole in the
  // hero's rectangle, the art fades out over it (heroTrailerFade) and the
  // hero's ramps stay as a veil with alpha, so the text keeps resting on the
  // same dark. Only on the title hero (collection and social don't get here
  // with a trailer: see home_trailer_passo).
  float aTrailer = (heroTrailerFade > 0.005f && heroTrailerItem == heroAtual) ? heroTrailerFade : 0.0f;
  if (aTrailer > 0.0f) {
    GfxRect furo = r;
    if (furo.y + furo.h > NV_TELA_H) furo.h = NV_TELA_H - furo.y;
    gfx_furo(furo);
    aArte *= (1.0f - aTrailer);
  }
  if (tAnt) {
    // Fade with acceleration and deceleration: the measured one spends ~25% of
    // the path almost still at the start, so a straight ramp reads as a cut on exit.
    (void)desenhaArteHero(r, modoHero, cAnt, arteB,
                          anim_suave(heroSai) * aArte);
  } else if (heroSai > 0.0f) {
    desenhaPlaceholderHero(r, cAnt, anim_suave(heroSai) * aArte, 0);
  }
  if (tAtu && heroEntra > 0.0f) {
    (void)desenhaArteHero(r, modoHero, ci, arteA,
                          anim_suave(heroEntra) * aArte);
  } else if (!tAtu && aTrailer <= 0.0f) {
    // WAITING when there is an art path and it hasn't decoded yet; absent when
    // the title has no art at all to request.
    desenhaPlaceholderHero(r, ci,
                           aArte * (heroEntra > 0.0f ? 1.0f : heroEntra),
                           arteA != NULL && arteA[0] != 0);
  }
  // NO VEIL OVER THE TRAILER (owner, 20/09/2026: "when the hero's trailer
  // plays remove the overlay, only bring it back when there is only the art"):
  // the ramps leave along with the art and return with it.
  gfx_tex_aspect_atual = 0.0f;
  heroArteRect = r;

  float aTexto = 1.0f - saida;
  float descidaCopy = saida * NV_TELA_H * 0.06f;
  if (aTexto <= 0.004f) return;

  // HERO TEXT BLOCK — transcribed from the web app's CSS, not deduced from a
  // capture. `.home-modern-hero-copy` is a flex column with justify-content
  // flex-end and gap 16, anchored to a fixed base; the children, in order:
  //   .home-hero-brand         logo box, 440x200, art at top-left
  //   .home-modern-hero-meta-line   21/500 #b3b3b3, tokens separated by •
  //   .home-modern-hero-secondary   18/600 white 88%, with badges and the IMDb
  //   .home-hero-description        22/400 white, width 560, leading 30
  // Each empty block disappears (`.is-empty { display: none }`), and that is why
  // the set's height changes from title to title — not by absolute position.
  //
  // Each line's content comes from buildModernHeroPresentation
  // (homeScreen.js:2497), which separates the "continue watching" case from the rest.
  int contHero = (ci && ci->progresso > 0 && ci->restanteMin > 0);
  int seguirHero = (ci && ci->progresso == 0 && (trakt_e_a_seguir(ci->imdb) || simkl_e_a_seguir(ci->imdb)));

  // Meta line. On the web they are tokens joined by "•"; ci->genero already
  // arrives as "Filme · Terror" (Movie · Horror), which is the web's (type,
  // first genre) pair.
  char metaLinha[288];
  metaLinha[0] = 0;
  // TWO CASES, TWO PHRASES (owner, 20/09/2026): "A SEGUIR" (UP NEXT) is the NEXT
  // episode, which only makes sense when the previous one ended; whoever
  // stopped in the middle "continues from where they left off". Both say WHICH
  // episode — the "a seguir" item already carries the next one's season/episode
  // (trakt.c) — and its name when the catalog has it.
  if ((contHero || seguirHero) && ci->temporada > 0) {
    char cab[192];
    snprintf(cab, sizeof cab, "S%d E%d%s%s", ci->temporada, ci->episodio,
             ci->nomeEpisodio[0] ? "  \xc2\xb7  " : "", ci->nomeEpisodio);
    snprintf(metaLinha, sizeof metaLinha, "%s%s%s", cab,
             (ci->genero[0] ? "  \xc2\xb7  " : ""), ci->genero);
  } else if (ci && ci->genero[0]) {
    snprintf(metaLinha, sizeof metaLinha, "%s", ci->genero);
  }
  if (ci && ci->meta[0]) {
    size_t n = strlen(metaLinha);
    snprintf(metaLinha + n, sizeof metaLinha - n, "%s%s",
             n ? "   \xe2\x80\xa2   " : "", ci->meta);
  }

  // Secondary line: progress highlight, badges and the IMDb rating. The web only
  // shows the IMDb here when there is already a highlight or badge
  // (showImdbSecondary); otherwise it goes to the end of the meta line.
  char destaque[64];
  destaque[0] = 0;
  if (contHero) snprintf(destaque, sizeof destaque, i18n("CONTINUAR DE ONDE PAROU  \xc2\xb7  %d MIN"),
                         ci->restanteMin);
  else if (seguirHero) {
    // THE FUTURE SAYS WHEN (issue #127): "ESTREIA 21 OUT" (PREMIERE 21 OCT), not
    // the "A SEGUIR" of the episode that can already play. Same decision and
    // same date as the card (continuar.c), so the two don't disagree.
    char quando[32];
    if (cwo_e_futuro(ci->imdb) &&
        cwo_data_curta(cwo_estreia(ci->imdb), (long long)time(NULL) * 1000LL,
                       ajustes_idioma_ingles(), 1, quando, sizeof quando))
      snprintf(destaque, sizeof destaque, i18n("ESTREIA %s"), quando);
    else snprintf(destaque, sizeof destaque, "%s", i18n("A SEGUIR"));
  }
  const char *selo = (ci && ci->classificacao[0] && !contHero && !seguirHero) ? ci->classificacao : NULL;
  char nota[8];
  nota[0] = 0;
  if (ci && ci->nota > 0) snprintf(nota, sizeof nota, "%.1f", ci->nota / 10.0f);
  int temSec = (destaque[0] || selo || nota[0]);

  const char *sinopse = sinopseLocal ? sinopseLocal :
                        (ci && ci->sinopse[0]) ? ci->sinopse : "";

  // --- stacking from bottom to top, like the CSS flex-end ---
  //
  // THE BLOCK GOES DOWN ALONG WITH THE ROWS. Owner's request: "put the
  // information lower and only go up when going down to the row". It doesn't
  // get its own animation: it moves exactly what `scrollY` pushed, so the
  // distance between the last line of text and the first row's title is the
  // same in both states — and there are no two springs to fall out of step.
  //
  // THE RESERVE is what keeps the button from landing on the row's title. The
  // block is anchored by the BASE (flex-end), so hanging the button below it
  // without discounting the height would draw 94px into the row's space —
  // and the collision would only show up in the pushed state, which is
  // precisely what the photo from the couch shows first.
  float empurra = scrollY < 0.0f ? -scrollY : 0.0f;
  float aBotao = anim_clamp(empurra / NV_HOME_HERO_EMPURRA, 0.0f, 1.0f);
  float reservaBotao = aBotao * (NV_HOME_HERO_BOTAO_GAP + NV_HERO_BOTAO_H + 24.0f);
  float base = NV_SHELF_TOP - NV_HERO_COPY_GAP + descidaCopy
             + empurra - reservaBotao;
  float hSin = sinopse[0] ? txt_bloco(TXT_COND_HERO_SIN, sinopse, 255, 255, 255, -1, 0,
                                      NV_HERO_SIN_W, NV_LD_HERO_SIN, 0.0f, 3)
                          : 0.0f;
  float ySin  = base - hSin;
  float ySec  = temSec ? (ySin - (sinopse[0] ? NV_HERO_COPY_LINHA : 0.0f)
                          - NV_LD_HERO_SEC) : ySin;
  float yMeta = ySec - ((temSec || sinopse[0]) ? NV_HERO_COPY_LINHA : 0.0f)
                - (metaLinha[0] ? NV_LD_HERO_META : 0.0f);
  float logoY = yMeta - NV_HERO_COPY_LINHA - NV_LOGO_HERO_H;
  float x = ajustes_conteudo_x();

  // Title logo, or the name as text when there is no logo
  // (.home-hero-title-text, 56/600 in modern — not the 76 of TXT_TITULO1).
  // The catalog stores the TMDB logo in `original` (4127 px wide measured on
  // the C9, 1.3 to 1.6 s of decoding) and here it never exceeds
  // NV_LOGO_HERO_CHEIO_MAX_W. The size policy is the same as the background's
  // and lives in artehero.c; a url that isn't TMDB's passes through intact.
  // Only the hero's logo pins the session's selection. The neighboring cards
  // consult the selection, but cannot replace the identity that is on the big
  // screen. During the detail's opening/exit the Home can still be drawn
  // underneath the backdrop. In that interval the hero's item may be A while
  // the active session is already B; observing A there would overwrite B's
  // snapshot before the detail's first frame. The simple read keeps A in the
  // background, and observation is allowed again when the Home regains the
  // foreground.
  const char *urlLogo = ci ? ((detail_aberto() || player_aberto())
                              ? artehero_logo_sessao(ci)
                              : artehero_logo_sessao_observar(ci)) : NULL;
  float maxWLogo = cheio ? NV_LOGO_HERO_CHEIO_MAX_W : NV_LOGO_HERO_MAX_W;
  // During the promotion to the hero, handing over the smaller texture that is
  // already ready avoids an empty frame; the cache keeps reprocessing for the
  // final ceiling. If TMDB translated the name, the old logo (normally in
  // English) can't keep covering the translation. The name becomes text until
  // there is a localized art for this same item.
  int nomeTraduzido = tituloLocal && ci && strcmp(tituloLocal, ci->titulo);
  GLuint tlogo = (urlLogo && !nomeTraduzido)
                   ? tex_obter_larg_qualquer(urlLogo, maxWLogo) : 0;
  // LIVE COLOR: the logo of the same highlight title ("Cor da logo" — Logo color).
  if (urlLogo) corviva_definir_logo(urlLogo, CORVIVA_HOME);
  // Same as the detail: name written only when there is no logo or the cache
  // has already failed. Before, any pending decode fell into the text branch —
  // on returning from the detail (catalog with a new TMDB url) it looked like
  // "the title's art disappeared".
  int mostraNomeLogo = nomeTraduzido ||
                       (!tlogo && (!urlLogo || tex_falhou(urlLogo)));
  if (tlogo) {
    float ap = tex_aspecto(urlLogo);
    if (ap <= 0.0f) ap = 4.0f;
    float hTit = NV_LOGO_HERO_H, wTit = hTit * ap;
    if (wTit > maxWLogo) { wTit = maxWLogo; hTit = wTit / ap; }
    // object-position: left top — the art touches the TOP of the box.
    GfxRect rl = { x, logoY, wTit, hTit };
    gfx_tex_aspect_atual = 0.0f;
    // Dark logo becomes white. Same rule as the detail screen: TMDB doesn't mark
    // light/dark, so the decision comes from the MEASURED luminance
    // (tex_luminancia). A light or colored logo passes intact; -1 (still
    // loading) doesn't tint.
    { GfxModo m = tex_marca_escura(urlLogo) ? GFX_MARCA : GFX_TEXTO;
      // THE TITLE'S LOGO follows the ART, not the text. MEASURED: 205 ms after the
      // key the old art was still at 85% and the logo HAD already vanished
      // entirely; it only reappears in the same frame in which the new art comes in.
      gfx_rect(rl, tlogo, m, 0, 0, 0, 0.0f, 1, 1, 1, aTexto * heroEntra); }
  } else if (mostraNomeLogo) {
    // .legacy-webos .home-hero-title-text: 76px (components.css:19164), not the
    // 56 of the default theme.
    // Without a title we DON'T invent a title. Here there was a demo list
    // ("Ruptura", "Silo", "Shrinking"...) that filled the hero with another
    // series' name when the item didn't have a name yet — indistinguishable from
    // real data for whoever looks at the screen. Same family as the cast and the
    // rating that already left the detail. Without a name, the hero keeps only
    // the art, which is already enough, and the text appears when the data arrives.
    const char *nome = tituloLocal ? tituloLocal : (ci ? ci->titulo : "");
    if (nome[0]) {
      TxtLinha tit = txt_linha_corta(TXT_COND_TITULO1, nome, 255, 255, 255, 255,
                                    maxWLogo);
      txt_desenhar_alpha(tit, x, logoY + NV_LOGO_HERO_H - (float)tit.h,
                         aTexto);
    }
  }

  if (metaLinha[0]) {
    float badgeW=ci?badges_desenhar(badges_provedor(ci->provNome),x,yMeta,150,24,aTexto):0;
    TxtLinha lm = txt_linha_corta(TXT_COND_HERO_META, metaLinha, 179, 179, 179, 255,
                                  NV_HERO_SIN_W-badgeW);
    // META AND SYNOPSIS SWAP INSTANTLY, without fading with the art. MEASURED: in
    // the frame at 205 ms, with the old art still at 85%, the meta line and the
    // synopsis were already the NEW title's, with opaque text. Multiplying by a
    // swap alpha here was our own invention — and, with the rasterizer doing 2
    // lines per frame (text.c:40), fading text that is still settling is the
    // worst possible case.
    txt_desenhar_alpha(lm, x+badgeW, yMeta, aTexto);
  }

  if (temSec) {
    float cx = x;
    float a = aTexto;
    if (destaque[0]) {
      // .home-modern-hero-highlight: branco cheio, peso 600, tracking 0.04em.
      cx += txt_tracking(TXT_COND_HERO_SEC, destaque, 255, 255, 255, cx, ySec, a,
                         NV_FT_HERO_SEC * 0.04f);
      cx += 14.0f;
    }
    if (selo) {
      // The same 28 px badge as the Saved tab and the detail; the rating doesn't
      // get its own red box on each surface.
      float bw = badge_largura(selo);
      if (cx + bw <= x + NV_HERO_SIN_W)
        cx += badge_desenhar(cx, ySec + (NV_LD_HERO_SEC - BADGE_H) * 0.5f,
                             selo, BADGE_NEUTRO, a) + 14.0f;
    }
    if (nota[0] && ci && ci->nota > 0) {
      float bw = badge_imdb_largura(ci->nota);
      if (cx + bw <= x + NV_HERO_SIN_W)
        badge_imdb(cx, ySec + (NV_LD_HERO_SEC - BADGE_H) * 0.5f,
                   ci->nota, 0, a);
    }
  }

  if (sinopse[0])
    txt_bloco(TXT_COND_HERO_SIN, sinopse, 255, 255, 255, x, ySin, NV_HERO_SIN_W,
              NV_LD_HERO_SIN, aTexto, 3);

  // THE BUTTON AND THE POSITION, which only exist while the highlight has focus.
  //
  // The opacity comes from the SCROLL, and not from a spring of its own:
  // `scrollY` is already negative by exactly the rows' push, so the button
  // appears and disappears EXACTLY together with the movement that brought it.
  // Two springs for the same gesture would fall out of step, and the eye reads
  // a mismatch as a defect.
  { int n = heroNLista();
    if (aBotao > 0.004f && n > 0) {
      float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
      // OK OPENS THE TITLE'S PAGE — and the label says so. "Reproduzir" (Play)
      // would be the promise of starting the movie, and whoever presses ends up
      // on a page: the label has to describe what the key DOES, not what would
      // be nice to write.
      const char *rot = i18n("Ver título");
      int tb = ajustes_tinta_foco();
      TxtLinha lb = txt_linha(TXT_COND_CALLOUT, rot, tb, tb, tb, 255);
      float bh = NV_HERO_BOTAO_H;
      float bw = lb.w + 96.0f;
      float by = base + NV_HOME_HERO_BOTAO_GAP;
      GfxRect bt = { x, by, bw, bh };
      // Diffuse glow behind the button (0.9x the height of slack, alpha 0.35):
      // the light of the focused pill of the side menu (21/09/2026). A blotch of
      // ~450x160 px over the hero's art — 0.035 screen, the only addition of
      // fill to the home in this new look.
      { GfxRect luz = { bt.x - bh * 0.9f, bt.y - bh * 0.9f, bw + bh * 1.8f, bh * 2.8f };
        gfx_rect(luz, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f, ar, ag, ab, 0.35f * aBotao); }
      // Radius = half the HEIGHT: gfx_cor's radius is a fraction of the rectangle's
      // height, so 0.5 is the exact pill at any width.
      gfx_cor(bt, 0.5f, ar, ag, ab, aBotao);
      // THE PLAY TRIANGLE DOES NOT GO HERE. It is the universal mark of "starts
      // now" and this button starts nothing; drawing it would be the same lie
      // as the label, only in shape.
      txt_desenhar_alpha(lb, x + (bw - lb.w) * 0.5f, by + (bh - lb.h) * 0.5f,
                         aBotao);

      { char pos[24];
        int p = heroPosDe(heroIntencao());
        snprintf(pos, sizeof pos, "%d / %d", (p < 0 ? 0 : p) + 1, n);
        TxtLinha lp = txt_linha(TXT_COND_HERO_META, pos, 196, 199, 208, 255);
        txt_desenhar_alpha(lp, x + bw + 28.0f, by + (bh - lp.h) * 0.5f,
                           aBotao * 0.92f); }

      // OPENING CONTINUITY: the title page grows from the rectangle the item
      // occupied. With focus on the highlight that rectangle is the highlight's
      // own art, and without this OK would open the LAST card that received
      // focus — the wrong title, with the animation coming from off screen.
      if (focoHero && ci) {
        itemFoco.indice = heroAtual;
        itemFoco.rect   = heroArteRect;
        itemFoco.arte   = arteDoItem(ci, NULL);
        itemFoco.titulo = ci->titulo;
        itemFoco.genero = ci->genero;
        itemFoco.meta   = ci->meta;
        temItemFoco = 1;
      }
    } }
}

// GRAY background, and that's all. I had put the highlighted title's art
// blurred here, thinking that was the "Apple TV gray" — but the effect was the
// opposite of what was asked: the hero's art went up and out normally, and the
// blurred copy of it stayed in the background, giving the impression that the
// image never went up. A neutral background doesn't compete with anything.
static void desenhaFundo(void) {
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  // The screen was already cleared with THIS SAME COLOR by glClearColor/glClear
  // in main.c before app_desenhar. Painting over it was a full-screen layer
  // thrown away per frame — and the dominant cost on this GPU is fill rate
  // (gfx.c records that TWO full-screen layers dropped the Mali-G71 to ~40fps).
  // Don't put it back without first changing the clear color.
  (void)tela;
}

// POINTER (#99). Puts focus through the SAME variables the arrows move in
// home_evento — row, column and the row's column memory —, with the same side
// effects as a key (highlight clock, exit prompt disarmed). The click's OK
// arrives later, by the usual path.
static void ponteiroCard(int r, int c) {
  if (r < 0 || r >= nFileiras || c < 0 || c >= foco.nColunas[r]) return;
  focoHero = 0;
  foco.fileira = r; foco.coluna = c; foco.colunaLembrada[r] = c;
  heroUltTecla = SDL_GetTicks();
  sairPerguntadoEm = 0;
}
static void ponteiroHero(int a, int b) {
  (void)a; (void)b;
  focoHero = 1;
  heroUltTecla = SDL_GetTicks();
  sairPerguntadoEm = 0;
}
// Only the VISIBLE part of the card: above the rows' viewport (the gfx_recorte
// of home_desenhar) the card is cut off and the highlight lives underneath.
static void alvoCard(float x, float y, float w, float h, int r, int c) {
  float topo = NV_SHELF_TOP - 96;
  if (!ponteiro_ativo()) return;
  if (y < topo) { h -= topo - y; y = topo; }
  ponteiro_alvo(x, y, w, h, ponteiroCard, NULL, r, c);
}

static void desenhaAtalhos(int r, float y) {
  float w = larguraFil(r), h = alturaFil(r);
  static int ultimo=-1;static Uint32 desde;
  // State of the GIF branch (#29), SEPARATE from the JPEG sequence's since
  // #141: the GIF can now come from the COVER, and swapping the source on the
  // same poster also resets the query to the file. See gifcolecao.h.
  static GcFoco gcFoco; static int gcIniciado;
  if (!gcIniciado) { gifcol_foco_iniciar(&gcFoco); gcIniciado = 1; }
  // Frame of the JPEG sequence that is already resolved, to avoid re-querying
  // the cache in the ~4 screen frames that fit between two 67 ms steps.
  static int seqIndice=-1;static GLuint seqTex;
  for (int c = 0; c < fileiras[r].n; c++) {
    float x = ajustes_conteudo_x() + c * passoFil(r) - scrollX[r];
    if (x + w < 0 || x > NV_TELA_W) continue;
    float f = animFoco[r][c], raio = raioDe(w, h);
    GfxRect card = {x, y, w, h};
    alvoCard(x, y, w, h, r, c);
    // THE RING IS OPTIONAL (Settings > Foco no cartaz — Poster focus). Without it,
    // focus is still conveyed by the poster's size and animation — only the
    // border goes away.
    if (f > .01f && ajustes_borda_foco()) {
      float menor = w < h ? w : h;
      float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
      gfx_cor((GfxRect){x - NV_ANEL_FOCO, y - NV_ANEL_FOCO,
        w + 2*NV_ANEL_FOCO, h + 2*NV_ANEL_FOCO},
        (raio * menor + NV_ANEL_FOCO) / (menor + 2*NV_ANEL_FOCO), ar, ag, ab, f);
    }
    gfx_cor(card, raio, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G, NV_COR_ESQUELETO_B, 1);
    const ColFolder *folder=col_folder(fileiras[r].folders[c]);if(!folder)continue;
    const char *arte = folder->cover;
    // PER POSTER, and not static: says whether THIS frame is drawing the GIF, and
    // the answer changes from poster to poster within the same loop.
    int gifDesenhando = 0;
    GLuint tex = arte && arte[0] ? tex_obter_larg(arte, w) : 0;
    // ACCOUNT GIF, when there is no JPEG sequence (#29).
    //
    // The importer converts `focusGifUrl` into 001.jpg…090.jpg with ffmpeg, and
    // the branch below plays that. But 117 of the package's 169 folders come out
    // with frames==0 — the importer only generates the sequence when the profile
    // carried the URL AT THE TIME of import —, and a folder that comes from the
    // account never has any sequence. For all of those, the only possible
    // animation is the GIF itself.
    //
    // THE SOURCE (#141): focusGifUrl, or the COVER itself when the bytes that
    // arrived from it are a GIF and the account didn't send focusGifUrl. And,
    // when it doesn't animate, ONE line per poster saying why (gifcol_registrar).
    //
    // Only Tizen animates: there gif.c decodes the GIF on its own thread and
    // counts the time. On webOS gif_pode_animar is 0 and the poster stays on the
    // still cover, as today — and the file isn't even requested; only the reason
    // goes to the log. See gif.h.
    if(foco.fileira==r&&foco.coluna==c&&folder->frames<1) {
      int id=fileiras[r].folders[c];Uint32 now=SDL_GetTicks();
      unsigned char magCapa[4], mag[4];
      int temMagCapa=0, daCapa=0, temMag=0;
      GcMotivo motivo=GC_ANIMA;
      const char *fonte;
      char chave[200];
      // The cover's magic only matters without focusGif: it is a cache lookup.
      if(!folder->focusGif[0]&&arte&&arte[0]) temMagCapa=tex_magica(arte,magCapa);
      fonte=gifcol_fonte(folder->focusGif,arte,temMagCapa?magCapa:NULL,&daCapa);
      if(gifcol_focar(&gcFoco,id,fonte,now)) {
        // gif_parar RELEASES THE DECODE THREAD of the previous poster; and gif_textura
        // returns 0 until THIS one's first frame arrives (the texture is a single
        // one, and still holds the last frame of the other).
        gif_parar();
      }
      if(!fonte) motivo=gifcol_sem_fonte(arte,temMagCapa?magCapa:NULL);
      else if(NV_SEM_GIF||ajustes_animacoes_reduzidas()) motivo=GC_REDUZIDAS;
      else if(!gif_pode_animar()) motivo=GC_APARELHO;
      else {
        // THE FILE IS REQUESTED OUTSIDE THE 350 ms delay. Inside it, the download
        // would only start after the delay and the first frame would arrive late;
        // requesting early costs a cache query, which returns NULL until it arrives.
        const char *arq = tex_arquivo(fonte);
        if(!arq) {
          // No file: either it hasn't arrived yet, or it arrived and isn't a GIF (on
          // Tizen only GIFs become files), or it was a GIF and the pruning took
          // it (tex_arquivo already requested it again, once).
          temMag=tex_magica(fonte,mag);
          motivo=!temMag?GC_ARQ_AINDA:(gifcol_eh_gif(mag)?GC_SUMIU:GC_FORMATO);
        } else {
          // gif_animado READS THE WHOLE FILE. Once per poster, and not per frame.
          if(gcFoco.anima<0) {
            gcFoco.anima=gif_animado(arq);
            gcFoco.motivoArq=gifcol_motivo_arquivo(arq,gcFoco.anima,gcFoco.magicaArq);
          }
          if(gcFoco.anima<=0) { motivo=gcFoco.motivoArq; memcpy(mag,gcFoco.magicaArq,4); temMag=1; }
          else if(now-gcFoco.desde>350) {
            // ON EVERY DRAW, without the 67 ms step (1.4.7): the clock is gif.c's,
            // which only uploads the rows that changed when the GIF's frame
            // comes due. The 67 ms step pinned the GIF at 15 fps, below the
            // file's own rhythm.
            GLuint motion=gif_textura(arq,480);
            if(motion){
              tex=motion;
              // THE COVER'S PROPORTION DOES NOT APPLY HERE. Below, the drawing uses
              // tex_aspecto(arte), which is the cover's; the CDN's GIF may come
              // in any proportion. Zero lets the drawing use the frame.
              gifDesenhando=1;
            } else if(gif_recusou(arq)) motivo=GC_ORCAMENTO;
          }
        }
      }
      // THE PROVISIONAL ONES WAIT FOR THE DEADLINE: "not arrived yet" at 200 ms is
      // just a download in progress. The definitive ones go out immediately.
      if(motivo!=GC_ANIMA&&
         ((motivo!=GC_ARQ_AINDA&&motivo!=GC_CAPA_AINDA)||now-gcFoco.desde>GIFCOL_PRAZO_MS)) {
        snprintf(chave,sizeof chave,"%s|%s",folder->groupId,folder->id);
        gifcol_registrar(chave,folder->title,motivo,fonte?fonte:arte,fonte?daCapa:1,
                         temMag?mag:NULL);
      }
    }
    if(foco.fileira==r&&foco.coluna==c&&folder->frames>0 && !NV_SEM_GIF &&
       !ajustes_animacoes_reduzidas()) {
      int id=fileiras[r].folders[c];Uint32 now=SDL_GetTicks();
      if(ultimo!=id){ultimo=id;desde=now;seqIndice=-1;seqTex=0;}
      if(now-desde>350) {
        char frame[700];int index=(int)((now-desde-350)/67)%folder->frames+1;
        // ONLY WHEN THE SEQUENCE'S FRAME CHANGES, and not at 60 per second.
        //
        // This block requested THREE textures from the cache on EVERY frame —
        // the current one and two prefetches — while the index only advances
        // every 67 ms. On a TV at 60 fps that is 180 queries per second to the
        // same three files, each one taking the mutex the two decode threads
        // also contend for, and each one re-marking `ultimoQuadro` of the three
        // entries — which skews the LRU in favor of the sequence and against
        // the visible posters. The GIF branch just above already walked at the
        // right step (`>=67`); this one was left out.
        //
        // The resolved texture is kept between steps, otherwise the poster would
        // go back to the still cover on the frames in which nothing is queried.
        if(index!=seqIndice){
          seqIndice=index;
          snprintf(frame,sizeof frame,"%s/%03d.jpg",folder->frameDir,index);
          // TRANSIENT, and not tex_obter_larg: the frame is worth 67 ms, and requested
          // as a poster it evicted from the cache, one per frame, the posters of
          // the rows above (measured: 15 evictions/s with the screen still).
          seqTex=tex_obter_passageira(frame,480);
          // ONE prefetch, not two: the second only existed to cover the case of the
          // first not having arrived, and at a 67 ms step it arrives. Each
          // frame of the sequence is 480x270 RGBA = 518 KB in the cache; a
          // folder of 90 frames is 46 MB out of a budget of 96.
          snprintf(frame,sizeof frame,"%s/%03d.jpg",folder->frameDir,index%folder->frames+1);
          tex_obter_passageira(frame,480);
        }
        if(seqTex)tex=seqTex;
      }
    }
    if (tex) {
      gfx_tex_aspect_atual = gifDesenhando ? 0.0f : tex_aspecto(arte);
      // PASSES THE FOCUS, as the poster row does. Before it went in as a fixed 0:
      // the COLLECTION card was the only format that didn't brighten, didn't
      // get the specular and didn't respond to focus in any way — the owner's
      // complaint that "there are cards that don't have the focus animations".
      // The shape remains different; the response to focus doesn't.
      gfx_rect(card, tex, GFX_CARD, f, 0, 0, raio, 0, 0, 0, 1);
      gfx_tex_aspect_atual = 0;
      // And the depth applies here too, under the same switch as the posters.
      desenhaProfundidade(card, raio, ajustes_profundidade_posters());
    }
    // The cover itself is the catalog's identity. The name/logo had been drawn
    // again on top of it and created exactly the duplication the user pointed
    // out in Netflix, Prime Video, Disney+ and in the IMDb lists. The row's
    // title stays in the header; inside the card there is only the art, with no
    // veil, badge or auxiliary logo.
  }
}

static const char *heroTrailerYoutube(const char *imdb) {
#ifdef __EMSCRIPTEN__
  size_t j, tam;
  if (!extras_hero_trailer_obter(imdb, heroTrailerYoutubeId,
                                 sizeof heroTrailerYoutubeId)) return NULL;
  tam = strlen(heroTrailerYoutubeId);
  if (tam < 6 || tam > 15) return NULL;
  for (j = 0; j < tam; j++)
    if (!((heroTrailerYoutubeId[j] >= 'A' && heroTrailerYoutubeId[j] <= 'Z') ||
          (heroTrailerYoutubeId[j] >= 'a' && heroTrailerYoutubeId[j] <= 'z') ||
          (heroTrailerYoutubeId[j] >= '0' && heroTrailerYoutubeId[j] <= '9') ||
          heroTrailerYoutubeId[j] == '_' || heroTrailerYoutubeId[j] == '-')) return NULL;
  return heroTrailerYoutubeId;
#else
  (void)imdb;
#endif
  return NULL;
}

// The carousel shares the same contract as the trailer request: it waits while
// the source may still arrive, holds while the element prepares and never
// holds when the preference was turned off. `home_atualizar` calls this
// function before home_trailer_passo, so the deadline is also what releases the
// rotation in the frame in which the trailer failed.
static int heroTrailerSegurando(Uint32 agora) {
  const CatItem *ci;
  if (!ajustes_trailer_hero() || heroTrailerItem != heroAtual) return 0;
  ci = cat_item_exato(heroAtual);
  if (!ci || strcmp(heroTrailerImdb, ci->imdb) != 0) return 0;
  if (trailer_aberto()) {
    if (trailer_tocando()) return 1;
    if (heroTrailerPreparandoAte &&
        (Sint32)(heroTrailerPreparandoAte - agora) >= 0) return 1;
  }
  return !heroTrailerTentado && heroTrailerDesde &&
         agora - heroTrailerDesde <= NV_TRAILER_HERO_MAX_ESPERA_MS;
}

void home_trailer_passo(int topo, float dt, Uint32 agora) {
  const CatItem *ci = NULL;
  int pronto;
  Uint32 decorrido;
  if (!trailer_suportado()) return;
  pronto = topo && focoHero && ajustes_hero_ligado() && ajustes_trailer_hero() &&
           heroDesejado < 0 && heroAtual >= 0 && heroEntra >= 0.999f && heroSai <= 0.001f &&
           !(foco.fileira >= 0 && foco.fileira < nFileiras &&
             (fileiras[foco.fileira].tipo == FILEIRA_CATALOGOS ||
              fileiras[foco.fileira].tipo == FILEIRA_SOCIAL));
  if (pronto) ci = cat_item_exato(heroAtual);
  if (!pronto || !ci || !ci->imdb[0]) {
    // The hero stopped being ready (focus left, art transition, detail on top):
    // close. It is the other closing path that the deadline doesn't see — the
    // emulator showed "estado -1 -> -2 +8613ms" with nothing else.
    if (heroTrailerItem >= 0 && trailer_aberto() && !trailer_cheia()) {
      printf("[trailer] hero: saiu de cena, fecha o trailer %s (estado %d, +%u ms)\n",
             trailer_tocando() ? "tocando" : "sem playing", trailer_estado(),
             heroTrailerDesde ? (unsigned)(agora - heroTrailerDesde) : 0u);
      fflush(stdout);
      trailer_fechar();
    }
    heroTrailerItem = -1; heroTrailerDesde = 0; heroTrailerTentado = 0;
    heroTrailerImdb[0] = 0;
    heroTrailerPreparandoAte = 0; heroTrailerFonte = 0; heroTrailerAppleFalhou = 0;
    heroTrailerFade = 0.0f;
  } else if (heroTrailerItem != heroAtual || strcmp(heroTrailerImdb, ci->imdb) != 0) {
    // The carousel's rotation runs BEFORE this step (home_atualizar): when the
    // preparation deadline expires, heroTrailerSegurando lets go and the hero
    // swaps title in the same frame — the closing happens HERE, not in the
    // deadline branch below. Without this line the log only showed the element
    // disappearing (emulator, 22/09/2026: "estado -1 -> -2 +5157ms" and nothing
    // else).
    if (trailer_aberto() && !trailer_cheia()) {
      printf("[trailer] hero: troca de titulo fecha o trailer %s (estado %d, +%u ms)\n",
             trailer_tocando() ? "tocando" : "sem playing", trailer_estado(),
             heroTrailerDesde ? (unsigned)(agora - heroTrailerDesde) : 0u);
      fflush(stdout);
      trailer_fechar();
    }
    heroTrailerItem = heroAtual; heroTrailerDesde = agora; heroTrailerTentado = 0;
    snprintf(heroTrailerImdb, sizeof heroTrailerImdb, "%s", ci->imdb);
    heroTrailerPreparandoAte = 0; heroTrailerFonte = 0; heroTrailerAppleFalhou = 0;
    heroTrailerFade = 0.0f;
    trailerapple_pedir(ci->imdb, ci->titulo, ci->meta, ci->tipo[0] ? !strcmp(ci->tipo, "series") : 0);
#ifdef __EMSCRIPTEN__
    // The hero's query is only /videos; extras_pedir (profile, credits,
    // related and images) stays reserved for the detail page.
    extras_hero_trailer_pedir(ci->imdb,
                              ci->tipo[0] ? !strcmp(ci->tipo, "series") : 0,
                              ci->tmdb);
#endif
    // IMDb requires a Referer, which no browser lets through (and its CORS only
    // accepts imdb.com): on Samsung only through the recommendations service (#136).
    if (!trailerfonte_tizen() || trailerfonte_imdb_tizen()) trailerimdb_pedir(ci->imdb);
  } else {
    decorrido = agora - heroTrailerDesde;
#ifdef __EMSCRIPTEN__
    // The worker has its own retry window. Calling here is cheap and idempotent
    // while the same source may still arrive; after a transient failure, the
    // cooldown lets the same title try again without depending on a highlight swap.
    if (!heroTrailerTentado)
      extras_hero_trailer_pedir(ci->imdb,
                                ci->tipo[0] ? !strcmp(ci->tipo, "series") : 0,
                                ci->tmdb);
#endif
    // An element that got stuck in buffering can't freeze the home. Closing
    // here also invalidates the old source before the next art comes in.
    if (trailer_aberto() && !trailer_tocando() && heroTrailerPreparandoAte &&
        (Sint32)(agora - heroTrailerPreparandoAte) >= 0) {
      printf("[trailer] hero: sem playing em %d ms (%s, estado %d), %s\n",
             NV_TRAILER_HERO_PREPARA_MS, trailerfonte_nome(heroTrailerQual),
             trailer_estado(),
             heroTrailerFonte == 1 && trailerfonte_depois(trailerfonte_ajuste(), trailerfonte_tizen(), TRF_APPLE)
               ? "tenta a proxima fonte" : "desiste");
      fflush(stdout);
      trailer_fechar();
      heroTrailerPreparandoAte = 0;
      heroTrailerFade = 0.0f;
      if (heroTrailerFonte == 1) {
        heroTrailerAppleFalhou = 1;
        heroTrailerTentado = 0; // a proxima tentativa pode ser YouTube
      } else {
        heroTrailerTentado = 1;
        heroTrailerFonte = 3;
      }
    }
  }
  // trailer_atualizar closes the element that received an error after this step;
  // consuming the mark in the next frame turns only an Apple error into a
  // fallback. A normal close (ended/Back) never falls to YouTube.
  if (heroTrailerFonte == 1 && !trailer_aberto() && trailer_falhou() && !heroTrailerAppleFalhou) {
    printf("[trailer] hero: apple deu erro, %s\n",
           trailerfonte_depois(trailerfonte_ajuste(), trailerfonte_tizen(), TRF_APPLE)
             ? "tenta a proxima fonte" : "fonte fixa, fica a arte");
    fflush(stdout);
    heroTrailerAppleFalhou = 1;
    heroTrailerTentado = 0;
    heroTrailerPreparandoAte = 0;
    heroTrailerFade = 0.0f;
  }
  decorrido = agora - heroTrailerDesde;
  if (pronto && ci && ci->imdb[0] && heroTrailerItem == heroAtual &&
      !trailer_aberto() && !heroTrailerTentado &&
      agora - heroTrailerDesde >= NV_TRAILER_HERO_ESPERA_MS) {
    // THE ORDER is that of the "Fonte do trailer" (Trailer source) setting
    // (trailerfonte.h). Automatic: Apple (matted HLS) before IMDb (MP4 with a
    // letterbox bar, LG) or YouTube (id from the lean TMDB search, Samsung); a
    // fixed source is the only one tried.
    //
    // APPLE GETS THE WHOLE WINDOW (up to NV_TRAILER_HERO_MAX_ESPERA_MS) before
    // the next one, on Samsung too. Before, with a YouTube id in hand, the hero
    // opened it at 1.2 s if Apple hadn't answered yet — and Apple's answer now
    // includes downloading the master to choose the variant (trailerapple.c,
    // varianteMidia), ~0.3 s more. On the emulator that gave YouTube at 90.1 s
    // and Apple ready at 90.4 s; the YouTube embed didn't produce `playing` in
    // 3.5 s (on the TV it falls to "Video player configuration error",
    // #82/#86), and the good trailer was left out.
    // Once the window expires, whoever didn't answer counts as "no trailer" and
    // the queue moves on (trailerfonte_escolher yields to whoever answered empty).
    TrailerCandidatos c;
    TrailerDecisao d;
    const char *u = NULL;
    int qual = 0, venceu = decorrido >= NV_TRAILER_HERO_MAX_ESPERA_MS;
    memset(&c, 0, sizeof c);
    c.apple = trailerapple_url(ci->imdb);
    c.appleRespondeu = trailerapple_respondeu(ci->imdb) || venceu;
    c.appleFalhou = heroTrailerAppleFalhou;
    if (!trailerfonte_tizen() || trailerfonte_imdb_tizen()) {
      c.imdb = trailerimdb_url(ci->imdb, NULL);
      c.imdbRespondeu = trailerimdb_respondeu(ci->imdb) || venceu;
    } else c.imdbRespondeu = 1;
#ifdef __EMSCRIPTEN__
    // NO YOUTUBE ON SAMSUNG'S HIGHLIGHT (#136). The embed's iframe costs seconds
    // of main thread on this TV — AU7000 log: raf-max=1034 ms,
    // longtask-max=934 ms attributed to the iframe, FPS=6.7 — and then falls to
    // error 153 ("Video player configuration error") and the hero closes
    // without `playing` at 6.5 s. The highlight swaps on every arrow: it is the
    // worst place for it. Here only <video> (Apple, IMDb); YouTube stays on the
    // title page. The TMDB list is still requested (heroTrailerYoutube), but
    // doesn't open.
    (void)heroTrailerYoutube;
    c.youtube = NULL;
    c.youtubeRespondeu = 1;
#else
    c.youtubeRespondeu = venceu;
#endif
    d = trailerfonte_escolher(trailerfonte_ajuste(), trailerfonte_tizen(), &c, &u, &qual);
    if (d == TRF_ESPERA && !venceu) goto trailer_hero_fim;
    if (d == TRF_ABRE && u) {
      // 1 = Apple (its error frees ONE attempt of the next source), 2 = the last
      // in the queue (YouTube or IMDb: its error/deadline is the end). LG's IMDb
      // counted as 1, and its error reopened IMDb itself in a loop.
      int ultima = qual != TRF_APPLE;
      heroTrailerTentado = 1;
      heroTrailerFonte = ultima ? 2 : 1;
      heroTrailerQual = qual;
      heroTrailerPreparandoAte = heroTrailerPrazoPreparacao(agora);
      trailer_abrir(u, heroArteRect, 0, 0);
      // trailer_abrir is void for compatibility with the native player; in the
      // browser it can still refuse the creation (canvas missing). Treating that
      // as a source error avoids leaving the attempt marked forever.
      if (!trailer_aberto()) {
        heroTrailerPreparandoAte = 0;
        if (ultima) {
          heroTrailerTentado = 1;
          heroTrailerFonte = 3;
        } else {
          heroTrailerAppleFalhou = 1;
          heroTrailerTentado = 0;
          heroTrailerFade = 0.0f;
        }
      }
    } else {
      // With no source after the budget, lets the art and the carousel carry on.
      printf("[trailer] hero: sem fonte em %u ms (ajuste %d, apple %s), fica a arte\n", decorrido,
             trailerfonte_ajuste(),
             heroTrailerAppleFalhou ? "falhou" : trailerapple_respondeu(ci->imdb) ? "sem trailer" : "sem resposta");
      fflush(stdout);
      heroTrailerTentado = 1;
      heroTrailerFonte = 3;
      heroTrailerFade = 0.0f;
    }
  }
trailer_hero_fim:
  { float alvo = (heroTrailerItem >= 0 && heroTrailerItem == heroAtual &&
                  trailer_aberto() && !trailer_cheia() && trailer_tocando()) ? 1.0f : 0.0f;
    heroTrailerFade = anim_mola(heroTrailerFade, alvo, dt, NV_MOLA_SCROLL); }
}

void home_desenhar(Uint32 agora) {
  // THE FOCUSED POSTER'S RIM is a user setting, and it lives in the GFX_CARD
  // shader (it is not a rectangle drawn on top): that is why it goes through a
  // module variable, once per frame, and not in each call.
  gfx_borda_foco_atual = ajustes_borda_foco() ? 1.0f : 0.0f;
  desenhaFundo();
  float pd = detail_progresso();
  if (ajustes_hero_ligado()) desenhaHero(agora, pd);
  if (ajustes_hero_ligado())
    ponteiro_alvo(0, 0, NV_TELA_W, NV_SHELF_TOP - 96, ponteiroHero, NULL, 0, 0);

  // DETAIL OPENING: the rows GO DOWN and fade; the background art stays.
  //
  // It is the movement the owner described — "only the posters go down and keep
  // the background". The detail no longer flies out of the card: its art comes
  // in full screen gaining opacity, so what the eye follows is the rows
  // leaving. Going down 8% of the screen height is enough to read as an exit
  // without the last row vanishing before its time.
  //
  // The `pd` comes from the SAME spring the detail uses to draw (detail_progresso),
  // and not from a clock of its own: two clocks would fall out of step and the
  // home would leave early or late relative to the art coming in.
  float descida = pd * NV_TELA_H * 0.08f;
  if (pd >= 0.996f) return;   // detalhe assentado: nada da home aparece

  // ROWS VIEWPORT. `.home-modern-rows-viewport` (components.css:6929) is an
  // absolute block with bottom:0, height 52% and overflow-y:auto — that is, the
  // rows scroll INSIDE the bottom 52% and what rises beyond that is CLIPPED. The
  // port drew the rows loose over the whole screen, and that is why a row
  // leaving through the top showed up crossing the hero block instead of
  // vanishing. The hero doesn't scroll: only its content changes with focus.
  gfx_recorte(0, NV_SHELF_TOP-96, NV_TELA_W, NV_TELA_H - NV_SHELF_TOP+96);
  float y = NV_SHELF_TOP - scrollY + descida;
  // NO ROWS. This is not startup (there the home shows the package's catalog or
  // the cache's): it is the case where the person turned all of them off in
  // Settings. Without text, the hero alone with the rest of the screen empty
  // reads as a freeze — and they would have no way to guess that they were the
  // ones who erased the home.
  if (nFileiras < 1) {
    float tx = ajustes_conteudo_x();
    TxtLinha t = txt_linha(TXT_COND_ROW_TITULO, "Nenhuma fileira ativa", 240, 241, 245, 255);
    txt_desenhar(t, tx, NV_SHELF_TOP);
    txt_bloco(TXT_COND_CAPTION,
              "Ative fileiras em Ajustes, na categoria Fileiras da Home.",
              183, 186, 194, tx, NV_SHELF_TOP + t.h + 14.0f,
              NV_TELA_W - tx - NV_HOME_SAFE_RIGHT, 34, 1, 2);
  }
  // CASCADE ENTRY. Re-enters when the rows were off screen for a while — BUT NOT
  // on return from the detail: there they already rise back through the detail's
  // own spring (`descida`), and two animations in the same gesture would fall
  // out of step.
  int reentra = (!fileirasVistasEm || agora - fileirasVistasEm > 1500u) && pd <= 0.001f;
  int ordemFil = 0;
  fileirasVistasEm = agora ? agora : 1u;
  // THE FOCUS LIGHT: one sweep per new focus, none with the key held down.
  float varreFoco = revela_varre(&revVarre,
                                 focoHero ? -1 : foco.fileira * 64 + foco.coluna, agora);
  for (int r = 0; r < nFileiras; r++) {
    TipoFileira tipo = fileiras[r].tipo;
    float fade=anim_clamp((y-(NV_SHELF_TOP-80))/80,0,1);
    gfx_opacidade_grupo=fade*fade*(3-2*fade);
    const float grupoFil = gfx_opacidade_grupo;
    { int n = fileiras[r].n;
      int visivel = y < NV_TELA_H && y + NV_LEGACY_ROW_HEAD_H + alturaFil(r) > NV_SHELF_TOP - 96;
      // A row that just gained items (the catalog arrived) or the return after an
      // absence. Only the VISIBLE ones: the ones below will already be settled
      // when focus goes down to them.
      if (n > 0 && visivel && (reentra || filNAntes[r] == 0))
        filEntraEm[r] = agora + (Uint32)(ordemFil * NV_ENTRA_FIL_MS);
      else if (!visivel)
        filEntraEm[r] = 0;
      if (visivel && n > 0) ordemFil++;
      filNAntes[r] = n;
      // Settled for good: zero it so the card asks for free.
      if (filEntraEm[r] && (Sint32)(agora - filEntraEm[r]) >
          (Sint32)(NV_ENTRA_MS + NV_ENTRA_PASSO_MS * NV_ENTRA_MAX_COL + 40))
        filEntraEm[r] = 0;
      gfx_opacidade_grupo = grupoFil * revela_entra(filEntraEm[r], 0.0f, agora); }
    float lw = larguraFil(r);
    float lh = alturaFil(r), passo = passoFil(r);
    float artH = lh;
    // `y` is the top of the row's header; the cards start after the title.
    // Separating the two prevents the next row's title from being drawn over
    // the previous row's art when the row has tall cards.
    float cardY = y + NV_LEGACY_ROW_HEAD_H;

    int deitado = editorial(tipo) || ((tipo != FILEIRA_CONTINUE) && ajustes_posteres_deitados());
    int rotuloFora = temRotulo(tipo);
    if (y < NV_TELA_H + 200 && y + NV_LEGACY_ROW_HEAD_H + lh > -200) {
      // `catalogTypeSuffixEnabled`. formatCatalogRowTitle (homeUtils.js:62) does
      // `if (!showTypeSuffix) return base;` — returns the capitalized name and
      // that's it. Here the suffix is removed in the DRAWING and not in
      // discovery, otherwise the preference would only apply after the network
      // brought the catalogs again — that is, only on the next startup.
      const char *rotFil = fileiras[r].titulo;
      char semSufixo[96];
      if (!ajustes_sufixo_tipo() && rotFil) {
        const char *corte = strstr(rotFil, " - ");
        const char *ultimo = NULL;
        while (corte) { ultimo = corte; corte = strstr(corte + 3, " - "); }
        if (ultimo && (!strcmp(ultimo + 3, "Filme") || !strcmp(ultimo + 3, "S\xc3\xa9rie")
                       || !strcmp(ultimo + 3, i18n("Filme")) || !strcmp(ultimo + 3, i18n("S\xc3\xa9rie")))) {
          size_t n = (size_t)(ultimo - rotFil);
          if (n >= sizeof semSufixo) n = sizeof semSufixo - 1;
          memcpy(semSufixo, rotFil, n);
          semSufixo[n] = 0;
          rotFil = semSufixo;
        }
      }
      TxtLinha tl = txt_linha_corta(TXT_COND_ROW_TITULO, rotFil, 245, 246, 249, 255,
                                    NV_TELA_W - ajustes_conteudo_x() - 180);
      txt_desenhar(tl, ajustes_conteudo_x(), y);
      if(tipo==FILEIRA_SOCIAL) {
        const char *marca=extras_caminho_marca_nome("trakt_wordmark");
        GLuint logo=tex_obter(marca);float ap=logo?tex_aspecto(marca):2.66f;
        if(ap<=0)ap=2.66f;
        if(logo)gfx_rect((GfxRect){ajustes_conteudo_x()+tl.w+18,y+(tl.h-30)*.5f,30*ap,30},
                         logo,GFX_MARCA,0,0,0,0,.95f,.93f,.94f,1);
      }
      if(!strncmp(fileiras[r].catId,"ai_",3)) {
        TxtLinha ai=txt_linha(TXT_COND_HERO_META,"AI-powered",183,192,219,255);
        txt_desenhar(ai,ajustes_conteudo_x()+tl.w+22,y+(tl.h-ai.h)*.5f);
      }
      if (foco.fileira == r && !focoHero) {
        char pos[32];
        if (foco.coluna < fileiras[r].n)
          snprintf(pos, sizeof pos, "%d / %d", foco.coluna + 1, fileiras[r].n);
        else snprintf(pos, sizeof pos, "Ver tudo");
        // DARK PILL BEHIND THE COUNTER. The bottom row runs over the highlight's
        // art, and gray 186 directly over a light background vanished — the "See
        // all" at the end of the row became a stray "all" on the C9 (22/09, light
        // art of One Night Only). The veil only darkens the left, where the title
        // lives; on the right the art arrives almost raw.
        char posTr[32];
        snprintf(posTr, sizeof posTr, "%s", foco.coluna < fileiras[r].n ? pos : i18n(pos));
        TxtLinha lp = txt_linha(TXT_COND_HERO_META, posTr, 238, 240, 245, 255);
        float px = NV_TELA_W - NV_HOME_SAFE_RIGHT - lp.w, py = y + (tl.h - lp.h)*.5f;
        gfx_cor((GfxRect){ px - 16.0f, py - 6.0f, lp.w + 32.0f, lp.h + 12.0f }, 0.5f,
                0.04f, 0.045f, 0.055f, 0.62f);
        txt_desenhar(lp, px, py);
      }
      if (tipo == FILEIRA_CATALOGOS) {
        desenhaAtalhos(r, cardY);
        y += NV_LEGACY_ROW_HEAD_H + alturaTotalFil(r) + fileiraGap();
        continue;
      }

      // "VER TUDO" (See all) CARD at the end of the row. Drawn before the posters'
      // loop so it doesn't inherit its variables; it is not a title and uses no art.
      //
      // MEASURED on the web (.home-seeall-card-inner): 2 px frame in
      // rgba(255,255,255,0.12) over rgba(255,255,255,0.06), arrow and label
      // stacked and centered. When focused, the frame lights up.
      if (fileiras[r].verTudo) {
        int c = fileiras[r].n;
        float f = animFoco[r][c];
        float esc = 1.0f + escalaDe(tipo) * f;
        float w = lw * esc, h = artH * esc;
        float cx = ajustes_conteudo_x() + c * passo - scrollX[r] + lw * 0.5f;
        float cy = cardY + artH * 0.5f;
        if (cx > -lw * 1.5f && cx < NV_TELA_W + lw) {
          float px = cx - w * 0.5f, py = cy - h * 0.5f;
          // Focus may enlarge the card. At 4:3 it can't rise over the row's
          // title; the expansion happens downward, preserving the reference's
          // visual separation.
          if (tipo == FILEIRA_DESTAQUE_QUADRADO && py < cardY) py = cardY;
          float raio = raioDe(w, h);
          GfxRect r0 = { px, py, w, h };
          alvoCard(px, py, w, h, r, c);
          float lum = 0.06f + 0.10f * f;
          gfx_cor(r0, raio, 1, 1, 1, lum);
          gfx_rect(r0, 0, GFX_ANEL, 0, 2.0f / h, 0, raio,
                   1, 1, 1, (0.12f + 0.70f * f));
          { TxtLinha ls = txt_linha(TXT_TITULO2, "\xe2\x86\x92",
                                    236, 237, 242, 255);
            TxtLinha lr = txt_linha(TXT_COND_ROW_TITULO, "Ver tudo",
                                    f > 0.5f ? 255 : 190, f > 0.5f ? 255 : 194,
                                    f > 0.5f ? 255 : 203, 255);
            float bloco = ls.h + 14.0f + lr.h;
            float by = py + (h - bloco) * 0.5f;
            txt_desenhar_alpha(ls, px + (w - ls.w) * 0.5f, by, 0.95f);
            txt_desenhar_alpha(lr, px + (w - lr.w) * 0.5f,
                               by + ls.h + 14.0f, 1.0f); }
        }
      }

      for (int passe = 1; passe < 2; passe++) {
        for (int c = 0; c < fileiras[r].n; c++) {
          float f = animFoco[r][c];
          if (passe == 0 && f < 0.01f) continue;
          float esc = 1.0f + escalaDe(tipo) * f;
          float w = lw * esc, h = artH * esc;
          // EXPANSION AT REST. `abre` is only nonzero on this row's focused card;
          // the ones AFTER it are pushed by the same measure.
          //
          // The height doesn't enter the computation: in the reference it
          // doesn't change, and the card grows only to the right from a still
          // left edge.
          float abre = (r == expFileira && c == expColuna) ? expAbre : 0.0f;
          float larguraAberta = artH * esc * NV_EXP_ASPECTO;
          // Cascade: delay by the VISIBLE column, not the absolute one — a row
          // scrolled to column 20 enters through the first card on screen.
          float entra = 1.0f;
          if (filEntraEm[r]) {
            int c0 = passo > 0.0f ? (int)(scrollX[r] / passo) : 0;
            int ordem = c - c0;
            if (ordem < 0) ordem = 0;
            if (ordem > NV_ENTRA_MAX_COL) ordem = NV_ENTRA_MAX_COL;
            entra = revela_entra(filEntraEm[r], ordem * NV_ENTRA_PASSO_MS, agora);
          }
          gfx_opacidade_grupo = grupoFil * entra;
          float empurra = 0.0f;
          // The push is measured on the open card WITH its focus scale, not on the
          // scale-1 one: the open one measures artH*escF*16/9 and the push counted
          // artH*16/9 — missing (escF-1)*artH*16/9 ≈ 40 px, and the neighbor on
          // the right ended up under the open one ("some cards when they open end
          // up on top of the other", 20/09/2026). With the neighbor pushed by the
          // right measure only the normal slack of a focused card remains.
          if (r == expFileira && expAbre > 0.0f && c > expColuna) {
            float escF = 1.0f + escalaDe(tipo) * animFoco[r][expColuna];
            empurra = (artH * escF * NV_EXP_ASPECTO - lw * escF) * expAbre;
          }
          if (abre > 0.0f) w = lw * esc + (larguraAberta - lw * esc) * abre;
          float cx = ajustes_conteudo_x() + c * passo - scrollX[r] + lw * 0.5f
                   + empurra + (w - lw * esc) * 0.5f;
          // No lift: on the web the focused card doesn't move from its place. What
          // shifts here is only the entry cascade, and only while it lasts.
          float cy = cardY + artH * 0.5f + (1.0f - entra) * NV_ENTRA_DY;
          if (cx < -lw * 1.5f || cx > NV_TELA_W + lw) continue;
          float px = cx - w * 0.5f, py = cy - h * 0.5f;
          // Focus may enlarge the card. At 4:3 it can't rise over the row's
          // title; the expansion happens downward, preserving the reference's
          // visual separation.
          if (tipo == FILEIRA_DESTAQUE_QUADRADO && py < cardY) py = cardY;

          if (passe == 0) {
            // No shadow. It existed to separate the card from the background, but over
            // colorful art it becomes a dark halo around the focused item — and the
            // device doesn't have that: there focus is marked by scale and brightness.
            (void)f;
            continue;
          }
          alvoCard(px, py, w, h, r, c);

          const int idxCat = fileiraItemIndice(&fileiras[r], c);
          if(tipo==FILEIRA_TOP10 && fileiras[r].stackN) {
            // No backing plate: the stacked posters already form the card.
            int count=fileiras[r].stackN<6?fileiras[r].stackN:6;
            for(int k=0;k<count;k++) {
              const CatItem *it=cat_item_exato(idxCat+k);if(!it)continue;
              GfxRect pr={px+20+k*78,py+18,178,h-72};
              const char *pa=arte_por_formato(it,0);
              GLuint tx=pa?tex_obter_larg(pa,178):0;
              if(tx){gfx_tex_aspect_atual=tex_aspecto(pa);gfx_rect(pr,tx,GFX_CARD,0,0,0,.055f,1,1,1,1);gfx_tex_aspect_atual=0;}
              else desenhaArteAusente(pr,.055f,it,1);
            }
            txt_desenhar(txt_linha(TXT_COND_CAPTION,"TOP 100   ·   Explorar primeiros 10",242,235,248,255),px+24,py+h-42);
            if(foco.fileira==r)temItemFoco=0;
            continue;
          }
          if(tipo==FILEIRA_SOCIAL && fileiras[r].ini<0) {
            GfxRect b={px,py,w,h};
            gfx_cor(b,.055f,.115f,.09f,.15f,1);
            if(f>.01f)gfx_rect(b,0,GFX_ANEL,0,.008f,0,.055f,.95f,.93f,.99f,f);
            txt_desenhar(txt_linha_corta(TXT_COND_CALLOUT,"Entre amigos",240,234,248,255,w-48),px+24,py+24);
            txt_desenhar(txt_linha_corta(TXT_COND_CAPTION,"Nenhuma atividade disponível agora.",195,183,211,255,w-48),px+24,py+91);
            txt_desenhar(txt_linha_corta(TXT_COND_CAPTION,"Siga pessoas no Trakt para descobrir mais.",195,183,211,255,w-48),px+24,py+126);
            txt_desenhar(txt_linha_corta(TXT_COND_CAPTION,"OK · Conferir conexão",240,231,250,255,w-48),px+24,py+h-50);
            if(foco.fileira==r)temItemFoco=0;
            continue;
          }
          const CatItem *cItem = cat_item_exato(idxCat);
          if(tipo==FILEIRA_SOCIAL && cItem) {
            if(foco.fileira==r)temItemFoco=0;
            // Social activity needs context, not a second hero.
            // No panel and no outline: the home's neutral stage does the work
            // of a background. The image has a smaller editorial role, a
            // thumbnail of the work, while authorship and action breathe
            // directly on the screen.
            const float conteudoTopo=py+24.0f;
            const float conteudoBase=py+h-24.0f;
            const float arteW=134.0f;
            const float arteX=px+w-24.0f-arteW;
            const char *thumbPath=cItem->poster[0]?cItem->poster:
                                  (cItem->backdrop[0]?cItem->backdrop:NULL);
            if(thumbPath){GLuint thumb=tex_obter_larg(thumbPath,arteW);
              if(thumb){GfxRect tr={arteX,conteudoTopo,arteW,conteudoBase-conteudoTopo};
                gfx_tex_aspect_atual=tex_aspecto(thumbPath);
                gfx_rect(tr,thumb,GFX_CARD,0,0,0,.055f,0,0,0,1);gfx_tex_aspect_atual=0;
              }
            }
            // Larger avatar, centered on the same vertical band as the art.
            // The common axis gives the composition the look of an editorial
            // profile, instead of a loose avatar at the top and a separate
            // thumbnail below.
            float d=120.0f, ax=px+24.0f, ay=py+(h-d)*.5f;
            GfxRect avatar={ax,ay,d,d};
            GLuint foto=cItem->socialAvatar[0]?tex_obter_larg(cItem->socialAvatar,220):0;
            // Focus is a disc behind the image, never a stroke on top.
            // That way the two circumferences share the same center and the
            // ring stays uniform even at the row's upper limit.
            float pad=5.0f*f;
            if(f>.01f)gfx_rect(avatar,0,GFX_DISCO,0,0,0,0,.96f,.96f,.98f,f);
            GfxRect miolo={ax+pad,ay+pad,d-pad*2,d-pad*2};
            gfx_rect(miolo,0,GFX_DISCO,0,0,0,0,.15f,.16f,.18f,1);
            if(foto){gfx_tex_aspect_atual=tex_aspecto(cItem->socialAvatar);
              gfx_rect(miolo,foto,GFX_AVATAR,0,0,0,0,1,1,1,1);gfx_tex_aspect_atual=0;}
            else {char inicial[8]="?";const char *nome=cItem->socialNome[0]?cItem->socialNome:cItem->pais;
              if(nome[0]){size_t z=1;while(z<4 && (nome[z]&0xc0)==0x80)z++;memcpy(inicial,nome,z);inicial[z]=0;}
              TxtLinha l=txt_linha(TXT_TITULO2,inicial,235,236,240,255);txt_desenhar(l,ax+(d-l.w)*.5f,ay+(d-l.h)*.5f);}
            float tx=ax+d+24.0f,tw=thumbPath?arteX-tx-24.0f:w-192.0f;
            TxtLinha nome=txt_linha_corta(TXT_COND_CW_TITULO,cItem->socialNome[0]?cItem->socialNome:cItem->pais,245,245,247,255,tw);
            txt_desenhar(nome,tx,conteudoTopo);
            TxtLinha acao=txt_linha_corta(TXT_MINI,cItem->socialAcao[0]?i18n(cItem->socialAcao):cItem->provNome,181,185,196,255,tw);
            txt_desenhar(acao,tx,conteudoTopo+38.0f);
            TxtLinha titulo=txt_linha_corta(TXT_COND_CW_META,cItem->titulo,228,231,239,255,tw);
            txt_desenhar(titulo,tx,conteudoTopo+92.0f);
            TxtLinha ep=txt_linha_corta(TXT_MINI,cItem->temporada?cItem->direcao:i18n("Filme"),181,185,196,255,tw);
            txt_desenhar(ep,tx,conteudoTopo+130.0f);
            TxtLinha fonte=txt_linha_corta(TXT_MINI,cItem->provNome[0]?cItem->provNome:"Trakt",155,161,174,255,tw);
            txt_desenhar(fonte,tx,conteudoBase-14.0f);
            if(f>.1f){TxtLinha ver=txt_linha(TXT_MINI,"Ver perfil",235,237,244,255);txt_desenhar_alpha(ver,tx,conteudoBase-40.0f,f);}
            continue;
          }
          const char *caminho = NULL;
          // A LANDSCAPE card asks for landscape art. On the web the landscape card's
          // poster comes from `landscapePoster` -> `background` -> `backdrop` ->
          // `poster` (homeScreen.js:3155), not from the 2:3 poster — using the
          // portrait here would make the shader crop everyone's head to fit 16:9.
          // Open, the card shows the LANDSCAPE art: that is what it opens for.
          // The swap happens halfway, when the frame already has a 16:9 width
          // and the portrait would start being cropped ugly.
          caminho = (tipo == FILEIRA_CONTINUE || tipo == FILEIRA_RETORNO)
                      ? arte_continuar_do_item(cItem)
                      : arte_por_identidade(idxCat, abre > 0.5f || deitado);

          // `!focoHero` IS THE CONDITION THAT WAS MISSING HERE, and it is the same
          // defect the focus ring had already solved ten lines above (line 1747).
          //
          // With the highlight focused, `foco` keeps pointing to row 0, column 0
          // — it isn't zeroed, so that going down returns the person to the place
          // they left. This block runs AFTER the highlight in the same frame
          // (cards are drawn below it), so it overwrote the itemFoco the
          // highlight had just filled in.
          //
          // Effect reported by the owner: "the hero always selects the first
          // movie, no matter which one appears". It was literal — OK always
          // opened the first card of the first row, because it was the last to
          // write to itemFoco before app.c read it.
          if (!focoHero && focus_indice(&foco, r, c)) {
            GfxRect aqui = { px, py, w, h };
            itemFoco.indice = idxCat;
            itemFoco.rect   = aqui;
            itemFoco.arte   = caminho;
            itemFoco.titulo = cItem ? cItem->titulo : NULL;
            itemFoco.genero = cItem ? cItem->genero : NULL;
            itemFoco.meta   = cItem ? cItem->meta : NULL;
            temItemFoco = 1;
          }
          // Asks for the card's REAL width: it is this row that multiplies.
          // With the single ceiling of 640 each poster cost 2.4 MB and the cache
          // blew up at ~40 textures, evicting what was still on screen.
          GLuint t = caminho ? tex_obter_larg(caminho, w) : 0;
          // ARTE CHEGANDO: so esvanece quem foi visto esperando (revela.h).
          float aArte = revela_arte(&revArte[r][c], t != 0, agora);
          // FOCUS RING: 4 px of #FFFFFF, OUTSIDE the art.
          //
          // It was 2 px of #f5f5f5, taken from the WEB app's `box-shadow`.
          // MEASURED on the reference device (TCL, same card, same row): 4 solid
          // px of #FFFFFF, x 102->105 with no ramp. Ours measured 2 px with
          // antialiasing (#A1A1A2 -> #C6C6C7 -> #E3E3E4 -> #F3F3F3) and the ramp
          // already went into the art.
          //
          // At 3 m distance, 2 px soft gray against 4 px solid white is the
          // difference between seeing where you are and hunting for the focus on
          // the screen. The same value appears on the episode card and detail
          // button in the reference: it is ONE number for the whole app
          // (NV_DETW_ANEL was already 4 and was only used in the detail).
          float raio = raioDe(w, h);
          if (f > 0.01f && ajustes_borda_foco()) {
            GfxRect borda = { px - NV_ANEL_FOCO, py - NV_ANEL_FOCO,
                              w + NV_ANEL_FOCO * 2, h + NV_ANEL_FOCO * 2 };
            float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
            // OUTER RADIUS = poster radius + ring thickness, in pixels,
            // normalized by the BORDER's smaller side. Passing the poster's
            // `raio` directly gave an outer corner tighter than the inner one —
            // the "ugly tips" in the owner's photo (21/09/2026); it is the
            // computation the collections row already did.
            { float menor = w < h ? w : h;
              gfx_cor(borda, (raio * menor + NV_ANEL_FOCO) / (menor + 2 * NV_ANEL_FOCO),
                      ar, ag, ab, f); }
          }
          GfxRect card = { px, py, w, h };
          // CARD WITHOUT ART: solid surface, not the void. Without this the card
          // was the color of the background — MEASURED: #242429 over #252629,
          // a difference of (1,2,0), contrast 1.0:1. It was literally invisible,
          // and was the origin of the complaint "not all posters show up": they
          // showed up, in the exact tone of the background. The reference draws
          // #2C2C2C in the exact box.
          if (t) {
            // NO OSCILLATING PARALLAX on the focused card.
            //
            // There used to be a sin/cos of the clock here moving the focused
            // card's art forever — a tvOS-style "breathing". The reference does
            // NOT have it, and the proof is direct: the device's screenrecord only
            // writes a frame when something changes on screen, and after
            // navigation settled it went 1.8 s and 2.4 s WITHOUT EMITTING A SINGLE
            // FRAME, in two different recordings. A truly still screen, not an
            // "almost" still one.
            //
            // Besides not existing there, it was the worst kind of animation for
            // this GPU: it forced redrawing the whole row on every frame forever,
            // and the dominant cost here is fill rate.
            // The 4:3 variant must occupy the whole frame. GFX_CARD has a
            // contain fallback for posters served by landscape catalogs; here the
            // shape was already chosen as editorial, so the cover crop is
            // intentional and limited to this option.
            gfx_card_forcar_cover_atual = tipo == FILEIRA_DESTAQUE_QUADRADO ? 1.0f : 0.0f;
            gfx_tex_aspect_atual = tex_aspecto(caminho);
            // The skeleton stays underneath only while the art fades in: a
            // drawing the size of the card for ~220 ms, and then none.
            if (aArte < 0.999f)
              gfx_cor(card, raio, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G,
                      NV_COR_ESQUELETO_B, 1.0f);
            if (!focoHero && focus_indice(&foco, r, c)) gfx_varre_atual = varreFoco;
            gfx_rect(card, t, GFX_CARD, f, 0.0f, 0.0f,
                     raio, 0, 0, 0, aArte);
            gfx_varre_atual = 0.0f;
            gfx_tex_aspect_atual = 0.0f;
            gfx_card_forcar_cover_atual = 0.0f;
          } else {
            // CARD WITHOUT ART: SOLID and visible surface, not the void.
            //
            // Here it was #242429 (0.14,0.14,0.16) — MEASURED against the
            // background there was then, #252629: a difference of (1,2,0),
            // contrast 1.0:1. The card existed and was literally invisible, and
            // that was the origin of the complaint "not all posters show up".
            // They showed up, in the exact tone of the background, and the only
            // sign was the focus ring around an empty rectangle — which reads as
            // BROKEN, not as loading.
            //
            // The reference uses #2C2C2C over #0D0D0D: luminance ~22x the
            // background's, impossible not to see.
            //
            // LOADING IS NOT UNAVAILABLE. While the cache hasn't said the art
            // failed, the card shows the skeleton with the light passing and the
            // name; "Arte indisponivel" (Art unavailable) is for when it really
            // doesn't come.
            if (caminho && !tex_falhou(caminho)) desenhaCarregando(card, raio, cItem);
            else desenhaArteAusente(card, raio, cItem, 1.0f);
          }
          // WATCHED BADGE: white disc with a dark "v", in the poster's top-right
          // corner. The reference has it and we had no indicator at all on the
          // home — without it you can't scan a row and see what has already been
          // watched, which is the screen's main use.
          //
          // >= 90% is "watched", not 100%: almost nobody watches the credits, and
          // the player itself already rounds to the end when less than a minute
          // remains (player_encerrar). Marking only at 100% would leave out
          // precisely what was just watched.
          //
          // MEASURED on the web (.title-watched-badge, components.css:4744): 34 px
          // disc at 14 px from the corner, background in the ACCENT COLOR
          // (--secondary-color), 28 px icon in on-secondary. FIXED size, not
          // proportional to the card: it was `w * 0.16`, and on the open card (w
          // ~730) it became a 117 px disc — the "badge" the owner photographed
          // and asked what it was.
          //
          // The "v" is the check.png icon (art/icones, with the .svg beside it),
          // not two rectangles: gfx_rect doesn't rotate, and the two horizontal
          // strokes read as a "—" dash, not as a check. It is not visto.png: that
          // is an EYE, the one on the detail's "mark as watched" button, and on
          // the 34 px disc it became an eye over the poster.
          if (cItem && cItem->progresso >= 90 && tipo != FILEIRA_CONTINUE) {
            float d = 34.0f;
            float mx = px + w - d - 14.0f, my = py + 14.0f;
            GfxRect disco = { mx, my, d, d };
            float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
            // Shallow shadow (box-shadow 0 14px 24px .3 in the reference): separates
            // the light disc from a light poster without becoming a halo.
            { GfxRect sombra = { mx, my + 3.0f, d, d };
              gfx_cor(sombra, 0.5f, 0, 0, 0, 0.28f); }
            gfx_cor(disco, 0.5f, ar, ag, ab, 1.0f);
            { float ic = 22.0f;
              GfxRect g = { mx + (d - ic) * 0.5f, my + (d - ic) * 0.5f, ic, ic };
              gfx_icone(g, "check", 0.08f, 0.08f, 0.09f, 1.0f); }
          }

          // `cardDepthEnabled` plus the per-section switch: `cardDepthPosters`
          // on the catalog rows, `cardDepthContinueWatching` on the first.
          desenhaProfundidade(card, raio,
                              tipo == FILEIRA_CONTINUE ? ajustes_profundidade_cw()
                                                       : ajustes_profundidade_posters());

          // --- posterLabelsEnabled ---------------------------------------
          // LANDSCAPE card: the caption goes INSIDE the frame, over a gradient
          // covering 54% of the height, with 14 of side inset and 12 from the
          // base (.home-poster-landscape-copy). PORTRAIT card: it goes BELOW the
          // poster, in a block 74 tall with 8 of top padding (.home-poster-copy).
          if (tipo != FILEIRA_CONTINUE && tipo != FILEIRA_RETORNO && !editorial(tipo) && ajustes_rotulos_poster() && cItem) {
            const char *nome = cItem->titulo[0] ? cItem->titulo : NULL;
            const char *sub  = cItem->genero[0] ? cItem->genero : NULL;
            if (deitado && nome) {
              GfxRect veu = { px, py + h * (1.0f - NV_LAND_VEU), w, h * NV_LAND_VEU };
              gfx_rect(veu, 0, GFX_VEU, 0, 0, 0, raio, 0, 0, 0, 0.80f);
              float maxW = w * NV_LAND_COPY_MAXW;
              float bx = px + NV_LAND_COPY_PAD;
              TxtLinha tn = txt_linha_corta(TXT_COND_CAPTION, nome, 245, 246, 250, 255, maxW);
              if (sub) {
                TxtLinha ts = txt_linha_corta(TXT_MINI, sub, 200, 202, 210, 255, maxW);
                txt_desenhar_alpha(ts, bx, py + h - NV_LAND_COPY_BASE - ts.h, 0.85f);
                txt_desenhar_alpha(tn, bx,
                                   py + h - NV_LAND_COPY_BASE - ts.h - 4.0f - tn.h, 0.98f);
              } else {
                txt_desenhar_alpha(tn, bx, py + h - NV_LAND_COPY_BASE - tn.h, 0.98f);
              }
            } else if (rotuloFora && nome) {
              float bx = px + NV_POSTER_COPY_PADX;
              float by = py + h + NV_POSTER_COPY_PADT;
              float maxW = w - NV_POSTER_COPY_PADX * 2.0f;
              // 16/500 and 13/400 rgba(255,255,255,.7) — the bodies of
              // .home-poster-title and .home-poster-subtitle.
              TxtLinha tn = txt_linha_corta(TXT_COND_CAPTION2, nome, 245, 246, 250, 255, maxW);
              txt_desenhar_alpha(tn, bx, by, 0.98f);
              if (sub) {
                TxtLinha ts = txt_linha_corta(TXT_MINI, sub, 255, 255, 255, 255, maxW);
                txt_desenhar_alpha(ts, bx, by + tn.h + 2.0f, 0.70f);
              }
            }
          }

          if(tipo==FILEIRA_TOP10) {
            char rank[8];snprintf(rank,sizeof rank,"%d",c+1);
            TxtLinha number=txt_linha(TXT_RANK,rank,240,241,245,255);
            TxtLinha ink=txt_linha(TXT_RANK,rank,16,17,20,255);
            float nx=px-12,ny=py+h-number.h-8;
            for(int dx=-2;dx<=2;dx+=2)for(int dy=-2;dy<=2;dy+=2)
              txt_desenhar(number,nx+dx,ny+dy);
            txt_desenhar(ink,nx,ny);
          }

          if (tipo == FILEIRA_CONTINUE || tipo == FILEIRA_RETORNO)
            continuar_desenhar(cItem, card, raio);

          // 4. HIGHLIGHT: title and metadata INSIDE the art, over a dark veil
          // at the base — as Apple TV does. The title plays the role of the logo
          // embedded in the key art, which we don't have (TMDB doesn't always
          // have a logo; when it does, it goes here in place of the text).
          // OPEN CARD: veil at the base and the title's LOGO, as on the TCL.
          //
          // The logo and not the name written in the interface font: each
          // production has its own typography, and writing "The Pitt" in Inter
          // erases precisely what makes the title recognizable from afar. With no
          // logo in the catalog the card keeps only the art — better than a
          // generic name on top of it.
          // DECISION STRIP on the open card (owner's request, 20/09/2026:
          // "when the card opens, more information — rating, whether it went up or down
          // in trending, things useful for making a decision"). BOTTOM-RIGHT
          // corner, opposite the logo, over the same veil: IMDb badge + rating,
          // year/seasons, age rating and the CHANGE in the row since the last
          // visit (tendencia.h): ↑n green, ↓n red, "Novo" (New) in the accent
          // color. With no history yet, no chip — no inventing anything.
          // Progress in progress becomes a thread at the card's base.
          if (abre > 0.01f && cItem) desenhaFaixaAberta(cItem, r, px, py, w, h, esc, abre);
          if (abre > 0.01f && cItem && cItem->logo[0]) {
            // Width requested by the screen, not the generic ceiling of 640: the logo
            // never exceeds ~65% of the card, and decoding the whole file only to
            // shrink it afterwards was cache and time thrown away.
            const char *urlL = artehero_logo_sessao_larg(cItem, w * 0.65f);
            GLuint tl = tex_obter_larg(urlL, w * 0.65f);
            if (tl) {
              float pad = 34.0f * esc;
              float ap = tex_aspecto(urlL);
              float hL, wL, maxW;
              // The veil was already drawn in desenhaFaixaAberta, the same one for the
              // logo and for the strip.
              // NO ASPECT GUESSING. The fallback of 4.0 that was here drew a
              // rectangle wider than the image, and the card mode CROPS what is
              // left over — "REACHER" came out with both ends cut off. Without a
              // measurement of the file, it doesn't draw.
              if (ap <= 0.0f) { tl = 0; }
              // Width RULES, height comes out of it: that way the rectangle always has
              // the image's aspect and the crop never happens.
              //
              // MEASURED on the TCL on the open card: 163 px logo on a 565 card
              // (29% of the width) and 66 tall on a 320 card (21%). The height
              // ceiling exists so a square logo doesn't become a block.
              maxW = w * 0.30f;
              wL = maxW; hL = wL / ap;
              if (hL > h * 0.22f) { hL = h * 0.22f; wL = hL * ap; }
              // GFX_MARCA/GFX_TEXTO, NOT GFX_CARD. The card mode is for ART: it does a
              // cover with 3% over-scan on purpose (the parallax margin) and
              // discards the texture's alpha. On a logo that cuts both ends — the
              // "REACHER" came out as "EACHE" — and also paints black where it
              // should be transparent.
              //
              // The right pair already existed in the project, in the highlight
              // row: tex_marca_escura decides whether the shape comes from the
              // alpha (light logo) or from the drawing (dark logo). Reused here
              // instead of reinvented.
              if (tl) { GfxRect rl = { px + pad, py + h - pad - hL, wL, hL };
                GfxModo m = tex_marca_escura(urlL) ? GFX_MARCA : GFX_TEXTO;
                gfx_tex_aspect_atual = 0.0f;
                gfx_rect(rl, tl, m, 0, 0, 0, 0.0f, 1, 1, 1, abre); }
            }
          }

          if (editorial(tipo)) {
            GfxRect veu = { px, py, w, h };
            gfx_rect(veu, 0, GFX_VEU, 0, 0, 0, raio, 0, 0, 0, 0.88f);


            // Title logo, as on the device: each production has its own typography,
            // and writing the name in the interface font erases that.
            const CatItem *ci = cItem;
            const char *urlCl = ci ? artehero_logo_sessao_larg(ci, w * .65f) : NULL;
            GLuint tlogo = urlCl ? tex_obter_larg(urlCl, w * .65f) : 0;
            // No data, no text — not the demo list that used to be here and stamped
            // another title's name and genre on the card.
            const char *nome   = (ci && ci->titulo[0]) ? ci->titulo : NULL;
            const char *genero = (ci && ci->genero[0]) ? ci->genero
                                : ci ? i18n(!strcmp(ci->tipo, "series") ? "Série" : "Filme") : NULL;
            TxtLinha tg = genero
                        ? txt_linha_corta(TXT_COND_HERO_META, genero, 226, 228, 233, 255, w - 64)
                        : (TxtLinha){ 0, 0, 0 };

            float pad = (tipo == FILEIRA_DESTAQUE || tipo == FILEIRA_DESTAQUE_QUADRADO)
                      ? 28.0f : 22.0f;
            float base = py + h - pad;
            float yMeta = base - tg.h;
            float hTit;
            if (tlogo) {
              float ap = tex_aspecto(urlCl);
              if (ap <= 0.0f) ap = 4.0f;
              hTit = h * .22f;
              float wTit = hTit * ap, maxW = w * .65f;
              if (wTit > maxW) { wTit = maxW; hTit = wTit / ap; }
              GfxRect rl = { px + pad, yMeta - hTit - 10.0f, wTit, hTit };
              gfx_tex_aspect_atual = 0.0f;
              { GfxModo m = tex_marca_escura(urlCl) ? GFX_MARCA : GFX_TEXTO;
              gfx_rect(rl, tlogo, m, 0, 0, 0, 0.0f, 1, 1, 1, 1.0f); }
            } else if (nome) {
              TxtLinha tn = txt_linha_corta(TXT_COND_CW_TITULO, nome, 245, 246, 249, 255, w - pad*2);
              hTit = (float)tn.h;
              txt_desenhar(tn, px + pad, yMeta - hTit - 10.0f);
            } else {
              hTit = 0.0f;
            }
            if (genero) txt_desenhar(tg, px + pad, yMeta);

            // Red age badge, to the right of the genre line. ONLY WITH A VALUE: the
            // fallback "16" that was here stamped an age range on every card with
            // no rating, and the red badge looks like an official warning — it is
            // the same defect as the "14" hard-coded in descoberta.c, only on
            // the home.
            if (ci && ci->classificacao[0] && tg.w + BADGE_H + 24.0f < w - pad*2) {
              char clas[8];
              snprintf(clas, sizeof clas, "%s%s", ci->classificacao[0] == 'A' ? "" : "A", ci->classificacao);
              { float bx = px + pad + tg.w + (genero ? 14.0f : 0.0f);
                badge_desenhar(bx, yMeta + (tg.h - BADGE_H) * 0.5f, clas,
                               BADGE_NEUTRO, 0.95f); }
            }
          }
        }
      }
    }
    y += NV_LEGACY_ROW_HEAD_H + alturaTotalFil(r) + fileiraGap();
  }

  // AFTER THE LAST ROW: the notice that there is more catalog than would fit.
  //
  // The row limit cuts what is REQUESTED from the network, and that is
  // deliberate (seven rows must cost seven GETs). What CANNOT happen is the
  // person losing a row they had and having no way to know why — it was the
  // report in issue #11: "recommended no longer showing up like before".
  //
  // HERE and not at the top: it is where whoever looks for the missing row
  // ends up. The scroll is aimed at the focused row, so this line appears
  // precisely when focus reaches the last one, with ~160 px to spare below it.
  //
  // The text says THE WAY and not just the fact. "There are more catalogs"
  // without saying where to change it would be informing and not solving.
  { int fora = desc_catalogos_fora() + cortadasPeloLimite;
    if (fora > 0 && nFileiras > 0) {
      char aviso[160];
      snprintf(aviso, sizeof aviso,
               fora == 1 ? i18n("Cabe %d fileira a mais aqui")
                         : i18n("Cabem %d fileiras a mais aqui"), fora);
      TxtLinha l = txt_linha(TXT_COND_CAPTION, aviso, 196, 199, 208, 255);
      txt_desenhar_alpha(l, ajustes_conteudo_x(), y, 0.92f);
      { TxtLinha c = txt_linha(TXT_COND_CAPTION2,
                               "Ajustes  ·  Fileiras da Home  ·  Limite de fileiras",
                               150, 152, 160, 255);
        txt_desenhar_alpha(c, ajustes_conteudo_x(), y + l.h + 6.0f, 0.92f); }
    } }

  // EXIT QUESTION. Sits on top of everything and disappears on its own after 3 s;
  // the second Back within the window is what closes (see home_evento).
  if (sairPerguntadoEm && SDL_GetTicks() - sairPerguntadoEm <= HOME_SAIR_MS) {
    TxtLinha t = txt_linha(TXT_COND_CAPTION,
                           "Aperte Voltar de novo para sair do aplicativo",
                           232, 234, 240, 255);
    GfxRect caixa = { (NV_TELA_W - t.w - 56.0f) * 0.5f, NV_TELA_H - 118.0f,
                      t.w + 56.0f, t.h + 28.0f };
    gfx_cor(caixa, 14.0f / caixa.h, 0.10f, 0.10f, 0.12f, 0.96f);
    txt_desenhar_alpha(t, caixa.x + 28.0f, caixa.y + 14.0f, 0.98f);
  }

  gfx_opacidade_grupo=1;
  // GIVES THE RIM BACK on exit: the variable is global and the detail, search and
  // library draw GFX_CARD too. The setting is "on the Home", so it can't leak
  // into the other screens — same discipline as gfx_opacidade_grupo just above.
  gfx_borda_foco_atual = 1.0f;
  gfx_sem_recorte();
}

// Safety net, not the main trigger. On a TV the app rarely exits through here:
// the remote's Home key kills the process and this path doesn't run. That is
// why the real saving was the rest-time one, in home_atualizar; this only
// catches the case in which the person moved focus and left before completing
// the rest. Nothing to save (#95): the position on the home lives only while
// the app is open.
void home_encerrar(void) { }
void home_registrar_retorno(int indice, double posSeg, double durSeg) {
  int novo = -1;
  if (indice >= 0 && durSeg > 1.0) {
    double p = posSeg / durSeg;
    if (p >= 0.01 && p < 0.90) novo = indice;
  }
  if (novo != retomarIndice) { retomarIndice = novo; retomarRev++; }
  else if (novo >= 0) retomarRev++; // atualiza barra/tempo da mesma sessao
  const CatItem *c = novo >= 0 ? cat_item_exato(novo) : NULL;
  snprintf(retomarId, sizeof retomarId, "%s", c ? c->imdb : "");
}
int home_quer_sair(void) { return sair; }

void home_cancelar_interacao(void) {
  okDesde = 0;
  okPressionando = 0;
  okLongDisparado = 0;
  okConsumirSoltura = 0;
  okHold = 0.0f;
  pedidoAbrir = pedidoTocar = pedidoMenu = 0;
  pedidoSocial = pedidoPessoaSocial = pedidoGuia = 0;
  guiaId[0] = 0;
}

int home_item_focado(HomeItem *out) {
  if (!temItemFoco) return 0;
  *out = itemFoco;
  return 1;
}

int home_n_artes(void) { return nBd; }
// When there is a catalog, the art comes from it (in the right order, matched
// to the title); without a catalog, it falls back to scanning the folder.
const char *home_backdrop(int i) {
  const CatItem *c = cat_item_exato(i);
  return c && c->backdrop[0] ? c->backdrop : NULL;
}
const char *home_arte(int i) { return (nBd && i >= 0 && i < nBd) ? bd[i] : NULL; }

// Consumes the open request: whoever reads it, zeroes it. That way OK counts
// only once, even if the frame takes long.
int home_pediu_abrir(void) { int v = pedidoAbrir; pedidoAbrir = 0; return v; }
int home_pediu_tocar(void) { int v = pedidoTocar; pedidoTocar = 0; return v; }

// Consumes the request to open the side menu: whoever reads it, zeroes it.
int home_pediu_menu(void) { int v = pedidoMenu; pedidoMenu = 0; return v; }
