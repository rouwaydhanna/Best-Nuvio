// See telemetry.h. Same mold as the news card (whatsnew134.c): one
// page, ramp entry, mark in a file so it does not ask again.
#include "telemetry.h"
#include "data.h"
#include "settings.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "lang.h"
#include <stdio.h>
#include <stdlib.h>

#define TL_FILE  "telemetria-perguntado.txt"
#define TL_W    1180.0f
#define TL_H     520.0f
#define TL_X    ((NV_SCREEN_W - TL_W) * 0.5f)
#define TL_Y    ((NV_SCREEN_H - TL_H) * 0.5f)
#define TL_PAD    64.0f
#define TL_OPEN_MS  280.0f
#define TL_CLOSE_MS 160.0f

static int   is_open, decided;
static float entry;

int telemetry_is_open(void) { return is_open; }

void telemetry_first_turn(void) {
#ifndef __EMSCRIPTEN__
  decided = 1;   // Tizen only
  return;
#else
  char *s;
  if (decided) return;
  decided = 1;
  s = data_read(TL_FILE);
  if (s) { free(s); return; }
  is_open = 1; entry = 0.0f;
#endif
}

static void close_(int yes) {
  is_open = 0;
  settings_set_send_auto(yes);
  data_write(TL_FILE, yes ? "1\n" : "0\n");   /* mark, not screen text */
  printf("[telemetry] automatic send: %s\n", yes ? "on" : "off");
  fflush(stdout);
}

void telemetry_event(const SDL_Event *e) {
  SDL_Keycode k;
  if (!is_open || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) { close_(1); return; }
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) { close_(0); return; }
}

void telemetry_update(float dt, Uint32 now) {
  (void)now;
  if (!is_open && entry < 0.002f) { entry = 0.0f; return; }
  if (settings_animations_reduced()) { entry = is_open ? 1.0f : 0.0f; return; }
  entry = anim_ramp(entry, is_open ? 1.0f : 0.0f, dt,
                       is_open ? TL_OPEN_MS : TL_CLOSE_MS);
}

void telemetry_draw(Uint32 now) {
  float a = anim_smooth(entry), dy, x, y;
  (void)now;
  if (entry < 0.002f) return;
  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0.0f, 0, 0, 0, 0.72f * entry);
  dy = (1.0f - a) * 36.0f;
  { GfxRect p = { TL_X, TL_Y + dy, TL_W, TL_H };
    gfx_color(p, 0.030f, 0.075f, 0.078f, 0.088f, 0.98f * a); }
  x = TL_X + TL_PAD; y = TL_Y + dy + TL_PAD;
  { TxtLine t = txt_line(TXT_CAPTION2, i18n("SAMSUNG"), 150, 154, 165, 255);
    txt_draw_alpha(t, x, y, a * 0.92f); y += 34.0f; }
  { TxtLine t = txt_line_cut(TXT_TITLE3, i18n("Help make the app smooth on Samsung"),
                                 246, 247, 252, 255, TL_W - TL_PAD * 2);
    txt_draw_alpha(t, x, y, a); y += 76.0f; }
  y += txt_block(TXT_BODY,
        i18n("On Samsung TVs there are still freezes that only show up in the app's log. If you allow it, the app uploads that log by itself: the previous session's when it opens, and this one's every minute. No passwords or keys go — only what the app did and how long it took. You can turn it off any time in Settings › About › Send logs automatically."),
        200, 203, 210, x, y, TL_W - TL_PAD * 2, 34.0f, a, 6);
  // Footer: OK = yes, in the highlight color; Back = not now.
  { float by = TL_Y + dy + TL_H - TL_PAD - 64.0f, fr, fg, fb, ti;
    ti = settings_accent_ink(&fr, &fg, &fb);
    { int c = (int)(ti * 255.0f + 0.5f);
      TxtLine t = txt_line(TXT_CALLOUT, i18n("OK   Yes, send them"), c, c, c, 255);
      GfxRect b = { x, by, (float)t.w + 64.0f, 64.0f };
      gfx_color(b, NV_RADIUS_PILL, fr, fg, fb, a);
      txt_draw_alpha(t, b.x + 32.0f, b.y + (64.0f - (float)t.h) * 0.5f, a);
      { TxtLine n = txt_line(TXT_CALLOUT, i18n("Back   Not now"), 200, 203, 210, 255);
        txt_draw_alpha(n, b.x + b.w + 40.0f, by + (64.0f - (float)n.h) * 0.5f, a * 0.9f); } } }
}
