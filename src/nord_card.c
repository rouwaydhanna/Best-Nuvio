// See nord_card.h.
#include "nord_card.h"
#include "nord.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "lang.h"
#include "pointer.h"
#include <stdio.h>
#include <string.h>

#define NC_W     1000.0f
#define NC_H      600.0f
#define NC_PAD     56.0f
#define NC_BTN_H   64.0f
#define ROWS        4

enum { B_AGAIN, B_CHANGE, B_CLOSE, BUTTONS };

// A line of text that changes: the old one leaves before the new one comes.
typedef struct { const char *now; float a; } Line;

static int    is_open, focus, changing;
static Uint32 okAt;
static float  anim, focusA[BUTTONS], colA[ROWS][2];      // colA: how green, how amber
static Line   row[ROWS], say;
static char   speed[2][80]; static int speedIn, speedOf = -1;

static void lineTo(Line *l, const char *s, float dt) {
  const int same = l->now == s;
  l->a = anim_ramp(l->a, same ? 1.0f : 0.0f, dt, 170.0f);
  if (!same && (l->a <= 0.0f || !l->now || anim_policy_reduced)) { l->now = s; l->a = 0.0f; }
}

int nord_card_is_open(void) { return is_open; }
int nord_card_change(void) { int c = changing; changing = 0; return c; }
void nord_card_open(void) {
  if (is_open) return;
  is_open = 1; focus = B_CLOSE; okAt = SDL_GetTicks();
  memset(focusA, 0, sizeof focusA); memset(colA, 0, sizeof colA); memset(row, 0, sizeof row); memset(&say, 0, sizeof say);
  focusA[B_CLOSE] = 1.0f; speedOf = -1;
  nord_test_start();
}
static void close_(void) { if (is_open) { is_open = 0; nord_test_stop(); } }
void nord_card_dismiss(void) { close_(); anim = 0.0f; }

void nord_card_event(const SDL_Event *e) {
  SDL_Keycode k;
  if (!is_open || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE) { close_(); return; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    // The OK that opened the card may still be down (phone_card.c).
    Uint32 now = SDL_GetTicks(), since = now - okAt;
    okAt = now;
    if (e->key.repeat || since < 400u) return;
    if (focus == B_CLOSE) close_();
    else if (focus == B_CHANGE) { changing = 1; close_(); }
    else nord_test_start();
    return;
  }
  if (k == SDLK_LEFT && focus > 0) focus--;
  if (k == SDLK_RIGHT && focus < BUTTONS - 1) focus++;
}

static const char *status(const NordTest *t) {
  if (!t->done) return NULL;
  if (!t->able) return "This TV can't send single channels through NordVPN. Settings > This TV > Send log says why.";
  if (!t->reached) return "NordVPN didn't answer. Check that the TV is online and try again.";
  if (!t->login) return "It has to be the service login from Nord's page for manual setup, not the email and password you sign in with.";
  if (!t->country || !t->bbc) return "The way through NordVPN is open, but the BBC doesn't let these servers in. Trying again uses other ones.";
  return t->fast ? "Channels that only open in the UK can play on this TV." : "It works, but this was slow. Trying again uses other servers.";
}

void nord_card_update(float dt) {
  NordTest t;
  int good[ROWS];
  nord_test(&t);
  if (is_open) {
    good[0] = !t.able ? 0 : t.reached == 1 ? t.login : t.reached;
    good[1] = t.country; good[2] = t.bbc; good[3] = t.bbc == 1 ? t.fast : t.bbc;
    lineTo(&row[0], !t.able ? "This TV can't use NordVPN's servers" : t.reached == 0 ? "NordVPN doesn't answer" :
           t.login == 1 ? "NordVPN takes your login" : t.login == 0 ? "NordVPN doesn't take this login" : "Asking NordVPN\xE2\x80\xA6", dt);
    // The rest waits its turn, and is not there at all when it will never be known.
    lineTo(&row[1], t.country == 1 ? "Seen from the United Kingdom" : t.country == 0 ? "Not seen from the United Kingdom" : NULL, dt);
    lineTo(&row[2], t.bbc == 1 ? "The BBC opens" : t.bbc == 0 ? "The BBC doesn't open" : t.login == 1 ? "Trying the BBC\xE2\x80\xA6" : NULL, dt);
    if (t.bbc == 1 && speedOf != t.mbit) { speedIn ^= 1; speedOf = t.mbit; snprintf(speed[speedIn], sizeof speed[0], i18n(t.fast ? "%d Mbit/s, enough for its best picture" : "%d Mbit/s, not enough for its best picture"), t.mbit); }
    lineTo(&row[3], t.bbc == 1 ? speed[speedIn] : NULL, dt);
    lineTo(&say, status(&t), dt);
    for (int i = 0; i < ROWS; i++) {
      colA[i][0] = anim_ramp(colA[i][0], good[i] == 1 ? 1.0f : 0.0f, dt, 260.0f);
      colA[i][1] = anim_ramp(colA[i][1], good[i] == 0 ? 1.0f : 0.0f, dt, 260.0f);
    }
  }
  anim = anim_spring(anim, is_open ? 1.0f : 0.0f, dt, NV_SPRING_SCREEN);
  if (!is_open && anim < 0.004f) anim = 0.0f;
  for (int i = 0; i < BUTTONS; i++) focusA[i] = anim_spring(focusA[i], i == focus ? 1.0f : 0.0f, dt, NV_SPRING_FOCUS);
}

static void pointAt(int i, int unused) { (void)unused; focus = i; }

void nord_card_draw(void) {
  static const char *const WORD[BUTTONS] = { "Try again", "Change login", "Close" };
  static const float REST[3] = { 0.60f, 0.62f, 0.68f }, YES[3] = { 0.42f, 0.83f, 0.56f }, NO[3] = { 1.0f, 0.70f, 0.30f };
  const float a = anim_smooth(anim), x = (NV_SCREEN_W - NC_W) * 0.5f, y = (NV_SCREEN_H - NC_H) * 0.5f + (1.0f - a) * 30.0f;
  const float tx = x + NC_PAD, tw = NC_W - 2 * NC_PAD, ty = y + NC_PAD, by = y + NC_H - NC_PAD - NC_BTN_H;
  float bx = tx;
  TxtLine l;
  if (anim < 0.01f) return;
  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0, 0, 0, 0, 0.68f * a);
  gfx_color((GfxRect){ x, y, NC_W, NC_H }, 28.0f / NC_H, 0.075f, 0.078f, 0.088f, a);   // as phone_card.c
  l = txt_line(TXT_TITLE3, "NordVPN", 246, 248, 255, 255);
  txt_draw_alpha(l, tx, ty - 6.0f, a);
  for (int i = 0; i < ROWS; i++) {
    const float show = a * anim_smooth(row[i].a), ry = ty + 78.0f + 48.0f * (float)i;
    float c[3];
    if (!row[i].now || show < 0.01f) continue;
    for (int k = 0; k < 3; k++) c[k] = REST[k] + (YES[k] - REST[k]) * colA[i][0] + (NO[k] - REST[k]) * colA[i][1];
    gfx_color((GfxRect){ tx + 2.0f, ry + 12.0f, 14.0f, 14.0f }, 0.5f, c[0], c[1], c[2], show);
    l = txt_line_cut(TXT_CALLOUT, i == 3 ? row[i].now : i18n(row[i].now), 238, 240, 246, 255, tw - 40.0f);
    txt_draw_alpha(l, tx + 40.0f, ry + (38.0f - l.h) * 0.5f, show);
  }
  if (say.now) txt_block(TXT_BODY, i18n(say.now), 200, 203, 212, tx, ty + 290.0f, tw, 36.0f, a * anim_smooth(say.a), 3);
  for (int i = 0; i < BUTTONS; i++) {
    const float on = focusA[i];
    TxtLine rest = txt_line(TXT_BODY, i18n(WORD[i]), 236, 237, 241, 255), lit = txt_line(TXT_BODY, i18n(WORD[i]), 20, 20, 24, 255);
    const float w = rest.w + 56.0f;
    gfx_color((GfxRect){ bx, by, w, NC_BTN_H }, NV_RADIUS_PILL, 1, 1, 1, anim_mix(0.10f, 0.97f, on) * a);
    txt_draw_alpha(rest, bx + (w - rest.w) * 0.5f, by + (NC_BTN_H - rest.h) * 0.5f, a * (1.0f - on));
    txt_draw_alpha(lit, bx + (w - lit.w) * 0.5f, by + (NC_BTN_H - lit.h) * 0.5f, a * on);
    if (is_open) pointer_target(bx, by, w, NC_BTN_H, pointAt, NULL, i, 0);
    bx += w + 16.0f;
  }
}
