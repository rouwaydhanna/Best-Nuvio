// TV guide — see guia.h for the general shape.
//
// WHERE WHAT COMES FROM:
//   - channels and categories: the channel addon's catalog (FrostView), read
//     in full on its own thread (the home only loads 12 per row; the guide
//     needs the ~768 to group by `genre`). Standard Stremio pagination:
//     /catalog/<type>/<id>.json then /skip=100,200,...
//   - what is airing: epg.c (XMLTV from epgshare01, 12 h cache).
//   - favorites: guia-fav.txt in the data folder, one id per line. The
//     dedicated file exists because SalvoItem.id has 24 bytes and FrostView
//     ids have ~45 — they do not fit in the ordinary "saved" system.
//
//   - display mode: guia-modo.txt in the data folder ("lista" or
//     "cartoes"). A dedicated file for the same reason as the favorites one:
//     it is a preference of THIS guide, and the settings system is not mine to edit.
//   - recommended addons: <art folder>/addons-recomendados.txt, maintained by
//     hand by the owner. See the note in recLer().
//
// TWO DISPLAY MODES, a single focus state:
//   - CARDS: rows by category with horizontal cards (the original).
//   - LIST: traditional guide — one line per channel, name column on the left
//     and a time strip on the right with program blocks in proportion to the
//     duration, a half-hour ruler on top and the "now" line in the highlight
//     color. In both modes the HERO at the top (info card + 16:9 preview)
//     shows the focused channel — see the layout block.
//   focoLin/focoCol are the same in both; toggling preserves the focused channel.
//
// HOW IT TOGGLES, and why this way:
//   - a segmented control in the HEADER (Cards | List | Addons), reached
//     with UP from the first row. It is the primary path because it is
//     VISIBLE: a key nobody sees, nobody discovers.
//   - the LG's YELLOW button as a shortcut. It was the only free color key: BLUE
//     opens and closes the overlay, CH+/- skip sections, and on Tizen the shell
//     already uses red and green on other screens (tizen-shell.html). Scancode
//     488 is ASSUMED from the SDL_webOS.h sequence (RED..BLUE contiguous,
//     BLUE=489 measured); there was no TV on this bench to confirm. On Tizen
//     the yellow key is NOT passed on by the shell, so there only the header toggles.
//
// CONCURRENCY: the thread writes to s* (staging); when it finishes it raises
// `pendPronto` and the draw thread copies to the published vectors. Readers
// never touch the staging — same discipline as epg.c.
#include "guia.h"
#include "fontecache.h"
#include "ajustes.h"   /* ajustes_acento: focus ring color */
#include "epg.h"
#include "rede.h"
#include "addons.h"
#include "sync.h"        /* sync_sujar_addons: turning on/off goes up to the account */
#include "descoberta.h"  /* desc_repetir: a new addon only enters with a new cycle */
#include "stalker.h"
#include "xtream.h"
#include "dados.h"
#include "perfis.h"   /* perfis_ativo: the guide's cache is per profile */
#include "marco.h"
#include "js.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "anim.h"
#include "layout.h"
#include "idioma.h"
#include "video.h"      /* preview of the focused channel in the corner of the guide */
#include "player.h"     /* the preview is a "mini in the guide" session of the player */
#include "lembrete.h"   /* lembrete de programa futuro */
#include "guialembrete.h"
#include "streams.h"    /* Stream: preview url coming from the thread */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <pthread.h>
#include <time.h>

#define G_MAX_CANAL  900
#define G_MAX_CAT     48
#define G_MAX_FAV    400
// Each addon may declare SEVERAL channel catalogs in its manifest; 8 was only
// enough for one FrostView.
#define G_MAX_FONTE   24
#define G_PAGINA     100
#define G_COTA_MIN   150   // piso da cota por catalogo (ver fioGuia)

// --- layout ---------------------------------------------------------------
// SINCE 25/09/2026 THE GUIDE IS A "NOW" HERO ON TOP AND THE GRID BELOW, at
// full width — the form of the reference guides (YouTube TV, Google TV,
// Samsung TV Plus, TiviMate). Owner's request: "make the guide's video
// bigger, like the original guides". Before, the preview was a 320x180
// rectangle in a 400 px column on the right, and the grid lost that whole column.
//
// At 1920x1080:
//   header     y  40..80   title, count, chips, clock
//   hero       y 108..558  channel info card (x 80..992) + 800x450 16:9 preview
//                          flush with the right margin (x 1040..1840)
//   grid       y 580..1018 half-hour ruler + channel rows
//   help       y 1032      key bar
// The preview sits on the RIGHT because the info card is read first (left to
// right) and the video, which moves, needs no reading: it is the eye that goes
// to it. With the preview on the left the program title fell in the middle of
// the screen, far from the grid's channel column, which is where the person is.
#define G_AREA_X   NV_MARGEM_X
#define G_AREA_W   (NV_TELA_W - 2.0f * NV_MARGEM_X)
#define G_AREA_DIR (G_AREA_X + G_AREA_W)
#define G_HERO_Y   108.0f
// PREVIEW: 800x450 is 41.7% of the width, exact 16:9. The SAME numbers punch
// through the GL surface (desenharHero) and position the video plane (the
// player's "mini in the guide" session receives these numbers through
// guia_preview_rect) — a single place, otherwise the hole and the video
// fall out of step.
#define G_PREVIEW_W 800.0f
#define G_PREVIEW_H 450.0f
#define G_PREVIEW_X (G_AREA_DIR - G_PREVIEW_W)
#define G_PREVIEW_Y G_HERO_Y
#define G_PREVIEW_RAIO 16.0f          // px; becomes a fraction of the shorter side on use
// Channel info card to the left of the preview, with 48 of breathing room up to it.
#define G_INFO_X   G_AREA_X
#define G_INFO_W   (G_PREVIEW_X - 48.0f - G_INFO_X)
// Top of the grid (ruler in list mode, first row in cards mode).
#define G_TOPO     (G_HERO_Y + G_PREVIEW_H + 22.0f)
#define G_CARD_W   330.0f
#define G_CARD_H   226.0f
#define G_GAP_X     20.0f
#define G_HEAD_H    48.0f
#define G_PASSO_Y  (G_HEAD_H + G_CARD_H + 36.0f)
// The category column of the "skip section" mode: width of the strip that
// rises on the left while the mode is armed.
#define G_CAT_W    440.0f     // gaveta de categorias
#define G_CAT_ROW   60.0f
#define G_CAT_TOPO 150.0f
#define G_CAT_BASE (NV_TELA_H - 96.0f)
// Timings of the skip-category mode: holding ~600 ms enters, 2 s idle exits.
// 450 ms is the slack between KEYDOWN repeats from the firmware (it sends a
// held key as several KEYDOWN with repeat=0).
// 1100 and not 600, and G_CAT_PASSO_MS: with 600 ms holding "a little" already
// skipped a section, and once in the mode each firmware repeat (~130 ms)
// jumped another — ten sections in a blink. Owner's request on 18/09: slower
// to enter and slower to move.
#define G_HOLD_MS    1100
#define G_CAT_PASSO_MS 550
#define G_REP_MS     450

// YELLOW button of the LG remote. ASSUMED (see the file header):
// SDL_webOS.h enumerates RED, GREEN, YELLOW, BLUE in sequence and BLUE is 489.
#define G_SCANCODE_YELLOW 488

// --- LIST MODE layout -----------------------------------------------------
// Hour ruler at G_TOPO; the rows start 42 px below it. Channel column of
// 400 px: number (48) + logo in an 84x44 box + name in TXT_CW_TITULO (28 px).
// The rest, 1352 px, is the time strip.
#define G_L_TOPO    (G_TOPO + 42.0f)
// Row of 80 (72 cell + 8 gap): a 28 title and 23 time on two lines fit with
// room to spare, and FIVE channels remain visible below the hero — the number
// of the reference guides with a large preview.
#define G_L_ROW      80.0f
#define G_L_CEL      72.0f
#define G_L_HEAD     44.0f     // cabecalho de categoria, discreto (22 px)
#define G_L_COL     400.0f
#define G_L_FAIXA_X (G_AREA_X + G_L_COL + 8.0f)
#define G_L_FAIXA_W (G_AREA_DIR - G_L_FAIXA_X)
// 120 min window: at 1352 px that gives 11.3 px per minute — half an hour
// measures 338 px, and a 5 min block (the smallest in a free-to-air grid)
// still has 56.
#define G_L_JANELA_MIN 120
#define G_L_PASSO_MIN   30     // regua de meia em meia hora, como toda grade
#define G_L_DESL_MAX   180     // up to 3 h ahead with RIGHT
#define G_L_BASE    (NV_TELA_H - 62.0f)   // above the help bar
#define G_L_FADE     36.0f     // esmaecimento nas bordas da area rolavel

// --- header: mode chips, addons and preview -----------------------------
// CHIPS and not pills: 40 px tall and 22 px font, against the previous 48/25.
// The owner (21/09): "the buttons are too big next to the rest". The header
// row is secondary navigation; what weighs on screen is the hero.
#define G_TOPO_Y     40.0f
#define G_TOPO_H     40.0f
#define G_CHIP_PAD   20.0f
// CATEGORIES is the first chip: the VISIBLE door to the categories panel,
// which before only opened by holding the arrow (nobody discovers a gesture they cannot see).
enum { G_TOPO_CATEGORIAS = 0, G_TOPO_CARTOES, G_TOPO_LISTA, G_TOPO_ADDONS,
       G_TOPO_PREVIEW, G_TOPO_N };

// --- painel de addons ---------------------------------------------------------
#define G_PA_W      720.0f
#define G_PA_X      (NV_TELA_W - G_PA_W)
#define G_PA_MARG    48.0f
#define G_PA_ROW     92.0f
// A suggestion has a TWO-line description (the one-line one cut every phrase
// at "…", owner's photo on 19/09): the row is taller.
#define G_PA_ROW_REC 118.0f
#define G_MAX_REC    12

typedef struct {
  char id[80];
  char nome[140];
  char logo[480];
  char desc[600];
  // WHICH ADDON THIS CHANNEL CAME FROM. Without this the player asked ALL the
  // addons for the source — and a broken addon (FrostView with 408 all day)
  // held up ANOTHER addon's channel until its own timeout. Measured on the C9
  // on 18/09: with FrostView off, 1.6 s from key to source; on, tens of
  // seconds and "nao foi possivel abrir a fonte" (could not open the source) on
  // a channel it does not even supply.
  char base[600];
  int  cat;      // indice em cats[]
  int  epg;      // -1 = not yet resolved; -2 = no real grid
  int  fav;      // mirror of the file, so drawing does not scan the list
} GCanal;

// Published (only the draw thread reads).
static GCanal canais[G_MAX_CANAL];   static int nCanais;
static char   cats[G_MAX_CAT][64];   static int nCats;
static int    catIni[G_MAX_CAT], catN[G_MAX_CAT];
// Staging (only the load thread writes).
static GCanal sCanais[G_MAX_CANAL];  static int sNCanais;
static char   sCats[G_MAX_CAT][64];  static int sNCats;

enum { G_PARADO, G_BAIXANDO, G_PRONTO, G_FALHOU };
static int estado = G_PARADO;
static int fioVivo, pendPronto;
// Focus requested while the list is still downloading; publicar() applies it on arrival.
static char focoPend[80];

// Channel catalogs discovered on the home (type "channel"/"tv").
// `nome` is the catalog's name in the manifest (or the row's title): it
// becomes the category of a channel that carries no genre — see lerPagina.
typedef struct { char base[600], tipo[16], id[96], nome[96]; } GFonte;
static GFonte fontes[G_MAX_FONTE]; static int nFontes, fontesOk;
// The thread's working copy: the rows are only the fast path. Each active
// addon's manifest declares ALL channel catalogs, assembled on the home or
// not — without the probe the guide was limited to what fit in the rows.
static GFonte sFontes[G_MAX_FONTE]; static int sNFontes;

// --- favoritos --------------------------------------------------------------
static char fav[G_MAX_FAV][80]; static int nFav, favLido;
static int  favOrd[G_MAX_FAV];  static int nFavOrd;   // indices em canais[]

static int favIndice(const char *id) {
  for (int i = 0; i < nFav; i++) if (!strcmp(fav[i], id)) return i;
  return -1;
}

static void favLer(void) {
  char *t = dados_ler("guia-fav.txt"), *p, *q;
  if (!t) { favLido = 1; return; }
  p = t;
  while (*p && nFav < G_MAX_FAV) {
    while (*p == '\n' || *p == '\r' || *p == ' ') p++;
    if (!*p) break;
    q = p; while (*q && *q != '\n' && *q != '\r') q++;
    if (q - p < 80) { memcpy(fav[nFav], p, (size_t)(q - p)); fav[nFav][q - p] = 0; nFav++; }
    p = q;
  }
  free(t);
  favLido = 1;
}

static void favGravar(void) {
  // The file is small (one id per line); build it in memory and write it in
  // one go with dados_gravar, which is already atomic.
  char buf[G_MAX_FAV * 82]; size_t n = 0;
  for (int i = 0; i < nFav && n + 82 < sizeof buf; i++)
    n += (size_t)snprintf(buf + n, sizeof buf - n, "%s\n", fav[i]);
  buf[n] = 0;
  dados_gravar("guia-fav.txt", buf);
}

// Marks the `fav` mirror of each channel. Called after publishing the list and
// on every toggle.
static void favAplicar(void) {
  for (int i = 0; i < nCanais; i++)
    canais[i].fav = favIndice(canais[i].id) >= 0;
}

static void favAlternar(GCanal *c) {
  int i = favIndice(c->id);
  if (i >= 0) { memmove(fav[i], fav[i + 1], (size_t)(nFav - i - 1) * 80); nFav--; c->fav = 0; }
  else if (nFav < G_MAX_FAV) { snprintf(fav[nFav++], 80, "%s", c->id); c->fav = 1; }
  favGravar();
  // The "Favoritos" row changes size here — rebuild the windows.
  nFavOrd = 0;
  for (i = 0; i < nCanais && nFavOrd < G_MAX_FAV; i++)
    if (canais[i].fav) favOrd[nFavOrd++] = i;
}

// --- display mode ----------------------------------------------------------
// 1 = list, 0 = cards. Persisted in guia-modo.txt: whoever chose list expects
// to reopen in list, otherwise the choice becomes a gesture to repeat every session.
static int modoLista, modoLido;

static void modoLer(void) {
  char *t = dados_ler("guia-modo.txt");
  modoLido = 1;
  if (!t) return;
  modoLista = !strncmp(t, "lista", 5);
  free(t);
}

static void modoGravar(void) {
  dados_gravar("guia-modo.txt", modoLista ? "lista\n" : "cartoes\n");
}

// --- video preview of the focused channel -------------------------------------
//
// WHAT IT IS: when focus RESTS on a channel (full-screen guide), the channel
// plays in the hero's 800x450 preview. The person SEES the channel before
// pressing OK, and OK only makes the same video grow to full screen (see
// "video preview: is a PLAYER SESSION" further below — since 25/09/2026 there
// is no pipeline of its own).
//
// DEFAULT OFF: preview costs network and CPU on a TV that already competes
// for textures and decode with the rest of the interface; live HLS takes ~20 s
// from "fonte escolhida" (source chosen) to the first frame (see video.h).
// Whoever turns it on, turns it on knowing this.
// The channel that was already on air (Back from full screen) goes to the
// preview whether the preview is on or not: there is no new cost there, the flow is the same.
//
// FULL SCREEN ONLY, never on the mini-guide strip: there the video is full
// screen behind the strip, and the pipeline is SINGLE (one mediaId on the LS2 bus).
static int previewLigado, previewLido;
static void previewLer(void) {
  char *t = dados_ler("guia-preview.txt");
  previewLido = 1;
  if (!t) return;
  previewLigado = (t[0] == '1');
  free(t);
}
static void previewGravar(void) {
  dados_gravar("guia-preview.txt", previewLigado ? "1\n" : "0\n");
}

// --- what each account addon declares ------------------------------------------
// "Does this addon supply channels?" is a question only the manifest answers,
// and this guide's probe already downloads it. Keeping the answer PER BASE is
// what lets the addons panel say "fornece canais" (supplies channels) / "sem
// catalogo de canais" (no channel catalog) instead of listing the account's
// sixteen addons without distinguishing anything. -1 = the manifest did not
// answer (it is not "does not supply": it is "unknown").
typedef struct { char base[600]; int canal; } GSabe;
#define G_MAX_SABE 16
static GSabe sSabe[G_MAX_SABE]; static int sNSabe;   // do fio
static GSabe sabe[G_MAX_SABE];  static int nSabe;    // publicado

static int sabeCanal(const char *base) {   // 1, 0, ou -1 = desconhecido
  for (int i = 0; i < nSabe; i++)
    if (!strcmp(sabe[i].base, base)) return sabe[i].canal;
  return -1;
}

// Does the base belong to an account addon that is TURNED OFF? A base that no
// addon claims (Stalker portal, just-removed addon) counts as on: the panel
// only rules over what it lists.
static int baseLigada(const char *base) {
  for (int i = 0; i < addons_n(); i++) {
    const char *b = addons_base(i);
    if (b && b[0] && !strcmp(b, base)) return addons_ativo(i);
  }
  return 1;
}

// --- recommended addons ------------------------------------------------------
// PREMISE, written here because it decides what the screen CAN show: there is
// no public ranking of Stremio addons — no install counter, no rating.
// "Recommended" in this guide is the OWNER'S CURATION, a file he edits by hand.
// That is why the section shows no number at all: any "1.2k installs" or star
// there would be made-up data.
//
// Format of addons-recomendados.txt, one line per addon:
//     <name>\t<manifest url>\t<description in Portuguese>\t<description in English>
// The fourth column is optional: without it, the English screen shows the
// Portuguese one — better than showing nothing. A missing or empty file = the
// section does not appear.
//
// TWO COLUMNS AND NOT i18n(): a description is free text, not a table key. The
// idioma_tab.h table is for what the app says about itself; what the addon
// says about itself lives in the curated file, in both languages.
typedef struct { char nome[64]; char url[600]; char desc[200]; char descEn[200]; } GRec;
static GRec rec[G_MAX_REC]; static int nRec;

// WHERE THE art/ FOLDER IS. This module does not receive dirArte (only main.c
// has it, and it does not publish it). The three candidates are the three REAL
// ways the app gets launched, in the order they appear in main.c and tools/mac.sh:
//   1. <SDL_GetBasePath()>/art — the package installed on the LG (SAM passes
//      JSON in argv[1], and main.c falls back to this same calculation);
//   2. deploy/app/art relative — tools/mac.sh does cd to the repo root and
//      passes that path in argv[1];
//   3. /app/art — the Tizen target's --preload-file.
// A getter in main/app (`const char *app_dir_arte(void)`) would remove this
// guessing; see the delivery report.
static FILE *abrirNaArte(const char *nome) {
  char cam[700];
  FILE *f = NULL;
  char *base = SDL_GetBasePath();
  if (base) {
    snprintf(cam, sizeof cam, "%sart/%s", base, nome);
    f = fopen(cam, "r");
    SDL_free(base);
  }
  if (!f) { snprintf(cam, sizeof cam, "deploy/app/art/%s", nome); f = fopen(cam, "r"); }
  if (!f) { snprintf(cam, sizeof cam, "/app/art/%s", nome); f = fopen(cam, "r"); }
  return f;
}

// Reread every time the panel opens: the file is small and the owner edits it
// without restarting the app.
static void recLer(void) {
  char linha[1000];
  FILE *f = abrirNaArte("addons-recomendados.txt");
  nRec = 0;
  if (!f) return;
  while (nRec < G_MAX_REC && fgets(linha, sizeof linha, f)) {
    char *a = linha, *b, *c, *fim;
    fim = a + strlen(a);
    while (fim > a && (fim[-1] == '\n' || fim[-1] == '\r')) *--fim = 0;
    if (!*a || *a == '#') continue;
    b = strchr(a, '\t'); if (!b) continue; *b++ = 0;
    c = strchr(b, '\t'); if (c) *c++ = 0;
    { char *d = c ? strchr(c, '\t') : NULL; if (d) *d++ = 0;
    if (!*a || !*b) continue;
    snprintf(rec[nRec].nome,   sizeof rec[nRec].nome,   "%s", a);
    snprintf(rec[nRec].url,    sizeof rec[nRec].url,    "%s", b);
    snprintf(rec[nRec].desc,   sizeof rec[nRec].desc,   "%s", c ? c : "");
    snprintf(rec[nRec].descEn, sizeof rec[nRec].descEn, "%s", d ? d : ""); }
    nRec++;
  }
  fclose(f);
}

// The same normalization as baseNormalizada in addons.c (which is static
// there): no query, no /manifest.json, no trailing slash. It is what makes
// "installed" match addons_base(i) for the URL the owner wrote in the file.
static void baseDaUrl(const char *url, char *dst, size_t tam) {
  size_t k; char *q;
  snprintf(dst, tam, "%s", url);
  q = strchr(dst, '?'); if (q) *q = 0;
  k = strlen(dst);
  if (k > 14 && !strcmp(dst + k - 14, "/manifest.json")) { k -= 14; dst[k] = 0; }
  while (k && dst[k - 1] == '/') dst[--k] = 0;
}

static int recInstalado(const GRec *r) {
  char base[600];
  baseDaUrl(r->url, base, sizeof base);
  for (int i = 0; i < addons_n(); i++)
    if (!strcmp(addons_base(i), base)) return 1;
  return 0;
}

// --- rows ---------------------------------------------------------------------
// Row 0 = Favorites (when there are any); the rest are the categories with channels.
static int nLinhas(void) { return nCats + (nFavOrd > 0 ? 1 : 0); }
static int linhaEhFav(int l) { return nFavOrd > 0 && l == 0; }
static int linhaN(int l) {
  if (l < 0 || l >= nLinhas()) return 0;
  return linhaEhFav(l) ? nFavOrd : catN[l - (nFavOrd > 0 ? 1 : 0)];
}
static const char *linhaNome(int l) {
  if (linhaEhFav(l)) return i18n("Favoritos");
  // The sections of categoriaPorNome are table keys; a genre coming from the
  // addon is not, and i18n returns the text as it came.
  return i18n(cats[l - (nFavOrd > 0 ? 1 : 0)]);
}
static GCanal *linhaItem(int l, int c) {
  if (c < 0 || c >= linhaN(l)) return NULL;
  if (linhaEhFav(l)) return &canais[favOrd[c]];
  return &canais[catIni[l - (nFavOrd > 0 ? 1 : 0)] + c];
}
static int linhaCatDe(int l) {  // indice em cats[], -1 = favoritos
  return linhaEhFav(l) ? -1 : l - (nFavOrd > 0 ? 1 : 0);
}

// --- load ---------------------------------------------------------------------
// Catalog types that channel addons use in the Stremio manifest:
// "channel" (FrostView), "tv" (Stremio's native live TV type) and the rare
// "channels"/"live"/"iptv" of list addons. Any new addon that declares one of
// these catalogs lands straight in the guide — and it is the answer to "if
// another channel addon comes in, it will already end up here".
static int ehCanal(const char *t) {
  static const char *tipos[] = { "channel", "tv", "channels", "live", "iptv" };
  int i;
  if (!t || !t[0]) return 0;
  for (i = 0; i < (int)(sizeof tipos / sizeof tipos[0]); i++)
    if (!strcasecmp(t, tipos[i])) return 1;
  return 0;
}

// Discovers the channel catalogs from the rows that discovery already
// assembled. Called on the draw thread (cat_fileira is not safe outside it).
static void descobrirFontes(void) {
  nFontes = 0;
  for (int i = 0; i < cat_n_fileiras(); i++) {
    const CatFileira *f = cat_fileira(i);
    int ja = 0;
    if (!f || !ehCanal(f->tipo) || !f->base[0] || !f->catId[0]) continue;
    for (int j = 0; j < nFontes; j++)
      if (!strcmp(fontes[j].base, f->base) && !strcmp(fontes[j].id, f->catId)) ja = 1;
    if (!ja && nFontes < G_MAX_FONTE) {
      snprintf(fontes[nFontes].base, sizeof fontes[nFontes].base, "%s", f->base);
      snprintf(fontes[nFontes].tipo, sizeof fontes[nFontes].tipo, "%s", f->tipo);
      snprintf(fontes[nFontes].id,   sizeof fontes[nFontes].id,   "%s", f->catId);
      snprintf(fontes[nFontes].nome, sizeof fontes[nFontes].nome, "%s", f->titulo);
      nFontes++;
    }
  }
  fontesOk = 1;
}

// CATEGORY BY CHANNEL NAME, when the addon sends no genre at all.
//
// Meu Futebol sends 68 channels and Pluto TV 1,523, all without `genres`; only
// Fenix classifies. Letting everything fall into "Outros" (or into the catalog
// name) left the guide without a section for what the person uses most. The
// channel name carries the classification in most cases — "ESPN 4",
// "GloboNews", "Cartoon Network" — and a word table covers the Brazilian and
// American channels these addons bring. IT IS A HEURISTIC and it is said here:
// one that does not match goes to the catalog name, never to a wrong section
// on a weak guess. THE TABLE ORDER MATTERS: "BandSports" must fall into
// Esportes before "Band" falls into Abertos, "TNT Sports" before "TNT".
//
// The sections are idioma_tab.h keys — linhaNome passes cats[] through i18n().
static int contemSemCaixa(const char *texto, const char *chave) {
  size_t n = strlen(chave);
  for (; *texto; texto++)
    if (!strncasecmp(texto, chave, n)) return 1;
  return 0;
}
static const char *categoriaPorNome(const char *nome) {
  static const struct { const char *cat; const char *chaves[40]; } tab[] = {
    { "Esportes", { "espn", "sportv", "sport", "premiere", "combate", "dazn", "ufc",
                    "nba", "nfl", "nhl", "mlb", "tyc", "futebol", "golf", "tennis",
                    "motor", "caz", "ge tv", "bein", "fight", "wwe",
                    "racing", "olymp", "paramount+ esport", "goat", "poker", NULL } },
    { "Notícias", { "news", "cnn", "jovem pan", "bloomberg", "msnbc", "cnbc",
                    "euronews", "newsmax", "noticia", "al jazeera",
                    "weather", "tempo", NULL } },
    { "Infantil", { "cartoon", "nick", "disney", "gloob", "boomerang", "kids",
                    "baby", "junior", "tooncast", "cartoonito", "zoomoo",
                    "discovery kids", "pbs kids", NULL } },
    { "Documentários", { "discovery", "history", "nat geo", "national geo",
                    "animal planet", "curta", "investiga", "science", "smithsonian",
                    "docu", "h2", "planet", "nature", "crime", NULL } },
    { "Filmes", { "hbo", "telecine", "cine", "megapix", "tcm", "paramount", "amc",
                  "space", "star channel", "movie", "film", "cinemax", "studio universal",
                  "sony movies", "canal brasil", "syfy", "arte 1", "arte1", NULL } },
    { "Séries", { "warner", "sony", "universal", "fx", "axn", "a&e", "ae ", "series",
                  "tnt", "comedy", "fox", "cw", NULL } },
    { "Música", { "mtv", "music", "vh1", "bis", "radio", "hits", "trace",
                  "sertanejo", "pagode", "rock", "jazz", "classic", NULL } },
    { "Variedades", { "gnt", "multishow", "viva", "off", "tlc", "lifetime", "food",
                      "hgtv", "e!", "reality", "entertainment", "travel", "cooking",
                      "shopping", "bravo", "oxygen", "hallmark", "we tv", NULL } },
    { "Abertos", { "globo", "sbt", "record", "band", "redetv", "rede tv", "cultura",
                   "tv brasil", "rede vida", "futura", "gazeta", "cnt", "aparecida",
                   "cancao nova", "rede brasil", "novo tempo",
                   "abc", "nbc", "cbs", "pbs", "ion", "rede genesis", "rit", "boas novas",
                   "tv escola", "rbi", NULL } },
  };
  int i, k;
  if (!nome || !*nome) return NULL;
  for (i = 0; i < (int)(sizeof tab / sizeof tab[0]); i++)
    for (k = 0; tab[i].chaves[k]; k++)
      if (contemSemCaixa(nome, tab[i].chaves[k])) return tab[i].cat;
  return NULL;
}

static int sCatDe(const char *nome) {
  for (int i = 0; i < sNCats; i++) if (!strcmp(sCats[i], nome)) return i;
  if (sNCats >= G_MAX_CAT) return -1;
  snprintf(sCats[sNCats], 64, "%s", nome);
  return sNCats++;
}

// First text element of a JSON array ("genre":["X"] -> "X").
static int lerStrEl(const char *p, char *dst, int tam) {
  int n = 0;
  if (!p || *p != '"') return 0;
  p++;
  while (*p && *p != '"' && n < tam - 1) {
    if (*p == '\\' && p[1]) p++;
    dst[n++] = *p++;
  }
  dst[n] = 0;
  return n > 0;
}

static int sCanalPorId(const char *id) {
  for (int i = 0; i < sNCanais; i++) if (!strcmp(sCanais[i].id, id)) return i;
  return -1;
}

// One catalog page. Returns how many METAS the page brought — not how many got
// in: one source may repeat channels from another, and counting only the new
// ones would end the page one round early, leaving the exclusives behind.
// `teto` is the maximum number of channels THIS catalog may add to sCanais (see
// the loop in fioGuia). Returns how many metas the page brought; `novos`
// receives how many actually got in — the difference is what separates "it
// ended" from "a catalog that ignores skip and repeats the same page".
static int lerPagina(const GFonte *f, int skip, int teto, int *novos) {
  char url[1200];
  char *corpo;
  const char *p;
  int n = 0;
  if (skip > 0)
    snprintf(url, sizeof url, "%s/catalog/%s/%s/skip=%d.json",
             f->base, f->tipo, f->id, skip);
  else
    snprintf(url, sizeof url, "%s/catalog/%s/%s.json", f->base, f->tipo, f->id);
  *novos = 0;
  corpo = rede_baixar(url, 15);
  if (!corpo) return 0;
  p = js_array(corpo, NULL, "metas");
  while (p && sNCanais < G_MAX_CANAL && *novos < teto) {
    const char *fim = js_fim(p);
    GCanal c;
    char gen[64] = "";
    memset(&c, 0, sizeof c);
    c.epg = -1; c.cat = -1;
    n++;
    if (js_texto(p, fim, "id", c.id, sizeof c.id) &&
        js_texto(p, fim, "name", c.nome, sizeof c.nome) &&
        sCanalPorId(c.id) < 0) {
      char mtipo[16] = "";
      // The catalog declares itself as channels, but a meta that calls itself
      // movie/series does not get in — it protects the guide from a badly declared catalog.
      if (js_texto(p, fim, "type", mtipo, sizeof mtipo) &&
          mtipo[0] && !ehCanal(mtipo)) { p = js_prox(fim); continue; }
      if (!js_texto(p, fim, "poster", c.logo, sizeof c.logo))
        js_texto(p, fim, "logo", c.logo, sizeof c.logo);
      js_texto(p, fim, "description", c.desc, sizeof c.desc);
      { const char *g = js_array(p, fim, "genre");
        if (!g) g = js_array(p, fim, "genres");
        lerStrEl(g, gen, sizeof gen); }
      // NO GENRE: first the channel name (categoriaPorNome), then the name of the
      // catalog it came from ("Meu Futebol"), which is the classification the
      // addon itself gave. Meu Futebol sends 68 channels with no `genres` at all
      // (measured on 18/09/2026) and all fell into "Outros" — which from the
      // couch reads as "the app did not classify". "Outros" stays only for a
      // nameless catalog, which should not exist.
      if (!gen[0]) {
        const char *h = categoriaPorNome(c.nome);
        if (h) snprintf(gen, sizeof gen, "%s", h);
      }
      c.cat = sCatDe(gen[0] ? gen : f->nome[0] ? f->nome : "Outros");
      snprintf(c.base, sizeof c.base, "%s", f->base);
      if (c.cat >= 0) { sCanais[sNCanais++] = c; (*novos)++; }
    }
    p = js_prox(fim);
  }
  free(corpo);
  return n;
}

static int fonteJa(const char *base, const char *id) {   // indice ou -1
  for (int i = 0; i < sNFontes; i++)
    if (!strcmp(sFontes[i].base, base) && !strcmp(sFontes[i].id, id)) return i;
  return -1;
}

// MANIFEST PROBE, on the work thread. The home assembles at most CAT_FIL_MAX
// rows and only after each catalog answers — a channel catalog outside the cut
// (or not yet assembled) left the guide without a source and was exactly the
// "it does not have the data of all channels". The manifest declares
// everything; downloading `base/manifest.json` of each active addon and
// scanning catalogs[] covers the case. It is the same pattern as lerManifesto
// of discovery, from the same kind of thread.
// How many channel addons were TRIED and did not answer in this round. Zero
// with an empty list really means "no addon declares channels". `s` is the
// thread's, `falhas` is the published copy, like the rest of this screen's state.
static int sFalhas, falhas;
// XTREAM, SEPARATE FROM THE ADDONS (issue #112). An Xtream list that did not
// answer added up to zero channels silently: with a channel addon alongside,
// the guide filled with its channels and nobody knew the portal had failed — in
// record 1647 (Samsung) the log said "servidor nao respondeu a lista de
// canais" (server did not answer the channel list) and the screen "619 canais"
// (619 channels). XT_OK / XT_SEM_RESPOSTA / XT_RECUSOU from xtream.h; `s` is
// the thread's, the other is the published copy, like `falhas`.
static int sXtFalha, xtFalha;

static void sondaManifestos(void) {
  int a;
  sNSabe = 0;
  for (a = 0; a < addons_n() && sNFontes < G_MAX_FONTE; a++) {
    const char *base;
    char url[700];
    char *corpo;
    const char *p, *fim;
    int ativo = addons_ativo(a), temCanal = 0;
    GSabe *sb = sNSabe < G_MAX_SABE ? &sSabe[sNSabe] : NULL;
    base = addons_base(a);
    if (!base || !base[0]) continue;
    if (sb) { snprintf(sb->base, sizeof sb->base, "%s", base); sb->canal = -1; sNSabe++; }
    // THE MANIFEST WAS ALREADY READ BY DISCOVERY, at startup and in parallel: what
    // it declares about channels is in addons.c. Rereading here was one GET per
    // addon, in series, with a 15 s deadline each — most of the wait for the
    // guide to open on an account with 10-20 addons (most with no channels at all).
    // It only goes to the network when that manifest has not arrived yet.
    { AddCatCanal cc[ADD_CANAL_MAX];
      int nc = addons_catalogos_canal(a, cc, ADD_CANAL_MAX), k;
      if (nc >= 0) {
        if (sb) sb->canal = nc > 0;
        if (!ativo) continue;
        for (k = 0; k < nc && sNFontes < G_MAX_FONTE; k++) {
          int ja = fonteJa(base, cc[k].id);
          if (ja < 0) {
            ja = sNFontes++;
            snprintf(sFontes[ja].base, sizeof sFontes[ja].base, "%s", base);
            snprintf(sFontes[ja].tipo, sizeof sFontes[ja].tipo, "%s", cc[k].tipo);
            snprintf(sFontes[ja].id,   sizeof sFontes[ja].id,   "%s", cc[k].id);
            sFontes[ja].nome[0] = 0;
          }
          if (cc[k].nome[0]) snprintf(sFontes[ja].nome, sizeof sFontes[ja].nome, "%s", cc[k].nome);
        }
        continue;
      } }
    // A TURNED-OFF ADDON IS READ TOO, it just does not become a source. It costs
    // one GET per turned-off addon (measured: 0 to 3 on a typical account) and
    // it is what lets the panel say whether it is worth turning it back on for the guide.
    snprintf(url, sizeof url, "%s/manifest.json", base);
    corpo = rede_baixar(url, 15);
    if (!ativo) {
      if (corpo) {
        fim = corpo + strlen(corpo);
        p = js_array(corpo, fim, "catalogs");
        while (p) {
          const char *f = js_fim(p);
          char tipo[16] = "";
          js_texto(p, f, "type", tipo, sizeof tipo);
          if (ehCanal(tipo)) { temCanal = 1; break; }
          p = js_prox(f);
        }
        if (sb) sb->canal = temCanal;
        free(corpo);
      }
      continue;
    }
    // A MANIFEST THAT DOES NOT ANSWER IS NOT AN "ADDON WITHOUT CHANNELS". The probe
    // skipped silently, and with that the empty screen accused the person's
    // account ("install a channel addon") precisely when the addon WAS
    // installed and it was its server that was down. That is what happened with
    // FrostView returning 408 and Minha TV not answering the catalog: the guide
    // told people to install what was already there. Counting the failure is
    // what lets it tell the truth three lines below.
    if (!corpo) { sFalhas++; continue; }
    fim = corpo + strlen(corpo);
    p = js_array(corpo, fim, "catalogs");
    while (p && sNFontes < G_MAX_FONTE) {
      const char *f = js_fim(p);
      char tipo[16] = "", id[96] = "", nome[96] = "";
      int ja;
      js_texto(p, f, "type", tipo, sizeof tipo);
      js_texto(p, f, "id", id, sizeof id);
      js_texto(p, f, "name", nome, sizeof nome);
      if (ehCanal(tipo)) temCanal = 1;
      if (ehCanal(tipo) && id[0]) {
        ja = fonteJa(base, id);
        if (ja < 0) {
          ja = sNFontes++;
          snprintf(sFontes[ja].base, sizeof sFontes[ja].base, "%s", base);
          snprintf(sFontes[ja].tipo, sizeof sFontes[ja].tipo, "%s", tipo);
          snprintf(sFontes[ja].id,   sizeof sFontes[ja].id,   "%s", id);
          sFontes[ja].nome[0] = 0;
        }
        // The manifest's name is the clean one; the row title carries a type
        // suffix. When both exist, the manifest's stays.
        if (nome[0]) snprintf(sFontes[ja].nome, sizeof sFontes[ja].nome, "%s", nome);
      }
      p = js_prox(f);
    }
    if (sb) sb->canal = temCanal;
    free(corpo);
  }
}

static void *fioGuia(void *u) {
  int ok = 0;
  (void)u;
  sNCanais = 0; sNCats = 0; sFalhas = 0; sXtFalha = XT_OK;
  // The rows' sources (discovered on the draw thread) first — zero extra
  // network. The manifest probe completes with what the home did not assemble.
  // A TURNED-OFF ADDON DOES NOT COME IN THROUGH HERE EITHER. The home rows are
  // only rebuilt by desc_repetir (~20 s), so right after turning off an addon
  // in the panel they still list its catalog — and without this guard the
  // panel's "instant" reload brought back exactly what the person had just removed.
  sNFontes = 0;
  for (int i = 0; i < nFontes && sNFontes < G_MAX_FONTE; i++)
    if (baseLigada(fontes[i].base)) sFontes[sNFontes++] = fontes[i];
  sondaManifestos();
  // QUOTA PER CATALOG. Pluto TV returns 1,523 channels in a single page;
  // installed, it filled the 900 places by itself and Meu Futebol (68
  // channels, what the person actually watches) was not even read — "I
  // installed an addon and mine disappeared". MEASURED on the C9 on 18/09. The
  // quota divides the ceiling among the catalogs there are, with a floor so
  // the big catalog does not become a sample when there are many; a small
  // catalog does not use the quota and what is left over goes to the others
  // because the math is over what still fits, catalog by catalog.
  for (int i = 0; i < sNFontes; i++) {
    int restantes = sNFontes - i;
    int cota = (G_MAX_CANAL - sNCanais) / (restantes > 0 ? restantes : 1);
    int lidos = 0;
    if (cota < G_COTA_MIN) cota = G_COTA_MIN;
    for (int skip = 0; sNCanais < G_MAX_CANAL && lidos < cota; skip += G_PAGINA) {
      int novos = 0;
      int n = lerPagina(&sFontes[i], skip, cota - lidos, &novos);
      if (n <= 0) break;
      ok = 1;
      lidos += novos;
      // A full page that brought nothing new and a catalog that ignores `skip`:
      // ask for the next and receive the same again, forever.
      if (n < G_PAGINA || novos == 0) break;
    }
  }
  // STALKER PORTAL, when one is configured on this profile. It comes AFTER the
  // addons on purpose: whoever has both expects to see first what they already
  // saw, and the order of categories in the guide is the order of arrival.
  //
  // It does not touch sFalhas: an absent portal is not a failure, and a portal
  // that does not answer already announces itself by the absence of its
  // categories. Adding here would make the "no channel catalog" message appear
  // for someone with good addons and a wrong portal.
  if (stalker_configurado()) {
    // MALLOC and not `static`: it is ~670 KB that only serves during the load. As
    // a static array it would stay resident forever, even for those who never
    // configured a portal — and this app already competes for memory with the
    // texture cache on a 2016 TV.
    StalkerCanal *st = malloc(sizeof *st * G_MAX_CANAL);
    int n = st ? stalker_canais(st, G_MAX_CANAL) : 0, i;
    for (i = 0; i < n && sNCanais < G_MAX_CANAL; i++) {
      GCanal c;
      if (sCanalPorId(st[i].id) >= 0) continue;
      memset(&c, 0, sizeof c);
      c.epg = -1;
      snprintf(c.id,   sizeof c.id,   "%s", st[i].id);
      snprintf(c.nome, sizeof c.nome, "%s", st[i].nome);
      snprintf(c.logo, sizeof c.logo, "%s", st[i].logo);
      c.cat = sCatDe(st[i].categoria[0] ? st[i].categoria : "Outros");
      if (c.cat >= 0) { sCanais[sNCanais++] = c; ok = 1; }
    }
    free(st);
  }
  // XTREAM, through the same door and for the same reasons (see xtream.h). The
  // epg_id the server sends does not come in: the guide's EPG matches by name,
  // and Xtream's id belongs to the provider's own XMLTV, which the app does not download.
  if (xtream_configurado()) {
    XtreamCanal *xt = malloc(sizeof *xt * G_MAX_CANAL);
    int n = xt ? xtream_canais(xt, G_MAX_CANAL) : 0, i;
    if (xt) sXtFalha = xtream_ultima_falha();
    for (i = 0; i < n && sNCanais < G_MAX_CANAL; i++) {
      GCanal c;
      if (sCanalPorId(xt[i].id) >= 0) continue;
      memset(&c, 0, sizeof c);
      c.epg = -1;
      snprintf(c.id,   sizeof c.id,   "%s", xt[i].id);
      snprintf(c.nome, sizeof c.nome, "%s", xt[i].nome);
      snprintf(c.logo, sizeof c.logo, "%s", xt[i].logo);
      c.cat = sCatDe(xt[i].categoria[0] ? xt[i].categoria : "Outros");
      if (c.cat >= 0) { sCanais[sNCanais++] = c; ok = 1; }
    }
    free(xt);
  }
  // SOURCE FOUND AND NO PAGE ANSWERED is also "did not answer", and not
  // "does not exist": it is the case of the channel catalog that times out
  // with the manifest having come back 200.
  if (sNFontes > 0 && !ok) sFalhas++;
  pendPronto = 1;
  if (!ok) estado = G_FALHOU;
  return NULL;
}

// Sorts the channels by category (stable in arrival order) so each row is a
// contiguous window — the same design as CatFileira — and rebuilds the
// favorites row. Runs when publishing a load and when turning off an addon in
// the panel (which removes channels from `canais[]` without waiting for the thread).
static void empacotar(void) {
  int i, w;
  // A channel from a turned-off addon does not stay. It covers the window in
  // which the panel turns off an addon with the thread already running: the
  // load that was on its way was assembled with it on and would arrive whole;
  // the next reload (recarregarPend) is what fixes the source list, but the
  // screen does not need to wait for it.
  for (i = 0, w = 0; i < nCanais; i++)
    if (!canais[i].base[0] || baseLigada(canais[i].base)) canais[w++] = canais[i];
  nCanais = w;
  // A category left without channels leaves the list — otherwise it becomes a
  // header-only row, with focus falling on it.
  { int mapa[G_MAX_CAT], k;
    for (i = 0; i < nCats; i++) catN[i] = 0;
    for (i = 0; i < nCanais; i++) if (canais[i].cat >= 0) catN[canais[i].cat]++;
    for (i = 0, k = 0; i < nCats; i++) {
      mapa[i] = catN[i] ? k : -1;
      if (catN[i]) { if (k != i) memcpy(cats[k], cats[i], sizeof cats[k]); k++; }
    }
    for (i = 0; i < nCanais; i++) if (canais[i].cat >= 0) canais[i].cat = mapa[canais[i].cat];
    nCats = k; }
  // ALPHABETICAL ORDER OF THE SECTIONS, owner's request (18/09): arrival order
  // changes depending on which addon answered first, and "hold to skip
  // section" without a predictable order is jumping in the dark. Insertion
  // sort: there are up to 48 names, once per load.
  { int a, b, mapa[G_MAX_CAT];
    for (a = 0; a < nCats; a++) mapa[a] = a;
    for (a = 1; a < nCats; a++) {
      char tmpN[64]; int tmpM = mapa[a];
      memcpy(tmpN, cats[a], sizeof tmpN);
      for (b = a - 1; b >= 0 && strcasecmp(cats[b], tmpN) > 0; b--) {
        memcpy(cats[b + 1], cats[b], sizeof cats[b]); mapa[b + 1] = mapa[b];
      }
      memcpy(cats[b + 1], tmpN, sizeof tmpN); mapa[b + 1] = tmpM;
    }
    // mapa[nova] = antiga; the channel needs the inverse.
    { int inv[G_MAX_CAT];
      for (a = 0; a < nCats; a++) inv[mapa[a]] = a;
      for (i = 0; i < nCanais; i++) if (canais[i].cat >= 0) canais[i].cat = inv[canais[i].cat]; } }
  { GCanal tmp[G_MAX_CANAL];
    int pos[G_MAX_CAT];
    for (i = 0; i < nCats; i++) catN[i] = 0;
    for (i = 0; i < nCanais; i++) if (canais[i].cat >= 0) catN[canais[i].cat]++;
    catIni[0] = 0;
    for (i = 1; i < nCats; i++) catIni[i] = catIni[i - 1] + catN[i - 1];
    memcpy(pos, catIni, sizeof pos);
    for (i = 0; i < nCanais; i++)
      if (canais[i].cat >= 0) tmp[pos[canais[i].cat]++] = canais[i];
    memcpy(canais, tmp, sizeof(GCanal) * (size_t)nCanais); }
  favAplicar();
  nFavOrd = 0;
  for (i = 0; i < nCanais && nFavOrd < G_MAX_FAV; i++)
    if (canais[i].fav) favOrd[nFavOrd++] = i;
}


// --- GUIDE CACHE ON DISK ------------------------------------------------------
//
// WHY: the guide only existed after ONE full round over the network — one GET
// per channel catalog (Pluto answers 1,500 channels in one page), plus
// Stalker/Xtream — on every app start. "It always takes a long time" (owner,
// 19/09). The list changes little: yesterday's channels are today's. So the
// last published list is kept on disk and is what the screen shows RIGHT AWAY;
// the round over the network continues, in the background, and only
// republishes if the list changed — the same rule as the home (cat_assinatura).
//
// The file is per profile (addons are per profile) and carries the structs'
// size in the header: a build that changes GCanal ignores the old cache
// instead of reading garbage.
#define GC_MAGIA  0x31474e56u   /* "NVG1" */
#define GC_VERSAO 1u
typedef struct {
  unsigned magia, versao, tamCanal, tamFonte, tamSabe;
  int nCanais, nCats, nFontes, nSabe, perfil;
} GCacheCab;
static int cacheLido;          // ja tentou ler nesta sessao
static unsigned long assinaturaPublicada;

static const char *cacheNome(void) {
  static char nome[48];
  int p = perfis_ativo();
  if (p <= 0) snprintf(nome, sizeof nome, "guia-cache.bin");
  else        snprintf(nome, sizeof nome, "guia-cache-p%d.bin", p);
  return nome;
}

// ORDER-INDEPENDENT signature (sum of per-channel hashes): the working copy
// arrives in arrival order and the published one comes out sorted by
// category, and the two must match when the content is the same.
static unsigned long assinaturaDe(const GCanal *c, int n, char cs[][64]) {
  unsigned long soma = 0;
  int i;
  for (i = 0; i < n; i++) {
    unsigned long h = 2166136261UL;
    const char *p;
    for (p = c[i].id; *p; p++) { h ^= (unsigned char)*p; h *= 16777619UL; }
    if (c[i].cat >= 0) for (p = cs[c[i].cat]; *p; p++) { h ^= (unsigned char)*p; h *= 16777619UL; }
    soma += h;
  }
  return soma ^ (unsigned long)n;
}

static void cacheGravar(void) {
  char caminho[600], tmp[620];
  GCacheCab cab;
  FILE *f;
  if (!dados_caminho(caminho, sizeof caminho, cacheNome())) return;
  snprintf(tmp, sizeof tmp, "%s.tmp", caminho);
  memset(&cab, 0, sizeof cab);
  cab.magia = GC_MAGIA; cab.versao = GC_VERSAO;
  cab.tamCanal = (unsigned)sizeof(GCanal); cab.tamFonte = (unsigned)sizeof(GFonte);
  cab.tamSabe = (unsigned)sizeof(GSabe);
  cab.nCanais = nCanais; cab.nCats = nCats; cab.nFontes = nFontes; cab.nSabe = nSabe;
  cab.perfil = perfis_ativo();
#ifdef __EMSCRIPTEN__
  dados_fs_travar();
#endif
  f = fopen(tmp, "wb");
  if (f) {
    int ok = fwrite(&cab, sizeof cab, 1, f) == 1 &&
             fwrite(canais, sizeof(GCanal), (size_t)nCanais, f) == (size_t)nCanais &&
             fwrite(cats, sizeof cats[0], (size_t)nCats, f) == (size_t)nCats &&
             fwrite(fontes, sizeof(GFonte), (size_t)nFontes, f) == (size_t)nFontes &&
             fwrite(sabe, sizeof(GSabe), (size_t)nSabe, f) == (size_t)nSabe;
    ok = (fclose(f) == 0) && ok;
    if (!ok || rename(tmp, caminho) != 0) remove(tmp);
    else { printf("[guia] cache gravado: %d canais\n", nCanais); fflush(stdout); }
  }
#ifdef __EMSCRIPTEN__
  dados_fs_liberar();
  dados_marcar_sujo(0);
#endif
}

// Reads the cache straight into the PUBLISHED vectors (runs on the draw
// thread, before any load thread exists). 1 if the screen already has a list.
static int cacheLer(void) {
  char caminho[600];
  GCacheCab cab;
  FILE *f;
  int ok;
  if (!dados_caminho(caminho, sizeof caminho, cacheNome())) return 0;
  f = fopen(caminho, "rb");
  if (!f) return 0;
  ok = fread(&cab, sizeof cab, 1, f) == 1 &&
       cab.magia == GC_MAGIA && cab.versao == GC_VERSAO &&
       cab.tamCanal == sizeof(GCanal) && cab.tamFonte == sizeof(GFonte) &&
       cab.tamSabe == sizeof(GSabe) && cab.perfil == perfis_ativo() &&
       cab.nCanais > 0 && cab.nCanais <= G_MAX_CANAL && cab.nCats > 0 && cab.nCats <= G_MAX_CAT &&
       cab.nFontes >= 0 && cab.nFontes <= G_MAX_FONTE && cab.nSabe >= 0 && cab.nSabe <= G_MAX_SABE;
  if (ok) ok = fread(canais, sizeof(GCanal), (size_t)cab.nCanais, f) == (size_t)cab.nCanais &&
               fread(cats, sizeof cats[0], (size_t)cab.nCats, f) == (size_t)cab.nCats &&
               fread(fontes, sizeof(GFonte), (size_t)cab.nFontes, f) == (size_t)cab.nFontes &&
               fread(sabe, sizeof(GSabe), (size_t)cab.nSabe, f) == (size_t)cab.nSabe;
  fclose(f);
  if (!ok) { nCanais = nCats = 0; return 0; }
  nCanais = cab.nCanais; nCats = cab.nCats; nFontes = cab.nFontes; nSabe = cab.nSabe;
  // Strings vindas do disco terminam em NUL por conta propria.
  { int i;
    for (i = 0; i < nCanais; i++) { canais[i].id[sizeof canais[i].id - 1] = 0; canais[i].nome[sizeof canais[i].nome - 1] = 0;
      canais[i].logo[sizeof canais[i].logo - 1] = 0; canais[i].base[sizeof canais[i].base - 1] = 0;
      canais[i].epg = -1;
      if (canais[i].cat < -1 || canais[i].cat >= nCats) canais[i].cat = -1; }
    for (i = 0; i < nCats; i++) cats[i][sizeof cats[i] - 1] = 0; }
  empacotar();
  assinaturaPublicada = assinaturaDe(canais, nCanais, cats);
  printf("[guia] cache lido: %d canais em %d categorias\n", nCanais, nCats);
  fflush(stdout);
  marco("guia: lista do cache na tela");
  return 1;
}

static void publicar(void) {
  int i, w;
  // THE SAME LIST THAT IS ALREADY ON SCREEN (from the cache) is not republished:
  // swapping the vector reorders and zeroes focus and scroll to show what was
  // already shown. Only the probe's verdict (`sabe`, for the panel) and the
  // failures update.
  // AN EMPTY NETWORK DOES NOT ERASE THE LIST THAT EXISTS: with no answer at
  // all (all addons down), yesterday's list is still worth more than an empty screen.
  if (sNCanais == 0 && nCanais > 0) {
    falhas = sFalhas; xtFalha = sXtFalha;
    memcpy(sabe, sSabe, sizeof sSabe); nSabe = sNSabe;
    printf("[guia] rede sem canal nenhum: fica a lista que estava\n");
    fflush(stdout);
    return;
  }
  { unsigned long nova = assinaturaDe(sCanais, sNCanais, sCats);
    if (nCanais > 0 && nova == assinaturaPublicada) {
      memcpy(sabe, sSabe, sizeof sSabe); nSabe = sNSabe;
      memcpy(fontes, sFontes, sizeof sFontes); nFontes = sNFontes;
      falhas = sFalhas; xtFalha = sXtFalha;
      printf("[guia] lista da rede igual a da tela: nao republicada\n");
      fflush(stdout);
      marco("guia: rede igual ao cache");
      return;
    }
    assinaturaPublicada = nova; }
  memcpy(canais, sCanais, sizeof(GCanal) * (size_t)sNCanais);
  memcpy(cats, sCats, sizeof sCats);
  nCanais = sNCanais; nCats = sNCats;
  // The effective sources are the thread's — rows + manifests. Without the copy,
  // the "Nenhum catalogo de canais" (No channel catalog) message and the retry
  // loop read only the rows' count.
  memcpy(fontes, sFontes, sizeof sFontes);
  nFontes = sNFontes;
  falhas = sFalhas; xtFalha = sXtFalha;
  memcpy(sabe, sSabe, sizeof sSabe);
  nSabe = sNSabe;
  (void)w;
  empacotar();
  // Focus requested with the list empty (the overlay opened by the player, for
  // example) only finds the channel now.
  if (focoPend[0]) {
    char id[80];
    snprintf(id, sizeof id, "%s", focoPend);
    focoPend[0] = 0;
    guia_focar_id(id);
  }
  printf("[guia] %d canais em %d categorias (%d favoritos)\n",
         nCanais, nCats, nFavOrd);
  fflush(stdout);
  marco("guia: lista da rede publicada");
  if (nCanais > 0) cacheGravar();
}

static void iniciarCarga(void) {
  pthread_t t;
  // No gate on nFontes: the manifest probe inside the thread may find a channel
  // catalog that no row assembled.
  if (fioVivo) return;
  fioVivo = 1;
  estado = G_BAIXANDO;
  if (pthread_create(&t, NULL, fioGuia, NULL) != 0) { fioVivo = 0; estado = G_FALHOU; }
  else pthread_detach(t);
}

// The "load" part of opening, without the "show" part. Zapping by CH+/-
// works with the guide never opened: the first tap triggers the load and
// switches nothing (the list does not exist yet), the next one already switches.
void guia_carregar(void) {
  if (!favLido) favLer();
  if (!modoLido) modoLer();
  if (!previewLido) previewLer();
  // With no source found, it tries again on every call: the home's discovery
  // may not have assembled the rows yet when the first CH+/- arrives.
  if (!fontesOk) descobrirFontes();
  // Yesterday's list RIGHT AWAY; today's comes behind it. See the cache block.
  if (!cacheLido) { cacheLido = 1; if (estado == G_PARADO && nCanais == 0) cacheLer(); }
  if (estado == G_PARADO || estado == G_FALHOU) iniciarCarga();
  epg_iniciar();
}

// --- screen state ---------------------------------------------------------------
static int   aberta, overlay, querSair;
static int   focoLin, focoCol;
static float rolY, velY;
static float rolX[G_MAX_CAT + 1];     // por linha (0 = favoritos)
static float entrada;
static int   pediuCanal; static CatItem pedido;
// CATEGORIES PANEL (left drawer). 0 = closed; 1 = opened by HOLDING ↑↓ (release
// enters the chosen category); 2 = opened by the "Categorias" chip (stays
// open, OK enters, Back closes). catFoco is the focused row INSIDE the panel —
// the guide only changes section on confirm.
static int    catAberto, catFoco;
static float  catAnim, catRol, catVelRol;
static int    dirSeg;                 // SDLK_UP/DOWN segurado, 0 = solto
static Uint32 dirDesde, dirTick, ultNavCat;

// OK longo = favorito.
static Uint32 okDesde; static int okLongo;

// --- video preview: is a PLAYER SESSION in the preview ---------------------
// SINCE 25/09/2026 the preview has no pipeline of its own. It was a thread
// that fetched ONE url and called video_tocar directly, and so OK on the
// channel already playing in the preview RELOADED everything through the
// player (owner's complaint: "instead of just going full screen, it starts
// loading again"). Now the preview is the player in "mini in the guide" mode
// (player.h): the guide ASKS (guia_pediu_preview), the app opens the session
// with player_manter_mini, and the same flow goes from full screen to
// preview and back by only swapping the rectangle.
//
// WHO IS IN THE PREVIEW:
//   - guide open with no channel on air, preview on: the FOCUSED channel,
//     after the focus rests for G_PREVIEW_ESPERA_MS;
//   - guide open WITH a channel on air (Back from full screen, full guide
//     opened from the strip, guide opened from the bar with the PiP on air):
//     the channel that WAS playing, and it stays — navigating does not change
//     what plays, as in YouTube TV and TiviMate. Only OK on another channel
//     switches (and then it goes to full screen). `previewPreso` keeps this.
// Focus rest before requesting the preview. 600 and not the old thread's 350:
// now each request is a source search by the player, and passing the arrow
// over three channels should not open three searches.
#define G_PREVIEW_ESPERA_MS 600u
static int      previewPreso;           // adopted on-air channel: does not follow the focus
static char     previewId[80];          // canal pedido/tocando no preview
static Uint32   previewFocoMudou;       // when the focus reached the current channel
static int      previewUltLin = -1, previewUltCol = -1;
static int      pedPreview, pedPararPreview, pedRestaurar, pedGuiaCheio;
static CatItem  pedPreviewItem;

// Foco no CABECALHO (controle segmentado + Addons). 0 = nas linhas.
static int   focoTopo, topoCol;
static float animTopo[G_TOPO_N];

// HERO: the channel it shows and the text opacity. Switching channels drops
// the text to 40% and the spring brings it back (~150 ms) — the switch reads
// as a transition, not a flicker. It does not start from zero: holding the
// arrow, the text would stay faded the whole time.
static char  heroId[80];
static float heroA = 1.0f;

// THE GRID'S FOCUS RING, which SLIDES from cell to cell instead of jumping.
// The target is measured at draw time (that is where it is known where each
// cell landed) in CONTENT coordinates (y without the scroll), and the spring
// chases the target in the draw itself, with dt taken from the clock that
// guia_desenhar receives. A target too far away (mode switch, section jump)
// is assumed at once.
static GfxRect focoAnel, focoAnelAlvo;
static int     focoAnelOk, focoAnelTem;
static Uint32  focoAnelTick;

// List mode: time window offset (min, multiple of 30) and its own vertical
// scroll — the cards one moves in rows, this one in rows of different
// height, and mixing the two in a single spring pulled the list to the
// wrong place on the mode switch.
static int   janelaDesl;
static float rolL, velL;

// Addons panel over the guide.
static int   painel, paFoco, paMexeu;
// 1 when in this visit someone TURNED ON an addon (or installed a new one).
// Turning on only brings a catalog by downloading from the network, so closing
// asks for desc_repetir() — the full cycle. Turning off needs no network: the
// addon's rows leave by filter (desligada() in descoberta.c), and
// desc_remontar_fileiras() rebuilds the home in memory without redoing Trakt,
// without rereading manifests and without re-downloading catalogs. Without
// this flag, turning off an addon in the Guide triggered a ~20 s cycle that
// re-downloaded ALL the manifests (including those of turned-off addons) for nothing.
static int   paLigou;
static float paRol, paVelRol;
// Panel row that failed to install (-1 = none) and the reason, so the
// sentence is the right one: "the account is full" and "it was not possible"
// are different things to someone on the couch.
static int   paErro = -1, paErroCheio;
// There is a guide reload waiting for the current load thread to finish.
static int   recarregarPend;

// When the last load attempt with an empty guide was. See guia_atualizar.
#define G_RETENTAR_MS 10000u
static Uint32 ultTentativa;

// Snapshot of the overlay OPENING. The firmware repeats the KEYDOWN of a held
// key, and the key that OPENS (blue, or `s` on Tizen) is the same that CLOSES:
// without this rest period, holding the button a little longer opened and
// closed the overlay in ~130 ms — the reported symptom of "the guide does not
// appear when something is playing".
static Uint32 overlayDesde;
#define G_OVERLAY_REP_MS 400

// TRIGGERS THE NEIGHBORS OF THE FOCUS.
//
// Zapping in the guide waited for a query to ALL addons on every channel. The
// source cache (fontecache.c) fetches the neighbors while the person decides,
// and only when the main fetch is idle — a real request has priority and the
// prefetch yields.
//
// ONE ON EACH SIDE, and not the whole row: each triggered channel is a network
// query to an addon that the person may never open. One neighbor covers the
// common case (down/up one) without turning navigation into a request storm.
//
// THIS SHORTENS THE COMMON CASE, IT DOES NOT FIX SLOWNESS. There is an open
// report of a source that takes minutes; the prefetch hides part of it and
// does not replace finding the cause.
static void engatilharVizinhos(void) {
  GCanal *antes  = linhaItem(focoLin, focoCol - 1);
  GCanal *depois = linhaItem(focoLin, focoCol + 1);
  fontecache_engatilhar(antes  ? antes->id  : NULL, antes  ? antes->base  : NULL,
                        depois ? depois->id : NULL, depois ? depois->base : NULL);
}

static void focoValido(void) {
  int l = nLinhas();
  if (focoLin >= l) focoLin = l - 1;
  if (focoLin < 0) focoLin = 0;
  if (focoCol >= linhaN(focoLin)) focoCol = linhaN(focoLin) - 1;
  if (focoCol < 0) focoCol = 0;
  engatilharVizinhos();
}

// --- video preview: requests to the app -----------------------------------------
static void canalParaItem(const GCanal *c, CatItem *dst);
static GCanal *canalPorId(const char *id) {
  int i;
  if (!id || !id[0]) return NULL;
  for (i = 0; i < nCanais; i++) if (!strcmp(canais[i].id, id)) return &canais[i];
  return NULL;
}
static char pedidoBase[600];
static void previewPedir(GCanal *c) {
  if (!c || !c->id[0]) return;
  canalParaItem(c, &pedPreviewItem);
  snprintf(pedidoBase, sizeof pedidoBase, "%s", c->base);
  snprintf(previewId, sizeof previewId, "%s", c->id);
  pedPreview = 1;
}
// To stop the preview (leaving the guide, turning the preview off). The app is
// what stops it: the session belongs to the player.
static void previewParar(void) {
  pedPreview = 0;
  previewId[0] = 0;
  previewPreso = 0;
  pedPararPreview = 1;
}

void guia_abrir(void) {
  guia_carregar();
  if (!previewLido) previewLer();
  aberta = 1; querSair = 0; entrada = 0.0f;
  focoTopo = 0; painel = 0;
  previewPreso = 0; previewId[0] = 0;
  previewUltLin = previewUltCol = -1; previewFocoMudou = SDL_GetTicks();
  focoValido();
}

// THE ON-AIR CHANNEL COMES TO THE GUIDE. The app has already told the player
// to shrink to the preview (player_minimizar_para_guia or player_mini_no_guia);
// here the guide only learns who is playing, focuses its row and stops
// following the focus.
void guia_adotar_canal(const char *id) {
  if (!id || !id[0]) return;
  snprintf(previewId, sizeof previewId, "%s", id);
  previewPreso = 1; pedPreview = 0; pedPararPreview = 0;
  overlay = 0; aberta = 1;
  guia_focar_id(id);
  previewUltLin = focoLin; previewUltCol = focoCol;
}

int guia_pediu_preview(CatItem *it) {
  if (!pedPreview || !it) return 0;
  pedPreview = 0; *it = pedPreviewItem; return 1;
}
int guia_pediu_parar_preview(void) { int v = pedPararPreview; pedPararPreview = 0; return v; }
int guia_pediu_restaurar(void)     { int v = pedRestaurar; pedRestaurar = 0; return v; }
int guia_pediu_guia_cheio(void)    { int v = pedGuiaCheio; pedGuiaCheio = 0; return v; }
void guia_preview_rect(float *x, float *y, float *w, float *h) {
  *x = G_PREVIEW_X; *y = G_PREVIEW_Y; *w = G_PREVIEW_W; *h = G_PREVIEW_H;
}

// THE STRIP ("mini guide") over the full-screen video. It disappears by itself
// after G_B_OCIOSO_MS without a key, like the reference mini guides.
#define G_B_OCIOSO_MS 6000u
static Uint32 bandaUlt;
void guia_overlay_abrir(void) {
  guia_carregar();
  overlay = 1; entrada = 0.0f;
  overlayDesde = bandaUlt = SDL_GetTicks();
  focoTopo = 0; painel = 0; catAberto = 0;
  janelaDesl = 0; focoAnelOk = 0;
  focoValido();
}

int guia_aberta(void)         { return aberta; }
int guia_overlay_aberta(void) { return overlay; }
int guia_visivel(void)        { return aberta || overlay; }
int guia_quer_sair(void)      { int q = querSair; querSair = 0; return q; }

// The focus requested with the list still downloading stays pending in
// focoPend; publicar() applies it as soon as the channels arrive — the overlay
// opened by the player focuses the on-air channel even if the load only
// finished later.
void guia_focar_id(const char *id) {
  int l, c;
  if (!id || !*id) return;
  snprintf(focoPend, sizeof focoPend, "%s", id);
  for (l = 0; l < nLinhas(); l++)
    for (c = 0; c < linhaN(l); c++)
      if (!strcmp(linhaItem(l, c)->id, id)) { focoLin = l; focoCol = c; return; }
}

const char *guia_id_focado(void) {
  GCanal *c = linhaItem(focoLin, focoCol);
  return c ? c->id : "";
}

int guia_pediu_canal(CatItem *saida) {
  if (!pediuCanal || !saida) return 0;
  pediuCanal = 0;
  *saida = pedido;
  return 1;
}

// --- navegacao ------------------------------------------------------------------
static void canalParaItem(const GCanal *c, CatItem *dst) {
  memset(dst, 0, sizeof *dst);
  snprintf(dst->imdb,    sizeof dst->imdb,    "%s", c->id);
  snprintf(dst->tipo,    sizeof dst->tipo,    "%s", "channel");
  snprintf(dst->titulo,  sizeof dst->titulo,  "%s", c->nome);
  snprintf(dst->poster,  sizeof dst->poster,  "%s", c->logo);
  snprintf(dst->backdrop,sizeof dst->backdrop,"%s", c->logo);
  snprintf(dst->sinopse, sizeof dst->sinopse, "%s", c->desc);
  snprintf(dst->genero,  sizeof dst->genero,  "%s · %s",
           i18n("Canal"), c->cat >= 0 ? cats[c->cat] : "");
}

// The origin of the LAST requested channel, read by app.c along with the
// CatItem. It stays out of the CatItem on purpose: it is written to disk
// (catalogo-rede.bin) and a new field would invalidate everyone's cache for a
// session datum.
const char *guia_canal_origem(void) { return pedidoBase; }

static time_t janelaIni(time_t agoraT);
static time_t instanteFoco(time_t agoraT);
static int epgDo(GCanal *c);
static void pedirCanal(GCanal *c);

// The instant the focus points to, in the full grid or in the mini guide strip.
static time_t tFocoAgora(void) {
  time_t t = time(NULL);
  if (overlay) return janelaDesl > 0 ? janelaIni(t) + 10 * 60 : t;
  return instanteFoco(t);
}

// The program of the focused cell (the one covering tFocoAgora), 1 if there is one.
static int programaFocado(GCanal *c, EpgProg *p) {
  int epg;
  if (!c) return 0;
  epg = epgDo(c);
  return epg >= 0 && epg_agora(epg, tFocoAgora(), p);
}

// OK ON A FUTURE CELL SETS (OR CLEARS) THE REMINDER — a program that has not
// started has nothing to watch, so OK there can only mean "notify me". Owner's
// request (25/09/2026): "notify me about a program that is about to start". On
// any other cell OK is the usual: watch the channel. The cell is only in the
// future with the grid ADVANCED (RIGHT), which is precisely the gesture of
// someone looking for what comes later.
static void acaoOk(void) {
  GCanal *c = linhaItem(focoLin, focoCol);
  EpgProg p;
  if (c && programaFocado(c, &p) && p.ini > time(NULL)) {
    char msg[200];
    int r = lembrete_alternar(c->id, c->nome, p.titulo, c->base, p.ini, p.fim);
    if (r == 1) snprintf(msg, sizeof msg, i18n("Lembrete marcado: %s"), p.titulo);
    else if (r == 0) snprintf(msg, sizeof msg, "%s", i18n("Lembrete cancelado"));
    else snprintf(msg, sizeof msg, "%s", i18n("Não cabe mais lembrete"));
    glem_aviso_curto(msg);
    printf("[lembrete] %s\n", r == 1 ? "marcado" : r == 0 ? "cancelado" : "lista cheia");
    fflush(stdout);
    return;
  }
  pedirCanal(c);
}

// THE CHANNEL OF A REMINDER, for the card's "Assistir" (Watch): the guide's
// CatItem when the list is already loaded; otherwise only the stored identity.
int guia_item_do_canal(const char *id, const char *nome, const char *base, CatItem *it) {
  GCanal *c = canalPorId(id);
  if (c) { canalParaItem(c, it); snprintf(pedidoBase, sizeof pedidoBase, "%s", c->base); return 1; }
  if (!id || !id[0]) return 0;
  memset(it, 0, sizeof *it);
  snprintf(it->imdb, sizeof it->imdb, "%s", id);
  snprintf(it->tipo, sizeof it->tipo, "%s", "channel");
  snprintf(it->titulo, sizeof it->titulo, "%s", nome ? nome : "");
  snprintf(pedidoBase, sizeof pedidoBase, "%s", base ? base : "");
  return 1;
}

static void pedirCanal(GCanal *c) {
  if (!c || pediuCanal) return;
  // OK ON THE CHANNEL THAT IS ALREADY PLAYING (in the preview, or behind the
  // strip): full screen with the SAME flow, reloading nothing. Any other
  // channel opens through the usual path — the new session's player_abrir
  // releases the preview.
  if (!strcmp(c->id, player_id_canal()) &&
      (player_mini_no_guia_ativo() || player_aberto())) {
    if (player_mini_no_guia_ativo()) pedRestaurar = 1;
    overlay = 0;
    return;
  }
  pedPreview = 0; previewId[0] = 0; previewPreso = 0;
  canalParaItem(c, &pedido);
  snprintf(pedidoBase, sizeof pedidoBase, "%s", c->base);
  pediuCanal = 1;
  // In the overlay OK SWITCHES the channel and returns to the video: staying
  // open over the switch would leave the person watching behind a grid they
  // have already used.
  overlay = 0;
}

// The published order is the guide's (channels grouped by category, in the
// order the addon declares them), so CH+/− walks exactly what is seen on
// screen. It wraps at the ends: from "premiere" straight to "globo" is the
// old way of zapping, not a focus error.
int guia_zap(const char *idAtual, int dir, CatItem *saida) {
  int i, alvo = 0;
  if (!saida || estado != G_PRONTO || nCanais < 1) return 0;
  for (i = 0; i < nCanais; i++)
    if (!strcmp(canais[i].id, idAtual ? idAtual : "")) { alvo = i; break; }
  alvo = (alvo + dir + nCanais) % nCanais;
  canalParaItem(&canais[alvo], saida);
  return 1;
}

static void moverVertical(int dir) {
  int nl = nLinhas();
  if (nl < 1) return;
  focoLin += dir;
  if (focoLin < 0) focoLin = 0;
  if (focoLin >= nl) focoLin = nl - 1;
  if (focoCol >= linhaN(focoLin)) focoCol = linhaN(focoLin) - 1;
  if (focoCol < 0) focoCol = 0;
}

// Skips a whole CATEGORY. In skip-category mode the focus does not go down
// row by row: it goes straight to the first channel of the next section — and
// it is the only reasonable way to cross ~34 sections with a remote control.
static void saltarCat(int dir) {
  int nl = nLinhas();
  if (nl < 1) return;
  focoLin += dir;
  if (focoLin < 0) focoLin = 0;
  if (focoLin >= nl) focoLin = nl - 1;
  focoCol = 0;
}

// --- painel de categorias -------------------------------------------------------
static void catAbrir(int modo, int dir) {
  if (nLinhas() < 1) return;
  if (!catAberto) catFoco = focoLin;
  catAberto = modo;
  if (dir) {
    catFoco += dir;
    if (catFoco < 0) catFoco = 0;
    if (catFoco >= nLinhas()) catFoco = nLinhas() - 1;
  }
}
static void catMover(int dir) {
  catFoco += dir;
  if (catFoco < 0) catFoco = 0;
  if (catFoco >= nLinhas()) catFoco = nLinhas() - 1;
}
static void catFechar(void) { catAberto = 0; dirSeg = 0; }
// Enters the chosen category: its first channel, focus back on the grid.
static void catConfirmar(void) {
  if (catFoco != focoLin) { focoLin = catFoco; focoCol = 0; }
  focoTopo = 0;
  catFechar();
  focoValido();
}

// In list mode navigation is channel by channel ACROSS categories: DOWN on the
// last channel of "Filmes" falls on the first of "Esportes". It is what a
// vertical list promises; stopping at the category edge would force the person
// to discover there is a "skip section" just to keep going down.
static void moverLista(int dir) {
  if (nLinhas() < 1) return;
  if (dir > 0) {
    if (focoCol + 1 < linhaN(focoLin)) focoCol++;
    else if (focoLin + 1 < nLinhas()) { focoLin++; focoCol = 0; }
  } else {
    if (focoCol > 0) focoCol--;
    else if (focoLin > 0) { focoLin--; focoCol = linhaN(focoLin) - 1; }
  }
}

static void alternarModo(void) {
  modoLista = !modoLista;
  modoGravar();
  // The focused channel is the same; only the scroll restarts from the right
  // place for the new mode (the two springs are independent, see the declaration).
  velY = 0.0f; velL = 0.0f;
  janelaDesl = 0;
}

// --- addons panel -------------------------------------------------------------
// Panel items, in order: the account's CHANNEL addons (paIdx[i] = index in
// addons.c) and then the recommended ones (index = paN + k).
//
// ONLY CHANNEL PROVIDERS GET IN. This is the guide's panel, not the Settings
// addons screen: Cinemeta, TMDB and OpenSubtitles have nothing to do with the
// channel list, and turning them on or off from here only confused ("I turned
// it off and nothing changed"). The criterion is the manifest this guide's
// probe read (sabe[]): supplies channels = in; does not supply = out; DID NOT
// ANSWER = in, because a channel addon whose server is down (FrostView on
// 408) is exactly what the person wants to be able to turn off from here.
// Before the first probe all are "did not answer" and the panel lists all of
// them — for a few seconds, and saying "ainda nao conferido" (not yet checked).
#define G_MAX_PA 16
static int paIdx[G_MAX_PA], paN;
static void painelMontar(void) {
  int i;
  paN = 0;
  for (i = 0; i < addons_n() && paN < G_MAX_PA; i++) {
    const char *b = addons_base(i);
    if (!b || !b[0]) continue;
    if (sabeCanal(b) == 0) continue;
    paIdx[paN++] = i;
  }
  if (paFoco >= paN + nRec) paFoco = paN + nRec - 1;
  if (paFoco < 0) paFoco = 0;
}
static int painelN(void) { return paN + nRec; }

static void painelAbrir(void) {
  recLer();
  painel = 1; paFoco = 0; paMexeu = 0; paLigou = 0; paRol = 0.0f; paVelRol = 0.0f;
  paErro = -1;
  painelMontar();
  // The panel shows what the manifest said; if the Settings probe never ran, it
  // is cheap to request it now (once per list, see addons.h).
  addons_sondar_manifestos();
}

// TURNING ON/OFF TAKES EFFECT RIGHT AWAY, not when the panel closes. Turning
// off removes that addon's channels from `canais[]` in this very frame (no
// network) and requests the reload in the background so the source list stays
// coherent; turning on can only bring channels by downloading the catalog, so
// it requests the reload and the current list stays on screen until it
// arrives (G_BAIXANDO draws the list that exists). desc_repetir, which is the
// home's cycle (~20 s on the TV), stays once per visit, on close.
static void painelAplicar(int i) {
  const char *b = addons_base(i);
  if (!addons_ativo(i) && b && b[0]) {
    int k, w, antes = nCanais;
    empacotar();   // already discards the channels of a turned-off addon
    if (nCanais != antes) focoValido();
    // This addon's sources leave here too: fioGuia copies `fontes[]` before
    // probing, and baseLigada() already blocks them there — this is only so
    // the "nenhum catalogo" (no catalog) label does not count the source of a turned-off addon.
    for (k = 0, w = 0; k < nFontes; k++)
      if (strcmp(fontes[k].base, b) != 0) fontes[w++] = fontes[k];
    nFontes = w;
  }
  if (fioVivo) recarregarPend = 1;
  else { estado = G_PARADO; ultTentativa = 0; iniciarCarga(); }
}

// CLOSING IS WHEN THE REST OF THE APP FINDS OUT. Same rule as addonsui.c on
// TURN ON: desc_repetir() redoes the whole cycle (~20 s on the TV) because
// turning on an addon only brings a catalog by downloading its manifest. On
// TURN OFF, however, there is nothing to download — the addon's rows leave by
// filter (desligada() in descoberta.c), and desc_remontar_fileiras() rebuilds
// the home in memory, without network, without rereading Trakt and without
// re-downloading the other addons' manifests (which is the overhead the owner
// saw in the log as "reloads everything again, including the disabled ones").
// It runs once per visit, not per key: the guide already updated itself on
// every key in painelAplicar.
static void painelFechar(void) {
  painel = 0;
  if (!paMexeu) return;
  paMexeu = 0;
  if (paLigou) {
    paLigou = 0;
    desc_repetir();
  } else {
    // It only turned off in this visit: reassembles the rows without touching the
    // network. If discovery has a cycle on air, desc_remontar_fileiras operates
    // on the last completed assembly and the cycle that arrives later applies
    // on top — no race, because cat_republicar_fileiras and cat_definir_tudo
    // are both atomic on the draw thread.
    desc_remontar_fileiras();
  }
}

static void instalar(int k) {
  // addons_adicionar instead of export-append-define.
  //
  // The old path worked, with two side effects: addons_definir_lista REDOES
  // the list and with that zeroes the `sondado` and the manifest `id` of ALL
  // addons — and that id is the key the account's collections use, so losing
  // it makes a collection open empty until the next probe. And the log
  // recorded "vindos da conta" (coming from the account) for a list that came from here.
  paErro = -1; paErroCheio = 0;
  if (k < 0 || k >= nRec) return;
  if (!addons_adicionar(rec[k].nome, rec[k].url)) {
    paErro = paN + k;
    paErroCheio = (addons_n() >= 16);
    return;
  }
  sync_sujar_addons();
  paMexeu = 1;
  paLigou = 1;   // install and turn on: it needs to download the manifest and the catalog
  // The newly installed one enters the section above (still "nao conferido",
  // not yet checked) and the focus follows the same item, which went down a row.
  painelMontar();
  if (paFoco < paN + nRec - 1) paFoco++;
  painelAplicar(addons_n() - 1);
}

static void painelOk(void) {
  if (paFoco < paN) {
    int i = paIdx[paFoco];
    int ligado = addons_alternar(i);
    sync_sujar_addons();   // turning off here is turning off on the phone too
    paMexeu = 1;
    if (ligado) paLigou = 1;   // turned on (or just installed): closing asks for a cycle
    painelAplicar(i);
  } else if (paFoco - paN < nRec && !recInstalado(&rec[paFoco - paN])) {
    instalar(paFoco - paN);
  }
}

// A held OK is NOT several OKs: the firmware repeats the KEYDOWN every ~130
// ms, and without this rest period holding the key turned the addon on and off
// in sequence (addonsui.c inherits this behavior; here it does not).
static Uint32 paOkTick;
static void painelEvento(SDL_Keycode k, Uint32 agora) {
  int n = painelN();
  if (k == SDLK_UP)   { if (paFoco > 0) paFoco--; return; }
  if (k == SDLK_DOWN) { if (paFoco + 1 < n) paFoco++; return; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    if (n > 0 && agora - paOkTick >= G_REP_MS) { paOkTick = agora; painelOk(); }
    return;
  }
}

static void sair(void) {
  if (painel) { painelFechar(); return; }
  if (catAberto) { catFechar(); return; }
  if (overlay) overlay = 0;
  else { aberta = 0; querSair = 1; previewParar(); }
  catAberto = 0; dirSeg = 0; okDesde = 0; focoTopo = 0;
}

void guia_evento(const SDL_Event *e) {
  if (!guia_visivel()) return;

  if (e->type == SDL_KEYUP) {
    SDL_Keycode k = e->key.keysym.sym;
    if (k == SDLK_UP || k == SDLK_DOWN) {
      dirSeg = 0;
      // Released the arrow that opened the panel: enters where its focus stopped.
      if (catAberto == 1) catConfirmar();
    }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      if (okDesde && !okLongo) acaoOk();
      okDesde = 0; okLongo = 0;
    }
    return;
  }
  if (e->type != SDL_KEYDOWN) return;
  SDL_Keycode k = e->key.keysym.sym;
  Uint32 agora = SDL_GetTicks();

  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
    sair(); return;
  }
  // ON THE STRIP, BLUE OPENS THE FULL GUIDE (the on-air channel shrinks to the
  // preview; the app does that, through guia_pediu_guia_cheio). The
  // G_OVERLAY_REP_MS rest period ignores the firmware repeat of the button
  // that OPENED the strip, otherwise holding blue jumped straight to the full guide.
  if (overlay && (k == SDLK_s || e->key.keysym.scancode == NV_SCANCODE_BLUE)) {
    if (agora - overlayDesde < G_OVERLAY_REP_MS) return;
    overlay = 0; pedGuiaCheio = 1; return;
  }
  // The rest of the strip: UP/DOWN walk channel by channel (crossing the
  // categories), LEFT/RIGHT walk time, OK switches channel (on the same
  // channel it only closes — see pedirCanal). Every key postpones the disappearance.
  if (overlay) {
    bandaUlt = agora;
    if (k == SDLK_UP || k == SDLK_DOWN) {
      if (agora - overlayDesde < G_OVERLAY_REP_MS && k == SDLK_DOWN) return;
      moverLista(k == SDLK_DOWN ? 1 : -1);
      return;
    }
    if (k == SDLK_LEFT)  { if (janelaDesl > 0) janelaDesl -= G_L_PASSO_MIN; return; }
    if (k == SDLK_RIGHT) { if (janelaDesl < G_L_DESL_MAX) janelaDesl += G_L_PASSO_MIN; return; }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      if (!okDesde) { okDesde = agora; okLongo = 0; }
      return;
    }
    if (e->key.keysym.scancode == NV_SCANCODE_CH_UP ||
        e->key.keysym.scancode == NV_SCANCODE_CH_DOWN) {
      saltarCat(e->key.keysym.scancode == NV_SCANCODE_CH_UP ? -1 : 1);
      return;
    }
    return;
  }

  // The addons panel captures everything that is not Back (handled above).
  if (painel) { painelEvento(k, agora); return; }

  // The categories panel captures the arrows and OK while open.
  if (catAberto) {
    if (k == SDLK_UP || k == SDLK_DOWN) {
      int dir = k == SDLK_DOWN ? 1 : -1;
      if (catAberto == 1) {
        // Holding: one step every G_CAT_PASSO_MS, not every firmware repeat
        // (~130 ms), which crossed ten sections in a blink.
        dirTick = agora;
        if (agora - ultNavCat >= G_CAT_PASSO_MS) { catMover(dir); ultNavCat = agora; }
      } else catMover(dir);
      return;
    }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_RIGHT) { catConfirmar(); return; }
    if (k == SDLK_LEFT) { catFechar(); return; }
    return;
  }

  // YELLOW toggles list and cards from anywhere. `l` on the Mac keyboard
  // is the bench equivalent, as `s` is for blue.
  if (e->key.keysym.scancode == G_SCANCODE_YELLOW || k == SDLK_l) {
    dirSeg = 0; catAberto = 0;
    alternarModo();
    return;
  }

  // CH+/- on the LG remote (scancodes 480/481 of SDL_webOS.h): inside the
  // guide they skip CATEGORY, not channel — it is the same reading as the
  // "hold" without requiring the gesture. On Tizen CH+ arrives as "s"
  // (tizen-shell.html), and CH- does not arrive — the shell does not register it.
  if (e->key.keysym.scancode == NV_SCANCODE_CH_UP ||
      e->key.keysym.scancode == NV_SCANCODE_CH_DOWN ||
      (!overlay && k == SDLK_s)) {
    focoTopo = 0;
    saltarCat(e->key.keysym.scancode == NV_SCANCODE_CH_UP ? -1 : 1);
    return;
  }

  // Focus on the header: LEFT/RIGHT among the three controls, DOWN goes back to
  // the rows, OK acts. UP does nothing — there is nothing above.
  if (focoTopo) {
    dirSeg = 0;
    if (k == SDLK_LEFT)  { if (topoCol > 0) topoCol--; return; }
    if (k == SDLK_RIGHT) { if (topoCol + 1 < G_TOPO_N) topoCol++; return; }
    if (k == SDLK_DOWN)  { focoTopo = 0; return; }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      if (topoCol == G_TOPO_CATEGORIAS) catAbrir(2, 0);
      else if (topoCol == G_TOPO_ADDONS) painelAbrir();
      else if (topoCol == G_TOPO_PREVIEW) {
        previewLigado = !previewLigado;
        previewGravar();
        if (previewLigado) { previewUltLin = previewUltCol = -1; previewFocoMudou = 0; }
        else previewParar();
      }
      else if ((topoCol == G_TOPO_LISTA) != modoLista) alternarModo();
      return;
    }
    return;
  }

  if (k == SDLK_UP || k == SDLK_DOWN) {
    int dir = (k == SDLK_DOWN) ? 1 : -1;
    int fresco = !(dirSeg == k && agora - dirTick < G_REP_MS);
    // UP on the first row goes up to the header — only on a FRESH tap: whoever
    // is holding UP wants skip-category mode, not the control.
    if (dir < 0 && fresco && focoLin == 0 && (!modoLista || focoCol == 0)) {
      focoTopo = 1; topoCol = modoLista ? G_TOPO_LISTA : G_TOPO_CARTOES;
      dirSeg = 0;
      return;
    }
    // Still holding the same direction? The firmware repeats the KEYDOWN every
    // ~130 ms; the clock is what tells a "tap" from a "hold".
    if (!fresco) {
      if (agora - dirDesde >= G_HOLD_MS) {
        catAbrir(1, dir);
        ultNavCat = agora; dirTick = agora;
        return;
      }
    } else { dirSeg = k; dirDesde = agora; }
    dirTick = agora;
    if (modoLista) moverLista(dir); else moverVertical(dir);
    return;
  }
  // Qualquer outra tecla desarma a direcao segurada.
  dirSeg = 0;

  // In list mode LEFT/RIGHT walk the TIME WINDOW, half an hour per tap, up to
  // 3 h ahead — the "what airs later" question that the traditional grid
  // answers and the card does not.
  //
  // LEFT WITH NOWHERE TO GO (first column, or time window already at "now")
  // GOES UP TO THE HEADER — Cards/List/Addons — from any row. Owner's request
  // (21/09/2026): "if I want to change something I have to go up the whole
  // list". DOWN on the header returns to the row it was on.
  if (modoLista) {
    if (k == SDLK_LEFT)  { if (janelaDesl > 0) janelaDesl -= G_L_PASSO_MIN;
                           else { focoTopo = 1; topoCol = G_TOPO_LISTA; } return; }
    if (k == SDLK_RIGHT) { if (janelaDesl < G_L_DESL_MAX) janelaDesl += G_L_PASSO_MIN; return; }
  } else {
    if (k == SDLK_LEFT)  { if (focoCol > 0) focoCol--;
                           else { focoTopo = 1; topoCol = G_TOPO_CARTOES; } return; }
    if (k == SDLK_RIGHT) { if (focoCol + 1 < linhaN(focoLin)) focoCol++; return; }
  }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    if (!okDesde) { okDesde = agora; okLongo = 0; }
    return;
  }
}

// --- EPG per channel ---------------------------------------------------------------
// Resolves and caches the grid index. -2 marks "no real grid" so as not to
// query again every frame.
static int epgDo(GCanal *c) {
  if (c->epg == -1) {
    if (epg_estado() != EPG_PRONTO) return -1;
    c->epg = epg_match(c->nome);
    if (c->epg < 0) c->epg = -2;
  }
  return c->epg;
}

// When the EPG grid is (re)published, the stored indices die — replacing the
// whole vector makes every one -1 again.
static int epgRev, epgEraPronto;
static void epgPasso(void) {
  int pronto = epg_estado() == EPG_PRONTO;
  epg_passo();
  if (pronto && !epgEraPronto) {
    epgRev++;
    for (int i = 0; i < nCanais; i++) canais[i].epg = -1;
  }
  epgEraPronto = pronto;
}

// Vertical position (before scrolling) of channel `c` of row `l` in list
// mode, and the total height. Rows of unequal height (header x channel)
// prevent the closed-form math that cards mode uses.
static float listaYDe(int l, int c) {
  float y = 0.0f;
  for (int i = 0; i < l; i++) y += G_L_HEAD + (float)linhaN(i) * G_L_ROW;
  return y + G_L_HEAD + (float)c * G_L_ROW;
}
static float listaAltura(void) {
  float y = 0.0f;
  for (int i = 0; i < nLinhas(); i++) y += G_L_HEAD + (float)linhaN(i) * G_L_ROW;
  return y;
}

// Position of each item of the addons panel, relative to the top of the list.
// The fixed numbers are the height of the section label (36) and, in the
// second section, the breathing room (28) + label (36) + the two-line
// sentence about curation (60). desenharPainelAddons uses the same math —
// change here and there.
static float paItemY(int i) {
  int n = paN;
  if (i < n) return 36.0f + (float)i * G_PA_ROW;
  return 36.0f + (float)n * G_PA_ROW + 28.0f + 36.0f + 60.0f + (float)(i - n) * G_PA_ROW_REC;
}
#define G_PA_LISTA_Y 200.0f

void guia_atualizar(float dt, Uint32 agora) {
  entrada = anim_mola(entrada, guia_visivel() ? 1.0f : 0.0f, dt, NV_MOLA_TELA);
  if (pendPronto) {
    publicar(); estado = G_PRONTO; pendPronto = 0; fioVivo = 0; focoValido();
    if (painel) painelMontar();   // sabe[] mudou: quem nao fornece canal sai
  }
  // The addons panel requested a reload with the thread still alive: now that
  // it has ended, it goes.
  if (recarregarPend && !fioVivo) {
    recarregarPend = 0; estado = G_PARADO; ultTentativa = 0; iniciarCarga();
  }
  // PREVIEW: applies the URL the thread fetched (on the draw thread, never the
  // network one) and starts the preview when the focus rests on a new channel.
  if (overlay && agora - bandaUlt > G_B_OCIOSO_MS) { overlay = 0; okDesde = 0; }
  // The focus changed channel: the rest clock restarts.
  { static int ul = -1, uc = -1;
    if (focoLin != ul || focoCol != uc) { ul = focoLin; uc = focoCol; previewFocoMudou = agora; } }
  if (aberta && !overlay && previewLigado && !previewPreso && !player_aberto() &&
      nCanais > 0 && (estado == G_PRONTO || estado == G_BAIXANDO) &&
      (focoLin != previewUltLin || focoCol != previewUltCol) &&
      agora - previewFocoMudou >= G_PREVIEW_ESPERA_MS) {
    GCanal *c = linhaItem(focoLin, focoCol);
    previewUltLin = focoLin; previewUltCol = focoCol;
    if (c && c->id[0] && strcmp(c->id, previewId)) previewPedir(c);
  }
  if (!guia_visivel()) return;

  for (int i = 0; i < G_TOPO_N; i++)
    animTopo[i] = anim_mola(animTopo[i], focoTopo && topoCol == i ? 1.0f : 0.0f,
                            dt, NV_MOLA_FOCO);

  { GCanal *hc = linhaItem(focoLin, focoCol);
    const char *id = hc ? hc->id : "";
    if (strcmp(id, heroId)) {
      snprintf(heroId, sizeof heroId, "%s", id);
      if (heroA > 0.4f) heroA = 0.4f;
    }
    heroA = anim_mola(heroA, 1.0f, dt, 16.0f); }

  // List mode scrolling: the focused row stays ONE row from the top (the grid
  // below the hero shows five; two of context on top left the focus almost at
  // the footer), with its category header visible when it is the first one.
  if (modoLista && nLinhas() > 0) {
    float areaH = G_L_BASE - G_L_TOPO;
    float alvo = listaYDe(focoLin, focoCol) - G_L_HEAD - 1.0f * G_L_ROW;
    // +G_L_FADE: the last channel ABOVE the base fade, and not under it
    // (see guia_desenhar).
    float maxY = listaAltura() + G_L_FADE - areaH;
    if (maxY < 0.0f) maxY = 0.0f;
    if (alvo > maxY) alvo = maxY;
    if (alvo < 0.0f) alvo = 0.0f;
    rolL = anim_mola2(&velL, rolL, alvo, dt, NV_MOLA_SCROLL);
  }
  if (painel) {
    float areaH = NV_TELA_H - 80.0f - G_PA_LISTA_Y;
    float alvo = paItemY(paFoco) - areaH * 0.4f;
    float maxY = (painelN() > 0 ? paItemY(painelN() - 1) + (nRec > 0 ? G_PA_ROW_REC : G_PA_ROW) : 0.0f) - areaH;
    if (maxY < 0.0f) maxY = 0.0f;
    if (alvo > maxY) alvo = maxY;
    if (alvo < 0.0f) alvo = 0.0f;
    paRol = anim_mola2(&paVelRol, paRol, alvo, dt, NV_MOLA_SCROLL);
  }

  epgPasso();
  // The catalog may have arrived AFTER opening (discovery still assembling the
  // rows): try again until a channel source appears.
  //
  // THE RETRY CANNOT DEPEND ON `nFontes`, and that was the lock.
  // descobrirFontes() reads only the home's published ROWS, and FrostView's
  // channel catalog does not become a row — what finds it is the manifest
  // probe, which only runs INSIDE the load thread (iniciarCarga itself says
  // so: "sem portaria por nFontes"). So, with the first load having happened
  // before the account's addons arrived, it stayed like this forever:
  //   [guia] 0 canais em 0 categorias
  // and the screen saying "the guide needs a channel addon", with FrostView
  // installed and answering 200. MEASURED on the LG: reopening the guide did
  // not fix it, because nothing here called the load again.
  //
  // Now the attempt is by TIME while there is no channel: every 10 s with the
  // guide on screen. It is two manifest GETs per attempt, and only while the
  // screen is open and empty — which is exactly the situation where the person
  // is looking at a guide with nothing and waiting.
  if (!nCanais && estado != G_BAIXANDO &&
      (!ultTentativa || agora - ultTentativa > G_RETENTAR_MS)) {
    ultTentativa = agora ? agora : 1;
    descobrirFontes();
    iniciarCarga();
  }

  // Timeout of skip-category mode and of the held direction. The firmware does
  // not guarantee KEYUP, so silence is what counts.
  if (dirSeg && agora - dirTick > G_REP_MS) dirSeg = 0;
  // The firmware does not guarantee KEYUP: G_REP_MS of silence on the arrow
  // that opened the panel by holding counts as release.
  if (catAberto == 1 && !dirSeg) catConfirmar();
  catAnim = anim_mola(catAnim, catAberto ? 1.0f : 0.0f, dt, 12.0f);
  if (catAberto || catAnim > 0.01f) {
    float areaH = G_CAT_BASE - G_CAT_TOPO;
    float alvo = (float)catFoco * G_CAT_ROW - (areaH - G_CAT_ROW) * 0.5f;
    float maxY = (float)nLinhas() * G_CAT_ROW - areaH;
    if (maxY < 0.0f) maxY = 0.0f;
    if (alvo > maxY) alvo = maxY;
    if (alvo < 0.0f) alvo = 0.0f;
    if (catAnim < 0.02f) { catRol = alvo; catVelRol = 0.0f; }
    else catRol = anim_mola2(&catVelRol, catRol, alvo, dt, NV_MOLA2_SCROLL);
  }

  // OK segurado = favorito.
  if (okDesde && !okLongo && agora - okDesde >= NV_HOLD_MS) {
    GCanal *c = linhaItem(focoLin, focoCol);
    if (c) favAlternar(c);
    okLongo = 1;
  }

  // Vertical scroll of the cards: with the hero on top there is height left for
  // ONE whole row and the next one's header, so the focused row anchors at the
  // top of the area. The channel's full info card is already in the hero; what
  // the row below needs to say is only "there is more".
  { float alvo = (float)focoLin * G_PASSO_Y;
    float maxY = (float)(nLinhas() - 1) * G_PASSO_Y;
    if (maxY < 0.0f) maxY = 0.0f;
    if (alvo > maxY) alvo = maxY;
    if (alvo < 0.0f) alvo = 0.0f;
    rolY = anim_mola2(&velY, rolY, alvo, dt, NV_MOLA_SCROLL); }
  // Rolagem horizontal da fileira em foco.
  { int l = focoLin;
    float passo = G_CARD_W + G_GAP_X;
    float alvo = (float)focoCol * passo - G_AREA_W * 0.5f + G_CARD_W * 0.5f;
    if (alvo < 0.0f) alvo = 0.0f;
    rolX[l] = anim_mola(rolX[l], alvo, dt, 14.0f); }
}

// --- desenho ---------------------------------------------------------------------
static void fmtHora(time_t t, char *dst, size_t n) {
  struct tm lt; localtime_r(&t, &lt);
  strftime(dst, n, "%H:%M", &lt);
}

// The channel card: logo + name on top, "now" with a progress bar and the
// next one below. Without a real grid the channel shows as "AO VIVO" (LIVE) —
// the truth, instead of an invented program.
// THE CHANNEL CARD HAS TWO COLORS, AND ONLY TWO — owner's decision (16/09),
// looking at the HBO Max capture: "remove the border when it is not selected"
// and "change the channel logo's background, leave just white and black, and
// the selected one will also be one or the other".
//
//   unfocused: card ALMOST BLACK, logo and text WHITE
//   focused:   card WHITE,        logo and text ALMOST BLACK
//
// WHAT WAS REMOVED, and why. There was a 92x92 TILE behind the logo, painted
// in a color derived from the logo itself (edge average or luminance). It was
// the "border" of the complaint: around HBO's black mark a light square was
// left that belonged to nothing. The derived color also gave each card a
// different background — the opposite of "just white and black". There is no
// tile anymore: the logo is drawn straight onto the card, in both states.
//
// THE TRAP OF DRAWING THE LOGO. GFX_TEXTO preserves the texture's RGB;
// GFX_MARCA takes the shape from the ALPHA and paints with the color passed
// (see gfx.h). Only MARCA gives a one-color logo — but if the file has no
// cutout (own opaque background), the alpha is full and MARCA would draw a
// flat BLOCK in place of the mark. tex_cor_fundo already knows how to tell the
// two cases apart: it returns 1 when the edge is opaque. A cut-out logo goes
// through MARCA and ends up one color; a logo with its own background still
// goes through TEXTO, with the background that already comes in the file —
// tinting it would erase the mark, which is worse than a black square on a
// black card (which, on HBO, is precisely the right result).
#define G_LOGO_CLARO 0.965f
#define G_LOGO_ESC   0.08f

// Channel initials for the placeholder tile: the first letter of the first
// two words ("Telecine Action" -> "TA", "GNT" -> "GN"), whole in UTF-8. A word
// that starts with a digit also counts ("Canal 24h" -> "C2").
static void iniciaisDe(const char *nome, char *dst, size_t tam) {
  size_t n = 0;
  int palavras = 0, noInicio = 1;
  const unsigned char *p = (const unsigned char *)(nome ? nome : "");
  dst[0] = 0;
  for (; *p && palavras < 2; p++) {
    if (*p == ' ' || *p == '-' || *p == '.' || *p == '|') { noInicio = 1; continue; }
    if (noInicio) {
      int k = (*p < 0x80) ? 1 : (*p >= 0xF0) ? 4 : (*p >= 0xE0) ? 3 : 2, j;
      if (n + (size_t)k >= tam) break;
      if (*p < 0x80) dst[n++] = (char)((*p >= 'a' && *p <= 'z') ? *p - 32 : *p);
      else for (j = 0; j < k && p[j]; j++) dst[n++] = (char)p[j];
      p += k - 1;
      palavras++;
      noInicio = 0;
    }
  }
  // A one-word name gets the second letter, so the tile does not end up with a
  // lone character ("GNT" -> "GN").
  if (palavras == 1 && nome) {
    const unsigned char *q = (const unsigned char *)nome;
    while (*q == ' ') q++;
    if (q[0] && q[0] < 0x80 && q[1] && q[1] < 0x80 && q[1] != ' ' && n + 1 < tam)
      dst[n++] = (char)((q[1] >= 'a' && q[1] <= 'z') ? q[1] - 32 : q[1]);
  }
  dst[n] = 0;
}

// Draws the channel logo CENTERED in the box `cx`, without a tile, fitting in
// maxW x maxH. `tom` is the color of the ONE-TONE logo (light on a dark
// surface, dark on a light surface). A channel logo is almost always wide (3:1,
// 4:1); desenharLogo's square box left it tiny on the grid.
//
// THREE PATHS, and the third is the 25/09/2026 fix:
//   - opaque edge (own background): GFX_ARTE, the file as it came, rounded
//     corners;
//   - transparent edge and ONE TONE (silhouette): GFX_MARCA, the alpha's shape
//     painted in `tom` — the owner's rule of 16/09, white or black logo;
//   - transparent edge and SEVERAL TONES: GFX_TEXTO, the file as it came. It is
//     the TILE logo (light rounded square, the dark mark inside, a transparent
//     margin around), the format of most IPTV logo packs. By the alpha's shape
//     it became a flat CREAM SQUARE — the "white logos" in the owner's photo
//     on the C9. The log said ok=1 for those downloads: the image arrived,
//     what erased it was the drawing.
//
// WITHOUT TEXTURE (downloading, or the logo server failed: the C9 log shows
// "corpo curto" (short body) from 24horas.cc and imgur, and "sem corpo" (no
// body) from watchplay) the place is a discreet DARK tile with the channel's
// initials. Never a light block.
static void logoNaCaixa(const GCanal *c, GfxRect cx, float maxW, float maxH,
                        float tom, float a) {
  GLuint t = 0;
  float ap = 0.0f, w, h, fr, fg, fb;
  const char *logo = c ? c->logo : NULL;
  if (logo && logo[0]) {
    t = tex_obter_larg(logo, cx.w);
    ap = tex_aspecto(logo);
  }
  if (!t || ap <= 0.0f) {
    char ini[16];
    float lado = maxH < maxW ? maxH : maxW;
    GfxRect az = { cx.x + (cx.w - lado) * 0.5f, cx.y + (cx.h - lado) * 0.5f, lado, lado };
    int claro = tom < 0.5f;   // superficie clara (cartao em foco): azulejo claro
    TxtLinha l;
    iniciaisDe(c ? c->nome : "", ini, sizeof ini);
    if (claro) gfx_cor(az, 0.22f, 0.0f, 0.0f, 0.0f, 0.10f * a);
    else       gfx_cor(az, 0.22f, 1.0f, 1.0f, 1.0f, 0.075f * a);
    if (ini[0]) {
      l = claro ? txt_linha_corta(lado >= 80.0f ? TXT_HEADLINE : TXT_PG_ROTULO, ini, 70, 72, 80, 255, lado - 8.0f)
                : txt_linha_corta(lado >= 80.0f ? TXT_HEADLINE : TXT_PG_ROTULO, ini, 150, 153, 162, 255, lado - 8.0f);
      txt_desenhar_alpha(l, az.x + (az.w - (float)l.w) * 0.5f, az.y + (az.h - (float)l.h) * 0.5f, a);
    }
    return;
  }
  w = maxW; h = w / ap;
  if (h > maxH) { h = maxH; w = h * ap; }
  { GfxRect lr = { cx.x + (cx.w - w) * 0.5f, cx.y + (cx.h - h) * 0.5f, w, h };
    gfx_tex_aspect_atual = 0.0f;
    // THE LOGO WITH ITS OWN BACKGROUND IS A SQUARE, and a square inside a rounded
    // card shows — that is what the owner saw on HBO Max. GFX_ARTE is
    // GFX_TEXTO with the corner mask: same RGB, same alpha, just clipped.
    // The radius is the card's (NV_RAIO_CARD is a fraction of the rectangle's
    // HEIGHT, not pixels), so the logo's corner follows the card's corner.
    if (tex_cor_fundo(logo, &fr, &fg, &fb) == 1)
      gfx_rect(lr, t, GFX_ARTE, 0, 0, 0, NV_RAIO_CARD, 1, 1, 1, a);
    else if (tex_logo_tom_unico(logo) == 1)
      gfx_rect(lr, t, GFX_MARCA, 0, 0, 0, 0.0f, tom, tom, tom, a);
    else
      gfx_rect(lr, t, GFX_TEXTO, 0, 0, 0, 0.0f, 1, 1, 1, a);
  }
}

static void desenharLogo(const GCanal *c, GfxRect cx, float lado, float tom,
                         float a) {
  logoNaCaixa(c, cx, lado, lado, tom, a);
}

static void desenharCard(GCanal *c, float x, float y, float foco, float a,
                         time_t agoraT) {
  GfxRect r = { x, y, G_CARD_W, G_CARD_H };
  float lum = anim_mistura(0.075f, 0.16f, foco);
  EpgProg ag, px;
  int epg = epgDo(c);
  int temAgora = epg >= 0 && epg_agora(epg, agoraT, &ag);
  int temProx  = epg >= 0 && epg_proximo(epg, agoraT, 0, &px);

  // FOCUS = THE CARD FILLED WITH THE LOGO'S BACKGROUND COLOR, no ring. Owner's
  // request (16/09), looking at the guide capture: "when selected it should
  // take the color of the channel logo's background" — and, in the next
  // round, "the card's background is not the same color as the logo's
  // background". So it is THE SAME COLOR, not a similar one: a logo with its
  // own background (Disney+'s gray square) gives the card that gray; a
  // cut-out logo has no background, and the card gets the color of the TILE the
  // logo is always drawn on — the tile disappears into the card. While the logo
  // has not loaded, the highlight color, like every button in the app since
  // the same decision (see NV_COR_FOCO in layout.h).
  //
  // The text follows: dark on a light background, light on a dark background,
  // decided by luminance and switched mid-spring (text already rasterized does
  // not change color).
  // Focus switches the card from BLACK to WHITE, and nothing else — no ring, no
  // color derived from the logo. `escuro` says the text and the logo must turn
  // dark, and the switch is a STEP in the middle of the spring: text already
  // rasterized does not change color, and a color per frame would re-rasterize
  // the line every frame (the long note is in ctxmenu.c).
  int escuro = foco > 0.5f;
  gfx_cor(r, 0.08f, lum, lum, lum + 0.01f, a);
  if (foco > 0.01f) gfx_cor(r, 0.08f, G_LOGO_CLARO, G_LOGO_CLARO,
                            G_LOGO_CLARO + 0.004f, foco * a);

  // Logo straight on the card, WITHOUT A TILE in either state: it was the tile
  // that drew the "border" around the mark.
  { GfxRect cx = { x + 14.0f, y + 14.0f, 92.0f, 92.0f };
    desenharLogo(c, cx, 80.0f, escuro ? G_LOGO_ESC : G_LOGO_CLARO, a); }

  // Name next to the logo, favorite marked with the star the font already has.
  { float tx = x + 120.0f, tw = r.w - 120.0f - 14.0f;
    if (escuro) txt_bloco(TXT_PAINEL_ITEM, c->nome, 20, 21, 25, tx, y + 16.0f, tw, 30.0f, a, 2);
    else        txt_bloco(TXT_PAINEL_ITEM, c->nome, 240, 241, 245, tx, y + 16.0f, tw, 30.0f, a, 2);
    if (c->fav) {
      TxtLinha s = txt_linha(TXT_CAPTION, "\xe2\x98\x85", 255, 214, 90, 255);
      txt_desenhar_alpha(s, x + r.w - s.w - 14.0f, y + 14.0f, a);
    } }

  // AGORA.
  { float ly = y + 118.0f;
    if (temAgora) {
      char h1[8], h2[8], faixa[40];
      fmtHora(ag.ini, h1, sizeof h1); fmtHora(ag.fim, h2, sizeof h2);
      snprintf(faixa, sizeof faixa, "%s %s\xe2\x80\x93%s", i18n("AGORA"), h1, h2);
      { TxtLinha l = escuro ? txt_linha_corta(TXT_MINI, faixa, 30, 50, 90, 255, r.w - 28.0f)
                            : txt_linha_corta(TXT_MINI, faixa, 148, 200, 255, 255, r.w - 28.0f);
        txt_desenhar_alpha(l, x + 14.0f, ly, a); ly += l.h + 2.0f; }
      { int ct = escuro ? 20 : 236;
        TxtLinha l = txt_linha_corta(TXT_CAPTION, ag.titulo, ct, ct + 1, ct + 6, 255,
                                   r.w - 28.0f);
        txt_desenhar_alpha(l, x + 14.0f, ly, a); }
      // Program bar: how much has already passed within its window.
      { float f = (ag.fim > ag.ini)
                  ? anim_clamp((float)(agoraT - ag.ini) / (float)(ag.fim - ag.ini), 0.0f, 1.0f)
                  : 0.0f;
        GfxRect tr = { x + 14.0f, y + G_CARD_H - 52.0f, r.w - 28.0f, 4.0f };
        GfxRect an = { tr.x, tr.y, tr.w * f, tr.h };
        if (escuro) { gfx_cor(tr, 0.5f, 0, 0, 0, 0.18f * a);
                      gfx_cor(an, 0.5f, 0.06f, 0.08f, 0.14f, a); }
        else        { gfx_cor(tr, 0.5f, 1, 1, 1, 0.18f * a);
                      gfx_cor(an, 0.5f, 0.36f, 0.64f, 1.0f, a); } }
    } else {
      TxtLinha l = escuro ? txt_linha(TXT_MINI, i18n("AO VIVO"), 150, 30, 30, 255)
                          : txt_linha(TXT_MINI, i18n("AO VIVO"), 255, 120, 120, 255);
      txt_desenhar_alpha(l, x + 14.0f, ly, a);
      ly += l.h + 2.0f;
      { int ct = escuro ? 20 : 236;
        TxtLinha t = txt_linha_corta(TXT_CAPTION, c->nome, ct, ct + 1, ct + 6, 255,
                                   r.w - 28.0f);
        txt_desenhar_alpha(t, x + 14.0f, ly, a); }
      { GfxRect tr = { x + 14.0f, y + G_CARD_H - 52.0f, r.w - 28.0f, 4.0f };
        if (escuro) gfx_cor(tr, 0.5f, 0, 0, 0, 0.14f * a);
        else        gfx_cor(tr, 0.5f, 1, 1, 1, 0.10f * a); }
    } }

  // UP NEXT, on a single line.
  { char linha[300];
    if (temProx) {
      char h1[8]; fmtHora(px.ini, h1, sizeof h1);
      snprintf(linha, sizeof linha, "%s %s  \xc2\xb7  %s",
               i18n("A seguir"), h1, px.titulo);
    } else {
      // -2 = channel without a real grid (the "24h" ones): it is not "loading", it is "has none".
      snprintf(linha, sizeof linha, "%s",
               epg == -2 ? i18n("Sem grade de programação")
               : epg >= 0 ? i18n("Sem próximos programas")
                          : i18n("Carregando programação…"));
    }
    { int ct = escuro ? 60 : 160;
      TxtLinha l = txt_linha_corta(TXT_MINI, linha, ct, ct + 2, ct + 10, 255,
                                 r.w - 28.0f);
      txt_desenhar_alpha(l, x + 14.0f, y + G_CARD_H - 36.0f, a); } }
}

// --- "now" hero ---------------------------------------------------------------
// LIVE badge: red pill, white text. Returns the width, so the meta line can
// continue beside it.
static float seloAoVivo(float x, float y, float a) {
  TxtLinha t = txt_linha(TXT_PG_ROTULO, i18n("AO VIVO"), 255, 255, 255, 255);
  GfxRect r = { x, y, (float)t.w + 26.0f, 32.0f };
  gfx_cor(r, 0.5f, 0.84f, 0.15f, 0.19f, a);
  txt_desenhar_alpha(t, r.x + 13.0f, r.y + (r.h - (float)t.h) * 0.5f, a);
  return r.w;
}

// Discreet label (category): translucent glass, secondary text. The category
// used to be loose BLUE text under the name, and competed with the title.
static float etiqueta(const char *s, float x, float y, float maxW, float a) {
  TxtLinha t;
  GfxRect r;
  if (!s || !s[0]) return 0.0f;
  t = txt_linha_corta(TXT_DET_META2, s, 196, 198, 206, 255, maxW - 24.0f);
  r = (GfxRect){ x, y, (float)t.w + 24.0f, 34.0f };
  gfx_cor(r, 0.5f, 1.0f, 1.0f, 1.0f, 0.085f * a);
  txt_desenhar_alpha(t, r.x + 12.0f, r.y + (r.h - (float)t.h) * 0.5f, a);
  return r.w;
}

// THE CHANNEL ADDON'S DESCRIPTION TEMPLATE, measured on the C9 (25/09/2026),
// in two forms:
//   "Categoria: HBO Qualidades: 4K, FHD, HD, SD 8 fonte(s)"
//   "Categoria: Canais 24 Horas 1 fonte(s)"
// The category is already a label in the hero and goes out; the qualities
// become badges; "8 fonte(s)" becomes "8 fontes". What comes before
// "Categoria:" or after "fonte(s)" stays in `resto`. With none of the three
// markers it is not the template: returns 0 and the text goes raw, like any description.
typedef struct { char q[6][8]; int nq; int fontes; char resto[600]; } GDesc;
static void aparar(char *s) {
  size_t n = strlen(s), i = 0;
  while (n && (s[n - 1] == ' ' || s[n - 1] == '\n')) s[--n] = 0;
  while (s[i] == ' ' || s[i] == '\n') i++;
  if (i) memmove(s, s + i, n - i + 1);
}
// "N fonte(s)": returns the start of the number and puts the end of the label in *depois.
static const char *acharFontes(const char *d, int *n, const char **depois) {
  const char *f = d;
  while ((f = strstr(f, " fonte")) != NULL) {
    const char *i = f;
    while (i > d && i[-1] >= '0' && i[-1] <= '9') i--;
    if (i < f && (i == d || i[-1] == ' ')) {
      const char *p = f + 6;
      if (!strncmp(p, "(s)", 3)) p += 3; else if (*p == 's') p++;
      *n = atoi(i); *depois = p;
      return i;
    }
    f += 6;
  }
  return NULL;
}
static int descMolde(const char *d, GDesc *o) {
  const char *qu = strstr(d, "Qualidades:"), *ca = strstr(d, "Categoria:");
  const char *fo, *fimFo = NULL, *ini, *p, *fim = NULL;
  int nf = 0;
  size_t pre;
  memset(o, 0, sizeof *o);
  fo = acharFontes(d, &nf, &fimFo);
  if (!qu && !ca && !fo) return 0;
  ini = d + strlen(d);
  if (ca && ca < ini) ini = ca;
  if (qu && qu < ini) ini = qu;
  if (fo && fo < ini) ini = fo;
  pre = (size_t)(ini - d);
  if (pre >= sizeof o->resto) pre = sizeof o->resto - 1;
  memcpy(o->resto, d, pre); o->resto[pre] = 0;
  if (qu) {
    p = qu + 11;
    for (;;) {
      char tok[16]; int n = 0;
      while (*p == ' ' || *p == ',') p++;
      if (fo && p >= fo) break;
      while (*p && *p != ' ' && *p != ',' && n < 15) tok[n++] = *p++;
      tok[n] = 0;
      if (!n) break;
      if (n < 8 && o->nq < 6) snprintf(o->q[o->nq++], sizeof o->q[0], "%s", tok);
    }
  }
  if (fo) { o->fontes = nf; fim = fimFo; }
  aparar(o->resto);
  if (fim && *fim) {
    char suf[600];
    size_t k = strlen(o->resto);
    snprintf(suf, sizeof suf, "%s", fim);
    aparar(suf);
    if (suf[0]) snprintf(o->resto + k, sizeof o->resto - k, "%s%s", k ? " " : "", suf);
  }
  return 1;
}

// THE HERO: the focused channel's info card on the left and the 16:9 preview on the right.
//
// `tFoco` is the instant the focus points to: now, or the start of the window
// when the person advanced the grid with RIGHT — the hero shows the program
// that the focused cell shows, and not always the on-air one.
//
// WITHOUT A GRID (most channels: ~60% of FrostView does not match the XMLTV)
// the big title is the channel itself and the meta line says "Sem grade de
// programacao" (no program schedule). A clean state, instead of the pile of
// empty bars from before.
static void desenharHero(float a, time_t agoraT, time_t tFoco) {
  GCanal *c = linhaItem(focoLin, focoCol);
  GfxRect pv = { G_PREVIEW_X, G_PREVIEW_Y, G_PREVIEW_W, G_PREVIEW_H };
  float raio = G_PREVIEW_RAIO / G_PREVIEW_H;
  float ha = a * heroA;
  float x = G_INFO_X, w = G_INFO_W, y = G_HERO_Y;
  float proxY = G_HERO_Y + G_PREVIEW_H - 34.0f;
  float ar, ag, ab;
  int epg, tem = 0, noAr = 0;
  EpgProg p;
  if (!c) return;
  ajustes_acento(&ar, &ag, &ab);
  epg = epgDo(c);
  tem = epg >= 0 && epg_agora(epg, tFoco, &p);
  noAr = tem && p.ini <= agoraT && agoraT < p.fim;

  // PREVIEW. The video plane lives BEHIND the GL surface; the hole is what lets
  // it show (same mechanism as the player, see gfx_furo), with the corners of
  // the hero's radius. Full screen only: in the overlay the player is already
  // behind, and the video pipeline is a single one.
  //
  // The hole only opens when the pipeline has a frame (video_pronto); before
  // that the plane is empty and punching early showed a BLACK rectangle. Until
  // then the video's place is a surface with the logo: the hero never changes shape.
  // While the player's window MOVES (shrinking from full screen), the hole is
  // the step's, drawn at the end of guia_desenhar — here only the surface remains.
  //
  // THE PREVIEW MAY BE OF ANOTHER CHANNEL than the focused one: with the on-air
  // channel adopted (previewPreso) it keeps playing while the person navigates.
  // The badge says which, and the placeholder logo is its.
  { GCanal *pc = previewId[0] ? canalPorId(previewId) : NULL;
    int sessao = aberta && !overlay && player_mini_no_guia_ativo();
    int anda = player_janela_animando(NULL, NULL, NULL, NULL);
    if (!pc) pc = c;
  if (sessao && !anda && video_pronto() && !player_carregando()) {
    gfx_furo_raio(pv, raio);
    // 1.5 px hairline: the video reads as part of the interface, not as a hole.
    gfx_rect(pv, 0, GFX_ANEL, 0, 1.5f / pv.h, 0, raio, 1, 1, 1, 0.16f * a);
    // Badge over the video: opaque GL over the hole shows above the plane.
    { float sw = seloAoVivo(pv.x + 20.0f, pv.y + pv.h - 52.0f, a);
      if (pc != c) {
        TxtLinha t = txt_linha_corta(TXT_PG_ROTULO, pc->nome, 245, 246, 250, 255, pv.w - sw - 80.0f);
        GfxRect r = { pv.x + 20.0f + sw + 8.0f, pv.y + pv.h - 52.0f, (float)t.w + 24.0f, 32.0f };
        gfx_cor(r, 0.5f, 0.02f, 0.02f, 0.03f, 0.72f * a);
        txt_desenhar_alpha(t, r.x + 12.0f, r.y + (r.h - (float)t.h) * 0.5f, a);
      } }
  } else if (anda) {
    // shrinking: nothing here, the step's hole comes over everything
  } else {
    gfx_cor(pv, raio, 0.078f, 0.080f, 0.088f, a);
    // A single light, very faint, in the highlight color: it takes away the empty-box look.
    gfx_luz_canto(pv, raio, pv.w * 0.82f, -pv.h * 0.2f, pv.w * 0.85f,
                  ar, ag, ab, 0.10f * a);
    { GfxRect cx = { pv.x + (pv.w - 320.0f) * 0.5f, pv.y + (pv.h - 170.0f) * 0.5f - 12.0f,
                     320.0f, 170.0f };
      logoNaCaixa(pc, cx, 300.0f, 150.0f, G_LOGO_CLARO, pc == c ? ha : a); }
    // "Carregando" (loading) only while something is on the way: with no session
    // or request, saying "loading" would be lying forever.
    if ((sessao && player_carregando()) || (aberta && !overlay && pedPreview)) {
      TxtLinha t = txt_linha(TXT_DET_META2, i18n("carregando canal…"), 160, 163, 172, 255);
      txt_desenhar_alpha(t, pv.x + (pv.w - (float)t.w) * 0.5f, pv.y + pv.h - 60.0f, a);
    }
  } }

  // CHANNEL LINE: logo, number, name and the category as a label. The number
  // is the position in the guide's order — the same one CH+/- walks (guia_zap).
  { GfxRect lx = { x, y, 112.0f, 64.0f };
    char num[16], cat[96];
    float tx = x + 132.0f, tw = w - 132.0f, ey;
    TxtLinha n;
    snprintf(num, sizeof num, "%d", (int)(c - canais) + 1);
    snprintf(cat, sizeof cat, "%s", c->cat >= 0 ? i18n(cats[c->cat]) : "");
    logoNaCaixa(c, lx, 112.0f, 60.0f, G_LOGO_CLARO, ha);
    n = txt_linha(TXT_DET_META2, num, 150, 153, 162, 255);
    if (tem) {
      TxtLinha t = txt_linha_corta(TXT_CW_TITULO, c->nome, 236, 237, 242, 255,
                                   tw - (float)n.w - 16.0f);
      txt_desenhar_alpha(n, tx, y + 2.0f + (float)(t.h - n.h) * 0.5f, ha);
      txt_desenhar_alpha(t, tx + (float)n.w + 14.0f, y, ha);
      ey = y + 34.0f;
    } else {
      // Without a program, the channel name becomes the big title right below; here
      // only the number and the category remain, centered on the logo's height.
      ey = y + 15.0f;
      txt_desenhar_alpha(n, tx, ey + (34.0f - (float)n.h) * 0.5f, ha);
      tx += (float)n.w + 16.0f;
    }
    tx += etiqueta(cat, tx, ey, 320.0f, ha);
    if (c->fav) {
      TxtLinha s = txt_linha(TXT_DET_META2, "\xe2\x98\x85", 255, 214, 90, 255);
      txt_desenhar_alpha(s, tx + 12.0f, ey + (34.0f - (float)s.h) * 0.5f, ha);
    } }
  y += 64.0f + 30.0f;

  // TITLE: the program, or the channel when there is no program. 56 px on up to
  // two lines — the step above the channel name (28) is 2x, and the step below,
  // down to the meta line (25), is 2.2x: the card reads in three levels at a glance.
  y += txt_bloco(TXT_TITULO2, tem ? p.titulo : c->nome, 246, 247, 250,
                 x, y - 4.0f, w, 66.0f, ha, 2) + 10.0f;

  // META: badge + time range + time remaining, and the progress bar.
  { char meta[160], h1[8], h2[8];
    float mx = x;
    meta[0] = 0;
    if (tem) {
      fmtHora(p.ini, h1, sizeof h1); fmtHora(p.fim, h2, sizeof h2);
      if (noAr) {
        int falta = (int)((p.fim - agoraT + 59) / 60);
        char resto[64];
        snprintf(resto, sizeof resto, i18n("%d min restantes"), falta);
        snprintf(meta, sizeof meta, "%s \xe2\x80\x93 %s  \xc2\xb7  %s", h1, h2, resto);
      } else {
        int em = (int)((p.ini - agoraT + 59) / 60);
        char quando[64];
        snprintf(quando, sizeof quando, i18n("Começa em %d min"), em > 0 ? em : 0);
        snprintf(meta, sizeof meta, "%s \xe2\x80\x93 %s  \xc2\xb7  %s", h1, h2, quando);
      }
    } else if (epg == -1) {
      snprintf(meta, sizeof meta, "%s", i18n("Carregando programação…"));
    } else if (epg == -2) {
      snprintf(meta, sizeof meta, "%s", i18n("Sem grade de programação"));
    }
    if (noAr || !tem) mx += seloAoVivo(x, y, ha) + 16.0f;
    if (meta[0]) {
      TxtLinha t = txt_linha_corta(TXT_DET_META, meta, 196, 198, 206, 255, x + w - mx);
      txt_desenhar_alpha(t, mx, y + (32.0f - (float)t.h) * 0.5f, ha);
    }
    y += 32.0f + 18.0f;
    // FUTURE PROGRAM: the line says what OK does here — remind, not watch — and
    // whether the reminder is already set.
    if (tem && !noAr && p.ini > agoraT) {
      int marcado = lembrete_achar(c->id, p.ini, p.titulo) >= 0;
      TxtLinha t = txt_linha(TXT_DET_META, marcado ? i18n("Lembrete marcado  ·  OK cancela")
                                                   : i18n("OK avisa quando começar"),
                             marcado ? 236 : 196, marcado ? 237 : 198, marcado ? 242 : 206, 255);
      gfx_icone((GfxRect){ x, y + 2.0f, 26.0f, 26.0f }, "sino",
                marcado ? ar : 0.75f, marcado ? ag : 0.76f, marcado ? ab : 0.80f, ha);
      txt_desenhar_alpha(t, x + 38.0f, y + (30.0f - (float)t.h) * 0.5f, ha);
      y += 30.0f + 18.0f;
    }
    if (noAr) {
      float f = (p.fim > p.ini)
                ? anim_clamp((float)(agoraT - p.ini) / (float)(p.fim - p.ini), 0.0f, 1.0f)
                : 0.0f;
      GfxRect tr = { x, y, 440.0f, 4.0f };
      GfxRect an = { tr.x, tr.y, tr.w * f, tr.h };
      gfx_cor(tr, 0.5f, 1, 1, 1, 0.14f * a);
      gfx_cor(an, 0.5f, ar, ag, ab, a);
      y += 4.0f + 22.0f;
    } }

  // The channel's DESCRIPTION (this guide's XMLTV carries no program synopsis).
  // The addon's template ("Categoria: X Qualidades: 4K, FHD 8 fonte(s)")
  // becomes quality badges and the source count; what is left over, or text
  // outside the template, goes as it came — at most three lines, and only the
  // ones that fit before the "A seguir" (Up next) line.
  // "Canal: <channel name>" (another addon, seen on the C9 on 25/09) says
  // nothing the channel line does not already say.
  { char eco[200];
    snprintf(eco, sizeof eco, "Canal: %s", c->nome);
  if (c->desc[0] && strcmp(c->desc, eco)) {
    GDesc d;
    int molde = descMolde(c->desc, &d);
    const char *txt = molde ? d.resto : c->desc;
    if (molde && (d.nq > 0 || d.fontes > 0)) {
      float bx = x;
      int k;
      for (k = 0; k < d.nq; k++) {
        TxtLinha t = txt_linha(TXT_PG_ROTULO, d.q[k], 222, 224, 230, 255);
        GfxRect r = { bx, y, (float)t.w + 20.0f, 30.0f };
        gfx_cor(r, 0.2f, 1, 1, 1, 0.06f * ha);
        gfx_rect(r, 0, GFX_ANEL, 0, 1.5f / r.h, 0, 0.2f, 1, 1, 1, 0.32f * ha);
        txt_desenhar_alpha(t, r.x + 10.0f, r.y + (r.h - (float)t.h) * 0.5f, ha);
        bx += r.w + 8.0f;
      }
      if (d.fontes > 0) {
        char f[48];
        TxtLinha t;
        if (d.fontes == 1) snprintf(f, sizeof f, "%s", i18n("1 fonte"));
        else snprintf(f, sizeof f, i18n("%d fontes"), d.fontes);
        t = txt_linha(TXT_DET_META2, f, 150, 153, 162, 255);
        txt_desenhar_alpha(t, bx + (d.nq ? 8.0f : 0.0f), y + (30.0f - (float)t.h) * 0.5f, ha);
      }
      y += 30.0f + 20.0f;
    }
    if (txt[0]) {
      int linhas = (int)((proxY - 22.0f - y) / 34.0f);
      if (linhas > 3) linhas = 3;
      if (linhas > 0)
        txt_bloco(TXT_DET_SIN, txt, 172, 175, 184, x, y, w, 34.0f, ha * 0.95f, linhas);
    }
  } }

  // UP NEXT, anchored at the base of the hero (aligned with the preview's base).
  { EpgProg q;
    if (epg >= 0 && epg_proximo(epg, tFoco, 0, &q)) {
      char hh[8];
      TxtLinha l = txt_linha(TXT_PG_ROTULO, i18n("A SEGUIR"), 140, 143, 152, 255);
      TxtLinha hr, tt;
      float lx = x;
      fmtHora(q.ini, hh, sizeof hh);
      gfx_cor((GfxRect){ x, proxY - 18.0f, w, 1.0f }, 0.0f, 1, 1, 1, 0.08f * a);
      txt_desenhar_alpha(l, lx, proxY + (30.0f - (float)l.h) * 0.5f, ha);
      lx += (float)l.w + 20.0f;
      hr = txt_linha(TXT_BODY, hh, 180, 183, 192, 255);
      txt_desenhar_alpha(hr, lx, proxY + (30.0f - (float)hr.h) * 0.5f, ha);
      lx += (float)hr.w + 14.0f;
      tt = txt_linha_corta(TXT_BODY, q.titulo, 230, 231, 236, 255, x + w - lx);
      txt_desenhar_alpha(tt, lx, proxY + (30.0f - (float)tt.h) * 0.5f, ha);
    } else {
      // WITHOUT "UP NEXT", the hero's base says what OK does: the main action
      // written where the eye already is, instead of only on the help bar.
      TxtLinha k = txt_linha(TXT_PG_ROTULO, i18n("OK"), 24, 25, 30, 255);
      TxtLinha l = txt_linha(TXT_BODY, i18n("Assistir"), 222, 224, 230, 255);
      GfxRect kc = { x, proxY, (float)k.w + 24.0f, 30.0f };
      gfx_cor(kc, 0.25f, 0.88f, 0.885f, 0.90f, ha);
      txt_desenhar_alpha(k, kc.x + 12.0f, kc.y + (kc.h - (float)k.h) * 0.5f, ha);
      txt_desenhar_alpha(l, kc.x + kc.w + 14.0f, proxY + (30.0f - (float)l.h) * 0.5f, ha);
    } }
}

// THE CATEGORIES PANEL: an opaque 440 px drawer on the left, with a veil
// darkening the rest. Before it was a TRANSPARENT list drawn over the hero and
// the cards (owner's photo, 25/09/2026: "PULANDO CATEGORIAS" (SKIPPING
// CATEGORIES) read through the program title) — illegible.
//
// Each row: section name on the left (cut with "…", there are sections like
// "Canais Series 24h") and the count aligned right. The CURRENT section has the
// bar in the highlight color; the FOCUSED row is filled with the highlight
// color with dark text, the same language as the side menu's pills. The list
// scrolls keeping the focus in the middle. It slides in from the left with the
// spring (ease-out).
//
// OWNER'S SECOND PHOTO (25/09, afternoon), three defects and what changed:
//   - row CUT IN THE MIDDLE OF THE LETTER at the top ("Canais Esportes" under
//     the title) and at the bottom ("Canais Series 24h"): the clip was the
//     list's hard edge. Now each row fades by its own TOP (at the top) and its
//     own BASE (at the bottom) on reaching the edge, over G_CAT_FADE px, and
//     reaches alpha 0 before touching the clip — no visible row is cut. It only
//     fades on the side where there is more list: at the start and at the end
//     the list fills the whole area (catRol = 0 / maxY) and the first and last
//     rows stay full.
//   - an ORANGE ARC in the top-right corner: it was this drawer, not the
//     immersive one behind — the corner light in the highlight color, at 10%,
//     with the center in the corner and reach of 0.8 of the width. The circle's
//     boundary fell INSIDE the panel and, without dither, the first 1/255 step
//     (18->19) drew the outline. Now the light comes from the top-left, wide
//     (reach larger than the panel: the boundary stays outside it) and at 6%;
//     with gfx.c's dither the ramp comes out smooth.
//   - the corner was 28/p.w, in the wrong unit: the SDF measures in fraction
//     of the HEIGHT, so a 63 px corner came out, inside the screen, and the
//     background showed through the corner. Now the corners are off-screen
//     (straight edge) and the 1.2 px hairline at 6% from the news card marks the edge.
#define G_CAT_FADE 60.0f
static void desenharPainelCategorias(float a) {
  float e = catAnim, ar, ag, ab;
  float x0 = -G_CAT_W * 0.18f * (1.0f - e);   // desliza ~80 px enquanto aparece
  float ea = e * a;
  float areaH = G_CAT_BASE - G_CAT_TOPO, maxY, acima, abaixo;
  int nl = nLinhas(), i, tf = ajustes_tinta_foco();
  if (e < 0.01f || nl < 1) return;
  ajustes_acento(&ar, &ag, &ab);
  maxY = (float)nl * G_CAT_ROW - areaH;
  if (maxY < 0.0f) maxY = 0.0f;
  // How much list there is outside the area, above and below (0..1 of a row):
  // it is what turns on the fade of each edge.
  acima  = catRol / G_CAT_ROW;          acima  = acima  < 0 ? 0 : (acima  > 1 ? 1 : acima);
  abaixo = (maxY - catRol) / G_CAT_ROW; abaixo = abaixo < 0 ? 0 : (abaixo > 1 ? 1 : abaixo);
  gfx_cor((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, 0.0f, 0, 0, 0, 0.62f * ea);
  // The panel extends 40 px past the top and bottom edges: the corners are off
  // screen and what is seen is a straight edge top to bottom. With the rounded
  // corner INSIDE the screen, the background showed through the corner.
  { GfxRect p = { x0 - 40.0f, -40.0f, G_CAT_W + 40.0f, NV_TELA_H + 80.0f };
    gfx_cor(p, 28.0f / p.h, 0.070f, 0.072f, 0.080f, ea);
    gfx_luz_canto(p, 28.0f / p.h, p.w * 0.30f, -p.w * 0.25f, p.w * 1.45f, ar, ag, ab, 0.06f * ea);
    gfx_rect(p, 0, GFX_ANEL, 0, 1.2f / p.h, 0, 28.0f / p.h, 1, 1, 1, 0.06f * ea); }
  // Title, rows and footer on the SAME text column (x0 + 56): before, the title
  // and the footer sat at 48 and the rows' text at 56, and the block's left
  // edge did not line up.
  { TxtLinha t = txt_linha(TXT_HEADLINE, i18n("Categorias"), 242, 243, 247, 255);
    txt_desenhar_alpha(t, x0 + 56.0f, 60.0f, ea); }

  // The clip sits G_CAT_FADE/2 beyond the area: it is only a safety net, because
  // the row that would reach it is already at alpha 0.
  gfx_recorte(0.0f, G_CAT_TOPO - G_CAT_FADE * 0.5f, G_CAT_W,
              areaH + G_CAT_FADE);
  for (i = 0; i < nl; i++) {
    float y = G_CAT_TOPO + (float)i * G_CAT_ROW - catRol;
    int foc = i == catFoco, atual = i == focoLin;
    GfxRect r = { x0 + 32.0f, y, G_CAT_W - 56.0f, G_CAT_ROW - 8.0f };
    float ft, fb, la;
    char n[16];
    TxtLinha tn, tc;
    // Top of the row against the top edge; base of the row against the bottom one.
    ft = anim_suave((r.y - (G_CAT_TOPO - G_CAT_FADE * 0.5f)) / G_CAT_FADE);
    fb = anim_suave(((G_CAT_BASE + G_CAT_FADE * 0.5f) - (r.y + r.h)) / G_CAT_FADE);
    la = (1.0f - (1.0f - ft) * acima) * (1.0f - (1.0f - fb) * abaixo) * ea;
    if (la < 0.01f) continue;
    snprintf(n, sizeof n, "%d", linhaN(i));
    if (foc) gfx_cor(r, 12.0f / r.h, ar, ag, ab, la);
    else if (atual) gfx_cor(r, 12.0f / r.h, 1, 1, 1, 0.06f * la);
    // The current section's bar: 4x22 with a 2 px radius. With radius 0.5 (of the
    // height) on a 4 px rectangle the SDF came out as an oval grain stuck to the row's edge.
    if (atual && !foc)
      gfx_cor((GfxRect){ r.x + 10.0f, r.y + (r.h - 22.0f) * 0.5f, 4.0f, 22.0f }, 2.0f / 22.0f,
              ar, ag, ab, la);
    tc = foc ? txt_linha(TXT_DET_META2, n, tf, tf, tf, 255)
             : txt_linha(TXT_DET_META2, n, 140, 143, 152, 255);
    txt_desenhar_alpha(tc, r.x + r.w - 16.0f - (float)tc.w, r.y + (r.h - (float)tc.h) * 0.5f, la);
    { float nw = r.w - 24.0f - 16.0f - (float)tc.w - 16.0f;
      int cn = atual ? 245 : 205;
      tn = foc ? txt_linha_corta(TXT_BODY, linhaNome(i), tf, tf, tf, 255, nw)
               : txt_linha_corta(TXT_BODY, linhaNome(i), cn, cn + 1, cn + 5 > 255 ? 255 : cn + 5, 255, nw);
      txt_desenhar_alpha(tn, r.x + 24.0f, r.y + (r.h - (float)tn.h) * 0.5f, la); }
  }
  gfx_sem_recorte();
  { TxtLinha t = txt_linha_corta(TXT_CAPTION, i18n("OK entra  ·  Voltar fecha"),
                                 128, 130, 138, 255, G_CAT_W - 96.0f);
    txt_desenhar_alpha(t, x0 + 56.0f, NV_TELA_H - 60.0f, ea); }
}

// WHERE CHANNELS COME FROM: the two doors, drawn in code.
//
// IN CODE AND NOT IN A PNG, and the reason is one: a label inside an image
// does not go through i18n. The first version of this was an entire rasterized
// diagram, and in order not to lie in English it had to be MUTE — two
// pictograms and an arrow, saying what neither one was. Drawn here, each card
// has a title and explanation in the person's language, gets the theme's
// highlight color and stays sharp at any interface resolution.
//
// The icons remain files (addon.png, portal.png, menu_guide.png): the shape
// lives in the alpha and the color comes from here, which is gfx_icone's contract.
static void desenharDuasPortas(float x, float y, float a) {
  const float CW = 470.0f, CH = 152.0f, GAP = 24.0f;
  const float AR = 104.0f;                /* strip of the arrow between the columns */
  float ac_r, ac_g, ac_b;
  float x2 = x + CW + AR;
  int i;
  ajustes_acento(&ac_r, &ac_g, &ac_b);

  for (i = 0; i < 2; i++) {
    float cy = y + (float)i * (CH + GAP);
    GfxRect c = { x, cy, CW, CH };
    const char *ic  = i ? "portal" : "addon";
    const char *tit = i ? i18n("Portal IPTV") : i18n("Addon de canais");
    const char *sub = i ? i18n("Cadastrado em Ajustes › Conta")
                        : i18n("Instalado na sua conta");
    /* TWO FIXED COLORS ON THE ORIGINS, and the highlight only on the destination.
       The accent is WHITE by default (see NV_COR_FOCO in layout.h), so painting
       everything with it would give no color at all in the configuration most
       people use. A blue and an amber tell the two doors apart at a glance,
       survive in every theme (none of them is blue or amber) and have plenty of
       contrast over #141414. */
    float ir = i ? 1.00f : 0.51f, ig = i ? 0.78f : 0.71f, ib = i ? 0.44f : 1.00f;
    gfx_cor(c, 0.12f, 1.0f, 1.0f, 1.0f, 0.05f * a);
    /* Disc behind the icon in the same color, very faded: it is what makes the
       icon look settled on the card instead of loose over it. */
    { GfxRect disco = { c.x + 30.0f, c.y + (CH - 72.0f) * 0.5f, 72.0f, 72.0f };
      gfx_cor(disco, 0.5f, ir, ig, ib, 0.14f * a); }
    { GfxRect gi = { c.x + 46.0f, c.y + (CH - 40.0f) * 0.5f, 40.0f, 40.0f };
      gfx_icone(gi, ic, ir, ig, ib, a); }
    /* TXT_HEADLINE and not TXT_TITULO2: "Channel addon" overflowed the 340 usable
       px in the larger title and came out "Channel…". The two lines sit 56 px
       apart — TITULO2 at 52 touched the descender of the "g" on the line
       below. */
    { TxtLinha t = txt_linha_corta(TXT_HEADLINE, tit, 240, 242, 248, 255,
                                   CW - 136.0f);
      txt_desenhar_alpha(t, c.x + 122.0f, c.y + 38.0f, a); }
    { TxtLinha t = txt_linha_corta(TXT_CAPTION, sub, 150, 153, 162, 255,
                                   CW - 136.0f);
      txt_desenhar_alpha(t, c.x + 122.0f, c.y + 94.0f, a * 0.95f); }

    /* THE ARROW IS A WHOLE FILE (fluxo.png), shaft and head together. Building
       the head with diagonal rectangles read as an "x" — gfx_cor does not
       rotate, and a diagonal there becomes a staircase; and joining a gfx_cor
       shaft with an icon head left a step at the joint. */
    { float sy = cy + CH * 0.5f;
      GfxRect f = { x + CW + 16.0f, sy - 12.0f, AR - 32.0f, 24.0f };
      gfx_icone(f, "fluxo", 1.0f, 1.0f, 1.0f, 0.42f * a); }
  }

  /* THE DESTINATION, tall enough to embrace the two origins: it is the figure
     that says "both fill the SAME screen", which is the whole information. */
  { float dh = CH * 2.0f + GAP;
    GfxRect d = { x2, y, CW - 90.0f, dh };
    gfx_cor(d, 0.09f, 1.0f, 1.0f, 1.0f, 0.08f * a);
    { GfxRect disco = { d.x + (d.w - 104.0f) * 0.5f, y + dh * 0.5f - 112.0f,
                        104.0f, 104.0f };
      gfx_cor(disco, 0.5f, ac_r, ac_g, ac_b, 0.12f * a); }
    { GfxRect gi = { d.x + (d.w - 56.0f) * 0.5f, y + dh * 0.5f - 88.0f,
                     56.0f, 56.0f };
      gfx_icone(gi, "menu_guide", ac_r, ac_g, ac_b, a); }
    { TxtLinha t = txt_linha(TXT_HEADLINE, i18n("Guia de TV"), 240, 242, 248, 255);
      txt_desenhar_alpha(t, d.x + (d.w - t.w) * 0.5f, y + dh * 0.5f + 6.0f, a); }
    { TxtLinha t = txt_linha_corta(TXT_CAPTION,
          i18n("As duas enchem a mesma grade"), 150, 153, 162, 255, d.w - 36.0f);
      txt_desenhar_alpha(t, d.x + (d.w - t.w) * 0.5f, y + dh * 0.5f + 56.0f,
                         a * 0.95f); } }
}

// --- header: [Cards | List]  [Addons]  [Preview]  clock -------------
// CHIPS: translucent glass at rest, one step lighter when selected (current
// mode, preview on), and the FOCUS is a ring in the highlight color outside the
// chip — the poster ring's language (NV_ANEL_FOCO), and not the light fill of
// the big pills. Filling a 40 px chip with white at the top of the screen was
// the "fat beige button" in the owner's photo.
//
// Cards | List is ONE segmented control: a single track, with the chosen
// segment highlighted inside it. Addons and Preview are loose chips.
//
// Returns the x where the chips start, so the subtitle does not go past it.
static float desenharTopo(float a) {
  const char *rot[G_TOPO_N];
  float w[G_TOPO_N], xs[G_TOPO_N], x, ar, ag, ab, seg0;
  int i;
  rot[G_TOPO_CATEGORIAS] = i18n("Categorias");
  rot[G_TOPO_CARTOES] = i18n("Cartões");
  rot[G_TOPO_LISTA]   = i18n("Lista");
  rot[G_TOPO_ADDONS]  = i18n("Addons");
  rot[G_TOPO_PREVIEW] = previewLigado ? i18n("Preview: sim") : i18n("Preview: não");
  ajustes_acento(&ar, &ag, &ab);
  for (i = 0; i < G_TOPO_N; i++)
    w[i] = (float)txt_linha(TXT_PG_ROTULO, rot[i], 255, 255, 255, 255).w
           + 2.0f * G_CHIP_PAD
           + (i == G_TOPO_PREVIEW ? 20.0f : i == G_TOPO_CATEGORIAS ? 26.0f : 0.0f);

  // Clock on the right margin, at the height of the chips.
  { time_t tt = time(NULL); struct tm lt; char hora[8];
    TxtLinha t;
    localtime_r(&tt, &lt); strftime(hora, sizeof hora, "%H:%M", &lt);
    t = txt_linha(TXT_CALLOUT, hora, 236, 237, 242, 255);
    x = G_AREA_DIR - (float)t.w;
    txt_desenhar_alpha(t, x, G_TOPO_Y + (G_TOPO_H - (float)t.h) * 0.5f, a);
    x -= 36.0f; }

  // From right to left: Preview, Addons, and the segmented pair.
  for (i = G_TOPO_N - 1; i >= 0; i--) {
    x -= w[i];
    xs[i] = x;
    x -= (i == G_TOPO_LISTA) ? 0.0f : 12.0f;
  }
  seg0 = xs[G_TOPO_CARTOES];
  // Trilho do controle segmentado.
  { GfxRect tr = { seg0, G_TOPO_Y, w[G_TOPO_CARTOES] + w[G_TOPO_LISTA], G_TOPO_H };
    gfx_cor(tr, 0.5f, 1, 1, 1, 0.07f * a); }

  for (i = 0; i < G_TOPO_N; i++) {
    float f = animTopo[i];
    int seg = i == G_TOPO_CARTOES || i == G_TOPO_LISTA;
    int sel = i == G_TOPO_PREVIEW ? previewLigado
            : i == G_TOPO_CATEGORIAS ? catAberto != 0
            : seg ? ((i == G_TOPO_LISTA) == modoLista) : 0;
    GfxRect r = { xs[i], G_TOPO_Y, w[i], G_TOPO_H };
    int ct;
    if (seg) {
      // Segment: only the chosen one has a surface, 3 px inside the track.
      if (sel) gfx_cor((GfxRect){ r.x + 3.0f, r.y + 3.0f, r.w - 6.0f, r.h - 6.0f },
                       0.5f, 1, 1, 1, 0.17f * a);
    } else {
      gfx_cor(r, 0.5f, 1, 1, 1, (sel ? 0.14f : 0.07f) * a);
    }
    if (f > 0.01f) {
      gfx_cor(r, 0.5f, 1, 1, 1, 0.10f * f * a);
      gfx_anel_fora(r, 0.5f, 0.0f, 3.0f, ar, ag, ab, f * a);
    }
    ct = (f > 0.5f || sel) ? 245 : 168;
    { TxtLinha t = txt_linha(TXT_PG_ROTULO, rot[i], ct, ct + 1, ct + 5 > 255 ? 255 : ct + 5, 255);
      float tx = r.x + (r.w - (float)t.w) * 0.5f;
      if (i == G_TOPO_PREVIEW) {
        // State dot: green on, gray off. The text already says it, the dot is what is
        // read at a glance.
        GfxRect d = { r.x + G_CHIP_PAD, r.y + (r.h - 10.0f) * 0.5f, 10.0f, 10.0f };
        if (previewLigado) gfx_cor(d, 0.5f, 0.30f, 0.84f, 0.46f, a);
        else               gfx_cor(d, 0.5f, 0.42f, 0.43f, 0.47f, a);
        tx = d.x + 20.0f;
      } else if (i == G_TOPO_CATEGORIAS) {
        // Three "list" strokes: the chip reads as a menu before the text.
        float c = (float)ct / 255.0f, gx = r.x + G_CHIP_PAD, gy = r.y + (r.h - 14.0f) * 0.5f;
        int k;
        for (k = 0; k < 3; k++)
          gfx_cor((GfxRect){ gx, gy + 6.0f * (float)k, 16.0f, 2.0f }, 0.5f, c, c, c, a);
        tx = gx + 26.0f;
      }
      txt_desenhar_alpha(t, tx, r.y + (r.h - (float)t.h) * 0.5f, a); }
  }
  return xs[G_TOPO_CATEGORIAS];
}

// --- list mode ---------------------------------------------------------------------
// Start of the time window: the whole half hour before now, plus the offset
// requested with RIGHT. A ruler in half hours because that is how the TV grid
// has always been read; the eye already knows where to look.
static time_t janelaIni(time_t agoraT) {
  return (agoraT / 1800) * 1800 + (time_t)janelaDesl * 60;
}

// The instant the focus points to: now, or TEN MINUTES after the start of the
// window when it was advanced. The focused cell is the one of the program
// covering this instant. The ten minutes exist because the exact start of the
// window usually falls on the tail of the previous program (01:32-02:02 in a
// window that opens at 02:00), and the ring hugged a 20 px sliver.
static time_t instanteFoco(time_t agoraT) {
  if (!modoLista || janelaDesl <= 0) return agoraT;
  return janelaIni(agoraT) + 10 * 60;
}

static void desenharReguaEm(float a, time_t ini, float yR);
static void desenharRegua(float a, time_t ini) { desenharReguaEm(a, ini, G_TOPO); }
static void desenharReguaEm(float a, time_t ini, float yR) {
  float ppm = G_L_FAIXA_W / (float)G_L_JANELA_MIN;
  int i, n = G_L_JANELA_MIN / G_L_PASSO_MIN;
  for (i = 0; i < n; i++) {
    char h[8];
    float x = G_L_FAIXA_X + (float)(i * G_L_PASSO_MIN) * ppm;
    TxtLinha t;
    fmtHora(ini + (time_t)i * G_L_PASSO_MIN * 60, h, sizeof h);
    t = txt_linha(TXT_DET_META2, h, 160, 163, 172, 255);
    // Label right next to the tick, as on the reference grids: the tick marks the
    // instant, the label reads together with it.
    txt_desenhar_alpha(t, x + 10.0f, yR + 2.0f, a);
    gfx_cor((GfxRect){ x, yR + 4.0f, 1.0f, 30.0f }, 0.0f, 1, 1, 1, 0.20f * a);
    // Meio da meia hora: tique curto.
    gfx_cor((GfxRect){ x + 15.0f * ppm, yR + 26.0f, 1.0f, 8.0f }, 0.0f,
            1, 1, 1, 0.12f * a);
  }
  gfx_cor((GfxRect){ G_AREA_X, yR + 34.0f, G_AREA_W, 1.0f }, 0.0f,
          1, 1, 1, 0.08f * a);
}

// Grid surfaces: warm grays in steps, from deepest to focused. Only four
// values, and in STEPS — a text color per frame would re-rasterize the line
// every frame (see ctxmenu.c); the surface may vary, the text may not.
#define G_SUP_COL      0.092f   // coluna do canal
#define G_SUP_COL_FOCO 0.165f
#define G_SUP_FUTURO   0.108f
#define G_SUP_NO_AR    0.150f
#define G_SUP_FOCO     0.235f

// A channel's row in list mode, in TWO PASSES: `passo` 0 paints the surfaces,
// 1 paints logo and text. Between the two guia_desenhar darkens the PAST (the
// strip before the "now" line) all at once, over the surfaces and under the
// text — the on-air program's title starts in the past and must stay legible.
//
// With `alvo`, returns the rectangle the focus ring must hug: the cell of the
// program at `tFoco`, or the whole "no grid" strip.
// Cell height: G_L_CEL on the grid, smaller on the mini guide strip.
static float gCel = G_L_CEL;
// The on-air channel gets the highlight-color bar in the column (only on the
// strip, where the focus may be far from it).
static const char *gIdNoAr = "";
static void desenharLinhaLista(GCanal *c, float y, int focada, float a,
                               time_t agoraT, time_t ini, time_t tFoco,
                               int passo, float agoraX, GfxRect *alvo) {
  float h = gCel;
  float raioC = 12.0f / h, raioB = 10.0f / h;
  time_t fimJ = ini + (time_t)G_L_JANELA_MIN * 60;
  float ppm = G_L_FAIXA_W / (float)G_L_JANELA_MIN;
  GfxRect col = { G_AREA_X, y, G_L_COL, h };
  int epg = epgDo(c);

  if (passo == 0) {
    float l = focada ? G_SUP_COL_FOCO : G_SUP_COL;
    gfx_cor(col, raioC, l, l, l, a);   // NEUTRAL gray: no color cast
    if (gIdNoAr[0] && !strcmp(c->id, gIdNoAr)) {
      float ar, ag, ab;
      ajustes_acento(&ar, &ag, &ab);
      gfx_cor((GfxRect){ col.x - 14.0f, col.y + (h - 28.0f) * 0.5f, 4.0f, 28.0f }, 0.5f,
              ar, ag, ab, a);
    }
  } else {
    char num[16];
    TxtLinha n;
    int cn = focada ? 196 : 128;
    snprintf(num, sizeof num, "%d", (int)(c - canais) + 1);
    n = txt_linha(TXT_DET_META2, num, cn, cn + 2, cn + 8, 255);
    // Number aligned to the RIGHT at 48 px: 1, 12 and 312 end in the same column,
    // as in the printed grid.
    txt_desenhar_alpha(n, G_AREA_X + 48.0f - (float)n.w, y + (h - (float)n.h) * 0.5f, a);
    { GfxRect cx = { G_AREA_X + 62.0f, y + 10.0f, 92.0f, h - 20.0f };
      logoNaCaixa(c, cx, 84.0f, 42.0f, G_LOGO_CLARO, a); }
    { float nx = G_AREA_X + 168.0f;
      float tw = G_L_COL - 168.0f - 16.0f - (c->fav ? 30.0f : 0.0f);
      int ct = focada ? 250 : 212, cb = ct + 4 > 255 ? 255 : ct + 4;
      // Name on UP TO TWO lines: "Canal Recortado HD" cut to "Canal…" does not say
      // which channel it is. One line when it fits, centered in the cell.
      TxtLinha t = txt_linha(TXT_CW_TITULO, c->nome, ct, ct, cb, 255);
      if ((float)t.w <= tw)
        txt_desenhar_alpha(t, nx, y + (h - (float)t.h) * 0.5f, a);
      else
        txt_bloco(TXT_CW_TITULO, c->nome, ct, ct, cb, nx, y + (h - 60.0f) * 0.5f - 2.0f,
                  tw, 30.0f, a, 2);
      if (c->fav) {
        TxtLinha s = txt_linha(TXT_DET_META2, "\xe2\x98\x85", 255, 214, 90, 255);
        txt_desenhar_alpha(s, G_AREA_X + G_L_COL - 16.0f - (float)s.w,
                           y + (h - (float)s.h) * 0.5f, a);
      } }
  }
  if (alvo) *alvo = col;

  if (epg >= 0) {
    EpgProg ps[16];
    int n = epg_faixa(epg, ini, fimJ, ps, 16), k, desenhou = 0;
    if (n > 16) n = 16;
    for (k = 0; k < n; k++) {
      time_t i0 = ps[k].ini > ini ? ps[k].ini : ini;
      time_t i1 = ps[k].fim < fimJ ? ps[k].fim : fimJ;
      float x1 = G_L_FAIXA_X + (float)(i0 - ini) / 60.0f * ppm;
      float x2 = G_L_FAIXA_X + (float)(i1 - ini) / 60.0f * ppm;
      int atual = ps[k].ini <= agoraT && agoraT < ps[k].fim;
      int foc = focada && ps[k].ini <= tFoco && tFoco < ps[k].fim;
      GfxRect b = { x1 + 3.0f, y, x2 - x1 - 6.0f, h };
      if (b.w < 6.0f) continue;
      desenhou = 1;
      if (foc && alvo) *alvo = b;
      if (passo == 0) {
        float l = foc ? G_SUP_FOCO : atual ? G_SUP_NO_AR : G_SUP_FUTURO;
        if (focada && !foc) l += 0.018f;
        gfx_cor(b, raioB, l, l, l, a);
        continue;
      }
      // Label only where it fits: the house rule is to draw FEWER labels, never a
      // smaller font. Title above 64 px, time above 150.
      if (b.w > 64.0f) {
        int ct = foc ? 255 : atual ? 238 : 204;
        // The title of a program that began before the window starts at its visible
        // edge. Text comes AFTER the past veil, so the on-air program's stays
        // light even when born before the now line.
        float tx = b.x + 14.0f;
        // Reminder BELL at the cell's right corner. A grid that changed the program's
        // time carries the reminder along (see lembrete.h).
        int li = ps[k].ini > agoraT ? lembrete_achar(c->id, ps[k].ini, ps[k].titulo) : -1;
        float sinoW = li >= 0 && b.w > 64.0f ? 30.0f : 0.0f;
        TxtLinha t = txt_linha_corta(TXT_CW_TITULO, ps[k].titulo, ct, ct, ct, 255,
                                     b.x + b.w - 14.0f - tx - sinoW);
        if (li >= 0) {
          float ar2, ag2, ab2;
          const Lembrete *lm = lembrete_item(li);
          if (lm->ini != ps[k].ini || lm->fim != ps[k].fim) lembrete_ajustar(li, ps[k].ini, ps[k].fim);
          ajustes_acento(&ar2, &ag2, &ab2);
          gfx_icone((GfxRect){ b.x + b.w - 34.0f, y + (h < 70.0f ? (h - 22.0f) * 0.5f : 10.0f),
                               22.0f, 22.0f }, "sino", ar2, ag2, ab2, a);
        }
        if (h < 70.0f) {
          // Short cell (strip): only the title, centered, and the bar of how much of
          // the on-air program has passed — the ruler above says the times.
          txt_desenhar_alpha(t, tx, y + (h - (float)t.h) * 0.5f - 2.0f, a);
          if (atual && ps[k].fim > ps[k].ini) {
            float f = anim_clamp((float)(agoraT - ps[k].ini) / (float)(ps[k].fim - ps[k].ini), 0.0f, 1.0f);
            float bw = b.w - 28.0f;
            gfx_cor((GfxRect){ tx, y + h - 9.0f, bw, 3.0f }, 0.5f, 1, 1, 1, 0.16f * a);
            gfx_cor((GfxRect){ tx, y + h - 9.0f, bw * f, 3.0f }, 0.5f, 1, 1, 1, 0.75f * a);
          }
        } else
        txt_desenhar_alpha(t, tx, y + 7.0f, a);
        if (b.w > 120.0f && h >= 70.0f) {
          char h1[8], h2[8], faixa[24];
          int cm = foc ? 200 : 146;
          TxtLinha m;
          fmtHora(ps[k].ini, h1, sizeof h1); fmtHora(ps[k].fim, h2, sizeof h2);
          snprintf(faixa, sizeof faixa, "%s \xe2\x80\x93 %s", h1, h2);
          // A half time ("00:54 –…") informs nothing: whole or nothing.
          m = txt_linha(TXT_DET_META2, faixa, cm, cm + 2, cm + 8, 255);
          if ((float)m.w <= b.x + b.w - 14.0f - tx)
            txt_desenhar_alpha(m, tx, y + 41.0f, a);
        }
      }
    }
    if (desenhou) return;
  }

  // NO GRID (or a grid that does not cover this window): ONE discreet cell on
  // the whole strip, with the phrase starting at the "now" line — and not the
  // row of empty gray bars that looked like a defect.
  { GfxRect b = { G_L_FAIXA_X + 3.0f, y, G_L_FAIXA_W - 6.0f, h };
    if (focada && alvo) *alvo = b;
    if (passo == 0) {
      if (epg == -1) gfx_esqueleto(b, raioB, 0.095f, 0.097f, 0.105f, a);
      else {
        float l = focada ? 0.105f : 0.068f;
        gfx_cor(b, raioB, l, l, l, a);
      }
    } else {
      int ct = focada ? 176 : 118;
      const char *m = epg == -1 ? i18n("Carregando programação…")
                    : epg == -2 ? i18n("Sem grade de programação")
                                : i18n("Sem próximos programas");
      float tx = agoraX > b.x + 20.0f ? agoraX + 18.0f : b.x + 20.0f;
      TxtLinha t = txt_linha_corta(TXT_DET_META, m, ct, ct + 2, ct + 8, 255,
                                   b.x + b.w - 20.0f - tx);
      txt_desenhar_alpha(t, tx, y + (h - (float)t.h) * 0.5f, a);
    } }
}

// --- painel de addons -------------------------------------------------------------
static void desenharPainelAddons(float a) {
  float x = G_PA_X + G_PA_MARG, w = G_PA_W - 2.0f * G_PA_MARG;
  float ar, ag, ab, y0 = G_PA_LISTA_Y;
  int n = paN, i;
  ajustes_acento(&ar, &ag, &ab);

  { GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
    gfx_cor(tela, 0.0f, 0, 0, 0, 0.45f * a); }
  // FLOATING PANEL like Salvos and the side bar (21/09/2026): loose 24 px from
  // the top and the bottom, 28 px corners by the shorter side, translucent,
  // ONE diffuse light in the highlight color from the top-right corner, tied to
  // the corners (GFX_LUZ). The full-screen veil above is already the first layer.
  { GfxRect p = { G_PA_X, 24.0f, G_PA_W, NV_TELA_H - 48.0f };
    gfx_cor(p, 28.0f / G_PA_W, 0.055f, 0.058f, 0.068f, 0.94f * a);
    gfx_luz_canto(p, 28.0f / G_PA_W, G_PA_W * 0.9f, -G_PA_W * 0.1f, G_PA_W * 0.65f, ar, ag, ab, 0.22f * a); }

  { TxtLinha t = txt_linha(TXT_HEADLINE, i18n("Addons de canais"), 240, 242, 248, 255);
    txt_desenhar_alpha(t, x, 64.0f, a); }
  // WHILE THE GUIDE RELOADS BECAUSE OF A KEY HERE, the panel says so in place of
  // the hint. Installing or turning on an addon triggers the background reload
  // (painelAplicar) and without notice the person saw "Instalado" (Installed)
  // and no new channel, for seconds — owner's request on 18/09.
  if (paMexeu && (fioVivo || recarregarPend)) {
    TxtLinha t = txt_linha(TXT_CAPTION, i18n("Atualizando a lista de canais…"), ar * 255, ag * 255, ab * 255, 255);
    txt_desenhar_alpha(t, x, 118.0f, a);
  } else
  txt_bloco(TXT_CAPTION,
            i18n("Ligar ou desligar aqui vale para o app inteiro, não só para o guia."),
            150, 153, 162, x, 118.0f, w, 28.0f, a, 2);

  gfx_recorte(G_PA_X, y0 - 8.0f, G_PA_W, NV_TELA_H - 80.0f - y0 + 8.0f);

  { TxtLinha t = txt_linha(TXT_CAPTION, i18n("NA SUA CONTA"), 148, 200, 255, 255);
    txt_desenhar_alpha(t, x, y0 - paRol, a); }
  if (n == 0) {
    TxtLinha t = txt_linha(TXT_CAPTION, i18n("Nenhum addon de canais nesta conta."), 150, 153, 162, 255);
    txt_desenhar_alpha(t, x, y0 + 36.0f - paRol, a);
  }
  for (i = 0; i < painelN(); i++) {
    float yi = y0 + paItemY(i) - paRol;
    GfxRect row = { x, yi, w, (i < n ? G_PA_ROW : G_PA_ROW_REC) - 8.0f };
    float raio = 12.0f / row.h;
    int f = i == paFoco;
    if (yi + row.h < y0 - 8.0f || yi > NV_TELA_H - 80.0f) continue;
    // Row at rest and focused row: the same ones as addonsui.c. The focused one
    // gets the diffuse glow behind (0.9x the height of margin), the light of
    // the side menu's pills.
    gfx_cor(row, raio, NV_COR_FOCO_R, NV_COR_FOCO_G, NV_COR_FOCO_B, 0.34f * a);
    if (f) { GfxRect luz = { row.x - row.h * 0.9f, row.y - row.h * 0.9f, row.w + row.h * 1.8f, row.h * 2.8f };
             gfx_rect(luz, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f, ar, ag, ab, 0.35f * a); }
    if (f) gfx_cor(row, raio, ar, ag, ab, a);
    if (i < n) {
      int ai = paIdx[i];
      int sc = sabeCanal(addons_base(ai));
      int ligado = addons_ativo(ai);
      const char *sub = sc == 1 ? i18n("Fornece canais")
                      : sc == 0 ? i18n("Sem catálogo de canais")
                      : (fioVivo || recarregarPend) ? i18n("Carregando canais…")
                                : i18n("Ainda não conferido pelo guia");
      GfxRect pill = { x + w - 24.0f - 136.0f, yi + (row.h - 40.0f) * 0.5f, 136.0f, 40.0f };
      float txtW = pill.x - 24.0f - (x + 24.0f);
      { int tf = ajustes_tinta_foco();
        TxtLinha t = f ? txt_linha_corta(TXT_BODY, addons_nome(ai), tf, tf, tf, 255, txtW)
                       : txt_linha_corta(TXT_BODY, addons_nome(ai), 240, 241, 245, 255, txtW);
        txt_desenhar_alpha(t, x + 24.0f, yi + 12.0f, a); }
      { TxtLinha t = f ? txt_linha_corta(TXT_CAPTION, sub, 60, 62, 70, 255, txtW)
                       : txt_linha_corta(TXT_CAPTION, sub, 150, 153, 162, 255, txtW);
        txt_desenhar_alpha(t, x + 24.0f, yi + 48.0f, a); }
      // ON = filled pill; OFF = just the ring. Fill is what the app uses for "it is
      // this one", and the ring is what is left for "it could be" — without
      // inventing a phone-style switch that cannot be read at 3 m.
      if (ligado) {
        if (f) gfx_cor(pill, 0.5f, 0.11f, 0.115f, 0.13f, a);
        else   gfx_cor(pill, 0.5f, 0.86f, 0.865f, 0.88f, a);
        { TxtLinha t = f ? txt_linha(TXT_CAPTION, i18n("Ligado"), 240, 241, 245, 255)
                         : txt_linha(TXT_CAPTION, i18n("Ligado"), 20, 21, 25, 255);
          txt_desenhar_alpha(t, pill.x + (pill.w - t.w) * 0.5f, pill.y + (pill.h - t.h) * 0.5f, a); }
      } else {
        float c = f ? 0.12f : 0.72f;
        gfx_rect(pill, 0, GFX_ANEL, 0, 0.05f, 0, 0.5f, c, c, c + 0.02f, 0.9f * a);
        { TxtLinha t = f ? txt_linha(TXT_CAPTION, i18n("Desligado"), 40, 42, 50, 255)
                         : txt_linha(TXT_CAPTION, i18n("Desligado"), 190, 192, 200, 255);
          txt_desenhar_alpha(t, pill.x + (pill.w - t.w) * 0.5f, pill.y + (pill.h - t.h) * 0.5f, a); }
      }
    } else {
      const GRec *rc = &rec[i - n];
      int inst = recInstalado(rc);
      GfxRect pill = { x + w - 24.0f - 136.0f, yi + (row.h - 40.0f) * 0.5f, 136.0f, 40.0f };
      // The text column ends BEFORE the pill, with room: pill.x - 24.
      float txtW = pill.x - 24.0f - (x + 24.0f);
      // THE FIRST IN THE LIST IS THE HIGHLIGHT — the file's order is the curation,
      // and the owner asked for Fenix TV up there (it was the fastest to answer
      // and the only one that already comes classified, measured on 18/09).
      //
      // The badge goes ON THE NAME'S LINE, right after it, like a label — and
      // not hugging the pill, where it sat on top of the description (owner's
      // photo on 19/09: "Spotlight" crossing "channels,…").
      int destaque = (i - n == 0);
      TxtLinha selo = txt_linha(TXT_CAPTION2, i18n("Destaque"), 20, 21, 25, 255);
      float seloW = destaque ? selo.w + 20.0f : 0.0f;
      { float nomeW = txtW - (destaque ? seloW + 12.0f : 0.0f);
        TxtLinha t = f ? txt_linha_corta(TXT_BODY, rc->nome, ajustes_tinta_foco(), ajustes_tinta_foco(), ajustes_tinta_foco(), 255, nomeW)
                       : txt_linha_corta(TXT_BODY, rc->nome, 240, 241, 245, 255, nomeW);
        txt_desenhar_alpha(t, x + 24.0f, yi + 12.0f, a);
        if (destaque) {
          GfxRect d = { x + 24.0f + t.w + 12.0f, yi + 12.0f + (t.h - 26.0f) * 0.5f, seloW, 26.0f };
          if (f) gfx_cor(d, 0.5f, 0.11f, 0.115f, 0.13f, a);
          else   gfx_cor(d, 0.5f, ar, ag, ab, a);
          { TxtLinha t2 = f ? txt_linha(TXT_CAPTION2, i18n("Destaque"), 240, 241, 245, 255) : selo;
            txt_desenhar_alpha(t2, d.x + 10.0f, d.y + (d.h - t2.h) * 0.5f, a); }
        } }
      if (paErro == i) {
        const char *m = paErroCheio ? i18n("Não coube: a conta já tem o máximo de addons")
                                    : i18n("Não foi possível instalar");
        TxtLinha t = txt_linha_corta(TXT_CAPTION, m, 237, 77, 77, 255, txtW);
        txt_desenhar_alpha(t, x + 24.0f, yi + 48.0f, a);
      } else if (rc->desc[0]) {
        // In English it uses the fourth column if it exists; otherwise the Portuguese
        // one, which is better than an empty line.
        const char *desc = (ajustes_idioma_ingles() && rc->descEn[0]) ? rc->descEn : rc->desc;
        if (f) txt_bloco(TXT_CAPTION, desc, 60, 62, 70,     x + 24.0f, yi + 46.0f, txtW, 27.0f, a, 2);
        else   txt_bloco(TXT_CAPTION, desc, 150, 153, 162,  x + 24.0f, yi + 46.0f, txtW, 27.0f, a, 2);
      }
      if (inst) {
        TxtLinha t = f ? txt_linha(TXT_CAPTION, i18n("Instalado"), ajustes_tinta_foco2(), ajustes_tinta_foco2(), ajustes_tinta_foco2(), 255)
                       : txt_linha(TXT_CAPTION, i18n("Instalado"), 150, 153, 162, 255);
        txt_desenhar_alpha(t, pill.x + pill.w - t.w, pill.y + (pill.h - t.h) * 0.5f, a);
      } else {
        float c = f ? ajustes_tinta_foco() / 255.0f : 0.72f;
        gfx_rect(pill, 0, GFX_ANEL, 0, 0.05f, 0, 0.5f, c, c, c + 0.02f, 0.9f * a);
        { TxtLinha t = f ? txt_linha(TXT_CAPTION, i18n("Instalar"), ajustes_tinta_foco(), ajustes_tinta_foco(), ajustes_tinta_foco(), 255)
                         : txt_linha(TXT_CAPTION, i18n("Instalar"), 240, 241, 245, 255);
          txt_desenhar_alpha(t, pill.x + (pill.w - t.w) * 0.5f, pill.y + (pill.h - t.h) * 0.5f, a); }
      }
    }
  }
  if (nRec > 0) {
    float yr = y0 + 36.0f + (float)n * G_PA_ROW + 28.0f - paRol;
    TxtLinha t = txt_linha(TXT_CAPTION, i18n("SUGESTÕES DE QUEM PUBLICA O APP"), 148, 200, 255, 255);
    txt_desenhar_alpha(t, x, yr, a);
    // The premise, on screen and not just in the comment: whoever reads
    // "suggestions" has the right to know there is no ranking behind them.
    txt_bloco(TXT_CAPTION,
              i18n("Lista mantida à mão. Não é ranking: não existe medição pública de popularidade de addons Stremio."),
              150, 153, 162, x, yr + 30.0f, w, 28.0f, a, 2);
  }
  gfx_sem_recorte();

  { TxtLinha t = txt_linha_corta(TXT_CAPTION,
        i18n("OK liga, desliga ou instala  ·  Voltar volta ao guia"),
        140, 142, 150, 255, w);
    txt_desenhar_alpha(t, x, NV_TELA_H - 54.0f, a); }
}

// The sliding ring. `alvo` in CONTENT coordinates (y + scroll): the spring
// chases the target with the draw clock's dt, and the scroll is subtracted only
// at paint time — scrolling the grid does not make the ring "run after" the cell.
static void desenharAnelFoco(float a, Uint32 agora, float rol) {
  float dt, ar, ag, ab;
  GfxRect r;
  if (!focoAnelTem) { focoAnelOk = 0; return; }
  dt = focoAnelTick ? (float)(agora - focoAnelTick) / 1000.0f : 0.0f;
  if (dt < 0.0f) dt = 0.0f;
  if (dt > 0.05f) dt = 0.05f;
  focoAnelTick = agora;
  if (!focoAnelOk || fabsf(focoAnelAlvo.y - focoAnel.y) > 3.0f * G_L_ROW) {
    focoAnel = focoAnelAlvo; focoAnelOk = 1;
  } else {
    // 20/s: ~150 ms to 95% — a little slower than the poster ring, which
    // JUMPS; here the slide is what says which cell the focus came from.
    focoAnel.x = anim_mola(focoAnel.x, focoAnelAlvo.x, dt, 20.0f);
    focoAnel.y = anim_mola(focoAnel.y, focoAnelAlvo.y, dt, 20.0f);
    focoAnel.w = anim_mola(focoAnel.w, focoAnelAlvo.w, dt, 20.0f);
    focoAnel.h = anim_mola(focoAnel.h, focoAnelAlvo.h, dt, 20.0f);
  }
  ajustes_acento(&ar, &ag, &ab);
  // Ring OUTSIDE the cell, hugging it: 3 px stroke (3/4 of NV_ANEL_FOCO),
  // concentric with the cell's 10 px corner (raioB).
  r = (GfxRect){ focoAnel.x, focoAnel.y - rol, focoAnel.w, focoAnel.h };
  if (r.h > 0.0f)
    gfx_anel_fora(r, 10.0f / r.h, 0.0f, NV_ANEL_FOCO * 0.75f, ar, ag, ab, a);
}

// --- the mini guide strip ------------------------------------------------------
#define G_B_LINHAS   5
#define G_B_ROW     66.0f
#define G_B_CEL     58.0f

// The neighbor of (l, c) in list order, crossing categories. 0 when there is none.
static int vizinhoLista(int *l, int *c, int dir) {
  if (dir > 0) {
    if (*c + 1 < linhaN(*l)) { (*c)++; return 1; }
    { int k = *l + 1;
      while (k < nLinhas() && linhaN(k) < 1) k++;
      if (k >= nLinhas()) return 0;
      *l = k; *c = 0; return 1; }
  }
  if (*c > 0) { (*c)--; return 1; }
  { int k = *l - 1;
    while (k >= 0 && linhaN(k) < 1) k--;
    if (k < 0) return 0;
    *l = k; *c = linhaN(k) - 1; return 1; }
}

// THE STRIP: the bottom of the screen (~41% of the height) over the video,
// which stays full screen and untouched (no video_janela here). Dark gradient
// from the bottom up, the half-hour ruler and five channels — the focused one
// in the middle whenever possible, two on each side. The on-air channel has
// the bar in the highlight color.
static void desenharBanda(float a, Uint32 agora) {
  time_t agoraT = time(NULL);
  time_t ini = janelaIni(agoraT);
  time_t tFoco = janelaDesl > 0 ? ini + 10 * 60 : agoraT;
  float topo = NV_TELA_H - 36.0f - (float)G_B_LINHAS * G_B_ROW - 42.0f - 44.0f;
  float yR = topo + 44.0f, y0 = yR + 42.0f, fimY = y0 + (float)G_B_LINHAS * G_B_ROW - 8.0f;
  int ll[G_B_LINHAS], cc[G_B_LINHAS], n = 0, k, passo, subiu = 0;
  int agoraVis = agoraT >= ini && agoraT < ini + (time_t)G_L_JANELA_MIN * 60;
  float agoraX = agoraVis ? G_L_FAIXA_X + (float)(agoraT - ini) / 60.0f
                            * (G_L_FAIXA_W / (float)G_L_JANELA_MIN) : 0.0f;
  float ar, ag, ab;
  if (nLinhas() < 1 || !linhaItem(focoLin, focoCol)) return;
  ajustes_acento(&ar, &ag, &ab);

  // Gradient: eight non-overlapping bands, alpha rising on a curve. Half a
  // screen of fill, once only.
  { float y = topo - 160.0f, hh = (NV_TELA_H - y) / 8.0f;
    for (k = 0; k < 8; k++) {
      float t = (float)(k + 1) / 8.0f;
      gfx_cor((GfxRect){ 0.0f, y + hh * (float)k, NV_TELA_W, hh + 1.0f }, 0.0f,
              0.02f, 0.02f, 0.025f, (0.10f + 0.84f * t * t) * a);
    } }

  // Who gets in: goes up to two from the focus and completes going down.
  { int l = focoLin, c = focoCol;
    while (subiu < 2 && vizinhoLista(&l, &c, -1)) subiu++;
    ll[0] = l; cc[0] = c; n = 1;
    while (n < G_B_LINHAS && vizinhoLista(&l, &c, 1)) { ll[n] = l; cc[n] = c; n++; }
    // At the end of the list rows are missing below: goes up more so the strip fills.
    while (n < G_B_LINHAS) {
      int l2 = ll[0], c2 = cc[0];
      if (!vizinhoLista(&l2, &c2, -1)) break;
      memmove(ll + 1, ll, sizeof(int) * (size_t)n); memmove(cc + 1, cc, sizeof(int) * (size_t)n);
      ll[0] = l2; cc[0] = c2; n++;
    } }

  { TxtLinha t = txt_linha(TXT_PG_ROTULO, i18n("Guia de canais"), 200, 202, 210, 255);
    TxtLinha d = txt_linha(TXT_CAPTION,
        i18n("OK troca de canal  ·  Azul: guia completo  ·  Voltar fecha"), 150, 153, 162, 255);
    txt_desenhar_alpha(t, G_AREA_X, topo + 6.0f, a);
    txt_desenhar_alpha(d, G_AREA_DIR - (float)d.w, topo + 6.0f, a); }
  desenharReguaEm(a, ini, yR);

  gCel = G_B_CEL;
  gIdNoAr = player_id_canal();
  focoAnelTem = 0;
  for (passo = 0; passo < 2; passo++) {
    for (k = 0; k < n; k++) {
      int foc = ll[k] == focoLin && cc[k] == focoCol;
      GfxRect alvo;
      float y = y0 + (float)k * G_B_ROW;
      desenharLinhaLista(linhaItem(ll[k], cc[k]), y, foc, a, agoraT, ini, tFoco,
                         passo, agoraX, foc ? &alvo : NULL);
      if (foc && passo == 0) { focoAnelAlvo = alvo; focoAnelTem = 1; }
    }
    if (passo == 0 && agoraVis) {
      if (agoraX > G_L_FAIXA_X)
        gfx_cor((GfxRect){ G_L_FAIXA_X, y0 - 4.0f, agoraX - G_L_FAIXA_X, fimY - y0 + 8.0f },
                0.0f, 0.02f, 0.02f, 0.025f, 0.45f * a);
      gfx_cor((GfxRect){ agoraX - 1.0f, yR + 30.0f, 2.0f, fimY - yR - 26.0f }, 0.0f,
              ar, ag, ab, 0.85f * a);
    }
  }
  gCel = G_L_CEL;
  gIdNoAr = "";
  desenharAnelFoco(a, agora, 0.0f);
  if (agoraVis) {
    char hora[8];
    int tf = ajustes_tinta_foco();
    TxtLinha t;
    GfxRect pl;
    fmtHora(agoraT, hora, sizeof hora);
    t = txt_linha(TXT_PG_ROTULO, hora, tf, tf, tf, 255);
    pl = (GfxRect){ agoraX - ((float)t.w + 20.0f) * 0.5f, yR + 1.0f, (float)t.w + 20.0f, 30.0f };
    gfx_cor(pl, 0.5f, ar, ag, ab, a);
    txt_desenhar_alpha(t, pl.x + 10.0f, pl.y + (pl.h - (float)t.h) * 0.5f, a);
  }
}

void guia_desenhar(Uint32 agora) {
  time_t agoraT = time(NULL);
  time_t tFoco = instanteFoco(agoraT);
  float a = entrada;
  int l, i, temLinhas;
  if (a < 0.01f || !guia_visivel()) return;
  if (overlay) { desenharBanda(a, agora); return; }
  temLinhas = (estado == G_PRONTO || estado == G_BAIXANDO) && nLinhas() > 0;

  // Background: opaque on full screen, almost opaque on the overlay (the video
  // keeps playing behind — the movement is seen at the edges, which is what
  // says "the TV has not stopped").
  { GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
    gfx_cor(tela, 0.0f, NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B,
            overlay ? 0.94f * a : a); }

  // Header on a single line: title and count on the left, chips and clock on
  // the right. It was a 56 px title with the subtitle below — 90 px of height
  // that now belong to the hero.
  { float chipsX = desenharTopo(a);
    char sub[160];
    TxtLinha t = txt_linha(TXT_HEADLINE,
                           overlay ? i18n("Guia de canais") : i18n("Guia TV"),
                           242, 243, 247, 255);
    float sx = G_AREA_X + (float)t.w + 24.0f;
    txt_desenhar_alpha(t, G_AREA_X, G_TOPO_Y + (G_TOPO_H - (float)t.h) * 0.5f, a);
    if (estado == G_BAIXANDO && nCanais > 0)   // cache list on screen, network behind
      snprintf(sub, sizeof sub, i18n("%d canais · %d categorias · atualizando…"), nCanais, nCats);
    else if (estado == G_BAIXANDO)
      snprintf(sub, sizeof sub, "%s", i18n("Carregando canais…"));
    else if (falhas && !nCanais)
      snprintf(sub, sizeof sub, "%s",
               i18n("Os addons de canais não responderam."));
    else if (xtFalha && !nCanais)
      snprintf(sub, sizeof sub, "%s", xtFalha == XT_RECUSOU
               ? i18n("O Xtream recusou o usuário e a senha.")
               : i18n("A lista do Xtream não respondeu."));
    else if (estado == G_FALHOU || (fontesOk && !nFontes))
      snprintf(sub, sizeof sub, "%s",
               i18n("Nenhum canal: sem addon de canais e sem portal IPTV."));
    // The Xtream failure takes the place of the simple count, and only it: the
    // addons' channels stay on screen and work, what is missing is the portal.
    else if (xtFalha == XT_SEM_RESPOSTA)
      snprintf(sub, sizeof sub, i18n("%d canais · %d categorias · a lista do Xtream não respondeu"),
               nCanais, nCats);
    else if (xtFalha == XT_RECUSOU)
      snprintf(sub, sizeof sub, i18n("%d canais · %d categorias · o Xtream recusou o usuário e a senha"),
               nCanais, nCats);
    else
      snprintf(sub, sizeof sub, i18n("%d canais · %d categorias · segure %s para pular seção"),
               nCanais, nCats, "\xe2\x86\x91\xe2\x86\x93");
    { TxtLinha st = txt_linha_corta(TXT_DET_META2, sub, 150, 153, 162, 255,
                                    chipsX - 40.0f - sx);
      txt_desenhar_alpha(st, sx, G_TOPO_Y + (G_TOPO_H - (float)st.h) * 0.5f + 2.0f, a); } }

  if (temLinhas) desenharHero(a, agoraT, tFoco);

  // Channel rows. G_BAIXANDO with published rows is the RELOAD requested by the
  // addons panel: the old list stays on screen until the new one arrives,
  // instead of vanishing for seconds (the subtitle already says "Carregando canais…" (Loading channels…)).
  focoAnelTem = 0;
  if (modoLista && temLinhas) {
    time_t ini = janelaIni(agoraT);
    int agoraVis = agoraT >= ini && agoraT < ini + (time_t)G_L_JANELA_MIN * 60;
    float agoraX = agoraVis ? G_L_FAIXA_X + (float)(agoraT - ini) / 60.0f
                              * (G_L_FAIXA_W / (float)G_L_JANELA_MIN)
                            : 0.0f;
    // Where the grid ENDS on screen: the now line and the veil do not go below
    // the last channel when the list is short.
    float fimY = G_L_TOPO - rolL + listaAltura();
    int maisAbaixo = fimY > G_L_BASE + 1.0f, maisAcima = rolL > 1.0f;
    int passo;
    float ar, ag, ab;
    ajustes_acento(&ar, &ag, &ab);
    if (fimY > G_L_BASE) fimY = G_L_BASE;
    desenharRegua(a, ini);
    gfx_recorte(0.0f, G_L_TOPO - 8.0f, NV_TELA_W, G_L_BASE - G_L_TOPO + 8.0f);
    for (passo = 0; passo < 2; passo++) {
      float y = G_L_TOPO - rolL;
      for (l = 0; l < nLinhas(); l++) {
        int n = linhaN(l);
        float dim = 1.0f;
        float bloco = G_L_HEAD + (float)n * G_L_ROW;
        if (y > G_L_BASE) break;
        if (y + bloco < G_L_TOPO - 8.0f) { y += bloco; continue; }
        // DISCREET category header: 22 px in gray. The category is the list's
        // context, not a title — what rules the screen is the hero.
        if (passo == 1) {
          char cab[140];
          int at = 0;
          TxtLinha t;
          snprintf(cab, sizeof cab, "%s  \xc2\xb7  %d", linhaNome(l), n);
          t = txt_linha_corta(TXT_PG_ROTULO, cab, at ? 255 : 150, at ? 255 : 153,
                              at ? 255 : 162, 255, G_L_COL);
          txt_desenhar_alpha(t, G_AREA_X + 4.0f, y + G_L_HEAD - 12.0f - (float)t.h, a * dim);
        }
        y += G_L_HEAD;
        for (i = 0; i < n; i++, y += G_L_ROW) {
          int foc = l == focoLin && i == focoCol && !focoTopo;
          GfxRect alvo;
          if (y + G_L_ROW < G_L_TOPO - 8.0f || y > G_L_BASE) continue;
          desenharLinhaLista(linhaItem(l, i), y, foc, a * dim, agoraT, ini, tFoco,
                             passo, agoraX, foc ? &alvo : NULL);
          if (foc && passo == 0) {
            focoAnelAlvo = alvo; focoAnelAlvo.y += rolL; focoAnelTem = 1;
          }
        }
      }
      // THE PAST, between the two passes: a veil in the background color from the
      // strip's edge to the now line, over the surfaces and under the text. A
      // single draw for the whole grid. The now line goes along, also under
      // the text: on top, it struck through the on-air program's title right
      // in the middle.
      if (passo == 0 && agoraVis) {
        if (agoraX > G_L_FAIXA_X)
          gfx_cor((GfxRect){ G_L_FAIXA_X, G_L_TOPO - 8.0f, agoraX - G_L_FAIXA_X,
                             fimY - G_L_TOPO + 8.0f }, 0.0f,
                  NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, 0.50f * a);
        gfx_cor((GfxRect){ agoraX - 1.0f, G_L_TOPO - 8.0f, 2.0f, fimY - G_L_TOPO + 8.0f },
                0.0f, ar, ag, ab, 0.85f * a);
      }
    }
    desenharAnelFoco(a, agora, rolL);
    // The grid FADES at the edges instead of being cut with a knife, and only on
    // the side where there are more channels: three bands in the background
    // color, 12 px each. They are three small rectangles per edge, not a screen gradient.
    { int k;
      float fa = (overlay ? 0.94f : 1.0f) * a;
      for (k = 0; k < 3; k++) {
        float al = (0.25f + 0.25f * (float)k) * fa;
        if (maisAbaixo)
          gfx_cor((GfxRect){ 0.0f, G_L_BASE - G_L_FADE + 12.0f * (float)k, NV_TELA_W, 12.0f },
                  0.0f, NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, al);
        if (maisAcima)
          gfx_cor((GfxRect){ 0.0f, G_L_TOPO - 8.0f + G_L_FADE - 12.0f * (float)(k + 1),
                             NV_TELA_W, 12.0f },
                  0.0f, NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, al);
      } }
    gfx_sem_recorte();
    // The head of the "now" line: the time in a pill on the ruler.
    if (agoraVis) {
      char hora[8];
      TxtLinha t;
      GfxRect pl;
      int tf = ajustes_tinta_foco();
      gfx_cor((GfxRect){ agoraX - 1.0f, G_TOPO + 30.0f, 2.0f, G_L_TOPO - 8.0f - G_TOPO - 30.0f },
              0.0f, ar, ag, ab, 0.85f * a);
      fmtHora(agoraT, hora, sizeof hora);
      t = txt_linha(TXT_PG_ROTULO, hora, tf, tf, tf, 255);
      pl = (GfxRect){ agoraX - ((float)t.w + 20.0f) * 0.5f, G_TOPO + 1.0f,
                      (float)t.w + 20.0f, 30.0f };
      gfx_cor(pl, 0.5f, ar, ag, ab, a);
      txt_desenhar_alpha(t, pl.x + 10.0f, pl.y + (pl.h - (float)t.h) * 0.5f, a);
    }

  } else if (temLinhas) {
    gfx_recorte(0.0f, G_TOPO - 8.0f, NV_TELA_W, G_L_BASE - G_TOPO + 8.0f);
    for (l = 0; l < nLinhas(); l++) {
      float y = G_TOPO + (float)l * G_PASSO_Y - rolY;
      int n = linhaN(l);
      float dim = 1.0f;
      if (y > G_L_BASE || y + G_PASSO_Y < G_TOPO - 8.0f) continue;
      { char cab[140];
        snprintf(cab, sizeof cab, "%s  \xc2\xb7  %d", linhaNome(l), n);
        TxtLinha t = txt_linha_corta(TXT_ROW_TITULO, cab,
                                   220, 221, 224, 255,
                                   G_AREA_W);
        txt_desenhar_alpha(t, G_AREA_X, y, a * dim); }
      { float x = G_AREA_X - rolX[l];
        for (i = 0; i < n; i++, x += G_CARD_W + G_GAP_X) {
          if (x + G_CARD_W < 0.0f || x > NV_TELA_W) continue;
          desenharCard(linhaItem(l, i), x, y + G_HEAD_H,
                       l == focoLin && i == focoCol ? 1.0f : 0.0f,
                       a * dim, agoraT);
        } }
    }
    gfx_sem_recorte();

  } else if (estado == G_FALHOU || (fontesOk && !nFontes && estado != G_BAIXANDO)) {
    // TWO SENTENCES, and the difference between them is the difference between
    // accusing the person and telling what happened. `falhas` says someone was
    // tried and did not answer; without it, the empty list really is a missing addon.
    // TWO DOORS, and the message must cite both. It said only "install a
    // channel addon" since the guide exists; with the IPTV portal coming in
    // through the same screen, whoever configured a portal and saw no channel
    // would read a sentence about something else — and whoever has no addon
    // does not even know the second door exists.
    const char *msg = xtFalha == XT_SEM_RESPOSTA
      ? i18n("A lista de canais do Xtream não respondeu agora. O guia tenta de novo a cada 10 segundos enquanto esta tela estiver aberta.")
      : xtFalha == XT_RECUSOU
      ? i18n("O Xtream recusou o usuário e a senha. Confira o cadastro em Ajustes › Conta.")
      : falhas
      ? i18n("Os addons de canais desta conta não responderam agora. O guia tenta de novo a cada 10 segundos enquanto esta tela estiver aberta.")
      : i18n("O guia se enche por dois caminhos: um addon de canais (como o FrostView TV) instalado na conta, ou um portal IPTV cadastrado em Ajustes › Conta.");
    float msgY = 300.0f;
    // THE DRAWING ONLY IN THE "MISSING SOURCE" CASE, and not in "did not answer".
    //
    // It explains WHERE channels come from — a useful answer for someone who has
    // neither of the two doors, and no answer at all for someone with an addon
    // that is down this minute. There the sentence already says everything, and
    // a diagram on top of it would be decoration getting in the way of reading.
    if (!falhas && !xtFalha) {
      // ALIGNED TO THE MARGIN, and not centered: the screen reads as a column,
      // aligned with the header's title.
      desenharDuasPortas(G_AREA_X, 196.0f, a);
      msgY = 560.0f;
    }
    TxtLinha t = txt_linha_corta(TXT_BODY, msg, 200, 202, 210, 255,
                                 NV_TELA_W - 2 * NV_MARGEM_X);
    txt_desenhar_alpha(t, G_AREA_X, msgY, a);
  }

  // (The categories drawer comes after the help bar, over everything.)

  // Help bar — the answer to "explain in the component how to open the
  // overlay": the keys the owner needs to remember are written on screen.
  // In list mode LEFT/RIGHT gained a function (the time window) and the bar
  // must say so. Yellow does not appear here on purpose: the header's
  // segmented control is the path that is seen, and the bar is already long.
  { const char *dica = modoLista
      ? (overlay
         ? i18n("OK troca de canal  ·  segure OK = favorito  ·  \xe2\x86\x90\xe2\x86\x92 adianta a grade  ·  segure \xe2\x86\x91\xe2\x86\x93 pula seção  ·  Voltar ou Azul fecha")
         : i18n("OK assiste  ·  segure OK = favorito  ·  \xe2\x86\x90\xe2\x86\x92 adianta a grade  ·  segure \xe2\x86\x91\xe2\x86\x93 pula seção  ·  Voltar sai"))
      : (overlay
         ? i18n("OK troca de canal  ·  segure OK = favorito  ·  segure \xe2\x86\x91\xe2\x86\x93 pula seção  ·  Voltar ou Azul fecha")
         : i18n("OK assiste  ·  segure OK = favorito  ·  segure \xe2\x86\x91\xe2\x86\x93 pula seção  ·  Voltar sai"));
    TxtLinha t = txt_linha_corta(TXT_CAPTION, dica, 128, 130, 138, 255,
                                 G_AREA_W);
    txt_desenhar_alpha(t, G_AREA_X, NV_TELA_H - 48.0f, a); }

  desenharPainelCategorias(a);
  if (painel) desenharPainelAddons(a);
  // THE ON-AIR CHANNEL SHRINKING to the preview: the hole follows the player
  // window's step over everything, and the video "lands" in the preview.
  { float x, y, w, h;
    if (aberta && player_janela_animando(&x, &y, &w, &h))
      gfx_furo_raio((GfxRect){ x, y, w, h }, G_PREVIEW_RAIO / (h > 1.0f ? h : 1.0f)); }
}
