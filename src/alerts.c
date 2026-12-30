#include "alerts.h"
#include "about.h"
#include "anim.h"
#include "art_stack.h"
#include "badges.h"
#include "catalog.h"
#include "eyes.h"
#include "film_light.h"
#include "gfx.h"
#include "hero_art.h"
#include "island.h"
#include "lang.h"
#include "layout.h"
#include "live_color.h"
#include "notices.h"
#include "pointer.h"
#include "schedule.h"
#include "settings.h"
#include "tex_cache.h"
#include "text.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define MAX_ROWS   40
#define PAD        24.0f
#define TOP        92.0f         // the first alert, from the top of the panel
#define ROW_H     112.0f
#define OPEN_H    404.0f         // with a picture; one of words only is as tall as they are
#define ROW_GAP    12.0f
#define REST_MS   140u           // on an alert for this long, and the page turns to it
#define WAIT_MS   700u           // at most, for its logo

typedef struct {
  Notice n;
  char  poster[512], art[512];
  float f, here;                 // how much it is open, and how much it is there at all
  int   leaving;
  float act[2], open;            // open = how tall it is when it is
} Row;
static Row rows[MAX_ROWS];
static int nRows, at, act, isOpen, fresh_;
static float scroll, scrollV, behindK;
static Uint32 restSince;

// What the page behind says about a title.
typedef struct { char imdb[24], name[160], logo[512], art[512], facts[260]; char synopsis[600]; int rating; } Page;
static Page page[2];             // 0 = on its way in, 1 = on its way out
static float pageA[2];
static ArtStack stack;

void alerts_art(const char *imdb, char *poster, char *art, size_t size) {
  int i = imdb && *imdb ? cat_index_by_imdb(imdb) : -1;
  const CatItem *c = i >= 0 ? cat_item(i) : NULL;
  const AgItem *ag;
  const char *u;
  poster[0] = art[0] = 0;
  if (c) {
    snprintf(poster, size, "%s", c->poster);
    u = hero_art_url_highlight(c, settings_hero_source(), settings_hero_art_different());
    snprintf(art, size, "%s", u ? u : "");
  }
  if (!poster[0] && imdb && (ag = schedule_log(imdb)) != NULL) snprintf(poster, size, "%s", ag->poster);
  if (imdb && !strncmp(imdb, "tt", 2)) {
    if (!poster[0]) snprintf(poster, size, "https://images.metahub.space/poster/medium/%.15s/img", imdb);
    if (!art[0]) snprintf(art, size, "https://images.metahub.space/background/medium/%.15s/img", imdb);
  }
}

// ---------------------------------------------------------------------------
// The rows: the same ones while the store changes under them
static int alive(int from, int dir) {
  for (int i = from + dir; i >= 0 && i < nRows; i += dir) if (!rows[i].leaving) return i;
  return -1;
}
static void sync_(int born) {
  static Notice all[MAX_ROWS];
  int k = notices_all(all, MAX_ROWS), i, j;
  for (i = 0; i < nRows; i++) {
    for (j = 0; j < k && strcmp(rows[i].n.id, all[j].id); j++) ;
    if (j == k) rows[i].leaving = 1;
    else { rows[i].n = all[j]; all[j].id[0] = 0; }
  }
  // One that arrives meanwhile stands first, and what is selected stays selected.
  for (j = k - 1; j >= 0; j--) {
    Row *r;
    if (!all[j].id[0]) continue;
    if (nRows == MAX_ROWS) { if (!rows[nRows - 1].leaving) continue; nRows--; }
    memmove(&rows[1], &rows[0], sizeof rows[0] * (size_t)nRows);
    nRows++;
    if (!born) at++;
    r = &rows[0];
    memset(r, 0, sizeof *r);
    r->n = all[j];
    r->here = born ? 1.0f : 0.0f;
    if (r->n.target[0] && r->n.kind != AV_UPDATE) alerts_art(r->n.target, r->poster, r->art, sizeof r->art);
  }
  if (at >= nRows) at = nRows ? nRows - 1 : 0;
}
static float openH(const Row *r) {
  if (r->art[0]) return OPEN_H;
  return 84.0f + txt_block(TXT_DET_SIN, r->n.text, 214, 214, 219, 0, 0, 792.0f - 64, 35, 0, 6) + 98.0f;
}
static float rowH(const Row *r) { return (ROW_H + (r->open - ROW_H) * r->f + ROW_GAP) * anim_smooth(r->here); }
// As tall as what is in it, up to the whole screen.
static float panelH(void) {
  float h = TOP + 12.0f, there = 0;
  for (int i = 0; i < nRows; i++) if (!rows[i].leaving) { h += (i == at ? rows[i].open : ROW_H) + ROW_GAP; there = 1; }
  if (!there) h += 140.0f;
  return h > ISLAND_TALL ? ISLAND_TALL : h;
}
static float listH(void) { return island_rect().h - TOP - 12.0f; }

void alerts_open(void) {
  isOpen = 1; nRows = at = act = 0; scroll = scrollV = 0;
  sync_(1);
  for (int i = 0; i < nRows; i++) rows[i].open = openH(&rows[i]);
  if (nRows) rows[0].f = 1.0f;
  fresh_ = 1;
  restSince = SDL_GetTicks();
  if (behindK <= 0) { memset(page, 0, sizeof page); pageA[0] = pageA[1] = 0; memset(&stack, 0, sizeof stack); }
  island_open(panelH());
}
void alerts_close(void) { isOpen = 0; island_open(0); }
int  alerts_cover(void) { return isOpen && behindK >= .999f; }

static const char *actName(const Row *r, int i) {
  const char *first = notices_action(&r->n);
  if (i == 0 && first) return first;
  if (i == (first ? 1 : 0)) return first ? i18n("Not now") : i18n("Got it");
  return NULL;
}
static int nActs(const Row *r) { return notices_action(&r->n) ? 2 : 1; }

static int press(void) {         // 1 = the list closes
  Row *r = at < nRows ? &rows[at] : NULL;
  int to;
  if (!r || r->leaving) return 1;
  if (act < nActs(r) - 1) return notices_do(&r->n);
  notices_dismiss(r->n.id);
  r->leaving = 1;
  to = alive(at, 1);
  if (to < 0) to = alive(at, -1);
  if (to >= 0) at = to;
  act = 0;
  restSince = SDL_GetTicks();
  return 0;
}

int alerts_key(const SDL_Event *e) {
  SDL_Keycode k = e->key.keysym.sym;
  int to;
  if (k == SDLK_UP || k == SDLK_DOWN) {
    to = alive(at, k == SDLK_UP ? -1 : 1);
    if (to < 0) return k == SDLK_UP && !e->key.repeat;
    at = to; act = 0; restSince = SDL_GetTicks();
    return 0;
  }
  if (e->key.repeat) return 0;
  if (k == SDLK_LEFT) { if (!act) return 1; act = 0; }
  if (k == SDLK_RIGHT && at < nRows && act < nActs(&rows[at]) - 1) act++;
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) return press();
  return 0;
}

// ---------------------------------------------------------------------------
// The page behind
static void pageOf(const Row *r, Page *p) {
  int i;
  const CatItem *c;
  static CatItem full;
  size_t k = 0;
  memset(p, 0, sizeof *p);
  if (!r || !r->n.target[0] || r->n.kind == AV_UPDATE) return;
  snprintf(p->imdb, sizeof p->imdb, "%s", r->n.target);
  snprintf(p->art, sizeof p->art, "%s", r->art);
  i = cat_index_by_imdb(p->imdb);
  c = i >= 0 ? cat_item(i) : NULL;
  if (c) full = *c;
  else {
    const AgItem *ag = schedule_log(p->imdb);
    memset(&full, 0, sizeof full);
    snprintf(full.imdb, sizeof full.imdb, "%s", p->imdb);
    snprintf(full.kind, sizeof full.kind, "%s", r->n.kind == AV_SCHEDULE ? "series" : "movie");
    if (ag) snprintf(full.title_text, sizeof full.title_text, "%s", ag->title_text);
  }
  if (!full.synopsis[0]) about_ask(full.imdb, full.kind, 1, 1);
  about_fill(&full);
  { const char *l = c ? hero_art_logo_session_larg(c, NV_ONE_LOGO_W) : NULL;
    if (l && *l) snprintf(p->logo, sizeof p->logo, "%s", l);
    else if (!strncmp(p->imdb, "tt", 2)) snprintf(p->logo, sizeof p->logo, "https://images.metahub.space/logo/medium/%.15s/img", p->imdb); }
  snprintf(p->name, sizeof p->name, "%s", full.title_text);
  if (full.genre_name[0]) k = (size_t)snprintf(p->facts, sizeof p->facts, "%s", full.genre_name);
  if (full.meta[0] && k < sizeof p->facts) snprintf(p->facts + k, sizeof p->facts - k, "%s%s", k ? "  \xc2\xb7  " : "", full.meta);
  snprintf(p->synopsis, sizeof p->synopsis, "%.599s", full.synopsis);
  p->rating = full.rating;
}

static void pageStep(float dt, Uint32 now) {
  static Uint32 asked;
  static Page next;
  int late = now - restSince > WAIT_MS;
  if (now - restSince < REST_MS && !fresh_) return;
  if (!fresh_ && now - asked < 120u) goto fade;
  asked = now;
  pageOf(at < nRows && !rows[at].leaving ? &rows[at] : NULL, &next);
  if (memcmp(&next, &page[0], sizeof next) &&
      (late || !next.logo[0] || tex_failed(next.logo) || tex_get_larg_any(next.logo, NV_ONE_LOGO_W))) {
    if (pageA[0] > 0) { page[1] = page[0]; pageA[1] = pageA[0]; }
    page[0] = next; pageA[0] = 0;
  }
  fresh_ = 0;
fade:
  pageA[0] = anim_ramp(pageA[0], 1.0f, dt, 260.0f);
  pageA[1] = anim_ramp(pageA[1], 0.0f, dt, 200.0f);
}

static void drawPicture(const ArtLayer *l, float a, void *ctx) {
  GLuint t;
  (void)ctx;
  if (l->glow || !(t = tex_get_hero(l->path))) return;
  gfx_tex_aspect_current = tex_aspect(l->path);
  gfx_drift(settings_art_drift());
  gfx_rect((GfxRect){ 0, 0, NV_SCREEN_W, NV_HERO_FULL_H }, t, GFX_HERO_FULL, 0, 0, 1.0f, 0, 0, 0, 0, a);
  gfx_drift(0);
  gfx_tex_aspect_current = 0;
}

static void drawPage(const Page *p, float a) {
  const float x = settings_content_x();
  float y = 560.0f, hh;
  GLuint t = p->logo[0] ? tex_get_larg_any(p->logo, NV_ONE_LOGO_W) : 0;
  if (!p->imdb[0] || a <= .003f) return;
  if (t) {
    float ap = tex_aspect(p->logo), wide;
    if (ap <= 0) ap = 4;
    hh = 206.0f; wide = hh * ap;
    if (wide > NV_ONE_LOGO_W) { wide = NV_ONE_LOGO_W; hh = wide / ap; }
    gfx_tex_aspect_current = 0;
    gfx_rect((GfxRect){ x, y - hh, wide, hh }, t, tex_brand_dark(p->logo) ? GFX_BRAND : GFX_TEXT, 0, 0, 0, 0, 1, 1, 1, a);
  } else if (!p->logo[0] || tex_failed(p->logo)) txt_name(p->name, x, y, 780.0f, a);
  y += 30.0f;
  if (p->facts[0]) {
    TxtLine l = txt_line_cut(TXT_COND_HERO_META, p->facts, 205, 207, 212, 255, 660);
    txt_draw_alpha(l, x, y, a);
    if (p->rating > 0 && badge_imdb_visible()) badge_imdb(x + l.w + 22, y + (l.h - BADGE_H) * .5f, p->rating, 0, a);
    y += 48.0f;
  }
  if (p->synopsis[0]) txt_block(TXT_COND_HERO_SIN, p->synopsis, 236, 237, 241, x, y, 780.0f, NV_ONE_LD_SIN, a, 5);
}

void alerts_update(float dt, Uint32 now) {
  static Uint32 looked;
  float step = dt > .05f ? .05f : dt, y = 0, target;
  behindK = anim_ramp(behindK, isOpen ? 1.0f : 0.0f, step, isOpen ? 340.0f : 260.0f);
  if (!isOpen && island_open_k() <= 0 && behindK <= 0) { nRows = 0; return; }
  if (isOpen && now - looked > 300u) { looked = now; sync_(0); }
  for (int i = 0; i < nRows; i++) {
    Row *r = &rows[i];
    r->f = anim_spring(r->f, isOpen && i == at && !r->leaving ? 1.0f : isOpen ? 0.0f : r->f, step, 10.0f);
    { float h = openH(r); r->open = r->open <= 0 ? h : anim_spring(r->open, h, step, 10.0f); }
    r->here = anim_ramp(r->here, r->leaving ? 0.0f : 1.0f, step, 260.0f);
    for (int j = 0; j < 2; j++) r->act[j] = anim_spring(r->act[j], i == at && j == act ? 1.0f : 0.0f, step, NV_SPRING_FOCUS);
  }
  for (int i = 0; i < nRows; i++)
    if (rows[i].leaving && rows[i].here <= 0) {
      memmove(&rows[i], &rows[i + 1], sizeof rows[0] * (size_t)(nRows - i - 1));
      nRows--;
      if (at > i) at--;
      i--;
    }
  if (at < nRows && !rows[at].leaving && isOpen && island_open_k() > .5f && !rows[at].n.watched) {
    notices_seen(&rows[at].n);
    rows[at].n.watched = 1;
  }
  // The open one is seen whole, with the next one's edge below it.
  for (int i = 0; i < nRows && i < at; i++) y += (ROW_H + ROW_GAP) * anim_smooth(rows[i].here);
  { float room = ISLAND_TALL - TOP - 12.0f, tall = at < nRows ? rows[at].open : 0;
    float all = nRows ? (float)(nRows - 1) * (ROW_H + ROW_GAP) + tall : 0;
    target = y + tall + ROW_GAP + (at + 1 < nRows ? ROW_H * .75f : 0) - room;
    if (target > all - room) target = all - room;
    if (target < 0) target = 0; }
  scroll = anim_spring2(&scrollV, scroll, target, step, NV_SPRING2_SCROLL);
  if (isOpen) { pageStep(step, now); island_open(panelH()); }
}

void alerts_behind(Uint32 now) {
  float a = anim_smooth(behindK);
  ArtLayer want;
  (void)now;
  if (a <= .003f) return;
  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0, NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, a);
  memset(&want, 0, sizeof want);
  snprintf(want.path, sizeof want.path, "%s", page[0].art);
  if (want.path[0]) live_color_set(want.path, LIVE_COLOR_DETAIL);
  if (page[0].logo[0]) live_color_set_logo(page[0].logo, LIVE_COLOR_DETAIL);
  art_stack_draw(&stack, &want, a, settings_animations_reduced(), drawPicture, NULL);
  drawPage(&page[1], a * anim_smooth(pageA[1]));
  drawPage(&page[0], a * anim_smooth(pageA[0]));
  // An alert about the app has no picture: the eyes keep it company.
  { static float eyesK;
    static Uint32 last;
    float ms = now - last < 100u ? (float)(now - last) : 0;
    if (now - last >= 100u) eyesK = 0;
    last = now;
    eyesK = anim_ramp(eyesK, !page[0].art[0] && pageA[0] > .3f ? 1.0f : 0.0f, ms / 1000.0f, 260.0f);
    if (eyesK > 0 && eyes_quiet()) eyes_waiting(500, 520, 84, a * anim_smooth(eyesK), 1.0f, 0, now); }
}

// ---------------------------------------------------------------------------
// The panel
static void pointRow(int i, int b) { (void)b; if (i < nRows && !rows[i].leaving && at != i) { at = i; act = 0; restSince = SDL_GetTicks(); } }
static void pointAct(int i, int j) { pointRow(i, 0); act = j; }

static void drawRow(int i, GfxRect r, float a) {
  Row *q = &rows[i];
  float f = anim_smooth(q->f), acc[3], round_ = 26.0f, words = q->art[0] ? 0.0f : 1.0f;
  GLuint t = q->art[0] ? tex_get_larg_any(q->art, 792.0f) : 0;
  // The picture grows from a small one on the left to the whole row.
  GfxRect shot = { r.x + 12 * (1 - f), r.y + 12 * (1 - f), anim_mix(156, r.w, f), anim_mix(88, r.h, f) };
  LiveColorPalette p;
  const float *deep;
  settings_accent(&acc[0], &acc[1], &acc[2]);
  if (q->art[0] && live_color_palette(q->art, &p) && p.ok) memcpy(acc, p.accent, sizeof acc);
  film_light_lend(acc);
  deep = film_light(FILM_DEEP);
  gfx_color(r, round_ / r.h, 1, 1, 1, .055f * f * words * a);
  if (words > 0) {
    float k = 1 - f;
    gfx_color(shot, anim_mix(14, round_, f) / shot.h, 1, 1, 1, .07f * k * a);
    gfx_icon((GfxRect){ r.x + 12 + 78 - 21, r.y + 12 + 44 - 21, 42, 42 }, notices_icon(q->n.kind), 1.0f, .85f, .68f, k * a);
  } else {
    gfx_color(shot, anim_mix(14, round_, f) / shot.h, .12f, .12f, .14f, a);
    if (t) {
      gfx_tex_aspect_current = tex_aspect(q->art);
      gfx_rect(shot, t, GFX_PICTURE, f, 0, 0, anim_mix(14, round_, f) / shot.h, deep[0] * .6f, deep[1] * .6f, deep[2] * .6f, a);
      gfx_tex_aspect_current = 0;
    }
  }
  if (!q->n.watched && f < .9f) {
    GfxRect d = { r.x + 14, r.y + 14, 22, 22 };
    gfx_ring_outside(d, .5f, 0, 3, .05f, .05f, .06f, (1 - f) * a);
    gfx_color(d, .5f, 1.0f, .79f, .56f, (1 - f) * a);
  }
  // Two sizes of the same words, one fading into the other on the way.
  { float small = anim_clamp(1 - f * 2.2f, 0, 1), big = anim_clamp(f * 2.2f - 1.2f, 0, 1), x = r.x + 192, x2 = r.x + 32;
    if (small > 0) {
      TxtLine one = film_line(TXT_TW_WORD, q->n.title_text, r.w - 216), two = film_line(TXT_DET_SIN, q->n.text, r.w - 216);
      film_ink(one, x, r.y + 37 - one.h * .5f, FILM_WHITE, small * a);
      film_ink(two, x, r.y + 75 - two.h * .5f, FILM_SOFT, small * a);
    }
    if (big > 0 && !words) {
      TxtLine one = film_line(TXT_DK_TIME, q->n.title_text, r.w - 64), two = film_line(TXT_DET_SIN, q->n.text, r.w - 64);
      film_ink(one, x2, r.y + r.h - 168 - one.h * .5f, FILM_WHITE, big * a);
      film_ink(two, x2, r.y + r.h - 124 - two.h * .5f, FILM_WHITE, big * a);
    } else if (big > 0) {
      TxtLine one = film_line(TXT_DK_TIME, q->n.title_text, r.w - 64);
      film_ink(one, x2, r.y + 48 - one.h * .5f, FILM_WHITE, big * a);
      txt_block(TXT_DET_SIN, q->n.text, 214, 214, 219, x2, r.y + 84, r.w - 64, 35, big * a, 6);
    }
    if (big > 0) {
      float bx = r.x + 20, by = r.y + r.h - 78;
      for (int j = 0; j < nActs(q); j++) {
        TxtLine l = film_line(TXT_TW_WORD, actName(q, j), 0);
        GfxRect b = { bx, by, l.w + 52.0f, 58 };
        float ink[3];
        film_fill(b, 22, q->act[j], big * a);
        film_between(ink, FILM_WHITE, FILM_INK, q->act[j]);
        film_ink(l, b.x + 26, b.y + (58 - l.h) * .5f, ink, big * a);
        if (pointer_active() && isOpen) pointer_target(b.x, b.y, b.w, b.h, pointAct, NULL, i, j);
        bx += b.w + 6;
      }
    } }
  film_light_back();
}

void alerts_draw(Uint32 now) {
  GfxRect r = island_rect();
  float a = island_open_k(), y, x = r.x + PAD, w = r.w - 2 * PAD, empty = 1;
  if (a <= .003f) return;
  if (isOpen && pointer_active()) pointer_layer();
  { TxtLine l = film_line(TXT_DK_TEXT, i18n("New for you"), 0);
    film_ink(l, r.x + 36, r.y + 50 - l.h * .5f, FILM_WHITE, a); }
  gfx_crop(r.x, r.y + TOP - 6, r.w, listH() + 6);
  y = r.y + TOP - scroll;
  for (int i = 0; i < nRows; i++) {
    float h = rowH(&rows[i]), k = anim_smooth(rows[i].here);
    if (!rows[i].leaving) empty = 0; else empty = fminf(empty, 1 - k);
    if (y + h > r.y + TOP - 60 && y < r.y + r.h) {
      if (pointer_active() && isOpen && !rows[i].leaving) pointer_target(x, y, w, h - ROW_GAP * k, pointRow, NULL, i, 0);
      if (h > ROW_GAP + 20) drawRow(i, (GfxRect){ x, y, w, h - ROW_GAP * k }, a * k);
    }
    y += h;
  }
  gfx_no_crop();
  if (empty > 0) {
    TxtLine l = film_line(TXT_DK_LABEL, i18n("Nothing new. The clock will tell you."), w - 24);
    film_ink(l, r.x + 36, r.y + 128, FILM_SOFT, a * empty);
    (void)now;
  }
}

int  alerts_leaving(void) { return !isOpen && behindK > .01f; }
void alerts_photo(Uint32 now) {
  alerts_behind(now);
  island_draw(now);
  alerts_draw(now);
  behindK = 0; nRows = 0;
  island_rest();
}
