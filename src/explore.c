// Explorar: the sky of the person's stories.
//
// CONCEPT. Each thing they watched is a star (a disc with the poster); the
// lines connect what the stories have in common; between two stars a new story
// is born that CROSSES the two ("because you watched X and Y"), and the
// strongest stays in the center as the next one. Whoever crosses two stars
// (director, actor) becomes a thread of their own, with that person's next
// title. The themes that repeat appear as text nebulae; a timeline below shows
// how many decades the taste crosses; and a "guided luck" die draws among the
// rest of the candidates, by the same taste.
//
// THE DATA comes from map.c (own thread + cache). This screen only copies the
// snapshot when the revision changes, and draws.
//
// REMOTE: the arrows move through the sky by DIRECTION (the nearest node in
// that direction), OK opens the title page (or spins the die), Back leaves.
// Left with nothing to the left returns the side bar, as in the other screens.
//
// COST, measured by gfx's counter: a full-screen procedural sky (which is
// already the background, not an extra layer), lines broken into 120 px pieces
// so GFX_LINE's envelope doesn't become a filled area, and no allocation per
// frame.
#include "explore.h"
#include "map.h"
#include "catalog.h"
#include "discovery.h"
#include "tex_cache.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "settings.h"
#include "lang.h"
#include "layout.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define EX_NODES_MAX     24
#define EX_LINES_MAX  48
#define EX_PANEL_X    1372.0f
#define EX_PANEL_W    470.0f
#define EX_SKY_DIR     1300.0f
#define EX_RING_DIR    1150.0f
#define EX_TIME_Y     1004.0f
#define EX_CHUNK      120.0f
#define EX_TEX_LARG    160.0f
#define EX_SPIN_S      1.6f

enum { NO_NO = 0, NO_BRIDGE, NO_THREAD, NO_LUCK, NO_DRAWN };
enum { LI_RING = 0, LI_BRIDGE, LI_THREAD, LI_LUCK };

typedef struct {
  int kind, ref;
  float x, y;
  float radius;       // for layout and navigation
  float lag;     // staggered entrance, from the center outward
  float focus;       // 0..1, animado
  unsigned key2;
} ExNo;

typedef struct { int a, b, kind; } ExLine;

static Map map;
static unsigned mapRev;
static ExNo nodes[EX_NODES_MAX];
static int nNodes;
static ExLine lines[EX_LINES_MAX];
static int nLines;
static int focus;
static float time_, entry, panelA, camX, camY;
static float centerX, centerY, radiusX, radiusY;
static int quit, askedOpen, askedIndex, opening;
static int spinning, drawn = -1, spinFinal, spinShows;
static float spinT;
static unsigned draw = 0x9e3779b9u;
static int showedPanel = -1;
static char triviaTxt[220];   // calculada em build(), nao por quadro

// --- utilidades ---------------------------------------------------------------

static unsigned hashText(const char *s, unsigned h) {
  for (; s && *s; s++) { h ^= (unsigned char)*s; h *= 16777619u; }
  return h;
}

static float smooth(float t) {            // ease-out-quart
  t = anim_clamp(t, 0.0f, 1.0f);
  t = 1.0f - t;
  return 1.0f - t * t * t * t;
}

static void accent(float *r, float *g, float *b) { settings_accent(r, g, b); }

// Light text color pulled toward the accent, fixed per session (text with a new
// color is a new rasterization: the color changes only when the theme changes).
static void inkAccent(int *r, int *g, int *b) {
  float ar, ag, ab;
  accent(&ar, &ag, &ab);
  *r = (int)((ar * 0.55f + 0.45f) * 255.0f);
  *g = (int)((ag * 0.55f + 0.45f) * 255.0f);
  *b = (int)((ab * 0.55f + 0.45f) * 255.0f);
}

static const MapWork *workOfNo(const ExNo *n) {
  if (!n) return NULL;
  switch (n->kind) {
    case NO_NO:      return &map.no[n->ref];
    case NO_BRIDGE:    return &map.bridges[n->ref].work;
    case NO_THREAD:      return map.threads[n->ref].hasNext ? &map.threads[n->ref].next : NULL;
    case NO_DRAWN: return drawn >= 0 ? &map.luck[drawn] : NULL;
  }
  return NULL;
}

static const char *posterOfNo(const ExNo *n) {
  const MapWork *o;
  if (n->kind == NO_THREAD) return map.threads[n->ref].photo;
  if (n->kind == NO_LUCK)
    return (spinning && map.nLuck > 0) ? map.luck[spinShows].poster : NULL;
  o = workOfNo(n);
  return o && o->poster[0] ? o->poster : NULL;
}

// --- layout --------------------------------------------------------------------

static int addNo(int kind, int ref, float x, float y, float radius) {
  ExNo *n;
  if (nNodes >= EX_NODES_MAX) return -1;
  n = &nodes[nNodes];
  memset(n, 0, sizeof *n);
  n->kind = kind; n->ref = ref; n->x = x; n->y = y; n->radius = radius;
  n->key2 = hashText(kind == NO_THREAD ? map.threads[ref].name_str :
                       kind == NO_NO ? map.no[ref].title_text :
                       kind == NO_BRIDGE ? map.bridges[ref].work.title_text : "sorte",
                       2166136261u + (unsigned)kind * 131u);
  return nNodes++;
}

static void addLine(int a, int b, int kind) {
  if (a < 0 || b < 0 || a == b || nLines >= EX_LINES_MAX) return;
  lines[nLines].a = a; lines[nLines].b = b; lines[nLines].kind = kind;
  nLines++;
}

static void limit(ExNo *n) {
  float x0 = settings_content_x() + n->radius + 10.0f;
  float x1 = EX_SKY_DIR - n->radius - 10.0f;
  n->x = anim_clamp(n->x, x0, x1);
  n->y = anim_clamp(n->y, 250.0f + n->radius, 905.0f - n->radius);
}

static void trivia(char *dst, size_t n);
static void labelSpaced(const char *s, float x, float y, float a);
static void disk(float x, float y, float radius, float r, float g, float b, float a);

static void build(void) {
  int order[MAP_NO_MAX], noNo[MAP_NO_MAX], i, j, k, n = map.nNo;
  unsigned keyFocus = (focus >= 0 && focus < nNodes) ? nodes[focus].key2 : 0;
  float x0 = settings_content_x();
  nNodes = nLines = 0;
  // The ellipse leaves a free column on the right (x > EX_RING_DIR): that is where
  // the die and the drawn one live, without competing for room with the stars.
  centerX = (x0 + EX_RING_DIR) * 0.5f;
  centerY = 575.0f;
  radiusX = (EX_RING_DIR - x0) * 0.5f - 80.0f;
  radiusY = 270.0f;

  // Seeds on an ellipse, in year order: the ring also reads as a clock.
  for (i = 0; i < n; i++) order[i] = i;
  for (i = 1; i < n; i++) {
    int t = order[i];
    for (j = i; j > 0 && map.no[order[j - 1]].year > map.no[t].year; j--) order[j] = order[j - 1];
    order[j] = t;
  }
  for (i = 0; i < n; i++) {
    float ang = n == 1 ? 3.14159265f : n == 2 ? (i ? 0.0f : 3.14159265f)
              : -2.3f + 6.2831853f * (float)i / (float)n;
    noNo[order[i]] = addNo(NO_NO, order[i], centerX + cosf(ang) * radiusX,
                            centerY + sinf(ang) * radiusY, 50.0f);
  }
  for (i = 0; i < n && n >= 2; i++) {
    if (n == 2 && i == 1) break;
    addLine(noNo[order[i]], noNo[order[(i + 1) % n]], LI_RING);
  }

  // Bridges: the first in the center; the others between the two seeds they
  // cross, pulled inward into the ring.
  for (k = 0; k < map.nBridges; k++) {
    const MapBridge *p = &map.bridges[k];
    float mx, my, x, y;
    int no;
    if (p->a >= n || p->b >= n) continue;
    mx = (nodes[noNo[p->a]].x + nodes[noNo[p->b]].x) * 0.5f;
    my = (nodes[noNo[p->a]].y + nodes[noNo[p->b]].y) * 0.5f;
    if (k == 0) { x = centerX; y = centerY - 20.0f; }
    else { x = centerX + (mx - centerX) * 0.56f; y = centerY + (my - centerY) * 0.56f; }
    no = addNo(NO_BRIDGE, k, x, y, k == 0 ? 118.0f : 62.0f);
    addLine(noNo[p->a], no, LI_BRIDGE);
    if (p->b != p->a) addLine(noNo[p->b], no, LI_BRIDGE);
  }

  // Threads: outside the ring, in the direction of the seeds the person crosses.
  for (k = 0; k < map.nThreads; k++) {
    const MapThread *f = &map.threads[k];
    float sx = 0, sy = 0, dx, dy, d;
    int no;
    for (i = 0; i < f->n; i++) { sx += nodes[noNo[f->seeds[i]]].x; sy += nodes[noNo[f->seeds[i]]].y; }
    sx /= (float)(f->n ? f->n : 1); sy /= (float)(f->n ? f->n : 1);
    dx = (sx - centerX) / radiusX; dy = (sy - centerY) / radiusY;
    d = sqrtf(dx * dx + dy * dy);
    if (d < 0.2f) { dx = k ? 0.9f : -0.9f; dy = -0.4f; d = 1.0f; }
    no = addNo(NO_THREAD, k, centerX + dx / d * radiusX * 1.16f, centerY + dy / d * radiusY * 1.22f, 40.0f);
    for (i = 0; i < f->n; i++) addLine(noNo[f->seeds[i]], no, LI_THREAD);
  }

  // The luck die, below the center; the drawn one is born beside it.
  if (map.nLuck > 0) {
    // Bottom-right corner: outside the ellipse, and the last stop of the arrows.
    int given = addNo(NO_LUCK, 0, EX_SKY_DIR - 75.0f, 862.0f, 42.0f);
    if (drawn >= 0 && drawn < map.nLuck) {
      int s = addNo(NO_DRAWN, drawn, EX_SKY_DIR - 75.0f, 672.0f, 58.0f);
      nodes[s].key2 = hashText(map.luck[drawn].title_text, 77u);
      addLine(given, s, LI_LUCK);
    }
  }

  // Relaxation: pushes apart what ended up touching. Seeds and center don't
  // move; it runs only here, never per frame.
  for (k = 0; k < 48; k++)
    for (i = 0; i < nNodes; i++)
      for (j = 0; j < nNodes; j++) {
        ExNo *a = &nodes[i], *b = &nodes[j];
        float dx, dy, d, min;
        if (i == j || a->kind == NO_NO || a->kind == NO_LUCK || a->kind == NO_DRAWN ||
            (a->kind == NO_BRIDGE && a->ref == 0)) continue;
        dx = a->x - b->x; dy = a->y - b->y;
        d = sqrtf(dx * dx + dy * dy);
        // The slack counts the label that sits below each node.
        min = a->radius + b->radius + 66.0f;
        if (d >= min) continue;
        if (d < 1.0f) { dx = 1.0f; dy = 0.3f; d = 1.04f; }
        a->x += dx / d * (min - d) * 0.5f;
        a->y += dy / d * (min - d) * 0.5f;
        limit(a);
      }
  for (i = 0; i < nNodes; i++) {
    float dx = nodes[i].x - centerX, dy = nodes[i].y - centerY;
    nodes[i].lag = 0.05f + sqrtf(dx * dx + dy * dy) / 1500.0f;
  }

  focus = 0;
  for (i = 0; i < nNodes; i++) if (nodes[i].kind == NO_BRIDGE && nodes[i].ref == 0) focus = i;
  for (i = 0; i < nNodes; i++) if (keyFocus && nodes[i].key2 == keyFocus) focus = i;
  if (focus >= nNodes) focus = 0;
  trivia(triviaTxt, sizeof triviaTxt);
}

// --- navegacao -----------------------------------------------------------------

static int neighbor(float dx, float dy) {
  int j, best = -1;
  float bs = 1e9f;
  if (focus < 0 || focus >= nNodes) return -1;
  for (j = 0; j < nNodes; j++) {
    float vx, vy, front, side, sc;
    if (j == focus) continue;
    vx = nodes[j].x - nodes[focus].x; vy = nodes[j].y - nodes[focus].y;
    front = vx * dx + vy * dy;
    if (front < 24.0f) continue;
    side = fabsf(vx * dy - vy * dx);
    if (side > front * 2.6f) continue;
    sc = front + side * 2.2f;
    if (sc < bs) { bs = sc; best = j; }
  }
  return best;
}

static int indexByImdb(const char *imdb) {
  int i, n = cat_n();
  if (!imdb || !imdb[0]) return -1;
  for (i = 0; i < n; i++) {
    const CatItem *ci = cat_item(i);
    if (ci && !strcmp(ci->imdb, imdb)) return i;
  }
  return -1;
}

static void openWork(const MapWork *o) {
  int idx;
  if (!o || !o->title_text[0]) return;
  idx = indexByImdb(o->imdb);
  if (idx < 0 && o->catIndex >= 0) {
    const CatItem *ci = cat_item(o->catIndex);
    if (ci && !strcmp(ci->title_text, o->title_text)) idx = o->catIndex;
  }
  if (idx >= 0) { askedIndex = idx; askedOpen = 1; return; }
  // Outside the catalog: discovery fetches the meta on a thread and the router
  // (app.c, swapOfTitleIfRequested) opens it when it arrives.
  if (desc_title_fetching()) return;
  if (o->tmdb > 0) desc_request_title_tmdb(o->tmdb, !strcmp(o->kind, "series") ? "tv" : "movie");
  else if (o->imdb[0]) desc_request_title(o->imdb);
  else return;
  opening = 1;
}

static unsigned nextDraw(void) {
  draw = draw * 1664525u + 1013904223u + (unsigned)SDL_GetTicks();
  return draw >> 8;
}

static void rotate(void) {
  int i, total = 0, target;
  if (map.nLuck <= 0 || spinning) return;
  // Decreasing weight: the first ones in the vector are the most aligned with
  // taste, but the last can still come out — it is luck, not a ranking.
  for (i = 0; i < map.nLuck; i++) total += map.nLuck - i + 2;
  target = (int)(nextDraw() % (unsigned)total);
  for (i = 0; i < map.nLuck; i++) {
    target -= map.nLuck - i + 2;
    if (target < 0) break;
  }
  spinFinal = i < map.nLuck ? i : 0;
  if (spinFinal == drawn && map.nLuck > 1) spinFinal = (spinFinal + 1) % map.nLuck;
  spinT = 0.0f;
  spinning = 1;
  spinShows = 0;
}

static void finishSpin(void) {
  int i;
  spinning = 0;
  drawn = spinFinal;
  build();
  for (i = 0; i < nNodes; i++) if (nodes[i].kind == NO_DRAWN) { focus = i; nodes[i].lag = 0.0f; }
  entry = 10.0f;
}

// --- desenho: primitivas -----------------------------------------------------

static void line(float x0, float y0, float x1, float y1, float esp, float halo,
                  float r, float g, float b, float a) {
  float dx = x1 - x0, dy = y1 - y0;
  float len = sqrtf(dx * dx + dy * dy);
  int n, i;
  if (len < 1.0f || a <= 0.004f) return;
  n = (int)ceilf(len / EX_CHUNK);
  for (i = 0; i < n; i++) {
    float ax = x0 + dx * (float)i / (float)n, ay = y0 + dy * (float)i / (float)n;
    float bx = x0 + dx * (float)(i + 1) / (float)n, by = y0 + dy * (float)(i + 1) / (float)n;
    GfxRect q;
    q.x = fminf(ax, bx) - halo; q.y = fminf(ay, by) - halo;
    q.w = fabsf(bx - ax) + 2.0f * halo; q.h = fabsf(by - ay) + 2.0f * halo;
    gfx_rect(q, 0, GFX_LINE, esp / q.h, ((bx - ax) * (by - ay) < 0.0f) ? 1.0f : 0.0f, 0,
             halo / q.h, r, g, b, a);
  }
}

static void glow(float x, float y, float radius, float r, float g, float b, float a) {
  if (a <= 0.004f) return;
  gfx_rect((GfxRect){ x - radius, y - radius, radius * 2.0f, radius * 2.0f }, 0, GFX_SHADOW,
           1.0f, 0, 0, 0.5f, r, g, b, a);
}

static void disk(float x, float y, float radius, float r, float g, float b, float a) {
  gfx_rect((GfxRect){ x - radius, y - radius, radius * 2.0f, radius * 2.0f }, 0, GFX_DISK,
           0, 0, 0, 0, r, g, b, a);
}

static int avatar(const char *url, float x, float y, float radius, float a) {
  GLuint t = url && url[0] ? tex_get_larg(url, EX_TEX_LARG) : 0;
  if (!t) return 0;
  gfx_tex_aspect_current = tex_aspect(url);
  gfx_rect((GfxRect){ x - radius, y - radius, radius * 2.0f, radius * 2.0f }, t, GFX_AVATAR,
           0, 0, 0, 0, 1, 1, 1, a);
  gfx_tex_aspect_current = 0.0f;
  return 1;
}

static void poster(const char *url, GfxRect r, float focused, float a) {
  GLuint t = url && url[0] ? tex_get_larg(url, EX_TEX_LARG) : 0;
  if (t) {
    gfx_tex_aspect_current = tex_aspect(url);
    gfx_rect(r, t, GFX_CARD, focused, 0, 0, 0.05f, 1, 1, 1, a);
    gfx_tex_aspect_current = 0.0f;
  } else {
    gfx_color(r, 0.05f, 0.10f, 0.11f, 0.15f, a);
  }
}

static void labelCentered(TxtStyle e, const char *s, int r, int g, int b,
                           float cx, float y, float maxW, float a) {
  TxtLine l;
  if (!s || !s[0] || a <= 0.01f) return;
  l = txt_line_cut(e, s, r, g, b, 255, maxW);
  txt_draw_alpha(l, cx - l.w * 0.5f, y, a);
}

// --- desenho: ceu -----------------------------------------------------------------

static void drawSky(void) {
  float ar, ag, ab, cr, cg, cb;
  const ExNo *f = (focus >= 0 && focus < nNodes) ? &nodes[focus] : NULL;
  const char *p = f ? posterOfNo(f) : NULL;
  accent(&ar, &ag, &ab);
  cr = ar; cg = ag; cb = ab;
  if (p && tex_color_bg(p, &cr, &cg, &cb)) {
    cr = cr * 0.6f + ar * 0.4f; cg = cg * 0.6f + ag * 0.4f; cb = cb * 0.6f + ab * 0.4f;
  }
  gfx_rect((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0, GFX_SKY, time_,
           time_ * 0.35f - camX * 0.03f, -camY * 0.03f, 0, cr, cg, cb, 1.0f);
}

static int themeOn(const MapTheme *t) {
  const ExNo *f = (focus >= 0 && focus < nNodes) ? &nodes[focus] : NULL;
  if (!f) return 0;
  if (f->kind == NO_NO) return (t->mask >> f->ref) & 1u;
  if (f->kind == NO_BRIDGE)
    return ((t->mask >> map.bridges[f->ref].a) & 1u) && ((t->mask >> map.bridges[f->ref].b) & 1u);
  return 0;
}

// Themes that repeat, on a line under the title. The ones linked to the focused
// node light up; it is the crossing read in words, without competing for space
// with the sky.
static void drawThemes(void) {
  int i, tr, tg, tb;
  float x = settings_content_x(), e = smooth((entry - 0.5f) / 0.8f);
  if (map.nThemes <= 0 || e <= 0.01f) return;
  inkAccent(&tr, &tg, &tb);
  labelSpaced(i18n("THEMES"), x, 206.0f, 0.9f * e);
  x += txt_tracking(TXT_CAPTION2, i18n("THEMES"), tr, tg, tb, -1, 0, 0, 2.4f) + 22.0f;
  for (i = 0; i < map.nThemes; i++) {
    int lit = themeOn(&map.themes[i]);
    TxtLine l = lit ? txt_line(TXT_BODY, map.themes[i].name_str, tr, tg, tb, 255)
                       : txt_line(TXT_BODY, map.themes[i].name_str, 178, 182, 196, 255);
    if (x + l.w > EX_SKY_DIR) break;
    disk(x + 5.0f, 206.0f + 12.0f, lit ? 5.0f : 3.5f, lit ? tr / 255.0f : 0.6f,
          lit ? tg / 255.0f : 0.62f, lit ? tb / 255.0f : 0.7f, e);
    txt_draw_alpha(l, x + 18.0f, 206.0f - 2.0f, (lit ? 1.0f : 0.72f) * e);
    x += 18.0f + l.w + 30.0f;
  }
}

static int lineLit(const ExLine *l) { return l->a == focus || l->b == focus; }

static void drawLines(int reduced) {
  float ar, ag, ab;
  int i;
  accent(&ar, &ag, &ab);
  for (i = 0; i < nLines; i++) {
    const ExLine *l = &lines[i];
    const ExNo *a = &nodes[l->a], *b = &nodes[l->b];
    float k = smooth((entry - fmaxf(a->lag, b->lag) - 0.25f) / 0.6f);
    float x0 = a->x + camX, y0 = a->y + camY;
    float x1 = x0 + (b->x + camX - x0) * k, y1 = y0 + (b->y + camY - y0) * k;
    int lit = lineLit(l);
    float cr, cg, cb, al, esp;
    if (k <= 0.0f) continue;
    if (l->kind == LI_RING)      { cr = 0.74f; cg = 0.78f; cb = 0.92f; al = lit ? 0.36f : 0.13f; esp = 1.3f; }
    else if (l->kind == LI_THREAD)  { cr = 0.56f; cg = 0.64f; cb = 1.00f; al = lit ? 0.85f : 0.20f; esp = 1.6f; }
    else                         { cr = ar;    cg = ag;    cb = ab;    al = lit ? 0.90f : 0.22f; esp = lit ? 2.4f : 1.5f; }
    line(x0, y0, x1, y1, esp, lit ? 11.0f : 6.0f, cr, cg, cb, al);
    // Comet: the story running TOWARD the focused node. Without animation, the lit
    // line already says the same.
    if (lit && !reduced && k >= 1.0f && l->kind != LI_RING) {
      float t = fmodf(time_ * 0.55f + (float)i * 0.37f, 1.0f);
      float fx, fy, px, py, v;
      const ExNo *of = l->a == focus ? b : a, *to = l->a == focus ? a : b;
      fx = of->x + camX; fy = of->y + camY;
      px = fx + (to->x + camX - fx) * t; py = fy + (to->y + camY - fy) * t;
      v = sinf(t * 3.14159265f);
      glow(px, py, 20.0f, cr, cg, cb, 0.85f * v);
      disk(px, py, 3.2f, 0.96f, 0.97f, 1.0f, 0.95f * v);
    }
  }
}

// --- desenho: nos -------------------------------------------------------------

static void drawNo(int i, int reduced) {
  ExNo *n = &nodes[i];
  float e = reduced ? 1.0f : smooth((entry - n->lag) / 0.5f);
  float f = n->focus, x = n->x + camX, y = n->y + camY;
  float ar, ag, ab, esc = 0.6f + 0.4f * e;
  int tr, tg, tb;
  if (e <= 0.01f) return;
  accent(&ar, &ag, &ab);
  inkAccent(&tr, &tg, &tb);

  if (n->kind == NO_NO) {
    const MapWork *o = &map.no[n->ref];
    float r = (46.0f + 12.0f * f) * esc;
    glow(x, y, r + 34.0f + 10.0f * f, 0.62f, 0.70f, 1.0f, (0.16f + 0.30f * f) * e);
    disk(x, y, r + 3.0f + f * 1.5f, f > 0.5f ? ar : 0.86f, f > 0.5f ? ag : 0.88f,
          f > 0.5f ? ab : 0.95f, (0.38f + 0.62f * f) * e);
    if (!avatar(o->poster, x, y, r, e)) disk(x, y, r, 0.10f, 0.11f, 0.16f, e);
    labelCentered(TXT_CAPTION2, o->title_text, 232, 234, 240, x, y + r + 12.0f, 210.0f,
                   (0.62f + 0.38f * f) * e);
  } else if (n->kind == NO_BRIDGE) {
    const MapWork *o = &map.bridges[n->ref].work;
    int center = n->ref == 0;
    float h = (center ? 216.0f : 104.0f) * (1.0f + 0.16f * f) * esc, w = h * 2.0f / 3.0f;
    GfxRect r = { x - w * 0.5f, y - h * 0.5f, w, h };
    glow(x, y, h * 0.62f + 30.0f, ar, ag, ab, (center ? 0.42f : 0.20f + 0.28f * f) * e);
    if (f > 0.02f) gfx_color((GfxRect){ r.x - 3, r.y - 3, r.w + 6, r.h + 6 }, 0.07f, ar, ag, ab, 0.95f * f * e);
    poster(o->poster, r, f, e);
    if (center) {
      TxtLine l = txt_line(TXT_CAPTION2, i18n("YOUR NEXT STORY"), tr, tg, tb, 255);
      txt_draw_alpha(l, x - l.w * 0.5f, r.y - 34.0f, e);
      labelCentered(TXT_CAPTION2, o->title_text, 240, 241, 245, x, r.y + r.h + 12.0f, 260.0f, e);
    } else if (f > 0.05f) {
      labelCentered(TXT_CAPTION2, o->title_text, 240, 241, 245, x, r.y + r.h + 10.0f, 230.0f, f * e);
    }
  } else if (n->kind == NO_THREAD) {
    const MapThread *fi = &map.threads[n->ref];
    float r = (34.0f + 10.0f * f) * esc;
    glow(x, y, r + 30.0f, 0.50f, 0.58f, 1.0f, (0.22f + 0.30f * f) * e);
    disk(x, y, r + 3.0f, 0.56f, 0.64f, 1.0f, (0.55f + 0.45f * f) * e);
    if (!avatar(fi->photo, x, y, r, e)) {
      char ini[8];
      TxtLine l;
      disk(x, y, r, 0.12f, 0.13f, 0.22f, e);
      snprintf(ini, sizeof ini, "%.*s", (fi->name_str[0] & 0x80) ? 2 : 1, fi->name_str);
      l = txt_line(TXT_HEADLINE, ini, 214, 222, 255, 255);
      txt_draw_alpha(l, x - l.w * 0.5f, y - l.h * 0.5f, e);
    }
    labelCentered(TXT_CAPTION2, fi->name_str, 196, 206, 255, x, y + r + 10.0f, 220.0f, (0.7f + 0.3f * f) * e);
  } else if (n->kind == NO_LUCK) {
    float r = (40.0f + 8.0f * f) * esc;
    float spin = spinning ? spinT / EX_SPIN_S : 0.0f;
    glow(x, y, r + 30.0f + 16.0f * sinf(spin * 3.14159265f), ar, ag, ab, (0.20f + 0.35f * f) * e);
    disk(x, y, r + 3.0f, ar, ag, ab, (0.45f + 0.55f * f) * e);
    if (!spinning || !avatar(posterOfNo(n), x, y, r, e)) {
      TxtLine l;
      disk(x, y, r, 0.09f, 0.09f, 0.13f, e);
      l = txt_line(TXT_TITLE3, "?", 246, 246, 250, 255);
      txt_draw_alpha(l, x - l.w * 0.5f, y - l.h * 0.5f, e);
    }
    labelCentered(TXT_CAPTION2, i18n("Guided luck"), tr, tg, tb, x, y + r + 10.0f, 200.0f, (0.7f + 0.3f * f) * e);
  } else if (n->kind == NO_DRAWN && drawn >= 0) {
    const MapWork *o = &map.luck[drawn];
    float h = 112.0f * (1.0f + 0.16f * f) * esc, w = h * 2.0f / 3.0f;
    GfxRect r = { x - w * 0.5f, y - h * 0.5f, w, h };
    glow(x, y, h * 0.62f + 26.0f, ar, ag, ab, (0.26f + 0.26f * f) * e);
    if (f > 0.02f) gfx_color((GfxRect){ r.x - 3, r.y - 3, r.w + 6, r.h + 6 }, 0.07f, ar, ag, ab, 0.95f * f * e);
    poster(o->poster, r, f, e);
    labelCentered(TXT_CAPTION2, o->title_text, 240, 241, 245, x, r.y + r.h + 10.0f, 220.0f, (0.6f + 0.4f * f) * e);
  }
}

// --- desenho: linha do tempo -----------------------------------------------------

static void drawTime(void) {
  float x0 = settings_content_x(), x1 = EX_SKY_DIR - 20.0f, y = EX_TIME_Y;
  int d0, d1, step, d, i, tr, tg, tb;
  float ar, ag, ab;
  float e = smooth((entry - 0.4f) / 0.8f);
  if (map.yearMax <= 0 || map.yearMin <= 0 || e <= 0.01f) return;
  accent(&ar, &ag, &ab);
  inkAccent(&tr, &tg, &tb);
  d0 = (map.yearMin / 10) * 10;
  d1 = (map.yearMax / 10) * 10 + 10;
  if (d1 - d0 < 30) { d0 -= 10; d1 += 10; }
  step = (d1 - d0) > 70 ? 20 : 10;
#define XYEAR(a) (x0 + (x1 - x0) * ((float)(a) - (float)d0) / (float)(d1 - d0))
  gfx_color((GfxRect){ x0, y, (x1 - x0) * e, 1.0f }, 0.0f, 0.60f, 0.64f, 0.76f, 0.40f);
  for (d = d0; d <= d1; d += step) {
    char s[8];
    TxtLine l;
    float x = XYEAR(d);
    snprintf(s, sizeof s, "%d", d);
    gfx_color((GfxRect){ x, y - 5.0f, 1.0f, 11.0f }, 0.0f, 0.60f, 0.64f, 0.76f, 0.45f * e);
    l = txt_line(TXT_CAPTION2, s, 150, 156, 172, 255);
    txt_draw_alpha(l, x - l.w * 0.5f, y + 14.0f, e);
  }
  for (i = 0; i < nNodes; i++) {
    const MapWork *o = workOfNo(&nodes[i]);
    float x, f = nodes[i].focus;
    int seed = nodes[i].kind == NO_NO;
    if (!o || !o->year) continue;
    x = XYEAR(o->year);
    if (f > 0.05f) {
      // The node's thread to its year: the same star seen in time.
      float nx = nodes[i].x + camX, ny = nodes[i].y + camY + 60.0f;
      line(nx, ny, x, y - 12.0f, 1.2f, 8.0f, ar, ag, ab, 0.38f * f * e);
      glow(x, y, 24.0f, ar, ag, ab, 0.7f * f * e);
      { char s[8]; TxtLine l;
        snprintf(s, sizeof s, "%d", o->year);
        l = txt_line(TXT_CAPTION2, s, tr, tg, tb, 255);
        txt_draw_alpha(l, x - l.w * 0.5f, y - 42.0f, f * e); }
    }
    disk(x, y, (seed ? 5.0f : 4.0f) + 3.0f * f,
          seed ? 0.92f : ar, seed ? 0.94f : ag, seed ? 1.0f : ab, (0.75f + 0.25f * f) * e);
  }
#undef XYEAR
}

// --- desenho: painel ---------------------------------------------------------------

static void labelSpaced(const char *s, float x, float y, float a) {
  int tr, tg, tb;
  inkAccent(&tr, &tg, &tb);
  txt_tracking(TXT_CAPTION2, s, tr, tg, tb, x, y, a, 2.4f);
}

static void metaWork(const MapWork *o, char *dst, size_t n) {
  char rating[24] = "";
  if (o->rating > 0) snprintf(rating, sizeof rating, "   ·   TMDB %d.%d", o->rating / 10, o->rating % 10);
  if (o->year) snprintf(dst, n, "%s   ·   %d%s", i18n(!strcmp(o->kind, "series") ? "TV Show" : "Filme"), o->year, rating);
  else snprintf(dst, n, "%s%s", i18n(!strcmp(o->kind, "series") ? "TV Show" : "Filme"), rating);
}

static void phraseBridge(const MapBridge *p, char *dst, size_t n) {
  int so = p->a == p->b;
  switch (p->elo) {
    case MAP_ELO_THEME:   snprintf(dst, n, i18n(so ? "It also explores %s." : "Both explore %s."), i18n(p->reason)); break;
    case MAP_ELO_PERSON: snprintf(dst, n, i18n("The thread between them: %s."), p->reason); break;
    case MAP_ELO_GENRE: snprintf(dst, n, i18n(so ? "The same taste for %s." : "Both pass through %s."), i18n(p->reason)); break;
    case MAP_ELO_DOUBLE:  snprintf(dst, n, "%s", i18n("TMDB lands here from both of them.")); break;
    case MAP_ELO_DECADE: snprintf(dst, n, i18n("Both are from the %ss."), p->reason); break;
    default:              snprintf(dst, n, "%s", i18n("A neighbor of what you love.")); break;
  }
}

static float panelWork(const MapWork *o, float x, float y, float a, int sinLines) {
  char meta[96];
  float h;
  h = txt_block(TXT_TITLE3, o->title_text, 246, 246, 248, x, y, EX_PANEL_W, 56.0f, a, 2);
  y += h + 8.0f;
  metaWork(o, meta, sizeof meta);
  { TxtLine l = txt_line_cut(TXT_HERO_META, meta, 186, 190, 202, 255, EX_PANEL_W);
    txt_draw_alpha(l, x, y, a); }
  y += 40.0f;
  if (o->synopsis[0] && sinLines > 0) {
    y += 8.0f;
    y += txt_block(TXT_CAPTION, o->synopsis, 214, 217, 226, x, y, EX_PANEL_W, 31.0f, a * 0.92f, sinLines);
  }
  return y;
}

static void actionPanel(const char *s, float a) {
  float ar, ag, ab;
  GfxRect r = { EX_PANEL_X, 916.0f, 0, 54.0f };
  TxtLine ok, l;
  accent(&ar, &ag, &ab);
  ok = txt_line(TXT_CAPTION2, "OK", settings_ink_focus(), settings_ink_focus(), settings_ink_focus(), 255);
  l = txt_line(TXT_BODY, s, 240, 241, 245, 255);
  r.w = ok.w + 28.0f + 18.0f + l.w + 22.0f;
  gfx_color(r, 0.5f, 0.14f, 0.15f, 0.19f, 0.86f * a);
  gfx_color((GfxRect){ r.x + 8.0f, r.y + 9.0f, ok.w + 26.0f, 36.0f }, 0.5f, ar, ag, ab, a);
  txt_draw_alpha(ok, r.x + 21.0f, r.y + (r.h - ok.h) * 0.5f, a);
  txt_draw_alpha(l, r.x + ok.w + 50.0f, r.y + (r.h - l.h) * 0.5f, a);
}

static void listTitles(const char *label2, const int *no, int n, float x, float *y, float a) {
  int i;
  if (n <= 0) return;
  labelSpaced(label2, x, *y, a);
  *y += 34.0f;
  for (i = 0; i < n && i < 4; i++) {
    TxtLine l = txt_line_cut(TXT_BODY, map.no[no[i]].title_text, 226, 228, 236, 255, EX_PANEL_W - 28.0f);
    disk(x + 5.0f, *y + l.h * 0.5f, 4.0f, 0.86f, 0.88f, 0.96f, 0.9f * a);
    txt_draw_alpha(l, x + 22.0f, *y, a);
    *y += 36.0f;
  }
  *y += 10.0f;
}

static void drawPanel(void) {
  const ExNo *n = (focus >= 0 && focus < nNodes) ? &nodes[focus] : NULL;
  float x = EX_PANEL_X, y = 268.0f, a = panelA;
  int tr, tg, tb;
  if (!n) return;
  inkAccent(&tr, &tg, &tb);

  if (n->kind == NO_BRIDGE) {
    const MapBridge *p = &map.bridges[n->ref];
    char phrase[160];
    labelSpaced(i18n(n->ref == 0 ? "YOUR NEXT STORY" : "A BRIDGE BETWEEN STORIES"), x, y, a);
    y += 42.0f;
    // The two it comes from, in miniature: the "because you watched" drawn.
    { GfxRect m = { x, y, 58.0f, 87.0f };
      TxtLine pq = txt_line(TXT_CAPTION2, i18n("Because you watched"), 170, 174, 188, 255);
      float tx = x + (p->a != p->b ? 140.0f : 74.0f);
      poster(map.no[p->a].poster, m, 0, a);
      if (p->a != p->b) {
        TxtLine more = txt_line(TXT_HEADLINE, "+", tr, tg, tb, 255);
        txt_draw_alpha(more, x + 62.0f + (14.0f - more.w * 0.5f), y + 26.0f, a);
        m.x += 80.0f;
        poster(map.no[p->b].poster, m, 0, a);
      }
      txt_draw_alpha(pq, tx, y + 4.0f, a);
      { TxtLine t1 = txt_line_cut(TXT_BODY, map.no[p->a].title_text, 232, 234, 240, 255, EX_PANEL_W - (tx - x));
        txt_draw_alpha(t1, tx, y + 32.0f, a); }
      if (p->a != p->b) {
        TxtLine t2 = txt_line_cut(TXT_BODY, map.no[p->b].title_text, 232, 234, 240, 255, EX_PANEL_W - (tx - x));
        txt_draw_alpha(t2, tx, y + 62.0f, a);
      } }
    y += 120.0f;
    phraseBridge(p, phrase, sizeof phrase);
    { TxtLine fl = txt_line_cut(TXT_CALLOUT, phrase, tr, tg, tb, 255, EX_PANEL_W);
      txt_draw_alpha(fl, x, y, a); }
    y += 56.0f;
    panelWork(&p->work, x, y, a, 5);
    actionPanel(i18n(opening ? "Opening…" : "Open title"), a);
  } else if (n->kind == NO_NO) {
    const MapWork *o = &map.no[n->ref];
    static const char *const ORIGIN[] = { "YOU WATCHED", "YOU'RE WATCHING", "ON YOUR LIST", "TRENDING IN YOUR CATALOG" };
    char themes[200] = "";
    int i, bridges[MAP_BRIDGE_MAX], np = 0;
    labelSpaced(i18n(ORIGIN[map.noOrigin[n->ref] & 3]), x, y, a);
    y += 42.0f;
    y = panelWork(o, x, y, a, 4) + 18.0f;
    for (i = 0; i < map.nThemes; i++)
      if ((map.themes[i].mask >> n->ref) & 1u) {
        size_t k = strlen(themes);
        snprintf(themes + k, sizeof themes - k, "%s%s", k ? "   ·   " : "", i18n(map.themes[i].name_str));
      }
    if (themes[0]) {
      labelSpaced(i18n("RECURRING THEMES"), x, y, a);
      y += 34.0f;
      { TxtLine l = txt_line_cut(TXT_BODY, themes, tr, tg, tb, 255, EX_PANEL_W);
        txt_draw_alpha(l, x, y, a); }
      y += 50.0f;
    }
    for (i = 0; i < map.nBridges; i++)
      if (map.bridges[i].a == n->ref || map.bridges[i].b == n->ref) bridges[np++] = i;
    if (np > 0 && y < 820.0f) {
      labelSpaced(i18n("LEADS TO"), x, y, a);
      y += 34.0f;
      for (i = 0; i < np && i < 3 && y < 880.0f; i++) {
        char s[160];
        TxtLine l;
        snprintf(s, sizeof s, "→  %s", map.bridges[bridges[i]].work.title_text);
        l = txt_line_cut(TXT_BODY, s, 226, 228, 236, 255, EX_PANEL_W);
        txt_draw_alpha(l, x, y, a);
        y += 36.0f;
      }
    }
    actionPanel(i18n(opening ? "Opening…" : "Open title"), a);
  } else if (n->kind == NO_THREAD) {
    const MapThread *f = &map.threads[n->ref];
    int series2 = f->n > 0 && !strcmp(map.no[f->seeds[0]].kind, "series");
    labelSpaced(i18n("ONE PERSON'S THREAD"), x, y, a);
    y += 42.0f;
    y += txt_block(TXT_TITLE3, f->name_str, 246, 246, 248, x, y, EX_PANEL_W, 56.0f, a, 2) + 6.0f;
    { TxtLine l = txt_line(TXT_HERO_META, i18n(f->direction ? (series2 ? "Created by" : "Direção") : "Acting"),
                             186, 190, 202, 255);
      txt_draw_alpha(l, x, y, a); }
    y += 52.0f;
    listTitles(i18n("RUNS THROUGH"), f->seeds, f->n, x, &y, a);
    if (f->hasNext) {
      labelSpaced(i18n("NEXT ON THE THREAD"), x, y, a);
      y += 38.0f;
      poster(f->next.poster, (GfxRect){ x, y, 96.0f, 144.0f }, 0, a);
      { char meta[96];
        float tx = x + 116.0f, w = EX_PANEL_W - 116.0f;
        float h = txt_block(TXT_HEADLINE, f->next.title_text, 244, 245, 248, tx, y, w, 44.0f, a, 2);
        metaWork(&f->next, meta, sizeof meta);
        { TxtLine l = txt_line_cut(TXT_CAPTION2, meta, 176, 180, 194, 255, w);
          txt_draw_alpha(l, tx, y + h + 6.0f, a); } }
      actionPanel(i18n(opening ? "Opening…" : "Open the next on the thread"), a);
    }
  } else if (n->kind == NO_LUCK) {
    char s[160];
    labelSpaced(i18n("GUIDED LUCK"), x, y, a);
    y += 42.0f;
    y += txt_block(TXT_TITLE3, i18n("Let your taste choose"), 246, 246, 248, x, y, EX_PANEL_W, 56.0f, a, 2) + 14.0f;
    snprintf(s, sizeof s, i18n("A draw among %d stories that cross your themes, beyond the ones already in the sky."),
             map.nLuck);
    txt_block(TXT_CAPTION, s, 214, 217, 226, x, y, EX_PANEL_W, 31.0f, a, 4);
    actionPanel(i18n(spinning ? "Spinning…" : drawn >= 0 ? "Spin again" : "Spin"), a);
  } else if (n->kind == NO_DRAWN && drawn >= 0) {
    labelSpaced(i18n("THE DRAW PICKED"), x, y, a);
    y += 42.0f;
    panelWork(&map.luck[drawn], x, y, a, 7);
    actionPanel(i18n(opening ? "Opening…" : "Open title"), a);
  }
}

// One curiosity per day, taken from the crossing itself.
static void trivia(char *dst, size_t n) {
  char facts[5][200];
  int nf = 0, i, dec[16] = { 0 };
  time_t now = time(NULL);
  struct tm *tm = localtime(&now);
  dst[0] = 0;
  if (map.nThreads > 0)
    snprintf(facts[nf++], sizeof facts[0], i18n("%s runs through %d stories you watched."),
             map.threads[0].name_str, map.threads[0].n);
  if (map.nThemes > 0)
    snprintf(facts[nf++], sizeof facts[0], i18n("“%s” comes back in %d of your stories."),
             i18n(map.themes[0].name_str), map.themes[0].n);
  if (map.yearMax - map.yearMin >= 15 && map.yearMin > 0)
    snprintf(facts[nf++], sizeof facts[0], i18n("Your taste spans %d years of stories: from %d to %d."),
             map.yearMax - map.yearMin, map.yearMin, map.yearMax);
  if (map.nBridges > 0 && map.bridges[0].a != map.bridges[0].b)
    snprintf(facts[nf++], sizeof facts[0], i18n("%s and %s cross paths in %s."),
             map.no[map.bridges[0].a].title_text, map.no[map.bridges[0].b].title_text,
             map.bridges[0].work.title_text);
  for (i = 0; i < map.nNo; i++)
    if (map.no[i].year >= 1900) { int d = (map.no[i].year - 1900) / 10; if (d < 16) dec[d]++; }
  for (i = 0; i < 16 && nf < 5; i++)
    if (dec[i] >= 3) {
      snprintf(facts[nf++], sizeof facts[0], i18n("The %ds show up in %d of your stories."),
               1900 + i * 10, dec[i]);
      break;
    }
  if (!nf) return;
  snprintf(dst, n, "%s", facts[(tm ? tm->tm_yday : 0) % nf]);
}

static void drawHeader(void) {
  TxtLine t = txt_line(TXT_TITLE2, i18n("Explore"), 246, 246, 248, 255);
  float x = settings_content_x();
  txt_draw(t, x, 54.0f);
  { TxtLine s = txt_line(TXT_BODY, i18n("What you watched, linked by what the stories share"),
                           180, 184, 198, 255);
    txt_draw(s, x, 128.0f); }
  if (map.loading) {
    float pulse = settings_animations_reduced() ? 1.0f : 0.55f + 0.45f * sinf(time_ * 3.0f);
    TxtLine c = txt_line(TXT_CAPTION2, i18n("Crossing stories…"), 170, 176, 196, 255);
    txt_draw_alpha(c, x, 170.0f, pulse);
  }
  if (triviaTxt[0]) {
    labelSpaced(i18n("TODAY'S CURIOSITY"), EX_PANEL_X, 62.0f, 1.0f);
    txt_block(TXT_CALLOUT, triviaTxt, 236, 238, 244, EX_PANEL_X, 98.0f, EX_PANEL_W, 38.0f, 1.0f, 3);
  }
  { TxtLine aj = txt_line(TXT_CAPTION2, i18n("Arrows   Move across the sky   ·   OK   Open"),
                            140, 146, 162, 255);
    txt_draw(aj, EX_PANEL_X, 1010.0f); }
}

// --- ciclo ------------------------------------------------------------------------

void explore_start(void) {
  nNodes = nLines = 0;
  focus = 0;
  time_ = entry = 0.0f;
  panelA = 0.0f;
  camX = camY = 0.0f;
  quit = askedOpen = opening = 0;
  spinning = 0;
  drawn = -1;
  showedPanel = -1;
  memset(&map, 0, sizeof map);
  mapRev = 0;
  triviaTxt[0] = 0;
  map_request();
  if (map_copy(&map, &mapRev)) build();
}

void explore_end(void) {
  nNodes = 0;
  askedOpen = 0;
  quit = 0;
}

void explore_event(const SDL_Event *e) {
  SDL_Keycode k;
  int v = -1;
  if (!e || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE || k == SDLK_DELETE) { quit = 1; return; }
  if (spinning) return;
  if (k == SDLK_LEFT)  { v = neighbor(-1, 0); if (v < 0) { quit = 1; return; } }
  if (k == SDLK_RIGHT) v = neighbor(1, 0);
  if (k == SDLK_UP)    v = neighbor(0, -1);
  if (k == SDLK_DOWN)  v = neighbor(0, 1);
  if (v >= 0) { focus = v; opening = 0; return; }
  if ((k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) && focus >= 0 && focus < nNodes) {
    const ExNo *n = &nodes[focus];
    if (n->kind == NO_LUCK) rotate();
    else openWork(workOfNo(n));
  }
}

void explore_update(float dt, Uint32 now) {
  int reduced = settings_animations_reduced(), i;
  (void)now;
  if (map_copy(&map, &mapRev)) {
    // The map grows while TMDB answers; the entrance continues from where it was so
    // as not to re-present the whole sky for every new seed.
    if (drawn >= map.nLuck) drawn = -1;
    build();
  }
  time_ += reduced ? 0.0f : dt;
  entry += dt;
  if (reduced) entry = 10.0f;
  if (opening && !desc_title_fetching()) opening = 0;
  for (i = 0; i < nNodes; i++) {
    float target = i == focus ? 1.0f : 0.0f;
    nodes[i].focus = reduced ? target : anim_spring(nodes[i].focus, target, dt, 14.0f);
  }
  if (focus != showedPanel) { showedPanel = focus; if (!reduced) panelA = 0.0f; }
  panelA = reduced ? 1.0f : anim_spring(panelA, 1.0f, dt, 9.0f);
  if (focus >= 0 && focus < nNodes) {
    // Camera drift: the sky tilts slightly toward the focused node.
    float cx = (centerX - nodes[focus].x) * 0.05f, cy = (centerY - nodes[focus].y) * 0.05f;
    camX = reduced ? cx : anim_spring(camX, cx, dt, 3.0f);
    camY = reduced ? cy : anim_spring(camY, cy, dt, 3.0f);
  }
  if (spinning) {
    float t;
    spinT += dt;
    if (reduced || spinT >= EX_SPIN_S) { finishSpin(); return; }
    // Slows down like a roulette: many posters at the start, few at the end,
    // and the last one shown is the drawn one.
    t = 1.0f - powf(1.0f - spinT / EX_SPIN_S, 3.0f);
    spinShows = ((spinFinal - 24 + (int)(t * 24.0f)) % map.nLuck + map.nLuck) % map.nLuck;
  }
}

void explore_draw(Uint32 now) {
  int reduced = settings_animations_reduced(), i;
  (void)now;
  drawSky();
  if (nNodes == 0) {
    TxtLine v = txt_line(TXT_TITLE3, i18n("The sky appears once the catalog loads"), 236, 238, 244, 255);
    TxtLine s = txt_line(TXT_BODY, i18n("Watch something or save a title: every story becomes a star."),
                           176, 180, 194, 255);
    drawHeader();
    txt_draw(v, (NV_SCREEN_W - v.w) * 0.5f, 470.0f);
    txt_draw(s, (NV_SCREEN_W - s.w) * 0.5f, 546.0f);
    return;
  }
  drawThemes();
  drawLines(reduced);
  for (i = 0; i < nNodes; i++) if (i != focus) drawNo(i, reduced);
  if (focus >= 0 && focus < nNodes) drawNo(focus, reduced);
  drawTime();
  drawHeader();
  drawPanel();
}

int explore_wants_quit(void) {
  int v = quit;
  quit = 0;
  return v;
}

int explore_asked_open(int *idx_) {
  if (!askedOpen) return 0;
  askedOpen = 0;
  if (idx_) *idx_ = askedIndex;
  return 1;
}
