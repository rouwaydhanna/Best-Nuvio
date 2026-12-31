#include "rating_grid.h"
#include "anim.h"
#include "badges.h"
#include "gfx.h"
#include "lang.h"
#include "layout.h"
#include "pointer.h"
#include "series_audio.h"
#include "tex_cache.h"
#include "text.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

// --- SIZES -------------------------------------------------------------------
#define SIDE_W     230.0f
#define SIDE_GAP    54.0f
#define SIDE_H     676.0f   // poster, words and the episode in focus
#define LABEL_W     70.0f   // "E13"
#define LEGEND_H    48.0f
#define HEAD_H      42.0f   // "S1"
#define FOOT_H      62.0f   // the averages
#define ROWS_H     640.0f   // all the rows get
#define PITCH_MAX   49.0f   // 13 episodes, the usual long season, fill it exactly
#define PITCH_MIN   40.0f   // 16 of them; from there on it scrolls instead of shrinking
#define PITCH_LONG  45.7f   // 14 on screen
#define CELL_GAP     7.0f
#define COL_MAX    104.0f
#define COL_MIN     92.0f

static int   col, row, wish;          // wish: the row to come back to after a shorter season
static float ringX, ringY, vRingX, vRingY, scrX, scrY, vScrX, vScrY, focusK;
static int   settle = 1;              // the next step lands without gliding
static char  nowWord[160], wasWord[160];
static int   nowS, nowE, nowR, wasS, wasE, wasR;
static float wordK = 1.0f;

typedef struct { float px, py, x, y, w; int rows, vis, cols; } Size;

static int mostRows(const RatingGrid *g) {
  int t, m = 1;
  for (t = 0; t < g->n; t++) if (g->rows[t] > m) m = g->rows[t];
  return m;
}
static Size size(const RatingGrid *g, float x, float y) {
  Size z;
  z.rows = mostRows(g);
  z.py = ROWS_H / (float)z.rows;
  if (z.py > PITCH_MAX) z.py = PITCH_MAX;
  if (z.py < PITCH_MIN) z.py = PITCH_LONG;
  z.vis = (int)(ROWS_H / z.py + 0.02f);
  if (z.vis > z.rows) z.vis = z.rows;
  z.x = x + SIDE_W + SIDE_GAP + LABEL_W;
  z.y = y + LEGEND_H + HEAD_H;
  z.w = NV_SCREEN_W - x - z.x;
  z.px = (z.w + CELL_GAP) / (float)(g->n > 0 ? g->n : 1);
  if (z.px > COL_MAX) z.px = COL_MAX;
  if (z.px < COL_MIN) z.px = COL_MIN;
  z.cols = (int)((z.w + CELL_GAP) / z.px + 0.01f);
  if (z.cols > g->n) z.cols = g->n;
  if (z.cols < g->n) z.px = (z.w + CELL_GAP) / (float)z.cols;   // no half column at the edge
  return z;
}

float rating_grid_height(const RatingGrid *g) {
  Size z;
  float h;
  if (g->n <= 0) return 0.0f;
  z = size(g, 0.0f, 0.0f);
  h = LEGEND_H + HEAD_H + z.vis * z.py + FOOT_H;
  return h > SIDE_H ? h : SIDE_H;
}

// --- WALKING -----------------------------------------------------------------
int rating_grid_season(void) { return col; }
int rating_grid_row(void)    { return row; }
float rating_grid_focus(void) { return focusK; }

void rating_grid_reset(void) {
  col = row = wish = 0; settle = 1;
  scrX = scrY = vScrX = vScrY = focusK = 0.0f;
  nowS = nowE = nowR = wasS = wasE = wasR = 0;
  nowWord[0] = wasWord[0] = 0; wordK = 1.0f;
}
// The nearest row of that season with an episode in it.
static int land(const RatingGrid *g, int t, int r) {
  int k, n = g->rows[t];
  if (r >= n) r = n - 1;
  if (r < 0) r = 0;
  for (k = 0; k < n; k++) {
    if (r - k >= 0 && g->ep[t][r - k]) return r - k;
    if (r + k < n && g->ep[t][r + k]) return r + k;
  }
  return 0;
}
void rating_grid_put(const RatingGrid *g, int season, int r) {
  if (season < 0 || season >= g->n) return;
  col = season; row = wish = land(g, season, r);
}
void rating_grid_enter(const RatingGrid *g, int season) {
  rating_grid_put(g, season >= 0 && season < g->n ? season : 0, 0);
  if (focusK < 0.05f) settle = 1;      // the ring is born there, it does not fly in
}
int rating_grid_move(const RatingGrid *g, int dx, int dy) {
  int r;
  if (g->n <= 0) return 0;
  if (col >= g->n) col = g->n - 1;
  if (dx) {
    if (col + dx < 0 || col + dx >= g->n) return 1;   // the edge: it stays, the page does not jump
    col += dx; row = land(g, col, wish);
    return 1;
  }
  for (r = row + dy; r >= 0 && r < g->rows[col]; r += dy)
    if (g->ep[col][r]) { row = wish = r; return 1; }
  return 0;
}

// Keeps `at` on screen with one more beyond it, in whole cells.
static float follow(float now, int at, int vis, int all, float pitch) {
  int first = (int)(now / pitch + 0.5f), room = vis > 3 ? 1 : 0;
  if (at < first + room) first = at - room;
  if (at > first + vis - 1 - room) first = at - vis + 1 + room;
  if (first > all - vis) first = all - vis;
  return first > 0 ? first * pitch : 0.0f;
}
static float goalX, goalY;

void rating_grid_window(const RatingGrid *g, int *first, int *n) {
  Size z = size(g, 96.0f, 0.0f);
  int f = (int)(fminf(scrX, goalX) / z.px), l = (int)(fmaxf(scrX, goalX) / z.px) + z.cols;
  if (f > 0) f--;                      // the next one is asked for before it shows
  if (f < 0) f = 0;
  if (l + 1 < g->n) l++;
  if (l >= g->n) l = g->n - 1;
  *first = f; *n = g->n > 0 ? l - f + 1 : 0;
}

void rating_grid_step(const RatingGrid *g, float dt, int inside) {
  Size z;
  focusK = anim_spring(focusK, inside ? 1.0f : 0.0f, dt, NV_SPRING_FOCUS);
  wordK = anim_spring(wordK, 1.0f, dt, NV_SPRING_FOCUS);
  if (g->n <= 0) return;
  if (col >= g->n) col = g->n - 1;
  row = land(g, col, row);
  z = size(g, 96.0f, 0.0f);
  goalX = follow(goalX, col, z.cols, g->n, z.px);
  goalY = follow(goalY, row, z.vis, z.rows, z.py);
  if (settle) {
    settle = 0;
    scrX = goalX; scrY = goalY; ringX = col * z.px; ringY = row * z.py;
    vScrX = vScrY = vRingX = vRingY = 0.0f;
    return;
  }
  scrX = anim_spring2(&vScrX, scrX, goalX, dt, NV_SPRING2_SCROLL * 1.6f);
  scrY = anim_spring2(&vScrY, scrY, goalY, dt, NV_SPRING2_SCROLL * 1.6f);
  ringX = anim_spring(ringX, col * z.px, dt, NV_SPRING_FOCUS);
  ringY = anim_spring(ringY, row * z.py, dt, NV_SPRING_FOCUS);
}

// --- DRAWING -----------------------------------------------------------------
static void legend(float x, float y, float w, float a) {
  float need = 0.0f, gap = 34.0f;
  int k;
  for (k = 0; k < SA_LEVELS; k++)
    need += 26.0f + txt_line(TXT_COND_DET_META2, series_audio_word(k), 214, 216, 222, 255).w;
  if (need + gap * (SA_LEVELS - 1) > w) gap = (w - need) / (SA_LEVELS - 1);
  for (k = 0; k < SA_LEVELS; k++) {
    TxtLine l = txt_line(TXT_COND_DET_META2, series_audio_word(k), 214, 216, 222, 255);
    float r, g, b, ink;
    series_audio_color_rating(series_audio_level_from(k), &r, &g, &b, &ink);
    gfx_color((GfxRect){ x, y + (l.h - 18.0f) * 0.5f, 18.0f, 18.0f }, 0.5f, r, g, b, a);
    txt_draw_alpha(l, x + 26.0f, y, a);
    x += 26.0f + l.w + gap;
  }
}

// How near the ring is to a line of cells: its label lights up as it comes.
static float near_(float at, int k, float pitch) {
  return focusK * anim_clamp(1.0f - fabsf(at / pitch - (float)k), 0.0f, 1.0f);
}

// A thin line that says how much more there is beyond the edge.
static void more(float x, float y, float w, float h, float from, float part, float a) {
  int across = w > h;
  float round = across ? 0.5f : w * 0.5f / h;   // the radius is a part of the height
  gfx_color((GfxRect){ x, y, w, h }, round, 1, 1, 1, 0.12f * a);
  if (across) gfx_color((GfxRect){ x + w * from, y, w * part, h }, 0.5f, 1, 1, 1, 0.55f * a);
  else        gfx_color((GfxRect){ x, y + h * from, w, h * part }, round / part, 1, 1, 1, 0.55f * a);
}

static void episodeWords(int s, int e, int r, const char *name, float x, float y, float a) {
  char t[32];
  float cr, cg, cb, ink;
  int c, lev = series_audio_level(r);
  GfxRect chip = { x, y, 74.0f, 42.0f };
  if (a < 0.01f || e <= 0) return;
  series_audio_color_rating(r, &cr, &cg, &cb, &ink);
  gfx_color(chip, 8.0f / chip.h, cr, cg, cb, a);
  if (r > 0) snprintf(t, sizeof t, "%.1f", r / 10.0); else snprintf(t, sizeof t, "–");
  c = (int)(ink * 255.0f);
  { TxtLine l = txt_line(TXT_COND_PANEL_ITEM, t, c, c, c, 255);
    txt_draw_alpha(l, chip.x + (chip.w - l.w) * 0.5f, chip.y + (chip.h - l.h) * 0.5f, a); }
  snprintf(t, sizeof t, i18n("S%dE%d"), s, e);
  { TxtLine l = txt_line(TXT_COND_PANEL_ITEM, t, 255, 255, 255, 255);
    txt_draw_alpha(l, chip.x + chip.w + 14.0f, chip.y + (chip.h - l.h) * 0.5f, a); }
  y += 50.0f;
  { TxtLine l = txt_line_cut(TXT_COND_DET_META2, lev >= 0 ? series_audio_word(lev) : "Not rated yet",
                             170, 173, 182, 255, SIDE_W);
    txt_draw_alpha(l, x, y, a); }
  if (name[0]) txt_block(TXT_COND_PANEL_ITEM, name, 240, 241, 245, x, y + 32.0f, SIDE_W, 31.0f, a, 2);
}

static void side_(const RatingSide *s, float x, float y, float a) {
  GfxRect p = { x, y, SIDE_W, SIDE_W * 1.5f };
  GLuint t = s->poster && s->poster[0] ? tex_get_larg(s->poster, SIDE_W) : 0;
  float base = y + SIDE_H - 146.0f;       // where the episode in focus is written
  if (t) {
    gfx_tex_aspect_current = tex_aspect(s->poster);
    gfx_rect(p, t, GFX_CARD, 0, 0, 0, 14.0f / p.w, 0, 0, 0, a);
    gfx_tex_aspect_current = 0.0f;
  } else gfx_color(p, 14.0f / p.w, 0.133f, 0.133f, 0.133f, a);
  y += p.h + 18.0f;
  if (s->rating > 0 && badge_imdb_visible()) { badge_imdb(x, y, s->rating, 0, a); y += 40.0f; }
  if (s->title && s->title[0])
    y += txt_block(TXT_COND_PANEL_ITEM, s->title, 255, 255, 255, x, y, SIDE_W, 32.0f, a, 2) + 6.0f;
  if (s->years && s->years[0] && y + 26.0f < base) {
    TxtLine l = txt_line(TXT_COND_DET_META2, s->years, 160, 163, 172, 255);
    txt_draw_alpha(l, x, y, a);
  }
  episodeWords(wasS, wasE, wasR, wasWord, x, base, a * focusK * (1.0f - wordK));
  episodeWords(nowS, nowE, nowR, nowWord, x, base, a * focusK * wordK);
}

void rating_grid_draw(const RatingGrid *g, const RatingSide *side, float x, float y,
                      float a, void (*pointer)(int season, int row)) {
  Size z = size(g, x, y);
  float cw = z.px - CELL_GAP, ch = z.py - (z.py < 45.0f ? 5.0f : 6.0f), bottom = z.y + z.vis * z.py;
  int t, i, pass, long_ = z.rows > z.vis, wide = g->n > z.cols;
  char txt[24];
  if (g->n <= 0 || a <= 0.005f) return;

  // The episode in focus: the words of the last one fade into those of this one.
  { int s = g->season[col], e = g->ep[col][row], r = g->rating[col][row];
    const char *name = side->episode ? side->episode : "";
    if (s != nowS || e != nowE) {
      wasS = nowS; wasE = nowE; wasR = nowR; snprintf(wasWord, sizeof wasWord, "%s", nowWord);
      wordK = wasE > 0 && focusK > 0.5f ? 0.0f : 1.0f;
    }
    nowS = s; nowE = e; nowR = r; snprintf(nowWord, sizeof nowWord, "%s", name); }
  side_(side, x, y, a);
  legend(z.x, y, z.w, a);

  // Season names above, averages below.
  if (wide) gfx_crop(z.x - 6.0f, y, z.w + 12.0f, NV_SCREEN_H);
  for (t = 0; t < g->n; t++) {
    float cx = z.x + t * z.px - scrX, f = near_(ringX, t, z.px);
    int sum = 0, q = 0;
    if (cx + cw < z.x || cx > z.x + z.w) continue;
    snprintf(txt, sizeof txt, i18n("S%d"), g->season[t]);
    { TxtLine l = txt_line(TXT_COND_PANEL_ITEM, txt, 255, 255, 255, 255);
      txt_draw_alpha(l, cx + (cw - l.w) * 0.5f, z.y - HEAD_H + 2.0f, a * (0.72f + 0.28f * f)); }
    for (i = 0; i < g->rows[t]; i++) if (g->rating[t][i] > 0) { sum += g->rating[t][i]; q++; }
    if (q) {
      int avg = (sum + q / 2) / q;
      float cr, cg, cb, ink;
      TxtLine l;
      snprintf(txt, sizeof txt, "%.1f", avg / 10.0);
      l = txt_line(TXT_COND_PANEL_ITEM, txt, 255, 255, 255, 255);
      txt_draw_alpha(l, cx + (cw - l.w) * 0.5f, bottom + 12.0f, a * (0.80f + 0.20f * f));
      series_audio_color_rating(avg, &cr, &cg, &cb, &ink);
      gfx_color((GfxRect){ cx, bottom + 48.0f, cw, 5.0f }, 0.5f, cr, cg, cb, a);
    }
  }
  if (wide) gfx_no_crop();
  { TxtLine l = txt_line(TXT_COND_DET_META2, "AVG.", 190, 193, 201, 255);
    txt_draw_alpha(l, z.x - 16.0f - l.w, bottom + 15.0f, a); }

  // Episode names on the left, then all the cells, then all the numbers: one GL program
  // each instead of two per cell.
  if (long_ || wide) gfx_crop(long_ && !wide ? 0.0f : z.x - LABEL_W, z.y - 6.0f,
                              z.w + LABEL_W + 12.0f + (long_ && !wide ? z.x : 0.0f), z.vis * z.py + 6.0f);
  for (i = 0; i < z.rows; i++) {
    float cy = z.y + i * z.py - scrY;
    TxtLine l;
    if (cy + ch < z.y || cy > bottom) continue;
    snprintf(txt, sizeof txt, i18n("E%d"), i + 1);
    l = txt_line(TXT_COND_PANEL_ITEM, txt, 255, 255, 255, 255);
    txt_draw_alpha(l, z.x - 16.0f - l.w, cy + (ch - l.h) * 0.5f, a * (0.72f + 0.28f * near_(ringY, i, z.py)));
  }
  if (long_ || wide) gfx_no_crop();
  if (long_ || wide) gfx_crop(z.x - 6.0f, z.y - 6.0f, z.w + 12.0f, z.vis * z.py + 6.0f);
  for (pass = 0; pass < 2; pass++)
    for (t = 0; t < g->n; t++) {
      float cx = z.x + t * z.px - scrX;
      if (cx + cw < z.x || cx > z.x + z.w) continue;
      for (i = 0; i < g->rows[t]; i++) {
        float cy = z.y + i * z.py - scrY, cr, cg, cb, ink;
        int r = g->rating[t][i], c;
        TxtLine l;
        if (!g->ep[t][i] || cy + ch < z.y || cy > bottom) continue;
        series_audio_color_rating(r, &cr, &cg, &cb, &ink);
        if (!pass) {
          gfx_color((GfxRect){ cx, cy, cw, ch }, 7.0f / ch, cr, cg, cb, a);
          if (pointer && a > 0.3f && cx >= z.x - 1.0f && cx + cw <= z.x + z.w + 1.0f && cy >= z.y - 1.0f && cy + ch <= bottom + 1.0f)
            pointer_target(cx, cy, cw, ch, pointer, NULL, t, i);
          continue;
        }
        if (r > 0) snprintf(txt, sizeof txt, "%.1f", r / 10.0); else snprintf(txt, sizeof txt, "–");
        c = (int)(ink * 255.0f);
        l = txt_line(TXT_COND_PANEL_ITEM, txt, c, c, c, 255);
        txt_draw_alpha(l, cx + (cw - l.w) * 0.5f, cy + (ch - l.h) * 0.5f, a);
      }
    }
  if (focusK > 0.01f) {
    GfxRect f = { z.x + ringX - scrX, z.y + ringY - scrY, cw, ch };
    gfx_ring_outside(f, 7.0f / f.h, 0.0f, 4.0f, 1, 1, 1, a * focusK);
  }
  if (long_ || wide) gfx_no_crop();

  if (long_) more(z.x + (wide ? z.w : g->n * z.px - CELL_GAP) + 14.0f, z.y, 4.0f, z.vis * z.py - 6.0f,
                  scrY / (z.rows * z.py), (float)z.vis / z.rows, a);
  if (wide)  more(z.x, bottom + 62.0f, z.w, 4.0f, scrX / (g->n * z.px), (float)z.cols / g->n, a);
  if (side->source && side->source[0]) {   // on the line of the tab names, at the other end
    TxtLine l = side->warn ? txt_line(TXT_COND_DET_META2, side->source, 245, 190, 70, 255)
                           : txt_line(TXT_COND_DET_META2, side->source, 160, 163, 172, 255);
    txt_draw_alpha(l, z.x + z.w - l.w, y - 64.0f - l.h * 0.5f, a);
  }
}
