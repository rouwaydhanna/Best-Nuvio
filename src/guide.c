// TV guide — see guide.h for the general shape.
//
// WHERE WHAT COMES FROM:
//   - channels and categories: the channel addon's catalog (FrostView), read
//     in full on its own thread (the home only loads 12 per row; the guide
//     needs the ~768 to group by `genre`). Standard Stremio pagination:
//     /catalog/<type>/<id>.json then /skip=100,200,...
//   - what is airing: epg.c (XMLTV from epgshare01, 12 h cache).
//   - favorites: guia-fav.txt in the data folder, one id per line. The
//     dedicated file exists because SavedItem.id has 24 bytes and FrostView
//     ids have ~45 — they do not fit in the ordinary "saved" system.
//
//   - display mode: guia-modo.txt in the data folder ("lista" or
//     "cartoes"). A dedicated file for the same reason as the favorites one:
//     it is a preference of THIS guide, and the settings system is not mine to edit.
//   - recommended addons: <art folder>/addons-recomendados.txt, maintained by
//     hand by the owner. See the note in recRead().
//
// TWO DISPLAY MODES, a single focus state:
//   - CARDS: rows by category with horizontal cards (the original).
//   - LIST: traditional guide — one line per channel, name column on the left
//     and a time strip on the right with program blocks in proportion to the
//     duration, a half-hour ruler on top and the "now" line in the highlight
//     color. In both modes the HERO at the top (info card + 16:9 preview)
//     shows the focused channel — see the layout block.
//   focusLin/focusCol are the same in both; toggling preserves the focused channel.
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
// `pendReady` and the draw thread copies to the published vectors. Readers
// never touch the staging — same discipline as epg.c.
#include "guide.h"
#include "source_cache.h"
#include "settings.h"   /* settings_accent: focus ring color */
#include "epg.h"
#include "net.h"
#include "addons.h"
#include "sync.h"        /* sync_dirty_addons: turning on/off goes up to the account */
#include "discovery.h"  /* desc_repeat: a new addon only enters with a new cycle */
#include "stalker.h"
#include "xtream.h"
#include "data.h"
#include "profiles.h"   /* profiles_active: the guide's cache is per profile */
#include "milestone.h"
#include "js.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "anim.h"
#include "layout.h"
#include "lang.h"
#include "video.h"      /* preview of the focused channel in the corner of the guide */
#include "player.h"     /* the preview is a "mini in the guide" session of the player */
#include "reminder.h"   /* lembrete de programa futuro */
#include "guide_reminder.h"
#include "streams.h"    /* Stream: preview url coming from the thread */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <pthread.h>
#include <time.h>

#define G_MAX_CHANNEL  900
#define G_MAX_CAT     48
#define G_MAX_FAV    400
// Each addon may declare SEVERAL channel catalogs in its manifest; 8 was only
// enough for one FrostView.
#define G_MAX_SOURCE   24
#define G_PAGE     100
#define G_QUOTA_MIN   150   // per-catalog quota floor (see threadGuide)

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
#define G_AREA_X   NV_MARGIN_X
#define G_AREA_W   (NV_SCREEN_W - 2.0f * NV_MARGIN_X)
#define G_AREA_DIR (G_AREA_X + G_AREA_W)
#define G_HERO_Y   108.0f
// PREVIEW: 800x450 is 41.7% of the width, exact 16:9. The SAME numbers punch
// through the GL surface (drawHero) and position the video plane (the
// player's "mini in the guide" session receives these numbers through
// guide_preview_rect) — a single place, otherwise the hole and the video
// fall out of step.
#define G_PREVIEW_W 800.0f
#define G_PREVIEW_H 450.0f
#define G_PREVIEW_X (G_AREA_DIR - G_PREVIEW_W)
#define G_PREVIEW_Y G_HERO_Y
#define G_PREVIEW_RADIUS 16.0f          // px; becomes a fraction of the shorter side on use
// Channel info card to the left of the preview, with 48 of breathing room up to it.
#define G_INFO_X   G_AREA_X
#define G_INFO_W   (G_PREVIEW_X - 48.0f - G_INFO_X)
// Top of the grid (ruler in list mode, first row in cards mode).
#define G_TOP     (G_HERO_Y + G_PREVIEW_H + 22.0f)
#define G_CARD_W   330.0f
#define G_CARD_H   226.0f
#define G_GAP_X     20.0f
#define G_HEAD_H    48.0f
#define G_STEP_Y  (G_HEAD_H + G_CARD_H + 36.0f)
// The category column of the "skip section" mode: width of the strip that
// rises on the left while the mode is armed.
#define G_CAT_W    440.0f     // gaveta de categorias
#define G_CAT_ROW   60.0f
#define G_CAT_TOP 150.0f
#define G_CAT_BASE (NV_SCREEN_H - 96.0f)
// Timings of the skip-category mode: holding ~600 ms enters, 2 s idle exits.
// 450 ms is the slack between KEYDOWN repeats from the firmware (it sends a
// held key as several KEYDOWN with repeat=0).
// 1100 and not 600, and G_CAT_STEP_MS: with 600 ms holding "a little" already
// skipped a section, and once in the mode each firmware repeat (~130 ms)
// jumped another — ten sections in a blink. Owner's request on 18/09: slower
// to enter and slower to move.
#define G_HOLD_MS    1100
#define G_CAT_STEP_MS 550
#define G_REP_MS     450

// YELLOW button of the LG remote. ASSUMED (see the file header):
// SDL_webOS.h enumerates RED, GREEN, YELLOW, BLUE in sequence and BLUE is 489.
#define G_SCANCODE_YELLOW 488

// --- LIST MODE layout -----------------------------------------------------
// Hour ruler at G_TOP; the rows start 42 px below it. Channel column of
// 400 px: number (48) + logo in an 84x44 box + name in TXT_CW_TITLE (28 px).
// The rest, 1352 px, is the time strip.
#define G_L_TOP    (G_TOP + 42.0f)
// Row of 80 (72 cell + 8 gap): a 28 title and 23 time on two lines fit with
// room to spare, and FIVE channels remain visible below the hero — the number
// of the reference guides with a large preview.
#define G_L_ROW      80.0f
#define G_L_CEL      72.0f
#define G_L_HEAD     44.0f     // cabecalho de categoria, discreto (22 px)
#define G_L_COL     400.0f
#define G_L_TRACK_X (G_AREA_X + G_L_COL + 8.0f)
#define G_L_TRACK_W (G_AREA_DIR - G_L_TRACK_X)
// 120 min window: at 1352 px that gives 11.3 px per minute — half an hour
// measures 338 px, and a 5 min block (the smallest in a free-to-air grid)
// still has 56.
#define G_L_WINDOW_MIN 120
#define G_L_STEP_MIN   30     // half-hour ruler, like every grid
#define G_L_DESL_MAX   180     // up to 3 h ahead with RIGHT
#define G_L_BASE    (NV_SCREEN_H - 62.0f)   // above the help bar
#define G_L_FADE     36.0f     // fade at the edges of the scrollable area

// --- header: mode chips, addons and preview -----------------------------
// CHIPS and not pills: 40 px tall and 22 px font, against the previous 48/25.
// The owner (21/09): "the buttons are too big next to the rest". The header
// row is secondary navigation; what weighs on screen is the hero.
#define G_TOP_Y     40.0f
#define G_TOP_H     40.0f
#define G_CHIP_PAD   20.0f
// CATEGORIES is the first chip: the VISIBLE door to the categories panel,
// which before only opened by holding the arrow (nobody discovers a gesture they cannot see).
enum { G_TOP_CATEGORIES = 0, G_TOP_CARDS, G_TOP_LIST, G_TOP_ADDONS,
       G_TOP_PREVIEW, G_TOP_N };

// --- painel de addons ---------------------------------------------------------
#define G_PA_W      720.0f
#define G_PA_X      (NV_SCREEN_W - G_PA_W)
#define G_PA_MARG    48.0f
#define G_PA_ROW     92.0f
// A suggestion has a TWO-line description (the one-line one cut every phrase
// at "…", owner's photo on 19/09): the row is taller.
#define G_PA_ROW_REC 118.0f
#define G_MAX_REC    12

typedef struct {
  char id[80];
  char name_str[140];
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
} GChannel;

// Published (only the draw thread reads).
static GChannel channels[G_MAX_CHANNEL];   static int nChannels;
static char   cats[G_MAX_CAT][64];   static int nCats;
static int    catIni[G_MAX_CAT], catN[G_MAX_CAT];
// Staging (only the load thread writes).
static GChannel sChannels[G_MAX_CHANNEL];  static int sNChannels;
static char   sCats[G_MAX_CAT][64];  static int sNCats;

enum { G_STOPPED, G_DOWNLOADING, G_READY, G_FAILED };
static int state = G_STOPPED;
static int threadLive, pendReady;
// Focus requested while the list is still downloading; publish() applies it on arrival.
static char focusPend[80];

// Channel catalogs discovered on the home (type "channel"/"tv").
// `nome` is the catalog's name in the manifest (or the row's title): it
// becomes the category of a channel that carries no genre — see readPage.
typedef struct { char base[600], kind[16], id[96], name_str[96]; } GSource;
static GSource sources[G_MAX_SOURCE]; static int nSources2, sourcesOk;
// The thread's working copy: the rows are only the fast path. Each active
// addon's manifest declares ALL channel catalogs, assembled on the home or
// not — without the probe the guide was limited to what fit in the rows.
static GSource sSources[G_MAX_SOURCE]; static int sNSources;

// --- favoritos --------------------------------------------------------------
static char fav[G_MAX_FAV][80]; static int nFav, favRead;
static int  favOrd[G_MAX_FAV];  static int nFavOrd;   // indices em canais[]

static int favIndex(const char *id) {
  for (int i = 0; i < nFav; i++) if (!strcmp(fav[i], id)) return i;
  return -1;
}

static void favRead2(void) {
  char *t = data_read("guia-fav.txt"), *p, *q;
  if (!t) { favRead = 1; return; }
  p = t;
  while (*p && nFav < G_MAX_FAV) {
    while (*p == '\n' || *p == '\r' || *p == ' ') p++;
    if (!*p) break;
    q = p; while (*q && *q != '\n' && *q != '\r') q++;
    if (q - p < 80) { memcpy(fav[nFav], p, (size_t)(q - p)); fav[nFav][q - p] = 0; nFav++; }
    p = q;
  }
  free(t);
  favRead = 1;
}

static void favWrite(void) {
  // The file is small (one id per line); build it in memory and write it in
  // one go with data_write, which is already atomic.
  char buf[G_MAX_FAV * 82]; size_t n = 0;
  for (int i = 0; i < nFav && n + 82 < sizeof buf; i++)
    n += (size_t)snprintf(buf + n, sizeof buf - n, "%s\n", fav[i]);
  buf[n] = 0;
  data_write("guia-fav.txt", buf);
}

// Marks the `fav` mirror of each channel. Called after publishing the list and
// on every toggle.
static void favApply(void) {
  for (int i = 0; i < nChannels; i++)
    channels[i].fav = favIndex(channels[i].id) >= 0;
}

static void favToggle(GChannel *c) {
  int i = favIndex(c->id);
  if (i >= 0) { memmove(fav[i], fav[i + 1], (size_t)(nFav - i - 1) * 80); nFav--; c->fav = 0; }
  else if (nFav < G_MAX_FAV) { snprintf(fav[nFav++], 80, "%s", c->id); c->fav = 1; }
  favWrite();
  // The "Favoritos" row changes size here — rebuild the windows.
  nFavOrd = 0;
  for (i = 0; i < nChannels && nFavOrd < G_MAX_FAV; i++)
    if (channels[i].fav) favOrd[nFavOrd++] = i;
}

// --- display mode ----------------------------------------------------------
// 1 = list, 0 = cards. Persisted in guia-modo.txt: whoever chose list expects
// to reopen in list, otherwise the choice becomes a gesture to repeat every session.
static int modeList, modeRead;

static void modeRead2(void) {
  char *t = data_read("guia-modo.txt");
  modeRead = 1;
  if (!t) return;
  modeList = !strncmp(t, "lista", 5);
  free(t);
}

static void modeWrite(void) {
  data_write("guia-modo.txt", modeList ? "lista\n" : "cartoes\n");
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
static int previewOn, previewRead;
static void previewRead2(void) {
  char *t = data_read("guia-preview.txt");
  previewRead = 1;
  if (!t) return;
  previewOn = (t[0] == '1');
  free(t);
}
static void previewWrite(void) {
  data_write("guia-preview.txt", previewOn ? "1\n" : "0\n");
}

// --- what each account addon declares ------------------------------------------
// "Does this addon supply channels?" is a question only the manifest answers,
// and this guide's probe already downloads it. Keeping the answer PER BASE is
// what lets the addons panel say "fornece canais" (supplies channels) / "sem
// catalogo de canais" (no channel catalog) instead of listing the account's
// sixteen addons without distinguishing anything. -1 = the manifest did not
// answer (it is not "does not supply": it is "unknown").
typedef struct { char base[600]; int channel; } GKnows;
#define G_MAX_KNOWS 16
static GKnows sKnows[G_MAX_KNOWS]; static int sNKnows;   // do fio
static GKnows knows[G_MAX_KNOWS];  static int nKnows;    // publicado

static int knowsChannel(const char *base) {   // 1, 0, ou -1 = desconhecido
  for (int i = 0; i < nKnows; i++)
    if (!strcmp(knows[i].base, base)) return knows[i].channel;
  return -1;
}

// Does the base belong to an account addon that is TURNED OFF? A base that no
// addon claims (Stalker portal, just-removed addon) counts as on: the panel
// only rules over what it lists.
static int baseOn(const char *base) {
  for (int i = 0; i < addons_n(); i++) {
    const char *b = addons_base(i);
    if (b && b[0] && !strcmp(b, base)) return addons_active(i);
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
// lang_tab.h table is for what the app says about itself; what the addon
// says about itself lives in the curated file, in both languages.
typedef struct { char name_str[64]; char url[600]; char desc[200]; char descEn[200]; } GRec;
static GRec rec[G_MAX_REC]; static int nRec;

// WHERE THE art/ FOLDER IS. This module does not receive dirArt (only main.c
// has it, and it does not publish it). The three candidates are the three REAL
// ways the app gets launched, in the order they appear in main.c and tools/mac.sh:
//   1. <SDL_GetBasePath()>/art — the package installed on the LG (SAM passes
//      JSON in argv[1], and main.c falls back to this same calculation);
//   2. deploy/app/art relative — tools/mac.sh does cd to the repo root and
//      passes that path in argv[1];
//   3. /app/art — the Tizen target's --preload-file.
// A getter in main/app (`const char *app_dir_arte(void)`) would remove this
// guessing; see the delivery report.
static FILE *openInArt(const char *name_str) {
  char cam[700];
  FILE *f = NULL;
  char *base = SDL_GetBasePath();
  if (base) {
    snprintf(cam, sizeof cam, "%sart/%s", base, name_str);
    f = fopen(cam, "r");
    SDL_free(base);
  }
  if (!f) { snprintf(cam, sizeof cam, "deploy/app/art/%s", name_str); f = fopen(cam, "r"); }
  if (!f) { snprintf(cam, sizeof cam, "/app/art/%s", name_str); f = fopen(cam, "r"); }
  return f;
}

// Reread every time the panel opens: the file is small and the owner edits it
// without restarting the app.
static void recRead(void) {
  char line[1000];
  FILE *f = openInArt("addons-recomendados.txt");
  nRec = 0;
  if (!f) return;
  while (nRec < G_MAX_REC && fgets(line, sizeof line, f)) {
    char *a = line, *b, *c, *end_pos;
    end_pos = a + strlen(a);
    while (end_pos > a && (end_pos[-1] == '\n' || end_pos[-1] == '\r')) *--end_pos = 0;
    if (!*a || *a == '#') continue;
    b = strchr(a, '\t'); if (!b) continue; *b++ = 0;
    c = strchr(b, '\t'); if (c) *c++ = 0;
    { char *d = c ? strchr(c, '\t') : NULL; if (d) *d++ = 0;
    if (!*a || !*b) continue;
    snprintf(rec[nRec].name_str,   sizeof rec[nRec].name_str,   "%s", a);
    snprintf(rec[nRec].url,    sizeof rec[nRec].url,    "%s", b);
    snprintf(rec[nRec].desc,   sizeof rec[nRec].desc,   "%s", c ? c : "");
    snprintf(rec[nRec].descEn, sizeof rec[nRec].descEn, "%s", d ? d : ""); }
    nRec++;
  }
  fclose(f);
}

// The same normalization as baseNormalized in addons.c (which is static
// there): no query, no /manifest.json, no trailing slash. It is what makes
// "installed" match addons_base(i) for the URL the owner wrote in the file.
static void baseDaUrl(const char *url, char *dst, size_t size) {
  size_t k; char *q;
  snprintf(dst, size, "%s", url);
  q = strchr(dst, '?'); if (q) *q = 0;
  k = strlen(dst);
  if (k > 14 && !strcmp(dst + k - 14, "/manifest.json")) { k -= 14; dst[k] = 0; }
  while (k && dst[k - 1] == '/') dst[--k] = 0;
}

static int recInstalled(const GRec *r) {
  char base[600];
  baseDaUrl(r->url, base, sizeof base);
  for (int i = 0; i < addons_n(); i++)
    if (!strcmp(addons_base(i), base)) return 1;
  return 0;
}

// --- rows ---------------------------------------------------------------------
// Row 0 = Favorites (when there are any); the rest are the categories with channels.
static int nLines(void) { return nCats + (nFavOrd > 0 ? 1 : 0); }
static int lineEhFav(int l) { return nFavOrd > 0 && l == 0; }
static int lineN(int l) {
  if (l < 0 || l >= nLines()) return 0;
  return lineEhFav(l) ? nFavOrd : catN[l - (nFavOrd > 0 ? 1 : 0)];
}
static const char *lineName(int l) {
  if (lineEhFav(l)) return i18n("Favorites");
  // The sections of categoryByName are table keys; a genre coming from the
  // addon is not, and i18n returns the text as it came.
  return i18n(cats[l - (nFavOrd > 0 ? 1 : 0)]);
}
static GChannel *lineItem(int l, int c) {
  if (c < 0 || c >= lineN(l)) return NULL;
  if (lineEhFav(l)) return &channels[favOrd[c]];
  return &channels[catIni[l - (nFavOrd > 0 ? 1 : 0)] + c];
}
static int lineCatOf(int l) {  // indice em cats[], -1 = favoritos
  return lineEhFav(l) ? -1 : l - (nFavOrd > 0 ? 1 : 0);
}

// --- load ---------------------------------------------------------------------
// Catalog types that channel addons use in the Stremio manifest:
// "channel" (FrostView), "tv" (Stremio's native live TV type) and the rare
// "channels"/"live"/"iptv" of list addons. Any new addon that declares one of
// these catalogs lands straight in the guide — and it is the answer to "if
// another channel addon comes in, it will already end up here".
static int ehChannel(const char *t) {
  static const char *kinds[] = { "channel", "tv", "channels", "live", "iptv" };
  int i;
  if (!t || !t[0]) return 0;
  for (i = 0; i < (int)(sizeof kinds / sizeof kinds[0]); i++)
    if (!strcasecmp(t, kinds[i])) return 1;
  return 0;
}

// Discovers the channel catalogs from the rows that discovery already
// assembled. Called on the draw thread (cat_row is not safe outside it).
static void discoverSources(void) {
  nSources2 = 0;
  for (int i = 0; i < cat_n_rows(); i++) {
    const CatRow *f = cat_row(i);
    int already = 0;
    if (!f || !ehChannel(f->kind) || !f->base[0] || !f->catId[0]) continue;
    for (int j = 0; j < nSources2; j++)
      if (!strcmp(sources[j].base, f->base) && !strcmp(sources[j].id, f->catId)) already = 1;
    if (!already && nSources2 < G_MAX_SOURCE) {
      snprintf(sources[nSources2].base, sizeof sources[nSources2].base, "%s", f->base);
      snprintf(sources[nSources2].kind, sizeof sources[nSources2].kind, "%s", f->kind);
      snprintf(sources[nSources2].id,   sizeof sources[nSources2].id,   "%s", f->catId);
      snprintf(sources[nSources2].name_str, sizeof sources[nSources2].name_str, "%s", f->title_text);
      nSources2++;
    }
  }
  sourcesOk = 1;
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
// The sections are lang_tab.h keys — lineName passes cats[] through i18n().
static int containsNoBox(const char *text, const char *key2) {
  size_t n = strlen(key2);
  for (; *text; text++)
    if (!strncasecmp(text, key2, n)) return 1;
  return 0;
}
static const char *categoryByName(const char *name_str) {
  static const struct { const char *cat; const char *keys[40]; } tab[] = {
    { "Sports", { "espn", "sportv", "sport", "premiere", "combate", "dazn", "ufc",
                    "nba", "nfl", "nhl", "mlb", "tyc", "futebol", "golf", "tennis",
                    "motor", "caz", "ge tv", "bein", "fight", "wwe",
                    "racing", "olymp", "paramount+ esport", "goat", "poker", NULL } },
    { "News", { "news", "cnn", "jovem pan", "bloomberg", "msnbc", "cnbc",
                    "euronews", "newsmax", "noticia", "al jazeera",
                    "weather", "tempo", NULL } },
    { "Kids", { "cartoon", "nick", "disney", "gloob", "boomerang", "kids",
                    "baby", "junior", "tooncast", "cartoonito", "zoomoo",
                    "discovery kids", "pbs kids", NULL } },
    { "Documentaries", { "discovery", "history", "nat geo", "national geo",
                    "animal planet", "curta", "investiga", "science", "smithsonian",
                    "docu", "h2", "planet", "nature", "crime", NULL } },
    { "Movies", { "hbo", "telecine", "cine", "megapix", "tcm", "paramount", "amc",
                  "space", "star channel", "movie", "film", "cinemax", "studio universal",
                  "sony movies", "canal brasil", "syfy", "arte 1", "arte1", NULL } },
    { "TV Shows", { "warner", "sony", "universal", "fx", "axn", "a&e", "ae ", "series",
                  "tnt", "comedy", "fox", "cw", NULL } },
    { "Music", { "mtv", "music", "vh1", "bis", "radio", "hits", "trace",
                  "sertanejo", "pagode", "rock", "jazz", "classic", NULL } },
    { "Lifestyle", { "gnt", "multishow", "viva", "off", "tlc", "lifetime", "food",
                      "hgtv", "e!", "reality", "entertainment", "travel", "cooking",
                      "shopping", "bravo", "oxygen", "hallmark", "we tv", NULL } },
    { "Broadcast", { "globo", "sbt", "record", "band", "redetv", "rede tv", "cultura",
                   "tv brasil", "rede vida", "futura", "gazeta", "cnt", "aparecida",
                   "cancao nova", "rede brasil", "novo tempo",
                   "abc", "nbc", "cbs", "pbs", "ion", "rede genesis", "rit", "boas novas",
                   "tv escola", "rbi", NULL } },
  };
  int i, k;
  if (!name_str || !*name_str) return NULL;
  for (i = 0; i < (int)(sizeof tab / sizeof tab[0]); i++)
    for (k = 0; tab[i].keys[k]; k++)
      if (containsNoBox(name_str, tab[i].keys[k])) return tab[i].cat;
  return NULL;
}

static int sCatOf(const char *name_str) {
  for (int i = 0; i < sNCats; i++) if (!strcmp(sCats[i], name_str)) return i;
  if (sNCats >= G_MAX_CAT) return -1;
  snprintf(sCats[sNCats], 64, "%s", name_str);
  return sNCats++;
}

// First text element of a JSON array ("genre":["X"] -> "X").
static int readStrEl(const char *p, char *dst, int size) {
  int n = 0;
  if (!p || *p != '"') return 0;
  p++;
  while (*p && *p != '"' && n < size - 1) {
    if (*p == '\\' && p[1]) p++;
    dst[n++] = *p++;
  }
  dst[n] = 0;
  return n > 0;
}

static int sChannelById(const char *id) {
  for (int i = 0; i < sNChannels; i++) if (!strcmp(sChannels[i].id, id)) return i;
  return -1;
}

// One catalog page. Returns how many METAS the page brought — not how many got
// in: one source may repeat channels from another, and counting only the new
// ones would end the page one round early, leaving the exclusives behind.
// `teto` is the maximum number of channels THIS catalog may add to sChannels (see
// the loop in threadGuide). Returns how many metas the page brought; `novos`
// receives how many actually got in — the difference is what separates "it
// ended" from "a catalog that ignores skip and repeats the same page".
static int readPage(const GSource *f, int skip, int ceiling, int *new_ones) {
  char url[1200];
  char *body_text;
  const char *p;
  int n = 0;
  if (skip > 0)
    snprintf(url, sizeof url, "%s/catalog/%s/%s/skip=%d.json",
             f->base, f->kind, f->id, skip);
  else
    snprintf(url, sizeof url, "%s/catalog/%s/%s.json", f->base, f->kind, f->id);
  *new_ones = 0;
  body_text = net_download(url, 15);
  if (!body_text) return 0;
  p = js_array(body_text, NULL, "metas");
  while (p && sNChannels < G_MAX_CHANNEL && *new_ones < ceiling) {
    const char *end_pos = js_end(p);
    GChannel c;
    char gen[64] = "";
    memset(&c, 0, sizeof c);
    c.epg = -1; c.cat = -1;
    n++;
    if (js_text(p, end_pos, "id", c.id, sizeof c.id) &&
        js_text(p, end_pos, "name", c.name_str, sizeof c.name_str) &&
        sChannelById(c.id) < 0) {
      char mkind[16] = "";
      // The catalog declares itself as channels, but a meta that calls itself
      // movie/series does not get in — it protects the guide from a badly declared catalog.
      if (js_text(p, end_pos, "type", mkind, sizeof mkind) &&
          mkind[0] && !ehChannel(mkind)) { p = js_next(end_pos); continue; }
      if (!js_text(p, end_pos, "poster", c.logo, sizeof c.logo))
        js_text(p, end_pos, "logo", c.logo, sizeof c.logo);
      js_text(p, end_pos, "description", c.desc, sizeof c.desc);
      { const char *g = js_array(p, end_pos, "genre");
        if (!g) g = js_array(p, end_pos, "genres");
        readStrEl(g, gen, sizeof gen); }
      // NO GENRE: first the channel name (categoryByName), then the name of the
      // catalog it came from ("Meu Futebol"), which is the classification the
      // addon itself gave. Meu Futebol sends 68 channels with no `genres` at all
      // (measured on 18/09/2026) and all fell into "Outros" — which from the
      // couch reads as "the app did not classify". "Outros" stays only for a
      // nameless catalog, which should not exist.
      if (!gen[0]) {
        const char *h = categoryByName(c.name_str);
        if (h) snprintf(gen, sizeof gen, "%s", h);
      }
      c.cat = sCatOf(gen[0] ? gen : f->name_str[0] ? f->name_str : "Other");
      snprintf(c.base, sizeof c.base, "%s", f->base);
      if (c.cat >= 0) { sChannels[sNChannels++] = c; (*new_ones)++; }
    }
    p = js_next(end_pos);
  }
  free(body_text);
  return n;
}

static int sourceAlready(const char *base, const char *id) {   // indice ou -1
  for (int i = 0; i < sNSources; i++)
    if (!strcmp(sSources[i].base, base) && !strcmp(sSources[i].id, id)) return i;
  return -1;
}

// MANIFEST PROBE, on the work thread. The home assembles at most CAT_ROW_MAX
// rows and only after each catalog answers — a channel catalog outside the cut
// (or not yet assembled) left the guide without a source and was exactly the
// "it does not have the data of all channels". The manifest declares
// everything; downloading `base/manifest.json` of each active addon and
// scanning catalogs[] covers the case. It is the same pattern as readManifest
// of discovery, from the same kind of thread.
// How many channel addons were TRIED and did not answer in this round. Zero
// with an empty list really means "no addon declares channels". `s` is the
// thread's, `falhas` is the published copy, like the rest of this screen's state.
static int sFailures, failures;
// XTREAM, SEPARATE FROM THE ADDONS (issue #112). An Xtream list that did not
// answer added up to zero channels silently: with a channel addon alongside,
// the guide filled with its channels and nobody knew the portal had failed — in
// record 1647 (Samsung) the log said "servidor nao respondeu a lista de
// canais" (server did not answer the channel list) and the screen "619 canais"
// (619 channels). XT_OK / XT_NO_REPLY / XT_REFUSED from xtream.h; `s` is
// the thread's, the other is the published copy, like `falhas`.
static int sXtCrash, xtCrash;

static void probeManifests(void) {
  int a;
  sNKnows = 0;
  for (a = 0; a < addons_n() && sNSources < G_MAX_SOURCE; a++) {
    const char *base;
    char url[700];
    char *body_text;
    const char *p, *end_pos;
    int active = addons_active(a), hasChannel = 0;
    GKnows *sb = sNKnows < G_MAX_KNOWS ? &sKnows[sNKnows] : NULL;
    base = addons_base(a);
    if (!base || !base[0]) continue;
    if (sb) { snprintf(sb->base, sizeof sb->base, "%s", base); sb->channel = -1; sNKnows++; }
    // THE MANIFEST WAS ALREADY READ BY DISCOVERY, at startup and in parallel: what
    // it declares about channels is in addons.c. Rereading here was one GET per
    // addon, in series, with a 15 s deadline each — most of the wait for the
    // guide to open on an account with 10-20 addons (most with no channels at all).
    // It only goes to the network when that manifest has not arrived yet.
    { AddCatChannel cc[ADD_CHANNEL_MAX];
      int nc = addons_catalogs_channel(a, cc, ADD_CHANNEL_MAX), k;
      if (nc >= 0) {
        if (sb) sb->channel = nc > 0;
        if (!active) continue;
        for (k = 0; k < nc && sNSources < G_MAX_SOURCE; k++) {
          int already = sourceAlready(base, cc[k].id);
          if (already < 0) {
            already = sNSources++;
            snprintf(sSources[already].base, sizeof sSources[already].base, "%s", base);
            snprintf(sSources[already].kind, sizeof sSources[already].kind, "%s", cc[k].kind);
            snprintf(sSources[already].id,   sizeof sSources[already].id,   "%s", cc[k].id);
            sSources[already].name_str[0] = 0;
          }
          if (cc[k].name_str[0]) snprintf(sSources[already].name_str, sizeof sSources[already].name_str, "%s", cc[k].name_str);
        }
        continue;
      } }
    // A TURNED-OFF ADDON IS READ TOO, it just does not become a source. It costs
    // one GET per turned-off addon (measured: 0 to 3 on a typical account) and
    // it is what lets the panel say whether it is worth turning it back on for the guide.
    snprintf(url, sizeof url, "%s/manifest.json", base);
    body_text = net_download(url, 15);
    if (!active) {
      if (body_text) {
        end_pos = body_text + strlen(body_text);
        p = js_array(body_text, end_pos, "catalogs");
        while (p) {
          const char *f = js_end(p);
          char kind[16] = "";
          js_text(p, f, "type", kind, sizeof kind);
          if (ehChannel(kind)) { hasChannel = 1; break; }
          p = js_next(f);
        }
        if (sb) sb->channel = hasChannel;
        free(body_text);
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
    if (!body_text) { sFailures++; continue; }
    end_pos = body_text + strlen(body_text);
    p = js_array(body_text, end_pos, "catalogs");
    while (p && sNSources < G_MAX_SOURCE) {
      const char *f = js_end(p);
      char kind[16] = "", id[96] = "", name_str[96] = "";
      int already;
      js_text(p, f, "type", kind, sizeof kind);
      js_text(p, f, "id", id, sizeof id);
      js_text(p, f, "name", name_str, sizeof name_str);
      if (ehChannel(kind)) hasChannel = 1;
      if (ehChannel(kind) && id[0]) {
        already = sourceAlready(base, id);
        if (already < 0) {
          already = sNSources++;
          snprintf(sSources[already].base, sizeof sSources[already].base, "%s", base);
          snprintf(sSources[already].kind, sizeof sSources[already].kind, "%s", kind);
          snprintf(sSources[already].id,   sizeof sSources[already].id,   "%s", id);
          sSources[already].name_str[0] = 0;
        }
        // The manifest's name is the clean one; the row title carries a type
        // suffix. When both exist, the manifest's stays.
        if (name_str[0]) snprintf(sSources[already].name_str, sizeof sSources[already].name_str, "%s", name_str);
      }
      p = js_next(f);
    }
    if (sb) sb->channel = hasChannel;
    free(body_text);
  }
}

static void *threadGuide(void *u) {
  int ok = 0;
  (void)u;
  sNChannels = 0; sNCats = 0; sFailures = 0; sXtCrash = XT_OK;
  // The rows' sources (discovered on the draw thread) first — zero extra
  // network. The manifest probe completes with what the home did not assemble.
  // A TURNED-OFF ADDON DOES NOT COME IN THROUGH HERE EITHER. The home rows are
  // only rebuilt by desc_repeat (~20 s), so right after turning off an addon
  // in the panel they still list its catalog — and without this guard the
  // panel's "instant" reload brought back exactly what the person had just removed.
  sNSources = 0;
  for (int i = 0; i < nSources2 && sNSources < G_MAX_SOURCE; i++)
    if (baseOn(sources[i].base)) sSources[sNSources++] = sources[i];
  probeManifests();
  // QUOTA PER CATALOG. Pluto TV returns 1,523 channels in a single page;
  // installed, it filled the 900 places by itself and Meu Futebol (68
  // channels, what the person actually watches) was not even read — "I
  // installed an addon and mine disappeared". MEASURED on the C9 on 18/09. The
  // quota divides the ceiling among the catalogs there are, with a floor so
  // the big catalog does not become a sample when there are many; a small
  // catalog does not use the quota and what is left over goes to the others
  // because the math is over what still fits, catalog by catalog.
  for (int i = 0; i < sNSources; i++) {
    int remaining = sNSources - i;
    int quota = (G_MAX_CHANNEL - sNChannels) / (remaining > 0 ? remaining : 1);
    int reads = 0;
    if (quota < G_QUOTA_MIN) quota = G_QUOTA_MIN;
    for (int skip = 0; sNChannels < G_MAX_CHANNEL && reads < quota; skip += G_PAGE) {
      int new_ones = 0;
      int n = readPage(&sSources[i], skip, quota - reads, &new_ones);
      if (n <= 0) break;
      ok = 1;
      reads += new_ones;
      // A full page that brought nothing new and a catalog that ignores `skip`:
      // ask for the next and receive the same again, forever.
      if (n < G_PAGE || new_ones == 0) break;
    }
  }
  // STALKER PORTAL, when one is configured on this profile. It comes AFTER the
  // addons on purpose: whoever has both expects to see first what they already
  // saw, and the order of categories in the guide is the order of arrival.
  //
  // It does not touch sFailures: an absent portal is not a failure, and a portal
  // that does not answer already announces itself by the absence of its
  // categories. Adding here would make the "no channel catalog" message appear
  // for someone with good addons and a wrong portal.
  if (stalker_configured()) {
    // MALLOC and not `static`: it is ~670 KB that only serves during the load. As
    // a static array it would stay resident forever, even for those who never
    // configured a portal — and this app already competes for memory with the
    // texture cache on a 2016 TV.
    StalkerChannel *st = malloc(sizeof *st * G_MAX_CHANNEL);
    int n = st ? stalker_channels(st, G_MAX_CHANNEL) : 0, i;
    for (i = 0; i < n && sNChannels < G_MAX_CHANNEL; i++) {
      GChannel c;
      if (sChannelById(st[i].id) >= 0) continue;
      memset(&c, 0, sizeof c);
      c.epg = -1;
      snprintf(c.id,   sizeof c.id,   "%s", st[i].id);
      snprintf(c.name_str, sizeof c.name_str, "%s", st[i].name_str);
      snprintf(c.logo, sizeof c.logo, "%s", st[i].logo);
      c.cat = sCatOf(st[i].category[0] ? st[i].category : "Other");
      if (c.cat >= 0) { sChannels[sNChannels++] = c; ok = 1; }
    }
    free(st);
  }
  // XTREAM, through the same door and for the same reasons (see xtream.h). The
  // epg_id the server sends does not come in: the guide's EPG matches by name,
  // and Xtream's id belongs to the provider's own XMLTV, which the app does not download.
  if (xtream_configured()) {
    XtreamChannel *xt = malloc(sizeof *xt * G_MAX_CHANNEL);
    int n = xt ? xtream_channels(xt, G_MAX_CHANNEL) : 0, i;
    if (xt) sXtCrash = xtream_last_crash();
    for (i = 0; i < n && sNChannels < G_MAX_CHANNEL; i++) {
      GChannel c;
      if (sChannelById(xt[i].id) >= 0) continue;
      memset(&c, 0, sizeof c);
      c.epg = -1;
      snprintf(c.id,   sizeof c.id,   "%s", xt[i].id);
      snprintf(c.name_str, sizeof c.name_str, "%s", xt[i].name_str);
      snprintf(c.logo, sizeof c.logo, "%s", xt[i].logo);
      c.cat = sCatOf(xt[i].category[0] ? xt[i].category : "Other");
      if (c.cat >= 0) { sChannels[sNChannels++] = c; ok = 1; }
    }
    free(xt);
  }
  // SOURCE FOUND AND NO PAGE ANSWERED is also "did not answer", and not
  // "does not exist": it is the case of the channel catalog that times out
  // with the manifest having come back 200.
  if (sNSources > 0 && !ok) sFailures++;
  pendReady = 1;
  if (!ok) state = G_FAILED;
  return NULL;
}

// Sorts the channels by category (stable in arrival order) so each row is a
// contiguous window — the same design as CatRow — and rebuilds the
// favorites row. Runs when publishing a load and when turning off an addon in
// the panel (which removes channels from `canais[]` without waiting for the thread).
static void pack(void) {
  int i, w;
  // A channel from a turned-off addon does not stay. It covers the window in
  // which the panel turns off an addon with the thread already running: the
  // load that was on its way was assembled with it on and would arrive whole;
  // the next reload (reloadPend) is what fixes the source list, but the
  // screen does not need to wait for it.
  for (i = 0, w = 0; i < nChannels; i++)
    if (!channels[i].base[0] || baseOn(channels[i].base)) channels[w++] = channels[i];
  nChannels = w;
  // A category left without channels leaves the list — otherwise it becomes a
  // header-only row, with focus falling on it.
  { int map[G_MAX_CAT], k;
    for (i = 0; i < nCats; i++) catN[i] = 0;
    for (i = 0; i < nChannels; i++) if (channels[i].cat >= 0) catN[channels[i].cat]++;
    for (i = 0, k = 0; i < nCats; i++) {
      map[i] = catN[i] ? k : -1;
      if (catN[i]) { if (k != i) memcpy(cats[k], cats[i], sizeof cats[k]); k++; }
    }
    for (i = 0; i < nChannels; i++) if (channels[i].cat >= 0) channels[i].cat = map[channels[i].cat];
    nCats = k; }
  // ALPHABETICAL ORDER OF THE SECTIONS, owner's request (18/09): arrival order
  // changes depending on which addon answered first, and "hold to skip
  // section" without a predictable order is jumping in the dark. Insertion
  // sort: there are up to 48 names, once per load.
  { int a, b, map[G_MAX_CAT];
    for (a = 0; a < nCats; a++) map[a] = a;
    for (a = 1; a < nCats; a++) {
      char tmpN[64]; int tmpM = map[a];
      memcpy(tmpN, cats[a], sizeof tmpN);
      for (b = a - 1; b >= 0 && strcasecmp(cats[b], tmpN) > 0; b--) {
        memcpy(cats[b + 1], cats[b], sizeof cats[b]); map[b + 1] = map[b];
      }
      memcpy(cats[b + 1], tmpN, sizeof tmpN); map[b + 1] = tmpM;
    }
    // mapa[nova] = antiga; the channel needs the inverse.
    { int inv[G_MAX_CAT];
      for (a = 0; a < nCats; a++) inv[map[a]] = a;
      for (i = 0; i < nChannels; i++) if (channels[i].cat >= 0) channels[i].cat = inv[channels[i].cat]; } }
  { GChannel tmp[G_MAX_CHANNEL];
    int pos[G_MAX_CAT];
    for (i = 0; i < nCats; i++) catN[i] = 0;
    for (i = 0; i < nChannels; i++) if (channels[i].cat >= 0) catN[channels[i].cat]++;
    catIni[0] = 0;
    for (i = 1; i < nCats; i++) catIni[i] = catIni[i - 1] + catN[i - 1];
    memcpy(pos, catIni, sizeof pos);
    for (i = 0; i < nChannels; i++)
      if (channels[i].cat >= 0) tmp[pos[channels[i].cat]++] = channels[i];
    memcpy(channels, tmp, sizeof(GChannel) * (size_t)nChannels); }
  favApply();
  nFavOrd = 0;
  for (i = 0; i < nChannels && nFavOrd < G_MAX_FAV; i++)
    if (channels[i].fav) favOrd[nFavOrd++] = i;
}


// --- GUIDE CACHE ON DISK ------------------------------------------------------
//
// WHY: the guide only existed after ONE full round over the network — one GET
// per channel catalog (Pluto answers 1,500 channels in one page), plus
// Stalker/Xtream — on every app start. "It always takes a long time" (owner,
// 19/09). The list changes little: yesterday's channels are today's. So the
// last published list is kept on disk and is what the screen shows RIGHT AWAY;
// the round over the network continues, in the background, and only
// republishes if the list changed — the same rule as the home (cat_signature).
//
// The file is per profile (addons are per profile) and carries the structs'
// size in the header: a build that changes GCanal ignores the old cache
// instead of reading garbage.
#define GC_MAGIC  0x31474e56u   /* "NVG1" */
#define GC_VERSION 1u
typedef struct {
  unsigned magic, version, sizeChannel, sizeSource, sizeKnows;
  int nChannels, nCats, nSources2, nKnows, profile;
} GCacheCab;
static int cacheLoaded;          // already tried to read this session
static unsigned long signaturePublished;

static const char *cacheName(void) {
  static char name_str[48];
  int p = profiles_active();
  if (p <= 0) snprintf(name_str, sizeof name_str, "guia-cache.bin");
  else        snprintf(name_str, sizeof name_str, "guia-cache-p%d.bin", p);
  return name_str;
}

// ORDER-INDEPENDENT signature (sum of per-channel hashes): the working copy
// arrives in arrival order and the published one comes out sorted by
// category, and the two must match when the content is the same.
static unsigned long signatureOf(const GChannel *c, int n, char cs[][64]) {
  unsigned long sum = 0;
  int i;
  for (i = 0; i < n; i++) {
    unsigned long h = 2166136261UL;
    const char *p;
    for (p = c[i].id; *p; p++) { h ^= (unsigned char)*p; h *= 16777619UL; }
    if (c[i].cat >= 0) for (p = cs[c[i].cat]; *p; p++) { h ^= (unsigned char)*p; h *= 16777619UL; }
    sum += h;
  }
  return sum ^ (unsigned long)n;
}

static void cacheWrite(void) {
  char path_str[600], tmp[620];
  GCacheCab cab;
  FILE *f;
  if (!data_path(path_str, sizeof path_str, cacheName())) return;
  snprintf(tmp, sizeof tmp, "%s.tmp", path_str);
  memset(&cab, 0, sizeof cab);
  cab.magic = GC_MAGIC; cab.version = GC_VERSION;
  cab.sizeChannel = (unsigned)sizeof(GChannel); cab.sizeSource = (unsigned)sizeof(GSource);
  cab.sizeKnows = (unsigned)sizeof(GKnows);
  cab.nChannels = nChannels; cab.nCats = nCats; cab.nSources2 = nSources2; cab.nKnows = nKnows;
  cab.profile = profiles_active();
#ifdef __EMSCRIPTEN__
  data_fs_lock();
#endif
  f = fopen(tmp, "wb");
  if (f) {
    int ok = fwrite(&cab, sizeof cab, 1, f) == 1 &&
             fwrite(channels, sizeof(GChannel), (size_t)nChannels, f) == (size_t)nChannels &&
             fwrite(cats, sizeof cats[0], (size_t)nCats, f) == (size_t)nCats &&
             fwrite(sources, sizeof(GSource), (size_t)nSources2, f) == (size_t)nSources2 &&
             fwrite(knows, sizeof(GKnows), (size_t)nKnows, f) == (size_t)nKnows;
    ok = (fclose(f) == 0) && ok;
    if (!ok || rename(tmp, path_str) != 0) remove(tmp);
    else { printf("[guide] cache written: %d channels\n", nChannels); fflush(stdout); }
  }
#ifdef __EMSCRIPTEN__
  data_fs_free();
  data_mark_dirty(0);
#endif
}

// Reads the cache straight into the PUBLISHED vectors (runs on the draw
// thread, before any load thread exists). 1 if the screen already has a list.
static int cacheRead(void) {
  char path_str[600];
  GCacheCab cab;
  FILE *f;
  int ok;
  if (!data_path(path_str, sizeof path_str, cacheName())) return 0;
  f = fopen(path_str, "rb");
  if (!f) return 0;
  ok = fread(&cab, sizeof cab, 1, f) == 1 &&
       cab.magic == GC_MAGIC && cab.version == GC_VERSION &&
       cab.sizeChannel == sizeof(GChannel) && cab.sizeSource == sizeof(GSource) &&
       cab.sizeKnows == sizeof(GKnows) && cab.profile == profiles_active() &&
       cab.nChannels > 0 && cab.nChannels <= G_MAX_CHANNEL && cab.nCats > 0 && cab.nCats <= G_MAX_CAT &&
       cab.nSources2 >= 0 && cab.nSources2 <= G_MAX_SOURCE && cab.nKnows >= 0 && cab.nKnows <= G_MAX_KNOWS;
  if (ok) ok = fread(channels, sizeof(GChannel), (size_t)cab.nChannels, f) == (size_t)cab.nChannels &&
               fread(cats, sizeof cats[0], (size_t)cab.nCats, f) == (size_t)cab.nCats &&
               fread(sources, sizeof(GSource), (size_t)cab.nSources2, f) == (size_t)cab.nSources2 &&
               fread(knows, sizeof(GKnows), (size_t)cab.nKnows, f) == (size_t)cab.nKnows;
  fclose(f);
  if (!ok) { nChannels = nCats = 0; return 0; }
  nChannels = cab.nChannels; nCats = cab.nCats; nSources2 = cab.nSources2; nKnows = cab.nKnows;
  // Strings vindas do disco terminam em NUL por conta propria.
  { int i;
    for (i = 0; i < nChannels; i++) { channels[i].id[sizeof channels[i].id - 1] = 0; channels[i].name_str[sizeof channels[i].name_str - 1] = 0;
      channels[i].logo[sizeof channels[i].logo - 1] = 0; channels[i].base[sizeof channels[i].base - 1] = 0;
      channels[i].epg = -1;
      if (channels[i].cat < -1 || channels[i].cat >= nCats) channels[i].cat = -1; }
    for (i = 0; i < nCats; i++) cats[i][sizeof cats[i] - 1] = 0; }
  pack();
  signaturePublished = signatureOf(channels, nChannels, cats);
  printf("[guide] cache read: %d channels in %d categories\n", nChannels, nCats);
  fflush(stdout);
  milestone("guia: lista do cache na tela");
  return 1;
}

static void publish(void) {
  int i, w;
  // THE SAME LIST THAT IS ALREADY ON SCREEN (from the cache) is not republished:
  // swapping the vector reorders and zeroes focus and scroll to show what was
  // already shown. Only the probe's verdict (`sabe`, for the panel) and the
  // failures update.
  // AN EMPTY NETWORK DOES NOT ERASE THE LIST THAT EXISTS: with no answer at
  // all (all addons down), yesterday's list is still worth more than an empty screen.
  if (sNChannels == 0 && nChannels > 0) {
    failures = sFailures; xtCrash = sXtCrash;
    memcpy(knows, sKnows, sizeof sKnows); nKnows = sNKnows;
    printf("[guide] network has no channels: keeping the list that was there\n");
    fflush(stdout);
    return;
  }
  { unsigned long new2 = signatureOf(sChannels, sNChannels, sCats);
    if (nChannels > 0 && new2 == signaturePublished) {
      memcpy(knows, sKnows, sizeof sKnows); nKnows = sNKnows;
      memcpy(sources, sSources, sizeof sSources); nSources2 = sNSources;
      failures = sFailures; xtCrash = sXtCrash;
      printf("[guide] network list same as the one on screen: not republished\n");
      fflush(stdout);
      milestone("guia: rede igual ao cache");
      return;
    }
    signaturePublished = new2; }
  memcpy(channels, sChannels, sizeof(GChannel) * (size_t)sNChannels);
  memcpy(cats, sCats, sizeof sCats);
  nChannels = sNChannels; nCats = sNCats;
  // The effective sources are the thread's — rows + manifests. Without the copy,
  // the "Nenhum catalogo de canais" (No channel catalog) message and the retry
  // loop read only the rows' count.
  memcpy(sources, sSources, sizeof sSources);
  nSources2 = sNSources;
  failures = sFailures; xtCrash = sXtCrash;
  memcpy(knows, sKnows, sizeof sKnows);
  nKnows = sNKnows;
  (void)w;
  pack();
  // Focus requested with the list empty (the overlay opened by the player, for
  // example) only finds the channel now.
  if (focusPend[0]) {
    char id[80];
    snprintf(id, sizeof id, "%s", focusPend);
    focusPend[0] = 0;
    guide_focus_id(id);
  }
  printf("[guide] %d channels in %d categories (%d favorites)\n",
         nChannels, nCats, nFavOrd);
  fflush(stdout);
  milestone("guia: lista da rede publicada");
  if (nChannels > 0) cacheWrite();
}

static void startLoad(void) {
  pthread_t t;
  // No gate on nSources2: the manifest probe inside the thread may find a channel
  // catalog that no row assembled.
  if (threadLive) return;
  threadLive = 1;
  state = G_DOWNLOADING;
  if (pthread_create(&t, NULL, threadGuide, NULL) != 0) { threadLive = 0; state = G_FAILED; }
  else pthread_detach(t);
}

// The "load" part of opening, without the "show" part. Zapping by CH+/-
// works with the guide never opened: the first tap triggers the load and
// switches nothing (the list does not exist yet), the next one already switches.
void guide_load(void) {
  if (!favRead) favRead2();
  if (!modeRead) modeRead2();
  if (!previewRead) previewRead2();
  // With no source found, it tries again on every call: the home's discovery
  // may not have assembled the rows yet when the first CH+/- arrives.
  if (!sourcesOk) discoverSources();
  // Yesterday's list RIGHT AWAY; today's comes behind it. See the cache block.
  if (!cacheLoaded) { cacheLoaded = 1; if (state == G_STOPPED && nChannels == 0) cacheRead(); }
  if (state == G_STOPPED || state == G_FAILED) startLoad();
  epg_start();
}

// --- screen state ---------------------------------------------------------------
static int   is_open_f, overlay, wantsQuit;
static float bandA;      // how much of the strip shows: it fades out over the video too
static int   gone;   // closed by Back: still drawn, for the photograph Home fades in from
static int   focusLin, focusCol;
static float rolY, velY;
static float rolX[G_MAX_CAT + 1];     // per row (0 = favourites)
static float entry;
static int   askedChannel; static CatItem request;
// CATEGORIES PANEL (left drawer). 0 = closed; 1 = opened by HOLDING ↑↓ (release
// enters the chosen category); 2 = opened by the "Categorias" chip (stays
// open, OK enters, Back closes). catFocus is the focused row INSIDE the panel —
// the guide only changes section on confirm.
static int    catIsOpen, catFocus;
static float  catAnim, catRol, catVelRol;
static int    dirSec;                 // SDLK_UP/DOWN segurado, 0 = solto
static Uint32 dirSince, dirTick, ultNavCat;

// OK longo = favorito.
static Uint32 okSince; static int okLong;

// --- video preview: is a PLAYER SESSION in the preview ---------------------
// SINCE 25/09/2026 the preview has no pipeline of its own. It was a thread
// that fetched ONE url and called video_play directly, and so OK on the
// channel already playing in the preview RELOADED everything through the
// player (owner's complaint: "instead of just going full screen, it starts
// loading again"). Now the preview is the player in "mini in the guide" mode
// (player.h): the guide ASKS (guide_asked_preview), the app opens the session
// with player_keep_mini, and the same flow goes from full screen to
// preview and back by only swapping the rectangle.
//
// WHO IS IN THE PREVIEW:
//   - guide open with no channel on air, preview on: the FOCUSED channel,
//     after the focus rests for G_PREVIEW_WAIT_MS;
//   - guide open WITH a channel on air (Back from full screen, full guide
//     opened from the strip, guide opened from the bar with the PiP on air):
//     the channel that WAS playing, and it stays — navigating does not change
//     what plays, as in YouTube TV and TiviMate. Only OK on another channel
//     switches (and then it goes to full screen). `previewStuck` keeps this.
// Focus rest before requesting the preview. 600 and not the old thread's 350:
// now each request is a source search by the player, and passing the arrow
// over three channels should not open three searches.
#define G_PREVIEW_WAIT_MS 600u
static int      previewStuck;           // adopted on-air channel: does not follow the focus
static char     previewId[80];          // canal pedido/tocando no preview
static Uint32   previewFocusChanged;       // when the focus reached the current channel
static int      previewUltLin = -1, previewUltCol = -1;
static int      pedPreview, pedStopPreview, pedRestore, pedGuideFull;
static CatItem  pedPreviewItem;

// Focus on the HEADER (segmented control + Addons). 0 = on the rows.
static int   focusTop, topCol;
static float animTop[G_TOP_N];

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
// guide_draw receives. A target too far away (mode switch, section jump)
// is assumed at once.
static GfxRect focusRing, focusRingTarget;
static int     focusRingOk, focusRingHas;
static Uint32  focusRingTick;

// List mode: time window offset (min, multiple of 30) and its own vertical
// scroll — the cards one moves in rows, this one in rows of different
// height, and mixing the two in a single spring pulled the list to the
// wrong place on the mode switch.
static int   windowDesl;
static float rolL, velL;

// Addons panel over the guide.
static int   panel, paFocus, paMoved;
// 1 when in this visit someone TURNED ON an addon (or installed a new one).
// Turning on only brings a catalog by downloading from the network, so closing
// asks for desc_repeat() — the full cycle. Turning off needs no network: the
// addon's rows leave by filter (off() in discovery.c), and
// desc_rebuild_rows() rebuilds the home in memory without redoing Trakt,
// without rereading manifests and without re-downloading catalogs. Without
// this flag, turning off an addon in the Guide triggered a ~20 s cycle that
// re-downloaded ALL the manifests (including those of turned-off addons) for nothing.
static int   paEnabled;
static float paRol, paVelRol;
// Panel row that failed to install (-1 = none) and the reason, so the
// sentence is the right one: "the account is full" and "it was not possible"
// are different things to someone on the couch.
static int   paError = -1, paErrorFull;
// There is a guide reload waiting for the current load thread to finish.
static int   reloadPend;

// When the last load attempt with an empty guide was. See guide_update.
#define G_RETRY_MS 10000u
static Uint32 ultAttempt;

// Snapshot of the overlay OPENING. The firmware repeats the KEYDOWN of a held
// key, and the key that OPENS (blue, or `s` on Tizen) is the same that CLOSES:
// without this rest period, holding the button a little longer opened and
// closed the overlay in ~130 ms — the reported symptom of "the guide does not
// appear when something is playing".
static Uint32 overlaySince;
#define G_OVERLAY_REP_MS 400

// TRIGGERS THE NEIGHBORS OF THE FOCUS.
//
// Zapping in the guide waited for a query to ALL addons on every channel. The
// source cache (source_cache.c) fetches the neighbors while the person decides,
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
static void triggerNeighbors(void) {
  GChannel *before  = lineItem(focusLin, focusCol - 1);
  GChannel *after = lineItem(focusLin, focusCol + 1);
  source_cache_trigger(before  ? before->id  : NULL, before  ? before->base  : NULL,
                        after ? after->id : NULL, after ? after->base : NULL);
}

static void focusValid(void) {
  int l = nLines();
  if (focusLin >= l) focusLin = l - 1;
  if (focusLin < 0) focusLin = 0;
  if (focusCol >= lineN(focusLin)) focusCol = lineN(focusLin) - 1;
  if (focusCol < 0) focusCol = 0;
  triggerNeighbors();
}

// THE FOCUS STAYS ON ITS CHANNEL. The first favorite puts the Favorites row above
// every other and the last one takes it away: the same row number was then another
// row, with nothing under the focus and an empty screen.
static void favToggleFocused(void) {
  GChannel *c = lineItem(focusLin, focusCol);
  int had = nFavOrd > 0, onFav = lineEhFav(focusLin), step;
  if (!c) return;
  favToggle(c);
  step = (nFavOrd > 0) - had;
  if (step > 0) { memmove(rolX + 1, rolX, sizeof rolX - sizeof rolX[0]); rolX[0] = 0.0f; }
  if (step < 0) { memmove(rolX, rolX + 1, sizeof rolX - sizeof rolX[0]); rolX[G_MAX_CAT] = 0.0f; }
  if (step && !onFav) {
    focusLin += step; previewUltLin += step;
    rolY += (float)step * G_STEP_Y;
    if (rolY < 0.0f) rolY = 0.0f;
  }
  focusValid();
}

// --- video preview: requests to the app -----------------------------------------
static void channelToItem(const GChannel *c, CatItem *dst);
static GChannel *channelById(const char *id) {
  int i;
  if (!id || !id[0]) return NULL;
  for (i = 0; i < nChannels; i++) if (!strcmp(channels[i].id, id)) return &channels[i];
  return NULL;
}
static char requestBase[600];
static void previewRequest(GChannel *c) {
  if (!c || !c->id[0]) return;
  channelToItem(c, &pedPreviewItem);
  snprintf(requestBase, sizeof requestBase, "%s", c->base);
  snprintf(previewId, sizeof previewId, "%s", c->id);
  pedPreview = 1;
}
// To stop the preview (leaving the guide, turning the preview off). The app is
// what stops it: the session belongs to the player.
static void previewStop(void) {
  pedPreview = 0;
  previewId[0] = 0;
  previewStuck = 0;
  pedStopPreview = 1;
}

void guide_open(void) {
  guide_load();
  if (!previewRead) previewRead2();
  is_open_f = 1; wantsQuit = 0; gone = 0; entry = 0.0f;
  focusTop = 0; panel = 0;
  previewStuck = 0; previewId[0] = 0;
  previewUltLin = previewUltCol = -1; previewFocusChanged = SDL_GetTicks();
  focusValid();
}

// THE ON-AIR CHANNEL COMES TO THE GUIDE. The app has already told the player
// to shrink to the preview (player_minimize_to_guide or player_mini_no_guide);
// here the guide only learns who is playing, focuses its row and stops
// following the focus.
void guide_adopt_channel(const char *id) {
  if (!id || !id[0]) return;
  snprintf(previewId, sizeof previewId, "%s", id);
  previewStuck = 1; pedPreview = 0; pedStopPreview = 0;
  overlay = 0; is_open_f = 1;
  guide_focus_id(id);
  previewUltLin = focusLin; previewUltCol = focusCol;
}

int guide_asked_preview(CatItem *it) {
  if (!pedPreview || !it) return 0;
  pedPreview = 0; *it = pedPreviewItem; return 1;
}
int guide_asked_stop_preview(void) { int v = pedStopPreview; pedStopPreview = 0; return v; }
int guide_asked_restore(void)     { int v = pedRestore; pedRestore = 0; return v; }
int guide_asked_guide_full(void)    { int v = pedGuideFull; pedGuideFull = 0; return v; }
void guide_preview_rect(float *x, float *y, float *w, float *h) {
  *x = G_PREVIEW_X; *y = G_PREVIEW_Y; *w = G_PREVIEW_W; *h = G_PREVIEW_H;
}

// THE STRIP ("mini guide") over the full-screen video. It disappears by itself
// after G_B_IDLE_MS without a key, like the reference mini guides.
#define G_B_IDLE_MS 6000u
static Uint32 bandUlt;
void guide_overlay_open(void) {
  guide_load();
  overlay = 1; gone = 0; entry = 0.0f; bandA = 0.0f;
  overlaySince = bandUlt = SDL_GetTicks();
  focusTop = 0; panel = 0; catIsOpen = 0;
  windowDesl = 0; focusRingOk = 0;
  focusValid();
}

int guide_is_open(void)         { return is_open_f; }
int guide_overlay_is_open(void) { return overlay; }
int guide_overlay_shows(void)   { return overlay || bandA > 0.01f; }
int guide_visible(void)        { return is_open_f || overlay; }
int guide_wants_quit(void)      { int q = wantsQuit; wantsQuit = 0; return q; }

// The focus requested with the list still downloading stays pending in
// focusPend; publish() applies it as soon as the channels arrive — the overlay
// opened by the player focuses the on-air channel even if the load only
// finished later.
void guide_focus_id(const char *id) {
  int l, c;
  if (!id || !*id) return;
  snprintf(focusPend, sizeof focusPend, "%s", id);
  for (l = 0; l < nLines(); l++)
    for (c = 0; c < lineN(l); c++)
      if (!strcmp(lineItem(l, c)->id, id)) { focusLin = l; focusCol = c; return; }
}

const char *guide_id_focused(void) {
  GChannel *c = lineItem(focusLin, focusCol);
  return c ? c->id : "";
}

int guide_asked_channel(CatItem *out2) {
  if (!askedChannel || !out2) return 0;
  askedChannel = 0;
  *out2 = request;
  return 1;
}

// --- navegacao ------------------------------------------------------------------
static void channelToItem(const GChannel *c, CatItem *dst) {
  memset(dst, 0, sizeof *dst);
  snprintf(dst->imdb,    sizeof dst->imdb,    "%s", c->id);
  snprintf(dst->kind,    sizeof dst->kind,    "%s", "channel");
  snprintf(dst->title_text,  sizeof dst->title_text,  "%s", c->name_str);
  snprintf(dst->poster,  sizeof dst->poster,  "%s", c->logo);
  snprintf(dst->backdrop,sizeof dst->backdrop,"%s", c->logo);
  snprintf(dst->synopsis, sizeof dst->synopsis, "%s", c->desc);
  snprintf(dst->genre_name,  sizeof dst->genre_name,  "%s · %s",
           i18n("Channel"), c->cat >= 0 ? cats[c->cat] : "");
}

// The origin of the LAST requested channel, read by app.c along with the
// CatItem. It stays out of the CatItem on purpose: it is written to disk
// (catalogo-rede.bin) and a new field would invalidate everyone's cache for a
// session datum.
const char *guide_channel_origin(void) { return requestBase; }

static time_t windowIni(time_t nowT);
static time_t instantFocus(time_t nowT);
static int epgOf(GChannel *c);
static void requestChannel(GChannel *c);

// The instant the focus points to, in the full grid or in the mini guide strip.
static time_t tFocusNow(void) {
  time_t t = time(NULL);
  if (overlay) return windowDesl > 0 ? windowIni(t) + 10 * 60 : t;
  return instantFocus(t);
}

// The program of the focused cell (the one covering tFocusNow), 1 if there is one.
static int programFocused(GChannel *c, EpgProg *p) {
  int epg;
  if (!c) return 0;
  epg = epgOf(c);
  return epg >= 0 && epg_now(epg, tFocusNow(), p);
}

// OK ON A FUTURE CELL SETS (OR CLEARS) THE REMINDER — a program that has not
// started has nothing to watch, so OK there can only mean "notify me". Owner's
// request (25/09/2026): "notify me about a program that is about to start". On
// any other cell OK is the usual: watch the channel. The cell is only in the
// future with the grid ADVANCED (RIGHT), which is precisely the gesture of
// someone looking for what comes later.
static void actionOk(void) {
  GChannel *c = lineItem(focusLin, focusCol);
  EpgProg p;
  if (c && programFocused(c, &p) && p.ini > time(NULL)) {
    char msg[200];
    int r = reminder_toggle(c->id, c->name_str, p.title_text, c->base, p.ini, p.end_pos);
    if (r == 1) snprintf(msg, sizeof msg, i18n("Reminder set: %s"), p.title_text);
    else if (r == 0) snprintf(msg, sizeof msg, "%s", i18n("Reminder removed"));
    else snprintf(msg, sizeof msg, "%s", i18n("No room for more reminders"));
    glem_notice_short(msg);
    printf("[reminder] %s\n", r == 1 ? "marked" : r == 0 ? "cancelled" : "list full");
    fflush(stdout);
    return;
  }
  requestChannel(c);
}

// THE CHANNEL OF A REMINDER, for the card's "Assistir" (Watch): the guide's
// CatItem when the list is already loaded; otherwise only the stored identity.
int guide_item_of_channel(const char *id, const char *name_str, const char *base, CatItem *it) {
  GChannel *c = channelById(id);
  if (c) { channelToItem(c, it); snprintf(requestBase, sizeof requestBase, "%s", c->base); return 1; }
  if (!id || !id[0]) return 0;
  memset(it, 0, sizeof *it);
  snprintf(it->imdb, sizeof it->imdb, "%s", id);
  snprintf(it->kind, sizeof it->kind, "%s", "channel");
  snprintf(it->title_text, sizeof it->title_text, "%s", name_str ? name_str : "");
  snprintf(requestBase, sizeof requestBase, "%s", base ? base : "");
  return 1;
}

static void requestChannel(GChannel *c) {
  if (!c || askedChannel) return;
  // OK ON THE CHANNEL THAT IS ALREADY PLAYING (in the preview, or behind the
  // strip): full screen with the SAME flow, reloading nothing. Any other
  // channel opens through the usual path — the new session's player_open
  // releases the preview.
  if (!strcmp(c->id, player_id_channel()) &&
      (player_mini_no_guide_active() || player_is_open())) {
    if (player_mini_no_guide_active()) pedRestore = 1;
    overlay = 0;
    return;
  }
  pedPreview = 0; previewId[0] = 0; previewStuck = 0;
  channelToItem(c, &request);
  snprintf(requestBase, sizeof requestBase, "%s", c->base);
  askedChannel = 1;
  // In the overlay OK SWITCHES the channel and returns to the video: staying
  // open over the switch would leave the person watching behind a grid they
  // have already used.
  overlay = 0;
}

// The published order is the guide's (channels grouped by category, in the
// order the addon declares them), so CH+/− walks exactly what is seen on
// screen. It wraps at the ends: from "premiere" straight to "globo" is the
// old way of zapping, not a focus error.
int guide_zap(const char *idCurrent, int dir, CatItem *out2) {
  int i, target = 0;
  if (!out2 || state != G_READY || nChannels < 1) return 0;
  for (i = 0; i < nChannels; i++)
    if (!strcmp(channels[i].id, idCurrent ? idCurrent : "")) { target = i; break; }
  target = (target + dir + nChannels) % nChannels;
  channelToItem(&channels[target], out2);
  return 1;
}

static void moveVertical(int dir) {
  int nl = nLines();
  if (nl < 1) return;
  focusLin += dir;
  if (focusLin < 0) focusLin = 0;
  if (focusLin >= nl) focusLin = nl - 1;
  if (focusCol >= lineN(focusLin)) focusCol = lineN(focusLin) - 1;
  if (focusCol < 0) focusCol = 0;
}

// Skips a whole CATEGORY. In skip-category mode the focus does not go down
// row by row: it goes straight to the first channel of the next section — and
// it is the only reasonable way to cross ~34 sections with a remote control.
static void jumpCat(int dir) {
  int nl = nLines();
  if (nl < 1) return;
  focusLin += dir;
  if (focusLin < 0) focusLin = 0;
  if (focusLin >= nl) focusLin = nl - 1;
  focusCol = 0;
}

// --- painel de categorias -------------------------------------------------------
static void catOpen(int mode, int dir) {
  if (nLines() < 1) return;
  if (!catIsOpen) catFocus = focusLin;
  catIsOpen = mode;
  if (dir) {
    catFocus += dir;
    if (catFocus < 0) catFocus = 0;
    if (catFocus >= nLines()) catFocus = nLines() - 1;
  }
}
static void catMove(int dir) {
  catFocus += dir;
  if (catFocus < 0) catFocus = 0;
  if (catFocus >= nLines()) catFocus = nLines() - 1;
}
static void catClose(void) { catIsOpen = 0; dirSec = 0; }
// Enters the chosen category: its first channel, focus back on the grid.
static void catConfirm(void) {
  if (catFocus != focusLin) { focusLin = catFocus; focusCol = 0; }
  focusTop = 0;
  catClose();
  focusValid();
}

// In list mode navigation is channel by channel ACROSS categories: DOWN on the
// last channel of "Filmes" falls on the first of "Esportes". It is what a
// vertical list promises; stopping at the category edge would force the person
// to discover there is a "skip section" just to keep going down.
static void moveList(int dir) {
  if (nLines() < 1) return;
  if (dir > 0) {
    if (focusCol + 1 < lineN(focusLin)) focusCol++;
    else if (focusLin + 1 < nLines()) { focusLin++; focusCol = 0; }
  } else {
    if (focusCol > 0) focusCol--;
    else if (focusLin > 0) { focusLin--; focusCol = lineN(focusLin) - 1; }
  }
}

static void toggleMode(void) {
  modeList = !modeList;
  modeWrite();
  // The focused channel is the same; only the scroll restarts from the right
  // place for the new mode (the two springs are independent, see the declaration).
  velY = 0.0f; velL = 0.0f;
  windowDesl = 0;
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
static void panelBuild(void) {
  int i;
  paN = 0;
  for (i = 0; i < addons_n() && paN < G_MAX_PA; i++) {
    const char *b = addons_base(i);
    if (!b || !b[0]) continue;
    if (knowsChannel(b) == 0) continue;
    paIdx[paN++] = i;
  }
  if (paFocus >= paN + nRec) paFocus = paN + nRec - 1;
  if (paFocus < 0) paFocus = 0;
}
static int panelN(void) { return paN + nRec; }

static void panelOpen(void) {
  recRead();
  panel = 1; paFocus = 0; paMoved = 0; paEnabled = 0; paRol = 0.0f; paVelRol = 0.0f;
  paError = -1;
  panelBuild();
  // The panel shows what the manifest said; if the Settings probe never ran, it
  // is cheap to request it now (once per list, see addons.h).
  addons_probe_manifests();
}

// TURNING ON/OFF TAKES EFFECT RIGHT AWAY, not when the panel closes. Turning
// off removes that addon's channels from `canais[]` in this very frame (no
// network) and requests the reload in the background so the source list stays
// coherent; turning on can only bring channels by downloading the catalog, so
// it requests the reload and the current list stays on screen until it
// arrives (G_DOWNLOADING draws the list that exists). desc_repeat, which is the
// home's cycle (~20 s on the TV), stays once per visit, on close.
static void panelApply(int i) {
  const char *b = addons_base(i);
  if (!addons_active(i) && b && b[0]) {
    int k, w, before = nChannels;
    pack();   // already discards the channels of a turned-off addon
    if (nChannels != before) focusValid();
    // This addon's sources leave here too: threadGuide copies `fontes[]` before
    // probing, and baseOn() already blocks them there — this is only so
    // the "nenhum catalogo" (no catalog) label does not count the source of a turned-off addon.
    for (k = 0, w = 0; k < nSources2; k++)
      if (strcmp(sources[k].base, b) != 0) sources[w++] = sources[k];
    nSources2 = w;
  }
  if (threadLive) reloadPend = 1;
  else { state = G_STOPPED; ultAttempt = 0; startLoad(); }
}

// CLOSING IS WHEN THE REST OF THE APP FINDS OUT. Same rule as addons_ui.c on
// TURN ON: desc_repeat() redoes the whole cycle (~20 s on the TV) because
// turning on an addon only brings a catalog by downloading its manifest. On
// TURN OFF, however, there is nothing to download — the addon's rows leave by
// filter (off() in discovery.c), and desc_rebuild_rows() rebuilds
// the home in memory, without network, without rereading Trakt and without
// re-downloading the other addons' manifests (which is the overhead the owner
// saw in the log as "reloads everything again, including the disabled ones").
// It runs once per visit, not per key: the guide already updated itself on
// every key in panelApply.
static void panelClose(void) {
  panel = 0;
  if (!paMoved) return;
  paMoved = 0;
  if (paEnabled) {
    paEnabled = 0;
    desc_repeat();
  } else {
    // It only turned off in this visit: reassembles the rows without touching the
    // network. If discovery has a cycle on air, desc_rebuild_rows operates
    // on the last completed assembly and the cycle that arrives later applies
    // on top — no race, because cat_republish_rows and cat_set_all
    // are both atomic on the draw thread.
    desc_rebuild_rows();
  }
}

static void install(int k) {
  // addons_add instead of export-append-define.
  //
  // The old path worked, with two side effects: addons_set_list REDOES
  // the list and with that zeroes the `sondado` and the manifest `id` of ALL
  // addons — and that id is the key the account's collections use, so losing
  // it makes a collection open empty until the next probe. And the log
  // recorded "vindos da conta" (coming from the account) for a list that came from here.
  paError = -1; paErrorFull = 0;
  if (k < 0 || k >= nRec) return;
  if (!addons_add(rec[k].name_str, rec[k].url)) {
    paError = paN + k;
    paErrorFull = (addons_n() >= 16);
    return;
  }
  sync_dirty_addons();
  paMoved = 1;
  paEnabled = 1;   // install and turn on: it needs to download the manifest and the catalog
  // The newly installed one enters the section above (still "nao conferido",
  // not yet checked) and the focus follows the same item, which went down a row.
  panelBuild();
  if (paFocus < paN + nRec - 1) paFocus++;
  panelApply(addons_n() - 1);
}

static void panelOk(void) {
  if (paFocus < paN) {
    int i = paIdx[paFocus];
    int on = addons_toggle(i);
    sync_dirty_addons();   // turning off here is turning off on the phone too
    paMoved = 1;
    if (on) paEnabled = 1;   // turned on (or just installed): closing asks for a cycle
    panelApply(i);
  } else if (paFocus - paN < nRec && !recInstalled(&rec[paFocus - paN])) {
    install(paFocus - paN);
  }
}

// A held OK is NOT several OKs: the firmware repeats the KEYDOWN every ~130
// ms, and without this rest period holding the key turned the addon on and off
// in sequence (addons_ui.c inherits this behavior; here it does not).
static Uint32 paOkTick;
static void panelEvent(SDL_Keycode k, Uint32 now) {
  int n = panelN();
  if (k == SDLK_UP)   { if (paFocus > 0) paFocus--; return; }
  if (k == SDLK_DOWN) { if (paFocus + 1 < n) paFocus++; return; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    if (n > 0 && now - paOkTick >= G_REP_MS) { paOkTick = now; panelOk(); }
    return;
  }
}

static void quit(void) {
  if (panel) { panelClose(); return; }
  if (catIsOpen) { catClose(); return; }
  if (overlay) overlay = 0;
  else { is_open_f = 0; wantsQuit = 1; gone = 1; previewStop(); }
  catIsOpen = 0; dirSec = 0; okSince = 0; focusTop = 0;
}

void guide_event(const SDL_Event *e) {
  if (!guide_visible()) return;

  if (e->type == SDL_KEYUP) {
    SDL_Keycode k = e->key.keysym.sym;
    if (k == SDLK_UP || k == SDLK_DOWN) {
      dirSec = 0;
      // Released the arrow that opened the panel: enters where its focus stopped.
      if (catIsOpen == 1) catConfirm();
    }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      if (okSince && !okLong) actionOk();
      okSince = 0; okLong = 0;
    }
    return;
  }
  if (e->type != SDL_KEYDOWN) return;
  SDL_Keycode k = e->key.keysym.sym;
  Uint32 now = SDL_GetTicks();

  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
    quit(); return;
  }
  // ON THE STRIP, BLUE OPENS THE FULL GUIDE (the on-air channel shrinks to the
  // preview; the app does that, through guide_asked_guide_full). The
  // G_OVERLAY_REP_MS rest period ignores the firmware repeat of the button
  // that OPENED the strip, otherwise holding blue jumped straight to the full guide.
  if (overlay && (k == SDLK_s || e->key.keysym.scancode == NV_SCANCODE_BLUE)) {
    if (now - overlaySince < G_OVERLAY_REP_MS) return;
    overlay = 0; pedGuideFull = 1; return;
  }
  // The rest of the strip: UP/DOWN walk channel by channel (crossing the
  // categories), LEFT/RIGHT walk time, OK switches channel (on the same
  // channel it only closes — see requestChannel). Every key postpones the disappearance.
  if (overlay) {
    bandUlt = now;
    if (k == SDLK_UP || k == SDLK_DOWN) {
      if (now - overlaySince < G_OVERLAY_REP_MS && k == SDLK_DOWN) return;
      moveList(k == SDLK_DOWN ? 1 : -1);
      return;
    }
    if (k == SDLK_LEFT)  { if (windowDesl > 0) windowDesl -= G_L_STEP_MIN; return; }
    if (k == SDLK_RIGHT) { if (windowDesl < G_L_DESL_MAX) windowDesl += G_L_STEP_MIN; return; }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      if (!okSince) { okSince = now; okLong = 0; }
      return;
    }
    if (e->key.keysym.scancode == NV_SCANCODE_CH_UP ||
        e->key.keysym.scancode == NV_SCANCODE_CH_DOWN) {
      jumpCat(e->key.keysym.scancode == NV_SCANCODE_CH_UP ? -1 : 1);
      return;
    }
    return;
  }

  // The addons panel captures everything that is not Back (handled above).
  if (panel) { panelEvent(k, now); return; }

  // The categories panel captures the arrows and OK while open.
  if (catIsOpen) {
    if (k == SDLK_UP || k == SDLK_DOWN) {
      int dir = k == SDLK_DOWN ? 1 : -1;
      if (catIsOpen == 1) {
        // Holding: one step every G_CAT_STEP_MS, not every firmware repeat
        // (~130 ms), which crossed ten sections in a blink.
        dirTick = now;
        if (now - ultNavCat >= G_CAT_STEP_MS) { catMove(dir); ultNavCat = now; }
      } else catMove(dir);
      return;
    }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_RIGHT) { catConfirm(); return; }
    if (k == SDLK_LEFT) { catClose(); return; }
    return;
  }

  // YELLOW toggles list and cards from anywhere. `l` on the Mac keyboard
  // is the bench equivalent, as `s` is for blue.
  if (e->key.keysym.scancode == G_SCANCODE_YELLOW || k == SDLK_l) {
    dirSec = 0; catIsOpen = 0;
    toggleMode();
    return;
  }

  // CH+/- on the LG remote (scancodes 480/481 of SDL_webOS.h): inside the
  // guide they skip CATEGORY, not channel — it is the same reading as the
  // "hold" without requiring the gesture. On Tizen CH+ arrives as "s"
  // (tizen-shell.html), and CH- does not arrive — the shell does not register it.
  if (e->key.keysym.scancode == NV_SCANCODE_CH_UP ||
      e->key.keysym.scancode == NV_SCANCODE_CH_DOWN ||
      (!overlay && k == SDLK_s)) {
    focusTop = 0;
    jumpCat(e->key.keysym.scancode == NV_SCANCODE_CH_UP ? -1 : 1);
    return;
  }

  // Focus on the header: LEFT/RIGHT among the three controls, DOWN goes back to
  // the rows, OK acts. UP does nothing — there is nothing above.
  if (focusTop) {
    dirSec = 0;
    if (k == SDLK_LEFT)  { if (topCol > 0) topCol--; return; }
    if (k == SDLK_RIGHT) { if (topCol + 1 < G_TOP_N) topCol++; return; }
    if (k == SDLK_DOWN)  { focusTop = 0; return; }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      if (topCol == G_TOP_CATEGORIES) catOpen(2, 0);
      else if (topCol == G_TOP_ADDONS) panelOpen();
      else if (topCol == G_TOP_PREVIEW) {
        previewOn = !previewOn;
        previewWrite();
        if (previewOn) { previewUltLin = previewUltCol = -1; previewFocusChanged = 0; }
        else previewStop();
      }
      else if ((topCol == G_TOP_LIST) != modeList) toggleMode();
      return;
    }
    return;
  }

  if (k == SDLK_UP || k == SDLK_DOWN) {
    int dir = (k == SDLK_DOWN) ? 1 : -1;
    int fresh = !(dirSec == k && now - dirTick < G_REP_MS);
    // UP on the first row goes up to the header — only on a FRESH tap: whoever
    // is holding UP wants skip-category mode, not the control.
    if (dir < 0 && fresh && focusLin == 0 && (!modeList || focusCol == 0)) {
      focusTop = 1; topCol = modeList ? G_TOP_LIST : G_TOP_CARDS;
      dirSec = 0;
      return;
    }
    // Still holding the same direction? The firmware repeats the KEYDOWN every
    // ~130 ms; the clock is what tells a "tap" from a "hold".
    if (!fresh) {
      if (now - dirSince >= G_HOLD_MS) {
        catOpen(1, dir);
        ultNavCat = now; dirTick = now;
        return;
      }
    } else { dirSec = k; dirSince = now; }
    dirTick = now;
    if (modeList) moveList(dir); else moveVertical(dir);
    return;
  }
  // Any other key disarms the held direction.
  dirSec = 0;

  // In list mode LEFT/RIGHT walk the TIME WINDOW, half an hour per tap, up to
  // 3 h ahead — the "what airs later" question that the traditional grid
  // answers and the card does not.
  //
  // LEFT WITH NOWHERE TO GO (first column, or time window already at "now")
  // GOES UP TO THE HEADER — Cards/List/Addons — from any row. Owner's request
  // (21/09/2026): "if I want to change something I have to go up the whole
  // list". DOWN on the header returns to the row it was on.
  if (modeList) {
    if (k == SDLK_LEFT)  { if (windowDesl > 0) windowDesl -= G_L_STEP_MIN;
                           else { focusTop = 1; topCol = G_TOP_LIST; } return; }
    if (k == SDLK_RIGHT) { if (windowDesl < G_L_DESL_MAX) windowDesl += G_L_STEP_MIN; return; }
  } else {
    if (k == SDLK_LEFT)  { if (focusCol > 0) focusCol--;
                           else { focusTop = 1; topCol = G_TOP_CARDS; } return; }
    if (k == SDLK_RIGHT) { if (focusCol + 1 < lineN(focusLin)) focusCol++; return; }
  }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    if (!okSince) { okSince = now; okLong = 0; }
    return;
  }
}

// --- EPG per channel ---------------------------------------------------------------
// Resolves and caches the grid index. -2 marks "no real grid" so as not to
// query again every frame.
static int epgOf(GChannel *c) {
  if (c->epg == -1) {
    if (epg_state() != EPG_READY) return -1;
    c->epg = epg_match(c->name_str);
    if (c->epg < 0) c->epg = -2;
  }
  return c->epg;
}

// When the EPG grid is (re)published, the stored indices die — replacing the
// whole vector makes every one -1 again.
static int epgRev, epgWasReady;
static void epgStep(void) {
  int ready = epg_state() == EPG_READY;
  epg_step();
  if (ready && !epgWasReady) {
    epgRev++;
    for (int i = 0; i < nChannels; i++) channels[i].epg = -1;
  }
  epgWasReady = ready;
}

// Vertical position (before scrolling) of channel `c` of row `l` in list
// mode, and the total height. Rows of unequal height (header x channel)
// prevent the closed-form math that cards mode uses.
static float listYOf(int l, int c) {
  float y = 0.0f;
  for (int i = 0; i < l; i++) y += G_L_HEAD + (float)lineN(i) * G_L_ROW;
  return y + G_L_HEAD + (float)c * G_L_ROW;
}
static float listHeight(void) {
  float y = 0.0f;
  for (int i = 0; i < nLines(); i++) y += G_L_HEAD + (float)lineN(i) * G_L_ROW;
  return y;
}

// Position of each item of the addons panel, relative to the top of the list.
// The fixed numbers are the height of the section label (36) and, in the
// second section, the breathing room (28) + label (36) + the two-line
// sentence about curation (60). drawPanelAddons uses the same math —
// change here and there.
static float paItemY(int i) {
  int n = paN;
  if (i < n) return 36.0f + (float)i * G_PA_ROW;
  return 36.0f + (float)n * G_PA_ROW + 28.0f + 36.0f + 60.0f + (float)(i - n) * G_PA_ROW_REC;
}
#define G_PA_LIST_Y 200.0f

void guide_update(float dt, Uint32 now) {
  if (overlay && now - bandUlt > G_B_IDLE_MS) { overlay = 0; okSince = 0; }
  // Without the video there is nothing for it to fade out over.
  bandA = overlay || player_is_open() ? anim_spring(bandA, overlay ? 1.0f : 0.0f, dt, NV_SPRING_SCREEN) : 0.0f;
  entry = anim_spring(entry, guide_visible() || gone ? 1.0f : 0.0f, dt, NV_SPRING_SCREEN);
  if (pendReady) {
    publish(); state = G_READY; pendReady = 0; threadLive = 0; focusValid();
    if (panel) panelBuild();   // sabe[] changed: whoever doesn't provide channels leaves
  }
  // The addons panel requested a reload with the thread still alive: now that
  // it has ended, it goes.
  if (reloadPend && !threadLive) {
    reloadPend = 0; state = G_STOPPED; ultAttempt = 0; startLoad();
  }
  // PREVIEW: applies the URL the thread fetched (on the draw thread, never the
  // network one) and starts the preview when the focus rests on a new channel.
  // The focus changed channel: the rest clock restarts.
  { static int ul = -1, uc = -1;
    if (focusLin != ul || focusCol != uc) { ul = focusLin; uc = focusCol; previewFocusChanged = now; } }
  if (is_open_f && !overlay && previewOn && !previewStuck && !player_is_open() &&
      nChannels > 0 && (state == G_READY || state == G_DOWNLOADING) &&
      (focusLin != previewUltLin || focusCol != previewUltCol) &&
      now - previewFocusChanged >= G_PREVIEW_WAIT_MS) {
    GChannel *c = lineItem(focusLin, focusCol);
    previewUltLin = focusLin; previewUltCol = focusCol;
    if (c && c->id[0] && strcmp(c->id, previewId)) previewRequest(c);
  }
  if (!guide_visible()) return;

  for (int i = 0; i < G_TOP_N; i++)
    animTop[i] = anim_spring(animTop[i], focusTop && topCol == i ? 1.0f : 0.0f,
                            dt, NV_SPRING_FOCUS);

  { GChannel *hc = lineItem(focusLin, focusCol);
    const char *id = hc ? hc->id : "";
    if (strcmp(id, heroId)) {
      snprintf(heroId, sizeof heroId, "%s", id);
      if (heroA > 0.4f) heroA = 0.4f;
    }
    heroA = anim_spring(heroA, 1.0f, dt, 16.0f); }

  // List mode scrolling: the focused row stays ONE row from the top (the grid
  // below the hero shows five; two of context on top left the focus almost at
  // the footer), with its category header visible when it is the first one.
  if (modeList && nLines() > 0) {
    float areaH = G_L_BASE - G_L_TOP;
    float target = listYOf(focusLin, focusCol) - G_L_HEAD - 1.0f * G_L_ROW;
    // +G_L_FADE: the last channel ABOVE the base fade, and not under it
    // (see guide_draw).
    float maxY = listHeight() + G_L_FADE - areaH;
    if (maxY < 0.0f) maxY = 0.0f;
    if (target > maxY) target = maxY;
    if (target < 0.0f) target = 0.0f;
    rolL = anim_spring2(&velL, rolL, target, dt, NV_SPRING_SCROLL);
  }
  if (panel) {
    float areaH = NV_SCREEN_H - 80.0f - G_PA_LIST_Y;
    float target = paItemY(paFocus) - areaH * 0.4f;
    float maxY = (panelN() > 0 ? paItemY(panelN() - 1) + (nRec > 0 ? G_PA_ROW_REC : G_PA_ROW) : 0.0f) - areaH;
    if (maxY < 0.0f) maxY = 0.0f;
    if (target > maxY) target = maxY;
    if (target < 0.0f) target = 0.0f;
    paRol = anim_spring2(&paVelRol, paRol, target, dt, NV_SPRING_SCROLL);
  }

  epgStep();
  // The catalog may have arrived AFTER opening (discovery still assembling the
  // rows): try again until a channel source appears.
  //
  // THE RETRY CANNOT DEPEND ON `nSources2`, and that was the lock.
  // discoverSources() reads only the home's published ROWS, and FrostView's
  // channel catalog does not become a row — what finds it is the manifest
  // probe, which only runs INSIDE the load thread (startLoad itself says
  // so: "sem portaria por nSources2"). So, with the first load having happened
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
  if (!nChannels && state != G_DOWNLOADING &&
      (!ultAttempt || now - ultAttempt > G_RETRY_MS)) {
    ultAttempt = now ? now : 1;
    discoverSources();
    startLoad();
  }

  // Timeout of skip-category mode and of the held direction. The firmware does
  // not guarantee KEYUP, so silence is what counts.
  if (dirSec && now - dirTick > G_REP_MS) dirSec = 0;
  // The firmware does not guarantee KEYUP: G_REP_MS of silence on the arrow
  // that opened the panel by holding counts as release.
  if (catIsOpen == 1 && !dirSec) catConfirm();
  catAnim = anim_spring(catAnim, catIsOpen ? 1.0f : 0.0f, dt, 12.0f);
  if (catIsOpen || catAnim > 0.01f) {
    float areaH = G_CAT_BASE - G_CAT_TOP;
    float target = (float)catFocus * G_CAT_ROW - (areaH - G_CAT_ROW) * 0.5f;
    float maxY = (float)nLines() * G_CAT_ROW - areaH;
    if (maxY < 0.0f) maxY = 0.0f;
    if (target > maxY) target = maxY;
    if (target < 0.0f) target = 0.0f;
    if (catAnim < 0.02f) { catRol = target; catVelRol = 0.0f; }
    else catRol = anim_spring2(&catVelRol, catRol, target, dt, NV_SPRING2_SCROLL);
  }

  // OK segurado = favorito.
  if (okSince && !okLong && now - okSince >= NV_HOLD_MS) {
    favToggleFocused();
    okLong = 1;
  }

  // Vertical scroll of the cards: with the hero on top there is height left for
  // ONE whole row and the next one's header, so the focused row anchors at the
  // top of the area. The channel's full info card is already in the hero; what
  // the row below needs to say is only "there is more".
  { float target = (float)focusLin * G_STEP_Y;
    float maxY = (float)(nLines() - 1) * G_STEP_Y;
    if (maxY < 0.0f) maxY = 0.0f;
    if (target > maxY) target = maxY;
    if (target < 0.0f) target = 0.0f;
    rolY = anim_spring2(&velY, rolY, target, dt, NV_SPRING_SCROLL); }
  // Horizontal scroll of the focused row.
  { int l = focusLin;
    float step = G_CARD_W + G_GAP_X;
    float target = (float)focusCol * step - G_AREA_W * 0.5f + G_CARD_W * 0.5f;
    if (target < 0.0f) target = 0.0f;
    rolX[l] = anim_spring(rolX[l], target, dt, 14.0f); }
}

// --- desenho ---------------------------------------------------------------------
static void fmtHour(time_t t, char *dst, size_t n) {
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
// THE TRAP OF DRAWING THE LOGO. GFX_TEXT preserves the texture's RGB;
// GFX_BRAND takes the shape from the ALPHA and paints with the color passed
// (see gfx.h). Only MARCA gives a one-color logo — but if the file has no
// cutout (own opaque background), the alpha is full and MARCA would draw a
// flat BLOCK in place of the mark. tex_color_bg already knows how to tell the
// two cases apart: it returns 1 when the edge is opaque. A cut-out logo goes
// through MARCA and ends up one color; a logo with its own background still
// goes through TEXTO, with the background that already comes in the file —
// tinting it would erase the mark, which is worse than a black square on a
// black card (which, on HBO, is precisely the right result).
#define G_LOGO_LIGHT 0.965f
#define G_LOGO_ESC   0.08f

// Channel initials for the placeholder tile: the first letter of the first
// two words ("Telecine Action" -> "TA", "GNT" -> "GN"), whole in UTF-8. A word
// that starts with a digit also counts ("Canal 24h" -> "C2").
static void initialsOf(const char *name_str, char *dst, size_t size) {
  size_t n = 0;
  int words = 0, noStart = 1;
  const unsigned char *p = (const unsigned char *)(name_str ? name_str : "");
  dst[0] = 0;
  for (; *p && words < 2; p++) {
    if (*p == ' ' || *p == '-' || *p == '.' || *p == '|') { noStart = 1; continue; }
    if (noStart) {
      int k = (*p < 0x80) ? 1 : (*p >= 0xF0) ? 4 : (*p >= 0xE0) ? 3 : 2, j;
      if (n + (size_t)k >= size) break;
      if (*p < 0x80) dst[n++] = (char)((*p >= 'a' && *p <= 'z') ? *p - 32 : *p);
      else for (j = 0; j < k && p[j]; j++) dst[n++] = (char)p[j];
      p += k - 1;
      words++;
      noStart = 0;
    }
  }
  // A one-word name gets the second letter, so the tile does not end up with a
  // lone character ("GNT" -> "GN").
  if (words == 1 && name_str) {
    const unsigned char *q = (const unsigned char *)name_str;
    while (*q == ' ') q++;
    if (q[0] && q[0] < 0x80 && q[1] && q[1] < 0x80 && q[1] != ' ' && n + 1 < size)
      dst[n++] = (char)((q[1] >= 'a' && q[1] <= 'z') ? q[1] - 32 : q[1]);
  }
  dst[n] = 0;
}

// Draws the channel logo CENTERED in the box `cx`, without a tile, fitting in
// maxW x maxH. `tom` is the color of the ONE-TONE logo (light on a dark
// surface, dark on a light surface). A channel logo is almost always wide (3:1,
// 4:1); drawLogo's square box left it tiny on the grid.
//
// THREE PATHS, and the third is the 25/09/2026 fix:
//   - opaque edge (own background): GFX_ART, the file as it came, rounded
//     corners;
//   - transparent edge and ONE TONE (silhouette): GFX_BRAND, the alpha's shape
//     painted in `tom` — the owner's rule of 16/09, white or black logo;
//   - transparent edge and SEVERAL TONES: GFX_TEXT, the file as it came. It is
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
static void logoInBox(const GChannel *c, GfxRect cx, float maxW, float maxH,
                        float tone, float a) {
  GLuint t = 0;
  float ap = 0.0f, w, h, fr, fg, fb;
  const char *logo = c ? c->logo : NULL;
  if (logo && logo[0]) {
    t = tex_get_larg(logo, cx.w);
    ap = tex_aspect(logo);
  }
  if (!t || ap <= 0.0f) {
    char ini[16];
    float side = maxH < maxW ? maxH : maxW;
    GfxRect az = { cx.x + (cx.w - side) * 0.5f, cx.y + (cx.h - side) * 0.5f, side, side };
    int bright = tone < 0.5f;   // superficie clara (cartao em foco): azulejo claro
    TxtLine l;
    initialsOf(c ? c->name_str : "", ini, sizeof ini);
    if (bright) gfx_color(az, 0.22f, 0.0f, 0.0f, 0.0f, 0.10f * a);
    else       gfx_color(az, 0.22f, 1.0f, 1.0f, 1.0f, 0.075f * a);
    if (ini[0]) {
      l = bright ? txt_line_cut(side >= 80.0f ? TXT_HEADLINE : TXT_PG_LABEL, ini, 70, 72, 80, 255, side - 8.0f)
                : txt_line_cut(side >= 80.0f ? TXT_HEADLINE : TXT_PG_LABEL, ini, 150, 153, 162, 255, side - 8.0f);
      txt_draw_alpha(l, az.x + (az.w - (float)l.w) * 0.5f, az.y + (az.h - (float)l.h) * 0.5f, a);
    }
    return;
  }
  w = maxW; h = w / ap;
  if (h > maxH) { h = maxH; w = h * ap; }
  { GfxRect lr = { cx.x + (cx.w - w) * 0.5f, cx.y + (cx.h - h) * 0.5f, w, h };
    gfx_tex_aspect_current = 0.0f;
    // THE LOGO WITH ITS OWN BACKGROUND IS A SQUARE, and a square inside a rounded
    // card shows — that is what the owner saw on HBO Max. GFX_ART is
    // GFX_TEXT with the corner mask: same RGB, same alpha, just clipped.
    // The radius is the card's (NV_RADIUS_CARD is a fraction of the rectangle's
    // HEIGHT, not pixels), so the logo's corner follows the card's corner.
    if (tex_color_bg(logo, &fr, &fg, &fb) == 1)
      gfx_rect(lr, t, GFX_ART, 0, 0, 0, NV_RADIUS_CARD, 1, 1, 1, a);
    else if (tex_logo_tone_unique(logo) == 1)
      gfx_rect(lr, t, GFX_BRAND, 0, 0, 0, 0.0f, tone, tone, tone, a);
    else
      gfx_rect(lr, t, GFX_TEXT, 0, 0, 0, 0.0f, 1, 1, 1, a);
  }
}

static void drawLogo(const GChannel *c, GfxRect cx, float side, float tone,
                         float a) {
  logoInBox(c, cx, side, side, tone, a);
}

static void drawCard(GChannel *c, float x, float y, float focus, float a,
                         time_t nowT) {
  GfxRect r = { x, y, G_CARD_W, G_CARD_H };
  float lum = anim_mix(0.075f, 0.16f, focus);
  EpgProg ag, px;
  int epg = epgOf(c);
  int hasNow = epg >= 0 && epg_now(epg, nowT, &ag);
  int hasNext  = epg >= 0 && epg_next(epg, nowT, 0, &px);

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
  int dark = focus > 0.5f;
  gfx_color(r, 0.08f, lum, lum, lum + 0.01f, a);
  if (focus > 0.01f) gfx_color(r, 0.08f, G_LOGO_LIGHT, G_LOGO_LIGHT,
                            G_LOGO_LIGHT + 0.004f, focus * a);

  // Logo straight on the card, WITHOUT A TILE in either state: it was the tile
  // that drew the "border" around the mark.
  { GfxRect cx = { x + 14.0f, y + 14.0f, 92.0f, 92.0f };
    drawLogo(c, cx, 80.0f, dark ? G_LOGO_ESC : G_LOGO_LIGHT, a); }

  // Name next to the logo, favorite marked with the star the font already has.
  { float tx = x + 120.0f, tw = r.w - 120.0f - 14.0f;
    if (dark) txt_block(TXT_PANEL_ITEM, c->name_str, 20, 21, 25, tx, y + 16.0f, tw, 30.0f, a, 2);
    else        txt_block(TXT_PANEL_ITEM, c->name_str, 240, 241, 245, tx, y + 16.0f, tw, 30.0f, a, 2);
    if (c->fav) {
      TxtLine s = txt_line(TXT_CAPTION, "\xe2\x98\x85", 255, 214, 90, 255);
      txt_draw_alpha(s, x + r.w - s.w - 14.0f, y + 14.0f, a);
    } }

  // NOW.
  { float ly = y + 118.0f;
    if (hasNow) {
      char h1[8], h2[8], track[40];
      fmtHour(ag.ini, h1, sizeof h1); fmtHour(ag.end_pos, h2, sizeof h2);
      snprintf(track, sizeof track, "%s %s\xe2\x80\x93%s", i18n("NOW"), h1, h2);
      { TxtLine l = dark ? txt_line_cut(TXT_MINI, track, 30, 50, 90, 255, r.w - 28.0f)
                            : txt_line_cut(TXT_MINI, track, 148, 200, 255, 255, r.w - 28.0f);
        txt_draw_alpha(l, x + 14.0f, ly, a); ly += l.h + 2.0f; }
      { int ct = dark ? 20 : 236;
        TxtLine l = txt_line_cut(TXT_CAPTION, ag.title_text, ct, ct + 1, ct + 6, 255,
                                   r.w - 28.0f);
        txt_draw_alpha(l, x + 14.0f, ly, a); }
      // Program bar: how much has already passed within its window.
      { float f = (ag.end_pos > ag.ini)
                  ? anim_clamp((float)(nowT - ag.ini) / (float)(ag.end_pos - ag.ini), 0.0f, 1.0f)
                  : 0.0f;
        GfxRect tr = { x + 14.0f, y + G_CARD_H - 52.0f, r.w - 28.0f, 4.0f };
        GfxRect an = { tr.x, tr.y, tr.w * f, tr.h };
        if (dark) { gfx_color(tr, 0.5f, 0, 0, 0, 0.18f * a);
                      gfx_color(an, 0.5f, 0.06f, 0.08f, 0.14f, a); }
        else        { gfx_color(tr, 0.5f, 1, 1, 1, 0.18f * a);
                      gfx_color(an, 0.5f, 0.36f, 0.64f, 1.0f, a); } }
    } else {
      TxtLine l = dark ? txt_line(TXT_MINI, i18n("LIVE"), 150, 30, 30, 255)
                          : txt_line(TXT_MINI, i18n("LIVE"), 255, 120, 120, 255);
      txt_draw_alpha(l, x + 14.0f, ly, a);
      ly += l.h + 2.0f;
      { int ct = dark ? 20 : 236;
        TxtLine t = txt_line_cut(TXT_CAPTION, c->name_str, ct, ct + 1, ct + 6, 255,
                                   r.w - 28.0f);
        txt_draw_alpha(t, x + 14.0f, ly, a); }
      { GfxRect tr = { x + 14.0f, y + G_CARD_H - 52.0f, r.w - 28.0f, 4.0f };
        if (dark) gfx_color(tr, 0.5f, 0, 0, 0, 0.14f * a);
        else        gfx_color(tr, 0.5f, 1, 1, 1, 0.10f * a); }
    } }

  // UP NEXT, on a single line.
  { char line[300];
    if (hasNext) {
      char h1[8]; fmtHour(px.ini, h1, sizeof h1);
      snprintf(line, sizeof line, "%s %s  \xc2\xb7  %s",
               i18n("Up next"), h1, px.title_text);
    } else {
      // -2 = channel without a real grid (the "24h" ones): it is not "loading", it is "has none".
      snprintf(line, sizeof line, "%s",
               epg == -2 ? i18n("No schedule")
               : epg >= 0 ? i18n("No upcoming programs")
                          : i18n("Loading schedule…"));
    }
    { int ct = dark ? 60 : 160;
      TxtLine l = txt_line_cut(TXT_MINI, line, ct, ct + 2, ct + 10, 255,
                                 r.w - 28.0f);
      txt_draw_alpha(l, x + 14.0f, y + G_CARD_H - 36.0f, a); } }
}

// --- "now" hero ---------------------------------------------------------------
// LIVE badge: red pill, white text. Returns the width, so the meta line can
// continue beside it.
static float badgeToLive(float x, float y, float a) {
  TxtLine t = txt_line(TXT_PG_LABEL, i18n("LIVE"), 255, 255, 255, 255);
  GfxRect r = { x, y, (float)t.w + 26.0f, 32.0f };
  gfx_color(r, 0.5f, 0.84f, 0.15f, 0.19f, a);
  txt_draw_alpha(t, r.x + 13.0f, r.y + (r.h - (float)t.h) * 0.5f, a);
  return r.w;
}

// Discreet label (category): translucent glass, secondary text. The category
// used to be loose BLUE text under the name, and competed with the title.
static float tag(const char *s, float x, float y, float maxW, float a) {
  TxtLine t;
  GfxRect r;
  if (!s || !s[0]) return 0.0f;
  t = txt_line_cut(TXT_DET_META2, s, 196, 198, 206, 255, maxW - 24.0f);
  r = (GfxRect){ x, y, (float)t.w + 24.0f, 34.0f };
  gfx_color(r, 0.5f, 1.0f, 1.0f, 1.0f, 0.085f * a);
  txt_draw_alpha(t, r.x + 12.0f, r.y + (r.h - (float)t.h) * 0.5f, a);
  return r.w;
}

// THE CHANNEL ADDON'S DESCRIPTION TEMPLATE, measured on the C9 (25/09/2026),
// in two forms:
//   "Categoria: HBO Qualidades: 4K, FHD, HD, SD 8 source2(s)"
//   "Categoria: Canais 24 Horas 1 source2(s)"
// The category is already a label in the hero and goes out; the qualities
// become badges; "8 source2(s)" becomes "8 fontes". What comes before
// "Categoria:" or after "source2(s)" stays in `resto`. With none of the three
// markers it is not the template: returns 0 and the text goes raw, like any description.
typedef struct { char q[6][8]; int nq; int sources; char rest[600]; } GDesc;
static void trim(char *s) {
  size_t n = strlen(s), i = 0;
  while (n && (s[n - 1] == ' ' || s[n - 1] == '\n')) s[--n] = 0;
  while (s[i] == ' ' || s[i] == '\n') i++;
  if (i) memmove(s, s + i, n - i + 1);
}
// "N source2(s)": returns the start of the number and puts the end of the label in *depois.
static const char *findSources(const char *d, int *n, const char **after) {
  const char *f = d;
  while ((f = strstr(f, " fonte")) != NULL) {
    const char *i = f;
    while (i > d && i[-1] >= '0' && i[-1] <= '9') i--;
    if (i < f && (i == d || i[-1] == ' ')) {
      const char *p = f + 6;
      if (!strncmp(p, "(s)", 3)) p += 3; else if (*p == 's') p++;
      *n = atoi(i); *after = p;
      return i;
    }
    f += 6;
  }
  return NULL;
}
static int descTemplate(const char *d, GDesc *o) {
  const char *qu = strstr(d, "Qualidades:"), *ca = strstr(d, "Categoria:");
  const char *fo, *endFo = NULL, *ini, *p, *end_pos = NULL;
  int nf = 0;
  size_t pre;
  memset(o, 0, sizeof *o);
  fo = findSources(d, &nf, &endFo);
  if (!qu && !ca && !fo) return 0;
  ini = d + strlen(d);
  if (ca && ca < ini) ini = ca;
  if (qu && qu < ini) ini = qu;
  if (fo && fo < ini) ini = fo;
  pre = (size_t)(ini - d);
  if (pre >= sizeof o->rest) pre = sizeof o->rest - 1;
  memcpy(o->rest, d, pre); o->rest[pre] = 0;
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
  if (fo) { o->sources = nf; end_pos = endFo; }
  trim(o->rest);
  if (end_pos && *end_pos) {
    char suf[600];
    size_t k = strlen(o->rest);
    snprintf(suf, sizeof suf, "%s", end_pos);
    trim(suf);
    if (suf[0]) snprintf(o->rest + k, sizeof o->rest - k, "%s%s", k ? " " : "", suf);
  }
  return 1;
}

// THE HERO: the focused channel's info card on the left and the 16:9 preview on the right.
//
// `tFocus` is the instant the focus points to: now, or the start of the window
// when the person advanced the grid with RIGHT — the hero shows the program
// that the focused cell shows, and not always the on-air one.
//
// WITHOUT A GRID (most channels: ~60% of FrostView does not match the XMLTV)
// the big title is the channel itself and the meta line says "Sem grade de
// programacao" (no program schedule). A clean state, instead of the pile of
// empty bars from before.
static void drawHero(float a, time_t nowT, time_t tFocus) {
  GChannel *c = lineItem(focusLin, focusCol);
  GfxRect pv = { G_PREVIEW_X, G_PREVIEW_Y, G_PREVIEW_W, G_PREVIEW_H };
  float radius = G_PREVIEW_RADIUS / G_PREVIEW_H;
  float ha = a * heroA;
  float x = G_INFO_X, w = G_INFO_W, y = G_HERO_Y;
  float nextY = G_HERO_Y + G_PREVIEW_H - 34.0f;
  float ar, ag, ab;
  int epg, has = 0, noAr = 0;
  EpgProg p;
  if (!c) return;
  settings_accent(&ar, &ag, &ab);
  epg = epgOf(c);
  has = epg >= 0 && epg_now(epg, tFocus, &p);
  noAr = has && p.ini <= nowT && nowT < p.end_pos;

  // PREVIEW. The video plane lives BEHIND the GL surface; the hole is what lets
  // it show (same mechanism as the player, see gfx_hole), with the corners of
  // the hero's radius. Full screen only: in the overlay the player is already
  // behind, and the video pipeline is a single one.
  //
  // The hole only opens when the pipeline has a frame (video_ready); before
  // that the plane is empty and punching early showed a BLACK rectangle. Until
  // then the video's place is a surface with the logo: the hero never changes shape.
  // While the player's window MOVES (shrinking from full screen), the hole is
  // the step's, drawn at the end of guide_draw — here only the surface remains.
  //
  // THE PREVIEW MAY BE OF ANOTHER CHANNEL than the focused one: with the on-air
  // channel adopted (previewStuck) it keeps playing while the person navigates.
  // The badge says which, and the placeholder logo is its.
  { GChannel *pc = previewId[0] ? channelById(previewId) : NULL;
    int session = is_open_f && !overlay && player_mini_no_guide_active();
    int walks = player_window_animating(NULL, NULL, NULL, NULL);
    if (!pc) pc = c;
  if (session && !walks && video_ready() && !player_loading()) {
    gfx_hole_radius(pv, radius);
    // 1.5 px hairline: the video reads as part of the interface, not as a hole.
    gfx_rect(pv, 0, GFX_RING, 0, 1.5f / pv.h, 0, radius, 1, 1, 1, 0.16f * a);
    // Badge over the video: opaque GL over the hole shows above the plane.
    { float sw = badgeToLive(pv.x + 20.0f, pv.y + pv.h - 52.0f, a);
      if (pc != c) {
        TxtLine t = txt_line_cut(TXT_PG_LABEL, pc->name_str, 245, 246, 250, 255, pv.w - sw - 80.0f);
        GfxRect r = { pv.x + 20.0f + sw + 8.0f, pv.y + pv.h - 52.0f, (float)t.w + 24.0f, 32.0f };
        gfx_color(r, 0.5f, 0.02f, 0.02f, 0.03f, 0.72f * a);
        txt_draw_alpha(t, r.x + 12.0f, r.y + (r.h - (float)t.h) * 0.5f, a);
      } }
  } else if (walks) {
    // shrinking: nothing here, the step's hole comes over everything
  } else {
    gfx_color(pv, radius, 0.078f, 0.080f, 0.088f, a);
    // A single light, very faint, in the highlight color: it takes away the empty-box look.
    gfx_light_corner(pv, radius, pv.w * 0.82f, -pv.h * 0.2f, pv.w * 0.85f,
                  ar, ag, ab, 0.10f * a);
    { GfxRect cx = { pv.x + (pv.w - 320.0f) * 0.5f, pv.y + (pv.h - 170.0f) * 0.5f - 12.0f,
                     320.0f, 170.0f };
      logoInBox(pc, cx, 300.0f, 150.0f, G_LOGO_LIGHT, pc == c ? ha : a); }
    // "Carregando" (loading) only while something is on the way: with no session
    // or request, saying "loading" would be lying forever.
    if ((session && player_loading()) || (is_open_f && !overlay && pedPreview)) {
      TxtLine t = txt_line(TXT_DET_META2, i18n("Loading channel…"), 160, 163, 172, 255);
      txt_draw_alpha(t, pv.x + (pv.w - (float)t.w) * 0.5f, pv.y + pv.h - 60.0f, a);
    }
  } }

  // CHANNEL LINE: logo, number, name and the category as a label. The number
  // is the position in the guide's order — the same one CH+/- walks (guide_zap).
  { GfxRect lx = { x, y, 112.0f, 64.0f };
    char num[16], cat[96];
    float tx = x + 132.0f, tw = w - 132.0f, ey;
    TxtLine n;
    snprintf(num, sizeof num, "%d", (int)(c - channels) + 1);
    snprintf(cat, sizeof cat, "%s", c->cat >= 0 ? i18n(cats[c->cat]) : "");
    logoInBox(c, lx, 112.0f, 60.0f, G_LOGO_LIGHT, ha);
    n = txt_line(TXT_DET_META2, num, 150, 153, 162, 255);
    if (has) {
      TxtLine t = txt_line_cut(TXT_CW_TITLE, c->name_str, 236, 237, 242, 255,
                                   tw - (float)n.w - 16.0f);
      txt_draw_alpha(n, tx, y + 2.0f + (float)(t.h - n.h) * 0.5f, ha);
      txt_draw_alpha(t, tx + (float)n.w + 14.0f, y, ha);
      ey = y + 34.0f;
    } else {
      // Without a program, the channel name becomes the big title right below; here
      // only the number and the category remain, centered on the logo's height.
      ey = y + 15.0f;
      txt_draw_alpha(n, tx, ey + (34.0f - (float)n.h) * 0.5f, ha);
      tx += (float)n.w + 16.0f;
    }
    tx += tag(cat, tx, ey, 320.0f, ha);
    if (c->fav) {
      TxtLine s = txt_line(TXT_DET_META2, "\xe2\x98\x85", 255, 214, 90, 255);
      txt_draw_alpha(s, tx + 12.0f, ey + (34.0f - (float)s.h) * 0.5f, ha);
    } }
  y += 64.0f + 30.0f;

  // TITLE: the program, or the channel when there is no program. 56 px on up to
  // two lines — the step above the channel name (28) is 2x, and the step below,
  // down to the meta line (25), is 2.2x: the card reads in three levels at a glance.
  y += txt_block(TXT_TITLE2, has ? p.title_text : c->name_str, 246, 247, 250,
                 x, y - 4.0f, w, 66.0f, ha, 2) + 10.0f;

  // META: badge + time range + time remaining, and the progress bar.
  { char meta[160], h1[8], h2[8];
    float mx = x;
    meta[0] = 0;
    if (has) {
      fmtHour(p.ini, h1, sizeof h1); fmtHour(p.end_pos, h2, sizeof h2);
      if (noAr) {
        int missing = (int)((p.end_pos - nowT + 59) / 60);
        char rest[64];
        snprintf(rest, sizeof rest, i18n("%d min left"), missing);
        snprintf(meta, sizeof meta, "%s \xe2\x80\x93 %s  \xc2\xb7  %s", h1, h2, rest);
      } else {
        int em = (int)((p.ini - nowT + 59) / 60);
        char when[64];
        snprintf(when, sizeof when, i18n("Starts in %d min"), em > 0 ? em : 0);
        snprintf(meta, sizeof meta, "%s \xe2\x80\x93 %s  \xc2\xb7  %s", h1, h2, when);
      }
    } else if (epg == -1) {
      snprintf(meta, sizeof meta, "%s", i18n("Loading schedule…"));
    } else if (epg == -2) {
      snprintf(meta, sizeof meta, "%s", i18n("No schedule"));
    }
    if (noAr || !has) mx += badgeToLive(x, y, ha) + 16.0f;
    if (meta[0]) {
      TxtLine t = txt_line_cut(TXT_DET_META, meta, 196, 198, 206, 255, x + w - mx);
      txt_draw_alpha(t, mx, y + (32.0f - (float)t.h) * 0.5f, ha);
    }
    y += 32.0f + 18.0f;
    // FUTURE PROGRAM: the line says what OK does here — remind, not watch — and
    // whether the reminder is already set.
    if (has && !noAr && p.ini > nowT) {
      int marked = reminder_find(c->id, p.ini, p.title_text) >= 0;
      TxtLine t = txt_line(TXT_DET_META, marked ? i18n("Reminder set  ·  OK cancels")
                                                   : i18n("OK reminds you when it starts"),
                             marked ? 236 : 196, marked ? 237 : 198, marked ? 242 : 206, 255);
      gfx_icon((GfxRect){ x, y + 2.0f, 26.0f, 26.0f }, "sino",
                marked ? ar : 0.75f, marked ? ag : 0.76f, marked ? ab : 0.80f, ha);
      txt_draw_alpha(t, x + 38.0f, y + (30.0f - (float)t.h) * 0.5f, ha);
      y += 30.0f + 18.0f;
    }
    if (noAr) {
      float f = (p.end_pos > p.ini)
                ? anim_clamp((float)(nowT - p.ini) / (float)(p.end_pos - p.ini), 0.0f, 1.0f)
                : 0.0f;
      GfxRect tr = { x, y, 440.0f, 4.0f };
      GfxRect an = { tr.x, tr.y, tr.w * f, tr.h };
      gfx_color(tr, 0.5f, 1, 1, 1, 0.14f * a);
      gfx_color(an, 0.5f, ar, ag, ab, a);
      y += 4.0f + 22.0f;
    } }

  // The channel's DESCRIPTION (this guide's XMLTV carries no program synopsis).
  // The addon's template ("Categoria: X Qualidades: 4K, FHD 8 source2(s)")
  // becomes quality badges and the source count; what is left over, or text
  // outside the template, goes as it came — at most three lines, and only the
  // ones that fit before the "A seguir" (Up next) line.
  // "Canal: <channel name>" (another addon, seen on the C9 on 25/09) says
  // nothing the channel line does not already say.
  { char echo[200];
    snprintf(echo, sizeof echo, "Canal: %s", c->name_str);
  if (c->desc[0] && strcmp(c->desc, echo)) {
    GDesc d;
    int template = descTemplate(c->desc, &d);
    const char *txt = template ? d.rest : c->desc;
    if (template && (d.nq > 0 || d.sources > 0)) {
      float bx = x;
      int k;
      for (k = 0; k < d.nq; k++) {
        TxtLine t = txt_line(TXT_PG_LABEL, d.q[k], 222, 224, 230, 255);
        GfxRect r = { bx, y, (float)t.w + 20.0f, 30.0f };
        gfx_color(r, 0.2f, 1, 1, 1, 0.06f * ha);
        gfx_rect(r, 0, GFX_RING, 0, 1.5f / r.h, 0, 0.2f, 1, 1, 1, 0.32f * ha);
        txt_draw_alpha(t, r.x + 10.0f, r.y + (r.h - (float)t.h) * 0.5f, ha);
        bx += r.w + 8.0f;
      }
      if (d.sources > 0) {
        char f[48];
        TxtLine t;
        if (d.sources == 1) snprintf(f, sizeof f, "%s", i18n("1 source"));
        else snprintf(f, sizeof f, i18n("%d sources"), d.sources);
        t = txt_line(TXT_DET_META2, f, 150, 153, 162, 255);
        txt_draw_alpha(t, bx + (d.nq ? 8.0f : 0.0f), y + (30.0f - (float)t.h) * 0.5f, ha);
      }
      y += 30.0f + 20.0f;
    }
    if (txt[0]) {
      int lines = (int)((nextY - 22.0f - y) / 34.0f);
      if (lines > 3) lines = 3;
      if (lines > 0)
        txt_block(TXT_DET_SIN, txt, 172, 175, 184, x, y, w, 34.0f, ha * 0.95f, lines);
    }
  } }

  // UP NEXT, anchored at the base of the hero (aligned with the preview's base).
  { EpgProg q;
    if (epg >= 0 && epg_next(epg, tFocus, 0, &q)) {
      char hh[8];
      TxtLine l = txt_line(TXT_PG_LABEL, i18n("UP NEXT"), 140, 143, 152, 255);
      TxtLine hr, tt;
      float lx = x;
      fmtHour(q.ini, hh, sizeof hh);
      gfx_color((GfxRect){ x, nextY - 18.0f, w, 1.0f }, 0.0f, 1, 1, 1, 0.08f * a);
      txt_draw_alpha(l, lx, nextY + (30.0f - (float)l.h) * 0.5f, ha);
      lx += (float)l.w + 20.0f;
      hr = txt_line(TXT_BODY, hh, 180, 183, 192, 255);
      txt_draw_alpha(hr, lx, nextY + (30.0f - (float)hr.h) * 0.5f, ha);
      lx += (float)hr.w + 14.0f;
      tt = txt_line_cut(TXT_BODY, q.title_text, 230, 231, 236, 255, x + w - lx);
      txt_draw_alpha(tt, lx, nextY + (30.0f - (float)tt.h) * 0.5f, ha);
    } else {
      // WITHOUT "UP NEXT", the hero's base says what OK does: the main action
      // written where the eye already is, instead of only on the help bar.
      TxtLine k = txt_line(TXT_PG_LABEL, i18n("OK"), 24, 25, 30, 255);
      TxtLine l = txt_line(TXT_BODY, i18n("Watch"), 222, 224, 230, 255);
      GfxRect kc = { x, nextY, (float)k.w + 24.0f, 30.0f };
      gfx_color(kc, 0.25f, 0.88f, 0.885f, 0.90f, ha);
      txt_draw_alpha(k, kc.x + 12.0f, kc.y + (kc.h - (float)k.h) * 0.5f, ha);
      txt_draw_alpha(l, kc.x + kc.w + 14.0f, nextY + (30.0f - (float)l.h) * 0.5f, ha);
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
static void drawPanelCategories(float a) {
  float e = catAnim, ar, ag, ab;
  float x0 = -G_CAT_W * 0.18f * (1.0f - e);   // desliza ~80 px enquanto aparece
  float ea = e * a;
  float areaH = G_CAT_BASE - G_CAT_TOP, maxY, above, below;
  int nl = nLines(), i, tf = settings_ink_focus();
  if (e < 0.01f || nl < 1) return;
  settings_accent(&ar, &ag, &ab);
  maxY = (float)nl * G_CAT_ROW - areaH;
  if (maxY < 0.0f) maxY = 0.0f;
  // How much list there is outside the area, above and below (0..1 of a row):
  // it is what turns on the fade of each edge.
  above  = catRol / G_CAT_ROW;          above  = above  < 0 ? 0 : (above  > 1 ? 1 : above);
  below = (maxY - catRol) / G_CAT_ROW; below = below < 0 ? 0 : (below > 1 ? 1 : below);
  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0.0f, 0, 0, 0, 0.62f * ea);
  // The panel extends 40 px past the top and bottom edges: the corners are off
  // screen and what is seen is a straight edge top to bottom. With the rounded
  // corner INSIDE the screen, the background showed through the corner.
  { GfxRect p = { x0 - 40.0f, -40.0f, G_CAT_W + 40.0f, NV_SCREEN_H + 80.0f };
    gfx_color(p, 28.0f / p.h, 0.070f, 0.072f, 0.080f, ea);
    gfx_light_corner(p, 28.0f / p.h, p.w * 0.30f, -p.w * 0.25f, p.w * 1.45f, ar, ag, ab, 0.06f * ea);
    gfx_rect(p, 0, GFX_RING, 0, 1.2f / p.h, 0, 28.0f / p.h, 1, 1, 1, 0.06f * ea); }
  // Title, rows and footer on the SAME text column (x0 + 56): before, the title
  // and the footer sat at 48 and the rows' text at 56, and the block's left
  // edge did not line up.
  { TxtLine t = txt_line(TXT_HEADLINE, i18n("Categories"), 242, 243, 247, 255);
    txt_draw_alpha(t, x0 + 56.0f, 60.0f, ea); }

  // The clip sits G_CAT_FADE/2 beyond the area: it is only a safety net, because
  // the row that would reach it is already at alpha 0.
  gfx_crop(0.0f, G_CAT_TOP - G_CAT_FADE * 0.5f, G_CAT_W,
              areaH + G_CAT_FADE);
  for (i = 0; i < nl; i++) {
    float y = G_CAT_TOP + (float)i * G_CAT_ROW - catRol;
    int foc = i == catFocus, current = i == focusLin;
    GfxRect r = { x0 + 32.0f, y, G_CAT_W - 56.0f, G_CAT_ROW - 8.0f };
    float ft, fb, la;
    char n[16];
    TxtLine tn, tc;
    // Top of the row against the top edge; base of the row against the bottom one.
    ft = anim_smooth((r.y - (G_CAT_TOP - G_CAT_FADE * 0.5f)) / G_CAT_FADE);
    fb = anim_smooth(((G_CAT_BASE + G_CAT_FADE * 0.5f) - (r.y + r.h)) / G_CAT_FADE);
    la = (1.0f - (1.0f - ft) * above) * (1.0f - (1.0f - fb) * below) * ea;
    if (la < 0.01f) continue;
    snprintf(n, sizeof n, "%d", lineN(i));
    if (foc) gfx_color(r, 12.0f / r.h, ar, ag, ab, la);
    else if (current) gfx_color(r, 12.0f / r.h, 1, 1, 1, 0.06f * la);
    // The current section's bar: 4x22 with a 2 px radius. With radius 0.5 (of the
    // height) on a 4 px rectangle the SDF came out as an oval grain stuck to the row's edge.
    if (current && !foc)
      gfx_color((GfxRect){ r.x + 10.0f, r.y + (r.h - 22.0f) * 0.5f, 4.0f, 22.0f }, 2.0f / 22.0f,
              ar, ag, ab, la);
    tc = foc ? txt_line(TXT_DET_META2, n, tf, tf, tf, 255)
             : txt_line(TXT_DET_META2, n, 140, 143, 152, 255);
    txt_draw_alpha(tc, r.x + r.w - 16.0f - (float)tc.w, r.y + (r.h - (float)tc.h) * 0.5f, la);
    { float nw = r.w - 24.0f - 16.0f - (float)tc.w - 16.0f;
      int cn = current ? 245 : 205;
      tn = foc ? txt_line_cut(TXT_BODY, lineName(i), tf, tf, tf, 255, nw)
               : txt_line_cut(TXT_BODY, lineName(i), cn, cn + 1, cn + 5 > 255 ? 255 : cn + 5, 255, nw);
      txt_draw_alpha(tn, r.x + 24.0f, r.y + (r.h - (float)tn.h) * 0.5f, la); }
  }
  gfx_no_crop();
  { TxtLine t = txt_line_cut(TXT_CAPTION, i18n("OK enters  ·  Back closes"),
                                 128, 130, 138, 255, G_CAT_W - 96.0f);
    txt_draw_alpha(t, x0 + 56.0f, NV_SCREEN_H - 60.0f, ea); }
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
// lives in the alpha and the color comes from here, which is gfx_icon's contract.
static void drawTwoPorts(float x, float y, float a) {
  const float CW = 470.0f, CH = 152.0f, GAP = 24.0f;
  const float AR = 104.0f;                /* strip of the arrow between the columns */
  float ac_r, ac_g, ac_b;
  float x2 = x + CW + AR;
  int i;
  settings_accent(&ac_r, &ac_g, &ac_b);

  for (i = 0; i < 2; i++) {
    float cy = y + (float)i * (CH + GAP);
    GfxRect c = { x, cy, CW, CH };
    const char *ic  = i ? "portal" : "addon";
    const char *ttl = i ? i18n("IPTV portal") : i18n("Channel addon");
    const char *sub = i ? i18n("Set up in Settings › Account")
                        : i18n("Installed on your account");
    /* TWO FIXED COLORS ON THE ORIGINS, and the highlight only on the destination.
       The accent is WHITE by default (see NV_COR_FOCO in layout.h), so painting
       everything with it would give no color at all in the configuration most
       people use. A blue and an amber tell the two doors apart at a glance,
       survive in every theme (none of them is blue or amber) and have plenty of
       contrast over #141414. */
    float go = i ? 1.00f : 0.51f, ig = i ? 0.78f : 0.71f, ib = i ? 0.44f : 1.00f;
    gfx_color(c, 0.12f, 1.0f, 1.0f, 1.0f, 0.05f * a);
    /* Disc behind the icon in the same color, very faded: it is what makes the
       icon look settled on the card instead of loose over it. */
    { GfxRect disk = { c.x + 30.0f, c.y + (CH - 72.0f) * 0.5f, 72.0f, 72.0f };
      gfx_color(disk, 0.5f, go, ig, ib, 0.14f * a); }
    { GfxRect gi = { c.x + 46.0f, c.y + (CH - 40.0f) * 0.5f, 40.0f, 40.0f };
      gfx_icon(gi, ic, go, ig, ib, a); }
    /* TXT_HEADLINE and not TXT_TITLE2: "Channel addon" overflowed the 340 usable
       px in the larger title and came out "Channel…". The two lines sit 56 px
       apart — TITULO2 at 52 touched the descender of the "g" on the line
       below. */
    { TxtLine t = txt_line_cut(TXT_HEADLINE, ttl, 240, 242, 248, 255,
                                   CW - 136.0f);
      txt_draw_alpha(t, c.x + 122.0f, c.y + 38.0f, a); }
    { TxtLine t = txt_line_cut(TXT_CAPTION, sub, 150, 153, 162, 255,
                                   CW - 136.0f);
      txt_draw_alpha(t, c.x + 122.0f, c.y + 94.0f, a * 0.95f); }

    /* THE ARROW IS A WHOLE FILE (fluxo.png), shaft and head together. Building
       the head with diagonal rectangles read as an "x" — gfx_color does not
       rotate, and a diagonal there becomes a staircase; and joining a gfx_color
       shaft with an icon head left a step at the joint. */
    { float sy = cy + CH * 0.5f;
      GfxRect f = { x + CW + 16.0f, sy - 12.0f, AR - 32.0f, 24.0f };
      gfx_icon(f, "fluxo", 1.0f, 1.0f, 1.0f, 0.42f * a); }
  }

  /* THE DESTINATION, tall enough to embrace the two origins: it is the figure
     that says "both fill the SAME screen", which is the whole information. */
  { float dh = CH * 2.0f + GAP;
    GfxRect d = { x2, y, CW - 90.0f, dh };
    gfx_color(d, 0.09f, 1.0f, 1.0f, 1.0f, 0.08f * a);
    { GfxRect disk = { d.x + (d.w - 104.0f) * 0.5f, y + dh * 0.5f - 112.0f,
                        104.0f, 104.0f };
      gfx_color(disk, 0.5f, ac_r, ac_g, ac_b, 0.12f * a); }
    { GfxRect gi = { d.x + (d.w - 56.0f) * 0.5f, y + dh * 0.5f - 88.0f,
                     56.0f, 56.0f };
      gfx_icon(gi, "menu_guide", ac_r, ac_g, ac_b, a); }
    { TxtLine t = txt_line(TXT_HEADLINE, i18n("TV Guide"), 240, 242, 248, 255);
      txt_draw_alpha(t, d.x + (d.w - t.w) * 0.5f, y + dh * 0.5f + 6.0f, a); }
    { TxtLine t = txt_line_cut(TXT_CAPTION,
          i18n("Both fill the same grid"), 150, 153, 162, 255, d.w - 36.0f);
      txt_draw_alpha(t, d.x + (d.w - t.w) * 0.5f, y + dh * 0.5f + 56.0f,
                         a * 0.95f); } }
}

// --- header: [Cards | List]  [Addons]  [Preview]  clock -------------
// CHIPS: translucent glass at rest, one step lighter when selected (current
// mode, preview on), and the FOCUS is a ring in the highlight color outside the
// chip — the poster ring's language (NV_RING_FOCUS), and not the light fill of
// the big pills. Filling a 40 px chip with white at the top of the screen was
// the "fat beige button" in the owner's photo.
//
// Cards | List is ONE segmented control: a single track, with the chosen
// segment highlighted inside it. Addons and Preview are loose chips.
//
// Returns the x where the chips start, so the subtitle does not go past it.
static float drawTop(float a) {
  const char *rot[G_TOP_N];
  float w[G_TOP_N], xs[G_TOP_N], x, ar, ag, ab, sec0;
  int i;
  rot[G_TOP_CATEGORIES] = i18n("Categories");
  rot[G_TOP_CARDS] = i18n("Cards");
  rot[G_TOP_LIST]   = i18n("List");
  rot[G_TOP_ADDONS]  = i18n("Add-ons");
  rot[G_TOP_PREVIEW] = previewOn ? i18n("Preview: on") : i18n("Preview: off");
  settings_accent(&ar, &ag, &ab);
  for (i = 0; i < G_TOP_N; i++)
    w[i] = (float)txt_line(TXT_PG_LABEL, rot[i], 255, 255, 255, 255).w
           + 2.0f * G_CHIP_PAD
           + (i == G_TOP_PREVIEW ? 20.0f : i == G_TOP_CATEGORIES ? 26.0f : 0.0f);

  // Clock on the right margin, at the height of the chips.
  { time_t tt = time(NULL); struct tm lt; char hour[8];
    TxtLine t;
    localtime_r(&tt, &lt); strftime(hour, sizeof hour, "%H:%M", &lt);
    t = txt_line(TXT_CALLOUT, hour, 236, 237, 242, 255);
    x = G_AREA_DIR - (float)t.w;
    txt_draw_alpha(t, x, G_TOP_Y + (G_TOP_H - (float)t.h) * 0.5f, a);
    x -= 36.0f; }

  // From right to left: Preview, Addons, and the segmented pair.
  for (i = G_TOP_N - 1; i >= 0; i--) {
    x -= w[i];
    xs[i] = x;
    x -= (i == G_TOP_LIST) ? 0.0f : 12.0f;
  }
  sec0 = xs[G_TOP_CARDS];
  // Trilho do controle segmentado.
  { GfxRect tr = { sec0, G_TOP_Y, w[G_TOP_CARDS] + w[G_TOP_LIST], G_TOP_H };
    gfx_color(tr, 0.5f, 1, 1, 1, 0.07f * a); }

  for (i = 0; i < G_TOP_N; i++) {
    float f = animTop[i];
    int sec = i == G_TOP_CARDS || i == G_TOP_LIST;
    int sel = i == G_TOP_PREVIEW ? previewOn
            : i == G_TOP_CATEGORIES ? catIsOpen != 0
            : sec ? ((i == G_TOP_LIST) == modeList) : 0;
    GfxRect r = { xs[i], G_TOP_Y, w[i], G_TOP_H };
    int ct;
    if (sec) {
      // Segment: only the chosen one has a surface, 3 px inside the track.
      if (sel) gfx_color((GfxRect){ r.x + 3.0f, r.y + 3.0f, r.w - 6.0f, r.h - 6.0f },
                       0.5f, 1, 1, 1, 0.17f * a);
    } else {
      gfx_color(r, 0.5f, 1, 1, 1, (sel ? 0.14f : 0.07f) * a);
    }
    if (f > 0.01f) {
      gfx_color(r, 0.5f, 1, 1, 1, 0.10f * f * a);
      gfx_ring_outside(r, 0.5f, 0.0f, 3.0f, ar, ag, ab, f * a);
    }
    ct = (f > 0.5f || sel) ? 245 : 168;
    { TxtLine t = txt_line(TXT_PG_LABEL, rot[i], ct, ct + 1, ct + 5 > 255 ? 255 : ct + 5, 255);
      float tx = r.x + (r.w - (float)t.w) * 0.5f;
      if (i == G_TOP_PREVIEW) {
        // State dot: green on, gray off. The text already says it, the dot is what is
        // read at a glance.
        GfxRect d = { r.x + G_CHIP_PAD, r.y + (r.h - 10.0f) * 0.5f, 10.0f, 10.0f };
        if (previewOn) gfx_color(d, 0.5f, 0.30f, 0.84f, 0.46f, a);
        else               gfx_color(d, 0.5f, 0.42f, 0.43f, 0.47f, a);
        tx = d.x + 20.0f;
      } else if (i == G_TOP_CATEGORIES) {
        // Three "list" strokes: the chip reads as a menu before the text.
        float c = (float)ct / 255.0f, gx = r.x + G_CHIP_PAD, gy = r.y + (r.h - 14.0f) * 0.5f;
        int k;
        for (k = 0; k < 3; k++)
          gfx_color((GfxRect){ gx, gy + 6.0f * (float)k, 16.0f, 2.0f }, 0.5f, c, c, c, a);
        tx = gx + 26.0f;
      }
      txt_draw_alpha(t, tx, r.y + (r.h - (float)t.h) * 0.5f, a); }
  }
  return xs[G_TOP_CATEGORIES];
}

// --- list mode ---------------------------------------------------------------------
// Start of the time window: the whole half hour before now, plus the offset
// requested with RIGHT. A ruler in half hours because that is how the TV grid
// has always been read; the eye already knows where to look.
static time_t windowIni(time_t nowT) {
  return (nowT / 1800) * 1800 + (time_t)windowDesl * 60;
}

// The instant the focus points to: now, or TEN MINUTES after the start of the
// window when it was advanced. The focused cell is the one of the program
// covering this instant. The ten minutes exist because the exact start of the
// window usually falls on the tail of the previous program (01:32-02:02 in a
// window that opens at 02:00), and the ring hugged a 20 px sliver.
static time_t instantFocus(time_t nowT) {
  if (!modeList || windowDesl <= 0) return nowT;
  return windowIni(nowT) + 10 * 60;
}

static void drawRulerEm(float a, time_t ini, float yR);
static void drawRuler(float a, time_t ini) { drawRulerEm(a, ini, G_TOP); }
static void drawRulerEm(float a, time_t ini, float yR) {
  float ppm = G_L_TRACK_W / (float)G_L_WINDOW_MIN;
  int i, n = G_L_WINDOW_MIN / G_L_STEP_MIN;
  for (i = 0; i < n; i++) {
    char h[8];
    float x = G_L_TRACK_X + (float)(i * G_L_STEP_MIN) * ppm;
    TxtLine t;
    fmtHour(ini + (time_t)i * G_L_STEP_MIN * 60, h, sizeof h);
    t = txt_line(TXT_DET_META2, h, 160, 163, 172, 255);
    // Label right next to the tick, as on the reference grids: the tick marks the
    // instant, the label reads together with it.
    txt_draw_alpha(t, x + 10.0f, yR + 2.0f, a);
    gfx_color((GfxRect){ x, yR + 4.0f, 1.0f, 30.0f }, 0.0f, 1, 1, 1, 0.20f * a);
    // Middle of the half hour: short tick.
    gfx_color((GfxRect){ x + 15.0f * ppm, yR + 26.0f, 1.0f, 8.0f }, 0.0f,
            1, 1, 1, 0.12f * a);
  }
  gfx_color((GfxRect){ G_AREA_X, yR + 34.0f, G_AREA_W, 1.0f }, 0.0f,
          1, 1, 1, 0.08f * a);
}

// Grid surfaces: warm grays in steps, from deepest to focused. Only four
// values, and in STEPS — a text color per frame would re-rasterize the line
// every frame (see ctxmenu.c); the surface may vary, the text may not.
#define G_SUP_COL      0.092f   // coluna do canal
#define G_SUP_COL_FOCUS 0.165f
#define G_SUP_FUTURE   0.108f
#define G_SUP_NO_AR    0.150f
#define G_SUP_FOCUS     0.235f

// A channel's row in list mode, in TWO PASSES: `passo` 0 paints the surfaces,
// 1 paints logo and text. Between the two guide_draw darkens the PAST (the
// strip before the "now" line) all at once, over the surfaces and under the
// text — the on-air program's title starts in the past and must stay legible.
//
// With `alvo`, returns the rectangle the focus ring must hug: the cell of the
// program at `tFocus`, or the whole "no grid" strip.
// Cell height: G_L_CEL on the grid, smaller on the mini guide strip.
static float gCel = G_L_CEL;
// The on-air channel gets the highlight-color bar in the column (only on the
// strip, where the focus may be far from it).
static const char *gIdNoAr = "";
static void drawLineList(GChannel *c, float y, int focused, float a,
                               time_t nowT, time_t ini, time_t tFocus,
                               int step, float nowX, GfxRect *target) {
  float h = gCel;
  float radiusC = 12.0f / h, radiusB = 10.0f / h;
  time_t endJ = ini + (time_t)G_L_WINDOW_MIN * 60;
  float ppm = G_L_TRACK_W / (float)G_L_WINDOW_MIN;
  GfxRect col = { G_AREA_X, y, G_L_COL, h };
  int epg = epgOf(c);

  if (step == 0) {
    float l = focused ? G_SUP_COL_FOCUS : G_SUP_COL;
    gfx_color(col, radiusC, l, l, l, a);   // NEUTRAL gray: no color cast
    if (gIdNoAr[0] && !strcmp(c->id, gIdNoAr)) {
      float ar, ag, ab;
      settings_accent(&ar, &ag, &ab);
      gfx_color((GfxRect){ col.x - 14.0f, col.y + (h - 28.0f) * 0.5f, 4.0f, 28.0f }, 0.5f,
              ar, ag, ab, a);
    }
  } else {
    char num[16];
    TxtLine n;
    int cn = focused ? 196 : 128;
    snprintf(num, sizeof num, "%d", (int)(c - channels) + 1);
    n = txt_line(TXT_DET_META2, num, cn, cn + 2, cn + 8, 255);
    // Number aligned to the RIGHT at 48 px: 1, 12 and 312 end in the same column,
    // as in the printed grid.
    txt_draw_alpha(n, G_AREA_X + 48.0f - (float)n.w, y + (h - (float)n.h) * 0.5f, a);
    { GfxRect cx = { G_AREA_X + 62.0f, y + 10.0f, 92.0f, h - 20.0f };
      logoInBox(c, cx, 84.0f, 42.0f, G_LOGO_LIGHT, a); }
    { float nx = G_AREA_X + 168.0f;
      float tw = G_L_COL - 168.0f - 16.0f - (c->fav ? 30.0f : 0.0f);
      int ct = focused ? 250 : 212, cb = ct + 4 > 255 ? 255 : ct + 4;
      // Name on UP TO TWO lines: "Canal Recortado HD" cut to "Canal…" does not say
      // which channel it is. One line when it fits, centered in the cell.
      TxtLine t = txt_line(TXT_CW_TITLE, c->name_str, ct, ct, cb, 255);
      if ((float)t.w <= tw)
        txt_draw_alpha(t, nx, y + (h - (float)t.h) * 0.5f, a);
      else
        txt_block(TXT_CW_TITLE, c->name_str, ct, ct, cb, nx, y + (h - 60.0f) * 0.5f - 2.0f,
                  tw, 30.0f, a, 2);
      if (c->fav) {
        TxtLine s = txt_line(TXT_DET_META2, "\xe2\x98\x85", 255, 214, 90, 255);
        txt_draw_alpha(s, G_AREA_X + G_L_COL - 16.0f - (float)s.w,
                           y + (h - (float)s.h) * 0.5f, a);
      } }
  }
  if (target) *target = col;

  if (epg >= 0) {
    EpgProg ps[16];
    int n = epg_track(epg, ini, endJ, ps, 16), k, drew = 0;
    if (n > 16) n = 16;
    for (k = 0; k < n; k++) {
      time_t i0 = ps[k].ini > ini ? ps[k].ini : ini;
      time_t i1 = ps[k].end_pos < endJ ? ps[k].end_pos : endJ;
      float x1 = G_L_TRACK_X + (float)(i0 - ini) / 60.0f * ppm;
      float x2 = G_L_TRACK_X + (float)(i1 - ini) / 60.0f * ppm;
      int current = ps[k].ini <= nowT && nowT < ps[k].end_pos;
      int foc = focused && ps[k].ini <= tFocus && tFocus < ps[k].end_pos;
      GfxRect b = { x1 + 3.0f, y, x2 - x1 - 6.0f, h };
      if (b.w < 6.0f) continue;
      drew = 1;
      if (foc && target) *target = b;
      if (step == 0) {
        float l = foc ? G_SUP_FOCUS : current ? G_SUP_NO_AR : G_SUP_FUTURE;
        if (focused && !foc) l += 0.018f;
        gfx_color(b, radiusB, l, l, l, a);
        continue;
      }
      // Label only where it fits: the house rule is to draw FEWER labels, never a
      // smaller font. Title above 64 px, time above 150.
      if (b.w > 64.0f) {
        int ct = foc ? 255 : current ? 238 : 204;
        // The title of a program that began before the window starts at its visible
        // edge. Text comes AFTER the past veil, so the on-air program's stays
        // light even when born before the now line.
        float tx = b.x + 14.0f;
        // Reminder BELL at the cell's right corner. A grid that changed the program's
        // time carries the reminder along (see reminder.h).
        int li = ps[k].ini > nowT ? reminder_find(c->id, ps[k].ini, ps[k].title_text) : -1;
        float bellW = li >= 0 && b.w > 64.0f ? 30.0f : 0.0f;
        TxtLine t = txt_line_cut(TXT_CW_TITLE, ps[k].title_text, ct, ct, ct, 255,
                                     b.x + b.w - 14.0f - tx - bellW);
        if (li >= 0) {
          float ar2, ag2, ab2;
          const Reminder *lm = reminder_item(li);
          if (lm->ini != ps[k].ini || lm->end_pos != ps[k].end_pos) reminder_adjust(li, ps[k].ini, ps[k].end_pos);
          settings_accent(&ar2, &ag2, &ab2);
          gfx_icon((GfxRect){ b.x + b.w - 34.0f, y + (h < 70.0f ? (h - 22.0f) * 0.5f : 10.0f),
                               22.0f, 22.0f }, "sino", ar2, ag2, ab2, a);
        }
        if (h < 70.0f) {
          // Short cell (strip): only the title, centered, and the bar of how much of
          // the on-air program has passed — the ruler above says the times.
          txt_draw_alpha(t, tx, y + (h - (float)t.h) * 0.5f - 2.0f, a);
          if (current && ps[k].end_pos > ps[k].ini) {
            float f = anim_clamp((float)(nowT - ps[k].ini) / (float)(ps[k].end_pos - ps[k].ini), 0.0f, 1.0f);
            float bw = b.w - 28.0f;
            gfx_color((GfxRect){ tx, y + h - 9.0f, bw, 3.0f }, 0.5f, 1, 1, 1, 0.16f * a);
            gfx_color((GfxRect){ tx, y + h - 9.0f, bw * f, 3.0f }, 0.5f, 1, 1, 1, 0.75f * a);
          }
        } else
        txt_draw_alpha(t, tx, y + 7.0f, a);
        if (b.w > 120.0f && h >= 70.0f) {
          char h1[8], h2[8], track[24];
          int cm = foc ? 200 : 146;
          TxtLine m;
          fmtHour(ps[k].ini, h1, sizeof h1); fmtHour(ps[k].end_pos, h2, sizeof h2);
          snprintf(track, sizeof track, "%s \xe2\x80\x93 %s", h1, h2);
          // A half time ("00:54 –…") informs nothing: whole or nothing.
          m = txt_line(TXT_DET_META2, track, cm, cm + 2, cm + 8, 255);
          if ((float)m.w <= b.x + b.w - 14.0f - tx)
            txt_draw_alpha(m, tx, y + 41.0f, a);
        }
      }
    }
    if (drew) return;
  }

  // NO GRID (or a grid that does not cover this window): ONE discreet cell on
  // the whole strip, with the phrase starting at the "now" line — and not the
  // row of empty gray bars that looked like a defect.
  { GfxRect b = { G_L_TRACK_X + 3.0f, y, G_L_TRACK_W - 6.0f, h };
    if (focused && target) *target = b;
    if (step == 0) {
      if (epg == -1) gfx_skeleton(b, radiusB, 0.095f, 0.097f, 0.105f, a);
      else {
        float l = focused ? 0.105f : 0.068f;
        gfx_color(b, radiusB, l, l, l, a);
      }
    } else {
      int ct = focused ? 176 : 118;
      const char *m = epg == -1 ? i18n("Loading schedule…")
                    : epg == -2 ? i18n("No schedule")
                                : i18n("No upcoming programs");
      float tx = nowX > b.x + 20.0f ? nowX + 18.0f : b.x + 20.0f;
      TxtLine t = txt_line_cut(TXT_DET_META, m, ct, ct + 2, ct + 8, 255,
                                   b.x + b.w - 20.0f - tx);
      txt_draw_alpha(t, tx, y + (h - (float)t.h) * 0.5f, a);
    } }
}

// --- painel de addons -------------------------------------------------------------
static void drawPanelAddons(float a) {
  float x = G_PA_X + G_PA_MARG, w = G_PA_W - 2.0f * G_PA_MARG;
  float ar, ag, ab, y0 = G_PA_LIST_Y;
  int n = paN, i;
  settings_accent(&ar, &ag, &ab);

  { GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
    gfx_color(screen, 0.0f, 0, 0, 0, 0.45f * a); }
  // FLOATING PANEL like Salvos and the side bar (21/09/2026): loose 24 px from
  // the top and the bottom, 28 px corners by the shorter side, translucent,
  // ONE diffuse light in the highlight color from the top-right corner, tied to
  // the corners (GFX_LIGHT). The full-screen veil above is already the first layer.
  { GfxRect p = { G_PA_X, 24.0f, G_PA_W, NV_SCREEN_H - 48.0f };
    gfx_color(p, 28.0f / G_PA_W, 0.055f, 0.058f, 0.068f, 0.94f * a);
    gfx_light_corner(p, 28.0f / G_PA_W, G_PA_W * 0.9f, -G_PA_W * 0.1f, G_PA_W * 0.65f, ar, ag, ab, 0.22f * a); }

  { TxtLine t = txt_line(TXT_HEADLINE, i18n("Channel add-ons"), 240, 242, 248, 255);
    txt_draw_alpha(t, x, 64.0f, a); }
  // WHILE THE GUIDE RELOADS BECAUSE OF A KEY HERE, the panel says so in place of
  // the hint. Installing or turning on an addon triggers the background reload
  // (panelApply) and without notice the person saw "Instalado" (Installed)
  // and no new channel, for seconds — owner's request on 18/09.
  if (paMoved && (threadLive || reloadPend)) {
    TxtLine t = txt_line(TXT_CAPTION, i18n("Updating the channel list…"), ar * 255, ag * 255, ab * 255, 255);
    txt_draw_alpha(t, x, 118.0f, a);
  } else
  txt_block(TXT_CAPTION,
            i18n("Turning an add-on on or off here applies to the whole app, not only the guide."),
            150, 153, 162, x, 118.0f, w, 28.0f, a, 2);

  gfx_crop(G_PA_X, y0 - 8.0f, G_PA_W, NV_SCREEN_H - 80.0f - y0 + 8.0f);

  { TxtLine t = txt_line(TXT_CAPTION, i18n("ON YOUR ACCOUNT"), 148, 200, 255, 255);
    txt_draw_alpha(t, x, y0 - paRol, a); }
  if (n == 0) {
    TxtLine t = txt_line(TXT_CAPTION, i18n("No channel add-ons in this account."), 150, 153, 162, 255);
    txt_draw_alpha(t, x, y0 + 36.0f - paRol, a);
  }
  for (i = 0; i < panelN(); i++) {
    float yi = y0 + paItemY(i) - paRol;
    GfxRect row = { x, yi, w, (i < n ? G_PA_ROW : G_PA_ROW_REC) - 8.0f };
    float radius = 12.0f / row.h;
    int f = i == paFocus;
    if (yi + row.h < y0 - 8.0f || yi > NV_SCREEN_H - 80.0f) continue;
    // Row at rest and focused row: the same ones as addons_ui.c. The focused one
    // gets the diffuse glow behind (0.9x the height of margin), the light of
    // the side menu's pills.
    gfx_color(row, radius, NV_COLOR_FOCUS_R, NV_COLOR_FOCUS_G, NV_COLOR_FOCUS_B, 0.34f * a);
    if (f) { GfxRect light = { row.x - row.h * 0.9f, row.y - row.h * 0.9f, row.w + row.h * 1.8f, row.h * 2.8f };
             gfx_rect(light, 0, GFX_SHADOW, 1.0f, 0, 0, 0.5f, ar, ag, ab, 0.35f * a); }
    if (f) gfx_color(row, radius, ar, ag, ab, a);
    if (i < n) {
      int ai = paIdx[i];
      int sc = knowsChannel(addons_base(ai));
      int on = addons_active(ai);
      const char *sub = sc == 1 ? i18n("Provides channels")
                      : sc == 0 ? i18n("No channel catalog")
                      : (threadLive || reloadPend) ? i18n("Loading channels…")
                                : i18n("Not checked by the guide yet");
      GfxRect pill = { x + w - 24.0f - 136.0f, yi + (row.h - 40.0f) * 0.5f, 136.0f, 40.0f };
      float txtW = pill.x - 24.0f - (x + 24.0f);
      { int tf = settings_ink_focus();
        TxtLine t = f ? txt_line_cut(TXT_BODY, addons_name(ai), tf, tf, tf, 255, txtW)
                       : txt_line_cut(TXT_BODY, addons_name(ai), 240, 241, 245, 255, txtW);
        txt_draw_alpha(t, x + 24.0f, yi + 12.0f, a); }
      { TxtLine t = f ? txt_line_cut(TXT_CAPTION, sub, 60, 62, 70, 255, txtW)
                       : txt_line_cut(TXT_CAPTION, sub, 150, 153, 162, 255, txtW);
        txt_draw_alpha(t, x + 24.0f, yi + 48.0f, a); }
      // ON = filled pill; OFF = just the ring. Fill is what the app uses for "it is
      // this one", and the ring is what is left for "it could be" — without
      // inventing a phone-style switch that cannot be read at 3 m.
      if (on) {
        if (f) gfx_color(pill, 0.5f, 0.11f, 0.115f, 0.13f, a);
        else   gfx_color(pill, 0.5f, 0.86f, 0.865f, 0.88f, a);
        { TxtLine t = f ? txt_line(TXT_CAPTION, i18n("On"), 240, 241, 245, 255)
                         : txt_line(TXT_CAPTION, i18n("On"), 20, 21, 25, 255);
          txt_draw_alpha(t, pill.x + (pill.w - t.w) * 0.5f, pill.y + (pill.h - t.h) * 0.5f, a); }
      } else {
        float c = f ? 0.12f : 0.72f;
        gfx_rect(pill, 0, GFX_RING, 0, 0.05f, 0, 0.5f, c, c, c + 0.02f, 0.9f * a);
        { TxtLine t = f ? txt_line(TXT_CAPTION, i18n("Off"), 40, 42, 50, 255)
                         : txt_line(TXT_CAPTION, i18n("Off"), 190, 192, 200, 255);
          txt_draw_alpha(t, pill.x + (pill.w - t.w) * 0.5f, pill.y + (pill.h - t.h) * 0.5f, a); }
      }
    } else {
      const GRec *rc = &rec[i - n];
      int inst = recInstalled(rc);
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
      int highlight = (i - n == 0);
      TxtLine badge = txt_line(TXT_CAPTION2, i18n("Spotlight"), 20, 21, 25, 255);
      float badgeW = highlight ? badge.w + 20.0f : 0.0f;
      { float nameW = txtW - (highlight ? badgeW + 12.0f : 0.0f);
        TxtLine t = f ? txt_line_cut(TXT_BODY, rc->name_str, settings_ink_focus(), settings_ink_focus(), settings_ink_focus(), 255, nameW)
                       : txt_line_cut(TXT_BODY, rc->name_str, 240, 241, 245, 255, nameW);
        txt_draw_alpha(t, x + 24.0f, yi + 12.0f, a);
        if (highlight) {
          GfxRect d = { x + 24.0f + t.w + 12.0f, yi + 12.0f + (t.h - 26.0f) * 0.5f, badgeW, 26.0f };
          if (f) gfx_color(d, 0.5f, 0.11f, 0.115f, 0.13f, a);
          else   gfx_color(d, 0.5f, ar, ag, ab, a);
          { TxtLine t2 = f ? txt_line(TXT_CAPTION2, i18n("Spotlight"), 240, 241, 245, 255) : badge;
            txt_draw_alpha(t2, d.x + 10.0f, d.y + (d.h - t2.h) * 0.5f, a); }
        } }
      if (paError == i) {
        const char *m = paErrorFull ? i18n("No room: the account already has the maximum number of add-ons")
                                    : i18n("Could not install");
        TxtLine t = txt_line_cut(TXT_CAPTION, m, 237, 77, 77, 255, txtW);
        txt_draw_alpha(t, x + 24.0f, yi + 48.0f, a);
      } else if (rc->desc[0]) {
        // In English it uses the fourth column if it exists; otherwise the Portuguese
        // one, which is better than an empty line.
        const char *desc = (settings_lang_english() && rc->descEn[0]) ? rc->descEn : rc->desc;
        if (f) txt_block(TXT_CAPTION, desc, 60, 62, 70,     x + 24.0f, yi + 46.0f, txtW, 27.0f, a, 2);
        else   txt_block(TXT_CAPTION, desc, 150, 153, 162,  x + 24.0f, yi + 46.0f, txtW, 27.0f, a, 2);
      }
      if (inst) {
        TxtLine t = f ? txt_line(TXT_CAPTION, i18n("Installed"), settings_ink_focus2(), settings_ink_focus2(), settings_ink_focus2(), 255)
                       : txt_line(TXT_CAPTION, i18n("Installed"), 150, 153, 162, 255);
        txt_draw_alpha(t, pill.x + pill.w - t.w, pill.y + (pill.h - t.h) * 0.5f, a);
      } else {
        float c = f ? settings_ink_focus() / 255.0f : 0.72f;
        gfx_rect(pill, 0, GFX_RING, 0, 0.05f, 0, 0.5f, c, c, c + 0.02f, 0.9f * a);
        { TxtLine t = f ? txt_line(TXT_CAPTION, i18n("Install"), settings_ink_focus(), settings_ink_focus(), settings_ink_focus(), 255)
                         : txt_line(TXT_CAPTION, i18n("Install"), 240, 241, 245, 255);
          txt_draw_alpha(t, pill.x + (pill.w - t.w) * 0.5f, pill.y + (pill.h - t.h) * 0.5f, a); }
      }
    }
  }
  if (nRec > 0) {
    float yr = y0 + 36.0f + (float)n * G_PA_ROW + 28.0f - paRol;
    TxtLine t = txt_line(TXT_CAPTION, i18n("SUGGESTED BY THE APP'S PUBLISHER"), 148, 200, 255, 255);
    txt_draw_alpha(t, x, yr, a);
    // The premise, on screen and not just in the comment: whoever reads
    // "suggestions" has the right to know there is no ranking behind them.
    txt_block(TXT_CAPTION,
              i18n("A hand-kept list. Not a ranking: there is no public measure of Stremio add-on popularity."),
              150, 153, 162, x, yr + 30.0f, w, 28.0f, a, 2);
  }
  gfx_no_crop();

  { TxtLine t = txt_line_cut(TXT_CAPTION,
        i18n("OK turns on, off or installs  ·  Back returns to the guide"),
        140, 142, 150, 255, w);
    txt_draw_alpha(t, x, NV_SCREEN_H - 54.0f, a); }
}

// The sliding ring. `alvo` in CONTENT coordinates (y + scroll): the spring
// chases the target with the draw clock's dt, and the scroll is subtracted only
// at paint time — scrolling the grid does not make the ring "run after" the cell.
static void drawRingFocus(float a, Uint32 now, float rol) {
  float dt, ar, ag, ab;
  GfxRect r;
  if (!focusRingHas) { focusRingOk = 0; return; }
  dt = focusRingTick ? (float)(now - focusRingTick) / 1000.0f : 0.0f;
  if (dt < 0.0f) dt = 0.0f;
  if (dt > 0.05f) dt = 0.05f;
  focusRingTick = now;
  if (!focusRingOk || fabsf(focusRingTarget.y - focusRing.y) > 3.0f * G_L_ROW) {
    focusRing = focusRingTarget; focusRingOk = 1;
  } else {
    // 20/s: ~150 ms to 95% — a little slower than the poster ring, which
    // JUMPS; here the slide is what says which cell the focus came from.
    focusRing.x = anim_spring(focusRing.x, focusRingTarget.x, dt, 20.0f);
    focusRing.y = anim_spring(focusRing.y, focusRingTarget.y, dt, 20.0f);
    focusRing.w = anim_spring(focusRing.w, focusRingTarget.w, dt, 20.0f);
    focusRing.h = anim_spring(focusRing.h, focusRingTarget.h, dt, 20.0f);
  }
  settings_accent(&ar, &ag, &ab);
  // Ring OUTSIDE the cell, hugging it: 3 px stroke (3/4 of NV_RING_FOCUS),
  // concentric with the cell's 10 px corner (radiusB).
  r = (GfxRect){ focusRing.x, focusRing.y - rol, focusRing.w, focusRing.h };
  if (r.h > 0.0f)
    gfx_ring_outside(r, 10.0f / r.h, 0.0f, NV_RING_FOCUS * 0.75f, ar, ag, ab, a);
}

// --- the mini guide strip ------------------------------------------------------
#define G_B_LINES   5
#define G_B_ROW     66.0f
#define G_B_CEL     58.0f

// The neighbor of (l, c) in list order, crossing categories. 0 when there is none.
static int neighborList(int *l, int *c, int dir) {
  if (dir > 0) {
    if (*c + 1 < lineN(*l)) { (*c)++; return 1; }
    { int k = *l + 1;
      while (k < nLines() && lineN(k) < 1) k++;
      if (k >= nLines()) return 0;
      *l = k; *c = 0; return 1; }
  }
  if (*c > 0) { (*c)--; return 1; }
  { int k = *l - 1;
    while (k >= 0 && lineN(k) < 1) k--;
    if (k < 0) return 0;
    *l = k; *c = lineN(k) - 1; return 1; }
}

// THE STRIP: the bottom of the screen (~41% of the height) over the video,
// which stays full screen and untouched (no video_window here). Dark gradient
// from the bottom up, the half-hour ruler and five channels — the focused one
// in the middle whenever possible, two on each side. The on-air channel has
// the bar in the highlight color.
static void drawBand(float a, Uint32 now) {
  time_t nowT = time(NULL);
  time_t ini = windowIni(nowT);
  time_t tFocus = windowDesl > 0 ? ini + 10 * 60 : nowT;
  float top = NV_SCREEN_H - 36.0f - (float)G_B_LINES * G_B_ROW - 42.0f - 44.0f;
  float yR = top + 44.0f, y0 = yR + 42.0f, endY = y0 + (float)G_B_LINES * G_B_ROW - 8.0f;
  int ll[G_B_LINES], cc[G_B_LINES], n = 0, k, step, rose = 0;
  int nowVis = nowT >= ini && nowT < ini + (time_t)G_L_WINDOW_MIN * 60;
  float nowX = nowVis ? G_L_TRACK_X + (float)(nowT - ini) / 60.0f
                            * (G_L_TRACK_W / (float)G_L_WINDOW_MIN) : 0.0f;
  float ar, ag, ab;
  if (nLines() < 1 || !lineItem(focusLin, focusCol)) return;
  settings_accent(&ar, &ag, &ab);

  // Gradient: eight non-overlapping bands, alpha rising on a curve. Half a
  // screen of fill, once only.
  { float y = top - 160.0f, hh = (NV_SCREEN_H - y) / 8.0f;
    for (k = 0; k < 8; k++) {
      float t = (float)(k + 1) / 8.0f;
      gfx_color((GfxRect){ 0.0f, y + hh * (float)k, NV_SCREEN_W, hh + 1.0f }, 0.0f,
              0.02f, 0.02f, 0.025f, (0.10f + 0.84f * t * t) * a);
    } }

  // Who gets in: goes up to two from the focus and completes going down.
  { int l = focusLin, c = focusCol;
    while (rose < 2 && neighborList(&l, &c, -1)) rose++;
    ll[0] = l; cc[0] = c; n = 1;
    while (n < G_B_LINES && neighborList(&l, &c, 1)) { ll[n] = l; cc[n] = c; n++; }
    // At the end of the list rows are missing below: goes up more so the strip fills.
    while (n < G_B_LINES) {
      int l2 = ll[0], c2 = cc[0];
      if (!neighborList(&l2, &c2, -1)) break;
      memmove(ll + 1, ll, sizeof(int) * (size_t)n); memmove(cc + 1, cc, sizeof(int) * (size_t)n);
      ll[0] = l2; cc[0] = c2; n++;
    } }

  { TxtLine t = txt_line(TXT_PG_LABEL, i18n("Channel guide"), 200, 202, 210, 255);
    TxtLine d = txt_line(TXT_CAPTION,
        i18n("OK switches channel  ·  Blue: full guide  ·  Back closes"), 150, 153, 162, 255);
    txt_draw_alpha(t, G_AREA_X, top + 6.0f, a);
    txt_draw_alpha(d, G_AREA_DIR - (float)d.w, top + 6.0f, a); }
  drawRulerEm(a, ini, yR);

  gCel = G_B_CEL;
  gIdNoAr = player_id_channel();
  focusRingHas = 0;
  for (step = 0; step < 2; step++) {
    for (k = 0; k < n; k++) {
      int foc = ll[k] == focusLin && cc[k] == focusCol;
      GfxRect target;
      float y = y0 + (float)k * G_B_ROW;
      drawLineList(lineItem(ll[k], cc[k]), y, foc, a, nowT, ini, tFocus,
                         step, nowX, foc ? &target : NULL);
      if (foc && step == 0) { focusRingTarget = target; focusRingHas = 1; }
    }
    if (step == 0 && nowVis) {
      if (nowX > G_L_TRACK_X)
        gfx_color((GfxRect){ G_L_TRACK_X, y0 - 4.0f, nowX - G_L_TRACK_X, endY - y0 + 8.0f },
                0.0f, 0.02f, 0.02f, 0.025f, 0.45f * a);
      gfx_color((GfxRect){ nowX - 1.0f, yR + 30.0f, 2.0f, endY - yR - 26.0f }, 0.0f,
              ar, ag, ab, 0.85f * a);
    }
  }
  gCel = G_L_CEL;
  gIdNoAr = "";
  drawRingFocus(a, now, 0.0f);
  if (nowVis) {
    char hour[8];
    int tf = settings_ink_focus();
    TxtLine t;
    GfxRect pl;
    fmtHour(nowT, hour, sizeof hour);
    t = txt_line(TXT_PG_LABEL, hour, tf, tf, tf, 255);
    pl = (GfxRect){ nowX - ((float)t.w + 20.0f) * 0.5f, yR + 1.0f, (float)t.w + 20.0f, 30.0f };
    gfx_color(pl, 0.5f, ar, ag, ab, a);
    txt_draw_alpha(t, pl.x + 10.0f, pl.y + (pl.h - (float)t.h) * 0.5f, a);
  }
}

void guide_overlay_draw(Uint32 now) { if (guide_overlay_shows()) drawBand(bandA, now); }

void guide_draw(Uint32 now) {
  time_t nowT = time(NULL);
  time_t tFocus = instantFocus(nowT);
  float a = entry;
  int l, i, hasLines;
  if (a < 0.01f || overlay || (!guide_visible() && !gone)) return;
  hasLines = (state == G_READY || state == G_DOWNLOADING) && nLines() > 0;

  // Background: opaque on full screen, almost opaque on the overlay (the video
  // keeps playing behind — the movement is seen at the edges, which is what
  // says "the TV has not stopped").
  { GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
    gfx_color(screen, 0.0f, NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B,
            overlay ? 0.94f * a : a); }

  // Header on a single line: title and count on the left, chips and clock on
  // the right. It was a 56 px title with the subtitle below — 90 px of height
  // that now belong to the hero.
  { float chipsX = drawTop(a);
    char sub[160];
    TxtLine t = txt_line(TXT_HEADLINE,
                           overlay ? i18n("Channel guide") : i18n("TV Guide"),
                           242, 243, 247, 255);
    float sx = G_AREA_X + (float)t.w + 24.0f;
    txt_draw_alpha(t, G_AREA_X, G_TOP_Y + (G_TOP_H - (float)t.h) * 0.5f, a);
    if (state == G_DOWNLOADING && nChannels > 0)   // cache list on screen, network behind
      snprintf(sub, sizeof sub, i18n("%d channels · %d categories · updating…"), nChannels, nCats);
    else if (state == G_DOWNLOADING)
      snprintf(sub, sizeof sub, "%s", i18n("Loading channels…"));
    else if (failures && !nChannels)
      snprintf(sub, sizeof sub, "%s",
               i18n("The channel addons did not answer."));
    else if (xtCrash && !nChannels)
      snprintf(sub, sizeof sub, "%s", xtCrash == XT_REFUSED
               ? i18n("Xtream rejected the username and password.")
               : i18n("The Xtream list didn't answer."));
    else if (state == G_FAILED || (sourcesOk && !nSources2))
      snprintf(sub, sizeof sub, "%s",
               i18n("No channels: no channel addon and no IPTV portal."));
    // The Xtream failure takes the place of the simple count, and only it: the
    // addons' channels stay on screen and work, what is missing is the portal.
    else if (xtCrash == XT_NO_REPLY)
      snprintf(sub, sizeof sub, i18n("%d channels · %d categories · the Xtream list didn't answer"),
               nChannels, nCats);
    else if (xtCrash == XT_REFUSED)
      snprintf(sub, sizeof sub, i18n("%d channels · %d categories · Xtream rejected the username and password"),
               nChannels, nCats);
    else
      snprintf(sub, sizeof sub, i18n("%d channels · %d categories · hold %s to jump sections"),
               nChannels, nCats, "\xe2\x86\x91\xe2\x86\x93");
    { TxtLine st = txt_line_cut(TXT_DET_META2, sub, 150, 153, 162, 255,
                                    chipsX - 40.0f - sx);
      txt_draw_alpha(st, sx, G_TOP_Y + (G_TOP_H - (float)st.h) * 0.5f + 2.0f, a); } }

  if (hasLines) drawHero(a, nowT, tFocus);

  // Channel rows. G_DOWNLOADING with published rows is the RELOAD requested by the
  // addons panel: the old list stays on screen until the new one arrives,
  // instead of vanishing for seconds (the subtitle already says "Carregando canais…" (Loading channels…)).
  focusRingHas = 0;
  if (modeList && hasLines) {
    time_t ini = windowIni(nowT);
    int nowVis = nowT >= ini && nowT < ini + (time_t)G_L_WINDOW_MIN * 60;
    float nowX = nowVis ? G_L_TRACK_X + (float)(nowT - ini) / 60.0f
                              * (G_L_TRACK_W / (float)G_L_WINDOW_MIN)
                            : 0.0f;
    // Where the grid ENDS on screen: the now line and the veil do not go below
    // the last channel when the list is short.
    float endY = G_L_TOP - rolL + listHeight();
    int moreBelow = endY > G_L_BASE + 1.0f, moreAbove = rolL > 1.0f;
    int step;
    float ar, ag, ab;
    settings_accent(&ar, &ag, &ab);
    if (endY > G_L_BASE) endY = G_L_BASE;
    drawRuler(a, ini);
    gfx_crop(0.0f, G_L_TOP - 8.0f, NV_SCREEN_W, G_L_BASE - G_L_TOP + 8.0f);
    for (step = 0; step < 2; step++) {
      float y = G_L_TOP - rolL;
      for (l = 0; l < nLines(); l++) {
        int n = lineN(l);
        float dim = 1.0f;
        float block = G_L_HEAD + (float)n * G_L_ROW;
        if (y > G_L_BASE) break;
        if (y + block < G_L_TOP - 8.0f) { y += block; continue; }
        // DISCREET category header: 22 px in gray. The category is the list's
        // context, not a title — what rules the screen is the hero.
        if (step == 1) {
          char cab[140];
          int at = 0;
          TxtLine t;
          snprintf(cab, sizeof cab, "%s  \xc2\xb7  %d", lineName(l), n);
          t = txt_line_cut(TXT_PG_LABEL, cab, at ? 255 : 150, at ? 255 : 153,
                              at ? 255 : 162, 255, G_L_COL);
          txt_draw_alpha(t, G_AREA_X + 4.0f, y + G_L_HEAD - 12.0f - (float)t.h, a * dim);
        }
        y += G_L_HEAD;
        for (i = 0; i < n; i++, y += G_L_ROW) {
          int foc = l == focusLin && i == focusCol && !focusTop;
          GfxRect target;
          if (y + G_L_ROW < G_L_TOP - 8.0f || y > G_L_BASE) continue;
          drawLineList(lineItem(l, i), y, foc, a * dim, nowT, ini, tFocus,
                             step, nowX, foc ? &target : NULL);
          if (foc && step == 0) {
            focusRingTarget = target; focusRingTarget.y += rolL; focusRingHas = 1;
          }
        }
      }
      // THE PAST, between the two passes: a veil in the background color from the
      // strip's edge to the now line, over the surfaces and under the text. A
      // single draw for the whole grid. The now line goes along, also under
      // the text: on top, it struck through the on-air program's title right
      // in the middle.
      if (step == 0 && nowVis) {
        if (nowX > G_L_TRACK_X)
          gfx_color((GfxRect){ G_L_TRACK_X, G_L_TOP - 8.0f, nowX - G_L_TRACK_X,
                             endY - G_L_TOP + 8.0f }, 0.0f,
                  NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, 0.50f * a);
        gfx_color((GfxRect){ nowX - 1.0f, G_L_TOP - 8.0f, 2.0f, endY - G_L_TOP + 8.0f },
                0.0f, ar, ag, ab, 0.85f * a);
      }
    }
    drawRingFocus(a, now, rolL);
    // The grid FADES at the edges instead of being cut with a knife, and only on
    // the side where there are more channels: three bands in the background
    // color, 12 px each. They are three small rectangles per edge, not a screen gradient.
    { int k;
      float fa = (overlay ? 0.94f : 1.0f) * a;
      for (k = 0; k < 3; k++) {
        float al = (0.25f + 0.25f * (float)k) * fa;
        if (moreBelow)
          gfx_color((GfxRect){ 0.0f, G_L_BASE - G_L_FADE + 12.0f * (float)k, NV_SCREEN_W, 12.0f },
                  0.0f, NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, al);
        if (moreAbove)
          gfx_color((GfxRect){ 0.0f, G_L_TOP - 8.0f + G_L_FADE - 12.0f * (float)(k + 1),
                             NV_SCREEN_W, 12.0f },
                  0.0f, NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, al);
      } }
    gfx_no_crop();
    // The head of the "now" line: the time in a pill on the ruler.
    if (nowVis) {
      char hour[8];
      TxtLine t;
      GfxRect pl;
      int tf = settings_ink_focus();
      gfx_color((GfxRect){ nowX - 1.0f, G_TOP + 30.0f, 2.0f, G_L_TOP - 8.0f - G_TOP - 30.0f },
              0.0f, ar, ag, ab, 0.85f * a);
      fmtHour(nowT, hour, sizeof hour);
      t = txt_line(TXT_PG_LABEL, hour, tf, tf, tf, 255);
      pl = (GfxRect){ nowX - ((float)t.w + 20.0f) * 0.5f, G_TOP + 1.0f,
                      (float)t.w + 20.0f, 30.0f };
      gfx_color(pl, 0.5f, ar, ag, ab, a);
      txt_draw_alpha(t, pl.x + 10.0f, pl.y + (pl.h - (float)t.h) * 0.5f, a);
    }

  } else if (hasLines) {
    gfx_crop(0.0f, G_TOP - 8.0f, NV_SCREEN_W, G_L_BASE - G_TOP + 8.0f);
    for (l = 0; l < nLines(); l++) {
      float y = G_TOP + (float)l * G_STEP_Y - rolY;
      int n = lineN(l);
      float dim = 1.0f;
      if (y > G_L_BASE || y + G_STEP_Y < G_TOP - 8.0f) continue;
      { char cab[140];
        snprintf(cab, sizeof cab, "%s  \xc2\xb7  %d", lineName(l), n);
        TxtLine t = txt_line_cut(TXT_ROW_TITLE, cab,
                                   220, 221, 224, 255,
                                   G_AREA_W);
        txt_draw_alpha(t, G_AREA_X, y, a * dim); }
      { float x = G_AREA_X - rolX[l];
        for (i = 0; i < n; i++, x += G_CARD_W + G_GAP_X) {
          if (x + G_CARD_W < 0.0f || x > NV_SCREEN_W) continue;
          drawCard(lineItem(l, i), x, y + G_HEAD_H,
                       l == focusLin && i == focusCol ? 1.0f : 0.0f,
                       a * dim, nowT);
        } }
    }
    gfx_no_crop();

  } else if (state == G_FAILED || (sourcesOk && !nSources2 && state != G_DOWNLOADING)) {
    // TWO SENTENCES, and the difference between them is the difference between
    // accusing the person and telling what happened. `falhas` says someone was
    // tried and did not answer; without it, the empty list really is a missing addon.
    // TWO DOORS, and the message must cite both. It said only "install a
    // channel addon" since the guide exists; with the IPTV portal coming in
    // through the same screen, whoever configured a portal and saw no channel
    // would read a sentence about something else — and whoever has no addon
    // does not even know the second door exists.
    const char *msg = xtCrash == XT_NO_REPLY
      ? i18n("The Xtream channel list is not answering right now. The guide retries every 10 seconds while this screen is open.")
      : xtCrash == XT_REFUSED
      ? i18n("Xtream rejected the username and password. Check them in Settings › Account.")
      : failures
      ? i18n("The channel addons on this account are not answering right now. The guide retries every 10 seconds while this screen is open.")
      : i18n("The guide fills up two ways: a channel addon (FrostView TV, for one) installed on the account, or an IPTV portal set up in Settings › Account.");
    float msgY = 300.0f;
    // THE DRAWING ONLY IN THE "MISSING SOURCE" CASE, and not in "did not answer".
    //
    // It explains WHERE channels come from — a useful answer for someone who has
    // neither of the two doors, and no answer at all for someone with an addon
    // that is down this minute. There the sentence already says everything, and
    // a diagram on top of it would be decoration getting in the way of reading.
    if (!failures && !xtCrash) {
      // ALIGNED TO THE MARGIN, and not centered: the screen reads as a column,
      // aligned with the header's title.
      drawTwoPorts(G_AREA_X, 196.0f, a);
      msgY = 560.0f;
    }
    TxtLine t = txt_line_cut(TXT_BODY, msg, 200, 202, 210, 255,
                                 NV_SCREEN_W - 2 * NV_MARGIN_X);
    txt_draw_alpha(t, G_AREA_X, msgY, a);
  }

  // (The categories drawer comes after the help bar, over everything.)

  // Help bar — the answer to "explain in the component how to open the
  // overlay": the keys the owner needs to remember are written on screen.
  // In list mode LEFT/RIGHT gained a function (the time window) and the bar
  // must say so. Yellow does not appear here on purpose: the header's
  // segmented control is the path that is seen, and the bar is already long.
  { const char *hint = modeList
      ? (overlay
         ? i18n("OK troca de canal  ·  segure OK = favorito  ·  \xe2\x86\x90\xe2\x86\x92 adianta a grade  ·  segure \xe2\x86\x91\xe2\x86\x93 pula seção  ·  Voltar ou Azul fecha")
         : i18n("OK assiste  ·  segure OK = favorito  ·  \xe2\x86\x90\xe2\x86\x92 adianta a grade  ·  segure \xe2\x86\x91\xe2\x86\x93 pula seção  ·  Voltar sai"))
      : (overlay
         ? i18n("OK troca de canal  ·  segure OK = favorito  ·  segure \xe2\x86\x91\xe2\x86\x93 pula seção  ·  Voltar ou Azul fecha")
         : i18n("OK assiste  ·  segure OK = favorito  ·  segure \xe2\x86\x91\xe2\x86\x93 pula seção  ·  Voltar sai"));
    TxtLine t = txt_line_cut(TXT_CAPTION, hint, 128, 130, 138, 255,
                                 G_AREA_W);
    txt_draw_alpha(t, G_AREA_X, NV_SCREEN_H - 48.0f, a); }

  drawPanelCategories(a);
  if (panel) drawPanelAddons(a);
  // THE ON-AIR CHANNEL SHRINKING to the preview: the hole follows the player
  // window's step over everything, and the video "lands" in the preview.
  { float x, y, w, h;
    if (is_open_f && player_window_animating(&x, &y, &w, &h))
      gfx_hole_radius((GfxRect){ x, y, w, h }, G_PREVIEW_RADIUS / (h > 1.0f ? h : 1.0f)); }
}
