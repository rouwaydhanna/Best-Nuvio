#include "live_tv_int.h"
#include "anim.h"
#include "film_light.h"
#include "gl_compat.h"
#include "lang.h"
#include "layout.h"
#include "settings.h"
#include "text.h"
#include "video.h"
#ifdef NV_MAC_VIDEO
#include "video_mac.h"
#endif
#include <math.h>
#include <stdio.h>
#include <string.h>

static const float DARK[3] = { .047f, .047f, .063f };
static GfxRect SCREEN = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };

float lv_group_y(int i) { return i < 0 ? 0 : 76 + (float)i * LV_GRP_H + (i > 1 ? 52 : 0) + (i >= lv_first_list() ? 52 : 0); }
GfxRect lv_cell(void) {
  if (L.mode == LV_ROW) return (GfxRect){ LV_X + L.rowF * LV_STEP - L.rowX, LV_ROW_Y, LV_CARD_W, LV_CARD_H };
  if (L.mode == LV_LIST) return (GfxRect){ LV_LIST_X + 6, LV_LIST_TOP + L.lsF * LV_LINE - L.lsY, 812, 90 };
  if (L.mode == LV_GUIDE) return (GfxRect){ LV_HOUR_X + L.fx - L.gdX, LV_GUIDE_Y + L.fy - L.gdY, L.fw, 90 };
  return SCREEN;
}

// --- pieces -----------------------------------------------------------------------------
static float clamp01(float v) { return anim_clamp(v, 0, 1); }
static void put(TxtLine l, float x, float y, float scale, const float rgb[3], float a) {
  if (!l.tex || a <= .003f) return;
  gfx_tex_aspect_current = 0;
  gfx_rect((GfxRect){ x, y, (float)l.w * scale, (float)l.h * scale }, l.tex, GFX_BRAND, 0, 0, 0, 0, rgb[0], rgb[1], rgb[2], a);
}
// `mid`: the middle of the line.
static float word(TxtStyle st, const char *s, float x, float mid, float maxW, const float rgb[3], float a) {
  TxtLine l = film_line(st, s, maxW);
  film_ink(l, x, mid - (float)l.h * .5f, rgb, a);
  return (float)l.w;
}
static void wordRight(TxtStyle st, const char *s, float right, float mid, const float rgb[3], float a) {
  TxtLine l = film_line(st, s, 0);
  film_ink(l, right - (float)l.w, mid - (float)l.h * .5f, rgb, a);
}
static void fill(GfxRect r, float round_, const float *c, float dark, float a) {   // the color, this much of it over the dark
  gfx_color(r, round_ / r.h, anim_mix(DARK[0], c[0], dark), anim_mix(DARK[1], c[1], dark), anim_mix(DARK[2], c[2], dark), a);
}
static void bar(float x, float y, float w, float k, const float *rgb, float a) {
  k = clamp01(k);
  gfx_color((GfxRect){ x, y, w, 6 }, .5f, rgb[0], rgb[1], rgb[2], .26f * a);
  if (k > 0) gfx_color((GfxRect){ x, y, w * k < 6 ? 6 : w * k, 6 }, .5f, rgb[0], rgb[1], rgb[2], .9f * a);
}
// A shade with its own ramp: smooth between a few stops, kept as a texture of 256 by 1 (or 1 by 256).
enum { SH_ROW, SH_LIST, SH_LIST_LOW, SH_GUIDE, SH_BANNER, SH_N };
static void shade(int which, GfxRect r, const float *rgb, float a) {
  static const struct { int across; float at[4], v[4]; } S[SH_N] = {
    [SH_ROW]      = { 0, { 0, .0375f, .45f, 1 }, { 1, 1, .86f, 0 } },          // from the bottom
    [SH_LIST]     = { 1, { 0, .465f, .744f, 1 }, { .97f, .96f, .94f, 0 } },     // from the left
    [SH_LIST_LOW] = { 0, { 0, .135f, .62f, 1 }, { .92f, .88f, .70f, 0 } },
    [SH_GUIDE]    = { 0, { 0, .40f, .66f, 1 }, { .95f, .92f, .86f, .62f } },
    [SH_BANNER]   = { 0, { 0, .10f, .50f, 1 }, { .92f, .90f, .58f, 0 } },
  };
  static GLuint tex[SH_N];
  if (a <= .003f) return;
  if (!tex[which]) {
    unsigned char px[256][4];
    for (int i = 0; i < 256; i++) {
      float t = ((float)i + .5f) / 256.0f, v = S[which].v[3];
      if (!S[which].across) t = 1 - t;      // the first row is the top one
      for (int k = 0; k < 3; k++) if (t >= S[which].at[k] && t < S[which].at[k + 1])
        v = anim_mix(S[which].v[k], S[which].v[k + 1], anim_smooth((t - S[which].at[k]) / (S[which].at[k + 1] - S[which].at[k])));
      px[i][0] = px[i][1] = px[i][2] = 255; px[i][3] = (unsigned char)(v * 255 + .5f);
    }
    glGenTextures(1, &tex[which]);
    gfx_tex_forget(tex[which]);
    glBindTexture(GL_TEXTURE_2D, tex[which]);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, S[which].across ? 256 : 1, S[which].across ? 1 : 256, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
  }
  gfx_tex_aspect_current = 0;
  gfx_rect(r, tex[which], GFX_BRAND, 0, 0, 0, 0, rgb[0], rgb[1], rgb[2], a);
}
static float played(const LiveProg *p, time_t t) { return p && p->stop > p->start ? (float)((long long)t - (long long)p->start) / (float)(p->stop - p->start) : 0; }
static int minLeft(const LiveProg *p, time_t t) { int m = (int)(((long long)p->stop - (long long)t + 59) / 60); return m < 1 ? 1 : m; }
static const char *title(int c, const LiveProg *p) { return p ? live_prog_title(p) : lv_name(c); }

// --- the picture and the cards ------------------------------------------------------------
static void picture(GfxRect r, float radius, float a) {
#ifdef NV_MAC_VIDEO
  (void)r; (void)radius;
  mac_video_draw_alpha(a);
#else
  gfx_hole_fade(r, radius, a);
#endif
}
static void card(int c, GfxRect r, float round_, float a) {
  const float *k = lv_color(c);
  float s = r.w / NV_SCREEN_W, up = L.kRow, cx = r.x + r.w * .5f, top, big;
  TxtLine l;
  char t[16];
  if (a <= .003f || r.w < 2) return;
  gfx_color(r, round_ / r.h, k[0] * .22f, k[1] * .22f, k[2] * .22f, a);
  gfx_rect(r, 0, GFX_LIGHT, 1.05f, .5f, .40f, round_ / r.h, k[0], k[1], k[2], a);
  l = film_line(TXT_DK_HUGE, lv_name(c), 0);
  big = l.w > 0 ? fminf(1, 1640.0f / (float)l.w) : 1;
  big *= anim_mix(1, .62f, up);
  top = anim_mix(500, 262, up);             // the middle of the name
  put(l, cx - (float)l.w * big * s * .5f, r.y + (top - (float)l.h * big * .5f) * s, big * s, FILM_WHITE, a);
  if (lv_numbers() && c >= 0) {
    snprintf(t, sizeof t, "%d", c + 1);
    l = film_line(TXT_DK_TITLE, t, 0);
    put(l, cx - (float)l.w * s * .5f, r.y + (top - anim_mix(124, 86, up) - (float)l.h * .5f) * s, s, FILM_WHITE, .8f * a);
  }
  if (c == L.tune.chan && (L.tune.state == TN_DEAD || L.tune.state == TN_WAITS)) {
    const char *say = i18n(L.tune.state == TN_WAITS ? "OK starts it" : L.tune.shut == 1 ? "This channel turned us away. If it is closed to other countries, NordVPN in Settings can help." :
                           L.tune.shut ? "This channel turned us away, also through NordVPN. OK tries again." : "This channel isn't answering. Up and Down go on, OK tries again.");
    l = film_line(TXT_DK_LABEL, say, 0);
    put(l, cx - (float)l.w * s * .5f, r.y + (top + anim_mix(132, 92, up) - (float)l.h * .5f) * s, s, FILM_WHITE, .9f * a);
  } else if (c == L.tune.chan && lv_slow() > 0) {
    l = film_line(TXT_DK_LABEL, i18n("Still opening. Some channels need a moment."), 0);
    put(l, cx - (float)l.w * s * .5f, r.y + (top + anim_mix(132, 92, up) - (float)l.h * .5f) * s, s, FILM_WHITE, .8f * a * lv_slow());
  }
}
static void cards(void) {
  float at = L.strip;
  int lo = (int)floorf(at), hi = lo + 1;
  // The picture or black, by clearing: it costs the TV nothing, and a full screen of drawing does.
  int seen = L.seen > 0 && (fabsf(at - (float)L.vidAt) < 1 || (L.growing && L.vidAt == L.stripTo - 1));
  gfx_no_crop();
  glClearColor(0, 0, 0, seen ? 0.0f : 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
#ifdef NV_MAC_VIDEO
  if (seen) mac_video_draw_alpha(1);
#endif
  if (L.growing) {                          // over the picture, or over the card before
    float k = 1 - powf(1 - L.grow, 3);
    GfxRect b = L.growBox, r = { b.x * (1 - k), b.y * (1 - k), anim_mix(b.w, NV_SCREEN_W, k), anim_mix(b.h, NV_SCREEN_H, k) };
    if (L.vidAt != L.stripTo - 1 || L.seen < 1) card(L.slot[(L.stripTo - 1) & 7], SCREEN, 0, L.vidAt == L.stripTo - 1 ? 1 - L.seen : 1);
    card(L.slot[L.stripTo & 7], r, 22 * (1 - k), L.growing == 2 ? L.grow : clamp01(L.grow * 8));
    return;
  }
  for (int i = lo; i <= hi; i++) {
    float y = -((float)i - at) * NV_SCREEN_H, a = i == L.vidAt ? 1 - anim_smooth(L.seen) : 1;
    if (y <= -NV_SCREEN_H || y >= NV_SCREEN_H || a <= 0) continue;
    card(L.slot[i & 7], (GfxRect){ 0, y, NV_SCREEN_W, NV_SCREEN_H }, 0, a);
  }
}

// --- the words about what the cursor is on ------------------------------------------------
static struct { int chan, mode, moving; unsigned start, next, serial; char text[700]; } W;
static float wordsK, progK;                 // progK: the first programs of all come in softly
static void wordsStep(void) {
  static Uint32 last;
  float dt = last && L.now_ - last < 200u ? (float)(L.now_ - last) / 1000.0f : .016f;
  int c = lv_focus();
  const LiveProg *p = c < 0 ? NULL : L.mode == LV_GUIDE ? lv_guide_prog(c) : lv_prog(c, time(NULL));
  const LiveProg *n = c < 0 ? NULL : lv_prog_after(c, p ? (time_t)p->stop - 1 : time(NULL));
  unsigned next = n ? n->start : 0;
  int same = W.chan == c && W.mode == L.mode && W.start == (p ? p->start : 0) && W.next == next && W.moving == L.mv.on && L.l;
  if (same && W.serial != L.guideSerial) {  // the guide was read again: nothing moves if it says the same
    char now_[sizeof W.text] = "";
    if (p) live_prog_text(p, now_, sizeof now_);
    if (strcmp(now_, W.text)) same = 0; else W.serial = L.guideSerial;
  }
  progK = live_guide_channels() ? anim_ramp(progK, 1, dt, 300.0f) : 0;
  last = L.now_;
  if (!same && wordsK <= 0) {
    W.chan = c; W.mode = L.mode; W.start = p ? p->start : 0; W.next = next; W.moving = L.mv.on; W.serial = L.guideSerial;
    W.text[0] = 0;
    if (p) live_prog_text(p, W.text, sizeof W.text);
    same = 1;
  }
  wordsK = anim_ramp(wordsK, same ? 1.0f : 0.0f, dt, same ? 200.0f : 110.0f);
}
static void words(float x, float y, float w, int anchorLow, TxtStyle big, float bigH, int bigLines, int lines, float a) {
  int c = W.chan;
  time_t t = time(NULL);
  const LiveProg *p = c < 0 ? NULL : W.start ? lv_prog(c, (time_t)W.start) : NULL, *n;
  const float *lit = film_light(FILM_LIT);
  char s[260], h1[8], h2[8];
  float textH, titleH, all;
  a *= wordsK;
  if (c < 0 || a <= .003f) return;
  if (W.moving) {
    snprintf(s, sizeof s, i18n("Move %s"), lv_name(c));
    word(TXT_TITLE1, s, x, y - 90, w, FILM_WHITE, a);
    word(TXT_DK_LABEL, i18n("Left and Right move it. OK puts it down."), x, y - 24, 0, FILM_SOFT, a);
    return;
  }
  titleH = bigLines > 1 ? txt_block(big, title(c, p), 255, 255, 255, -1, 0, w, bigH, 0, bigLines) : bigH;
  textH = W.text[0] && lines ? txt_block(TXT_DK_SUB, W.text, 222, 221, 226, -1, 0, w < 980 ? w : 980, 40, 0, lines) + 10 : 0;
  n = lv_prog_after(c, p ? (time_t)p->stop - 1 : t);
  if (W.mode == LV_GUIDE || !W.next || (n && n->start != W.next)) n = NULL;   // what just came waits for its turn to come in
  all = titleH + (p ? 48 : 0) + textH + (n ? 46 : 0);
  if (anchorLow) y -= all;
  if (bigLines > 1) txt_block(big, title(c, p), 255, 255, 255, x, y, w, bigH, a, bigLines);
  else word(big, title(c, p), x, y + bigH * .5f, w, FILM_WHITE, a);
  y += titleH;
  if (p) {
    int later = (time_t)p->start > t;
    float tw, ey = y + 27;
    struct tm a1, b1; time_t st = p->start;
    lv_clock(p->start, h1); lv_clock(p->stop, h2);
    localtime_r(&t, &a1); localtime_r(&st, &b1);
    snprintf(s, sizeof s, i18n("%s to %s"), h1, h2);
    if (later && a1.tm_yday != b1.tm_yday) { char u[200]; snprintf(u, sizeof u, "%s  \xc2\xb7  %s", i18n("Tomorrow"), s); snprintf(s, sizeof s, "%s", u); }
    tw = word(TXT_DK_LABEL, s, x, ey, 0, FILM_SOFT, a);
    if (!later) snprintf(s, sizeof s, i18n("%d min left"), minLeft(p, t));
    else snprintf(s, sizeof s, "%s", i18n(lv_reminded(c, p->start) ? "You will be told" : "OK reminds you"));
    if (x + tw + 28 + 260 > x + w) { word(TXT_DK_LABEL, s, x, ey + 40, 0, lit, a); y += 40; }
    else word(TXT_DK_LABEL, s, x + tw + 28, ey, 0, lit, a);
    y += 48;
  }
  if (textH > 0) { txt_block(TXT_DK_SUB, W.text, 222, 221, 226, x, y + 8, w < 980 ? w : 980, 40, a, lines); y += textH; }
  if (W.mode == LV_LIST) word(TXT_DK_SUB, lv_name(c), x, y + 27, w, FILM_SOFT, a * (p ? 1 : 0));
  else if (n) {
    lv_clock(n->start, h1);
    snprintf(s, sizeof s, "%s %s  \xc2\xb7  %s", i18n("Next"), h1, live_prog_title(n));
    word(TXT_DK_SUB, s, x, y + 27, w, FILM_SOFT, a);
  }
}

// --- the groups over the row, and the row ---------------------------------------------------
static void names(float y, float a) {
  static float off, offV, px, pxV, pw, pwV;
  static Uint32 last;
  float dt = last && L.now_ - last < 200u ? (float)(L.now_ - last) / 1000.0f : 1.0f, x = LV_X, xs[40], ws[40], goal = 0, f = L.namesK;
  int v[40], n = lv_line(v, 40), cur = 0;
  last = L.now_;
  for (int i = 0; i < n; i++) {
    TxtLine l = film_line(TXT_DK_LABEL, i18n(L.g[v[i]].name), 420);
    xs[i] = x; ws[i] = (float)l.w + 52; x += ws[i] + 8;
    if (v[i] == L.gi) cur = i;
  }
  if (!n) return;
  if (x > NV_SCREEN_W - 60) goal = anim_clamp(xs[cur] + ws[cur] * .5f - NV_SCREEN_W * .5f, 0, x - NV_SCREEN_W + 60);
  if (dt >= 1) { off = goal; px = xs[cur]; pw = ws[cur]; offV = pxV = pwV = 0; }
  else { off = anim_spring2(&offV, off, goal, dt, NV_SPRING2_SCROLL); px = anim_spring2(&pxV, px, xs[cur], dt, 22); pw = anim_spring2(&pwV, pw, ws[cur], dt, 22); }
  { GfxRect r = { px - off, y, pw, 56 };
    gfx_color(r, .5f, 1, 1, 1, anim_mix(.17f, .96f, f) * a); }
  for (int i = 0; i < n; i++) {
    float over = clamp01(1 - fabsf(xs[i] + ws[i] * .5f - px - pw * .5f) / ws[i]), c[3];
    film_between(c, over > .5f ? FILM_WHITE : FILM_SOFT, FILM_INK, over * f);
    word(TXT_DK_LABEL, i18n(L.g[v[i]].name), xs[i] - off + 26, y + 28, 420, c, a);
  }
}
static const char *emptyWords(int g) {
  switch (L.g[g].kind) {
    case GK_FAV: return "Hold OK on a channel and choose Favorite. It comes here.";
    case GK_REC: return "The channels you watch come here.";
    case GK_NOW: return live_guide_busy() ? "The program guide is on its way." : "Nothing like that right now.";
    default: return "No channels here.";
  }
}
// What was there fades out where it stood while the next group comes in: drawn once more
// with the group and the places of the last frame it had.
typedef struct { int gi, lg, mine; unsigned serial; float rowX, rowF, lsY, lsF, gdY, gdX, fx, fy, fw; } Past;
typedef struct { Past last, old; float k; Uint32 at; } Goes;
static int ghost;
static Past pastNow(void) { return (Past){ L.gi, L.lg, 1, L.serial, L.rowX, L.rowF, L.lsY, L.lsF, L.gdY, L.gdX, L.fx, L.fy, L.fw }; }
static void pastSet(Past p) {
  L.gi = p.gi; L.lg = p.lg; L.rowX = p.rowX; L.rowF = p.rowF; L.lsY = p.lsY; L.lsF = p.lsF;
  L.gdY = p.gdY; L.gdX = p.gdX; L.fx = p.fx; L.fy = p.fy; L.fw = p.fw;
}
// 1 = drawn: its page is being left, and it goes the way it was.
static int leaves(Goes *g, int which, int active, void (*draw)(float), float a) {
  Past is = pastNow();
  if (!active) {
    float in[3] = { L.rowIn, L.lsIn, L.gdIn };
    if (!g->last.mine || g->last.serial != L.serial || g->last.gi >= L.nG || g->last.lg >= L.nG) return 0;
    L.rowIn = L.lsIn = L.gdIn = 1;
    pastSet(g->last); draw(a); pastSet(is);
    L.rowIn = in[0]; L.lsIn = in[1]; L.gdIn = in[2];
    return 1;
  }
  Uint32 dt = L.now_ - g->at;
  int seen = g->last.mine && dt < 200 && g->last.serial == L.serial;      // it was on the screen a moment ago
  g->at = L.now_;
  if (seen && (which ? g->last.lg != is.lg : g->last.gi != is.gi)) { g->old = g->last; g->k = 1; }
  else if (g->k > 0) g->k = anim_ramp(g->k, 0, (float)dt / 1000.0f, 150.0f);
  if (!seen || g->old.gi >= L.nG || g->old.lg >= L.nG) g->k = 0;
  g->last = is;
  if (g->k <= 0) return 0;
  { float rowIn = L.rowIn, lsIn = L.lsIn, gdIn = L.gdIn;
    L.rowIn = L.lsIn = L.gdIn = 1; ghost = 1;
    pastSet(g->old); draw(a * anim_smooth(g->k)); pastSet(is);
    L.rowIn = rowIn; L.lsIn = lsIn; L.gdIn = gdIn; ghost = 0; }
  return 0;
}
static void row(float a) {
  int n;
  const int *v = lv_members(L.gi, &n);
  time_t t = time(NULL);
  float in = a * anim_smooth(L.rowIn), f = (1 - L.namesK);
  if (!n) { word(TXT_DK_LABEL, i18n(emptyWords(L.gi)), LV_X, LV_ROW_Y + 60, 0, FILM_SOFT, in); return; }
  for (int i = (int)(L.rowX / LV_STEP) - 1; i < n; i++) {
    float x = LV_X + (float)i * LV_STEP - L.rowX, y = LV_ROW_Y, k, ca = in, tx, room;
    int c, on, now_;
    const LiveProg *p;
    const float *col;
    char s[16];
    GfxRect r;
    if (i < 0) continue;
    if (x > NV_SCREEN_W) break;
    if (x < LV_X - 2) ca *= clamp01(1 - (LV_X - x) / (LV_STEP * .7f));
    if (ca <= 0) continue;
    c = v[i]; p = lv_prog(c, t); col = lv_color(c); on = c == L.now; now_ = lv_is_now(L.gi) && p;
    k = clamp01(1 - fabsf((float)i - L.rowF)) * f;
    if (L.mv.chan == c) y -= 22 * L.upK;
    r = (GfxRect){ x, y, LV_CARD_W, LV_CARD_H };
    fill(r, 22, col, anim_mix(.46f, .84f, k), ca * .96f);
    if (k > .01f) gfx_ring_outside(r, 22 / r.h, 0, 5, 1, 1, 1, k * ca);
    room = LV_CARD_W - 44;
    if (on) gfx_icon((GfxRect){ x + LV_CARD_W - 52, y + 25, 30, 30 }, "plr_play_fill", 1, 1, 1, ca);
    else if (lv_numbers()) { snprintf(s, sizeof s, "%d", c + 1); wordRight(TXT_DK_SUB, s, x + LV_CARD_W - 20, y + 40, FILM_WHITE, .66f * ca); room -= (float)film_line(TXT_DK_SUB, s, 0).w + 4; }
    if (on) room -= 44;
    tx = x + 22;
    word(TXT_DK_TIME, now_ ? live_prog_title(p) : lv_name(c), tx, y + 40, room, FILM_WHITE, ca);
    if (now_ || p) word(TXT_DK_SUB, now_ ? lv_name(c) : live_prog_title(p), tx, y + 101, LV_CARD_W - 42, FILM_WHITE, .86f * ca * progK);
    if (p) bar(tx, y + LV_CARD_H - 26, LV_CARD_W - 44, played(p, t), FILM_WHITE, ca * progK);
  }
}

// --- the long list --------------------------------------------------------------------------
static void lines(float a);
static void list(float a) {
  const float *deep = film_light(FILM_DEEP), *lit = film_light(FILM_LIT);
  int n;
  float lz = L.zoneK, fg = clamp01(1 - fabsf(lz - 1)), fk = clamp01(lz - 1), dx = -40 * (1 - anim_smooth(L.kList));
  char s[120];
  { float c[3] = { deep[0] * .6f + .008f, deep[1] * .6f + .008f, deep[2] * .6f + .012f };
    shade(SH_LIST, (GfxRect){ 0, 0, 1651, NV_SCREEN_H }, c, a);
    shade(SH_LIST_LOW, (GfxRect){ 1200, 280, 720, 800 }, (float[3]){ 0, 0, 0 }, a * .9f); }
  lv_shown(&n);
  // Its name, and how many.
  { const char *name = L.searching ? (L.q[0] ? L.q : i18n("Search")) : i18n(L.g[L.lg].name);
    float w = word(TXT_TITLE3, name, 520 + dx, 73, 560, FILM_WHITE, a);
    if (L.searching && !L.q[0]) snprintf(s, sizeof s, "%s", i18n("The name of a channel, or what is on"));
    else snprintf(s, sizeof s, i18n(L.searching ? "%d found" : n == 1 ? "%d channel" : "%d channels"), n);
    word(TXT_DK_SUB, s, 520 + dx + w + 22, 79, 0, FILM_SOFT, a); }
  // Groups.
  if (L.keysK < 1) {
    float all = a * (1 - anim_smooth(L.keysK)), ga = all, top = 150 - L.gsY;
    gfx_crop(40, 100, 450, 980);
    if (L.lgf >= 0 || L.lz != LZ_GROUPS) gfx_color((GfxRect){ 60 + dx, top + L.gsF, 414, 62 }, .5f, 1, 1, 1, anim_mix(.17f, .96f, fg) * ga);
    else gfx_color((GfxRect){ 60 + dx, top + L.gsF, 414, 62 }, .5f, 1, 1, 1, .96f * fg * ga);
    for (int i = -1; i < L.nG; i++) {
      float y = top + lv_group_y(i), over = clamp01(1 - fabsf(lv_group_y(i) - L.gsF) / LV_GRP_H), c[3];
      int m;
      if (i == 2 || i == lv_first_list()) ga = all * clamp01((y - 168) / 30);   // they leave under the name softly
      if (i == 2) word(TXT_DK_SUB, i18n("On now"), 88 + dx, y - 26, 0, FILM_SOFT, .72f * ga);
      if (i == lv_first_list()) word(TXT_DK_SUB, i18n(L.l->nGroups && L.l->group[0].country >= 0 ? "Countries" : "Groups"), 88 + dx, y - 26, 0, FILM_SOFT, .72f * ga);
      ga = all * clamp01((y - 112) / 34);
      if (ga <= 0 || y > NV_SCREEN_H) continue;
      film_between(c, over > .5f ? FILM_WHITE : FILM_SOFT, FILM_INK, over * fg);
      if (i < 0) { gfx_icon((GfxRect){ 86 + dx, y + 16, 30, 30 }, "nav_search", c[0], c[1], c[2], ga); word(TXT_DK_LABEL, i18n("Search"), 130 + dx, y + 31, 0, c, ga); continue; }
      lv_members(i, &m);
      snprintf(s, sizeof s, "%d", m);
      { float nw = (float)film_line(TXT_DK_SUB, s, 0).w;
        wordRight(TXT_DK_SUB, s, 448 + dx, y + 31, c, .66f * ga);
        word(TXT_DK_LABEL, i18n(L.g[i].name), 88 + dx, y + 31, 414 - 28 - 26 - nw - 16, c, ga); }
      if (lv_pinned(i)) gfx_color((GfxRect){ 70 + dx, y + 27, 8, 8 }, .5f, over * fg > .5f ? .1f : lit[0], over * fg > .5f ? .1f : lit[1], over * fg > .5f ? .1f : lit[2], ga);
    }
    gfx_no_crop();
  }
  if (L.keysK > 0) for (int i = 0; i < 38; i++) {
    int wide = i > 35;
    float ka = a * anim_smooth(L.keysK), k = i == L.kx ? fk : 0, c[3];
    GfxRect r = { 60 + (float)(wide ? (i - 36) * 207 : i % 6 * 69), 150 + (float)(i / 6) * 76, wide ? 201 : 63, 68 };
    TxtLine l = film_line(TXT_DK_LABEL, wide ? i18n(LV_KEYS[i]) : LV_KEYS[i], 0);
    gfx_color(r, 18 / r.h, 1, 1, 1, anim_mix(.09f, .96f, k) * ka);
    film_between(c, FILM_WHITE, FILM_INK, k);
    film_ink(l, r.x + (r.w - (float)l.w) * .5f, r.y + 34 - (float)l.h * .5f, c, ka);
  }
  { static Goes g; if (L.searching || !leaves(&g, 1, L.mode == LV_LIST, lines, a)) lines(a); }
}
static void lines(float a) {               // its channels
  const float *lit = film_light(FILM_LIT);
  int n, nowGroup = !L.searching && lv_is_now(L.lg);
  const int *v = L.searching ? lv_shown(&n) : lv_members(L.lg, &n);
  time_t t = time(NULL);
  float in = a * anim_smooth(L.lsIn), fc = clamp01(1 - L.zoneK), dx = -40 * (1 - anim_smooth(L.kList));
  char s[120];
  if (!n) { if (!L.searching || lv_searched_all()) txt_block(TXT_DK_LABEL, i18n(L.searching ? "Nothing with that name" : emptyWords(L.lg)), 214, 214, 219, 632 + dx, 166, 640, 44, in, 3); return; }
  gfx_crop(LV_LIST_X + dx, 136, 830, 944);
  gfx_color((GfxRect){ LV_LIST_X + 6 + dx, LV_LIST_TOP + L.lsF * LV_LINE - L.lsY, 812, 90 }, 22 / 90.0f, 1, 1, 1, anim_mix(.0f, .96f, fc) * in);
  for (int i = (int)(L.lsY / LV_LINE) - 1; i < n; i++) {
    float y = LV_LIST_TOP + (float)i * LV_LINE - L.lsY, x = LV_LIST_X + 6 + dx, k, c1[3], c2[3];
    int c;
    const LiveProg *p;
    const float *col;
    if (i < 0) continue;
    if (y > NV_SCREEN_H) break;
    if (y < 30) continue;
    c = v[i]; p = lv_prog(c, t); col = lv_color(c);
    k = clamp01(1 - fabsf((float)i - L.lsF)) * fc;
    film_between(c1, FILM_WHITE, FILM_INK, k); film_between(c2, FILM_SOFT, (float[3]){ .23f, .23f, .25f }, k);
    if (lv_numbers()) { snprintf(s, sizeof s, "%d", c + 1); wordRight(TXT_DK_SUB, s, x + 80, y + 45, c2, .75f * in); }
    gfx_color((GfxRect){ x + 98, y + 16, 8, 58 }, 4 / 58.0f, col[0], col[1], col[2], in);
    if (nowGroup && p) {
      word(TXT_ROW_TITLE, live_prog_title(p), x + 128, y + 27, 464, c1, in);
      snprintf(s, sizeof s, i18n("%d min in"), (int)((t - (time_t)p->start) / 60));
      { char u[300]; snprintf(u, sizeof u, "%s  \xc2\xb7  %s", lv_name(c), s); word(TXT_DK_SUB, u, x + 128, y + 64, 464, c2, in); }
    } else {
      word(TXT_ROW_TITLE, lv_name(c), x + 128, y + (p ? anim_mix(45, 27, anim_smooth(progK)) : 45), 464, c1, in);
      if (p) word(TXT_DK_SUB, live_prog_title(p), x + 128, y + 64, 464, c2, in * progK);
    }
    if (c == L.now) gfx_icon((GfxRect){ x + 618, y + 30, 30, 30 }, "plr_play_fill", anim_mix(lit[0], .04f, k), anim_mix(lit[1], .04f, k), anim_mix(lit[2], .04f, k), in);
    else if (lv_favorite(c) >= 0) gfx_icon((GfxRect){ x + 618, y + 30, 30, 30 }, "aj_star", anim_mix(lit[0], .04f, k), anim_mix(lit[1], .04f, k), anim_mix(lit[2], .04f, k), in);
    if (p) bar(x + 668, y + 42, 120, played(p, t), c1, in * progK);
  }
  gfx_no_crop();
}

// --- the guide --------------------------------------------------------------------------------
static void guide(float a) {
  int n;
  const int *v = lv_members(L.gi, &n);
  time_t t = time(NULL), base = t / 1800 * 1800;
  const float *lit = film_light(FILM_LIT);
  float in = a * anim_smooth(L.gdIn), dy = 90 * (1 - anim_smooth(L.kGuide)), f = 1 - L.namesK, x0 = LV_HOUR_X, ox = LV_HOUR_X - L.gdX;
  char s[16];
  gfx_crop(x0, 400, NV_SCREEN_W - x0, 60 + dy);
  for (int i = (int)(L.gdX / 300); i < 50 && !ghost; i++) {
    float x = ox + (float)i * 300;
    if (x > NV_SCREEN_W) break;
    lv_clock(base + i * 1800, s);
    word(TXT_DK_SUB, s, x, 436 + dy, 0, FILM_SOFT, a);
  }
  gfx_no_crop();
  if (!n) { word(TXT_DK_LABEL, i18n(emptyWords(L.gi)), LV_X, LV_GUIDE_Y + 60 + dy, 0, FILM_SOFT, in); return; }
  for (int pass = 0; pass < 2; pass++) {    // the programs, then the channels' names
    if (pass) gfx_crop(LV_X, LV_GUIDE_Y + dy, 262, NV_SCREEN_H - LV_GUIDE_Y); else gfx_crop(x0, LV_GUIDE_Y + dy, NV_SCREEN_W - x0, NV_SCREEN_H - LV_GUIDE_Y);
    for (int i = (int)(L.gdY / LV_GUIDE_H); i < n; i++) {
      float y = LV_GUIDE_Y + (float)i * LV_GUIDE_H - L.gdY + dy, rowK = clamp01(1 - fabsf((float)i * LV_GUIDE_H - L.fy) / LV_GUIDE_H) * f;
      int c = v[i], m;
      const LiveProg *p;
      if (y > NV_SCREEN_H) break;
      if (pass) {
        fill((GfxRect){ LV_X, y, 262, 90 }, 16, lv_color(c), anim_mix(.42f, .88f, rowK), in * .97f);
        word(TXT_TW_WORD, lv_name(c), LV_X + 18, y + 45, c == L.now ? 190 : 226, FILM_WHITE, in);
        if (c == L.now) gfx_icon((GfxRect){ LV_X + 222, y + 33, 24, 24 }, "plr_play_fill", 1, 1, 1, in);
        continue;
      }
      m = live_progs(c, &p);
      if (!m) {
        GfxRect r = { x0, y, NV_SCREEN_W - x0 + 30, 90 };
        gfx_color(r, 16 / 90.0f, 1, 1, 1, anim_mix(.06f, .20f, rowK) * in);
        word(TXT_DK_SUB, i18n("No program guide for this one"), x0 + 20, y + 45, 0, FILM_SOFT, in);
        continue;
      }
      for (int j = 0; j < m; j++) {
        float x = ox + (float)((long long)p[j].start - (long long)base) / 60.0f * LV_MIN, w = (float)(p[j].stop - p[j].start) / 60.0f * LV_MIN - 6, inset, k, c1[3], c2[3], room;
        int live = (time_t)p[j].start <= t && (time_t)p[j].stop > t;
        if ((time_t)p[j].stop <= base || x + w < x0) continue;
        if (x > NV_SCREEN_W) break;
        // What was cut off on the left keeps its words in sight.
        inset = x < x0 ? x0 - x : 0;
        { float fl = ox + L.fx, lap = fminf(x + w, fl + L.fw) - fmaxf(x, fl); k = clamp01(lap / fmaxf(40, fminf(w - inset, L.fw))) * rowK; }
        gfx_color((GfxRect){ x + inset * .98f, y, w - inset * .98f, 90 }, 16 / 90.0f, 1, 1, 1, (live ? .17f : .075f) * in);
        if (k > .01f) gfx_color((GfxRect){ x + inset * .98f, y, w - inset * .98f, 90 }, 16 / 90.0f, 1, 1, 1, .95f * k * in);
        film_between(c1, FILM_WHITE, FILM_INK, k); film_between(c2, FILM_SOFT, (float[3]){ .23f, .23f, .25f }, k);
        room = w - inset - 30;
        if (lv_reminded(c, p[j].start)) gfx_ring((GfxRect){ x, y, w, 90 }, 16 / 90.0f, 4, lit[0], lit[1], lit[2], in);
        if (room < 34) continue;
        word(TXT_TW_WORD, live_prog_title(&p[j]), x + inset + 20, y + 29, room, c1, in);
        if (room > 76) { lv_clock(p[j].start, s); word(TXT_DK_SUB, s, x + inset + 20, y + 64, room, c2, in); }
      }
    }
    if (!pass) { float x = ox + (float)(t - base) / 60.0f * LV_MIN; if (x > x0) gfx_color((GfxRect){ x, LV_GUIDE_Y + dy, 4, NV_SCREEN_H }, 0, lit[0], lit[1], lit[2], in); }
    gfx_no_crop();
  }
}

// --- what came on, the menu, the figures ------------------------------------------------------
static void banner(float a) {
  int c = L.now;
  time_t t = time(NULL);
  const LiveProg *p = lv_prog(c, t), *n = lv_prog_after(c, p ? (time_t)p->stop - 1 : t);
  const float *lit = film_light(FILM_LIT), *k = lv_color(c);
  float y = NV_SCREEN_H + 24 * (1 - anim_smooth(a)), x = 412, w, big;
  char s[260], h1[8], h2[8];
  GfxRect tile = { LV_X, y - 242, 280, 158 };
  if (c < 0) return;
  a = anim_smooth(a);
  shade(SH_BANNER, (GfxRect){ 0, y - 430, NV_SCREEN_W, 460 }, (float[3]){ 0, 0, 0 }, a);
  gfx_color(tile, 22 / tile.h, k[0] * .62f, k[1] * .62f, k[2] * .62f, a);
  gfx_rect(tile, 0, GFX_LIGHT, 1.5f, .2f, .1f, 22 / tile.h, k[0], k[1], k[2], a);
  { TxtLine l = film_line(TXT_DK_WORD, lv_name(c), 0);
    big = l.w > 250 ? fmaxf(.62f, 250.0f / (float)l.w) : 1;
    if ((float)l.w * big > 252) l = film_line(TXT_DK_WORD, lv_name(c), 250 / big);
    put(l, tile.x + (tile.w - (float)l.w * big) * .5f, tile.y + (tile.h - (float)l.h * big) * .5f, big, FILM_WHITE, a); }
  word(TXT_TITLE2, title(c, p), x, y - 218, 1180, FILM_WHITE, a);
  if (p) {
    lv_clock(p->start, h1); lv_clock(p->stop, h2);
    snprintf(s, sizeof s, i18n("%s to %s"), h1, h2);
    w = word(TXT_DK_LABEL, s, x, y - 156, 0, FILM_SOFT, a);
    snprintf(s, sizeof s, i18n("%d min left"), minLeft(p, t));
    word(TXT_DK_LABEL, s, x + w + 28, y - 156, 0, lit, a);
    bar(x, y - 126, 700, played(p, t), lit, a);
    if (n) {
      lv_clock(n->start, h1);
      snprintf(s, sizeof s, "%s %s  \xc2\xb7  %s", i18n("Next"), h1, live_prog_title(n));
      word(TXT_DK_SUB, s, x, y - 91, 1100, FILM_SOFT, a);
    }
  } else word(TXT_DK_LABEL, i18n(L.l->group[L.l->chan[c].group].name), x, y - 156, 900, FILM_SOFT, a);
  if (lv_numbers()) {
    TxtLine l;
    snprintf(s, sizeof s, "%d", c + 1);
    l = film_line(TXT_DK_HUGE, s, 0);
    put(l, NV_SCREEN_W - 96 - (float)l.w * .7f, y - 128 - (float)l.h * .35f, .7f, FILM_WHITE, .9f * a);
  }
}
static void menu(float a) {
  static int rows; static float h;
  const float *k = lv_color(L.menu.chan);
  GfxRect r;
  float in = anim_smooth(a), maxX = 1200;
  char s[200];
  if (L.menu.on) {                         // a line more or less: it grows, it doesn't jump
    static Uint32 at;
    float goal = (float)(rows = L.menu.n) * 72 + 118;
    Uint32 dt = L.now_ - at;
    at = L.now_;
    h = dt > 200 || fabsf(goal - h) < .5f ? goal : h + (goal - h) * (1 - expf(-(float)dt * .018f));
  }
  r.w = 640; r.h = h; r.x = L.menu.box.x < maxX ? fmaxf(60, L.menu.box.x) : maxX;
  r.y = anim_clamp(L.menu.box.y + L.menu.box.h - h, 60, 1016 - h) + 28 * (1 - in);
  gfx_rect((GfxRect){ r.x - 90, r.y - 60, r.w + 180, r.h + 180 }, 0, GFX_SHADOW, 1, 0, 0, .2f, 0, 0, 0, .8f * in);
  gfx_color(r, 34 / r.w, DARK[0], DARK[1], DARK[2], in);
  gfx_rect(r, 0, GFX_LIGHT, .9f, .3f, 0, 34 / r.w, k[0], k[1], k[2], .5f * in);
  gfx_ring(r, 34 / r.w, 2, 1, 1, 1, .12f * in);
  word(TXT_DK_WORD, lv_name(L.menu.chan), r.x + 32, r.y + 50, r.w - 64, FILM_WHITE, in);
  gfx_color((GfxRect){ r.x + 12, r.y + 98 + L.menuF * 72, r.w - 24, 66 }, 22 / 66.0f, 1, 1, 1, .96f * in);
  for (int i = 0; i < rows; i++) {
    float y = r.y + 98 + (float)i * 72 + 33, f = clamp01(1 - fabsf((float)i - L.menuF)), c1[3], c2[3], w;
    const char *name = lv_menu_word(i, s, sizeof s);
    float in = anim_smooth(a) * clamp01((r.y + r.h - y - 20) / 30);
    film_between(c1, FILM_WHITE, FILM_INK, f); film_between(c2, FILM_SOFT, (float[3]){ .23f, .23f, .25f }, f);
    w = word(TXT_TW_WORD, name, r.x + 32, y, 0, c1, in);
    { TxtLine l = film_line(TXT_DK_SUB, s, r.w - 96 - w); film_ink(l, r.x + r.w - 32 - (float)l.w, y - (float)l.h * .5f, c2, in); }
  }
}

// Without a list: nothing was added yet, or it is still on its way.
static void nothing(float a) {
  int none = live_store_loaded() && !live_sources();
  gfx_color(SCREEN, 0, .03f, .03f, .04f, 1);
  gfx_ambient(1);
  if (!live_store_loaded()) return;
  if (!none) {
    word(TXT_TITLE1, i18n(live_store_busy() ? "Reading your channels" : "No channels came"), LV_X, 460, 0, FILM_WHITE, a);
    word(TXT_DK_CARD, i18n(live_store_busy() ? "A long list takes a moment the first time." : "The list you added didn't answer. It is asked again the next time."), LV_X, 538, 0, FILM_SOFT, a);
    return;
  }
  word(TXT_TITLE1, i18n("No channels yet"), LV_X, 460, 0, FILM_WHITE, a);
  word(TXT_DK_LABEL, i18n("Add the ones you have a link or a login for."), LV_X, 538, 0, FILM_SOFT, a);
  { TxtLine l = film_line(TXT_TW_WORD, i18n("Add channels"), 0);
    GfxRect r = { LV_X, 600, (float)l.w + 72, 80 };
    film_glow(r, 26, 70, .5f * a);
    gfx_color(r, 26 / r.h, 1, 1, 1, .96f * a);
    film_ink(l, r.x + 36, r.y + 40 - (float)l.h * .5f, FILM_INK, a); }
}

static void over(void) {                    // everything that lies over the picture
  const float *deep = film_light(FILM_DEEP);
  float kr = anim_smooth(L.kRow), kl = anim_smooth(L.kList), kg = anim_smooth(L.kGuide), dim = 1 - .84f * anim_smooth(L.kMenu);
  unsigned long before = txt_refused;
  static unsigned long wanted;
  if (wanted) txt_boost((int)(wanted > 24 ? 24 : wanted));
  wordsStep();
  if (kr > 0) { shade(SH_ROW, (GfxRect){ 0, 216, NV_SCREEN_W, 864 }, deep, kr); gfx_rect((GfxRect){ 0, 0, NV_SCREEN_W, 220 }, 0, GFX_VEIL_TOP, 0, 0, 0, 0, 0, 0, 0, .62f * kr); }
  if (kg > 0) { float c[3] = { deep[0] * .6f, deep[1] * .6f, deep[2] * .6f }; shade(SH_GUIDE, SCREEN, c, kg); }
  if (L.kBan > 0) banner(L.kBan);
  if (kl > 0) { list(kl); if (!L.menu.on || L.menu.from != LV_LIST) {} words(1380, 1030, 480, 1, TXT_TITLE3, 54, 2, 4, kl * dim * (W.mode == LV_LIST)); }
  if (kr > 0) {
    float y = 40 * (1 - kr);
    words(LV_X, 720 + y, 1120, 1, TXT_TITLE1, 86, 1, 2, kr * dim * (W.mode == LV_ROW));
    names(746 + y, kr * dim);
    { static Goes g; if (!leaves(&g, 0, L.mode == LV_ROW, row, kr)) row(kr); }
    word(TXT_DK_SUB, i18n("Guide"), LV_X, 1050, 0, FILM_SOFT, .8f * kr * (1 - L.namesK));
  }
  if (kg > 0) {
    words(LV_X, 112, 1500, 0, TXT_TITLE2, 66, 1, 2, kg * dim * (W.mode == LV_GUIDE));
    if (kr <= 0) names(336, kg * dim);
    { static Goes g; if (!leaves(&g, 0, L.mode == LV_GUIDE, guide, kg)) guide(kg); }
  }
  if (L.kMenu > 0) menu(L.kMenu);
  if (L.kNum > 0) { TxtLine l = film_line(TXT_DK_HUGE, L.digits, 0); put(l, NV_SCREEN_W - 96 - (float)l.w * .8f, 120, .8f, FILM_WHITE, L.kNum); }
  wanted = txt_refused - before;
}
// The page's color runs over into the next channel's.
static const float *pageColor(void) {
  static float c[3];
  static Uint32 at;
  const float *to = lv_color(lv_color_now());
  Uint32 dt = L.now_ - at;
  float k = dt > 200 ? 1 : 1 - expf(-(float)dt * .012f);
  at = L.now_;
  for (int i = 0; i < 3; i++) { c[i] += (to[i] - c[i]) * k; if (fabsf(to[i] - c[i]) < .002f) c[i] = to[i]; }
  return c;
}
void live_tv_draw(Uint32 now) {
  (void)now;
  film_light_lend(pageColor());
  if (!L.l) nothing(anim_smooth(L.kPage));
  else { cards(); over(); }
  film_light_back();
}

// The page that came up closes over the picture, which was left whole.
void live_tv_closing_draw(void) {
  GfxRect r;
  float whole, focus, before = gfx_opacity_group;
  lv_corner(&r, &whole, &focus);
  if (whole <= 0) return;
  film_light_lend(pageColor());
  picture(SCREEN, 0, whole);
  gfx_opacity_group = before * whole;
  if (L.l) over();
  gfx_opacity_group = before;
  film_light_back();
}
void live_tv_over(Uint32 now) {
  GfxRect r;
  float whole, focus, k;
  const float *c, *lit;
  const LiveProg *p;
  (void)now;
  k = lv_corner(&r, &whole, &focus);
  if (k <= .003f || L.now < 0) return;
  c = lv_color(L.now);
  film_light_lend(c);
  lit = film_light(FILM_LIT);
  if (L.tune.state == TN_ON && live_tv_has()) picture(r, 18 / r.h, k);
  if (!(L.tune.state == TN_ON && live_tv_has()) || L.seen < 1) {      // its name, until the picture is there
    float all = k, k = L.tune.state == TN_ON && live_tv_has() ? all * (1 - anim_smooth(L.seen)) : all;
    TxtLine l = film_line(TXT_DK_WORD, lv_name(L.now), 420);
    gfx_color(r, 18 / r.h, c[0] * .3f, c[1] * .3f, c[2] * .3f, k);
    gfx_rect(r, 0, GFX_LIGHT, 1.1f, .5f, .4f, 18 / r.h, c[0], c[1], c[2], k);
    film_ink(l, r.x + (r.w - (float)l.w) * .5f, r.y + 110 - (float)l.h * .5f, FILM_WHITE, k);
  }
  gfx_ring(r, 18 / r.h, 1.5f, 1, 1, 1, .28f * k * (1 - focus));
  if (focus > .01f) gfx_ring_outside(r, 18 / r.h, 3, 4, lit[0], lit[1], lit[2], focus * k);
  p = lv_prog(L.now, time(NULL));
  gfx_color((GfxRect){ r.x, r.y + r.h - 56, r.w, 56 }, 18 / 56.0f, .02f, .02f, .03f, .66f * k);
  { char s[300];
    if (p) snprintf(s, sizeof s, "%s  \xc2\xb7  %s", lv_name(L.now), live_prog_title(p)); else snprintf(s, sizeof s, "%s", lv_name(L.now));
    word(TXT_TW_SUB, s, r.x + 20, r.y + r.h - 33, r.w - 40, FILM_WHITE, .96f * k); }
  if (p) bar(r.x + 20, r.y + r.h - 14, r.w - 40, played(p, time(NULL)), lit, k);
  film_light_back();
}
