// "Trocar arte" (#142). See art_swap.h for what the screen does and where each
// thumbnail comes from; here live the TMDB thread, the grid and the preview.
#include "art_swap.h"
#include "art_choice.h"
#include "hero_art.h"
#include "settings.h"
#include "discovery.h"
#include "buttons.h"
#include "gfx.h"
#include "lang.h"
#include "js.h"
#include "layout.h"
#include "detail.h"
#include "pointer.h"
#include "net.h"
#include "tex_cache.h"
#include "text.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Ceiling per tab. TMDB has a title with 68 backdrops (Um Sonho de Liberdade,
// measured on 09/23); 36 is seven and a half grid rows, more than anyone
// goes through with the controller — and each one is a 300 px texture in the cache.
#define TA_MAX 36
#define TA_TMDB_BGS 28
#define TA_TMDB_LOGOS  16

typedef struct {
  char url[ART_PICK_URL];   // what goes to disk (empty = Automatico)
  char shows[512];        // what the thumbnail requests (Automatico: the rule)
  char label2[40];
} TaCand;

static TaCand cand[2][TA_MAX];
static int nCand[2];
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static int gen;          // a thread from an earlier opening doesn't publish here
static int fetching;         // the TMDB thread hasn't responded yet

static int is_open;
static float spring;           // 0..1, entrada e saida
static int tab;              // 0 fundos, 1 logos
static int inTab;            // focus on the tabs row (and not on the grid)
static int focus[2];          // index into cand[aba], not into the visible list
static int top[2];          // primeira linha visivel da grade
static int okWentDown;
static int changed;
static Uint32 focusSince;
static CatItem item;
static char key2[64];
static char chosen[2][ART_PICK_URL];   // what was in effect on opening
static char preview[512];                 // background already ready on full screen
static char previewLogo[512];             // logo already ready ("" = name only)
static int  previewLogoHas;

// --- grid (1920x1080 layout px) ---------------------------------------
// Five thumbnails per row, two rows visible: 5x304 + 4x24 = 1616 fits
// in the page's 96 margin with room to spare. The first row starts at 628 so the
// top half of the screen stays whole for the preview — and so that what is being
// chosen, the background, is the subject.
#define TA_COLS   5
#define TA_LINES 2
#define TA_W      304.0f
#define TA_H      171.0f
#define TA_GAP    24.0f
#define TA_X0     96.0f
#define TA_Y0     628.0f
#define TA_STEP  (TA_H + 48.0f)

// THE SAME PHOTO at another size counts as a duplicate: the catalog sends the TMDB
// backdrop at w1280 and the /images list comes with the same file.
static void keyPhoto(const char *u, char *k, size_t n) {
  const char *p = u ? strstr(u, "/t/p/") : NULL;
  const char *name_str = p ? strchr(p + 5, '/') : NULL;
  snprintf(k, n, "%s", name_str ? name_str : (u ? u : ""));
}

// Call with the lock.
static int alreadyHas(int a, const char *url) {
  char k[512], k2[512];
  int i;
  keyPhoto(url, k, sizeof k);
  for (i = 0; i < nCand[a]; i++) {
    keyPhoto(cand[a][i].shows, k2, sizeof k2);
    if (k2[0] && !strcmp(k, k2)) return 1;
  }
  return 0;
}

// Call with the lock. `url` is what gets saved; `mostra` what the thumbnail requests
// (NULL = the url itself).
static void by(int a, const char *url, const char *shows, const char *label2) {
  TaCand *c;
  if (nCand[a] >= TA_MAX) return;
  if (!shows) shows = url;
  if (!shows || !shows[0] || strlen(url ? url : "") >= ART_PICK_URL) return;
  if (nCand[a] > 0 && alreadyHas(a, shows)) return;
  c = &cand[a][nCand[a]++];
  snprintf(c->url, sizeof c->url, "%s", url ? url : "");
  snprintf(c->shows, sizeof c->shows, "%s", shows);
  snprintf(c->label2, sizeof c->label2, "%s", label2 ? label2 : "");
}

// --- the TMDB thread ----------------------------------------------------------
typedef struct {
  int ger;
  char imdb[32];
  long tmdb;
  int series2;
  char language[4];
} TaRequest;

typedef struct { char fp[96]; char iso[8]; double rating; } TaImg;

// Without a language first (it's the photo without lettering, the one that matches our
// logo), then the most voted.
static int cmpBg(const void *a, const void *b) {
  const TaImg *x = (const TaImg *)a, *y = (const TaImg *)b;
  int sx = x->iso[0] != 0, sy = y->iso[0] != 0;
  if (sx != sy) return sx - sy;
  return x->rating < y->rating ? 1 : x->rating > y->rating ? -1 : 0;
}

static const char *languageTarget;
// Logo: the interface language's, then without a language, then English.
static int weightLogo(const TaImg *x) {
  if (languageTarget && !strcmp(x->iso, languageTarget)) return 0;
  if (!x->iso[0]) return 1;
  if (!strcmp(x->iso, "en")) return 2;
  return 3;
}
static int cmpLogo(const void *a, const void *b) {
  const TaImg *x = (const TaImg *)a, *y = (const TaImg *)b;
  int px = weightLogo(x), py = weightLogo(y);
  if (px != py) return px - py;
  return x->rating < y->rating ? 1 : x->rating > y->rating ? -1 : 0;
}

static int readImages(const char *body_text, const char *field, TaImg *v, int max) {
  const char *p = js_array(body_text, NULL, field);
  int n = 0;
  while (p && n < max) {
    const char *f = js_end(p);
    TaImg *m = &v[n];
    memset(m, 0, sizeof *m);
    js_text(p, f, "file_path", m->fp, sizeof m->fp);
    js_text(p, f, "iso_639_1", m->iso, sizeof m->iso);
    m->rating = js_num(p, f, "vote_average", 0.0);
    { size_t L = strlen(m->fp);
      // SVG doesn't decode (see hero_art_url_logo): out before becoming a
      // thumbnail that fails.
      if (m->fp[0] == '/' && !(L > 4 && !strcmp(m->fp + L - 4, ".svg"))) n++; }
    p = js_next(f);
  }
  return n;
}

static void *threadTmdb(void *arg) {
  TaRequest *q = (TaRequest *)arg;
  const char *keyApi = desc_key_tmdb_fallback();
  char api[512];
  char *resp;
  long id = q->tmdb;
  int series2 = q->series2;
  if (!keyApi[0]) goto end_pos;
  if (id <= 0 && !strncmp(q->imdb, "tt", 2)) {
    const char *v;
    snprintf(api, sizeof api,
             "https://api.themoviedb.org/3/find/%s?api_key=%s&external_source=imdb_id",
             q->imdb, keyApi);
    resp = net_download(api, 8);
    if (!resp) goto end_pos;
    v = js_array(resp, NULL, series2 ? "tv_results" : "movie_results");
    if (!v) { v = js_array(resp, NULL, series2 ? "movie_results" : "tv_results"); if (v) series2 = !series2; }
    if (v) id = (long)js_num(v, js_end(v), "id", 0.0);
    free(resp);
  }
  if (id <= 0) goto end_pos;
  // include_image_language applies to both lists: the backdrop without a language
  // (null) is what we want first; the logo in the interface language. English
  // stays as a fallback in both.
  snprintf(api, sizeof api,
           "https://api.themoviedb.org/3/%s/%ld/images?include_image_language=%s%snull,en&api_key=%s",
           series2 ? "tv" : "movie", id, q->language,
           q->language[0] && strcmp(q->language, "en") ? "," : "", keyApi);
  if (!q->language[0] || !strcmp(q->language, "en"))
    snprintf(api, sizeof api,
             "https://api.themoviedb.org/3/%s/%ld/images?include_image_language=null,en&api_key=%s",
             series2 ? "tv" : "movie", id, keyApi);
  resp = net_download(api, 8);
  if (!resp) goto end_pos;
  // ON THE HEAP, and not static: closing and reopening quickly leaves TWO threads in flight
  // (the old one only discards the result at the end), and both would write to the same
  // table. ~11 KB per opening.
  { TaImg *bgs = (TaImg *)malloc(64 * sizeof *bgs);
    TaImg *logos = (TaImg *)malloc(40 * sizeof *logos);
    int nf, nl, i;
    if (!bgs || !logos) { free(bgs); free(logos); free(resp); goto end_pos; }
    nf = readImages(resp, "backdrops", bgs, 64);
    nl = readImages(resp, "logos", logos, 40);
    free(resp);
    qsort(bgs, (size_t)nf, sizeof *bgs, cmpBg);
    // qsort doesn't pass context: the language goes via a static, under the lock so
    // two threads don't swap each other's language in the middle of the sort.
    pthread_mutex_lock(&lock);
    languageTarget = q->language;
    qsort(logos, (size_t)nl, sizeof *logos, cmpLogo);
    languageTarget = NULL;
    pthread_mutex_unlock(&lock);
    pthread_mutex_lock(&lock);
    if (q->ger == gen) {
      char url[256], rot[40];
      for (i = 0; i < nf && i < TA_TMDB_BGS; i++) {
        // w1280 is the CARD size; full screen goes up via quality
        // (hero_art_url_choice_big) and the thumbnail goes down to w300.
        snprintf(url, sizeof url, "https://image.tmdb.org/t/p/w1280%s", bgs[i].fp);
        if (bgs[i].iso[0]) snprintf(rot, sizeof rot, "TMDB · %.2s", bgs[i].iso);
        else snprintf(rot, sizeof rot, "TMDB");
        { char *c; for (c = rot; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32; }
        by(0, url, NULL, rot);
      }
      for (i = 0; i < nl && i < TA_TMDB_LOGOS; i++) {
        snprintf(url, sizeof url, "https://image.tmdb.org/t/p/w500%s", logos[i].fp);
        if (logos[i].iso[0]) snprintf(rot, sizeof rot, "TMDB · %.2s", logos[i].iso);
        else snprintf(rot, sizeof rot, "TMDB");
        { char *c; for (c = rot; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32; }
        by(1, url, NULL, rot);
      }
    }
    pthread_mutex_unlock(&lock);
    free(bgs);
    free(logos);
  }
end_pos:
  pthread_mutex_lock(&lock);
  if (q->ger == gen) fetching = 0;
  pthread_mutex_unlock(&lock);
  free(q);
  return NULL;
}

// --- abrir / fechar ----------------------------------------------------------
static int ehSeries(void) { return !strcmp(item.kind, "series"); }

void art_swap_open(const CatItem *it) {
  const char *u;
  char tt[32] = "";
  if (!it) return;
  item = *it;
  hero_art_id_choice(&item, key2, sizeof key2);
  if (!key2[0]) return;
  is_open = 1; tab = 0; inTab = 0; okWentDown = 0; changed = 0;
  focus[0] = focus[1] = 0; top[0] = top[1] = 0;
  preview[0] = previewLogo[0] = 0; previewLogoHas = 0;
  focusSince = SDL_GetTicks();
  { const char *f = art_pick_bg(key2), *l = art_pick_logo(key2);
    snprintf(chosen[0], sizeof chosen[0], "%s", f ? f : "");
    snprintf(chosen[1], sizeof chosen[1], "%s", l ? l : ""); }
  if (!strncmp(item.imdb, "tt", 2)) {
    size_t i = 0;
    while (item.imdb[i] && item.imdb[i] != ':' && i + 1 < sizeof tt) { tt[i] = item.imdb[i]; i++; }
    tt[i] = 0;
  }

  pthread_mutex_lock(&lock);
  gen++;
  nCand[0] = nCand[1] = 0;
  // AUTOMATICO: what the page would show with no choice at all — the SAME
  // logic as artOfLive in detail.c, with the choice suspended.
  hero_art_choice_suspend(1);
  u = hero_art_url_highlight(&item, settings_hero_source(), settings_hero_art_different());
  if (!u && item.poster[0]) u = item.poster;
  // ALWAYS at position 0, even with no artwork at all (empty thumbnail): it is the only
  // way back to the rule, and choose() counts on it being there.
  { TaCand *c = &cand[0][nCand[0]++];
    snprintf(c->url, sizeof c->url, "%s", "");
    snprintf(c->shows, sizeof c->shows, "%s", u ? u : "");
    snprintf(c->label2, sizeof c->label2, "%s", "Automatic"); }
  { const char *l = item.logo[0] ? hero_art_url_logo(item.logo) : NULL;
    // With no logo at all Automatico still exists: the thumbnail shows the written
    // name, which is what the page draws.
    TaCand *c = &cand[1][nCand[1]++];
    snprintf(c->url, sizeof c->url, "%s", "");
    snprintf(c->shows, sizeof c->shows, "%s", l ? l : "");
    snprintf(c->label2, sizeof c->label2, "%s", "Automatic"); }
  hero_art_choice_suspend(0);
  // THE CURRENT CHOICE RIGHT AFTER AUTOMATICO: it may have come from a TMDB
  // list that isn't responding today, and reopening the screen to check has
  // to show (and focus) the photo that is in effect. The same photo coming from the thread
  // later falls out as a duplicate.
  if (chosen[0][0]) by(0, chosen[0], NULL, "Your pick");
  if (chosen[1][0]) {
    const char *l = hero_art_url_logo(chosen[1]);
    if (l) { char m[512]; snprintf(m, sizeof m, "%s", l); by(1, chosen[1], m, "Your pick"); }
  }

  // SINGLE-SOURCE BACKGROUNDS, in the order of art_swap.h.
  { static const struct { int source2; const char *rot; } F[] = {
      { HERO_ART_CATALOG, "Catalog" }, { HERO_ART_METAHUB, "Metahub" },
      { HERO_ART_APPLE, "Apple TV" } };
    int i;
    for (i = 0; i < (int)(sizeof F / sizeof *F); i++) {
      u = hero_art_url_source(&item, F[i].source2);
      if (u && u[0]) { char copy[512]; snprintf(copy, sizeof copy, "%s", u);
                       by(0, copy, NULL, F[i].rot); }
    } }
  if (item.backdropTmdb[0]) by(0, item.backdropTmdb, NULL, "TMDB");
  // LOGOS: the catalog's (if it isn't the same as Automatico's) and the metahub's.
  if (item.logo[0]) by(1, item.logo, hero_art_url_logo(item.logo), "Catalog");
  if (tt[0]) {
    char m[160];
    snprintf(m, sizeof m, "https://images.metahub.space/logo/medium/%s/img", tt);
    by(1, m, NULL, "Metahub");
  }
  // FOCUS STARTS ON THE CURRENT CHOICE, and not on Automatico: reopening to
  // check mustn't look like the choice was lost.
  { int a, i;
    for (a = 0; a < 2; a++)
      for (i = 1; i < nCand[a]; i++)
        if (chosen[a][0] && !strcmp(cand[a][i].url, chosen[a])) focus[a] = i; }
  fetching = 0;
  { TaRequest *q = (TaRequest *)calloc(1, sizeof *q);
    if (q && (tt[0] || item.tmdb > 0)) {
      pthread_t f;
      q->ger = gen;
      snprintf(q->imdb, sizeof q->imdb, "%s", tt);
      q->tmdb = item.tmdb;
      q->series2 = ehSeries();
      snprintf(q->language, sizeof q->language, "%.2s", desc_tmdb_lang());
      fetching = 1;
      if (pthread_create(&f, NULL, threadTmdb, q) == 0) pthread_detach(f);
      else { fetching = 0; free(q); }
    } else free(q);
  }
  pthread_mutex_unlock(&lock);
  printf("[art] swap art of %s: %d background(s), %d logo(s) before TMDB\n",
         key2, nCand[0], nCand[1]);
  fflush(stdout);
}

void art_swap_close(void) {
  if (!is_open) return;
  is_open = 0;
  pthread_mutex_lock(&lock);
  gen++;             // the thread still in flight discards the result
  fetching = 0;
  pthread_mutex_unlock(&lock);
}

int art_swap_is_open(void) { return is_open; }
float art_swap_visible(void) { return spring; }

int art_swap_consume_change(void) { int v = changed; changed = 0; return v; }

// --- visible list -----------------------------------------------------------
// The thumbnail that failed (Apple without the title, 404)
// leaves the grid. Automatico never leaves: it is the way back.
static int visible_ones(int a, int *v) {
  int i, n = 0;
  for (i = 0; i < nCand[a]; i++) {
    if (i > 0 && tex_failed(cand[a][i].shows)) continue;
    v[n++] = i;
  }
  return n;
}
static int posOf(const int *v, int n, int c) {
  int i, best = 0;
  for (i = 0; i < n; i++) { if (v[i] == c) return i; if (v[i] < c) best = i; }
  return best;
}

static const char *urlPreview(const TaCand *c, int a) {
  if (a == 0) return c->url[0] ? hero_art_url_choice_big(c->url) : c->shows;
  return c->shows;
}

void art_swap_update(float dt) {
  float target = is_open ? 1.0f : 0.0f;
  float step = dt * 7.0f;
  if (spring < target) spring = spring + step > target ? target : spring + step;
  else if (spring > target) spring = spring - step < target ? target : spring - step;
  if (!is_open) return;
  pthread_mutex_lock(&lock);
  { int v[TA_MAX], n = visible_ones(tab, v), p;
    if (n > 0) {
      p = posOf(v, n, focus[tab]);
      focus[tab] = v[p];
      // The focused row is always the one seen.
      if (p / TA_COLS < top[tab]) top[tab] = p / TA_COLS;
      if (p / TA_COLS >= top[tab] + TA_LINES) top[tab] = p / TA_COLS - TA_LINES + 1;
      // PREVIEW: only switches when the focus's large texture is already ready — the
      // page never flashes to empty between one photo and another. Requested only
      // after the focus stops (see art_swap.h).
      if (SDL_GetTicks() - focusSince >= 200) {
        const TaCand *c = &cand[tab][focus[tab]];
        const char *u = urlPreview(c, tab);
        if (tab == 0 && u && u[0]) {
          if (tex_get_hero(u)) snprintf(preview, sizeof preview, "%s", u);
        } else if (tab == 1) {
          if (!u || !u[0]) { previewLogo[0] = 0; previewLogoHas = 1; }
          else if (tex_get_larg_any(u, NV_DETW_LOGO_MAXW * 0.62f)) {
            snprintf(previewLogo, sizeof previewLogo, "%s", u); previewLogoHas = 1;
          }
        }
      }
    } }
  pthread_mutex_unlock(&lock);
}

const char *art_swap_preview_bg(void) {
  if (!is_open || !preview[0]) return NULL;
  return preview;
}

// --- teclado -----------------------------------------------------------------
static void choose(void) {
  const TaCand *c = &cand[tab][focus[tab]];
  int m = tab == 0 ? art_pick_set_bg(key2, c->url)
                   : art_pick_set_logo(key2, c->url);
  printf("[art] %s of %s: %s\n", tab == 0 ? "background" : "logo", key2,
         c->url[0] ? c->url : "auto");
  fflush(stdout);
  if (m) changed = 1;
  art_swap_close();
}

static void move(int dx, int dy) {
  int v[TA_MAX], n, p, target;
  pthread_mutex_lock(&lock);
  n = visible_ones(tab, v);
  p = posOf(v, n, focus[tab]);
  if (inTab) {
    if (dx) {
      int new2 = tab + dx;
      if (new2 >= 0 && new2 <= 1) { tab = new2; preview[0] = 0; focusSince = SDL_GetTicks(); }
    } else if (dy > 0) inTab = 0;
    pthread_mutex_unlock(&lock);
    return;
  }
  target = p;
  if (dx) {
    // Left/right don't change rows: it's a grid, not a strip.
    int col = p % TA_COLS + dx;
    if (col >= 0 && col < TA_COLS && p + dx < n) target = p + dx;
  } else if (dy < 0) {
    if (p < TA_COLS) inTab = 1; else target = p - TA_COLS;
  } else if (dy > 0) {
    if (p + TA_COLS < n) target = p + TA_COLS;
    else if (p / TA_COLS < (n - 1) / TA_COLS) target = n - 1;   // ultima linha curta
  }
  if (target != p && target >= 0 && target < n) { focus[tab] = v[target]; focusSince = SDL_GetTicks(); }
  pthread_mutex_unlock(&lock);
}

void art_swap_event(const SDL_Event *e) {
  if (!is_open) return;
  if (e->type == SDL_KEYDOWN) {
    SDL_Keycode k = e->key.keysym.sym;
    if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
        k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
      art_swap_close();
      return;
    }
    switch (k) {
      case SDLK_LEFT:  move(-1, 0); break;
      case SDLK_RIGHT: move(1, 0); break;
      case SDLK_UP:    move(0, -1); break;
      case SDLK_DOWN:  move(0, 1); break;
      case SDLK_RETURN: case SDLK_KP_ENTER: okWentDown = 1; break;
      default: break;
    }
    return;
  }
  // OK ON RELEASE, and only if the PRESS was here: the KEYUP of the OK that opened this
  // screen (in the page's carousel) arrives after it is open and mustn't choose
  // Automatico by itself — the same defect that detail_event describes.
  if (e->type == SDL_KEYUP && (e->key.keysym.sym == SDLK_RETURN ||
                               e->key.keysym.sym == SDLK_KP_ENTER)) {
    if (!okWentDown) return;
    okWentDown = 0;
    if (inTab) { inTab = 0; return; }
    choose();
  }
}

// --- ponteiro ----------------------------------------------------------------
static void pointerFocus(int a, int b) {
  if (a < 0) { inTab = 1; if (b != tab) { tab = b; preview[0] = 0; } focusSince = SDL_GetTicks(); return; }
  inTab = 0;
  if (b >= 0 && b < nCand[tab] && focus[tab] != b) { focus[tab] = b; focusSince = SDL_GetTicks(); }
}

// --- desenho -----------------------------------------------------------------
static void drawLogo(const char *u, GfxRect box, float a, int left) {
  GLuint t = u && u[0] ? tex_get_larg_any(u, box.w) : 0;
  float asp, w, h;
  if (!t) {
    TxtLine l = txt_line_cut(box.w > 400 ? TXT_TITLE2 : TXT_DET_META2,
                                 item.title_text, 255, 255, 255, 255, box.w);
    txt_draw_alpha(l, left ? box.x : box.x + (box.w - l.w) * 0.5f,
                       box.y + (box.h - l.h) * 0.5f, a);
    return;
  }
  asp = tex_aspect(u);
  if (asp <= 0.0f) asp = 2.5f;
  w = box.w; h = w / asp;
  if (h > box.h) { h = box.h; w = h * asp; }
  gfx_tex_aspect_current = 0.0f;
  gfx_rect((GfxRect){ left ? box.x : box.x + (box.w - w) * 0.5f,
                      left ? box.y + box.h - h : box.y + (box.h - h) * 0.5f, w, h },
           t, tex_brand_dark(u) ? GFX_BRAND : GFX_TEXT, 0, 0, 0, 0.0f, 1, 1, 1, a);
}

static void drawTab(GfxRect r, const char *rot, int active, int focused, float a) {
  float cr = 0.14f, cg = 0.15f, cb = 0.17f, ink = 235.0f / 255.0f;
  int c;
  if (focused) { ink = settings_accent_ink(&cr, &cg, &cb); button_light(r, 1.0f, a); }
  else if (active) { cr = cg = cb = 0.92f; ink = 0.06f; }
  gfx_color(r, NV_RADIUS_PILL, cr, cg, cb, a);
  c = (int)(ink * 255.0f + 0.5f);
  { TxtLine l = txt_line(TXT_DET_META2, rot, c, c, c, 255);
    txt_draw_alpha(l, r.x + (r.w - l.w) * 0.5f, r.y + (r.h - l.h) * 0.5f, a); }
}

void art_swap_draw(const char *logoPage) {
  float a = spring;
  int v[TA_MAX], n, i, p;
  if (a <= 0.005f) return;
  pointer_layer();
  pthread_mutex_lock(&lock);
  n = visible_ones(tab, v);
  p = posOf(v, n, focus[tab]);

  // THE LOGO, where the page would put it: it is half of the "result" being seen.
  { const char *lg = logoPage;
    if (tab == 1 && previewLogoHas) lg = previewLogo;
    drawLogo(lg, (GfxRect){ NV_DETW2_X, 120.0f, 620.0f, 230.0f }, a, 1); }

  // Bottom VEIL: from the middle down the grid needs a dark floor, and the
  // top half stays clean for the preview.
  // The ramp ends OPAQUE just above the header (measured in the capture: the
  // gray caption vanished over a light background with the ramp starting at 360)
  // and the floor continues from there seamlessly.
  gfx_rect((GfxRect){ 0, 200.0f, NV_SCREEN_W, 340.0f }, 0, GFX_VEIL_LOW,
           0, 0, 0, 0.0f, 0.035f, 0.038f, 0.045f, a);
  gfx_color((GfxRect){ 0, 526.0f, NV_SCREEN_W, NV_SCREEN_H - 526.0f }, 0.0f,
          0.035f, 0.038f, 0.045f, a);

  // HEADER: title, the two tabs and the controller legend.
  { TxtLine t = txt_line(TXT_HEADLINE, "Change artwork", 245, 248, 255, 255);
    float x = TA_X0, y = 540.0f;
    txt_draw_alpha(t, x, y + (52.0f - t.h) * 0.5f, a);
    x += t.w + 36.0f;
    { const char *rot[2] = { i18n("Backdrops"), i18n("Logos") };
      int k;
      for (k = 0; k < 2; k++) {
        TxtLine l = txt_line(TXT_DET_META2, rot[k], 255, 255, 255, 255);
        GfxRect r = { x, y, l.w + 56.0f, 52.0f };
        drawTab(r, rot[k], tab == k, inTab && tab == k, a);
        if (a > 0.3f) pointer_target(r.x, r.y, r.w, r.h, pointerFocus, NULL, -1, k);
        x += r.w + 14.0f;
      } }
    { const char *hint = fetching ? i18n("Finding more artwork…")
                                  : i18n("OK picks  ·  Back cancels");
      TxtLine l = txt_line(TXT_DET_META2, hint, 170, 174, 184, 255);
      txt_draw_alpha(l, NV_SCREEN_W - 96.0f - l.w, y + (52.0f - l.h) * 0.5f, a * 0.9f); } }

  // GRADE.
  for (i = top[tab] * TA_COLS; i < n && i < (top[tab] + TA_LINES) * TA_COLS; i++) {
    const TaCand *c = &cand[tab][v[i]];
    int lin = i / TA_COLS - top[tab], col = i % TA_COLS;
    int focused = !inTab && i == p;
    int current = c->url[0] ? !strcmp(c->url, chosen[tab]) : !chosen[tab][0];
    GfxRect r = { TA_X0 + col * (TA_W + TA_GAP), TA_Y0 + lin * TA_STEP, TA_W, TA_H };
    if (focused) {
      float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
      r.w *= 1.06f; r.h *= 1.06f; r.x = cx - r.w * 0.5f; r.y = cy - r.h * 0.5f;
      { float fr, fg, fb; settings_accent_ink(&fr, &fg, &fb);
        button_light(r, 1.0f, a);
        gfx_color((GfxRect){ r.x - 5, r.y - 5, r.w + 10, r.h + 10 }, 17.0f / (r.h + 10.0f), fr, fg, fb, a); }
    }
    if (a > 0.3f) pointer_target(r.x, r.y, r.w, r.h, pointerFocus, NULL, tab, v[i]);
    if (tab == 0) {
      GLuint t = tex_get_larg(c->shows, TA_W);
      if (t) {
        gfx_tex_aspect_current = tex_aspect(c->shows);
        gfx_rect(r, t, GFX_CARD, 0, 0, 0, 12.0f / r.h, 0, 0, 0, a);
        gfx_tex_aspect_current = 0.0f;
      } else gfx_skeleton(r, 12.0f / r.h, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G, NV_COLOR_SKELETON_B, a);
    } else {
      // Logo over a medium-dark gray: flat black makes the dark logo vanish
      // (GFX_BRAND paints white, but the colored PNG doesn't).
      gfx_color(r, 12.0f / r.h, 0.17f, 0.18f, 0.20f, a);
      drawLogo(c->shows, (GfxRect){ r.x + 28, r.y + 26, r.w - 56, r.h - 52 }, a, 0);
    }
    if (current) {
      GfxRect d = { r.x + r.w - 46.0f, r.y + 10.0f, 36.0f, 36.0f };
      // Disc in the highlight color with the check in the INK that contrasts with it: in the
      // default theme the highlight is white, and a white check vanished on the disc.
      float fr, fg, fb, ink = settings_accent_ink(&fr, &fg, &fb);
      gfx_color(d, NV_RADIUS_PILL, fr, fg, fb, a);
      gfx_icon((GfxRect){ d.x + 8, d.y + 8, 20, 20 }, "check", ink, ink, ink, a);
    }
    { TxtLine l = txt_line_cut(TXT_MINI, i18n(c->label2), focused ? 245 : 170,
                                   focused ? 248 : 174, focused ? 255 : 184, 255, TA_W);
      txt_draw_alpha(l, TA_X0 + col * (TA_W + TA_GAP),
                         TA_Y0 + lin * TA_STEP + TA_H + 12.0f, a); }
  }
  // More rows below: a discreet arrow, so the grid doesn't seem to end.
  if ((top[tab] + TA_LINES) * TA_COLS < n) {
    TxtLine l = txt_line(TXT_MINI, i18n("more below"), 150, 154, 163, 255);
    txt_draw_alpha(l, NV_SCREEN_W - 96.0f - l.w, TA_Y0 + TA_LINES * TA_STEP - 30.0f, a * 0.8f);
  }
  pthread_mutex_unlock(&lock);
}

// --- teste -------------------------------------------------------------------
void art_swap_test_candidate(int a, const char *url, const char *label2) {
  if (a < 0 || a > 1) return;
  pthread_mutex_lock(&lock);
  gen++;          // the real thread, if any, doesn't mix in
  fetching = 0;
  by(a, url, a == 1 ? url : NULL, label2);
  pthread_mutex_unlock(&lock);
}

void art_swap_test_focus(int a, int pos) {
  int v[TA_MAX], n;
  if (a < 0 || a > 1) return;
  pthread_mutex_lock(&lock);
  if (tab != a) preview[0] = 0;
  tab = a; inTab = 0;
  n = visible_ones(a, v);
  if (pos >= 0 && pos < n) focus[a] = v[pos];
  focusSince = SDL_GetTicks() - 1000;   // the preview doesn't wait for rest
  pthread_mutex_unlock(&lock);
}

int art_swap_n(int a) { return a >= 0 && a <= 1 ? nCand[a] : 0; }
