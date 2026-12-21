// The program reminder notice — see guide_reminder.h.
#include "guide_reminder.h"
#include "reminder.h"
#include "profiles.h"
#include "player.h"
#include "settings.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "lang.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

// 0 = nothing; 1 = card with buttons; 2 = short notice.
static int    mode, lastMode;
static Uint32 since, ultChecked;
static float  anim;
static int    focus;                 // 0 = Assistir, 1 = Dispensar
static int    swallowOkUp;
static char   aChannel[80], aName[120], aTitle[120], aBase[600], aText[300];
static int    pedWatch;

static int seeingChannel(const char *id) {
  return id[0] && !strcmp(player_id_channel(), id) &&
         (player_is_open() || player_mini_active());
}

static void open_(int m, Uint32 now) {
  mode = lastMode = m; since = now; focus = 0;
}

void glem_notice_short(const char *text) {
  snprintf(aText, sizeof aText, "%s", text ? text : "");
  aChannel[0] = 0;
  open_(2, SDL_GetTicks());
}

void glem_test_card(const char *title_text, const char *channel, int short_) {
  snprintf(aTitle, sizeof aTitle, "%s", title_text);
  snprintf(aName, sizeof aName, "%s", channel);
  snprintf(aText, sizeof aText, i18n("%s starts now on %s"), aTitle, aName);
  aChannel[0] = 0;
  open_(short_ ? 2 : 1, SDL_GetTicks());
  anim = 1.0f;
}

int glem_card_is_open(void) { return mode == 1; }

void glem_step(float dt, Uint32 now) {
  if (mode && now - since > (mode == 1 ? GLEM_CARD_MS : GLEM_SHORT_MS)) mode = 0;
  anim = anim_spring(anim, mode ? 1.0f : 0.0f, dt, NV_SPRING_SCREEN);
  // Profile switched: the list is the new profile's.
  if (reminder_profile() != profiles_active()) reminder_load(profiles_active());
  // Once per second, and that's it.
  if (ultChecked && now - ultChecked < 1000u) return;
  ultChecked = now ? now : 1;
  if (!reminder_n()) return;
  { time_t t = time(NULL);
    int i;
    reminder_prune(t);
    if (mode == 1) return;   // one card at a time; the next one waits
    i = reminder_expired(t);
    if (i >= 0) {
      const Reminder *l = reminder_item(i);
      snprintf(aChannel, sizeof aChannel, "%s", l->channel);
      snprintf(aName, sizeof aName, "%s", l->name_str);
      snprintf(aTitle, sizeof aTitle, "%s", l->title_text);
      snprintf(aBase, sizeof aBase, "%s", l->base);
      snprintf(aText, sizeof aText, i18n("%s starts now on %s"), aTitle, aName);
      reminder_mark_notified(i);
      open_(seeingChannel(aChannel) ? 2 : 1, now);
      printf("[reminder] notice: %s (%s)\n", aTitle, seeingChannel(aChannel) ? "already on the channel" : "card");
      fflush(stdout);
    } }
}

int glem_event(const SDL_Event *e) {
  SDL_Keycode k;
  if (e->type == SDL_KEYUP) {
    k = e->key.keysym.sym;
    if (swallowOkUp && (k == SDLK_RETURN || k == SDLK_KP_ENTER)) { swallowOkUp = 0; return 1; }
    return 0;
  }
  if (mode != 1 || e->type != SDL_KEYDOWN) return 0;
  k = e->key.keysym.sym;
  if (k == SDLK_LEFT || k == SDLK_RIGHT) { focus = !focus; since = SDL_GetTicks(); return 1; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    swallowOkUp = 1;
    if (focus == 0) pedWatch = 1;
    mode = 0;
    return 1;
  }
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
    mode = 0;
    return 1;
  }
  return 0;
}

int glem_asked_watch(char *id, size_t size, char *name_str, size_t sizeName,
                        char *base, size_t sizeBase) {
  if (!pedWatch || !aChannel[0]) { pedWatch = 0; return 0; }
  pedWatch = 0;
  snprintf(id, size, "%s", aChannel);
  snprintf(name_str, sizeName, "%s", aName);
  snprintf(base, sizeBase, "%s", aBase);
  return 1;
}

// Card action pill: filled in the accent color with dark text when focused
// (the app's pill language), translucent glass at rest.
static float button(const char *rot, float x, float y, int f, float a) {
  float ar, ag, ab;
  int tf = settings_ink_focus();
  TxtLine t = f ? txt_line(TXT_PG_LABEL, rot, tf, tf, tf, 255)
                 : txt_line(TXT_PG_LABEL, rot, 230, 231, 236, 255);
  GfxRect r = { x, y, (float)t.w + 40.0f, 44.0f };
  settings_accent(&ar, &ag, &ab);
  if (f) gfx_color(r, 0.5f, ar, ag, ab, a);
  else   gfx_color(r, 0.5f, 1, 1, 1, 0.10f * a);
  txt_draw_alpha(t, r.x + 20.0f, r.y + (r.h - (float)t.h) * 0.5f, a);
  return r.w;
}

void glem_draw(Uint32 now) {
  float a = anim, ar, ag, ab;
  (void)now;
  if (a < 0.01f) return;
  settings_accent(&ar, &ag, &ab);
  if ((mode ? mode : lastMode) == 2) {
    // SHORT NOTICE: a pill at the top, bell + phrase.
    TxtLine t = txt_line_cut(TXT_BODY, aText, 240, 241, 246, 255, 900.0f);
    float w = (float)t.w + 96.0f, h = 60.0f;
    GfxRect r = { NV_SCREEN_W - NV_MARGIN_X - w, 44.0f - 16.0f * (1.0f - a), w, h };
    gfx_color(r, 0.5f, 0.055f, 0.058f, 0.068f, 0.96f * a);
    gfx_icon((GfxRect){ r.x + 24.0f, r.y + (h - 28.0f) * 0.5f, 28.0f, 28.0f }, "sino",
              ar, ag, ab, a);
    txt_draw_alpha(t, r.x + 68.0f, r.y + (h - (float)t.h) * 0.5f, a);
    return;
  }
  { const float W = 680.0f, H = 212.0f;
    GfxRect r = { NV_SCREEN_W - NV_MARGIN_X - W, 44.0f - 20.0f * (1.0f - a), W, H };
    float x = r.x + 32.0f, y = r.y + 26.0f;
    float left2 = 1.0f - (float)(SDL_GetTicks() - since) / (float)GLEM_CARD_MS;
    // A diffuse light in the accent color behind it: the card catches the eye
    // without needing to blink.
    gfx_rect((GfxRect){ r.x - 40.0f, r.y - 40.0f, r.w + 80.0f, r.h + 80.0f }, 0, GFX_SHADOW,
             1.0f, 0, 0, 0.5f, ar, ag, ab, 0.16f * a);
    gfx_color(r, 24.0f / H, 0.055f, 0.058f, 0.068f, 0.98f * a);
    gfx_icon((GfxRect){ x, y + 2.0f, 34.0f, 34.0f }, "sino", ar, ag, ab, a);
    { TxtLine c = txt_line(TXT_PG_LABEL, i18n("Starting now"), 160, 163, 172, 255);
      txt_draw_alpha(c, x + 50.0f, y + 2.0f + (34.0f - (float)c.h) * 0.5f, a); }
    y += 50.0f;
    txt_block(TXT_CW_TITLE, aText, 244, 245, 250, x, y, W - 64.0f, 34.0f, a, 2);
    y = r.y + H - 70.0f;
    { float bx = x;
      bx += button(i18n("Watch"), bx, y, focus == 0, a) + 12.0f;
      button(i18n("Dismiss"), bx, y, focus == 1, a); }
    // The time left before the card disappears, in a thin line at the bottom.
    if (left2 > 0.0f)
      gfx_color((GfxRect){ r.x + 24.0f, r.y + H - 10.0f, (W - 48.0f) * left2, 3.0f }, 0.5f,
              ar, ag, ab, 0.55f * a); }
}
