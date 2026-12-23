#include "pause_screen.h"
#include "catalog.h"
#include "settings.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "hero_art.h"
#include "tex_cache.h"
#include "badges.h"
#include "imdb_ep.h"
#include "player.h"
#include "film_light.h"
#include "lang.h"
#include "reveal.h"
#include "scene_cast.h"
#include "video.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

// The web's five seconds (playerScreen.js:567). It's not a matter of taste: it's
// what separates "I paused for a moment" from "I paused to read". Shortening it makes the panel
// jump in the face of someone who only adjusted the volume.
#define PAUSE_SCREEN_WAIT_MS  5000u

// Same measures as Enhanced webOS's pause overlay at 1920x1080.
#define PAUSE_SCREEN_X          56.0f
#define PAUSE_SCREEN_LARG     1808.0f
#define PAUSE_SCREEN_LD_SIN     40.0f
#define PAUSE_SCREEN_SIN_LINES     4
#define PAUSE_SCREEN_CEILING       80.0f
#define PAUSE_SCREEN_CHIP_H     44.0f
#define PAUSE_SCREEN_CHIP_PAD   18.0f
#define PAUSE_SCREEN_CHIP_GAP   10.0f

#define PAUSE_SCREEN_CAST_MAX 8

static int    visible;
static float  anim;            // 0..1, a entrada por mola
static Uint32 sinceWhen;     // when the condition started to hold; 0 = it doesn't hold
static int    idxItem = -1;
static char   epLine[220];
// QUICK INFO (Roro's pick, 2026-12-07): asked for with a key, so it comes up at
// once and even with the automatic pause screen switched off.
static int    alreadyRequest, forced;
// Who was recognized in the scene (scene_cast.c). `sceneIn` goes from the usual cast (0)
// to them (1); whoever is on their way out is still drawn from `scene`.
static SceneFace scene[SCENE_CAST_MAX];
static int    nScene;
static float  sceneIn;

void pause_screen_already(void) { alreadyRequest = 1; }

void pause_screen_close(void) {
  visible = 0;
  anim = 0.0f;
  sinceWhen = 0;
  alreadyRequest = forced = 0;
  idxItem = -1;
  epLine[0] = 0;
  nScene = 0; sceneIn = 0.0f;
}

void pause_screen_update(float dt, Uint32 now, int canRaise, int idx,
                      const char *lineEp) {
  idxItem = idx;
  snprintf(epLine, sizeof epLine, "%s", lineEp ? lineEp : "");

  // The setting is checked HERE and not on open: turning the option off with the panel
  // up must bring the panel down, and not only apply to the next movie.
  if (canRaise && alreadyRequest) { visible = 1; forced = 1; }
  alreadyRequest = 0;
  if (!canRaise) forced = 0;
  if (forced) {
    // asked for: stays until a key or the condition drops
  } else if (!canRaise || !settings_pause_overlay()) {
    // schedulePauseOverlay/syncPauseOverlayState (:7397): a condition that drops
    // brings the panel down and RESETS the clock. Rearming from where it stopped would make a
    // sequence of short pauses add up to five seconds and the panel come up by itself
    // in the middle of a scene.
    visible = 0;
    sinceWhen = 0;
  } else {
    if (!sinceWhen) sinceWhen = now;
    if (!visible && now - sinceWhen >= PAUSE_SCREEN_WAIT_MS) visible = 1;
  }

  anim = anim_spring(anim, visible ? 1.0f : 0.0f, dt,
                   visible ? NV_SPRING_FOCUS : NV_SPRING_BLUR);
  if (!visible && anim < 0.004f) anim = 0.0f;

  // They are usually found before the panel comes up, and then they are simply there.
  // Found later, they take the place of the cast softly. A panel on its way out keeps
  // what it shows.
  if (visible || anim == 0.0f) {
    SceneFace in[SCENE_CAST_MAX];
    int n = scene_cast_found(in);
    if (n) { memcpy(scene, in, (size_t)n * sizeof *in); nScene = n; }
    sceneIn = anim < 0.05f ? (n ? 1.0f : 0.0f) : anim_spring(sceneIn, n ? 1.0f : 0.0f, dt, NV_SPRING_BLUR);
    if (!n && sceneIn < 0.004f) nScene = 0;
  }
}

// While the panel is still leaving it stays drawn, but is already NOT
// visible to whoever asks: if it were, the player would keep the controls
// collapsed during the exit and the bar would only come back after the fade.
int pause_screen_visible(void) { return visible; }

// Any key in the player restarts the 5 s wait: the pause screen comes up 5 s
// after the LAST interaction, not 5 s after pausing. Before this it came up
// in the middle of browsing the paused controls and swallowed them.
void pause_screen_defer(void) { if (!visible) sinceWhen = 0; }

int pause_screen_event(const SDL_Event *e) {
  SDL_Keycode k;
  if (!visible || !e || e->type != SDL_KEYDOWN) return PAUSE_SCREEN_FREE;
  k = e->key.keysym.sym;

  // Back is NOT handled here, and that is a deliberate divergence from the web. There
  // (:22138) Back brings the panel down and still goes on to the next rule;
  // here Back is the only way out of playback, and stealing the first press to
  // close an informational panel would make the person press twice to leave
  // a movie. Whoever wants to leave, leaves.
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE) return PAUSE_SCREEN_FREE;

  visible = 0;
  sinceWhen = 0;
  forced = 0;

  // playerScreen.js:22212 — OK/Play with the panel up brings the panel down AND
  // resumes. It's the obvious gesture: someone looking at the sheet and pressing the center wants
  // to go back to the movie, not just close a box.
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE)
    return PAUSE_SCREEN_RESUME;

  // Any other key (:22218): brings the panel down and gives the controls back. The
  // 5s clock restarts by itself on the next `pause_screen_update`, because
  // `sinceWhen` was zeroed — which is the web's `schedulePauseOverlay()`.
  return PAUSE_SCREEN_CONSUMED;
}

// THE PAUSE SCREEN OF "FILM LIGHT" (Settings > Playback > Player controls). The same facts
// in letters that read from the sofa, over the film darkened in its own color, and on the
// right a ring of light that is as long as what has been watched.
// A face and the name under it in two lines, or the name and the role in one line each.
static void drawPerson(const char *who, const char *role, const char *photo, float cx, float wide, RevealArt *seen, float a, Uint32 now) {
  const float *lit = film_light(FILM_LIT);
  const char *rest = strchr(who, ' ');
  GLuint tex = photo[0] ? tex_get_larg(photo, 124) : 0;
  float in = reveal_art(seen, tex != 0, now);
  GfxRect disc = { cx - 62, 830, 124, 124 };
  char first[64];
  TxtLine l;
  gfx_color((GfxRect){ disc.x - 4, disc.y - 4, 132, 132 }, .5f, lit[0], lit[1], lit[2], a);
  gfx_color(disc, .5f, .10f, .10f, .11f, a);
  if (tex) {
    gfx_tex_aspect_current = tex_aspect(photo);
    gfx_rect(disc, tex, GFX_AVATAR, 0, 0, 0, 0, 0, 0, 0, a * in);
    gfx_tex_aspect_current = 0;
  } else if (!photo[0] || tex_failed(photo)) film_initials(who, cx, 892, .32f, a);
  snprintf(first, sizeof first, "%.*s", rest && !role[0] ? (int)(rest - who) : 63, who);
  l = film_line(TXT_DK_LABEL, first, wide);
  film_ink(l, cx - l.w * .5f, 963 + (38 - l.h) * .5f, FILM_WHITE, a);
  if (!rest && !role[0]) return;
  l = film_line(TXT_DK_LABEL, role[0] ? role : rest + 1, wide);
  film_ink(l, cx - l.w * .5f, 1000 + (38 - l.h) * .5f, role[0] ? lit : FILM_WHITE, a);
}

static void drawInLight(const CatItem *c, float a, Uint32 now) {
  const char *art = hero_art_logo_session(c), *name = strstr(epLine, " \xc2\xb7 "), *story = c->synopsis;
  GLuint logo = art ? tex_get_larg_any(art, 700) : 0;
  double dur = video_duration(), pos = player_pos_sec(), speed = fmax(.25, video_speed_current());
  int season = 0, episode2 = 0, rating = 0, left = dur > 1 ? (int)fmax(1, (dur - pos) / 60.0 / speed + .5) : 0;
  char facts[200] = "", s[64], at[8];
  size_t used = 0;
  float up = 0;
  TxtLine l;
  time_t t = time(NULL);
  struct tm lt;

  player_episode_current(&season, &episode2);
  if (epLine[0] && season > 0)
    for (int i = 0; i < cat_n_episodes(idxItem); i++) {
      const CatEp *e = cat_episode(idxItem, i);
      if (e && e->season == season && e->episode2 == episode2) { if (e->synopsis[0]) story = e->synopsis; break; }
    }
  if (a < .99f) txt_boost(10);      // every line arrives in the same frame
  film_light(FILM_DEEP);
  gfx_rect((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0, GFX_FILM_VEIL, 1, 0, 1, 0, 0, 0, 0, a);

  localtime_r(&t, &lt); strftime(at, sizeof at, "%H:%M", &lt);
  l = film_line(TXT_DK_TITLE, at, 0);
  film_ink(l, NV_SCREEN_W - 96.0f - l.w, 54.0f + (56 - l.h) * .5f, FILM_WHITE, a);
  if (logo) {
    float ar = tex_aspect(art), w = 700.0f, h = ar > 0 ? w / ar : 175.0f;
    if (h > 230.0f) { h = 230.0f; w = h * ar; }
    gfx_rect((GfxRect){ 96, 96, w, h }, logo, tex_brand_dark(art) ? GFX_BRAND : GFX_TEXT, 0, 0, 0, 0, 1, 1, 1, a);
  } else film_ink_on(film_line(TXT_DK_NAME, c->title_text, 1100), 96, 326, 94, FILM_WHITE, a);
  if (name && name[4]) film_ink_on(film_line(TXT_DK_NAME, name + 4, 1100), 96, 460, 94, FILM_WHITE, a);
  else up = 94.0f;

  // One line of facts: which episode or year, the rating, when it ends.
  if (season > 0) used += snprintf(facts, sizeof facts, i18n("Season %d, episode %d"), season, episode2);
  else if (c->meta[0] >= '0' && c->meta[0] <= '9') used += snprintf(facts, sizeof facts, "%.4s", c->meta);
  if (badge_imdb_visible()) rating = season > 0 ? imdb_ep_rating(c->imdb, season, episode2) : imdb_ep_rating_item(c);
  if (rating > 0) {
    snprintf(s, sizeof s, i18n("%d.%d on IMDb"), rating / 10, rating % 10);
    used += snprintf(facts + used, sizeof facts - used, "%s%s", used ? "   " : "", s);
  }
  if (left) {
    t += (time_t)fmax(0, (dur - pos) / speed);
    localtime_r(&t, &lt); strftime(at, sizeof at, "%H:%M", &lt);
    snprintf(s, sizeof s, i18n("Ends at %s"), at);
    snprintf(facts + used, sizeof facts - used, "%s%s", used ? "   " : "", s);
  }
  if (facts[0]) film_ink_on(film_line(TXT_DK_TEXT, facts, 1100), 96, 520 - up, 50, film_light(FILM_LIT), a);
  if (story[0]) txt_block(TXT_DK_TEXT, story, 241, 240, 238, 96, 540 - up, 940, 54, a, up > 0 ? 5 : 4);

  // The usual cast, or whoever is in this scene, with the name of the character. A drawn
  // film has nobody's face in it: there it is the voices, with whom they speak for.
  { static RevealArt face[4], sceneFace[SCENE_CAST_MAX];
    int voices = scene_cast_drawn_title(idxItem);
    float cast = a * (1 - sceneIn), here = a * sceneIn;
    if (cast > .004f && c->nCast > 0) {
      film_ink_on(film_line(TXT_DK_LABEL, i18n(voices ? "Voice cast" : "Cast"), 0), 96, 818, 38, film_light(FILM_LIT), cast);
      for (int i = 0; i < c->nCast && i < 4; i++)
        drawPerson(c->cast[i].name_str, voices ? c->cast[i].role : "", c->cast[i].photo, voices ? 216.0f + i * 288.0f : 196.0f + i * 244.0f, voices ? 264 : 236, &face[i], cast, now);
    }
    if (here > .004f && nScene > 0) {
      film_ink_on(film_line(TXT_DK_LABEL, i18n("In this scene"), 0), 96, 818, 38, film_light(FILM_LIT), here);
      for (int i = 0; i < nScene; i++)
        drawPerson(scene[i].name_str, scene[i].role, scene[i].photo, 216.0f + i * 288.0f, 264, &sceneFace[i], here, now);
    } }

  if (left) {
    float w;
    gfx_film_ring(1480, 520, 236, (float)fmin(1, pos / dur), a);
    snprintf(s, sizeof s, "%d", left);
    w = film_figures(s, 0, 0, 1.09f, 0, FILM_WHITE, 0);
    film_figures(s, 1480 - w * .5f, 495 - film_figures_h(1.09f) * .5f, 1.09f, 0, FILM_WHITE, a);
    l = film_line(TXT_DK_TITLE, i18n("min left"), 0);
    film_ink(l, 1480 - l.w * .5f, 570 + (60 - l.h) * .5f, film_light(FILM_LIT), a);
  }
}

void pause_screen_draw(Uint32 now, float baseY) {
  const CatItem *c;
  float a = anim, y, alt = 0.0f, hSin = 0.0f, larg;
  float logoW = 0.0f, logoH = 0.0f;
  GLuint logo = 0;
  const char *brand;
  char meta[192];
  const char *sepEp = NULL;
  TxtLine lKick, lTitle, lMeta, lEp, lCast;
  int hasMeta = 0, hasEp = 0, hasCast, i, ratingT = 0, ratingE = 0;
  char tag[24] = "";
  (void)now;
  (void)baseY;

  if (a <= 0.004f) return;
  c = cat_item(idxItem);
  if (!c) return;
  if (player_light()) { drawInLight(c, a, now); return; }

  larg = PAUSE_SCREEN_LARG;
  brand = hero_art_logo_session(c);
  logo = brand ? tex_get_larg_any(brand, 520) : 0;
  if (logo) {
    float ar = tex_aspect(brand);
    logoW = 520.0f;
    logoH = ar > 0.0f ? logoW / ar : 120.0f;
    if (logoH > 120.0f) { logoH = 120.0f; logoW = logoH * ar; }
  }
  lKick = txt_line(TXT_MINI, "YOU ARE WATCHING", 214, 216, 222, 255);
  lTitle  = txt_line_cut(TXT_TITLE2, c->title_text, 255, 255, 255, 255, larg);
  alt = (float)lKick.h + 14.0f + (logo ? logoH : (float)lTitle.h) + 14.0f;

  meta[0] = 0;
  // Enhanced shows only the year and the episode code, without genre/seasons.
  if (c->meta[0] && c->meta[0] >= '0' && c->meta[0] <= '9')
    snprintf(meta, sizeof meta, "%.4s", c->meta);
  if (epLine[0]) {
    const char *sep = strstr(epLine, " · ");
    size_t n = sep ? (size_t)(sep - epLine) : strlen(epLine);
    sepEp = sep;
    if (n > 0 && n < 32) {
      char cod[32];
      snprintf(cod, sizeof cod, "%.*s", (int)n, epLine);
      if (meta[0]) {
        char together[192];
        snprintf(together, sizeof together, "%s • %s", meta, cod);
        snprintf(meta, sizeof meta, "%s", together);
      } else {
        snprintf(meta, sizeof meta, "%s", cod);
      }
    }
  }
  if (meta[0]) {
    lMeta = txt_line_cut(TXT_PG_END, meta, 232, 234, 240, 255, larg);
    hasMeta = 1;
    alt += (float)lMeta.h + 14.0f;
  }
  if (sepEp && sepEp[3]) {
    lEp = txt_line_cut(TXT_PLR_BODY, sepEp + 3, 240, 241, 246, 255, larg);
    hasEp = 1;
    alt += (float)lEp.h + 14.0f;
  }
  // x = -1 measures without drawing. It's the same resource detail.c uses to know the
  // height of the synopsis before deciding the rest of the column.
  if (c->synopsis[0]) {
    hSin = txt_block(TXT_DET_SIN, c->synopsis, 214, 216, 222, -1.0f, 0.0f,
                     larg, PAUSE_SCREEN_LD_SIN, 0.0f, PAUSE_SCREEN_SIN_LINES);
    alt += hSin + 14.0f;
  }
  // RATINGS ROW (Roro, 2026-12-06): the title's IMDb rating and, on a series,
  // the playing episode's — "[IMDb] 9.0   [S6 E6] 8.7".
  ratingT = !badge_imdb_visible() ? 0 : imdb_ep_rating_item(c);
  if (epLine[0] && badge_imdb_visible()) {
    int t = 0, e = 0;
    player_episode_current(&t, &e);
    if (t > 0 && e > 0) {
      ratingE = imdb_ep_rating(c->imdb, t, e);
      badge_imdb_ep_tag(tag, sizeof tag, t, e);
    }
  }
  if (ratingT > 0 || ratingE > 0) alt += BADGE_H + 14.0f;
  hasCast = c->nCast > 0 || nScene > 0;
  if (hasCast) {
    lCast = txt_line(TXT_MINI, nScene ? "In this scene" : scene_cast_drawn_title(idxItem) ? "Voice cast" : "Cast", 226, 228, 234, 255);
    alt += 20.0f + (float)lCast.h + 12.0f + PAUSE_SCREEN_CHIP_H;
  }
  y = (NV_SCREEN_H - alt) * 0.5f;
  if (y < PAUSE_SCREEN_CEILING) y = PAUSE_SCREEN_CEILING;

  // The shadow covers the whole scene, like the CSS's two ramps. A single shader
  // composes the fall toward the bottom and the right without the cost of blur on the TV's GPU.
  { GfxRect screen = {0, 0, NV_SCREEN_W, NV_SCREEN_H};
    gfx_color(screen, 0, 0, 0, 0, 0.28f * a);
    gfx_rect(screen, 0, GFX_VEIL, 0, 0, 0, 0, 0, 0, 0, 0.72f * a); }
  { time_t t = time(NULL); struct tm lt; char hour[8];
    localtime_r(&t, &lt); strftime(hour, sizeof hour, "%H:%M", &lt);
    TxtLine lh = txt_line(TXT_PG_CLOCK, hour, 255, 255, 255, 255);
    txt_draw_alpha(lh, NV_SCREEN_W - PAUSE_SCREEN_X - lh.w, PAUSE_SCREEN_X, a * 0.90f); }

  txt_draw_alpha(lKick, PAUSE_SCREEN_X, y, a * 0.64f);
  y += lKick.h + 14.0f;
  if (logo) {
    gfx_rect((GfxRect){PAUSE_SCREEN_X, y, logoW, logoH}, logo,
             tex_brand_dark(brand) ? GFX_BRAND : GFX_TEXT,
             0, 0, 0, 0, 1, 1, 1, a);
    y += logoH + 14.0f;
  } else {
    txt_draw_alpha(lTitle, PAUSE_SCREEN_X, y, a);
    y += lTitle.h + 14.0f;
  }
  if (hasMeta) { txt_draw_alpha(lMeta, PAUSE_SCREEN_X, y, a * 0.72f); y += lMeta.h + 14.0f; }
  if (hasEp)   { txt_draw_alpha(lEp, PAUSE_SCREEN_X, y, a * 0.94f); y += lEp.h + 14.0f; }
  if (ratingT > 0 || ratingE > 0) {
    float x = PAUSE_SCREEN_X;
    if (ratingT > 0) x += badge_imdb(x, y, ratingT, 0, a) + 18.0f;
    if (ratingE > 0) badge_imdb_ep(x, y, tag, ratingE, 0, a);
    y += BADGE_H + 14.0f;
  }
  if (hSin > 0.0f) {
    // STEP BETWEEN LINES, not the gap between them. The previous value was 8, and
    // so the synopsis's two lines were drawn almost on top of each other —
    // the "tangled text" in the photo. 40 is the same step the title page uses
    // for this style (NV_DETW2_LD_SIN).
    txt_block(TXT_DET_SIN, c->synopsis, 214, 216, 222, PAUSE_SCREEN_X, y, larg,
              PAUSE_SCREEN_LD_SIN, a * 0.84f, PAUSE_SCREEN_SIN_LINES);
    y += hSin + 14.0f;
  }

  // CAST. Chips with only the NAME, like the web's .player-pause-cast-chip
  // (:7480) — the character's role is in the CatItem, but the web doesn't show it
  // on this screen and adding it would double the width of each chip.
  if (hasCast) {
    float x = PAUSE_SCREEN_X;
    y += 20.0f;
    txt_draw_alpha(lCast, PAUSE_SCREEN_X, y, a * 0.58f);
    y += lCast.h + 12.0f;
    for (i = 0; i < (nScene ? nScene : c->nCast) && i < PAUSE_SCREEN_CAST_MAX; i++) {
      TxtLine l = txt_line(TXT_MINI, nScene ? scene[i].name_str : c->cast[i].name_str, 240, 241, 246, 255);
      float w = (float)l.w + PAUSE_SCREEN_CHIP_PAD * 2.0f;
      GfxRect chip;
      if (x + w > PAUSE_SCREEN_X + larg) break;   // a single row
      chip.x = x; chip.y = y; chip.w = w; chip.h = PAUSE_SCREEN_CHIP_H;
      gfx_color(chip, 12.0f / PAUSE_SCREEN_CHIP_H, 1, 1, 1, 0.10f * a);
      txt_draw_alpha(l, x + PAUSE_SCREEN_CHIP_PAD,
                         y + (PAUSE_SCREEN_CHIP_H - (float)l.h) * 0.5f, a * 0.92f);
      x += w + PAUSE_SCREEN_CHIP_GAP;
    }
  }
}
