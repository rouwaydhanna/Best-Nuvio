// Search for TV: compact, uniform keyboard on the left, recommendations in a
// grid on the right when the query is empty. The own keyboard is necessary
// because the SDL version does not open a system keyboard.
#include "search.h"
#include "eyes.h"
#include "missing_art.h"
#include "settings.h"
#include "lang.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "focus.h"
#include "keyboard.h"
#include "anim.h"
#include "reveal.h"
#include "layout.h"
#include "settings.h"
#include "catalog.h"
#include "discovery.h"
#include "discover.h"
#include "recent_searches.h"
#include "card_label.h"
#include "available.h"
#ifndef NV_SEARCH_EXPANDS
#define NV_SEARCH_EXPANDS 0
#endif
#include "buttons.h"
#include "pointer.h"
#include <string.h>
#include <stdio.h>

// Search header in the same column as the keyboard.
#define BU_HEAD_Y     190.0f
#define BU_HEAD_H      66.0f
#define BU_DIR       (NV_SCREEN_W - NV_CONTENT_PAD)   // 1816
#define BU_FIELD_PADX 28.0f

// --- Teclado (divergencia deliberada; ver o topo) ----------------------------
#define BU_KEY_W     70.0f
#define BU_KEY_H     56.0f
#define BU_KEY_GAP    5.0f
#define BU_KB_COLS      6
#define BU_KB_ROWS  7            // space/delete/clear + 6 rows of letters
#define BU_KB_STEP   (BU_KEY_H + BU_KEY_GAP)
#define BU_KB_W       (BU_KB_COLS * BU_KEY_W + (BU_KB_COLS - 1) * BU_KEY_GAP)
#define BU_KB_Y       280.0f
// Growth of the focused key. Smaller than the poster's on purpose: the key is
// small and an immediate neighbor of the others, and with 14% it invades the 12px gap.
#define BU_KEY_SCALE 0.015f
#define BU_KEY_RADIUS   0.08f
#define BU_MAX_QUERY 48

// --- Result rows (web geometry) ----------------------------------------------
#define BU_RES_X       (BU_KB_X + BU_KB_W + 50.0f)
#define BU_RES_Y       280.0f
#define BU_RES_AREA_H  (NV_SCREEN_H - NV_MARGIN_Y - BU_RES_Y)
// 32 fixed, and not FOCUS_MAX_ROWS: that ceiling went up so the Library's grid
// fits whole, and the search does not need more rows because of that.
#define BU_MAX_ROWS 32
#define BU_MAX_BY_ROW  12

// The keyboard (and everything to its right, which comes from BU_KB_X) starts from the same x as
// the home: 104 collapsed, 248 with the fixed rail. It was NV_CONTENT_PAD hardcoded, and with the
// rail pinned the first column of keys stayed under it (26/09). The
// result rows only lose width — they already scroll horizontally.
#define BU_KB_X        settings_content_x()

// --- Recent searches (empty field; rules in recent_searches.h) ----------------------
// Pills of 56 (the height of the SECONDARY in buttons.h and of the Library pills)
// with the TXT_DET_BUTTON 25/500 text of the buttons: at 3 m it is the smallest size this
// app uses in a control, and the term is a control, not a caption. They run in ROWS
// that wrap at the right edge (BU_DIR), because ten terms of free size do not
// fit in a scrollable row without hiding the "Limpar" at the end.
//   title "Buscas recentes" TXT_TITLE3 at BU_RES_Y (the top of the result
//   rows, so the screen does not jump when the first letter goes in);
//   pills from +84, vertical step 56 + 20, horizontal gap 16.
#define BU_REC_Y       (BU_RES_Y + 84.0f)
#define BU_REC_H       BUTTON_H_SECONDARY
#define BU_REC_PADX    BUTTON_PAD_X2
#define BU_REC_GAP     BUTTON_GAP
#define BU_REC_LINE   (BU_REC_H + 20.0f)
#define BU_REC_ITEMS   (RECENT_SEARCHES_MAX + 1)   // termos + "Limpar"

// --- Estado ------------------------------------------------------------------
static Focus  focusKb;
static Focus  focusRes;
// 0 = teclado, 1 = resultados, 2 = buscas recentes, 3 = Descobrir, 4 = atalhos.
static int   panel = 0;
static int   focusShortcut = 0;
static float shortcutA[8];   // focus spring of each interest pill
static const char *shortcutsSearch[] = {
  "For you", "TV Shows", "Comedies", "Action", "Horror", "Documentaries"
};
#define BU_SHORTCUTS_N ((int)(sizeof shortcutsSearch / sizeof shortcutsSearch[0]))
static char  query[BU_MAX_QUERY];
static int   nQuery = 0;
static char queryFiltered[BU_MAX_QUERY];
// Results grouped by CATALOG, as on the web: one row per catalog that
// had at least one matching title. We keep indices of the global catalog.
static struct {
  const char *title_text;      // nome do catalogo ("Top 100 Today - Filme")
  const char *origin;      // "from <addon>"; empty when unknown
  int items[BU_MAX_BY_ROW];
  int n;
} row_i[BU_MAX_ROWS];
static int nRow = 0;
static int quit = 0;
static int request = -1;             // chosen catalog index, -1 = none
static float animKey[BU_KB_ROWS][BU_KB_COLS];
static float animRes[BU_MAX_ROWS][BU_MAX_BY_ROW];
// The poster only asks for the large backdrop after focus rests. When switching
// results, it closes immediately so as not to show the previous title's art.
static int expRow = -1, expColumn = -1, expItem = -1;
static Uint32 expSince;
static float expOpens;
// Arriving art and focus light, the same as the home's (reveal.h).
static RevealArt  revRes[BU_MAX_ROWS][BU_MAX_BY_ROW];
static RevealSweep revSweep = { -1, 0, 0 };
static float scrollY = 0.0f, scrollTarget = 0.0f;
static float scrollX[BU_MAX_ROWS];
// Speed of the scroll's 2nd-order spring (anim_spring2): soft start and
// exponential tail, the SAME curve the home measures. The 1st-order one that was
// here started at maximum speed and the first frame already jumped 12%.
static float velY = 0.0f, velX[BU_MAX_ROWS];
static float animField = 0.0f;
static HomeItem itemFocus;
static int   hasItemFocus = 0;
static GfxRect rectRes[BU_MAX_ROWS][BU_MAX_BY_ROW];

// Recent searches. focusRec goes from 0 to n (n = the "Limpar"). recRect/recLin are
// filled by the DRAWING (the width of each pill depends on the rasterized
// text) and read by navigation: up/down look for the pill of closest x
// in the neighboring row, and that is only known with the real geometry.
static int     focusRec = 0;
static float   animRec[BU_REC_ITEMS];
static GfxRect recRect[BU_REC_ITEMS];
static int     recLin[BU_REC_ITEMS];
static int     nRecLayout = 0;
// Long press on the pill: the time runs from KEYDOWN and the removal FIRES in
// search_update when crossing NV_HOLD_MS, with the finger still on the button — as in
// the guide (guide.c). Waiting for KEYUP would leave the owner holding without knowing whether it
// can be released yet. okLong makes that press's KEYUP not also become a
// short OK.
static int     okPress = 0, okLong = 0;
static Uint32  okSince = 0;

static const int KB_COLUMNS[BU_KB_ROWS] = { 3, 6, 6, 6, 6, 6, 6 };
// Lowercase as on the device: the field shows what was typed, and an uppercase query
// reads like a shout. The comparison ignores case anyway.
//
// THE ALPHABET LIVES IN keyboard.c since the typing modal exists. It
// was written here, and this file was the reference that the recommendations
// server cites to say that the pairing code is `a-z0-9`
// (server/recommendations/src/index.js) — with two copies, the second one to
// gain a letter would leave a code untypable on one of the two screens.
#define KEYS (keyboard_alphabet())   // 36 = 6 fileiras x 6 colunas

// --- Normalization -----------------------------------------------------------
// Folds an accented Latin letter (second byte of a UTF-8 sequence started
// by 0xC3) into the corresponding ASCII letter. Without this, searching "fundacao" does not find
// "Fundação" — the screen's most obvious use case, since nobody types cedilla
// on a D-pad keyboard.
static char foldLatin(unsigned char second) {
  unsigned cp = (unsigned)second + 0x40u;
  if (cp >= 0xC0 && cp <= 0xDE && cp != 0xD7) cp += 0x20;
  if (cp >= 0xE0 && cp <= 0xE6) return 'a';
  if (cp == 0xE7)               return 'c';
  if (cp >= 0xE8 && cp <= 0xEB) return 'e';
  if (cp >= 0xEC && cp <= 0xEF) return 'i';
  if (cp == 0xF0)               return 'd';
  if (cp == 0xF1)               return 'n';
  if ((cp >= 0xF2 && cp <= 0xF6) || cp == 0xF8) return 'o';
  if (cp >= 0xF9 && cp <= 0xFC) return 'u';
  if (cp == 0xFD || cp == 0xFF) return 'y';
  return ' ';
}

void search_normalize(const char *s, char *dest, size_t size) {
  size_t k = 0;
  const unsigned char *p = (const unsigned char *)s;
  while (*p && k + 1 < size) {
    unsigned char c = *p++;
    char out2;
    if (c < 0x80) {
      out2 = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : (char)c;
    } else if (c == 0xC3 && *p) {
      out2 = foldLatin(*p++);
    } else {
      while ((*p & 0xC0) == 0x80) p++;
      out2 = ' ';
    }
    dest[k++] = out2;
  }
  dest[k] = 0;
}

// --- Filter ------------------------------------------------------------------
// One row per CATALOG, exactly as the web builds `.search-results-row`.
// Before this was a flat list of the whole collection, which lost the information of
// WHERE each result was found — and that is the information the "from
// <addon>" subtitle shows.
static void refilter(void) {
  char target[BU_MAX_QUERY * 2];
  int prev = -1, sameQuery = !strcmp(queryFiltered, query);
  if (sameQuery && panel == 1 && focusRes.row < nRow &&
      focusRes.column < row_i[focusRes.row].n)
    prev = row_i[focusRes.row].items[focusRes.column];
  snprintf(queryFiltered, sizeof queryFiltered, "%s", query);
  search_normalize(query, target, sizeof target);
  nRow = 0;
  // Fewer than 2 characters = empty state, as on the web ("Type at least 2
  // characters"). Searching with one letter returns the whole collection and does not help.
  // Only drops the RESULTS panel: the recent searches one lives precisely
  // with the empty field.
  if ((int)strlen(target) < 2) { if (panel == 1) panel = 0; return; }

  // NETWORK SEARCH. The screen only filtered what was already in memory — the ~12
  // first rows of each home catalog — so any title outside
  // that simply did not exist for the search. Fires and returns right away; the
  // result appears by itself when it arrives, because refiltering runs on every
  // key and desc_search_n only answers for the current term.
  desc_fetch(target);

  // ONE ROW PER QUERIED CATALOG, with the origin below — same as the web,
  // which builds a `.search-results-row` per catalog instead of a single list.
  //
  // Before, only Cinemeta was queried and everything fell into a "Resultados da
  // busca" row. With ten targets in a single list the owner had no way to know where
  // anything came from, and the slow addon's results seemed never to arrive (they did;
  // they were at the end of a 12-item row already full of Cinemeta).
  //
  // The items go into the global catalog via cat_append_batch because the screen
  // opens a title by catalog INDEX — a result that lived only here would
  // not be openable.
  { int targetIdx, nTargets = desc_search_n_targets();
    for (targetIdx = 0; targetIdx < nTargets && nRow < BU_MAX_ROWS; targetIdx++) {
      int nRem = desc_search_target_n(targetIdx, target), i;
      // TWO STEPS, and the separation is the fix: first gathers those that are not yet
      // in the catalog, then appends ALL in a single block swap.
      //
      // Before it was cat_append per result, and each call copies the
      // whole catalog: with 300 titles, ~2.3 MB per copy, up to 40 times, on the
      // DRAWING thread, on every key typed. The search stuttered because of that.
      CatItem new_ones[BU_MAX_BY_ROW];
      int idxNew[BU_MAX_BY_ROW];
      int found = 0, nNew = 0;
      int posNew[BU_MAX_BY_ROW];   // where each new one goes in fil[].itens
      if (nRem <= 0) continue;
      for (i = 0; i < nRem && found < BU_MAX_BY_ROW; i++) {
        CatItem it;
        int idx;
        if (!desc_search_target_item(targetIdx, i, &it)) continue;
        // Already in the catalog? Reuses the index instead of duplicating the card.
        idx = it.imdb[0] ? cat_index_by_imdb(it.imdb) : -1;
        if (idx >= 0) {
          row_i[nRow].items[found++] = idx;
        } else if (nNew < BU_MAX_BY_ROW) {
          new_ones[nNew] = it;
          posNew[nNew] = found++;   // reserves the place; the index comes later
          nNew++;
        }
      }
      if (nNew > 0) {
        int joined = cat_append_batch(new_ones, nNew, idxNew);
        for (i = 0; i < nNew; i++)
          row_i[nRow].items[posNew[i]] = (i < joined) ? idxNew[i] : -1;
        // What did not fit (catalog at the ceiling) becomes -1 and is COMPACTED out.
        // Just decreasing the count would leave holes in the MIDDLE of the row, and the card
        // of the hole would point to the wrong item — worse than a card missing.
        if (joined < nNew) {
          int r = 0, w = 0;
          for (r = 0; r < found; r++)
            if (row_i[nRow].items[r] >= 0) row_i[nRow].items[w++] = row_i[nRow].items[r];
          found = w;
        }
      }
      if (found > 0) {
        row_i[nRow].title_text = desc_search_target_title(targetIdx);
        row_i[nRow].origin = desc_search_target_addon(targetIdx);
        row_i[nRow].n = found;
        nRow++;
      }
    } }

  // The search queries the addon's searchable catalogs. Filtering the rows
  // already loaded on the Home added "Continuar assistindo" and other local
  // rows before the response, hiding the manifest's Movie/Series separation.

  int cols[BU_MAX_ROWS];
  for (int i = 0; i < nRow; i++) cols[i] = row_i[i].n;
  focus_start(&focusRes, nRow > 0 ? nRow : 1, nRow > 0 ? cols : (int[]){ 1 });
  if (prev >= 0) {
    int found2 = 0;
    for (int r = 0; r < nRow && !found2; r++)
      for (int c = 0; c < row_i[r].n; c++)
        if (row_i[r].items[c] == prev) {
          focusRes.row = r; focusRes.column = c;
          focusRes.columnRemembered[r] = c;
          found2 = 1; break;
        }
  }
  if (nRow == 0) panel = 0;
  if (panel != 1 || focusRes.row >= nRow ||
      focusRes.column >= row_i[focusRes.row].n ||
      row_i[focusRes.row].items[focusRes.column] != expItem) {
    expRow = expColumn = expItem = -1;
    expSince = 0; expOpens = 0;
  }
  memset(animRes, 0, sizeof animRes); memset(revRes, 0, sizeof revRes);
  // Another add-on answered while the person is on a result: the ring is already
  // there and does not shrink and grow again.
  if (prev >= 0 && panel == 1 && nRow > 0) animRes[focusRes.row][focusRes.column] = 1.0f;
  if (!sameQuery) {
    memset(scrollX, 0, sizeof scrollX); memset(velX, 0, sizeof velX);
    scrollY = scrollTarget = 0.0f; velY = 0.0f;
  }
}

// --- Recent searches --------------------------------------------------------
// WHEN A SEARCH COUNTS AS DONE. Not on every letter: refiltering runs per
// key, and saving there would fill the list with "ma", "mat", "matr". It counts when the
// owner SHOWS that the search worked — entered the results, opened a title,
// left the screen or cleared the field with results on screen (saw and gave up; what
// they saw is still what they searched for), or redid it via the pill. The limit of 2
// characters and the dedupe stay in recent_searches.c.
static void registerQuery(void) {
  if (nQuery >= 2 && nRow > 0) recent_searches_register(query);
}

static int recentVisible(void) { return nQuery == 0 && recent_searches_n() > 0; }

static void recentAdjustFocus(void) {
  int n = recent_searches_n();
  if (focusRec > n) focusRec = n;
  if (focusRec < 0) focusRec = 0;
  if (n == 0 && panel == 2) panel = 0;
}

// Entering the list from the keyboard: the pill of the row closest, in height,
// to the focused key — the same continuity that the keyboard->results bridge has.
// With no geometry yet (first frame), the first pill.
static void recentEnter(void) {
  float ky = BU_KB_Y + focusKb.row * BU_KB_STEP + BU_KEY_H * 0.5f;
  float best = 1e9f;
  int i;
  panel = 2;
  focusRec = 0;
  for (i = 0; i < nRecLayout; i++) {
    float d = recRect[i].y + recRect[i].h * 0.5f - ky;
    if (d < 0) d = -d;
    if (d < best - 0.5f) { best = d; focusRec = i; }
  }
  recentAdjustFocus();
}

// Up/down: the pill of the neighboring row whose x CENTER is closest.
static void recentVertical(int dy) {
  int targetLin, i, bestI = -1;
  float cx, best = 1e9f;
  if (focusRec >= nRecLayout) return;
  targetLin = recLin[focusRec] + dy;
  cx = recRect[focusRec].x + recRect[focusRec].w * 0.5f;
  for (i = 0; i < nRecLayout; i++) {
    float d;
    if (recLin[i] != targetLin) continue;
    d = recRect[i].x + recRect[i].w * 0.5f - cx;
    if (d < 0) d = -d;
    if (d < best) { best = d; bestI = i; }
  }
  if (bestI >= 0) focusRec = bestI;
}

// Short OK: redoes the search with the term (and it goes to the top), or, on
// "Limpar", clears everything. Focus returns to the KEYBOARD after redoing: the
// results arrive from the network next and the -> bridge is the same as always;
// leaving focus on a list that just vanished would put it nowhere.
static void recentTrigger(void) {
  int n = recent_searches_n();
  if (focusRec >= n) { recent_searches_clear(); recentAdjustFocus(); return; }
  snprintf(query, sizeof query, "%s", recent_searches_term(focusRec));
  nQuery = (int)strlen(query);
  recent_searches_register(query);
  panel = 0;
  refilter();
}

// Long press: removes the focused term; on "Limpar", the same as the short OK.
static void recentRemove(void) {
  if (focusRec >= recent_searches_n()) recent_searches_clear();
  else recent_searches_remove(focusRec);
  recentAdjustFocus();
}

// --- Teclas ------------------------------------------------------------------
static void applyKey(void) {
  if (focusKb.row > 0) {
    int k = (focusKb.row - 1) * BU_KB_COLS + focusKb.column;
    if (nQuery + 1 < BU_MAX_QUERY) query[nQuery++] = KEYS[k];
  } else if (focusKb.column == 0) {
    // a space at the beginning does not go in: it does not change the filter and only accumulates junk in the field
    if (nQuery > 0 && nQuery + 1 < BU_MAX_QUERY) query[nQuery++] = ' ';
  } else if (focusKb.column == 1) {
    if (nQuery > 0) nQuery--;
  } else {
    registerQuery();
    nQuery = 0;
  }
  query[nQuery] = 0;
  refilter();
}

static GfxRect rectKey(int row, int column) {
  GfxRect r;
  r.y = BU_KB_Y + row * BU_KB_STEP;
  r.h = BU_KEY_H;
  if (row > 0) {
    r.x = BU_KB_X + column * (BU_KEY_W + BU_KEY_GAP);
    r.w = BU_KEY_W;
  } else {
    r.w = (BU_KB_W - 2 * BU_KEY_GAP) / 3;
    r.x = BU_KB_X + column * (r.w + BU_KEY_GAP);
  }
  return r;
}

// --- Ciclo de vida -----------------------------------------------------------
int search_start(void) {
  focus_start(&focusKb, BU_KB_ROWS, KB_COLUMNS);
  focusKb.row = 1;
  discover_start();
  panel = 0; quit = 0; request = -1;
  focusShortcut = 0;
  nQuery = 0; query[0] = 0;
  queryFiltered[0] = 0;
  scrollY = scrollTarget = 0.0f; velY = 0.0f;
  animField = 0.0f;
  hasItemFocus = 0;
  expRow = expColumn = expItem = -1; expSince = 0; expOpens = 0;
  memset(animKey, 0, sizeof animKey);
  memset(animRes, 0, sizeof animRes); memset(revRes, 0, sizeof revRes);
  memset(scrollX, 0, sizeof scrollX); memset(velX, 0, sizeof velX);
  memset(animRec, 0, sizeof animRec);
  focusRec = 0; nRecLayout = 0;
  okPress = okLong = 0; okSince = 0;
  refilter();
  return 1;
}

void search_end(void) { hasItemFocus = 0; }
int  search_wants_quit(void) { int v = quit; quit = 0; return v; }

int search_asked_open(int *indexCatalog) {
  if (discover_asked_open(indexCatalog)) return 1;
  if (request < 0) return 0;
  if (indexCatalog) *indexCatalog = request;
  request = -1;
  return 1;
}

int search_item_focused(HomeItem *out) {
  if (panel == 3 || !hasItemFocus || !out) return 0;
  *out = itemFocus;
  return 1;
}

// The Magic Remote changes focus on the mouse event, before the next draw.
// Updating the HomeItem here too keeps OK from opening the card that was
// selected in the previous frame when the user clicks on another poster.
static void pointerResultFocus(int r, int c) {
  const CatItem *ci;
  int idx;
  if (r < 0 || r >= nRow || c < 0 || c >= row_i[r].n) return;
  idx = row_i[r].items[c];
  ci = cat_item(idx);
  if (!ci) return;
  panel = 1;
  focusRes.row = r;
  focusRes.column = c;
  focusRes.columnRemembered[r] = c;
  itemFocus.idx_ = idx;
  itemFocus.rect = rectRes[r][c];
  itemFocus.art_img = ci->backdrop[0] ? ci->backdrop : ci->poster;
  itemFocus.title_text = ci->title_text;
  itemFocus.genre_name = ci->genre_name;
  itemFocus.meta = ci->meta;
  hasItemFocus = 1;
}

void search_event(const SDL_Event *e) {
  if (e->type == SDL_QUIT) { quit = 1; return; }
  SDL_Keycode k = e->key.keysym.sym;

  // OK ON THE PILL DECIDES ON RELEASE: only there is it known whether it was a tap or a long
  // press. A KEYUP without a KEYDOWN seen here is not a click (the top bar decides on
  // KEYDOWN and the KEYUP of the same tap falls on this screen — home's issue #8).
  if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && panel == 2) {
    if (e->type == SDL_KEYDOWN) {
      if (!okPress) { okPress = 1; okLong = 0; okSince = SDL_GetTicks(); }
    } else if (e->type == SDL_KEYUP && okPress) {
      Uint32 dur = SDL_GetTicks() - okSince;
      okPress = 0; okSince = 0;
      if (okLong) okLong = 0;
      else if (dur >= NV_HOLD_MS) recentRemove();
      else recentTrigger();
    }
    return;
  }
  if (e->type == SDL_KEYUP && (k == SDLK_RETURN || k == SDLK_KP_ENTER)) {
    okPress = 0; okLong = 0; okSince = 0;
  }
  if (e->type != SDL_KEYDOWN) return;

  if (panel == 4) {
    if (!(e->key.keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)) &&
        ((k >= SDLK_a && k <= SDLK_z) || (k >= SDLK_0 && k <= SDLK_9)))
      panel = 0;
    else {
      if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE)
        panel = 0;
      else if (k == SDLK_UP) {
        if (focusShortcut > 1) focusShortcut -= 2;
        else panel = 0;
      } else if (k == SDLK_DOWN) {
        if (focusShortcut + 2 < BU_SHORTCUTS_N) focusShortcut += 2;
      } else if (k == SDLK_LEFT) {
        if (focusShortcut % 2) focusShortcut--;
      } else if (k == SDLK_RIGHT) {
        if (focusShortcut % 2 == 0) focusShortcut++;
        else panel = 3;
      }
      else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
        discover_shortcut(focusShortcut);
        panel = 3;
      }
      return;
    }
  }

  if (panel == 3 && (k == SDLK_AC_BACK || k == SDLK_ESCAPE ||
                      k == SDLK_BACKSPACE)) {
    discover_event(e);
    if (discover_wants_quit()) panel = 0;
    return;
  }

  if (k == SDLK_BACKSPACE && panel == 0) {
    if (nQuery > 0) { query[--nQuery] = 0; refilter(); }
    return;
  }
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE) {
    // In the results, Back returns to the keyboard: it is the inverse movement of what
    // led there. Only from the keyboard does it close the screen.
    if (panel != 0) panel = 0;
    else { registerQuery(); quit = 1; }
    return;
  }

  if (panel == 2) {
    // Letter from the PHYSICAL keyboard with focus on the pills: goes to the on-screen
    // keyboard and types — the owner started a new search, does not want to choose a pill.
    if (!(e->key.keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)) &&
        ((k >= SDLK_a && k <= SDLK_z) || (k >= SDLK_0 && k <= SDLK_9))) {
      panel = 0;
    } else {
      switch (k) {
        case SDLK_TAB: panel = 0; break;
        case SDLK_LEFT:
          // The first pill of the ROW returns to the keyboard, like the first column
          // of the results. On the others, it walks to the previous one.
          if (focusRec == 0 || focusRec >= nRecLayout || focusRec - 1 >= nRecLayout ||
              recLin[focusRec - 1] != recLin[focusRec]) panel = 0;
          else focusRec--;
          break;
        case SDLK_RIGHT:
          // End of the row stops: jumping to the row below from the right
          // mismatches LEFT, which at the start of the row goes back to the keyboard.
          if (focusRec + 1 < nRecLayout && recLin[focusRec + 1] == recLin[focusRec])
            focusRec++;
          break;
        case SDLK_UP:
          if (recLin[focusRec] == 0) quit = 1;
          else recentVertical(-1);
          break;
        case SDLK_DOWN: recentVertical(1);  break;
        default: break;
      }
      return;
    }
  }

  if (panel == 3) {
    // Whoever starts typing on the physical keyboard returns to the search with the same touch.
    if (!(e->key.keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)) &&
        ((k >= SDLK_a && k <= SDLK_z) || (k >= SDLK_0 && k <= SDLK_9) ||
         k == SDLK_SPACE)) { discover_hide(); panel = 0; }
    else {
      discover_event(e);
      if (discover_wants_quit()) {
        if (k == SDLK_UP && recentVisible()) recentEnter();
        else panel = 0;
      }
      return;
    }
  }

  if (panel == 0) {
    if (!(e->key.keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)) &&
        ((k >= SDLK_a && k <= SDLK_z) || (k >= SDLK_0 && k <= SDLK_9) || k == SDLK_SPACE)) {
      if (nQuery + 1 < BU_MAX_QUERY && (k != SDLK_SPACE || nQuery)) {
        query[nQuery++] = (char)k; query[nQuery] = 0; refilter();
      }
      return;
    }
    if (k == SDLK_TAB && nRow > 0) { registerQuery(); panel = 1; return; }
    if (k == SDLK_TAB && recentVisible()) { recentEnter(); return; }
    if (k == SDLK_TAB && nQuery == 0) { panel = 3; return; }
    switch (k) {
      case SDLK_LEFT:
        // At the edge of the grid, left stays on Search. The menu is above.
        (void)focus_move_grade(&focusKb, -1, 0);
        break;
      case SDLK_RIGHT:
        // Passing the LAST column of the keyboard enters the results. It is the only
        // bridge between the two panels, and that is why it cannot fail
        // silently: with no results at all, focus stays where it is.
        // With the field empty the bridge leads to the integrated Discover.
        if (focusKb.column >= KB_COLUMNS[focusKb.row] - 1) {
          if (nRow > 0) { registerQuery(); panel = 1; }
          else if (nQuery == 0) panel = 3;
        } else focus_move_grade(&focusKb, 1, 0);
        break;
      // GRID, and not rows: see focus_move_grade. This is where the
      // jump to a random letter when going up or down on the keyboard came from.
      case SDLK_UP:
        if (focusKb.row == 0) quit = 1;
        else focus_move_grade(&focusKb, 0, -1);
        break;
      case SDLK_DOWN:
        if (focusKb.row == BU_KB_ROWS - 1 && nQuery == 0) {
          panel = 4; focusShortcut = 0;
        } else focus_move_grade(&focusKb, 0, 1);
        break;
      case SDLK_RETURN: case SDLK_KP_ENTER: applyKey(); break;
      default: break;
    }
    return;
  }

  switch (k) {
    case SDLK_TAB: panel = 0; break;
    case SDLK_LEFT:
      // Going back from the first column of the results returns focus to the keyboard.
      if (focusRes.column == 0) panel = 0;
      else focus_move(&focusRes, -1, 0);
      break;
    case SDLK_RIGHT:
      // In search, each tap should select the next visible title.
      focus_move(&focusRes, 1, 0);
      break;
    case SDLK_UP:
      if (focusRes.row == 0) quit = 1;
      else focus_move(&focusRes, 0, -1);
      break;
    case SDLK_DOWN: focus_move(&focusRes, 0,  1); break;
    case SDLK_RETURN: case SDLK_KP_ENTER:
      if (focusRes.row < nRow && focusRes.column < row_i[focusRes.row].n) {
        registerQuery();
        request = row_i[focusRes.row].items[focusRes.column];
      }
      break;
    default: break;
  }
}

void search_update(float dt, Uint32 now) {
  if (nQuery == 0) discover_update(dt, now);
  for (int i = 0; i < BU_SHORTCUTS_N; i++) {
    float on = panel == 4 && focusShortcut == i ? 1.0f : 0.0f;
    shortcutA[i] = settings_animations_reduced() ? on : anim_spring(shortcutA[i], on, dt, NV_SPRING_FOCUS);
  }
  // THE NETWORK RESULT ARRIVES AFTER THE KEY. refilter() only runs when the
  // owner types, so without this the addon's response arrived, stayed stored
  // and NEVER appeared — the screen kept showing the local filter from the moment
  // the last letter was pressed. Here the count of the current term is watched
  // per frame, and a change rebuilds the list just once.
  { char target[BU_MAX_QUERY * 2];
    static int lastRemote = -1, lastGen = -1;
    search_normalize(query, target, sizeof target);
    if ((int)strlen(target) >= 2) {
      int n = desc_search_n(target), g = desc_search_gen();
      if (n != lastRemote || g != lastGen) {
        lastRemote = n;
        refilter();
        lastGen = desc_search_gen();
      }
    } else {
      lastRemote = -1;
      lastGen = -1;
    } }
  for (int f = 0; f < BU_KB_ROWS; f++)
    for (int c = 0; c < KB_COLUMNS[f]; c++) {
      float target = (panel == 0 && focus_index(&focusKb, f, c)) ? 1.0f : 0.0f;
      animKey[f][c] = anim_spring(animKey[f][c], target, dt,
                                  target > animKey[f][c] ? NV_SPRING_FOCUS : NV_SPRING_BLUR);
    }
  for (int r = 0; r < BU_MAX_ROWS; r++)
    for (int c = 0; c < BU_MAX_BY_ROW; c++) {
      float target = (panel == 1 && focus_index(&focusRes, r, c)) ? 1.0f : 0.0f;
      animRes[r][c] = anim_spring(animRes[r][c], target, dt,
                                target > animRes[r][c] ? NV_SPRING_FOCUS : NV_SPRING_BLUR);
    }
  // Badge preload (available.h): the focused row around the focus, then
  // the rows above and below, nearest first. Only while the focus rests.
  if (nRow > 0 && avail_wants_candidates(now, 700000 + focusRes.row * 64 + focusRes.column)) {
    for (int dr = -1; dr <= 1; dr++) {
      int r = focusRes.row + dr;
      if (r < 0 || r >= nRow) continue;
      for (int c = 0; c < row_i[r].n && c < BU_MAX_BY_ROW; c++) {
        const CatItem *ci = cat_item(row_i[r].items[c]);
        int d = c > focusRes.column ? c - focusRes.column : focusRes.column - c;
        if (ci && d <= 6) avail_candidate(ci, d + (dr ? 8 : 0));
      }
    }
    avail_step();
  }
  { int item = panel == 1 && focusRes.row < nRow &&
                 focusRes.column < row_i[focusRes.row].n
                 ? row_i[focusRes.row].items[focusRes.column] : -1;
    // NO EXPANSION in Search (Roro, 09/12, as in See all): the results are a
    // grid to scan, and a card growing to 16:9 shoves its neighbours aside.
    if (item < 0 || !NV_SEARCH_EXPANDS || !settings_expand_poster()) {
      expRow = expColumn = expItem = -1; expSince = 0; expOpens = 0;
    } else {
      if (expRow != focusRes.row || expColumn != focusRes.column || expItem != item) {
        expRow = focusRes.row; expColumn = focusRes.column;
        expItem = item; expSince = now; expOpens = 0;
      }
      if (now - expSince >= (Uint32)(settings_expand_poster_delay() * 1000.0f)) {
        const CatItem *ci = cat_item(item);
        // The wide image only starts to open once it has arrived; the poster stays in
        // place during the network request.
        if (ci && ci->backdrop[0] &&
            tex_get_larg(ci->backdrop, NV_SEARCH_POSTER_H * 16.0f / 9.0f))
          expOpens = settings_animations_reduced() ? 1.0f
                    : anim_spring(expOpens, 1.0f, dt, NV_SPRING_SCREEN);
      }
    } }
  animField = anim_spring(animField, panel == 0 ? 1.0f : 0.0f, dt, NV_SPRING_FOCUS);
  if (panel == 2 && okPress && !okLong && now - okSince >= NV_HOLD_MS) {
    okLong = 1;
    recentRemove();
  }
  if (panel != 2) { okPress = 0; okLong = 0; }
  for (int i = 0; i < BU_REC_ITEMS; i++) {
    float target = (panel == 2 && i == focusRec) ? 1.0f : 0.0f;
    animRec[i] = anim_spring(animRec[i], target, dt,
                           target > animRec[i] ? NV_SPRING_FOCUS : NV_SPRING_BLUR);
  }

  // Scrolls only what is needed for the focused row to fit entirely in the usable area —
  // scrolling proportional to the index would hide the first row before the
  // user had reached it.
  if (panel == 1 && nRow > 0) {
    float top = focusRes.row * NV_SEARCH_ROW_STEP;
    // The focused poster grows downward; reserving that height too avoids
    // cutting the name and the metadata at the end of the scrollable area.
    float base = top + NV_SEARCH_ROW_RAIL + NV_SEARCH_POSTER_H * 1.055f + 70.0f;
    if (top - scrollTarget < 0.0f)             scrollTarget = top;
    if (base - scrollTarget > BU_RES_AREA_H)    scrollTarget = base - BU_RES_AREA_H;

    // Horizontal scroll of the focused row, same rule as the home.
    int r = focusRes.row;
    float util = BU_DIR - BU_RES_X;
    float left = focusRes.column * NV_SEARCH_CARD_STEP;
    float dir = left + NV_SEARCH_CARD_W;
    float targetX = scrollX[r];
    if (r == expRow && expOpens > 0.0f)
      dir += (NV_SEARCH_POSTER_H * 1.055f * 16.0f / 9.0f
              - NV_SEARCH_CARD_W * 1.055f) * expOpens;
    if (dir - targetX > util) targetX = dir - util;
    if (left - targetX < 0.0f) targetX = left;
    if (targetX < 0.0f) targetX = 0.0f;
    scrollX[r] = anim_spring2(&velX[r], scrollX[r], targetX, dt, NV_SPRING2_SCROLL);
  } else {
    scrollTarget = 0.0f;
  }
  if (scrollTarget < 0.0f) scrollTarget = 0.0f;
  scrollY = anim_spring2(&velY, scrollY, scrollTarget, dt, NV_SPRING2_SCROLL);
}

// --- Drawing -----------------------------------------------------------------
// Query field: no decorative button that cannot receive focus.
static void drawHeader(Uint32 now) {
  float x = BU_KB_X;
  float radius = 0.5f;
  GfxRect field = { x, BU_HEAD_Y, BU_KB_W, BU_HEAD_H };
  float ar, ag, ab;
  settings_accent(&ar, &ag, &ab);
  gfx_color(field, radius, 1.0f, 1.0f, 1.0f, 0.14f + 0.06f * animField);
  // THE MAGNIFYING GLASS, inside the field: it is what says "this is a search" without the placeholder,
  // which vanishes as soon as the first letter goes in.
  { float ci = 0.48f + 0.16f * animField;
    gfx_icon((GfxRect){ field.x + BU_FIELD_PADX,
                         field.y + (field.h - 32.0f) * 0.5f, 32.0f, 32.0f },
              "menu_search", ci, ci, ci + 0.02f, 1.0f); }

  float tx = field.x + BU_FIELD_PADX + 32.0f + 20.0f;
  if (nQuery) {
    TxtLine l = txt_line_cut(TXT_HEADLINE, query, 245, 246, 250, 255,
                                field.w - 2 * BU_FIELD_PADX - 12 - 56);
    txt_draw(l, tx, field.y + (field.h - l.h) * 0.5f);
    tx += l.w + 6.0f;
  } else {
    // Same text as the web's placeholder.
    TxtLine l = txt_line_cut(TXT_HEADLINE, "Search movies and TV shows",
                                 255, 255, 255, 255, field.w - 112.0f);
    txt_draw_alpha(l, tx, field.y + (field.h - l.h) * 0.5f, 0.40f);
  }
  // The cursor pulses in the highlight color, and not in fixed white. The glow
  // blinks only when the input is active, so it is feedback and not ornament.
  if (panel == 0 && nQuery > 0 && (now / 500) % 2 == 0) {
    GfxRect cur = { tx, field.y + 18.0f, 3.0f, field.h - 36.0f };
    gfx_color(cur, 0.5f, ar, ag, ab, 0.95f);
  }
}

static void drawKeyboard(void) {
  char label2[8];
  for (int f = 0; f < BU_KB_ROWS; f++) {
    for (int c = 0; c < KB_COLUMNS[f]; c++) {
      float k = animKey[f][c];
      GfxRect base = rectKey(f, c);
      float esc = 1.0f + BU_KEY_SCALE * k;
      GfxRect t = { base.x - base.w * (esc - 1.0f) * 0.5f,
                    base.y - base.h * (esc - 1.0f) * 0.5f,
                    base.w * esc, base.h * esc };
      // The matrix stays uniform even when focus changes key.
      { float ar, ag, ab; settings_accent(&ar, &ag, &ab);
        // Letters sit straight on the glass (1.6); only the top action row
        // keeps a faint key shape.
        if (f == 0) gfx_color(t, BU_KEY_RADIUS, 1.0f, 1.0f, 1.0f, 0.10f);
        if (k > 0.01f) {
          gfx_color(t, BU_KEY_RADIUS, ar, ag, ab, k);
        } }
      const char *s;
      if (f > 0) {
        label2[0] = KEYS[(f - 1) * BU_KB_COLS + c]; label2[1] = 0;
        s = label2;
      } else s = (c == 0) ? i18n("space") : (c == 1 ? i18n("apagar") : i18n("limpar"));
      // Two cached rasters (resting and focused ink) crossfaded by k. A colour
      // mixed per frame was a NEW text line every frame of the focus
      // animation: measured ~20-30 rasterizations per key while moving around
      // the keyboard, all competing for the per-frame text budget.
      int ink = settings_ink_focus();
      TxtStyle est = (f > 0) ? TXT_TITLE3 : TXT_PG_END;
      TxtLine l = txt_line(est, s, 224, 224, 224, 255);
      float lx = t.x + (t.w - l.w) * 0.5f, ly = t.y + (t.h - l.h) * 0.5f;
      if (k < 0.99f) txt_draw_alpha(l, lx, ly, 1.0f - k);
      if (k > 0.01f) {
        TxtLine lf = txt_line(est, s, ink, ink, ink, 255);
        txt_draw_alpha(lf, lx, ly, k);
      }
    }
  }
  if(nQuery == 0) {
    float y=BU_KB_Y+BU_KB_ROWS*BU_KB_STEP+82.0f;   // below the glass panel
    TxtLine title_text=txt_line(TXT_COND_BODY,"Explore by interest",206,209,216,255);
    txt_draw_alpha(title_text,BU_KB_X,y,1);
    // TWO COLUMNS OF PILLS (1.8.0): six lines of small text were hard to read
    // from the sofa. Same width as the keyboard above, so the edges line up.
    { float w=(BU_KB_W-14.0f)*.5f, h=58.0f, y0=y+(float)title_text.h+16.0f;
      for(int i=0;i<BU_SHORTCUTS_N;i++) {
        GfxRect r={BU_KB_X+(float)(i%2)*(w+14.0f), y0+(float)(i/2)*(h+12.0f), w, h};
        button_pill(r,shortcutsSearch[i],NULL,shortcutA[i],1,0,1.0f);
      } }
  } else {
    float y=BU_KB_Y+BU_KB_ROWS*BU_KB_STEP+18.0f;
    const char *d1=nRow?i18n("→   Results"):i18n("OK   Type");
    TxtLine hint=txt_line(TXT_CAPTION2,d1,150,154,163,255);
    txt_draw_alpha(hint,BU_KB_X,y,.9f);
  }
}

// Web's empty state: title 56/600 and support 24/400 rgb(179,179,179). Here it
// goes on the RIGHT, in place of the rows, because the central strip is taken by
// the keyboard.
static void drawEmpty(void) {
  int loading = nQuery >= 2 && desc_search_loading();
  const char *t1 = loading ? "Searching addons..."
                 : nQuery >= 2 ? "No titles received" : "What are we watching?";
  const char *t2 = loading ? "Movies and shows appear as soon as each catalog responds."
                 : nQuery >= 2 ? "Results from your addons show up here."
                 : "Type at least 2 letters of a movie or show.";
  TxtLine l1 = txt_line(TXT_COND_TITLE2, t1, 255, 255, 255, 255);
  TxtLine l2 = txt_line(TXT_COND_DET_META, t2, 179, 179, 179, 255);
  float cx = BU_RES_X + (BU_DIR - BU_RES_X) * 0.5f;
  float y = BU_RES_Y + 180.0f;
  txt_draw_alpha(l1, cx - l1.w * 0.5f, y, 0.96f);
  txt_draw_alpha(l2, cx - l2.w * 0.5f, y + l1.h + 18.0f, 0.85f);
  if (nQuery >= 2 && !loading) {
    TxtLine help = txt_line(TXT_CAPTION2,
        "If nothing appears, check the connection or try another name.", 179, 183, 190, 255);
    txt_draw(help, cx - help.w * 0.5f, y + l1.h + l2.h + 42);
  }
}

// Recent searches, in place of the empty state. Term: resting surface
// 0.10/0.11/0.13 (that of the Library rows — it is the owner's content, not a
// command) and full highlight on focus, with the diffuse light of buttons.h behind and the
// ink of settings_ink_focus(). "Limpar": the SECONDARY of buttons.h (outline
// only at rest), so as not to be read as one more term a meter away from it.
// The hint below says what OK and held OK do — without it the removal is
// invisible. During the press, a thin strip at the base of the pill fills up to
// NV_HOLD_MS: it is the warning "release now and it does not delete".
static void drawRecent(Uint32 now) {
  int n = recent_searches_n(), i, lin = 0;
  float x = BU_RES_X, y = BU_REC_Y, maxW = BU_DIR - BU_RES_X;
  const char *clear = i18n("Clear");
  TxtLine tt = txt_line(TXT_COND_TITLE3, i18n("Recent searches"), 255, 255, 255, 255);
  txt_draw(tt, BU_RES_X, BU_RES_Y);
  nRecLayout = 0;
  for (i = 0; i <= n && i < BU_REC_ITEMS; i++) {
    float f = animRec[i];
    float w;
    TxtLine l = { 0 };
    if (i < n) {
      l = txt_line_cut(TXT_DET_BUTTON, recent_searches_term(i), 235, 235, 235, 255,
                          maxW - 2.0f * BU_REC_PADX);
      w = (float)l.w + 2.0f * BU_REC_PADX;
    } else {
      w = button_width(clear, NULL, 0);
    }
    if (x > BU_RES_X && x + w > BU_DIR) { x = BU_RES_X; y += BU_REC_LINE; lin++; }
    recRect[i] = (GfxRect){ x, y, w, BU_REC_H };
    recLin[i] = lin;
    nRecLayout = i + 1;
    if (i < n) {
      float ar, ag, ab;
      settings_accent(&ar, &ag, &ab);
      button_light(recRect[i], f, 1.0f);
      if (f > 0.01f) gfx_color(recRect[i], NV_RADIUS_PILL, ar, ag, ab, f);
      if (f < 0.99f) gfx_color(recRect[i], NV_RADIUS_PILL, 0.10f, 0.11f, 0.13f, 1.0f - f);
      txt_draw_ink(TXT_DET_BUTTON, recent_searches_term(i), maxW - 2.0f * BU_REC_PADX,
                   235, settings_ink_focus(), f, x + BU_REC_PADX, y + (BU_REC_H - l.h) * 0.5f, 1.0f);
    } else {
      button_pill(recRect[i], clear, NULL, f, 0, 0, 1.0f);
    }
    if (panel == 2 && i == focusRec && okPress && !okLong) {
      float p = anim_clamp((now - okSince) / (float)NV_HOLD_MS, 0.0f, 1.0f);
      int t = settings_ink_focus();
      GfxRect bar = { x + BU_REC_PADX, y + BU_REC_H - 10.0f,
                        (w - 2.0f * BU_REC_PADX) * p, 4.0f };
      if (bar.w > 1.0f) gfx_color(bar, 0.5f, t / 255.0f, t / 255.0f, t / 255.0f, 0.9f);
    }
    x += w + BU_REC_GAP;
  }
  { TxtLine d = txt_line(TXT_CAPTION2, i18n("OK   Search again      Hold OK   Remove"),
                           150, 153, 162, 255);
    txt_draw_alpha(d, BU_RES_X, y + BU_REC_H + 32.0f, 0.9f); }
}

static void drawResults(Uint32 now) {
  // One sweep per new focus on the results grid (reveal.h).
  float sweepFocus = reveal_sweep(&revSweep, panel == 1
                                 ? focusRes.row * 64 + focusRes.column : -1, now);
  hasItemFocus = 0;
  if (nQuery == 0) {
    if (panel == 2 && recentVisible()) drawRecent(now);
    else { nRecLayout = 0; discover_draw(now,panel==3); }
    return;
  }
  nRecLayout = 0;
  if (nRow == 0) { drawEmpty(); return; }

  gfx_crop(BU_RES_X - 8.0f, BU_RES_Y - 30.0f,
              (BU_DIR - BU_RES_X) + 16.0f, BU_RES_AREA_H + 30.0f);

  for (int r = 0; r < nRow; r++) {
    float ry = BU_RES_Y + r * NV_SEARCH_ROW_STEP - scrollY;
    if (ry > NV_SCREEN_H + 100.0f || ry + NV_SEARCH_ROW_STEP < -100.0f) continue;

    // Catalog title 48/600 and the origin 20/400 right below (margin-top 4).
    TxtLine tt = txt_line_cut(TXT_COND_TITLE3, row_i[r].title_text, 255, 255, 255, 255,
                                  BU_DIR - BU_RES_X);
    txt_draw(tt, BU_RES_X, ry);
    if (row_i[r].origin) {
      char org[96];
      snprintf(org, sizeof org, i18n("from %s"), row_i[r].origin);
      TxtLine ts = txt_line_cut(TXT_COND_CAPTION2, org, 179, 179, 179, 255,
                                   BU_DIR - BU_RES_X);
      txt_draw_alpha(ts, BU_RES_X, ry + NV_SEARCH_ROW_SUB, 0.95f);
    }

    float cardY = ry + NV_SEARCH_ROW_RAIL;
    // Two passes: the focused item has to stay ON TOP of the neighbors, otherwise the
    // border of the poster beside it cuts the focus ring.
    for (int pass = 0; pass < 2; pass++)
      for (int c = 0; c < row_i[r].n && c < BU_MAX_BY_ROW; c++) {
        float f = animRes[r][c];
        if ((pass == 1) != (f > 0.01f)) continue;
        const CatItem *ci = cat_item(row_i[r].items[c]);
        if (!ci) continue;

        float px = BU_RES_X + c * NV_SEARCH_CARD_STEP - scrollX[r];
        float scale = 1.0f + 0.055f * f;
        float baseW = NV_SEARCH_CARD_W * scale;
        float ph = NV_SEARCH_POSTER_H * scale;
        float intro = r == expRow ? expOpens : 0.0f;
        float extra = (ph * 16.0f / 9.0f - baseW) * intro;
        if (extra < 0.0f) extra = 0.0f;
        if (r == expRow && c > expColumn) {
          float escF = 1.0f + 0.055f * animRes[r][expColumn];
          px += (NV_SEARCH_POSTER_H * escF * 16.0f / 9.0f
                 - NV_SEARCH_CARD_W * escF) * intro;
        }
        if (px > BU_DIR || px + NV_SEARCH_CARD_W < BU_RES_X - NV_SEARCH_CARD_W) continue;
        float opens = r == expRow && c == expColumn ? intro : 0.0f;
        float pw = baseW + extra * (opens > 0.0f);
        // The addon's subtitle sits right above. Anchoring the top of the poster to the
        // track lets the enlargement happen downward without covering that text.
        GfxRect poster = { px - (baseW - NV_SEARCH_CARD_W) * 0.5f,
                           cardY, pw, ph };
        float ar, ag, ab;
        // Focus is a short approach, not a jump in size: the poster
        // comes forward with the theme color and the caption follows the movement.
        //
        // THE DIVISOR IS THE HEIGHT. It was `/ NV_SEARCH_CARD_W`, and on a poster
        // (portrait) the width is the SHORTER side — but FS_SDF's `r` is measured
        // against the half-HEIGHT, so 22/248 asked for 0.089 of 372, that is 33 px
        // instead of the web's 22. Same mistake that was in home.c and detail.c.
        float radius = NV_SEARCH_RADIUS / NV_SEARCH_POSTER_H;
        if (f > 0.01f && !eyes_card(poster, radius, f, 1.0f)) {
          GfxRect light = { poster.x - 22.0f, poster.y - 22.0f,
                          poster.w + 44.0f, poster.h + 44.0f };
          settings_accent(&ar, &ag, &ab);
          gfx_rect(light, 0, GFX_SHADOW, 1.0f, 0, 0, 0.5f,
                   ar, ag, ab, 0.24f * f);
          // 3 px against the poster and CONCENTRIC: the ring grew 3 px on
          // each side but reused the poster's normalized radius, so its corner
          // closed ~3 px earlier than it should.
          gfx_ring_outside(poster, radius, 0.0f, 3.0f, ar, ag, ab, f);
        }

        const char *art_img = opens > 0.5f && ci->backdrop[0] ? ci->backdrop
                         : ci->poster[0] ? ci->poster
                         : (ci->backdrop[0] ? ci->backdrop : NULL);
        if (art_img && tex_failed(art_img)) {
          const char *alternative = art_img == ci->poster ? ci->backdrop : ci->poster;
          if (alternative[0] && !tex_failed(alternative)) art_img = alternative;
        }
        if (opens > 0.01f && ci->backdrop[0] && opens <= 0.5f)
          (void)tex_get_larg(ci->backdrop, ph * 16.0f / 9.0f);
        GLuint tex = art_img ? tex_get_larg(art_img, poster.w) : 0;
        if (!tex && opens > 0.5f && ci->poster[0]) {
          art_img = ci->poster;
          tex = tex_get_larg(art_img, baseW);
        }
        float aArt = reveal_art(&revRes[r][c], tex != 0, now);
        if (tex) {
          // Without the aspect the 2:3 art stretches; and the poster is precisely where this
          // jumps out, because they all sit side by side.
          if (aArt < 0.999f)
            gfx_color(poster, radius, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G,
                    NV_COLOR_SKELETON_B, 1.0f);
          gfx_tex_aspect_current = tex_aspect(art_img);
          if (panel == 1 && focusRes.row == r && focusRes.column == c)
            gfx_sweep_current = sweepFocus;
          gfx_rect(poster, tex, GFX_CARD, f, 0.0f, 0.0f, radius, 0, 0, 0, aArt);
          gfx_sweep_current = 0.0f;
          gfx_tex_aspect_current = 0.0f;
        } else {
          // VISIBLE skeleton, the same as the home's: #2C2C2C. See the note there — a
          // background-toned placeholder reads as a broken card, not as loading. With the
          // light passing while the art may still arrive.
          if (art_img && !tex_failed(art_img))
            gfx_skeleton(poster, radius, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G,
                          NV_COLOR_SKELETON_B, 1.0f);
          else if (settings_style16())
            art_missing_draw(poster, radius, ci->title_text, 0, 1.0f);
          else
            gfx_color(poster, radius, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G,
                    NV_COLOR_SKELETON_B, 1.0f);
        }

        // Same labels as the Home cards (card_label.h).
        card_labels(ci, poster.x, poster.y, poster.w, poster.h, f, aArt * (1.0f - opens));

        if (opens > 0.5f) {
          gfx_rect(poster, 0, GFX_VEIL, 0, 0, 0, radius, 0, 0, 0,
                   (opens - 0.5f) * 1.45f);
          { GLuint logo = ci->logo[0] ? tex_get_larg(ci->logo, poster.w * 0.42f) : 0;
            float asp = logo ? tex_aspect(ci->logo) : 0.0f;
            if (logo && asp > 0.0f) {
              float lw = poster.w * 0.42f, lh = lw / asp;
              if (lh > 80.0f) { lh = 80.0f; lw = lh * asp; }
              gfx_rect((GfxRect){poster.x + 20.0f, poster.y + poster.h - lh - 20.0f,
                                  lw, lh}, logo,
                       tex_brand_dark(ci->logo) ? GFX_BRAND : GFX_TEXT,
                       0, 0, 0, 0, 1, 1, 1, opens);
            } else {
              TxtLine name_str = txt_line_cut(TXT_COND_CALLOUT, ci->title_text,
                                              255, 255, 255, 255, poster.w - 40.0f);
              txt_draw_alpha(name_str, poster.x + 20.0f,
                                 poster.y + poster.h - name_str.h - 22.0f, opens);
            } }
        }

        // Name 28/500 white at 8 from the poster; year 20/400 rgb(179) at 4 from the name.
        TxtLine tn = txt_line_cut(TXT_COND_CALLOUT, ci->title_text, 255, 255, 255, 255,
                                      baseW);
        float ny = poster.y + poster.h + NV_SEARCH_NAME_GAP;
        txt_draw_alpha(tn, poster.x, ny,
                           anim_mix(0.82f, 1.0f, f) * (1.0f - opens));
        if (ci->meta[0]) {
          TxtLine td = txt_line_cut(TXT_COND_CAPTION2, ci->meta, 179, 179, 179, 255,
                                        baseW);
          txt_draw_alpha(td, poster.x, ny + tn.h + NV_SEARCH_DATA_GAP,
                             0.92f * (1.0f - opens));
        }

        if (panel == 1 && focus_index(&focusRes, r, c)) {
          itemFocus.idx_ = row_i[r].items[c];
          itemFocus.rect   = poster;
          itemFocus.art_img   = ci->backdrop[0] ? ci->backdrop : ci->poster;
          itemFocus.title_text = ci->title_text;
          itemFocus.genre_name = ci->genre_name;
          itemFocus.meta   = ci->meta;
          hasItemFocus = 1;
        }
        rectRes[r][c] = poster;
        // The expanded card can go beyond the results' clip. The cursor's
        // target covers only the part the person really sees.
        { float x0 = poster.x > BU_RES_X ? poster.x : BU_RES_X;
          float y0 = poster.y > BU_RES_Y - 30.0f ? poster.y : BU_RES_Y - 30.0f;
          float x1 = poster.x + poster.w < BU_DIR ? poster.x + poster.w : BU_DIR;
          float limitY = BU_RES_Y + BU_RES_AREA_H;
          float y1 = poster.y + poster.h < limitY ? poster.y + poster.h : limitY;
          pointer_target(x0, y0, x1 - x0, y1 - y0,
                        pointerResultFocus, NULL, r, c); }
      }
  }
  gfx_no_crop();
}

void search_draw(Uint32 now) {
  // Background #0d0d0d, measured in the web's .search-screen-shell — darker than the
  // home's gray, and the web uses the same tone on both.
  GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  // The screen was already cleared with THIS SAME COLOR by glClearColor/glClear in
  // main.c before app_draw. Painting over it was a full-screen layer
  // thrown away per frame — and the dominant cost on this GPU is fill
  // rate (gfx.c records that TWO full-screen layers dropped the
  // Mali-G71 to ~40fps). Do not put back without first changing the clear color.
  (void)screen;
  // 1.6 look: blurred home art behind everything, and the field plus the
  // keyboard inside one frosted glass panel.
  settings_bg_blurred();
  { GfxRect glass = { BU_KB_X - 22.0f, BU_HEAD_Y - 22.0f, BU_KB_W + 44.0f,
                      BU_KB_Y + BU_KB_ROWS * BU_KB_STEP + 64.0f - (BU_HEAD_Y - 22.0f) };
    gfx_color(glass, 30.0f / glass.w, 0.78f, 0.80f, 0.84f, 0.18f);
    gfx_rect(glass, 0, GFX_RING, 0, 0.0025f, 0, 30.0f / glass.w, 1.0f, 1.0f, 1.0f, 0.20f); }
  drawHeader(now);
  drawKeyboard();
  drawResults(now);
}
