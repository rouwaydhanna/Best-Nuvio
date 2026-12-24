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
#include "guests.h"
#include "known_from.h"
#include "title_facts.h"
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

static int    visible;
static float  anim;            // 0..1, a entrada por mola
static Uint32 sinceWhen;     // when the condition started to hold; 0 = it doesn't hold
static int    idxItem = -1;
static char   epLine[220];
// QUICK INFO (Roro's pick, 2026-12-07): asked for with a key, so it comes up at
// once and even with the automatic pause screen switched off.
static int    alreadyRequest, forced;
// THE PEOPLE (Roro, 2026-12-24: "the main actors in the screen + the actors in this scene and
// those actors should be visually marked"). Whoever is in the scene (scene_cast.c) comes first
// and has a ring in the film's color; the rest of the cast fills the other places, dimmer.
// Who stands where is decided as the panel comes up. Recognized later: the ring comes to
// where they are, or they softly take the place of somebody without one. Nobody moves.
#define PAUSE_PEOPLE_MAX 8
typedef struct { SceneFace who, next; float ring, in; int leaving; } PausePlace;
static PausePlace place[PAUSE_PEOPLE_MAX];
static int    nPlaces, placesWide;       // placesWide: how many there is room for; 0 = not decided yet
static float  anyRing;                   // 1 = somebody has one: the others step back
static void updatePeople(float dt);

void pause_screen_already(void) { alreadyRequest = 1; }

void pause_screen_close(void) {
  visible = 0;
  anim = 0.0f;
  sinceWhen = 0;
  alreadyRequest = forced = 0;
  idxItem = -1;
  epLine[0] = 0;
  nPlaces = placesWide = 0; anyRing = 0.0f;
}

static void askAhead(void);
void pause_screen_update(float dt, Uint32 now, int canRaise, int idx,
                      const char *lineEp) {
  idxItem = idx;
  if (canRaise && sinceWhen && !visible) askAhead();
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

  // A panel on its way out keeps what it shows.
  if (visible) updatePeople(dt); else if (anim == 0.0f) nPlaces = placesWide = 0;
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

// WHO IS SHOWN without anybody recognized. On a series the leads are known faces, so up to
// two of the first four are this episode's guests, those with a photo first.
static int usualPeople(const CatItem *c, int season, int episode2, SceneFace *out, int max) {
  static Guest g[GUESTS_MAX];
  int nG = season > 0 ? guests_copy(c->imdb, season, episode2, g, GUESTS_MAX) : 0, mine[2], m = 0, n = 0;
  for (int photo = 1; photo >= 0; photo--)
    for (int i = 0; i < nG && m < 2; i++)
      if (!!g[i].photo[0] == photo) mine[m++] = i;
  for (int i = 0, k = 0; n < max && (i < c->nCast || k < m); ) {
    SceneFace *o = &out[n];
    if (k < m && (n >= 4 - m || i >= c->nCast)) {
      const Guest *who = &g[mine[k++]];
      snprintf(o->name_str, sizeof o->name_str, "%s", who->name_str); snprintf(o->photo, sizeof o->photo, "%s", who->photo);
      snprintf(o->role, sizeof o->role, "%s", who->role[0] ? who->role : i18n("Guest star")); o->tmdb = who->tmdb;
    } else {
      snprintf(o->name_str, sizeof o->name_str, "%s", c->cast[i].name_str); snprintf(o->photo, sizeof o->photo, "%s", c->cast[i].photo);
      snprintf(o->role, sizeof o->role, "%s", c->cast[i].role); o->tmdb = c->cast[i].tmdb; i++;
    }
    n++;
  }
  return n;
}
static int among(const SceneFace *all, int n, const char *name) {
  for (int i = 0; i < n; i++) if (!strcasecmp(all[i].name_str, name)) return 1;
  return 0;
}
// Four large faces, or six smaller ones when three or more are in the scene: the rest of
// the cast keeps some places. The older looks have one line of names.
static void updatePeople(float dt) {
  const CatItem *c = cat_item(idxItem);
  SceneFace there[SCENE_CAST_MAX], usual[PAUSE_PEOPLE_MAX];
  int n = scene_cast_found(there), season = 0, episode2 = 0, nUsual, rising = !placesWide;
  if (!c) { nPlaces = 0; return; }
  player_episode_current(&season, &episode2);
  if (rising) {
    placesWide = !player_light() ? PAUSE_PEOPLE_MAX : n >= 3 ? 6 : 4;
    for (int i = 0; i < n && nPlaces < placesWide; i++) place[nPlaces++] = (PausePlace){ .who = there[i], .ring = 1, .in = 1 };
    anyRing = n > 0;
  }
  // The cast can come later than the panel.
  nUsual = usualPeople(c, season, episode2, usual, PAUSE_PEOPLE_MAX);
  for (int i = 0; i < nUsual && nPlaces < placesWide; i++) {
    int twice = 0;
    for (int k = 0; k < nPlaces && !twice; k++) twice = !strcasecmp(place[k].who.name_str, usual[i].name_str) || (place[k].leaving && !strcasecmp(place[k].next.name_str, usual[i].name_str));
    if (!twice) place[nPlaces++] = (PausePlace){ .who = usual[i], .ring = among(there, n, usual[i].name_str), .in = rising };
  }
  for (int i = 0; i < n; i++) {
    int k = 0;
    while (k < nPlaces && strcasecmp(place[k].leaving ? place[k].next.name_str : place[k].who.name_str, there[i].name_str)) k++;
    if (k < nPlaces) continue;
    for (k = nPlaces - 1; k >= 0 && (place[k].leaving || among(there, n, place[k].who.name_str)); k--) { }
    if (k >= 0) { place[k].leaving = 1; place[k].next = there[i]; }
  }
  for (int k = 0; k < nPlaces; k++) {
    PausePlace *p = &place[k];
    if (p->leaving && p->in < .03f) { p->who = p->next; p->leaving = 0; p->ring = 1; }
    p->in = anim_spring(p->in, p->leaving ? 0.0f : 1.0f, dt, NV_SPRING_BLUR);
    p->ring = anim_spring(p->ring, !p->leaving && among(there, n, p->who.name_str) ? 1.0f : 0.0f, dt, NV_SPRING_BLUR);
  }
  anyRing = anim_spring(anyRing, n > 0 ? 1.0f : 0.0f, dt, NV_SPRING_BLUR);
}

// Where one knows them from is asked for as soon as the film stands still: by the time the
// panel comes up it is simply there.
static void askAhead(void) {
  const CatItem *c = cat_item(idxItem);
  SceneFace who[4];
  KnownFrom k;
  int season = 0, episode2 = 0, n;
  if (!c || !player_light()) return;
  player_episode_current(&season, &episode2);
  n = usualPeople(c, season, episode2, who, 4);
  for (int i = 0; i < n; i++) known_from(who[i].tmdb, c, who[i].role, &k);
}

// THE FACTS under the ring: a word and its answer, a line each. What isn't known has no
// line. A value too long for the column loses its last part ("Drama, Crime" > "Drama").
#define PAUSE_FACTS_X   1244.0f
#define PAUSE_FACTS_END 1824.0f
static void pauseFacts(const CatItem *c, int season, int episode2, const char *aired, float a, Uint32 now) {
  static RevealArt arriving;
  char director[96] = "", genres[96], age[16];
  TitleFacts f;
  float col = 0, y = 802;
  int creator = 0, have = title_facts_copy(c->imdb, &f);
  if (have <= 0) memset(&f, 0, sizeof f);
  a *= reveal_art(&arriving, have >= 0, now);
  if (season > 0) guests_director(c->imdb, season, episode2, director, sizeof director);
  if (!director[0]) {
    snprintf(director, sizeof director, "%s", f.director[0] ? f.director : c->direction);
    creator = season > 0 && f.director[0];
  }
  title_facts_genres(c->genre_name, 3, genres, sizeof genres);
  if (!genres[0]) snprintf(genres, sizeof genres, "%s", f.genres);
  snprintf(age, sizeof age, "%s", f.age[0] ? f.age : c->age_rating);
  if (age[0] && strspn(age, "0123456789") == strlen(age)) strcat(age, "+");
  const char *line[4][2] = { { i18n(creator ? "Created by" : "Director"), director }, { i18n("Genre"), genres },
                             { i18n("Age rating"), age },
                             { i18n(season > 0 ? "Aired" : "Music"), season > 0 ? aired : f.music } };
  for (int i = 0; i < 4; i++)
    if (line[i][1][0]) col = fmaxf(col, film_line(TXT_DK_LABEL, line[i][0], 0).w + 28.0f);
  for (int i = 0; i < 4; i++) {
    char s[96], *comma;
    float room = PAUSE_FACTS_END - PAUSE_FACTS_X - col;
    if (!line[i][1][0]) continue;
    snprintf(s, sizeof s, "%s", line[i][1]);
    while (film_line(TXT_DK_END, s, 0).w > room && (comma = strrchr(s, ',')) != NULL) *comma = 0;
    film_ink_on(film_line(TXT_DK_LABEL, line[i][0], 0), PAUSE_FACTS_X, y + 50, 50, film_light(FILM_LIT), a);
    film_ink_on(film_line(TXT_DK_END, s, room), PAUSE_FACTS_X + col, y + 50, 50, FILM_WHITE, a);
    y += 52;
  }
}

// The photo, and beside it the name, the character and what they have been seen in. Place
// `i`, two in a row: two rows of large faces, or three of smaller ones, and then there is no
// room for the third line.
static void drawPerson(int i, const PausePlace *p, const CatItem *c, float a, Uint32 now) {
  static struct { RevealArt photo, from; char name_str[64]; } seen[PAUSE_PEOPLE_MAX];
  const float *lit = film_light(FILM_LIT);
  const SceneFace *who = &p->who;
  int small = placesWide > 4;
  GLuint tex = who->photo[0] ? tex_get_larg(who->photo, 124) : 0;
  const char *from = small ? "" : known_from_text(who->tmdb, c, who->role);
  float in, more, d = small ? 76.0f : 116.0f, ring = p->ring, back = 1.0f - .42f * anyRing * (1 - ring);
  GfxRect disc = { 100.0f + (i % 2) * 490.0f, 764.0f + (i / 2) * (small ? 90.0f : 136.0f), d, d };
  float x = disc.x + d + 24.0f, mid = disc.y + d * .5f;
  TxtLine l = film_line(TXT_DK_END, who->name_str, 0);
  if (strcmp(seen[i].name_str, who->name_str)) { memset(&seen[i], 0, sizeof seen[i]); snprintf(seen[i].name_str, sizeof seen[i].name_str, "%s", who->name_str); }
  in = reveal_art(&seen[i].photo, tex != 0, now); more = small ? 0 : reveal_art(&seen[i].from, from[0] != 0, now);
  a *= p->in;
  // The ring stands a little off the face, with some light around it.
  if (ring > .01f) {
    float off = small ? 7.0f : 8.0f;
    GfxRect r = { disc.x - off, disc.y - off, d + 2 * off, d + 2 * off };
    film_glow(r, r.h * .5f, 26, .55f * ring * a);
    gfx_ring(r, .5f, small ? 4.0f : 5.0f, lit[0], lit[1], lit[2], ring * a);
  }
  a *= back;
  gfx_color(disc, .5f, .10f, .10f, .11f, a);
  if (tex) {
    gfx_tex_aspect_current = tex_aspect(who->photo);
    gfx_rect(disc, tex, GFX_AVATAR, 0, 0, 0, 0, 0, 0, 0, a * in);
    gfx_tex_aspect_current = 0;
  } else if (!who->photo[0] || tex_failed(who->photo)) film_initials(who->name_str, disc.x + d * .5f, mid, d * .0026f, a);
  if (l.w > 340) l = film_line(TXT_DK_LABEL, who->name_str, 340);
  mid -= 19.0f * more;                  // the lines make room as the third one arrives
  film_ink_on(l, x, who->role[0] ? mid + 1 : mid + 22, 44, FILM_WHITE, a);
  if (who->role[0]) film_ink_on(film_line(TXT_DK_LABEL, who->role, 340), x, mid + 42, 40, lit, a);
  if (more > 0) film_ink_on(film_line(TXT_DK_SUB, from, i % 2 ? 420 : 344), x, who->role[0] ? mid + 80 : mid + 61, 38, FILM_WHITE, .8f * a * more);
}

// THE PAUSE SCREEN OF "FILM LIGHT" (Settings > Playback > Player controls). The same facts
// in letters that read from the sofa, over the film darkened in its own color, and on the
// right a ring of light that is as long as what has been watched.
static void drawInLight(const CatItem *c, float a, Uint32 now) {
  const char *art = hero_art_logo_session(c), *name = strstr(epLine, " \xc2\xb7 "), *story = c->synopsis, *aired = "";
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
      if (e && e->season == season && e->episode2 == episode2) { aired = e->data; if (e->synopsis[0]) story = e->synopsis; break; }
    }
  if (a < .99f) txt_boost(10);      // every line arrives in the same frame
  film_light(FILM_DEEP);
  gfx_rect((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0, GFX_FILM_VEIL, 1, 0, 1, 0, 0, 0, 0, a);

  localtime_r(&t, &lt); strftime(at, sizeof at, "%H:%M", &lt);
  l = film_line(TXT_DK_TITLE, at, 0);
  film_ink(l, NV_SCREEN_W - 96.0f - l.w, 54.0f + (56 - l.h) * .5f, FILM_WHITE, a);
  if (logo) {
    float ar = tex_aspect(art), w = 700.0f, h = ar > 0 ? w / ar : 175.0f;
    if (h > 184.0f) { h = 184.0f; w = h * ar; }
    gfx_rect((GfxRect){ 96, 64, w, h }, logo, tex_brand_dark(art) ? GFX_BRAND : GFX_TEXT, 0, 0, 0, 0, 1, 1, 1, a);
  } else film_ink_on(film_name(c->title_text, 1100), 96, 244, 94, FILM_WHITE, a);
  if (name && name[4]) film_ink_on(film_name(name + 4, 1100), 96, 370, 94, FILM_WHITE, a);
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
  if (facts[0]) film_ink_on(film_line(TXT_DK_TEXT, facts, 1100), 96, 428 - up, 50, film_light(FILM_LIT), a);
  if (story[0]) txt_block(TXT_DK_TEXT, story, 241, 240, 238, 96, 446 - up, 940, 54, a, up > 0 ? 6 : 4);

  // The people, each with the name of the character. A drawn film has nobody's face in it:
  // there it is the voices, with whom they speak for. The heading says what the ring means.
  if (nPlaces) {
    const float *lit = film_light(FILM_LIT);
    film_ink_on(film_line(TXT_DK_LABEL, i18n(scene_cast_drawn_title(idxItem) ? "Voice cast" : "Cast"), 0), 96, 742, 38, lit, a * (1 - anyRing));
    gfx_ring((GfxRect){ 98, 710, 24, 24 }, .5f, 4, lit[0], lit[1], lit[2], a * anyRing);
    film_ink_on(film_line(TXT_DK_LABEL, i18n("In this scene"), 0), 134, 742, 38, lit, a * anyRing);
    for (int i = 0; i < nPlaces; i++) drawPerson(i, &place[i], c, a, now);
  }

  if (left) {
    float w;
    gfx_film_ring(1480, 520, 236, (float)fmin(1, pos / dur), a);
    snprintf(s, sizeof s, "%d", left);
    w = film_figures(s, 0, 0, 1.09f, 0, FILM_WHITE, 0);
    film_figures(s, 1480 - w * .5f, 495 - film_figures_h(1.09f) * .5f, 1.09f, 0, FILM_WHITE, a);
    l = film_line(TXT_DK_TITLE, i18n("min left"), 0);
    film_ink(l, 1480 - l.w * .5f, 570 + (60 - l.h) * .5f, film_light(FILM_LIT), a);
  }
  pauseFacts(c, season, episode2, aired, a, now);   // over the ring's glow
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
  hasCast = nPlaces > 0;
  if (hasCast) {
    lCast = txt_line(TXT_MINI, anyRing > .5f ? "In this scene" : scene_cast_drawn_title(idxItem) ? "Voice cast" : "Cast", 226, 228, 234, 255);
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
    for (i = 0; i < nPlaces; i++) {
      TxtLine l = txt_line(TXT_MINI, place[i].who.name_str, 240, 241, 246, 255);
      float on = a * place[i].in * (1.0f - .5f * anyRing * (1 - place[i].ring));
      float w = (float)l.w + PAUSE_SCREEN_CHIP_PAD * 2.0f;
      GfxRect chip;
      if (x + w > PAUSE_SCREEN_X + larg) break;   // a single row
      chip.x = x; chip.y = y; chip.w = w; chip.h = PAUSE_SCREEN_CHIP_H;
      gfx_color(chip, 12.0f / PAUSE_SCREEN_CHIP_H, 1, 1, 1, 0.10f * on);
      txt_draw_alpha(l, x + PAUSE_SCREEN_CHIP_PAD,
                         y + (PAUSE_SCREEN_CHIP_H - (float)l.h) * 0.5f, on * 0.92f);
      x += w + PAUSE_SCREEN_CHIP_GAP;
    }
  }
}
