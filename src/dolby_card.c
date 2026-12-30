// See dolby_card.h: a card with what the TV has, then the clip on the whole screen with
// what to look for under it.
#include "dolby_card.h"
#include "dolby_out.h"
#include "truehd_out.h"
#include "video.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "lang.h"
#include "pointer.h"
#include <stdio.h>
#include <string.h>

#define DC_W       1000.0f
#define DC_H        560.0f
#define DC_PAD       56.0f
#define DC_BTN_H     64.0f
#define DC_OPEN_MS  600000u   // ten minutes without a key: nobody is watching any more

enum { B_SOUND, B_PICTURE, B_CLOSE, BUTTONS };

// A line of text that changes: the old one leaves before the new one comes.
typedef struct { const char *now, *next; float a; } Line;

static char   clip[512], bells[512];
static Uint32 openedAt;
static int    is_open, focus, moved, noWindow;
static Uint32 keyAt, okAt;
static float  anim, focusA[BUTTONS], shownA[BUTTONS], fullA, holeA, rowA[2];
static Line   say, row[2], under[2];

static void lineTo(Line *l, const char *s, float dt) {
  l->next = s;
  l->a = anim_ramp(l->a, l->now == s ? 1.0f : 0.0f, dt, 170.0f);
  if (l->now != s && (l->a <= 0.0f || !l->now || anim_policy_reduced)) { l->now = s; l->a = 0.0f; }
}

static int running(void) { int s = dolby_state(); return s == DVT_STARTING || s == DVT_PLAYING; }
static int soundbar(void) {
  TruehdTv tv;
  truehd_tv(&tv);
  return truehd_state() >= THD_READY && tv.parts == THD_YES && tv.soundbar == THD_YES;
}
static int offered(int b) {
  DolbyTest t;
  if (b == B_CLOSE) return 1;
  dolby_test(&t);
  if (dolby_state() < DVT_READY || t.parts != DVT_YES || truehd_state() < THD_READY) return 0;
  return b == B_PICTURE || soundbar();
}

void dolby_card_dir(const char *dirArt) {
  snprintf(clip, sizeof clip, "%s/video/dolby-test.bin", dirArt);
  snprintf(bells, sizeof bells, "%s/sound/truehd-test.gz", dirArt);
}
int  dolby_card_is_open(void) { return is_open; }

void dolby_card_open(void) {
  if (is_open) return;
  is_open = 1; focus = B_CLOSE; moved = noWindow = 0; keyAt = okAt = openedAt = SDL_GetTicks();
  memset(focusA, 0, sizeof focusA); memset(shownA, 0, sizeof shownA); memset(rowA, 0, sizeof rowA);
  memset(row, 0, sizeof row); memset(under, 0, sizeof under); memset(&say, 0, sizeof say);
  focusA[B_CLOSE] = 1.0f; fullA = holeA = 0.0f;
  dolby_open(clip);
  truehd_open(bells);
}
static void close_(void) {
  if (!is_open) return;
  is_open = 0;
  dolby_close();
  truehd_close();
}
void dolby_card_dismiss(void) { close_(); anim = fullA = holeA = 0.0f; }

static void play(int withSound) {
  const char *window = video_lend_window();
  noWindow = !window;
  if (window) dolby_play(window, withSound);
}

void dolby_card_event(const SDL_Event *e) {
  SDL_Keycode k;
  int i;
  if (!is_open || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  keyAt = SDL_GetTicks();
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE) {
    if (running()) dolby_stop(); else close_();
    return;
  }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    // The OK that opened the card may still be down (phone_card.c).
    Uint32 since = keyAt - okAt;
    okAt = keyAt;
    if (e->key.repeat || since < 400u) return;
    if (running()) dolby_stop();
    else if (focus == B_CLOSE) close_();
    else if (offered(focus)) play(focus == B_SOUND);
    return;
  }
  if (running()) return;
  if (k == SDLK_LEFT)  { for (i = focus - 1; i >= 0 && !offered(i); i--) {} if (i >= 0) { focus = i; moved = 1; } }
  if (k == SDLK_RIGHT) { for (i = focus + 1; i < BUTTONS && !offered(i); i++) {} if (i < BUTTONS) { focus = i; moved = 1; } }
}

static const char *status(int s, const DolbyTest *t) {
  if (noWindow) return "This TV gives the app no window for a picture of its own.";
  if (s == DVT_FAILED) return "The test could not be played. Take a photo of this card.";
  if (s < DVT_READY || truehd_state() < THD_READY)
    return SDL_GetTicks() - openedAt > 9000u ? "This takes longer than it should. Close Roroflix, open it again and try once more." : NULL;
  if (t->parts != DVT_YES) return "Roroflix cannot use a player of its own on this TV.";
  if (t->cutShort) return "The app closed in the middle of the last test. Take a photo of this card before you try again.";
  if (soundbar()) return "Lights in 4K Dolby Vision fill the screen, and a bell rings with each flash. They go on until you press OK. Start with the volume low.";
  return "Lights in 4K Dolby Vision fill the screen until you press OK.";
}

void dolby_card_update(float dt) {
  DolbyTest t;
  const int s = dolby_state(), run = running();
  int i;
  dolby_test(&t);
  if (is_open) {
    if (dolby_place_due()) video_lend_place(3840, 2160);
    if (SDL_GetTicks() - keyAt > DC_OPEN_MS) close_();
    if (!offered(focus)) focus = B_CLOSE;
    if (!moved && focus == B_CLOSE) { if (offered(B_SOUND)) focus = B_SOUND; else if (offered(B_PICTURE)) focus = B_PICTURE; }
    lineTo(&row[0], s <= DVT_CHECKING ? "Asking the TV…" : t.parts == DVT_YES ? "This TV has the parts for it" : "This TV lacks the parts for it", dt);
    lineTo(&row[1], soundbar() ? "The soundbar is connected" : "No soundbar over HDMI right now", dt);
    lineTo(&say, status(s, &t), dt);
    if (run) {
      lineTo(&under[0], s == DVT_STARTING ? "Starting…" : t.dolby == DVT_YES ? "The TV calls this picture Dolby Vision. Did its logo come up?" :
             t.dolby == DVT_NO ? "The TV does not call this picture Dolby Vision." : "Does the TV show its Dolby Vision logo?", dt);
      // Never that it works: only an ear can tell (truehd_card.c).
      lineTo(&under[1], s == DVT_STARTING || t.sound == DVT_UNKNOWN ? NULL :
             t.sound == DVT_YES ? "Does each bell ring exactly when its light flashes?" : "The soundbar did not switch to TrueHD, so there is no sound.", dt);
    }
  }
  rowA[0] = anim_ramp(rowA[0], 1.0f, dt, 260.0f);
  rowA[1] = anim_ramp(rowA[1], truehd_state() >= THD_READY ? 1.0f : 0.0f, dt, 260.0f);
  anim = anim_spring(anim, is_open ? 1.0f : 0.0f, dt, NV_SPRING_SCREEN);
  if (!is_open && anim < 0.004f) anim = 0.0f;
  fullA = anim_ramp(fullA, is_open && run ? 1.0f : 0.0f, dt, 320.0f);
  holeA = anim_ramp(holeA, is_open && s == DVT_PLAYING ? 1.0f : 0.0f, dt, s == DVT_PLAYING ? 500.0f : 160.0f);
  for (i = 0; i < BUTTONS; i++) {
    if (is_open) shownA[i] = anim_ramp(shownA[i], offered(i) ? 1.0f : 0.0f, dt, 260.0f);
    focusA[i] = anim_spring(focusA[i], i == focus ? 1.0f : 0.0f, dt, NV_SPRING_FOCUS);
  }
}

static void pointAt(int i, int unused) { (void)unused; focus = i; moved = 1; }

// A dot that says how it is, and the line.
static void fact(int i, int good, float x, float y, float w, float a) {
  static const float COL[3][3] = { { 1.0f, 0.70f, 0.30f }, { 0.42f, 0.83f, 0.56f }, { 0.60f, 0.62f, 0.68f } };   // no, yes, not known
  const float *c = COL[good == DVT_YES ? 1 : good == DVT_NO ? 0 : 2], show = a * anim_smooth(rowA[i]) * anim_smooth(row[i].a);
  TxtLine l;
  if (!row[i].now || show < 0.01f) return;
  gfx_color((GfxRect){ x + 2.0f, y + 12.0f, 14.0f, 14.0f }, 0.5f, c[0], c[1], c[2], show);
  l = txt_line_cut(TXT_CALLOUT, i18n(row[i].now), 238, 240, 246, 255, w - 40.0f);
  txt_draw_alpha(l, x + 40.0f, y + (38.0f - l.h) * 0.5f, show);
}

static void raw(const char *s, float x, float y, float w, float a) {
  TxtLine l;
  if (!s[0]) return;
  l = txt_line_cut(TXT_CAPTION2, s, 138, 141, 152, 255, w);
  txt_draw_alpha(l, x, y, a);
}

// The clip, on the TV's own plane behind the app, and what to look for.
static void full(float a) {
  const GfxRect all = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  const float x = 96.0f, w = NV_SCREEN_W - 192.0f, y = 856.0f;
  char s[300];
  TxtLine l;
  int i;
  gfx_color(all, 0, 0, 0, 0, a);
  gfx_hole_fade(all, 0.0f, a * anim_smooth(holeA));
  for (i = 0; i < 2; i++) {
    if (!under[i].now) continue;
    l = txt_line_cut(i ? TXT_CALLOUT : TXT_TITLE3, i18n(under[i].now), 246, 248, 255, 255, w);
    txt_draw_alpha(l, x, y + (float)i * 62.0f, a * anim_smooth(under[i].a) * (i ? 0.86f : 1.0f));
  }
  dolby_facts(s, sizeof s);
  raw(s, x, y + 118.0f, w, a);
  truehd_facts(s, sizeof s);
  raw(s, x, y + 148.0f, w, a);
}

void dolby_card_draw(void) {
  static const char *const WORD[BUTTONS] = { "Play the test", "Without sound", "Close" };
  const float a = anim_smooth(anim), f = a * anim_smooth(fullA), x = (NV_SCREEN_W - DC_W) * 0.5f, y = (NV_SCREEN_H - DC_H) * 0.5f + (1.0f - a) * 30.0f;
  const float tx = x + DC_PAD, tw = DC_W - 2 * DC_PAD, ty = y + DC_PAD, by = y + DC_H - DC_PAD - DC_BTN_H;
  float bx = tx;
  char s[300];
  DolbyTest t;
  TxtLine l;
  int i;
  if (anim < 0.01f) return;
  dolby_test(&t);
  if (f < 0.99f) {
    gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0, 0, 0, 0, 0.68f * a);
    gfx_color((GfxRect){ x, y, DC_W, DC_H }, 28.0f / DC_H, 0.075f, 0.078f, 0.088f, a);   // as phone_card.c
    l = txt_line(TXT_TITLE3, i18n("Dolby Vision test"), 246, 248, 255, 255);
    txt_draw_alpha(l, tx, ty - 6.0f, a);
    fact(0, t.parts, tx, ty + 78.0f, tw, a);
    fact(1, soundbar(), tx, ty + 126.0f, tw, a);
    if (say.now) txt_block(TXT_BODY, i18n(say.now), 200, 203, 212, tx, ty + 200.0f, tw, 36.0f, a * anim_smooth(say.a), 4);
    dolby_facts(s, sizeof s);
    raw(s, tx, by - 46.0f, tw, a);
    for (i = 0; i < BUTTONS; i++) {
      const char *word = i == B_PICTURE && !soundbar() ? WORD[B_SOUND] : WORD[i];
      const float on = focusA[i], show = a * anim_smooth(shownA[i]);
      TxtLine rest = txt_line(TXT_BODY, i18n(word), 236, 237, 241, 255), lit = txt_line(TXT_BODY, i18n(word), 20, 20, 24, 255);
      const float w = rest.w + 56.0f;
      if (show > 0.01f) {
        gfx_color((GfxRect){ bx, by, w, DC_BTN_H }, NV_RADIUS_PILL, 1, 1, 1, anim_mix(0.10f, 0.97f, on) * show);
        txt_draw_alpha(rest, bx + (w - rest.w) * 0.5f, by + (DC_BTN_H - rest.h) * 0.5f, show * (1.0f - on));
        txt_draw_alpha(lit, bx + (w - lit.w) * 0.5f, by + (DC_BTN_H - lit.h) * 0.5f, show * on);
        if (is_open && !running() && offered(i)) pointer_target(bx, by, w, DC_BTN_H, pointAt, NULL, i, 0);
      }
      bx += (w + 16.0f) * anim_smooth(shownA[i]);
    }
  }
  if (f > 0.0f) full(f);
}
