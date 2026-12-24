#include "trailer_player.h"
#include "anim.h"
#include "eyes.h"
#include "film_light.h"
#include "gfx.h"
#include "hero_art.h"
#include "lang.h"
#include "layout.h"
#include "player.h"
#include "pointer.h"
#include "settings.h"
#include "tex_cache.h"
#include "text.h"
#include "trailer.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define SIDE      96.0f
#define WIDE    1728.0f
#define BAR_Y   1010.0f        // the middle of the bar
#define BAR_H     10.0f
#define LINE_Y   946.0f        // the middle of the words over it
#define LOGO_W   260.0f
#define LOGO_H    64.0f
#define EYE_R     22.0f

#define STAYS_OPEN_MS 3500u    // when the trailer comes on
#define STAYS_KEY_MS  2600u    // after a key
#define STAYS_PLAY_MS 1100u    // playing again: the trailer is soon alone
#define STEP_SEC      5.0
#define REST_MS       450u     // the seek is sent this long after the last press

static char   name[160], logo[512];
static Uint32 until, before;             // the line stays up to here; the last step
static int    seeking, wasPaused;        // the trailer stands still while a place is chosen
static double target, from;
static Uint32 seekLast;
static float  kShown, kSeek, kPlay = 1.0f, kLook, kSound = 1.0f, kPos, vPos;

static void wake(Uint32 ms) {
  Uint32 to = SDL_GetTicks() + ms;
  if (!until || (Sint32)(to - until) > 0) until = to ? to : 1u;
}
static void land(void) {
  if (!seeking) return;
  seeking = 0;
  trailer_seek(target);
  if (!wasPaused) trailer_pause(0);
}

void trailer_player_open(const CatItem *c) {
  const char *l = c ? hero_art_logo_session(c) : NULL;
  if (c && (!l || !l[0])) l = c->logo;
  SDL_strlcpy(name, c ? c->title_text : "", sizeof name);
  SDL_strlcpy(logo, l ? l : "", sizeof logo);
  seeking = 0; until = 0;
  kShown = kSeek = kLook = vPos = 0.0f; kPlay = 1.0f; kSound = 1.0f;
  wake(STAYS_OPEN_MS);
}

static void toggle(void) {
  if (seeking) { land(); wake(STAYS_PLAY_MS); return; }
  trailer_pause(!trailer_paused());
  until = 0;
  wake(trailer_paused() ? STAYS_KEY_MS : STAYS_PLAY_MS);
}
static void seekTo(double sec) {
  double dur = trailer_duration();
  if (dur <= 1.0) return;
  if (!seeking) {
    seeking = 1; wasPaused = trailer_paused(); from = trailer_pos();
    if (!wasPaused) trailer_pause(1);
  }
  // Not onto the very end: it would close under the thumb.
  target = sec < 0.0 ? 0.0 : sec > dur - 2.0 ? fmax(0.0, dur - 2.0) : sec;
  seekLast = SDL_GetTicks();
}

int trailer_player_key(const SDL_Event *e) {
  SDL_Keycode k = e->key.keysym.sym;
  int ok = k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE || k == SDLK_PAUSE || k == SDLK_AUDIOPLAY;
  if (e->type != SDL_KEYDOWN || !trailer_image()) return 0;    // still loading: nothing to steer
  if (ok) { if (!e->key.repeat) toggle(); return 1; }
  wake(STAYS_KEY_MS);
  if (k == SDLK_LEFT || k == SDLK_RIGHT) {
    seekTo((seeking ? target : trailer_pos()) + (k == SDLK_LEFT ? -STEP_SEC : STEP_SEC));
    return 1;
  }
  if (trailer_key_sound(e)) return 1;
  if (k == SDLK_UP)   { trailer_set_sound(1); return 1; }
  if (k == SDLK_DOWN) { trailer_set_sound(0); return 1; }
  return 0;
}

void trailer_player_step(Uint32 now) {
  float dt = before ? anim_clamp((float)(now - before) / 1000.0f, 0.0f, 0.05f) : 0.016f;
  double dur, pos;
  int up;
  before = now;
  if (!trailer_full()) {              // it went back to its page, or closed
    if (seeking) { if (trailer_is_open()) land(); seeking = 0; }
    kShown = 0.0f;
    return;
  }
  // Still coming in: the time to read the line starts with the picture.
  if (kShown <= 0.0f && !trailer_image()) wake(STAYS_OPEN_MS);
  if (seeking && now - seekLast >= REST_MS) land();
  dur = trailer_duration(); pos = seeking ? target : trailer_pos();
  up = seeking || trailer_paused() || (until && (Sint32)(until - now) > 0);
  if (!up) until = 0;
  { float part = dur > 1.0 ? anim_clamp((float)(pos / dur), 0.0f, 1.0f) : 0.0f;
    if (kShown <= 0.01f) { kPos = part; vPos = 0.0f; }
    kPos = anim_spring2(&vPos, kPos, part, dt, 20.0f); }
  kShown = anim_spring(kShown, up ? 1.0f : 0.0f, dt, up ? 11.0f : 9.0f);
  if (!up && kShown < 0.004f) kShown = 0.0f;
  kSeek  = anim_spring(kSeek, seeking ? 1.0f : 0.0f, dt, 14.0f);
  kLook  = anim_spring(kLook, !seeking || target == from ? 0.0f : target > from ? 1.0f : -1.0f, dt, 14.0f);
  kPlay  = anim_spring(kPlay, (seeking ? wasPaused : trailer_paused()) ? 0.0f : 1.0f, dt, 16.0f);
  kSound = anim_spring(kSound, trailer_sound() ? 1.0f : 0.0f, dt, 14.0f);
}
int trailer_player_is_open(void) { return trailer_full() && kShown > 0.5f; }

// --- pointer -----------------------------------------------------------------

static void over(int a, int b)       { (void)a; (void)b; wake(STAYS_KEY_MS); }
static void clickScreen(int a, int b) { (void)a; (void)b; toggle(); }
static void clickBar(int a, int b) {
  (void)a; (void)b;
  seekTo(anim_clamp((pointer_x() - SIDE) / WIDE, 0.0f, 1.0f) * trailer_duration());
  land(); wake(STAYS_KEY_MS);
}
static void clickSound(int a, int b) { over(a, b); trailer_set_sound(!trailer_sound()); }

// --- drawing -----------------------------------------------------------------

static void clock_(char *d, size_t n, double sec) {
  int t = sec > 0.0 ? (int)(sec + 0.5) : 0;
  snprintf(d, n, "%d:%02d", t / 60, t % 60);
}
// Two texts in one place, the one that is true with the more ink.
static void either(const char *a, const char *b, float t, float x, const float rgb[3], float ink) {
  TxtLine la = film_line(TXT_DK_LABEL, a, 0), lb = film_line(TXT_DK_LABEL, b, 0);
  film_ink(la, x, LINE_Y - la.h * 0.5f, rgb, ink * anim_clamp(t * 2.0f - 1.0f, 0.0f, 1.0f));
  film_ink(lb, x, LINE_Y - lb.h * 0.5f, rgb, ink * anim_clamp(1.0f - t * 2.0f, 0.0f, 1.0f));
}

static void drawName(float a) {
  GLuint t = logo[0] ? tex_get_larg_any(logo, LOGO_W) : 0;
  float x = SIDE, w;
  if (t) {
    float ar = tex_aspect(logo), h;
    w = LOGO_W; h = ar > 0.0f ? w / ar : LOGO_H;
    if (h > LOGO_H) { h = LOGO_H; w = h * ar; }
    gfx_tex_aspect_current = 0;
    gfx_rect((GfxRect){ x, LINE_Y - h * 0.5f, w, h }, t, tex_brand_dark(logo) ? GFX_BRAND : GFX_TEXT, 0, 0, 0, 0, 1, 1, 1, a);
  } else {
    TxtLine l = film_line(TXT_DK_CARD, name, 900.0f);
    film_ink(l, x, LINE_Y - l.h * 0.5f, FILM_WHITE, a);
    w = (float)l.w;
  }
  either(i18n("Trailer"), i18n("Paused"), kPlay, w > 0.0f ? x + w + 26.0f : x, film_light(FILM_LIT), a);
}
// The time on the right, and before it what the arrow does to the sound.
static void drawRight(double pos, double dur, float a) {
  float x = SIDE + WIDE;
  if (dur > 1.0) {
    char at[16], all[24];
    TxtLine l;
    float wide;
    clock_(at, sizeof at, dur);
    snprintf(all, sizeof all, " / %s", at);
    wide = (float)film_line(TXT_DK_LABEL, at, 0).w;      // the longest it gets: nothing moves as it counts
    clock_(at, sizeof at, pos);
    l = film_line(TXT_DK_LABEL, all, 0); x -= l.w;
    film_ink(l, x, LINE_Y - l.h * 0.5f, FILM_SOFT, a);
    l = film_line(TXT_DK_LABEL, at, 0);
    film_ink(l, x - l.w, LINE_Y - l.h * 0.5f, FILM_WHITE, a);
    x -= wide + 44.0f;
  }
  if (trailer_sound_available()) {
    const char *down = i18n("Mute"), *up = i18n("Sound");
    float wd = (float)film_line(TXT_DK_LABEL, down, 0).w, wu = (float)film_line(TXT_DK_LABEL, up, 0).w;
    float on = anim_clamp(kSound * 2.0f - 1.0f, 0.0f, 1.0f) * a, off = anim_clamp(1.0f - kSound * 2.0f, 0.0f, 1.0f) * a;
    float w = wd > wu ? wd : wu, right = x;
    GfxRect ic;
    x -= w;
    either(down, up, kSound, x, FILM_WHITE, a);
    ic = (GfxRect){ x - 32.0f, LINE_Y - 12.0f, 24.0f, 24.0f };
    gfx_icon(ic, "plr_chevron-down", 1, 1, 1, 0.8f * on);
    gfx_icon(ic, "plr_chevron-up", 1, 1, 1, 0.8f * off);
    ic = (GfxRect){ x - 74.0f, LINE_Y - 16.0f, 32.0f, 32.0f };
    gfx_icon(ic, "plr_volume-2", 1, 1, 1, on);
    gfx_icon(ic, "plr_volume-x", 1, 1, 1, off);
    if (pointer_active()) pointer_target(ic.x - 14.0f, LINE_Y - 34.0f, right - ic.x + 28.0f, 60.0f, over, clickSound, 0, 0);
  }
}
static void drawBar(double dur, float a) {
  const float *lit = film_light(FILM_LIT);
  float h = BAR_H + 6.0f * kSeek, s = 1.0f + 0.2f * kSeek, at = SIDE + WIDE * kPos;
  float x = anim_clamp(at, SIDE + EYE_R, SIDE + WIDE - EYE_R), g = 21.0f * s;
  GfxRect r = { SIDE, BAR_Y - h * 0.5f, WIDE, h }, played = { SIDE, r.y, x - SIDE, h };
  int eye = eyes_quiet();
  float ink = eye ? 1.0f : 0.04f;
  GfxRect icon = { x + (eye ? 5.0f : 0.0f) * kLook * s - g * 0.5f, BAR_Y - g * 0.5f, g, g };
  if (dur <= 1.0) return;
  gfx_color(r, 0.5f, 1, 1, 1, 0.26f * a);
  film_glow(played, h * 0.5f, 22.0f, 0.35f * a);
  gfx_color(played, 0.5f, lit[0], lit[1], lit[2], a);
  gfx_film_eye(x, BAR_Y, EYE_R * s, kLook, (float)eye, a);
  gfx_icon(icon, "plr_pause_fill", ink, ink, ink, a * kPlay);
  gfx_icon(icon, "plr_play_fill", ink, ink, ink, a * (1.0f - kPlay));
  if (pointer_active()) pointer_target(SIDE, BAR_Y - 28.0f, WIDE, 56.0f, over, clickBar, 0, 0);
}

void trailer_player_draw(float a) {
  double dur = trailer_duration();
  float accent[3];
  if (!trailer_full() || a <= 0.01f) return;
  if (pointer_active()) {
    pointer_layer();
    pointer_target(0, 0, NV_SCREEN_W, NV_SCREEN_H, over, clickScreen, 0, 0);
  }
  a *= anim_smooth(kShown);
  if (a <= 0.003f) return;
  settings_accent(&accent[0], &accent[1], &accent[2]);
  film_light_lend(accent);            // the title's own color, as on its page
  gfx_rect((GfxRect){ 0, NV_SCREEN_H - 300.0f, NV_SCREEN_W, 300.0f }, 0, GFX_FILM_VEIL, 0.64f, 0, 0, 0, 0, 0, 0, 0.92f * a);
  drawBar(dur, a);
  drawName(a);
  drawRight(seeking ? target : trailer_pos(), dur, a);
  film_light_back();
  gfx_multiply((GfxRect){ 0, LINE_Y - 60.0f, NV_SCREEN_W, NV_SCREEN_H - LINE_Y + 60.0f }, 1.0f - (1.0f - player_hdr_dim()) * a);
}
