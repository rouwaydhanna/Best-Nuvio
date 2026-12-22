// Card of NOVIDADES OF 1.4.
//
// The page is deliberately small and honest: it does not invent counts,
// percentages or performance times. The celebration is visual — a native TV,
// complementary colors and short confetti — and the text thanks those who use, test and
// share the app.
#include "whatsnew1312.h"
#include "data.h"
#include "settings.h"
#include "gfx.h"
#include "buttons.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "lang.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define N1312_FILE       "novidades-14-celebracao.txt"
#define N1312_W         1536.0f
#define N1312_H          840.0f
#define N1312_X         ((NV_SCREEN_W - N1312_W) * 0.5f)
#define N1312_Y         ((NV_SCREEN_H - N1312_H) * 0.5f)
#define N1312_PAD         56.0f
#define N1312_FIG_W     560.0f
#define N1312_COL_GAP     40.0f
#define N1312_TXT_X     (N1312_X + N1312_PAD + N1312_FIG_W + N1312_COL_GAP)
#define N1312_TXT_W     (N1312_X + N1312_W - N1312_PAD - N1312_TXT_X)
#define N1312_FEAT_COL_W ((N1312_TXT_W - 24.0f) * 0.5f)
#define N1312_FEAT_H    100.0f
#define N1312_ICON       50.0f
#define N1312_FEAT_GAP   24.0f
#define N1312_OPEN_MS  280.0f
#define N1312_CLOSE_MS 160.0f
#define N1312_CONFETTI    72

static int   is_open, decided;
static float entry, phase;
typedef struct {
  float x, y, vx, vy, lag, side, size2;
  int color;
} N1312Confetti;
static N1312Confetti confetti[N1312_CONFETTI];
static float confetti_t;

static void confetti_prepare(void) {
  int i;
  for (i = 0; i < N1312_CONFETTI; i++) {
    int track = i / 2;
    int side = i & 1;
    float spreads = ((float)(track % 9) - 4.0f) * 0.055f;
    float speed = 122.0f + (float)((track * 17) % 70);
    confetti[i].side = side ? 1.0f : -1.0f;
    confetti[i].x = side ? 502.0f : 148.0f;
    confetti[i].y = 208.0f + (float)((track % 7) - 3) * 13.0f;
    confetti[i].vx = confetti[i].side * speed;
    confetti[i].vy = -34.0f + (float)((track * 23) % 84) + spreads * 100.0f;
    confetti[i].lag = (float)(track % 10) * 0.018f;
    confetti[i].size2 = 8.0f + (float)(track % 4) * 2.0f;
    confetti[i].color = track % 4;
  }
  confetti_t = 0.0f;
}

int whatsnew1312_is_open(void) { return is_open; }

static void markWatched(void) { data_write(N1312_FILE, "1\n"); }

void whatsnew1312_open(void) {
  confetti_prepare();
  is_open = 1;
  decided = 1;
  entry = 1.0f;
  phase = 0.0f;
}

void whatsnew1312_first_turn(void) {
  char *s;
  if (decided) return;
  decided = 1;
  s = data_read(N1312_FILE);
  if (s) { free(s); return; }
  confetti_prepare();
  is_open = 1;
  entry = 0.0f;
  phase = 0.0f;
}

static void close_(void) {
  is_open = 0;
  markWatched();
}

void whatsnew1312_event(const SDL_Event *e) {
  SDL_Keycode k;
  if (!is_open || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE ||
      k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK)
    close_();
}

void whatsnew1312_update(float dt, Uint32 now) {
  (void)now;
  if (!is_open && entry < 0.002f) { entry = 0.0f; return; }
  if (settings_animations_reduced()) {
    entry = is_open ? 1.0f : 0.0f;
    phase = 0.0f;
    confetti_t = is_open ? 1.35f : 3.4f;
    return;
  }
  entry = anim_ramp(entry, is_open ? 1.0f : 0.0f, dt,
                       is_open ? N1312_OPEN_MS : N1312_CLOSE_MS);
  if (is_open) {
    phase += dt * 1.8f;
    if (phase > 6.2831853f) phase -= 6.2831853f;
    confetti_t += dt;
    if (confetti_t > 3.4f) confetti_t = 3.4f;
  }
}

static void confetti_color(int idx_, float *r, float *g, float *b) {
  static const float palette[4][3] = {
    { 0.98f, 0.37f, 0.36f },  // coral
    { 1.00f, 0.74f, 0.18f },  // amarelo
    { 0.24f, 0.82f, 0.72f },  // turquesa
    { 0.62f, 0.46f, 0.96f }   // violeta
  };
  *r = palette[idx_ & 3][0];
  *g = palette[idx_ & 3][1];
  *b = palette[idx_ & 3][2];
}

static void drawConfetti(float x, float y, float w, float h, float a) {
  int i, reduced = settings_animations_reduced();
  for (i = 0; i < N1312_CONFETTI; i++) {
    const N1312Confetti *c = &confetti[i];
    float age = confetti_t - c->lag;
    float life, px, py, alpha, cr, cg, cb, s;
    if (reduced) {
      // The scene stays colorful, but without displacement: reduced still
      // communicates that there was a celebration, without asking the person for movement.
      px = x + c->x + (float)((i / 2) % 3 - 1) * 14.0f;
      py = y + c->y + (float)((i / 6) % 3 - 1) * 15.0f;
      life = 0.0f;
      alpha = 0.82f * a;
    } else {
      if (age < 0.0f || age > 3.15f) continue;
      life = age / 3.15f;
      px = x + c->x + c->vx * age + sinf(age * 5.0f + i) * 9.0f;
      py = y + c->y + c->vy * age + 72.0f * age * age;
      alpha = (age < 0.16f ? age / 0.16f : 1.0f) *
              (life > 0.78f ? (1.0f - life) / 0.22f : 1.0f) * a;
    }
    if (px < x - 8.0f || px > x + w + 8.0f || py < y - 8.0f || py > y + h + 8.0f)
      continue;
    s = c->size2 * (1.0f - 0.15f * life);
    confetti_color(c->color, &cr, &cg, &cb);
    gfx_color((GfxRect){ px - s * 0.5f, py - s * 0.32f, s, s * 0.64f },
            0.14f, cr, cg, cb, alpha);
  }
}

// The TV drawn with native primitives keeps the metaphor legible at 3 m:
// frame, screen, antenna, speaker and two feet. The single ring behind it gives
// the place for the celebration without repeating the generic orbit of the previous card.
static void drawTv(float cx, float cy, float a, float t) {
  float pulse = 0.72f + 0.08f * (0.5f + 0.5f * sinf(t * 2.2f));
  gfx_color((GfxRect){ cx - 206.0f, cy - 206.0f, 412.0f, 412.0f }, 0.5f,
          0.20f, 0.13f, 0.36f, 0.42f * a);
  gfx_rect((GfxRect){ cx - 194.0f, cy - 194.0f, 388.0f, 388.0f },
           0, GFX_RING, 0, 0.014f, 0, 0.5f,
           0.62f, 0.46f, 0.96f, pulse * a);
  // Antenna and its meeting point.
  gfx_color((GfxRect){ cx - 5.0f, cy - 116.0f, 10.0f, 30.0f }, 0.5f,
          1.0f, 0.74f, 0.18f, a);
  gfx_color((GfxRect){ cx - 28.0f, cy - 124.0f, 56.0f, 9.0f }, 0.5f,
          1.0f, 0.74f, 0.18f, a);
  gfx_color((GfxRect){ cx - 142.0f, cy - 94.0f, 284.0f, 178.0f }, 0.10f,
          0.98f, 0.37f, 0.36f, a);
  gfx_color((GfxRect){ cx - 128.0f, cy - 80.0f, 256.0f, 150.0f }, 0.075f,
          0.075f, 0.055f, 0.16f, a);
  gfx_color((GfxRect){ cx - 114.0f, cy - 66.0f, 228.0f, 122.0f }, 0.055f,
          0.12f, 0.42f, 0.47f, a);
  // Screen glow, small play and speakers.
  gfx_color((GfxRect){ cx - 96.0f, cy - 51.0f, 82.0f, 10.0f }, 0.5f,
          0.37f, 0.88f, 0.78f, 0.72f * a);
  gfx_rect((GfxRect){ cx - 16.0f, cy - 25.0f, 32.0f, 44.0f },
           0, GFX_PLAY, 0, 0, 0, 0, 1.0f, 0.74f, 0.18f, a);
  gfx_color((GfxRect){ cx + 72.0f, cy - 14.0f, 8.0f, 8.0f }, 0.5f,
          0.98f, 0.37f, 0.36f, a);
  gfx_color((GfxRect){ cx + 72.0f, cy + 3.0f, 8.0f, 8.0f }, 0.5f,
          1.0f, 0.74f, 0.18f, a);
  gfx_color((GfxRect){ cx + 72.0f, cy + 20.0f, 8.0f, 8.0f }, 0.5f,
          0.37f, 0.82f, 0.72f, a);
  gfx_color((GfxRect){ cx - 98.0f, cy + 88.0f, 42.0f, 20.0f }, 0.22f,
          0.62f, 0.46f, 0.96f, a);
  gfx_color((GfxRect){ cx + 56.0f, cy + 88.0f, 42.0f, 20.0f }, 0.22f,
          0.62f, 0.46f, 0.96f, a);
}

static void drawCelebration(float x, float y, float w, float h,
                              float a, float t) {
  float ar, ag, ab;
  float cx = x + w * 0.50f;
  float cy = y + h * 0.54f + sinf(t * 1.7f) * 3.0f;
  settings_accent(&ar, &ag, &ab);

  gfx_color((GfxRect){ x, y, w, h }, 28.0f / h,
          0.035f, 0.055f, 0.105f, a);
  // The native illustration is intentional: the notice talks about Nuvio itself, not about
  // a specific title. The disc concentrates the color and the TV tells the story
  // without depending on a generic photo or a random catalog art.
  gfx_rect((GfxRect){ cx - 204.0f, cy - 204.0f, 408.0f, 408.0f },
           0, GFX_DISK, 0, 0, 0, 0, ar, ag, ab, 0.075f * a);
  drawConfetti(x, y, w, h, a);
  drawTv(cx, cy, a, t);
}

typedef struct {
  const char *icon, *title_text, *description;
} N1312Feature;

static const N1312Feature n1312_features[] = {
  { "legenda", "ASS subtitles",
    "Colors, positions and simultaneous lines in ASS subtitles." },
  { "fontes", "MP4 filter",
    "Find MP4 sources directly in the playback list." },
  { "menu_guide", "TV Guide",
    "The TV Guide opens instantly" },
  { "play", "Trailers inside the app",
    "The trailer plays in place of the artwork, without leaving Roroflix." },
  { "recomendar", "The Social tab",
    "Friend recommendations now arrive in Saved." },
  { "menu_profile", "Profile backdrop",
    "The profile screen can show art from your titles." },
  { "avancar", "The right episode",
    "Sources and the carousel stop jumping back to the previous episode." },
  { "fluxo", "TorBox and Premiumize",
    "The app resolves torrents from those accounts, not just Real-Debrid." },
  { "home", "Large 4:3 cards",
    "A larger spotlight size, with more space between cards." }
};

// Each feature has its own small scene. A single icon in a disc made the
// column look like a list of settings; these shapes remain legible at three
// meters and visually tell what changed even before the text is read.
static void miniChart(float x, float y, int kind,
                        float ar, float ag, float ab, float a) {
  float xr = 0.93f, xg = 0.95f, xb = 0.99f;
  GfxRect p = { x, y, N1312_ICON, N1312_ICON };
  // THE ICON DISC IS THE HIGHLIGHT COLOR AT 18 % (owner, 21/09/2026), and not a gray
  // square: it is the same "lit" as the table's positive badges
  // (BADGE_HIGHLIGHT in badges.h), and the highlight is the only color the card uses.
  gfx_rect(p, 0, GFX_DISK, 0, 0, 0, 0, ar, ag, ab, 0.18f * a);
  switch (kind) {
    case 0: // ASS: simultaneous lines and dialogue colors.
      gfx_color((GfxRect){ x + 10, y + 12, 30, 4 }, 0.5f, xr, xg, xb, a);
      gfx_color((GfxRect){ x + 10, y + 20, 20, 4 }, 0.5f, 0.98f, 0.38f, 0.40f, a);
      gfx_color((GfxRect){ x + 10, y + 28, 27, 4 }, 0.5f, 0.32f, 0.84f, 0.75f, a);
      gfx_color((GfxRect){ x + 10, y + 36, 14, 4 }, 0.5f, 1.00f, 0.74f, 0.18f, a);
      break;
    case 1: // MP4: film reel inside a selectable source.
      gfx_color((GfxRect){ x + 9, y + 11, 32, 28 }, 5.0f / 32.0f,
              ar, ag, ab, 0.30f * a);
      gfx_color((GfxRect){ x + 13, y + 16, 24, 4 }, 0.5f, xr, xg, xb, a);
      gfx_color((GfxRect){ x + 13, y + 24, 18, 4 }, 0.5f, xr, xg, xb, 0.72f * a);
      gfx_color((GfxRect){ x + 13, y + 32, 12, 4 }, 0.5f, ar, ag, ab, a);
      break;
    case 2: // Guide: categories, channels and a time strip.
      gfx_color((GfxRect){ x + 9, y + 11, 32, 3 }, 0.5f, xr, xg, xb, a);
      gfx_color((GfxRect){ x + 9, y + 19, 8, 4 }, 0.5f, ar, ag, ab, a);
      gfx_color((GfxRect){ x + 20, y + 19, 17, 4 }, 0.5f, 0.32f, 0.84f, 0.75f, a);
      gfx_color((GfxRect){ x + 9, y + 28, 14, 4 }, 0.5f, 0.98f, 0.38f, 0.40f, a);
      gfx_color((GfxRect){ x + 26, y + 28, 11, 4 }, 0.5f, xr, xg, xb, 0.72f * a);
      gfx_color((GfxRect){ x + 9, y + 37, 24, 3 }, 0.5f, xr, xg, xb, 0.50f * a);
      break;
    case 3: // Trailer: frame, play and duration line.
      gfx_color((GfxRect){ x + 9, y + 9, 32, 27 }, 5.0f / 32.0f,
              ar, ag, ab, 0.36f * a);
      gfx_rect((GfxRect){ x + 21, y + 14, 12, 18 }, 0, GFX_PLAY,
               0, 0, 0, 0, xr, xg, xb, a);
      gfx_color((GfxRect){ x + 10, y + 41, 28, 3 }, 0.5f, xr, xg, xb, 0.28f * a);
      gfx_color((GfxRect){ x + 10, y + 41, 17, 3 }, 0.5f, ar, ag, ab, a);
      break;
    case 4: // Social: two people and a recommendation going from one to the other.
      gfx_color((GfxRect){ x + 13, y + 12, 10, 10 }, 0.5f, xr, xg, xb, a);
      gfx_color((GfxRect){ x + 27, y + 17, 8, 8 }, 0.5f, ar, ag, ab, a);
      gfx_color((GfxRect){ x + 10, y + 29, 17, 4 }, 0.5f, xr, xg, xb, 0.75f * a);
      gfx_color((GfxRect){ x + 25, y + 33, 14, 3 }, 0.5f, ar, ag, ab, a);
      gfx_rect((GfxRect){ x + 34, y + 28, 8, 10 }, 0, GFX_PLAY,
               0, 0, 0, 0, ar, ag, ab, a);
      break;
    case 5: // Profile: avatar over a catalog background.
      gfx_color((GfxRect){ x + 9, y + 10, 32, 28 }, 5.0f / 32.0f,
              ar, ag, ab, 0.25f * a);
      gfx_color((GfxRect){ x + 12, y + 13, 26, 5 }, 0.5f, 0.32f, 0.84f, 0.75f, a);
      gfx_rect((GfxRect){ x + 15, y + 20, 12, 12 }, 0, GFX_DISK,
               0, 0, 0, 0, xr, xg, xb, a);
      gfx_color((GfxRect){ x + 12, y + 35, 24, 4 }, 0.5f, xr, xg, xb, 0.72f * a);
      break;
    case 6: // Resume: progress and the next step.
      gfx_color((GfxRect){ x + 9, y + 19, 29, 5 }, 0.5f, xr, xg, xb, 0.20f * a);
      gfx_color((GfxRect){ x + 9, y + 19, 19, 5 }, 0.5f, ar, ag, ab, a);
      gfx_rect((GfxRect){ x + 31, y + 11, 12, 20 }, 0, GFX_PLAY,
               0, 0, 0, 0, ar, ag, ab, a);
      gfx_color((GfxRect){ x + 11, y + 33, 15, 3 }, 0.5f, xr, xg, xb, 0.50f * a);
      break;
    case 8: // 4:3 highlight: larger cards with breathing room between the frames.
      gfx_color((GfxRect){ x + 8, y + 10, 23, 29 }, 5.0f / 29.0f,
              ar, ag, ab, 0.28f * a);
      gfx_color((GfxRect){ x + 12, y + 14, 16, 21 }, 3.0f / 21.0f,
              xr, xg, xb, a);
      gfx_color((GfxRect){ x + 32, y + 14, 10, 21 }, 3.0f / 21.0f,
              0.32f, 0.84f, 0.75f, 0.80f * a);
      gfx_color((GfxRect){ x + 12, y + 39, 30, 3 }, 0.5f,
              ar, ag, ab, 0.78f * a);
      break;
    default: // Sync: two routes that meet at the same profile.
      gfx_rect((GfxRect){ x + 11, y + 12, 27, 27 }, 0, GFX_RING,
               0, 2.0f / 27.0f, 0, 0.5f, ar, ag, ab, 0.70f * a);
      gfx_rect((GfxRect){ x + 30, y + 10, 10, 14 }, 0, GFX_PLAY,
               0, 0, 0, 0, xr, xg, xb, a);
      gfx_rect((GfxRect){ x + 10, y + 27, 10, 14 }, 0, GFX_PLAY,
               0, 0, 0, 0, ar, ag, ab, a);
      break;
  }
}

static void feature(float x, float y, float w, const N1312Feature *f,
                    int kind, float lag, float a) {
  float ar, ag, ab, entryLocal, yy, alpha;
  float tx = x + N1312_ICON + 18.0f;
  float tw = w - N1312_ICON - 30.0f;
  settings_accent(&ar, &ag, &ab);
  entryLocal = settings_animations_reduced()
      ? 1.0f : anim_clamp((a - lag) * 4.0f, 0.0f, 1.0f);
  yy = y + (1.0f - entryLocal) * 16.0f;
  alpha = a * entryLocal;

  // Discreet cards separate the feature map without turning the notice into a
  // heavy grid. The accent is reserved for the icon and the entry animation.
  // NO box per item and NO highlight strip on the left edge: a box
  // inside a card is a nested card, and a colored stroke on the side is the
  // "active tab" mark of the sidebar — here nothing is active. The icon
  // disc is what anchors each row.
  miniChart(x + 12.0f, yy + 14.0f, kind, ar, ag, ab, alpha);
  { TxtLine t = txt_line_cut(TXT_CALLOUT, i18n(f->title_text),
                                 246, 247, 252, 255, tw);
    txt_draw_alpha(t, tx, yy + 10.0f, alpha); }
  txt_block(TXT_CAPTION, i18n(f->description), 178, 186, 201,
            tx, yy + 44.0f, tw, 24.0f, alpha * 0.96f, 2);
}

void whatsnew1312_draw(Uint32 now) {
  float a = anim_smooth(entry), dy;
  float ar, ag, ab;
  (void)now;
  if (entry < 0.002f) return;
  settings_accent(&ar, &ag, &ab);

  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0.0f, 0, 0, 0,
          0.74f * entry);
  dy = (1.0f - a) * 34.0f;
  // The floating panel of the new look (menu.c): 0.055/0.058/0.068 at 94 %.
  gfx_color((GfxRect){ N1312_X, N1312_Y + dy, N1312_W, N1312_H },
          30.0f / N1312_H, 0.055f, 0.058f, 0.068f, 0.94f * a);
  gfx_light_corner((GfxRect){ N1312_X, N1312_Y + dy, N1312_W, N1312_H },
                30.0f / N1312_H, N1312_W * 0.10f, -N1312_H * 0.10f,
                N1312_H * 0.65f, ar, ag, ab, 0.22f * a);
  gfx_crop(N1312_X, N1312_Y + dy, N1312_W, N1312_H);

  // No strip on top: the highlight light in the corner (gfx_light_corner above)
  // already ties the card to the theme, and a flat 8 px bar on top of a 30 px
  // corner came out square.

  { float fx = N1312_X + N1312_PAD;
    { TxtLine t = txt_line(TXT_CAPTION2, i18n("NEW IN 1.4"),
                             155, 166, 185, 255);
      txt_draw_alpha(t, fx, N1312_Y + dy + 56.0f, a * 0.92f); }
    txt_block(TXT_TITLE2,
              i18n("What changed for you"),
              248, 249, 252, fx, N1312_Y + dy + 88.0f,
              N1312_FIG_W, 58.0f, a, 2);
    txt_block(TXT_BODY,
              i18n("The experience keeps receiving care so opening, switching and navigating feel lighter."),
              205, 213, 226, fx, N1312_Y + dy + 218.0f,
              N1312_FIG_W, 34.0f, a * 0.98f, 3);
    drawCelebration(fx, N1312_Y + dy + 292.0f, N1312_FIG_W, 500.0f,
                      a, phase); }

  // The right side is now a complete map of the changes the person feels,
  // in two columns. The staggered entry gives rhythm without requiring interaction.
  { int i;
    float y0 = N1312_Y + dy + 58.0f;
    for (i = 0; i < (int)(sizeof n1312_features / sizeof n1312_features[0]); i++) {
      int line = i / 2, column = i & 1;
      float x = N1312_TXT_X + column * (N1312_FEAT_COL_W + 24.0f);
      float y = y0 + line * N1312_FEAT_H;
      feature(x, y, N1312_FEAT_COL_W, &n1312_features[i],
              i, 0.035f * (float)i, a);
    } }

  // THE FOOTER IS A BUTTON FROM THE TABLE (buttons.h), primary and always in focus —
  // it is the card's only control, and "OK" needs somewhere to point. The
  // hint "OK ou Voltar" stays to its left in gray 170, and not in foco2:
  // foco2 is the ink ON TOP of the highlight (60 on the white theme) and on the dark
  // panel it would come out illegible.
  { const char *rot = i18n("Continue");
    float bw = button_width(rot, NULL, 1);
    GfxRect b = { N1312_X + N1312_W - N1312_PAD - bw,
                  N1312_Y + dy + N1312_H - N1312_PAD - BUTTON_H_PRIMARY + 16.0f,
                  bw, BUTTON_H_PRIMARY };
    TxtLine t = txt_line(TXT_CAPTION2, i18n("OK or Back to dismiss this notice"),
                           170, 174, 184, 255);
    button_pill(b, rot, NULL, 1.0f, 1, 0, a);
    txt_draw_alpha(t, b.x - 24.0f - (float)t.w,
                       b.y + (BUTTON_H_PRIMARY - (float)t.h) * 0.5f, a * 0.92f); }
  gfx_no_crop();
}
