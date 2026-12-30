#include "card_open.h"
#include "anim.h"
#include "eyes.h"
#include "film_light.h"
#include "lang.h"
#include "layout.h"
#include "settings.h"
#include "tex_cache.h"
#include "text.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define LINE_H    60.0f
#define LINE_MIN  54.0f          // more than eight lines
#define PAD       14.0f
#define HEAD_H    84.0f          // the title's name, on a card in the middle

static struct { int has; GfxRect r; float round_; char art[512]; } from, next;
static float openK, leftBy;
static float wider;              // the poster grows with the card when the lines need more height
static GfxRect panel;

int card_open_on(void) { return settings_three_places(); }

void card_open_from(GfxRect r, const char *art, float round_) {
  next.has = r.w > 1.0f && r.h > 1.0f;
  next.r = r;
  next.r.x += leftBy * openK;    // opened again while it was still folding
  next.round_ = round_;
  snprintf(next.art, sizeof next.art, "%s", art ? art : "");
}

void card_open_taken(void) {
  from = next;
  next.has = 0;
  if (!card_open_on()) from.has = 0;
  leftBy = wider = 0;
  if (from.has) {
    float over = from.r.x + from.r.w + CARD_OPEN_W - (NV_SCREEN_W - 56.0f);
    leftBy = over > 0 ? over : 0;
  }
}

float card_open_shift(int d) {
  if (!from.has || openK <= 0) return 0;
  return ((d > 0 ? CARD_OPEN_W + wider : 0) - leftBy) * openK;
}

void card_open_step(float k) { openK = k < 0.01f ? 0 : k; }
float card_open_k(void) { return from.has ? openK : 0; }
GfxRect card_open_rect(void) { return panel; }

static float least(float a, float b) { return a < b ? a : b; }

void card_open_draw(const CatItem *ci, const CardLine *v, int n, float lines, float k, int leaves,
                    void (*target)(int i, GfxRect r)) {
  GfxRect p, pic;
  float acc[3], a, one = lines > 8.0f ? LINE_MIN : LINE_H, head = from.has ? 0 : HEAD_H, x, w, y0;
  float round_ = from.has ? from.round_ : 24.0f, all = lines * one + PAD * 2 + head;
  const char *art = from.has && from.art[0] ? from.art : ci->poster[0] ? ci->poster : ci->backdrop;
  GLuint t;
  int i;

  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0, 0, 0, 0, .56f * k);
  if (from.has) {
    float h = all > from.r.h ? all : from.r.h, y = from.r.y;
    if (y + h > NV_SCREEN_H - 40.0f) y = NV_SCREEN_H - 40.0f - h;
    if (y < 40.0f) y = 40.0f;
    wider = from.r.w < from.r.h ? from.r.w * (h / from.r.h - 1) : 0;
    { float over = from.r.x + from.r.w + wider + CARD_OPEN_W - (NV_SCREEN_W - 56.0f);
      leftBy = over > 0 ? over : 0; }
    a = anim_smooth(anim_clamp(k * 3.2f, 0, 1));
    p = (GfxRect){ from.r.x - leftBy * k, anim_mix(from.r.y, y, k), from.r.w + (CARD_OPEN_W + wider) * k, anim_mix(from.r.h, h, k) };
    pic = (GfxRect){ p.x, p.y, from.r.w + wider * k, p.h };
  } else {
    float h = all > 456.0f ? all : 456.0f, pw = 304.0f;
    a = k;
    p = (GfxRect){ (NV_SCREEN_W - pw - CARD_OPEN_W) * .5f, (NV_SCREEN_H - h) * .5f + (1 - k) * 40.0f, pw + CARD_OPEN_W, h };
    pic = (GfxRect){ p.x, p.y, pw, h };
  }
  panel = p;
  settings_accent(&acc[0], &acc[1], &acc[2]);
  film_light_lend(acc);
  gfx_rect((GfxRect){ p.x - 40, p.y - 24, p.w + 80, p.h + 80 }, 0, GFX_SHADOW, 1, 0, 0, .5f, 0, 0, 0, .6f * a);
  // A title that was just taken off goes with its card: what is under it is the next one.
  gfx_color(p, round_ / least(p.w, p.h), .062f, .064f, .074f, a);
  gfx_light_corner(p, round_ / least(p.w, p.h), p.w, 0, CARD_OPEN_W * .8f, acc[0], acc[1], acc[2], .16f * a * k);
  if (!eyes_card(p, round_ / least(p.w, p.h), 1, leaves ? a * k : a) && settings_border_focus())
    gfx_ring_outside(p, round_ / least(p.w, p.h), 3, 4, acc[0], acc[1], acc[2], a * k);
  t = art && art[0] ? tex_get_larg(art, pic.w) : 0;
  if (t) {
    gfx_tex_aspect_current = tex_aspect(art);
    gfx_rect(pic, t, GFX_PICTURE, 0, 0, 0, round_ / least(pic.w, pic.h), 0, 0, 0, a);
    gfx_tex_aspect_current = 0;
  }

  x = pic.x + pic.w + 14.0f;
  w = CARD_OPEN_W - 28.0f;
  y0 = p.y + PAD + (p.h - PAD * 2 - head - lines * one) * .5f;
  if (head > 0) {
    TxtLine l = film_line(TXT_DK_TIME, ci->title_text, w - 44);
    film_ink(l, x + 22, p.y + PAD + 40 - l.h * .5f, FILM_WHITE, a);
    y0 += head;
  }
  for (i = 0; i < n; i++) {
    const CardLine *q = &v[i];
    // The lines arrive one after another once there is room for them.
    float la = q->a * anim_smooth(anim_clamp((k - .42f - q->at * .03f) / .3f, 0, 1)) * a;
    GfxRect r = { x + (1 - la) * -14.0f, y0 + q->at * one, w, one - 4 };
    float ink[3], soft[3], mid = r.y + r.h * .5f, vx, room;
    static const float WARN[3] = { 1.0f, .74f, .36f };
    TxtLine l;
    if (la <= .01f) continue;
    film_fill(r, 18, q->f, la);
    film_between(ink, FILM_WHITE, FILM_INK, q->f);
    film_between(soft, q->warn ? WARN : FILM_SOFT, FILM_INK, q->f);
    l = film_line(TXT_TW_WORD, i18n(q->name), 330);
    film_ink(l, r.x + 22, mid - l.h * .5f, ink, la);
    vx = r.x + r.w - 22;
    room = r.w - 44 - l.w - 24;
    if (q->mix < 1 && q->was && q->was[0]) {
      l = film_line(TXT_DET_SIN, i18n(q->was), room);
      film_ink(l, vx - l.w, mid - l.h * .5f - q->mix * 10, soft, la * (1 - q->mix));
    }
    if (q->value && q->value[0]) {
      l = film_line(TXT_DET_SIN, i18n(q->value), room);
      film_ink(l, vx - l.w, mid - l.h * .5f + (1 - q->mix) * 10, soft, la * q->mix);
    }
    if (target && k > .5f) target(i, r);
  }
  film_light_back();
}
