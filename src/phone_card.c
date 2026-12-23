// See phone_card.h: a QR code on the TV, a text pasted on the phone.
#include "phone_card.h"
#include "qr_tex.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "lang.h"
#include "pointer.h"
#include <stdio.h>
#include <string.h>

#define PC_W       1160.0f
#define PC_H        600.0f
#define PC_PAD       56.0f
#define PC_QR       380.0f
#define PC_BTN_H     64.0f
#define PC_OPEN_MS  600000u   // ten minutes without a text: the page does not stay up for nobody
#define PC_DONE_MS    2600u   // "saved" is read, then the card goes by itself

enum { SAY_WAITING, SAY_VISITED, SAY_REFUSED, SAY_NOTICE };
enum { B_CLOSE, B_TYPE, B_REMOVE, BUTTONS };

static PhoneCard card;
static int    is_open, result, focus, said, saying;
static Uint32 openedAt, doneAt, okAt;
static char   shown[96];                // the address, without its http://
static float  anim, sayA, doneA, focusA[BUTTONS];
static GLuint tex;

static int nButtons(void) { return card.remove ? BUTTONS : B_REMOVE; }

int phone_card_open(const PhoneCard *c) {
  if (is_open) return 1;
  if (!phone_link_start(&c->page)) return 0;
  if (!qr_tex(&tex, phone_link_address())) { phone_link_stop(); return 0; }
  card = *c;
  is_open = 1; result = PHONE_NOTHING; focus = B_CLOSE; doneAt = 0; openedAt = okAt = SDL_GetTicks();
  snprintf(shown, sizeof shown, "%s", phone_link_address() + 7);
  said = saying = c->notice ? SAY_NOTICE : SAY_WAITING;
  sayA = 1.0f; doneA = 0.0f;
  for (int i = 0; i < BUTTONS; i++) focusA[i] = i == focus ? 1.0f : 0.0f;
  return 1;
}
int phone_card_is_open(void) { return is_open; }
int phone_card_result(void) { int r = result; result = PHONE_NOTHING; return r; }

static void close_(int r) {
  if (!is_open) return;
  is_open = 0; result = r;
  phone_link_stop();
}
void phone_card_dismiss(void) { close_(PHONE_NOTHING); anim = 0.0f; }

void phone_card_event(const SDL_Event *e) {
  SDL_Keycode k;
  if (!is_open || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE) { close_(PHONE_NOTHING); return; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    // The OK that opened the card may still be down, and a held key repeats every few
    // ms whatever SDL says of it (field_saw in field.h).
    Uint32 now = SDL_GetTicks(), since = now - okAt;
    okAt = now;
    if (e->key.repeat || since < 400u) return;
    close_(doneAt ? PHONE_NOTHING : focus == B_TYPE ? PHONE_TYPE : focus == B_REMOVE ? PHONE_REMOVE : PHONE_NOTHING);
    return;
  }
  if (doneAt) return;
  if (k == SDLK_LEFT && focus > 0) focus--;
  else if (k == SDLK_RIGHT && focus < nButtons() - 1) focus++;
}

void phone_card_update(float dt) {
  if (is_open) {
    char text[PHONE_TEXT_MAX];
    Uint32 now = SDL_GetTicks();
    if (!doneAt && phone_link_take(text, sizeof text)) {
      int ok = card.save(text);
      printf("[phone] a text of %d characters: %s\n", (int)strlen(text), ok ? "saved" : "refused");
      fflush(stdout);
      memset(text, 0, sizeof text);
      phone_link_answer(ok);
      if (ok) doneAt = now ? now : 1; else said = SAY_REFUSED;
    }
    if (said == SAY_WAITING && phone_link_visited()) said = SAY_VISITED;
    if (doneAt ? now - doneAt > PC_DONE_MS : now - openedAt > PC_OPEN_MS) close_(PHONE_NOTHING);
  }
  anim = anim_spring(anim, is_open ? 1.0f : 0.0f, dt, NV_SPRING_SCREEN);
  if (!is_open && anim < 0.004f) anim = 0.0f;
  doneA = anim_ramp(doneA, doneAt ? 1.0f : 0.0f, dt, 320.0f);
  // One line at a time: the old one leaves before the new one comes.
  sayA = anim_ramp(sayA, said == saying ? 1.0f : 0.0f, dt, 160.0f);
  if (said != saying && sayA <= 0.0f) saying = said;
  if (anim_policy_reduced) saying = said;
  for (int i = 0; i < BUTTONS; i++) focusA[i] = anim_spring(focusA[i], i == focus ? 1.0f : 0.0f, dt, NV_SPRING_FOCUS);
}

static void pointAt(int i, int unused) { (void)unused; if (!doneAt) focus = i; }

// One numbered line; returns where the next thing goes, whatever the language needs.
static float step(int n, const char *s, float x, float y, float w, float a) {
  char num[4]; TxtLine l;
  snprintf(num, sizeof num, "%d", n);
  gfx_color((GfxRect){ x, y, 44, 44 }, 0.5f, 1, 1, 1, 0.12f * a);
  l = txt_line(TXT_BODY, num, 246, 247, 250, 255);
  txt_draw_alpha(l, x + (44.0f - l.w) * 0.5f, y + (44.0f - l.h) * 0.5f, a);
  return y + 3.0f + txt_block(TXT_CALLOUT, i18n(s), 240, 242, 247, x + 64.0f, y + 3.0f, w - 64.0f, 38.0f, a, 2);
}

void phone_card_draw(Uint32 now) {
  static const char *const SAY[] = {
    "Waiting for your phone…", "The page is open on your phone.",
    "That wasn't the whole thing. Copy it again and send it once more.", NULL };
  const float a = anim_smooth(anim), form = a * (1.0f - anim_smooth(doneA)), done = a * anim_smooth(doneA);
  float x = (NV_SCREEN_W - PC_W) * 0.5f, y = (NV_SCREEN_H - PC_H) * 0.5f + (1.0f - a) * 30.0f;
  float qx = x + PC_PAD, qy = y + PC_PAD, tx = qx + PC_QR + 60.0f, tw = x + PC_W - PC_PAD - tx, bx = tx, ty;
  TxtLine l;
  (void)now;
  if (anim < 0.01f) return;
  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0, 0, 0, 0, 0.68f * a);
  gfx_color((GfxRect){ x, y, PC_W, PC_H }, 28.0f / PC_H, 0.075f, 0.078f, 0.088f, a);   // as field.c

  if (form > 0.01f) {
    const char *line = saying == SAY_NOTICE ? card.notice : SAY[saying];
    // The code stays readable on its own light background, however dark the look is.
    gfx_color((GfxRect){ qx, qy, PC_QR, PC_QR }, 0.05f, 1, 1, 1, form);
    gfx_tex_aspect_current = 0.0f;
    gfx_rect((GfxRect){ qx + 8, qy + 8, PC_QR - 16, PC_QR - 16 }, tex, GFX_SNAP, 0, 0, 0, 0, 0, 0, 0, form);
    l = txt_line_cut(TXT_CAPTION2, shown, 170, 173, 183, 255, PC_QR);
    txt_draw_alpha(l, qx + (PC_QR - l.w) * 0.5f, qy + PC_QR + 18.0f, form);
    l = txt_line(TXT_TITLE3, i18n(card.title), 246, 248, 255, 255);
    txt_draw_alpha(l, tx, qy - 6.0f, form);
    ty = step(1, "Scan the code with your phone's camera.", tx, qy + 84.0f, tw, form) + 26.0f;
    ty = step(2, card.step2, tx, ty, tw, form) + 10.0f;
    ty += txt_block(TXT_CAPTION, i18n("Your phone has to be on the same Wi-Fi as this TV."), 160, 163, 173,
                    tx + 64.0f, ty, tw - 64.0f, 30.0f, form, 2) + 26.0f;
    if (line) {
      int warm = saying == SAY_REFUSED || saying == SAY_NOTICE;
      txt_block(TXT_BODY, i18n(line), warm ? 255 : 200, warm ? 196 : 203, warm ? 107 : 212,
                tx, ty, tw, 34.0f, form * anim_smooth(sayA), 3);
    }
  }
  if (done > 0.01f) {
    l = txt_line(TXT_TITLE2, i18n(card.saved), 246, 248, 255, 255);
    txt_draw_alpha(l, x + (PC_W - l.w) * 0.5f, y + PC_H * 0.5f - 74.0f, done);
    l = txt_line_cut(TXT_CALLOUT, i18n(card.savedMore), 176, 179, 189, 255, PC_W - PC_PAD * 2.0f);
    txt_draw_alpha(l, x + (PC_W - l.w) * 0.5f, y + PC_H * 0.5f + 14.0f, done);
  }

  for (int i = 0; i < nButtons(); i++) {
    const char *name = i == B_CLOSE ? "Close" : i == B_TYPE ? "Type it here instead" : card.remove;
    const float f = focusA[i], by = y + PC_H - PC_PAD - PC_BTN_H;
    TxtLine rest = txt_line(TXT_BODY, i18n(name), 236, 237, 241, 255), on = txt_line(TXT_BODY, i18n(name), 20, 20, 24, 255);
    const float w = rest.w + 56.0f;
    gfx_color((GfxRect){ bx, by, w, PC_BTN_H }, NV_RADIUS_PILL, 1, 1, 1, anim_mix(0.10f, 0.97f, f) * form);
    txt_draw_alpha(rest, bx + 28.0f, by + (PC_BTN_H - rest.h) * 0.5f, form * (1.0f - f));
    txt_draw_alpha(on, bx + 28.0f, by + (PC_BTN_H - on.h) * 0.5f, form * f);
    if (is_open && !doneAt) pointer_target(bx, by, w, PC_BTN_H, pointAt, NULL, i, 0);
    bx += w + 16.0f;
  }
}
