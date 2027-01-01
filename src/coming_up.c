#include "coming_up.h"
#include "alerts.h"
#include "anim.h"
#include "app.h"
#include "card_open.h"
#include "catalog.h"
#include "eyes.h"
#include "film_light.h"
#include "hero_art.h"
#include "lang.h"
#include "layout.h"
#include "live_color.h"
#include "missing_art.h"
#include "pointer.h"
#include "settings.h"
#include "tex_cache.h"
#include "text.h"
#include "yours.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define SIDE        64.0f        // from the edge of the wide one to its words
#define LOGO_BASE  706.0f
#define LOGO_H     200.0f
#define LOGO_W     760.0f
#define SPRING       9.5f
// What was watched, open.
#define PO_W       184.0f
#define PO_H       276.0f
#define PO_STEP    208.0f
#define PO_TOP     690.0f
#define PO_LOGO    566.0f
#define OPEN_MIN   960.0f        // it never opens less than this
#define NEXT_Y    (NV_ONE_TOP + NV_ONE_PITCH)     // where the row below has its name

typedef struct {
  char  key[48], art[512], poster[512], logo[512];
  float f, v;                    // how wide it is (a small card: how lit), and how fast that changes
  float say;                     // its words are there
  float tint[3];
} Strip;
static Coming list[COMING_MAX];
static Strip  strips[COMING_MAX];
static int    nAll, nPast;
// What was watched: one strip for all of them.
static float  open_, openV, openSay, pastScroll, pastScrollV;
static int    told = -1;                     // whose words are on it
static struct { char art[512]; float a; } behind[2];
static float  pastTint[3];
static int    restAt = -1;
static Uint32 restSince;
static float  scroll, scrollV, nextX, nextV;
static int    was, fresh = 1;
static Uint32 artAt;
static GfxRect cardRect;
static float  dy;                // the whole row, on its way in or out (coming_draw)

int coming_on(void) { return settings_three_places(); }
const Coming *coming_at(int i) { return i >= 0 && i < nAll ? &list[i] : NULL; }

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

void coming_wait(const Coming *c, char *dst, size_t size) {
  int d = schedule_days(c->day);
  dst[0] = 0;
  if (d == AG_NO_DATA || d < 0) return;
  // "Tonight" is for what you still wait for.
  if (d == 0)      snprintf(dst, size, "%s", i18n(!c->it.movie && !c->out && (!c->hour[0] || atoi(c->hour) >= 17) ? "Tonight" : "Today"));
  else if (d == 1) snprintf(dst, size, "%s", i18n("Tomorrow"));
  // The same steps as schedule_missing(): the day itself stands right above.
  else if (d < 14) snprintf(dst, size, i18n("%d days"), d);
  else if (d < 56) snprintf(dst, size, i18n("%d weeks"), d / 7);
  else             snprintf(dst, size, i18n("%d months"), d / 30 < 2 ? 2 : d / 30);
}

// So many fill the screen; more pass by, and a slice of the next one says so.
static int fitting(int past) { return past ? 4 : 5; }
void coming_widths(int n, int past, float *narrow, float *wide) {
  float room = NV_SCREEN_W - (past ? COMING_SLIM : 0.0f);
  int k = fitting(past);
  *narrow = n <= 2 ? 400.0f : n == 3 ? 300.0f : 220.0f;
  *wide = n <= k ? room - (float)(n > 0 ? n - 1 : 0) * *narrow : room - ((float)k - .6f) * *narrow;
}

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
// What is coming
static long long orderOf(const Coming *c) {
  // What is out already goes before what is on later that day.
  return (long long)schedule_days(c->day) * 2000 + (c->out ? 0 : c->hour[0] ? atoi(c->hour) * 60 + atoi(c->hour + 3) : 1500);
}
static int put(Coming *out, int n, int max, const Coming *c) {
  long long at = orderOf(c);
  int j;
  for (j = n; j > 0 && (orderOf(&out[j - 1]) > at ||
       (orderOf(&out[j - 1]) == at && strcmp(out[j - 1].it.title_text, c->it.title_text) > 0)); j--)
    if (j < max) out[j] = out[j - 1];
  if (j < max) out[j] = *c;
  return n < max ? n + 1 : n;
}

int coming_list(Coming *out, int max) {
  static AgDrop drops[AG_MAX];
  int nDrops = schedule_out_now(drops, AG_MAX), n = 0, i, k;
  static Coming c;
  for (i = 0; i < schedule_n(); i++) {
    const AgItem *it = schedule_list(i);
    const AgDrop *d = NULL;
    if (!it || !it->imdb[0]) continue;
    for (k = 0; k < nDrops; k++) if (!strcmp(drops[k].it->imdb, it->imdb)) d = &drops[k];
    memset(&c, 0, sizeof c);
    c.it = *it;
    // WHAT CAME OUT TODAY stays until the day is over, or until it was watched: then it is
    // on the other side. The record may already speak of the episode after it.
    if (d && d->when == it->dataNext) {
      coming_day(it, c.day, c.hour);
      if (d->state == AG_DROP_SEEN) continue;
      // Without its hour nobody can say whether it is out.
      c.out = it->premiere > 0 && schedule_days(c.day) == 0;
      c.plays = c.out && d->state == AG_DROP_DUE && d->season > 0;
    } else {
      if (d && d->state != AG_DROP_SEEN && d->season > 0 && d->last > 0) {
        Coming t = c;
        char hour[8] = "";
        snprintf(t.day, sizeof t.day, "%.10s", d->when);
        if (it->lastAt > 0) {
          time_t at = (time_t)it->lastAt;
          struct tm lt;
          if (localtime_r(&at, &lt)) { strftime(t.day, sizeof t.day, "%Y-%m-%d", &lt); strftime(hour, sizeof hour, "%H:%M", &lt); }
        }
        if (schedule_days(t.day) == 0) {
          snprintf(t.hour, sizeof t.hour, "%s", hour);
          t.it.season = d->season; t.it.episode2 = d->first; t.epB = d->last > d->first ? d->last : 0;
          // What the record says of an episode is said of the next one.
          t.it.nameEp[0] = t.it.kindEp[0] = t.it.synopsis[0] = 0; t.it.duration = 0;
          t.out = 1; t.plays = d->state == AG_DROP_DUE;
          n = put(out, n, max, &t);
        }
      }
      if (!it->dataNext[0]) continue;
      coming_day(it, c.day, c.hour);
    }
    if (schedule_days(c.day) == AG_NO_DATA || schedule_days(c.day) < 0) continue;
    n = put(out, n, max, &c);
  }
  return n;
}

static void keyOf(const Coming *c, char *dst, size_t size) {
  snprintf(dst, size, "%d:%s:%d:%d:%s", c->past, c->it.imdb, c->it.season, c->past ? 0 : c->it.episode2, c->past ? c->day : "");
}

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

void coming_set(const Coming *v, int n, int past) {
  static Strip old[COMING_MAX];
  int nOld = nAll, i, k, same;
  char toldKey[48] = "";
  if (n > COMING_MAX) n = COMING_MAX;
  if (told >= 0 && told < nAll) snprintf(toldKey, sizeof toldKey, "%s", strips[told].key);
  memcpy(old, strips, sizeof old);
  memcpy(list, v, sizeof *v * (size_t)n);
  same = n == nOld && past == nPast;
  nAll = n; nPast = past; told = -1; artAt = 0;
  for (i = 0; i < n; i++) {
    char key[48];
    keyOf(&list[i], key, sizeof key);
    for (k = 0; k < nOld && strcmp(old[k].key, key); k++) {}
    if (k < nOld) strips[i] = old[k];
    else { memset(&strips[i], 0, sizeof strips[i]); memcpy(strips[i].key, key, sizeof key); }
    if (k != i) same = 0;
    if (toldKey[0] && !strcmp(key, toldKey)) told = i;
  }
  if (!same) fresh = 1;
}

// ---------------------------------------------------------------------------
// Where everything is going
static void goals(int focus, float *openTo, float *narrow, float *wide, float *scrollTo) {
  int n = nAll - nPast, on = focus - nPast;
  coming_widths(n, nPast > 0, narrow, wide);
  *openTo = NV_SCREEN_W - (float)n * *narrow;
  if (*openTo < OPEN_MIN) *openTo = OPEN_MIN;
  *scrollTo = 0;
  if (on > 1 && n > fitting(nPast > 0)) {       // the one before it stays in view
    // At the end as few as that takes have left, whole: the last one fills what is over.
    int gone = (int)ceilf(((float)(n - 1) * *narrow + *wide - NV_SCREEN_W) / *narrow);
    *scrollTo = (nPast ? COMING_SLIM : 0.0f) + (float)(on - 1 < gone ? on - 1 : gone) * *narrow;
  }
}
static float pastScrollTo(int focus, float w) {
  int shown = (int)((w - 96.0f + 24.0f) / PO_STEP), c = focus < nPast ? focus : nPast - 1, to;
  if (shown < 1) shown = 1;
  // The latest are at the right end, and two before the focus stay in view.
  to = c - 2;
  if (to > nPast - shown) to = nPast - shown;
  return to > 0 ? (float)to * PO_STEP : 0;
}

void coming_update(float dt, Uint32 now, int focus, int on) {
  float narrow, wide, openTo, to, nx;
  int i, near, back;
  if (!nAll) { was = on; return; }
  if (focus >= nAll) focus = nAll - 1;
  if (focus < 0) focus = 0;
  if (!on) { was = 0; return; }
  back = focus < nPast;
  near = back ? focus : nPast - 1;
  goals(focus, &openTo, &narrow, &wide, &to);
  nx = back ? settings_content_x() : (nPast ? COMING_SLIM : 0.0f) + (float)(focus - nPast) * narrow - to + SIDE;
  if (!was || fresh) {                          // everything in its place; only the words come in
    for (i = 0; i < nAll; i++) { strips[i].f = i == focus; strips[i].v = 0; if (!was) strips[i].say = 0; }
    open_ = back; openV = 0; if (!was) openSay = 0;
    scroll = to; scrollV = 0; nextX = nx; nextV = 0;
    pastScroll = pastScrollTo(focus, openTo); pastScrollV = 0;
  }
  was = 1; fresh = 0;
  if (!artAt || now - artAt > 700u) {           // the catalog may know a better picture by now
    artAt = now ? now : 1;
    for (i = 0; i < nAll; i++) artOf(&strips[i], &list[i].it);
  }
  for (i = 0; i < nAll; i++) {
    Strip *s = &strips[i];
    LiveColorPalette p;
    float acc[3], t = i == focus ? 1.0f : 0.0f;
    if (i < nPast) s->f = anim_spring(s->f, t, dt, NV_SPRING_FOCUS);
    else {
      s->f = anim_spring2(&s->v, s->f, t, dt, SPRING);
      if (fabsf(s->f - t) < .0004f && fabsf(s->v) < .01f) { s->f = t; s->v = 0; }
      if (i != focus) s->say = anim_ramp(s->say, 0, dt, 130.0f);
    }
    settings_accent(&acc[0], &acc[1], &acc[2]);
    if (s->art[0] && live_color_palette(s->art, &p) && p.ok) memcpy(acc, p.accent, sizeof acc);
    if (s->tint[0] + s->tint[1] + s->tint[2] <= 0) memcpy(s->tint, acc, sizeof acc);
    for (int k = 0; k < 3; k++) s->tint[k] = anim_spring(s->tint[k], acc[k], dt, 6.0f);
  }
  scroll = anim_spring2(&scrollV, scroll, to, dt, SPRING);
  nextX = anim_spring2(&nextV, nextX, nx, dt, SPRING);
  if (nPast) {
    open_ = anim_spring2(&openV, open_, back ? 1.0f : 0.0f, dt, SPRING);
    if (fabsf(open_ - (float)back) < .0004f && fabsf(openV) < .01f) { open_ = (float)back; openV = 0; }
    pastScroll = anim_spring2(&pastScrollV, pastScroll, pastScrollTo(focus, openTo), dt, NV_SPRING2_SCROLL);
    // Its words change with the card: the old ones go first.
    if (!back || told != near) openSay = anim_ramp(openSay, 0, dt, 130.0f);
    if (told != near && openSay <= 0) told = near;
    // The picture too, once the focus rests on a card and it is there.
    if (restAt != near) { restAt = near; restSince = now; }
    { const char *art = strips[near].art;
      if (strcmp(art, behind[0].art) && (!behind[0].art[0] || now - restSince > 160u) &&
          (!art[0] || tex_failed(art) || tex_get_larg_any(art, back ? NV_SCREEN_W : 960.0f))) {
        behind[1] = behind[0];
        snprintf(behind[0].art, sizeof behind[0].art, "%s", art);
        behind[0].a = behind[1].art[0] ? 0.0f : 1.0f;
      } }
    behind[0].a = anim_ramp(behind[0].a, 1, dt, 420.0f);
    if (behind[0].a >= 1) behind[1].a = 0;
    for (int k = 0; k < 3; k++) pastTint[k] = pastTint[k] > 0 ? anim_spring(pastTint[k], strips[near].tint[k], dt, 6.0f) : strips[near].tint[k];
  }
}

const char *coming_art(int focus) {
  if (focus < 0 || focus >= nAll) return "";
  return focus < nPast ? behind[0].art : strips[focus].art;
}

int coming_card(int focus, GfxRect *r, const char **art) {
  if (focus < 0 || focus >= nPast) return 0;
  *r = cardRect; *art = strips[focus].poster;
  return 1;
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
static void whyWords(const Coming *c, char *dst, size_t size) {
  const AgItem *it = &c->it;
  int d = schedule_days(c->day);
  if (c->past) {
    char when[64];
    if (d >= -1) schedule_when(c->day, when, sizeof when); else dayWords(c->day, NULL, when, sizeof when);
    snprintf(dst, size, i18n("Watched %s"), when);
    return;
  }
  if (c->out) { snprintf(dst, size, "%s", i18n(c->epB ? "New episodes are out" : "A new episode is out")); return; }
  if (it->movie) { snprintf(dst, size, "%s", i18n(it->lanc == AG_LANC_CINEMA ? "It comes to theaters" : d == 0 ? "You can watch it at home today" : "You can watch it at home")); return; }
  if (it->episode2 == 1) { snprintf(dst, size, "%s", i18n(it->season > 1 ? "It comes back" : "It starts")); return; }
  if (strcmp(it->kindEp, "standard") && schedule_milestone(it, dst, size)) return;
  snprintf(dst, size, "%s", i18n(d == 0 && (!c->hour[0] || atoi(c->hour) >= 17) ? "New episode tonight" : "New episode"));
}

static void episodeWords(const Coming *c, char *dst, size_t size) {
  dst[0] = 0;
  if (c->it.movie) snprintf(dst, size, "%s", i18n("Movie"));
  else if (c->it.season > 0 && c->it.episode2 > 0)
    yours_episodes(c->it.season, c->it.episode2, c->epB > c->it.episode2 ? c->epB : c->it.episode2, dst, size);
}

static void factWords(const Coming *c, char *dst, size_t size) {
  const AgItem *it = &c->it;
  char part[6][170];
  int n = 0, i, at = cat_index_by_imdb(it->imdb);
  const CatItem *ci = at >= 0 ? cat_item(at) : NULL;
  size_t k = 0;
  if (c->past) snprintf(part[n++], sizeof part[0], "%s", it->title_text);
  episodeWords(c, part[n], sizeof part[0]);
  if (part[n][0]) n++;
  if (c->past) ;
  else if (c->plays) snprintf(part[n++], sizeof part[0], "%s", i18n(c->epB ? "OK plays the first" : "OK plays it"));
  else if (it->movie) {
    if (ci && ci->genre_name[0]) {        // "Movie, Drama": without the kind it starts with
      const char *g = strstr(ci->genre_name, "\xc2\xb7");
      if (g) { for (g += 2; *g == ' '; g++) {} if (*g) snprintf(part[n++], sizeof part[0], "%.120s", g); }
    } else if (it->genre_name[0]) snprintf(part[n++], sizeof part[0], "%s", it->genre_name);
    // A saved film tells by itself, when it can be watched at home.
    if (it->lanc == AG_LANC_DIGITAL) snprintf(part[n++], sizeof part[0], "%s", i18n("You get an alert that day"));
  } else {
    // What you follow reminds you by itself: only the exception is worth a word.
    if (!c->out && !schedule_reminder(it->imdb)) snprintf(part[n++], sizeof part[0], "%s", i18n("Reminder off"));
    if (it->nameEp[0]) snprintf(part[n++], sizeof part[0], "%s", it->nameEp);
    if (it->duration > 0) snprintf(part[n++], sizeof part[0], "%d min", it->duration);
    if (it->net[0]) snprintf(part[n++], sizeof part[0], "%s", it->net);
  }
  dst[0] = 0;
  for (i = 0; i < n && k < size; i++) k += (size_t)snprintf(dst + k, size - k, "%s%s", i ? "  \xc2\xb7  " : "", part[i]);
}

static void drawDated(Strip *s, const Coming *c, GfxRect r, float wide) {
  float f = anim_smooth(anim_clamp(s->f, 0, 1)), small = anim_clamp(1 - s->f * 3.0f, 0, 1), cx = r.x + r.w * .5f, x = r.x + SIDE, w = wide - 2 * SIDE;
  const float *deep, *lit;
  char t[900], wait[48], when[80];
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
  coming_wait(c, wait, sizeof wait);
  gfx_crop(r.x, r.y, r.w, r.h);
  if (small > 0) {
    dayWords(c->day, NULL, when, sizeof when);
    drawLogo(s, c->it.title_text, cx, 878 + dy, r.w - 48, 92, 1, small);
    inTheMiddle(film_line(TXT_DK_SUB, when, r.w - 16), cx, 930 + dy, FILM_SOFT, small);
    inTheMiddle(fits(wait, r.w - 20, TXT_DK_TIME, TXT_TW_WORD), cx, 978 + dy, FILM_WHITE, small);
  }
  if (s->f > .3f) {
    // The words come together, once the picture is nearly as wide as it gets.
    unsigned long before = txt_refused;
    float a = anim_smooth(s->say), y = LOGO_BASE + 30.0f + dy;
    TxtLine l;
    if (s->say < 1) txt_boost(6);
    drawLogo(s, c->it.title_text, x, LOGO_BASE + dy, w < LOGO_W ? w : LOGO_W, LOGO_H, 0, a);
    whyWords(c, t, sizeof t);
    l = film_line(TXT_DK_TITLE, t, w);
    film_ink(l, x, y, lit, a);
    factWords(c, t, sizeof t);
    l = film_line(TXT_DK_LABEL, t, w);
    film_ink(l, x, y + 62, FILM_WHITE, a);
    dayWords(c->day, c->hour, when, sizeof when);
    l = film_line(TXT_DK_LABEL, when, w);
    film_ink(l, x, 908 + dy - l.h * .5f, FILM_SOFT, a);
    l = film_line(TXT_DK_NAME, wait, w);
    film_ink(l, x - 3, 972 + dy - l.h * .5f, FILM_WHITE, a);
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
// WHAT WAS WATCHED: the picture of the card in focus, and the cards.
static void drawPast(GfxRect r, float wide, int focus, int row, void (*point)(int, int)) {
  float f = anim_smooth(anim_clamp(open_, 0, 1)), small = anim_clamp(1 - open_ * 3.0f, 0, 1), x = settings_content_x(), w = wide - x - 24.0f;
  const float *deep, *lit;
  int i;
  film_light_lend(pastTint);
  deep = film_light(FILM_DEEP); lit = film_light(FILM_LIT);
  gfx_color(r, 0, deep[0] * .5f, deep[1] * .5f, deep[2] * .5f, 1);
  for (i = 1; i >= 0; i--) {
    GLuint t = behind[i].art[0] && (i ? behind[0].a < 1 : 1) ? tex_get_larg_any(behind[i].art, open_ > .92f ? NV_SCREEN_W : 960.0f) : 0;
    if (!t) continue;
    gfx_tex_aspect_current = tex_aspect(behind[i].art);
    gfx_rect(r, t, GFX_PICTURE, 1, 0, 0, 0, deep[0] * .5f, deep[1] * .5f, deep[2] * .5f, i ? 1 : anim_smooth(behind[0].a));
    gfx_tex_aspect_current = 0;
  }
  if (f < 1) gfx_color(r, 0, 0, 0, 0, .56f * (1 - f));
  gfx_crop(r.x, r.y, r.w, r.h);
  // Under the cards it is darker than under words alone.
  if (f > 0) gfx_rect((GfxRect){ r.x, 420 + dy, r.w, NV_SCREEN_H - 420 }, 0, GFX_VEIL_LOW, 0, 0, 0, 0, deep[0] * .3f, deep[1] * .3f, deep[2] * .3f, .9f * f);
  if (small > 0) {
    inTheMiddle(film_line(TXT_DK_SUB, "\xe2\x86\x90", 0), r.x + r.w * .5f, 930 + dy, FILM_SOFT, small);
    inTheMiddle(fits(i18n("Watched"), r.w - 20, TXT_DK_TITLE, TXT_DK_LABEL), r.x + r.w * .5f, 978 + dy, FILM_WHITE, small);
  }
  if (open_ > .3f) {
    unsigned long before = txt_refused;
    float in = anim_smooth(anim_clamp((open_ - .55f) / .4f, 0, 1));
    char t[400];
    if (openSay < 1) txt_boost(6);
    if (told >= 0 && told < nPast) {
      const Coming *c = &list[told];
      float a = anim_smooth(openSay);
      TxtLine l;
      drawLogo(&strips[told], c->it.title_text, x, PO_LOGO + dy, 480, 170, 0, a);
      whyWords(c, t, sizeof t);
      l = film_line(TXT_DK_LABEL, t, w);
      film_ink(l, x, PO_LOGO + 20 + dy, lit, a);
      factWords(c, t, sizeof t);
      l = film_line(TXT_DK_SUB, t, w);
      film_ink(l, x, PO_LOGO + 62 + dy, FILM_SOFT, a);
    }
    for (int pass = 0; pass < 2; pass++)
      for (i = 0; i < nPast; i++) {
        const Strip *s = &strips[i];
        float big = 1 + .05f * s->f, px = x + (float)i * PO_STEP - pastScroll + card_open_shift(i - focus), a = in;
        GfxRect p = { px - PO_W * (big - 1) * .5f, PO_TOP + dy - PO_H * (big - 1) * .5f, PO_W * big, PO_H * big };
        TxtLine l;
        if ((s->f > .01f) != pass) continue;
        if (px + PO_W < -20 || px > r.x + r.w) continue;
        if (px < x - 30.0f) a *= anim_clamp((px + PO_W - 20.0f) / PO_W, 0, 1);   // it leaves on the left
        drawPoster(s->poster, p, list[i].it.title_text, s->f, a);
        episodeWords(&list[i], t, sizeof t);
        l = film_line(TXT_DK_SUB, t, PO_W + 16);
        film_ink(l, px, PO_TOP + PO_H + 12 + dy, FILM_WHITE, a * (.62f + .38f * s->f));
        if (i == focus) cardRect = p;
        if (pointer_active() && open_ > .9f) pointer_target(p.x, p.y, p.w, p.h, point, NULL, row, i);
      }
    if (openSay <= 0 && txt_refused != before) openSay = -.001f;
  }
  gfx_no_crop();
  film_light_back();
}

static float sayMore(float say, float dt) {
  int waits = say < 0;            // set by the last drawing: some words were refused
  if (app_snap_held()) return waits ? 0 : 1;
  return waits ? 0 : anim_ramp(say, 1, dt, 260.0f);
}

void coming_draw(Uint32 now, int focus, const char *next, const char *kind, int row, void (*point)(int, int), float down) {
  static Uint32 last;
  float narrow, wide, openTo, to, x = -scroll, dt = now - last < 100u ? (float)(now - last) / 1000.0f : 0;
  int i;
  last = now;
  if (!nAll || focus < 0 || focus >= nAll) return;
  dy = roundf(down);
  goals(focus, &openTo, &narrow, &wide, &to);
  if (nPast) {
    float w = COMING_SLIM + (openTo - COMING_SLIM) * open_;
    GfxRect r = { roundf(x), dy, 0, NV_SCREEN_H };
    r.w = roundf(x + w) - r.x;
    x += w;
    if (r.x + r.w > 0) {
      if (focus < nPast && open_ > .62f && told == focus) openSay = sayMore(openSay, dt);
      if (pointer_active()) pointer_target(r.x, r.y, r.w, r.h, point, NULL, row, focus < nPast ? focus : nPast - 1);
      drawPast(r, openTo, focus, row, point);
      if (focus < nPast) eyes_watch(cardRect.x + cardRect.w * .5f, cardRect.y + cardRect.h * .5f);
    }
  }
  for (i = nPast; i < nAll; i++) {
    Strip *s = &strips[i];
    float w = narrow + (wide - narrow) * s->f, end = x + w;
    GfxRect r = { roundf(x), dy, 0, NV_SCREEN_H };
    if (i == nAll - 1 && end < NV_SCREEN_W) end = NV_SCREEN_W;
    r.w = roundf(end) - r.x;
    x += w;
    if (r.x >= NV_SCREEN_W || r.x + r.w <= 0) continue;
    if (i == focus && s->f > .62f) s->say = sayMore(s->say, dt);
    if (pointer_active()) pointer_target(r.x, r.y, r.w, r.h, point, NULL, row, i);
    drawDated(s, &list[i], r, wide);
    if (i == focus) eyes_watch(r.x + r.w * .5f, 560);
  }
  // Behind the top bar.
  gfx_rect((GfxRect){ 0, dy, NV_SCREEN_W, 250 }, 0, GFX_VEIL_TOP, 0, 0, 0, 0, 0, 0, 0, .78f);
  // The name of the row below is where every row has it, and moves along with the wide one.
  if (next && next[0]) {
    TxtLine l = txt_line_cut(TXT_COND_ROW_TITLE, next, 245, 246, 249, 255, 900.0f);
    txt_draw_alpha(l, nextX, NEXT_Y + dy, .6f);
    if (kind && kind[0]) txt_draw_alpha(txt_line(TXT_COND_ROW_TITLE, kind, 139, 142, 150, 255), nextX + (float)l.w + 14.0f, NEXT_Y + dy, .6f);
  }
}
