// See nord_down.h.
#include "nord_down.h"
#include "nord.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "lang.h"
#include "pointer.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

#define DC_W     1000.0f
#define DC_H      470.0f
#define DC_PAD     56.0f
#define DC_BTN_H   64.0f
#define WAIT_MS   4000u     // a hiccup is not worth a card

enum { B_AGAIN, B_WITHOUT, B_CLOSE, BUTTONS };

static int      is_open, focus, lastWhy, trying, told, wasShut;
static unsigned shutAt, upsSeen;
static long     shutWhen;          // names the alert: the next time is another one
static Uint32   okAt;
static float    anim, tryA, focusA[BUTTONS];

int nord_down_is_open(void) { return is_open; }
void nord_down_open(void) {
  if (is_open) return;
  is_open = 1; focus = B_AGAIN; okAt = SDL_GetTicks();
  memset(focusA, 0, sizeof focusA); focusA[B_AGAIN] = 1.0f;
}

int nord_down_step(float dt, unsigned now, int quiet) {
  int why = 0, back = 0;
  const int state = nord_all_state(&why);
  const unsigned ups = nord_all_ups();
  trying = state == NORD_LOOKS;
  if (state == NORD_DOWN) {
    if (why) lastWhy = why;
    if (!shutAt) { shutAt = now ? now : 1; shutWhen = (long)time(NULL); told = 0; }
    wasShut = 1;
    if (!told && !quiet && now - shutAt > WAIT_MS) { told = 1; nord_down_open(); }
  } else if (state != NORD_LOOKS) { shutAt = 0; is_open = 0; }   // up, switched off, or left out
  if (ups != upsSeen) { upsSeen = ups; back = wasShut; wasShut = 0; }
  anim = anim_spring(anim, is_open ? 1.0f : 0.0f, dt, NV_SPRING_SCREEN);
  if (!is_open && anim < 0.004f) anim = 0.0f;
  tryA = anim_ramp(tryA, trying ? 1.0f : 0.0f, dt, 200.0f);
  for (int i = 0; i < BUTTONS; i++) focusA[i] = anim_spring(focusA[i], i == focus ? 1.0f : 0.0f, dt, NV_SPRING_FOCUS);
  return back;
}

int nord_down_event(const SDL_Event *e) {
  SDL_Keycode k;
  if (!is_open) return 0;
  if (e->type != SDL_KEYDOWN) return e->type == SDL_KEYUP;
  k = e->key.keysym.sym;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE) is_open = 0;
  else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    // It can open under a thumb that is already pressing something else.
    Uint32 now = SDL_GetTicks(), since = now - okAt;
    okAt = now;
    if (e->key.repeat || since < 600u) return 1;
    if (focus == B_AGAIN) nord_all_again();
    else if (focus == B_WITHOUT) nord_all_pause();
    else is_open = 0;
  }
  else if (k == SDLK_LEFT && focus > 0) focus--;
  else if (k == SDLK_RIGHT && focus < BUTTONS - 1) focus++;
  return 1;
}

static const char *titleOf(int why) {
  return why == NORD_REFUSED ? "NordVPN doesn't take the login" : why == NORD_NO_LOGIN ? "There is no NordVPN login" :
         why == NORD_CANT ? "This TV can't use NordVPN" : why == NORD_NO_INTERNET ? "The TV is offline" : "NordVPN isn't answering";
}
static const char *textOf(int why) {
  return why == NORD_REFUSED || why == NORD_NO_LOGIN ?
           "Everything goes through NordVPN, so Roroflix sends nothing now. The login is in Settings > This TV > NordVPN." :
         why == NORD_CANT ? "Everything should go through NordVPN, so Roroflix sends nothing now. Settings > This TV > Send log says why it can't." :
         why == NORD_NO_INTERNET ? "Nothing gets out, with or without NordVPN. Roroflix goes on by itself when the TV is online again." :
           "Everything goes through NordVPN, so Roroflix sends nothing now. It goes on by itself when NordVPN answers again.";
}
static void pointAt(int i, int unused) { (void)unused; focus = i; }

void nord_down_draw(void) {
  static const char *const WORD[BUTTONS] = { "Try again", "Continue without NordVPN", "Close" };
  const float a = anim_smooth(anim), x = (NV_SCREEN_W - DC_W) * 0.5f, y = (NV_SCREEN_H - DC_H) * 0.5f + (1.0f - a) * 30.0f;
  const float tx = x + DC_PAD, tw = DC_W - 2 * DC_PAD, by = y + DC_H - DC_PAD - DC_BTN_H;
  float bx = tx;
  TxtLine l;
  if (anim < 0.01f) return;
  if (is_open) pointer_layer();
  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0, 0, 0, 0, 0.68f * a);
  gfx_color((GfxRect){ x, y, DC_W, DC_H }, 28.0f / DC_H, 0.075f, 0.078f, 0.088f, a);   // as phone_card.c
  l = txt_line(TXT_TITLE3, i18n(titleOf(lastWhy)), 246, 248, 255, 255);
  txt_draw_alpha(l, tx, y + DC_PAD - 6.0f, a * (1.0f - tryA));
  l = txt_line(TXT_TITLE3, i18n("Trying NordVPN\xE2\x80\xA6"), 246, 248, 255, 255);
  txt_draw_alpha(l, tx, y + DC_PAD - 6.0f, a * tryA);
  txt_block(TXT_BODY, i18n(textOf(lastWhy)), 200, 203, 212, tx, y + DC_PAD + 62.0f, tw, 36.0f, a, 3);
  txt_block(TXT_BODY, i18n("Without NordVPN, your internet provider and the services see your home connection again, until you next start Roroflix."),
            200, 203, 212, tx, y + DC_PAD + 62.0f + 94.0f, tw, 36.0f, a, 3);
  for (int i = 0; i < BUTTONS; i++) {
    const float on = focusA[i];
    TxtLine rest = txt_line(TXT_BODY, i18n(WORD[i]), 236, 237, 241, 255), lit = txt_line(TXT_BODY, i18n(WORD[i]), 20, 20, 24, 255);
    const float w = rest.w + 56.0f;
    gfx_color((GfxRect){ bx, by, w, DC_BTN_H }, NV_RADIUS_PILL, 1, 1, 1, anim_mix(0.10f, 0.97f, on) * a);
    txt_draw_alpha(rest, bx + (w - rest.w) * 0.5f, by + (DC_BTN_H - rest.h) * 0.5f, a * (1.0f - on));
    txt_draw_alpha(lit, bx + (w - lit.w) * 0.5f, by + (DC_BTN_H - lit.h) * 0.5f, a * on);
    if (is_open) pointer_target(bx, by, w, DC_BTN_H, pointAt, NULL, i, 0);
    bx += w + 16.0f;
  }
}

// ---------------------------------------------------------------- the alert
int nord_down_notice(char *id, unsigned nId, char *title, unsigned nTitle, char *text, unsigned nText) {
  int why = 0;
  if (nord_all_paused()) {
    snprintf(id, nId, "nord:without:%ld", shutWhen);
    snprintf(title, nTitle, "%s", i18n("Roroflix runs without NordVPN"));
    snprintf(text, nText, "%s", i18n("As you chose, until you next start it."));
    return 1;
  }
  if (nord_all_state(&why) != NORD_DOWN || !shutAt || (long)time(NULL) - shutWhen < 4) return 0;
  snprintf(id, nId, "nord:down:%ld", shutWhen);
  snprintf(title, nTitle, "%s", i18n(titleOf(why)));
  snprintf(text, nText, "%s", i18n(textOf(why)));
  return 1;
}
const char *nord_down_action(void) { return nord_all_paused() ? "Use NordVPN again" : nord_all_state(NULL) == NORD_DOWN ? "See options" : NULL; }
void nord_down_act(void) { if (nord_all_paused()) nord_all_again(); else if (nord_all_state(NULL) == NORD_DOWN) nord_down_open(); }
