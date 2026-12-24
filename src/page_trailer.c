#include "page_trailer.h"
#include <stdio.h>
#include <string.h>
#include "anim.h"
#include "gfx.h"
#include "layout.h"
#include "opening.h"
#include "screensaver.h"
#include "settings.h"
#include "trailer.h"
#include "trailer_player.h"
#include "trailer_apple.h"
#include "trailer_imdb.h"
#include "trailer_source.h"

#define PT_FULL_MS  320.0f   // the page leaving the video, and coming back over it
#define PT_LEAVE_MS 260.0f   // the picture coming back over a trailer that is left

typedef struct { char imdb[64], kind[12], title[128], meta[160]; } Title;
static Title  want, now_;              // asked for this frame; the one being worked on
static int    wanted, resting;
static Uint32 since, preparesUntil;    // since when it is on the screen; the open one's deadline
static int    tried, source, appleFailed;
static int    mine;                    // the open trailer was opened here
static int    leaving;                 // it is being covered, then it closes
static float  fade;                    // 0 = the picture, 1 = the video
enum { PT_NO, PT_FULL, PT_BACK };
static int    phase, soundWas;
static float  fullA;                   // how much of the page is off the video

static const GfxRect SCREEN = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };

void page_trailer_want(const char *imdb, const char *kind, const char *title, const char *meta, int rests) {
  wanted = imdb && imdb[0];
  resting = rests;
  if (!wanted) return;
  snprintf(want.imdb, sizeof want.imdb, "%s", imdb);
  snprintf(want.kind, sizeof want.kind, "%s", kind ? kind : "");
  snprintf(want.title, sizeof want.title, "%s", title ? title : "");
  snprintf(want.meta, sizeof want.meta, "%s", meta ? meta : "");
}

static int askImdb(void) {
  return (!trailer_source_tizen() || trailer_source_imdb_tizen()) && trailer_source_imdb_mute();
}

static void shut(const char *because) {
  if (mine && trailer_is_open()) {
    printf("[trailer] page: %s, closes the trailer %s\n", because, trailer_playing() ? "playing" : "not playing");
    fflush(stdout);
    trailer_close();
  }
  mine = leaving = 0;
  fade = fullA = 0.0f; phase = PT_NO;
  preparesUntil = 0;
}
void page_trailer_close(void) { shut("the page is left"); now_.imdb[0] = 0; }

static void openIt(Uint32 now) {
  TrailerCandidates c;
  TrailerDecision d;
  const char *u = NULL;
  int which = 0, late = now - since >= NV_TRAILER_HERO_MAX_WAIT_MS;
  memset(&c, 0, sizeof c);
  c.apple = trailer_apple_url(now_.imdb);
  c.appleAnswered = trailer_apple_answered(now_.imdb) || late;
  c.appleFailed = appleFailed;
  c.imdbAnswered = 1;
  if (askImdb()) {
    c.imdb = trailer_imdb_url(now_.imdb, NULL);
    c.imdbAnswered = trailer_imdb_answered(now_.imdb) || late;
  }
  c.youtubeAnswered = 1;                 // never behind a page
  d = trailer_source_choose(trailer_source_setting(), trailer_source_tizen(), &c, &u, &which);
  if (d == TRF_WAIT && !late) return;
  tried = 1;
  if (d != TRF_OPENS || !u) {
    printf("[trailer] page: no source for %s, the picture stays\n", now_.imdb);
    fflush(stdout);
    return;
  }
  source = which;
  preparesUntil = now + NV_TRAILER_HERO_PREPARES_MS;
  trailer_open(u, SCREEN, 0, 0);
  mine = trailer_is_open();
  if (!mine && which == TRF_APPLE) { appleFailed = 1; tried = 0; }
}

// It did not play: one more try, with what comes after Apple.
static void nextSource(const char *because) {
  shut(because);
  if (source == TRF_APPLE && !appleFailed) { appleFailed = 1; tried = 0; }
}

// Whose trailer it is, for its player: the name and the logo the page shows.
static void sayWhose(void) {
  static CatItem c;
  memset(&c, 0, sizeof c);
  snprintf(c.imdb, sizeof c.imdb, "%s", now_.imdb);
  snprintf(c.kind, sizeof c.kind, "%.7s", now_.kind);
  snprintf(c.title_text, sizeof c.title_text, "%s", now_.title);
  if (!strncmp(c.imdb, "tt", 2))
    snprintf(c.logo, sizeof c.logo, "https://images.metahub.space/logo/medium/%.15s/img", c.imdb);
  trailer_player_open(&c);
}

static void fullStep(float dt) {
  if (phase == PT_FULL && (!trailer_is_open() || (!trailer_swapping() && !trailer_playing()))) {
    phase = PT_BACK;                     // it ended: the page comes back with its picture
    if (!trailer_is_open()) { mine = 0; fade = 0.0f; }
  }
  if (phase == PT_FULL) {
    // The plane is empty while the sound is swapped: the page, not black.
    if (trailer_swapping() || !trailer_image()) fullA = 0.0f;
    else fullA = anim_ramp(fullA, 1.0f, dt, PT_FULL_MS);
  } else {
    fullA = anim_ramp(fullA, 0.0f, dt, PT_FULL_MS);
    if (fullA <= 0.0f) {
      phase = PT_NO;
      if (trailer_is_open()) {
        char u[1024];
        snprintf(u, sizeof u, "%s", trailer_source());
        trailer_open(u, trailer_rect_box(), soundWas, 0);
      }
    }
  }
}

void page_trailer_step(int front, int light, float dt, Uint32 now) {
  int on = wanted && resting >= 0 && front && settings_trailer_hero() && !screensaver_active();
  int same = wanted && !strcmp(want.imdb, now_.imdb);
  wanted = 0;                            // to be said again next frame
  if (!trailer_supported()) return;
  if (mine && !trailer_is_open()) {      // it ended, or it gave an error
    if (trailer_failed() && !phase) nextSource("an error");
    else if (!phase) { mine = leaving = 0; fade = 0.0f; preparesUntil = 0; }
  }
  if (!on && !(same && (light || (front && resting < 0)))) {
    if (mine || now_.imdb[0]) shut("something else is on the screen");
    now_.imdb[0] = 0;
    return;
  }
  if (phase) {
    fullStep(dt);
    // The picture is back once nobody sees the page: it returns with it, over the video.
    if (fullA >= 1.0f || trailer_swapping() || !trailer_image()) fade = 0.0f;
    if (phase) return;
  }
  if (!on || !same) {
    // Another title, or something light over the page: the picture comes back over the video first.
    if (mine) leaving = 1;
    if (on && !leaving) {
      now_ = want;
      since = now; tried = source = appleFailed = 0;
      trailer_apple_request(now_.imdb, now_.title, now_.meta, !strcmp(now_.kind, "series"));
      if (askImdb()) trailer_imdb_request_kind(now_.imdb, !strcmp(now_.kind, "series"));
    } else if (!on && !mine) { since = now; tried = 0; }   // back from there it starts over
  } else if (mine && !trailer_playing() && preparesUntil && (Sint32)(now - preparesUntil) >= 0)
    nextSource("nothing played in time");
  if (leaving) {
    fade = anim_ramp(fade, 0.0f, dt, PT_LEAVE_MS);
    if (trailer_swapping() || !trailer_image()) fade = 0.0f;
    if (fade <= 0.0f) { shut("another title"); now_.imdb[0] = 0; }
    return;
  }
  if (on && same && !mine && !tried && resting > 0 && !opening_busy() && !trailer_is_open() &&
      now - since >= NV_TRAILER_HERO_WAIT_MS) openIt(now);
  if (trailer_swapping()) fade = 0.0f;
  fade = anim_spring(fade, mine && trailer_is_open() && !trailer_full() && trailer_image() ? 1.0f : 0.0f, dt, NV_SPRING_SCROLL);
}

int page_trailer_event(const SDL_Event *e) {
  SDL_Keycode k = e->key.keysym.sym;
  int sc = e->key.keysym.scancode;
  if (e->type != SDL_KEYDOWN && e->type != SDL_KEYUP) return 0;
  if (phase) {                           // the page has no keys while it is off the screen
    if (e->type != SDL_KEYDOWN || phase != PT_FULL) return 1;
    if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE || k == SDLK_DELETE || sc == NV_SCANCODE_BACK)
      phase = PT_BACK;
    else trailer_event(e);
    return 1;
  }
  if (!mine || leaving || e->type != SDL_KEYDOWN || !trailer_is_open()) return 0;
  if (sc == NV_SCANCODE_CH_UP || k == SDLK_PAGEUP) {
    char u[1024];
    if (e->key.repeat || !trailer_image()) return 1;
    snprintf(u, sizeof u, "%s", trailer_source());
    if (!u[0]) return 1;
    soundWas = trailer_sound();
    sayWhose();
    trailer_open(u, trailer_rect_box(), 1, 1);   // the same place: the video plane does not move
    phase = PT_FULL; fullA = 0.0f;
    printf("[trailer] page: fullscreen\n"); fflush(stdout);
    return 1;
  }
  if (sc == NV_SCANCODE_CH_DOWN || k == SDLK_PAGEDOWN) {
    if (!e->key.repeat && trailer_sound_available()) trailer_set_sound(!trailer_sound());
    return 1;
  }
  return trailer_key_sound(e);
}

float page_trailer_draw(void) {
  float a = fade > 0.005f && mine ? fade : 0.0f;
  if (a <= 0.0f) return 1.0f;
  gfx_hole(SCREEN);
  // The texts and the row are over the video: it gets the picture's shade.
  gfx_rect(SCREEN, 0, GFX_HERO_FULL, 0, 1.0f, 1.0f, 0, 0, 0, 0, a);
  return 1.0f - a;
}

void page_trailer_draw_over(void) {
  float p = anim_smooth(fullA);
  if (!phase) return;
  gfx_hole_fade(SCREEN, 0.0f, p);
  trailer_player_draw(p);
}
