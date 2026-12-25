// See truehd_card.h: what the TV has, a clip that walks around the room, and what to do.
#include "truehd_card.h"
#include "truehd_out.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "lang.h"
#include "pointer.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define TC_W       1240.0f
#define TC_H        640.0f
#define TC_PAD       56.0f
#define TC_ROOM_W   420.0f
#define TC_ROOM_H   400.0f
#define TC_BTN_H     64.0f
#define TC_OPEN_MS  600000u   // ten minutes without a key: nobody is listening any more

// The clip, as tools/truehd/make-clip.py makes it: a speaker every SLOT_S, the bass, then
// sixteen notes a quarter of a second apart that go twice around the first five.
#define SLOT_S   (THD_CLIP_S / 8.0f)
#define RING_S   2.3f          // of its slot that a speaker is heard
#define WALK_S   4.8f
enum { LEFT, CENTER, RIGHT, SIDE_R, SIDE_L, BASS, SPEAKERS };
static const struct { float x, y; const char *name; } SPEAKER[SPEAKERS + 1] = {   // in the room, 0 to 1
  { 0.24f, 0.17f, "Front left" }, { 0.50f, 0.17f, "Center" }, { 0.76f, 0.17f, "Front right" },
  { 0.89f, 0.60f, "Right" }, { 0.11f, 0.60f, "Left" }, { 0.50f, 0.17f, "Bass" }, { 0, 0, "Around the room" } };

enum { B_PLAY, B_CLOSE, BUTTONS };

// A line of text that changes: the old one leaves before the new one comes.
typedef struct { const char *now, *next; float a; } Line;

static char   clip[512];
static int    is_open, focus, moved;
static Uint32 keyAt, okAt;
static float  anim, focusA[BUTTONS], playA, lit[SPEAKERS], rowA[3];
static Line   say, name, row[3], button;

static void lineTo(Line *l, const char *s, float dt) {
  l->next = s;
  l->a = anim_ramp(l->a, l->now == s ? 1.0f : 0.0f, dt, 170.0f);
  if (l->now != s && (l->a <= 0.0f || !l->now || anim_policy_reduced)) { l->now = s; l->a = 0.0f; }
}

static int canPlay(void) {
  TruehdTv tv;
  truehd_tv(&tv);
  return truehd_state() >= THD_READY && tv.parts == THD_YES && tv.soundbar != THD_NO;
}
static int running(void) { int s = truehd_state(); return s == THD_STARTING || s == THD_PLAYING; }

void truehd_card_dir(const char *dirArt) { snprintf(clip, sizeof clip, "%s/sound/truehd-test.gz", dirArt); }
int  truehd_card_is_open(void) { return is_open; }

void truehd_card_open(void) {
  if (is_open) return;
  is_open = 1; focus = B_CLOSE; moved = 0; keyAt = okAt = SDL_GetTicks();
  memset(lit, 0, sizeof lit); memset(rowA, 0, sizeof rowA); memset(row, 0, sizeof row);
  memset(&say, 0, sizeof say); memset(&name, 0, sizeof name); memset(&button, 0, sizeof button);
  playA = 0.0f; focusA[B_PLAY] = 0.0f; focusA[B_CLOSE] = 1.0f;
  truehd_open(clip);
}
static void close_(void) {
  if (!is_open) return;
  is_open = 0;
  truehd_close();
}
void truehd_card_dismiss(void) { close_(); anim = 0.0f; }

void truehd_card_event(const SDL_Event *e) {
  SDL_Keycode k;
  if (!is_open || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  keyAt = SDL_GetTicks();
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE) { close_(); return; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    // The OK that opened the card may still be down (phone_card.c).
    Uint32 since = keyAt - okAt;
    okAt = keyAt;
    if (e->key.repeat || since < 400u) return;
    if (focus == B_CLOSE) close_();
    else if (running()) truehd_stop();
    else truehd_play();
    return;
  }
  if (k == SDLK_LEFT && canPlay()) { focus = B_PLAY; moved = 1; }
  else if (k == SDLK_RIGHT) { focus = B_CLOSE; moved = 1; }
}

// Which speakers are heard at second `at` of the clip, and the name of the place.
static const char *heardAt(float at, float *target) {
  int i;
  for (i = 0; i < SPEAKERS; i++) target[i] = 0.0f;
  if (at < 0.0f) return NULL;
  i = (int)(at / SLOT_S);
  if (i < SPEAKERS) {
    if (at - (float)i * SLOT_S < RING_S) target[i] = 1.0f;
    return SPEAKER[i].name;
  }
  at -= SPEAKERS * SLOT_S;
  if (at < WALK_S) {
    float place = fmodf(floorf((at < 3.75f ? at : 3.75f) / 0.25f) / 16.0f * 10.0f, 5.0f), part = place - floorf(place);
    target[(int)place] = cosf(part * 1.5708f);
    target[((int)place + 1) % 5] = sinf(part * 1.5708f);
  }
  return SPEAKER[SPEAKERS].name;
}

static const char *status(int s, const TruehdTv *tv) {
  switch (s) {
    case THD_READY:
      if (tv->parts != THD_YES) return "This way of sending TrueHD does not work on this TV.";
      if (tv->soundbar == THD_NO) return "Connect the soundbar to the TV's eARC port, choose it as the sound output, and open this test again.";
      return "A bell rings from each speaker in turn, over and over, until you stop it. Start with the volume low.";
    case THD_STARTING: return "Switching the soundbar to TrueHD…";
    // Never that it works: the TV says the same when the soundbar stays silent.
    case THD_PLAYING:
      if (tv->sends == THD_NO) return "The TV sends the sound on, but does not call it TrueHD. Do you hear bells? If not, take a photo of this card.";
      return "The TV is sending TrueHD now. Do you hear bells? If not, take a photo of this card.";
    case THD_MIXED:    return "The TV kept mixing the sound itself, so nothing was played. Set Digital Sound Output to Pass Through in the TV's sound settings and try again.";
    case THD_FAILED:   return "The test could not be played. Send the log from this page to find out why.";
    default:           return NULL;
  }
}

void truehd_card_update(float dt) {
  float target[SPEAKERS];
  TruehdTv tv;
  const int s = truehd_state(), play = canPlay();
  int i;
  truehd_tv(&tv);
  if (is_open) {
    if (SDL_GetTicks() - keyAt > TC_OPEN_MS) close_();
    if (!play) focus = B_CLOSE;
    else if (!moved) focus = B_PLAY;
    lineTo(&row[0], s <= THD_CHECKING ? "Asking the TV…" : tv.parts == THD_YES ? "This TV has the parts for it"
           : "This TV lacks the parts for it", dt);
    lineTo(&row[1], tv.soundbar == THD_NO ? "No soundbar over HDMI right now" : tv.soundbar != THD_YES ? "The TV does not say where its sound goes" :
           tv.earc == THD_NO ? "The soundbar is connected, but without eARC" : "The soundbar is connected", dt);
    lineTo(&row[2], tv.takes == THD_YES ? "The soundbar says it plays TrueHD" : tv.takes == THD_NO ? "The soundbar does not list TrueHD" :
           tv.earc == THD_YES ? "eARC is on" : "The TV does not say whether eARC is on", dt);
    lineTo(&say, status(s, &tv), dt);
    lineTo(&button, running() ? "Stop" : s == THD_MIXED || s == THD_FAILED ? "Try again" : "Play the test", dt);
    lineTo(&name, heardAt(truehd_at(), target), dt);
  } else heardAt(-1.0f, target);
  rowA[0] = anim_ramp(rowA[0], 1.0f, dt, 260.0f);
  rowA[1] = anim_ramp(rowA[1], s >= THD_READY ? 1.0f : 0.0f, dt, 260.0f);
  rowA[2] = anim_ramp(rowA[2], s >= THD_READY && tv.soundbar == THD_YES && (tv.takes != THD_UNKNOWN || tv.earc != THD_NO) ? 1.0f : 0.0f, dt, 380.0f);
  anim = anim_spring(anim, is_open ? 1.0f : 0.0f, dt, NV_SPRING_SCREEN);
  if (!is_open && anim < 0.004f) anim = 0.0f;
  playA = anim_ramp(playA, play || (!is_open && playA > 0.0f) ? 1.0f : 0.0f, dt, 260.0f);
  for (i = 0; i < SPEAKERS; i++) lit[i] = anim_spring(lit[i], target[i], dt, target[i] > lit[i] ? 14.0f : 5.0f);
  for (i = 0; i < BUTTONS; i++) focusA[i] = anim_spring(focusA[i], i == focus ? 1.0f : 0.0f, dt, NV_SPRING_FOCUS);
}

static void pointAt(int i, int unused) { (void)unused; focus = i; moved = 1; }

static void light(float x, float y, float size, float r, float g, float b, float a) {
  gfx_rect((GfxRect){ x - size * 0.5f, y - size * 0.5f, size, size }, 0, GFX_SHADOW, 1.0f, 0, 0, 0.5f, r, g, b, a);
}

static void room(float x, float y, float a) {
  const float bass = lit[BASS], barY = y + SPEAKER[CENTER].y * TC_ROOM_H;
  int i;
  gfx_color((GfxRect){ x, y, TC_ROOM_W, TC_ROOM_H }, 24.0f / TC_ROOM_H, 1, 1, 1, 0.045f * a);
  gfx_color((GfxRect){ x + TC_ROOM_W * 0.27f, y + 26.0f, TC_ROOM_W * 0.46f, 6.0f }, 0.5f, 1, 1, 1, 0.20f * a);   // the TV
  if (bass > 0.01f) light(x + TC_ROOM_W * 0.5f, barY, 400.0f, 1.0f, 0.60f, 0.30f, 0.42f * bass * a);
  gfx_color((GfxRect){ x + TC_ROOM_W * 0.16f, barY - 13.0f, TC_ROOM_W * 0.68f, 26.0f }, 0.5f,
            anim_mix(0.20f, 0.55f, bass), anim_mix(0.21f, 0.36f, bass), anim_mix(0.24f, 0.24f, bass), a);          // the bar
  gfx_color((GfxRect){ x + TC_ROOM_W * 0.5f - 62.0f, y + TC_ROOM_H * 0.70f, 124.0f, 58.0f }, 0.32f, 1, 1, 1, 0.10f * a);   // the sofa
  gfx_color((GfxRect){ x + TC_ROOM_W * 0.5f - 46.0f, y + TC_ROOM_H * 0.70f - 10.0f, 92.0f, 44.0f }, 0.32f, 1, 1, 1, 0.09f * a);
  for (i = 0; i < BASS; i++) {
    const float cx = x + SPEAKER[i].x * TC_ROOM_W, cy = y + SPEAKER[i].y * TC_ROOM_H, l = lit[i], d = anim_mix(14.0f, 24.0f, l);
    if (l > 0.01f) light(cx, cy, 190.0f, 1.0f, 0.66f, 0.34f, 0.75f * l * a);
    gfx_color((GfxRect){ cx - d * 0.5f, cy - d * 0.5f, d, d }, 0.5f, anim_mix(0.62f, 1.0f, l), anim_mix(0.64f, 0.86f, l),
              anim_mix(0.70f, 0.66f, l), anim_mix(0.55f, 1.0f, l) * a);
  }
}

// A dot that says how it is, and the line.
static void fact(int i, int good, float x, float y, float w, float a) {
  static const float COL[3][3] = { { 1.0f, 0.70f, 0.30f }, { 0.42f, 0.83f, 0.56f }, { 0.60f, 0.62f, 0.68f } };   // no, yes, not known
  const float *c = COL[good == THD_YES ? 1 : good == THD_NO ? 0 : 2], show = a * anim_smooth(rowA[i]) * anim_smooth(row[i].a);
  TxtLine l;
  if (!row[i].now || show < 0.01f) return;
  gfx_color((GfxRect){ x + 2.0f, y + 12.0f, 14.0f, 14.0f }, 0.5f, c[0], c[1], c[2], show);
  l = txt_line_cut(TXT_CALLOUT, i18n(row[i].now), 238, 240, 246, 255, w - 40.0f);
  txt_draw_alpha(l, x + 40.0f, y + (38.0f - l.h) * 0.5f, show);
}

void truehd_card_draw(void) {
  const float a = anim_smooth(anim), x = (NV_SCREEN_W - TC_W) * 0.5f, y = (NV_SCREEN_H - TC_H) * 0.5f + (1.0f - a) * 30.0f;
  const float rx = x + TC_PAD, ry = y + TC_PAD, tx = rx + TC_ROOM_W + 60.0f, tw = x + TC_W - TC_PAD - tx, by = y + TC_H - TC_PAD - TC_BTN_H;
  float bx = tx;
  char raw[280];
  TruehdTv tv;
  TxtLine l;
  int i;
  if (anim < 0.01f) return;
  truehd_tv(&tv);
  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0, 0, 0, 0, 0.68f * a);
  gfx_color((GfxRect){ x, y, TC_W, TC_H }, 28.0f / TC_H, 0.075f, 0.078f, 0.088f, a);   // as phone_card.c
  room(rx, ry, a);
  if (name.now) {
    l = txt_line(TXT_CALLOUT, i18n(name.now), 255, 224, 184, 255);
    txt_draw_alpha(l, rx + (TC_ROOM_W - l.w) * 0.5f, ry + TC_ROOM_H + 24.0f, a * anim_smooth(name.a));
  }
  l = txt_line(TXT_TITLE3, i18n("TrueHD sound test"), 246, 248, 255, 255);
  txt_draw_alpha(l, tx, ry - 6.0f, a);
  fact(0, tv.parts, tx, ry + 78.0f, tw, a);
  fact(1, tv.soundbar == THD_YES && tv.earc == THD_NO ? THD_NO : tv.soundbar, tx, ry + 126.0f, tw, a);
  fact(2, tv.takes != THD_UNKNOWN ? tv.takes : tv.earc, tx, ry + 174.0f, tw, a);
  truehd_facts(raw, sizeof raw);
  if (raw[0]) {   // in the TV's own words, for whoever gets the photo
    l = txt_line_cut(TXT_CAPTION2, raw, 128, 131, 142, 255, tw);
    txt_draw_alpha(l, tx, by - 24.0f - l.h, a * anim_smooth(rowA[1]));
  }
  if (say.now) txt_block(TXT_BODY, i18n(say.now), 200, 203, 212, tx, ry + 244.0f, tw, 36.0f, a * anim_smooth(say.a), 4);
  for (i = 0; i < BUTTONS; i++) {
    const char *word = i == B_CLOSE ? "Close" : button.now ? button.now : "Play the test";
    const float f = focusA[i], show = i == B_PLAY ? a * anim_smooth(playA) : a, ink = i == B_PLAY ? show * anim_smooth(button.a) : show;
    TxtLine rest = txt_line(TXT_BODY, i18n(word), 236, 237, 241, 255), on = txt_line(TXT_BODY, i18n(word), 20, 20, 24, 255);
    float w = rest.w + 56.0f;
    if (i == B_PLAY) {   // as wide as its longest word, so that it does not jump
      w = txt_line(TXT_BODY, i18n("Play the test"), 236, 237, 241, 255).w + 56.0f;
      if (w < rest.w + 56.0f) w = rest.w + 56.0f;
    }
    if (show > 0.01f) {
      gfx_color((GfxRect){ bx, by, w, TC_BTN_H }, NV_RADIUS_PILL, 1, 1, 1, anim_mix(0.10f, 0.97f, f) * show);
      txt_draw_alpha(rest, bx + (w - rest.w) * 0.5f, by + (TC_BTN_H - rest.h) * 0.5f, ink * (1.0f - f));
      txt_draw_alpha(on, bx + (w - on.w) * 0.5f, by + (TC_BTN_H - on.h) * 0.5f, ink * f);
      if (is_open && (i == B_CLOSE || canPlay())) pointer_target(bx, by, w, TC_BTN_H, pointAt, NULL, i, 0);
    }
    bx += (w + 16.0f) * (i == B_PLAY ? anim_smooth(playA) : 1.0f);
  }
}
