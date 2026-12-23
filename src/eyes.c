#include "eyes.h"
#include "anim.h"
#include "layout.h"
#include "settings.h"
#include <math.h>
#include <stdlib.h>
#include <sys/time.h>
#include <time.h>

#define MENU_R    19.0f
#define MENU_GAP   5.0f
#define MENU_ROOM 116.0f      // both eyes and the space up to the first word
#define YOU_MS    6000u       // no key for this long: they look at the person
#define SLEEPY_MS 25000u      // and for this long: the lids come down
#define BELL_MS   1500u
#define NUDGE_MS  240u        // they lead in the direction of the key for a moment
#define AWAY_MS   250u        // not drawn for this long = starts over

typedef struct {
  float x, y;                 // where they look, -1..1
  float open, lid;            // lid: 0 up, 1 down
  float blink;                // 0..1 while blinking, < 0 otherwise
  float next;                 // seconds to the next blink
  Uint32 seen, since;         // last frame drawn, and first of this visit
} Pair;

static Pair menu = { 0, 0, 1, 0, -1, 2.0f, 0, 0 }, waiting, nothing, tired, clock_;
static float dt;              // of this frame, in seconds
static Uint32 nowMs, keyAt;
static float keyX, keyY;      // direction of the last arrow
static float watchX = 200.0f, watchY = 800.0f;
static float room;
static float lightX = 4.1f, lightY = -5.7f, lightVx, lightVy;   // pixels from the card's middle
static int news0 = -1; static Uint32 bellAt;

// The same blinks every time the app runs: a film of a walk stays comparable.
static float chance(void) {
  static unsigned s = 20261223u;
  s = s * 1103515245u + 12345u;
  return (float)((s >> 16) & 0x7fff) / 32767.0f;
}
static float seg(float t, float a, float b) { return anim_clamp((t - a) / (b - a), 0.0f, 1.0f); }

int eyes_quiet(void) { return settings_eyes() != EYES_OFF; }

void eyes_key(int key) {
  int dx = key == SDLK_RIGHT ? 1 : key == SDLK_LEFT ? -1 : 0, dy = key == SDLK_DOWN ? 1 : key == SDLK_UP ? -1 : 0;
  keyAt = SDL_GetTicks();
  if (!dx && !dy) { keyX = keyY = 0.0f; return; }
  keyX = (float)dx; keyY = (float)dy;
  // The light stays behind for a moment and then swings after the card.
  if (!anim_policy_reduced) { lightVx -= dx * 250.0f; lightVy -= dy * 170.0f; }
}
void eyes_watch(float x, float y) { watchX = x; watchY = y; }

// One frame of a pair: quick glances, slower lids, and blinks of 0.19 s.
static void step(Pair *p, float gx, float gy, float lid, float lidPace, int blinks) {
  if (anim_policy_reduced) { p->x = gx; p->y = gy; p->lid = lid; p->open = 1.0f; p->blink = -1.0f; return; }
  p->x = anim_spring(p->x, gx, dt, 17.0f);
  p->y = anim_spring(p->y, gy, dt, 17.0f);
  p->lid = anim_spring(p->lid, lid, dt, lidPace);
  if (p->blink >= 0.0f) { p->blink += dt / 0.19f; if (p->blink >= 1.0f) p->blink = -1.0f; }
  else if (blinks && (p->next -= dt) < 0.0f) { p->blink = 0.0f; p->next = 2.4f + chance() * 4.6f; }
  p->open = p->blink >= 0.0f ? 1.0f - sinf(p->blink * (float)M_PI) * 0.95f : 1.0f;
}
static void blink(Pair *p) { if (p->blink < 0.0f) p->blink = 0.0f; }
// 1 = back after a while: the caller sets it up again. One that takes over from
// `other` (a page that loaded and has nothing) goes on from there.
static int returns(Pair *p, const Pair *other, Uint32 now) {
  int away = !p->since || now - p->seen > AWAY_MS;
  if (away) { p->since = now ? now : 1u; p->blink = -1.0f; p->next = 2.5f; p->open = 1.0f; }
  p->seen = now;
  if (away && other && other->since && now - other->seen < 60u) {
    p->x = other->x; p->y = other->y; p->lid = other->lid;
    return 0;
  }
  return away;
}
static void draw(const Pair *p, float cx, float cy, float r, float gap, float a) {
  float d = r + gap * 0.5f;
  gfx_eclipse_eye(cx - d, cy, r, p->x, p->y, p->open, p->lid, a);
  gfx_eclipse_eye(cx + d, cy, r, p->x, p->y, p->open, p->lid, a);
}

void eyes_step(Uint32 now) {
  float t = (float)(now % 3600000u) / 1000.0f, ang = -0.95f + 0.35f * sinf(t * 0.5236f), h;
  dt = nowMs && now > nowMs ? (float)(now - nowMs) / 1000.0f : 0.0f;
  if (dt > 0.05f) dt = 0.05f;
  nowMs = now;
  if (anim_policy_reduced) { lightX = 4.1f; lightY = -5.7f; lightVx = lightVy = 0.0f; }
  else for (h = dt; h > 0.0f; h -= 1.0f / 60.0f) {
    float s = h < 1.0f / 60.0f ? h : 1.0f / 60.0f;
    lightVx += ((cosf(ang) * 7.0f - lightX) * 60.0f - lightVx * 11.0f) * s;
    lightVy += ((sinf(ang) * 7.0f - lightY) * 60.0f - lightVy * 11.0f) * s;
    lightX += lightVx * s; lightY += lightVy * s;
  }
  // A thumb held on an arrow must not throw the light off the card.
  { float n = sqrtf(lightX * lightX + lightY * lightY);
    if (n > 15.0f) { lightX *= 15.0f / n; lightY *= 15.0f / n; } }
  { float to = settings_eyes() <= EYES_MENU ? MENU_ROOM : 0.0f;
    static int started;
    room = started ? anim_spring(room, to, dt, NV_SPRING_FOCUS) : to;
    started = 1; }
}

float eyes_menu_room(void) { return room; }

void eyes_menu_draw(float x, float cy, int news) {
  float cx = x + 2.0f * MENU_R + MENU_GAP * 0.5f, gx, gy, lid = 0.0f;
  float a = room / MENU_ROOM;
  Uint32 idle = nowMs - keyAt;
  if (a <= 0.01f) return;
  if (news0 >= 0 && news > news0) { bellAt = nowMs ? nowMs : 1u; blink(&menu); }
  news0 = news;
  if (bellAt && nowMs - bellAt < BELL_MS) { gx = 1.0f; gy = 0.0f; }
  else {
    float dx = watchX - cx, dy = watchY - cy, l = sqrtf(dx * dx + dy * dy), k;
    if (l < 1.0f) l = 1.0f;
    k = l > 420.0f ? 1.0f : l / 420.0f;
    gx = dx / l * k; gy = dy / l * k;
    if (idle < NUDGE_MS) {
      gx += keyX * 0.7f; gy += keyY * 0.7f;
      l = sqrtf(gx * gx + gy * gy);
      if (l > 1.0f) { gx /= l; gy /= l; }
    }
    if (idle > YOU_MS) { gx = 0.0f; gy = 0.1f; }
    if (idle > SLEEPY_MS) lid = 0.56f;
  }
  step(&menu, gx, gy, lid, lid > 0.0f ? 0.9f : 14.0f, 1);
  draw(&menu, cx, cy, MENU_R, MENU_GAP, a);
}

int eyes_card(GfxRect r, float radius, float f, float a) {
  float cr, cg, cb;
  if (f > 0.5f) eyes_watch(r.x + r.w * 0.5f, r.y + r.h * 0.4f);
  // A person who took the frame away (Poster focus) does not get it back this way.
  if (settings_eyes() != EYES_ALL || !settings_border_focus()) return 0;
  settings_accent(&cr, &cg, &cb);
  gfx_eclipse_edge(r, radius, lightX, lightY, cr, cg, cb, f * a);
  return 1;
}

void eyes_waiting(float cx, float cy, float r, float a, float progress, int ready, Uint32 now) {
  // Seconds into a round of looking about, and where they look from then on.
  static const float ABOUT[][3] = { { 0, -.6f, .2f }, { .6f, .8f, .1f }, { 1.25f, -.8f, -.1f }, { 1.9f, .5f, -.8f },
                                    { 2.5f, .95f, .2f }, { 3.1f, 0, 0 }, { 99, 0, 0 } };
  static float joy;
  float t, lid = 0.5f * (1.0f - seg(progress, 0.0f, 0.8f));
  int i = 0;
  if (returns(&waiting, &nothing, now)) { waiting.x = -0.6f; waiting.y = 0.2f; waiting.lid = anim_policy_reduced ? lid : 1.0f; }
  t = fmodf((float)(now - waiting.since) / 1000.0f, 4.2f);
  while (ABOUT[i + 1][0] <= t) i++;
  if (anim_policy_reduced) i = 5;
  step(&waiting, ready ? 0.0f : ABOUT[i][1], ready ? 0.0f : ABOUT[i][2], ready ? 0.0f : lid, 9.0f, 0);
  // It starts: a small jump of joy.
  joy = ready && !anim_policy_reduced ? anim_clamp(joy + dt / 0.24f, 0.0f, 1.0f) : 0.0f;
  waiting.open += 0.12f * sinf(joy * (float)M_PI);
  draw(&waiting, cx, cy, r, r * 0.24f, a);
}

void eyes_nothing(float cx, float cy, float r, float a, float lookX, float lookY, Uint32 now) {
  float t, gx = 0.0f, gy = 0.05f, shrug, d = r * 1.114f;
  if (returns(&nothing, &waiting, now)) { nothing.x = lookX; nothing.y = lookY; nothing.lid = 0.0f; }
  t = (float)(now - nothing.since) / 1000.0f;
  // Once through it all; later only a look around now and then.
  if (t > 5.0f) { t = 2.9f + fmodf(t - 5.0f, 9.0f); if (t > 5.0f) t = 2.85f; }
  if (anim_policy_reduced) t = 0.0f;
  if (t < 1.7f) { gx = lookX + 0.3f * seg(t, 0.4f, 1.3f); gy = lookY; }
  else if (t > 2.9f && t < 3.6f) { gx = 0.9f; gy = 0.15f; }
  else if (t > 3.6f && t < 4.3f) { gx = -0.9f; gy = 0.15f; }
  if (now - nothing.since > 1700u && now - nothing.since < 1760u) blink(&nothing);
  step(&nothing, gx, gy, 0.0f, 9.0f, 1);
  shrug = t > 2.0f && t < 2.8f ? sinf(seg(t, 2.0f, 2.8f) * (float)M_PI) : 0.0f;
  cy -= shrug * r * 0.18f;
  gfx_eclipse_eye(cx - d, cy, r, nothing.x, nothing.y, nothing.open, shrug * 0.42f, a);
  gfx_eclipse_eye(cx + d, cy, r, nothing.x, nothing.y, nothing.open, shrug * 0.12f, a);
}

void eyes_tired(float cx, float cy, float r, float a, float sleep, int awake, Uint32 now) {
  float t, nod;
  if (returns(&tired, NULL, now)) { tired.x = 0.0f; tired.y = 0.7f; tired.lid = 0.35f; }
  t = (float)(now - tired.since) / 1000.0f;
  nod = anim_policy_reduced ? 0.0f : sinf(t * 1.7f);
  if (awake) step(&tired, 0.0f, -0.1f, 0.0f, 22.0f, 0);
  else step(&tired, anim_policy_reduced ? 0.0f : 0.25f * sinf(t * 0.7f), 0.7f,
            sleep > 0.0f ? 1.0f : 0.46f + 0.09f * nod + 0.10f * seg(t, 5.0f, 40.0f), sleep > 0.0f ? 1.4f : 2.6f, 0);
  draw(&tired, cx, cy, r, r * 0.24f, a);
}

void eyes_clock(float cx, float cy, float a, float move, Uint32 now) {
  struct timeval tv; struct tm lt; time_t s;
  float hand[2]; int i;
  gettimeofday(&tv, NULL); s = tv.tv_sec;
  localtime_r(&s, &lt);
  hand[1] = ((float)lt.tm_min + ((float)lt.tm_sec + (float)tv.tv_usec / 1e6f) / 60.0f) / 60.0f;
  hand[0] = ((float)(lt.tm_hour % 12) + hand[1]) / 12.0f;
  returns(&clock_, NULL, now);
  step(&clock_, 0, 0, 0, 9.0f, 1);
  if (clock_.next < 3.0f && clock_.blink >= 0.0f) clock_.next += 14.0f;   // it blinks seldom
  for (i = 0; i < 2; i++) {
    float ang = hand[i] * 2.0f * (float)M_PI, x = cx + (i ? 235.0f : -235.0f), open = clock_.open * (1.0f - move);
    int k;
    gfx_eclipse_bead(x, cy, 205.0f, sinf(ang), -cosf(ang), open, a);
    for (k = 0; k < 12; k++) {
      float q = (float)k * (float)M_PI / 6.0f, rr = k % 3 ? 2.0f : 4.0f;
      gfx_color((GfxRect){ x + sinf(q) * 174.0f - rr, cy - cosf(q) * 174.0f * open - rr, 2 * rr, 2 * rr }, 0.5f,
                0.953f, 0.914f, 0.863f, 0.34f * a * open);
    }
  }
}
