#include "coming_up.h"
#include "alerts.h"
#include "anim.h"
#include "app.h"
#include "catalog.h"
#include "eyes.h"
#include "film_light.h"
#include "gfx.h"
#include "hero_art.h"
#include "island.h"
#include "lang.h"
#include "layout.h"
#include "live_color.h"
#include "missing_art.h"
#include "pointer.h"
#include "settings.h"
#include "tex_cache.h"
#include "text.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define MAX_DATED   60
#define SIDE        64.0f        // from the edge of the wide one to its words
#define LOGO_BASE  632.0f
#define LOGO_H     190.0f
#define LOGO_W     760.0f
#define SPRING       9.5f
#define SAID_MS   2800u
// The posters of what has no day yet.
#define PO_W       168.0f
#define PO_H       252.0f
#define PO_GAP      24.0f
#define PO_TOP     204.0f        // the first heading
#define PO_HEAD     60.0f
#define PO_ROW     (PO_H + 26.0f)
#define PO_END     872.0f

typedef struct {
  char  imdb[24], art[512], poster[512], logo[512];
  int   at;                      // its index in schedule_list()
  float f, v;                    // how wide it is, and how fast that changes
  float say;                     // its words are there
  float on;                      // the reminder, for the word that changes
  float tint[3];
} Strip;
static Strip strips[MAX_DATED + 1];
static int   nDated, nStrips, later;     // later = the last strip is the one of posters
static int   laterAt[AG_MAX], nLater, laterFilms;
static float laterF[AG_MAX];
static char  behind[2][512];                // the picture of the poster in focus, and the one before
static float behindA[2];
static int   restAt;
static Uint32 restSince;
static float scroll, scrollV, rowScroll, rowScrollV;
static unsigned seen;
static int   seenN = -1, fresh;
static Uint32 artAt, drawnAt, saidAt;
static IslandNote said;

int coming_on(void) { return settings_three_places(); }

// ---------------------------------------------------------------------------
// Days and widths
void coming_day(const AgItem *it, char day[12], char hour[8]) {
  if (hour) hour[0] = 0;
  snprintf(day, 12, "%.10s", it->dataNext);
  if (it->premiere > 0) {
    time_t t = (time_t)it->premiere;
    struct tm lt;
    char d[40];
    int off;
    if (!localtime_r(&t, &lt)) return;
    snprintf(d, sizeof d, "%04d-%02d-%02d", lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday);
    // An instant a day or more away from the announced date belongs to another episode.
    off = schedule_days(d) - schedule_days(it->dataNext);
    if (off < -1 || off > 1 || schedule_days(d) < 0) return;
    snprintf(day, 12, "%.10s", d);
    if (hour) strftime(hour, 8, "%H:%M", &lt);
  }
}

void coming_wait(const AgItem *it, char *dst, size_t size) {
  char day[12], hour[8];
  int d;
  coming_day(it, day, hour);
  d = schedule_days(day);
  dst[0] = 0;
  if (d == AG_NO_DATA || d < 0) return;
  if (d == 0)      snprintf(dst, size, "%s", i18n(!it->movie && (!hour[0] || atoi(hour) >= 17) ? "Tonight" : "Today"));
  else if (d == 1) snprintf(dst, size, "%s", i18n("Tomorrow"));
  // The same steps as schedule_missing(): the day itself stands right above.
  else if (d < 14) snprintf(dst, size, i18n("%d days"), d);
  else if (d < 56) snprintf(dst, size, i18n("%d weeks"), d / 7);
  else             snprintf(dst, size, i18n("%d months"), d / 30 < 2 ? 2 : d / 30);
}

void coming_widths(int n, float *narrow, float *wide) {
  *narrow = n <= 2 ? 400.0f : n == 3 ? 300.0f : 220.0f;
  // From six on they pass by, and a slice of the next one says so.
  *wide = n <= 5 ? NV_SCREEN_W - (float)(n > 0 ? n - 1 : 0) * *narrow : NV_SCREEN_W - 4.4f * *narrow;
}

static int isDated(const AgItem *it) { return it && it->dataNext[0] && schedule_days(it->dataNext) >= 0; }

// "Sat 2 Jan", with the year when it is over ten months away.
static void dayWords(const char *day, const char *hour, char *dst, size_t size) {
  char m[32], y[8] = "";
  snprintf(m, sizeof m, "%s", i18n(schedule_month_name(schedule_month(day))));
  if (strlen(m) > 3 && (unsigned char)m[2] < 0x80) m[3] = 0;
  if (schedule_days(day) > 300) snprintf(y, sizeof y, " %d", schedule_year(day));
  snprintf(dst, size, "%s %d %s%s%s%s", i18n(schedule_week_name(schedule_week(day))), schedule_day(day), m, y,
           hour && hour[0] ? ", " : "", hour ? hour : "");
}

// ---------------------------------------------------------------------------
// What is on the page
static void artOf(Strip *s, const AgItem *it) {
  int i = cat_index_by_imdb(it->imdb);
  const CatItem *c = i >= 0 ? cat_item(i) : NULL;
  const char *l = c ? hero_art_logo_session_larg(c, LOGO_W) : NULL;
  alerts_art(it->imdb, s->poster, s->art, sizeof s->art);
  if (!s->poster[0]) snprintf(s->poster, sizeof s->poster, "%s", it->poster);
  if (!s->art[0] || tex_failed(s->art)) snprintf(s->art, sizeof s->art, "%s", s->poster);
  s->logo[0] = 0;
  if (l && *l) snprintf(s->logo, sizeof s->logo, "%s", l);
  else if (!strncmp(it->imdb, "tt", 2)) snprintf(s->logo, sizeof s->logo, "https://images.metahub.space/logo/medium/%.15s/img", it->imdb);
}

static int stripOf(int focus) {
  int i;
  for (i = 0; i < nDated; i++) if (strips[i].at == focus) return i;
  return later ? nDated : nDated - 1;
}

static void collect(int focus) {
  static Strip was[MAX_DATED + 1];
  int n = schedule_n(), nWas = nStrips, i, j, k, same = 1;
  static long long key[MAX_DATED + 1];
  memcpy(was, strips, sizeof was);
  nDated = nLater = laterFilms = 0;
  for (i = 0; i < n; i++) {
    const AgItem *it = schedule_list(i);
    char day[12], hour[8];
    long long at;
    if (!it || !it->imdb[0]) continue;
    if (!isDated(it)) {
      if (nLater < AG_MAX) { laterAt[nLater++] = i; if (it->lanc == AG_LANC_EM_POSTER) laterFilms = nLater; }
      continue;
    }
    if (nDated == MAX_DATED) continue;
    coming_day(it, day, hour);
    at = (long long)schedule_days(day) * 2000 + (hour[0] ? atoi(hour) * 60 + atoi(hour + 3) : 1500);
    for (j = nDated; j > 0 && key[j - 1] > at; j--) { key[j] = key[j - 1]; strips[j] = strips[j - 1]; }
    key[j] = at;
    memset(&strips[j], 0, sizeof strips[j]);
    snprintf(strips[j].imdb, sizeof strips[j].imdb, "%s", it->imdb);
    strips[j].at = i;
    nDated++;
  }
  later = nLater > 0;
  nStrips = nDated + later;
  if (later) { memset(&strips[nDated], 0, sizeof strips[0]); strips[nDated].at = -1; }
  same = nStrips == nWas;
  for (i = 0; i < nStrips; i++) {
    for (k = 0; k < nWas && strcmp(was[k].imdb, strips[i].imdb); k++) {}
    if (k < nWas) { int at = strips[i].at; strips[i] = was[k]; strips[i].at = at; }
    if (k != i) same = 0;
  }
  // Pictures that come and go do it under a fade of the page as it was.
  if (!same && !fresh && drawnAt && SDL_GetTicks() - drawnAt < 100u) app_snap_area(0, 0, NV_SCREEN_W, NV_SCREEN_H);
  if (!same || fresh) {
    int on = stripOf(focus);
    float narrow, wide;
    coming_widths(nStrips, &narrow, &wide);
    for (i = 0; i < nStrips; i++) { strips[i].f = i == on ? 1.0f : 0.0f; strips[i].v = 0; if (fresh) strips[i].say = 0; }
    scroll = scrollV = 0;
    if (nStrips > 5) scroll = anim_clamp((float)(on - 1) * narrow, 0, (float)(nStrips - 1) * narrow + wide - NV_SCREEN_W);
  }
  fresh = 0;
  artAt = 0;
}

void coming_start(void) {
  nDated = nStrips = later = nLater = 0;
  seen = 0; seenN = -1; fresh = 1; drawnAt = 0;
  rowScroll = rowScrollV = 0;
  memset(strips, 0, sizeof strips);
  memset(laterF, 0, sizeof laterF);
  behind[0][0] = behind[1][0] = 0; behindA[0] = behindA[1] = 0; restAt = -1;
}

static void look(int focus) {
  unsigned r = schedule_list_revision();
  if (fresh || r != seen || schedule_n() != seenN) { seen = r; seenN = schedule_n(); collect(focus); }
}

int coming_first(void) {
  look(0);
  return nDated ? strips[0].at : nLater ? laterAt[0] : -1;
}

// ---------------------------------------------------------------------------
// The posters with no day: films in theaters first, then the rest, each under its heading
static int columns(void) {
  float narrow, wide;
  coming_widths(nStrips, &narrow, &wide);
  return (int)((wide - 2 * SIDE + PO_GAP) / (PO_W + PO_GAP));
}
static void cell(int k, int *row, int *col, float *y) {
  int cols = columns(), films = (laterFilms + cols - 1) / cols, own = k >= laterFilms, i = own ? k - laterFilms : k;
  *col = i % cols;
  *row = i / cols + (own ? films : 0);
  *y = (float)*row * PO_ROW + PO_HEAD * (own && laterFilms ? 2.0f : 1.0f);
}
static int laterOf(int focus) {
  int k;
  for (k = 0; k < nLater; k++) if (laterAt[k] == focus) return k;
  return 0;
}

int coming_move(int focus, SDL_Keycode k) {
  int s, i, at, row, col, r, c, best = -1;
  float y;
  look(focus);
  if (!nStrips) return k == SDLK_UP ? -1 : focus;
  s = stripOf(focus);
  if (s < nDated) {
    if (k == SDLK_UP) return -1;
    if (k == SDLK_LEFT && s > 0) return strips[s - 1].at;
    if (k == SDLK_RIGHT && s + 1 < nStrips) return s + 1 < nDated ? strips[s + 1].at : laterAt[0];
    return focus;
  }
  at = laterOf(focus);
  cell(at, &row, &col, &y);
  if (k == SDLK_LEFT) {
    if (col > 0) return laterAt[at - 1];
    return nDated ? strips[nDated - 1].at : focus;
  }
  if (k == SDLK_UP && row == 0) return -1;
  for (i = 0; i < nLater; i++) {
    cell(i, &r, &c, &y);
    if (k == SDLK_RIGHT && r == row && c == col + 1) return laterAt[i];
    // The one below or above, or the last of a shorter row.
    if ((k == SDLK_DOWN && r == row + 1 && c <= col) || (k == SDLK_UP && r == row - 1 && c <= col)) best = i;
  }
  return best >= 0 ? laterAt[best] : focus;
}

int coming_reminds(const AgItem *it) {
  char day[12];
  if (!it || it->movie || !schedule_can_remember(it->imdb)) return 0;
  coming_day(it, day, NULL);
  return schedule_days(day) > 0;
}

void coming_said(const AgItem *it, int on) {
  char day[12], w[64];
  if (!it) return;
  coming_day(it, day, NULL);
  dayWords(day, NULL, w, sizeof w);
  memset(&said, 0, sizeof said);
  said.kind = ISLAND_SAID;
  saidAt = SDL_GetTicks();
  if (!saidAt) saidAt = 1;
  snprintf(said.key, sizeof said.key, "r:%s:%d", it->imdb, on);
  snprintf(said.title, sizeof said.title, "%s", i18n(on ? "Reminder on" : "Reminder off"));
  snprintf(said.line, sizeof said.line, "%.120s \xc2\xb7 %s", it->title_text, w);
  said.icon = "sino";
  alerts_art(it->imdb, said.poster, said.art, sizeof said.art);
  if (!said.poster[0]) snprintf(said.poster, sizeof said.poster, "%s", it->poster);
}

const char *coming_art(int focus) {
  int s;
  if (!nStrips) return "";
  s = stripOf(focus);
  return s < nDated ? strips[s].art : behind[0];
}

// ---------------------------------------------------------------------------
void coming_update(float dt, Uint32 now, int focus) {
  float narrow, wide, to = 0;
  int i, on;
  look(focus);
  if (saidAt && now - saidAt < SAID_MS) island_want(&said); else saidAt = 0;
  if (!nStrips) return;
  if (!artAt || now - artAt > 700u) {      // the catalog may know a better picture by now
    artAt = now ? now : 1;
    for (i = 0; i < nDated; i++) { const AgItem *it = schedule_list(strips[i].at); if (it) artOf(&strips[i], it); }
  }
  on = stripOf(focus);
  coming_widths(nStrips, &narrow, &wide);
  for (i = 0; i < nStrips; i++) {
    Strip *s = &strips[i];
    const AgItem *it = s->at >= 0 ? schedule_list(s->at) : NULL;
    LiveColorPalette p;
    float acc[3];
    s->f = anim_spring2(&s->v, s->f, i == on ? 1.0f : 0.0f, dt, SPRING);
    if (fabsf(s->f - (i == on)) < .0004f && fabsf(s->v) < .01f) { s->f = i == on; s->v = 0; }
    if (i != on) s->say = anim_ramp(s->say, 0, dt, 130.0f);
    s->on = anim_spring(s->on, it && it->reminder ? 1.0f : 0.0f, dt, 14.0f);
    settings_accent(&acc[0], &acc[1], &acc[2]);
    if (s->art[0] && live_color_palette(s->art, &p) && p.ok) memcpy(acc, p.accent, sizeof acc);
    if (s->tint[0] + s->tint[1] + s->tint[2] <= 0) memcpy(s->tint, acc, sizeof acc);
    for (int k = 0; k < 3; k++) s->tint[k] = anim_spring(s->tint[k], acc[k], dt, 6.0f);
  }
  if (nStrips > 5) to = anim_clamp((float)(on - 1) * narrow, 0, (float)(nStrips - 1) * narrow + wide - NV_SCREEN_W);
  scroll = anim_spring2(&scrollV, scroll, to, dt, SPRING);
  if (later) {
    int k = laterOf(focus), row, col, last;
    float y, end, room = PO_END - PO_TOP;
    for (i = 0; i < nLater; i++) laterF[i] = anim_spring(laterF[i], on == nDated && laterAt[i] == focus ? 1.0f : 0.0f, dt, NV_SPRING_FOCUS);
    cell(nLater - 1, &last, &col, &end);
    cell(k, &row, &col, &y);
    to = on == nDated ? y + PO_H + 14.0f - room : 0;
    if (to > 0 && end + PO_H + 14.0f - to < room) to = end + PO_H + 14.0f - room;
    if (to > 0 && y - PO_HEAD < to) to = y - PO_HEAD;
    rowScroll = anim_spring2(&rowScrollV, rowScroll, to > 0 ? to : 0, dt, NV_SPRING2_SCROLL);
    // Behind the posters, once the focus rests on one and its picture is there.
    if (restAt != focus) { restAt = focus; restSince = now; }
    if (on == nDated && now - restSince > 220u) {
      const AgItem *it = schedule_list(focus);
      static Strip s;
      if (it) artOf(&s, it);
      if (it && strcmp(s.art, behind[0]) && (!s.art[0] || tex_failed(s.art) || tex_get_larg_any(s.art, NV_SCREEN_W))) {
        memcpy(behind[1], behind[0], sizeof behind[0]); behindA[1] = behindA[0];
        memcpy(behind[0], s.art, sizeof behind[0]); behindA[0] = 0;
      }
    }
    memcpy(strips[nDated].art, behind[0], sizeof behind[0]);   // whose color the page takes
    behindA[0] = anim_ramp(behindA[0], 1, dt, 420.0f);
    behindA[1] = anim_ramp(behindA[1], 0, dt, 420.0f);
  }
}

// ---------------------------------------------------------------------------
// Drawing
static void inTheMiddle(TxtLine l, float cx, float cy, const float rgb[3], float a) {
  film_ink(l, cx - (float)l.w * .5f, cy - (float)l.h * .5f, rgb, a);
}
static TxtLine fits(const char *s, float w, TxtStyle big, TxtStyle small) {
  TxtLine l = film_line(big, s, 0);
  return (float)l.w <= w ? l : film_line(small, s, w);
}

static void drawLogo(const Strip *s, const char *name, float x, float base, float maxW, float maxH, int middle, float a) {
  GLuint t = s->logo[0] ? tex_get_larg_any(s->logo, LOGO_W) : 0;
  if (a <= .003f) return;
  if (t) {
    float ap = tex_aspect(s->logo), h = maxH, w;
    if (ap <= 0) ap = 4;
    w = h * ap;
    if (w > maxW) { w = maxW; h = w / ap; }
    gfx_tex_aspect_current = 0;
    gfx_rect((GfxRect){ middle ? x - w * .5f : x, base - h, w, h }, t, tex_brand_dark(s->logo) ? GFX_BRAND : GFX_TEXT,
             0, 0, 0, 0, 1, 1, 1, a);
  } else if (!s->logo[0] || tex_failed(s->logo)) {
    if (middle) inTheMiddle(film_line(TXT_DK_SUB, name, maxW), x, base - 18.0f, FILM_WHITE, a);
    else txt_name(name, x, base, maxW, a);
  }
}

// Why it is here, in the title's color.
static void whyWords(const AgItem *it, char *dst, size_t size) {
  char day[12], hour[8];
  int d;
  coming_day(it, day, hour);
  d = schedule_days(day);
  if (it->movie) { snprintf(dst, size, "%s", i18n(it->lanc == AG_LANC_CINEMA ? "It comes to theaters" : d == 0 ? "You can watch it at home today" : "You can watch it at home")); return; }
  if (it->episode2 == 1) { snprintf(dst, size, "%s", i18n(it->season > 1 ? "It comes back" : "It starts")); return; }
  if (strcmp(it->kindEp, "standard") && schedule_milestone(it, dst, size)) return;
  snprintf(dst, size, "%s", i18n(d == 0 && (!hour[0] || atoi(hour) >= 17) ? "New episode tonight" : "New episode"));
}

static void factWords(const AgItem *it, char *dst, size_t size) {
  char part[5][130];
  int n = 0, i, c = cat_index_by_imdb(it->imdb);
  const CatItem *ci = c >= 0 ? cat_item(c) : NULL;
  size_t k = 0;
  if (it->movie) {
    snprintf(part[n++], sizeof part[0], "%s", i18n("Movie"));
    if (ci && ci->genre_name[0]) {        // "Movie · Drama · Mystery": without the kind it starts with
      const char *g = strstr(ci->genre_name, "\xc2\xb7");
      if (g) { for (g += 2; *g == ' '; g++) {} if (*g) snprintf(part[n++], sizeof part[0], "%.120s", g); }
    } else if (it->genre_name[0]) snprintf(part[n++], sizeof part[0], "%s", it->genre_name);
    // A saved film tells by itself: there is no reminder to set.
    snprintf(part[n++], sizeof part[0], "%s", i18n("You get an alert that day"));
  } else {
    if (it->season > 0 && it->episode2 > 0) snprintf(part[n++], sizeof part[0], "S%d E%d", it->season, it->episode2);
    if (it->nameEp[0]) snprintf(part[n++], sizeof part[0], "%s", it->nameEp);
    if (it->duration > 0) snprintf(part[n++], sizeof part[0], "%d min", it->duration);
    if (it->net[0]) snprintf(part[n++], sizeof part[0], "%s", it->net);
  }
  dst[0] = 0;
  for (i = 0; i < n && k < size; i++) k += (size_t)snprintf(dst + k, size - k, "%s%s", i ? "  \xc2\xb7  " : "", part[i]);
}

// What OK does, on the button it is on.
static void drawKey(const Strip *s, const AgItem *it, float x, float y, float a) {
  const char *off = i18n(coming_reminds(it) ? "Remind me" : "Open"), *on = i18n("Reminder on");
  float mix = coming_reminds(it) ? anim_smooth(s->on) : 0.0f;
  TxtLine one = film_line(TXT_TW_WORD, off, 0), two = film_line(TXT_TW_WORD, on, 0);
  GfxRect r = { x, y, anim_mix((float)one.w, (float)two.w, mix) + 60.0f, 62 };
  film_fill(r, 22, 1, a);
  film_ink(one, r.x + 30, r.y + (62 - one.h) * .5f, FILM_INK, a * anim_clamp(1 - mix * 2, 0, 1));
  film_ink(two, r.x + 30, r.y + (62 - two.h) * .5f, FILM_INK, a * anim_clamp(mix * 2 - 1, 0, 1));
}

static void drawDated(Strip *s, const AgItem *it, GfxRect r, float wide) {
  float f = anim_smooth(s->f), small = anim_clamp(1 - s->f * 3.0f, 0, 1), cx = r.x + r.w * .5f, x = r.x + SIDE, w = wide - 2 * SIDE;
  const float *deep, *lit;
  char t[420], wait[48], day[12], hour[8], when[80];
  GLuint tex = s->art[0] ? tex_get_larg_any(s->art, s->f > .92f ? NV_SCREEN_W : 960.0f) : 0;
  film_light_lend(s->tint);
  deep = film_light(FILM_DEEP); lit = film_light(FILM_LIT);
  gfx_color(r, 0, deep[0] * .5f, deep[1] * .5f, deep[2] * .5f, 1);
  if (tex) {
    gfx_tex_aspect_current = tex_aspect(s->art);
    gfx_rect(r, tex, GFX_PICTURE, 1, 0, 0, 0, deep[0] * .5f, deep[1] * .5f, deep[2] * .5f, 1);
    gfx_tex_aspect_current = 0;
  }
  if (f < 1) gfx_color(r, 0, 0, 0, 0, .46f * (1 - f));
  coming_wait(it, wait, sizeof wait);
  coming_day(it, day, hour);
  gfx_crop(r.x, r.y, r.w, r.h);
  if (small > 0) {
    dayWords(day, NULL, when, sizeof when);
    drawLogo(s, it->title_text, cx, 878, r.w - 48, 92, 1, small);
    inTheMiddle(film_line(TXT_DK_SUB, when, r.w - 16), cx, 930, FILM_SOFT, small);
    inTheMiddle(fits(wait, r.w - 20, TXT_DK_TIME, TXT_TW_WORD), cx, 978, FILM_WHITE, small);
  }
  if (s->f > .3f) {
    // The words come together, once the picture is nearly as wide as it gets.
    unsigned long before = txt_refused;
    float a = anim_smooth(s->say), y = LOGO_BASE + 34.0f;
    TxtLine l;
    if (s->say < 1) txt_boost(6);
    drawLogo(s, it->title_text, x, LOGO_BASE, w < LOGO_W ? w : LOGO_W, LOGO_H, 0, a);
    whyWords(it, t, sizeof t);
    l = film_line(TXT_DK_TITLE, t, w);
    film_ink(l, x, y, lit, a);
    factWords(it, t, sizeof t);
    l = film_line(TXT_DK_LABEL, t, w);
    film_ink(l, x, y + 64, FILM_WHITE, a);
    drawKey(s, it, x, y + 124, a);
    dayWords(day, hour, when, sizeof when);
    l = film_line(TXT_DK_LABEL, when, w);
    film_ink(l, x, 912 - l.h * .5f, FILM_SOFT, a);
    l = film_line(TXT_DK_NAME, wait, w);
    film_ink(l, x - 3, 978 - l.h * .5f, FILM_WHITE, a);
    if (s->say <= 0 && txt_refused != before) s->say = -.001f;   // not all of them are made yet
  }
  gfx_no_crop();
  film_light_back();
}

static void drawPoster(const char *url, GfxRect r, const char *name, float f, float a) {
  float round_ = 16.0f / r.h, c[3];
  GLuint t = url[0] ? tex_get_larg(url, PO_W) : 0;
  if (f > .01f && !eyes_card(r, round_, f, a)) {
    settings_accent(&c[0], &c[1], &c[2]);
    gfx_ring_outside(r, round_, 3, 4, c[0], c[1], c[2], f * a);
  }
  if (t) {
    gfx_tex_aspect_current = tex_aspect(url);
    gfx_rect(r, t, GFX_CARD, f, 0, 0, round_, 0, 0, 0, a);
    gfx_tex_aspect_current = 0;
  } else if (url[0] && !tex_failed(url)) gfx_skeleton(r, round_, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G, NV_COLOR_SKELETON_B, a);
  else art_missing_draw(r, round_, name, 1, a);
}
static const char *posterOf(const AgItem *it) {
  int i = cat_index_by_imdb(it->imdb);
  const CatItem *c = i >= 0 ? cat_item(i) : NULL;
  return c && c->poster[0] ? c->poster : it->poster;
}

static void drawLater(Strip *s, GfxRect r, float wide, int focus, void (*point)(int, int)) {
  float small = anim_clamp(1 - s->f * 3.0f, 0, 1), a, cx = r.x + r.w * .5f, x = r.x + SIDE, w = wide - 2 * SIDE;
  const float *deep;
  char t[200];
  int i, row, col, k = laterOf(focus);
  film_light_lend(s->tint);
  deep = film_light(FILM_DEEP);
  gfx_color(r, 0, .04f + deep[0] * .35f, .04f + deep[1] * .35f, .045f + deep[2] * .35f, 1);
  gfx_crop(r.x, r.y, r.w, r.h);
  for (i = 1; i >= 0; i--) {
    GLuint t2 = behind[i][0] && behindA[i] > 0 ? tex_get_larg_any(behind[i], NV_SCREEN_W) : 0;
    if (!t2 || s->f <= .02f) continue;
    gfx_tex_aspect_current = tex_aspect(behind[i]);
    gfx_rect(r, t2, GFX_PICTURE, 1, .95f, 0, 0, .02f + deep[0] * .35f, .02f + deep[1] * .35f, .025f + deep[2] * .35f,
             .8f * anim_smooth(behindA[i]) * anim_smooth(s->f));
    gfx_tex_aspect_current = 0;
  }
  if (small > 0) {
    // The first ones, one behind the other.
    int n = nLater > 3 ? 3 : nLater;
    for (i = n - 1; i >= 0; i--) {
      const AgItem *it = schedule_list(laterAt[i]);
      float pw = 150.0f - 16.0f * (float)i, ph = pw * 1.5f;
      GfxRect p = { cx - pw * .5f, 690.0f - ph - 58.0f * (float)i, pw, ph };
      if (it) drawPoster(posterOf(it), p, it->title_text, 0, small);
      if (i) gfx_color(p, 16.0f / p.h, 0, 0, 0, .28f * (float)i * small);
    }
    inTheMiddle(film_line(TXT_DK_SUB, i18n("No day yet"), r.w - 16), cx, 930, FILM_SOFT, small);
    if (nLater == 1) snprintf(t, sizeof t, "%s", i18n("1 title")); else snprintf(t, sizeof t, i18n("%d titles"), nLater);
    inTheMiddle(fits(t, r.w - 20, TXT_DK_TIME, TXT_TW_WORD), cx, 978, FILM_WHITE, small);
  }
  if (s->f > .3f) {
    unsigned long before = txt_refused;
    const AgItem *at = schedule_list(laterAt[k]);
    if (s->say < 1) txt_boost(6);
    a = anim_smooth(s->say);
    gfx_crop(r.x, PO_TOP - 22, r.w, PO_END - PO_TOP + 22);
    for (int g = 0; g < 2; g++) {
      int first = g ? laterFilms : 0;
      float y;
      TxtLine l;
      if (g ? laterFilms >= nLater : !laterFilms) continue;
      cell(first, &row, &col, &y);
      l = film_line(TXT_DK_LABEL, i18n(g ? "No date announced" : "In theaters"), w);
      film_ink(l, x, PO_TOP + y - PO_HEAD - rowScroll, FILM_SOFT, a);
    }
    for (int pass = 0; pass < 2; pass++)
      for (i = 0; i < nLater; i++) {
        const AgItem *it = schedule_list(laterAt[i]);
        float y, f = laterF[i], big = 1 + .05f * f;
        GfxRect p;
        if (!it || (f > .01f) != pass) continue;
        cell(i, &row, &col, &y);
        p = (GfxRect){ x + (float)col * (PO_W + PO_GAP) - PO_W * (big - 1) * .5f, PO_TOP + y - rowScroll - PO_H * (big - 1) * .5f, PO_W * big, PO_H * big };
        if (p.y > PO_END || p.y + p.h < PO_TOP - 22) continue;
        drawPoster(posterOf(it), p, it->title_text, f, a);
        if (pointer_active() && s->f > .9f) pointer_target(p.x, p.y, p.w, p.h, point, NULL, laterAt[i], 0);
      }
    gfx_crop(r.x, r.y, r.w, r.h);
    if (at) {
      TxtLine l;
      t[0] = 0;
      if (at->lanc == AG_LANC_EM_POSTER) snprintf(t, sizeof t, "%s", i18n("Streaming TBA"));
      else if (at->dataUlt[0]) { char q[64]; schedule_when(at->dataUlt, q, sizeof q); snprintf(t, sizeof t, i18n("Last episode on %s"), q); }
      else snprintf(t, sizeof t, "%s", i18n("No confirmed date"));
      l = film_line(TXT_DK_LABEL, t, w);
      film_ink(l, x, 912 - l.h * .5f, FILM_SOFT, a);
      l = fits(at->title_text, w, TXT_DK_VALUE, TXT_DK_TITLE);
      film_ink(l, x, 972 - l.h * .5f, FILM_WHITE, a);
    }
    if (s->say <= 0 && txt_refused != before) s->say = -.001f;
  }
  gfx_no_crop();
  film_light_back();
}

void coming_draw(Uint32 now, int focus, void (*point)(int, int)) {
  static Uint32 last;
  float narrow, wide, x = -scroll, dt = now - last < 100u ? (float)(now - last) / 1000.0f : 0;
  int i, on;
  last = now;
  drawnAt = now ? now : 1;
  if (!nStrips) {
    int wait = schedule_updating();
    TxtLine l = film_line(TXT_DK_VALUE, i18n(wait ? "Getting your shows and movies\xe2\x80\xa6" : "Nothing is coming up"), 0);
    // Nothing to wait for: the eyes are asleep.
    if (eyes_quiet()) eyes_waiting(NV_SCREEN_W * .5f, 430, 104, 1, wait ? .3f : 0, 0, now);
    inTheMiddle(l, NV_SCREEN_W * .5f, 640, FILM_WHITE, 1);
    if (!wait) inTheMiddle(film_line(TXT_DK_LABEL, i18n("Save a show or movie, or start watching one, for it to show up here"), 0),
                           NV_SCREEN_W * .5f, 706, FILM_SOFT, 1);
    return;
  }
  on = stripOf(focus);
  coming_widths(nStrips, &narrow, &wide);
  for (i = 0; i < nStrips; i++) {
    Strip *s = &strips[i];
    const AgItem *it = s->at >= 0 ? schedule_list(s->at) : NULL;
    float w = narrow + (wide - narrow) * s->f, end = x + w;
    GfxRect r = { roundf(x), 0, 0, NV_SCREEN_H };
    if (i == nStrips - 1 && end < NV_SCREEN_W) end = NV_SCREEN_W;
    r.w = roundf(end) - r.x;
    x += w;
    if (r.x >= NV_SCREEN_W || r.x + r.w <= 0) continue;
    if (i == on && s->f > .62f) {
      int waits = s->say < 0;            // set by the last drawing: some words were refused
      s->say = waits ? 0 : anim_ramp(s->say, 1, dt, 260.0f);
      if (app_snap_held()) s->say = waits ? 0 : 1;
    }
    if (pointer_active()) pointer_target(r.x, r.y, r.w, r.h, point, NULL, i == on ? focus : it ? s->at : laterAt[0], 0);
    if (it) drawDated(s, it, r, wide); else if (i == nDated) drawLater(s, r, wide, focus, point);
    if (i == on) eyes_watch(r.x + r.w * .5f, 560);
  }
  // Behind the top bar.
  gfx_rect((GfxRect){ 0, 0, NV_SCREEN_W, 250 }, 0, GFX_VEIL_TOP, 0, 0, 0, 0, 0, 0, 0, .78f);
}
