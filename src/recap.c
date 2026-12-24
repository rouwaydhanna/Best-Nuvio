// "Where were we?", the card before an episode. See recap.h.
#include "recap.h"
#include "anim.h"
#include "app.h"
#include "catalog.h"
#include "eyes.h"
#include "film_light.h"
#include "gfx.h"
#include "hero_art.h"
#include "lang.h"
#include "layout.h"
#include "player.h"
#include "pointer.h"
#include "progress.h"
#include "recap_rules.h"
#include "recap_scenes.h"
#include "reveal.h"
#include "settings.h"
#include "tex_cache.h"
#include "text.h"
#include "trakt_watched.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LIST_WAIT_MS   6000u   // for the show's list of episodes
#define PICTURE_WAIT_MS 900u   // for the big picture, before the card comes without it
#define AFTER_OK_MS     700u   // a second OK right after the first would pause the film
#define SHOWN_MAX        16
#define SHOWN_FOR_MS  (6LL * 3600 * 1000)

// ASKING: the show is due, but not which episode. UP: on the screen. AWAY: started before
// the source was there, it fades into the ordinary opening screen. STAYS: started, and it
// is part of what the film fades in from.
enum { NOTHING, ASKING, UP, AWAY, STAYS };
static int state;
static Uint32 since, startedAt;
static float k;                       // how much of it is there
static long long lastMs;              // when the show was watched last
static RecapEp last;                  // and which episode that was, 0 when nobody knows
// Shown a moment ago: another source, or the next episode, is not a new evening.
static struct { char id[64]; long long at; } shown[SHOWN_MAX];

// What is on the card. A copy: the catalog can be swapped under it.
static struct {
  char id[64], name[160], facts[160], button[96], story[420], thumb[512], big[512], backdrop[512];
  int stopped;
} card;
static unsigned readMs;               // how long it stays, 0 = until OK
static Uint32 readAt;
static float sweep, sweepA, statusA;

int recap_holds(void)   { return state == ASKING || state == UP; }
int recap_is_open(void) { return state == UP; }
float recap_shown(void) { return state == NOTHING || state == ASKING ? 0.0f : anim_smooth(k); }
// The pictures cross; the texts take turns, or two of them would lie over each other.
float recap_cover_text(void) { return state == NOTHING || state == ASKING ? 1.0f : anim_smooth(1.0f - anim_clamp(k / .45f, 0.0f, 1.0f)); }
static float ownText(void) { return state == NOTHING || state == ASKING ? 0.0f : anim_smooth(anim_clamp((k - .4f) / .6f, 0.0f, 1.0f)); }

void recap_close(void) {
  if (state == NOTHING) return;
  state = NOTHING; k = 0.0f;
  recap_scenes_close();
}
void recap_seen(void) { if (state == STAYS) recap_close(); }

// Less than this is a start by accident (cw_state_visible has the same floor).
static int onlySeconds(const ProgLog *r) { return r->posSec < 60 && prog_fraction(r) < .02; }

// When this show was watched last and which episode it was, from everything that knows: this
// TV and the account's own list, the card in Continue Watching, and Trakt.
static void lastWatched(const CatItem *c) {
  ProgLog *all = calloc(PROG_MAX, sizeof *all);
  char id[64];
  long long trakt = trakt_watched_last_ms(c->imdb);
  lastMs = 0; last = (RecapEp){ 0, 0 };
  prog_content_id(id, sizeof id, c->imdb, NULL, NULL);
  if (all) {
    int n = prog_read(all, PROG_MAX);           // newest first
    for (int i = 0; i < n && !lastMs; i++)
      if (!strcmp(all[i].contentId, id) && !onlySeconds(&all[i])) {
        lastMs = all[i].lastWatchedMs;
        last = (RecapEp){ all[i].season, all[i].episode2 };
      }
    free(all);
  }
  if (c->resumedMs > lastMs) {
    lastMs = c->resumedMs;
    // The card of a finished episode already names the one after it.
    last = c->resumeFollowing ? (RecapEp){ 0, 0 } : (RecapEp){ c->season, c->episode2 };
  }
  // Trakt writes down the end of what was watched here too, a little later than this TV.
  if (trakt > lastMs + 6LL * 3600 * 1000) last = (RecapEp){ 0, 0 };
  if (trakt > lastMs) lastMs = trakt;
}

static int shownBefore(const char *id, long long now) {
  for (int i = 0; i < SHOWN_MAX; i++)
    if (shown[i].at && now - shown[i].at < SHOWN_FOR_MS && !strcmp(shown[i].id, id)) return 1;
  return 0;
}
static void remember(const char *id, long long now) {
  int slot = 0;
  for (int i = 1; i < SHOWN_MAX; i++) if (shown[i].at < shown[slot].at) slot = i;
  snprintf(shown[slot].id, sizeof shown[slot].id, "%s", id);
  shown[slot].at = now;
}

void recap_open(int idx) {
  const CatItem *c = cat_item(idx);
  recap_close();
  if (settings_recap() == RECAP_OFF || !c || strcmp(c->kind, "series") || !c->imdb[0]) return;
  if (shownBefore(c->imdb, prog_now_ms())) return;
  lastWatched(c);
  printf("[recap] %s: last watched %d days ago, S%dE%d\n", c->imdb,
         lastMs ? (int)((prog_now_ms() - lastMs) / 86400000LL) : -1, last.season, last.episode);
  fflush(stdout);
  if (!recap_due(lastMs, prog_now_ms(), settings_recap())) return;
  state = ASKING; since = SDL_GetTicks();
}

// "48 min", "1h 2min" in seconds.
static double secondsOf(const char *s) {
  double sec = 0;
  for (; s && *s; s++) {
    double v = 0;
    if (*s < '0' || *s > '9') continue;
    while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0');
    while (*s == ' ') s++;
    sec += v * (*s == 'h' ? 3600 : 60);
    if (!*s) break;
  }
  return sec;
}

// The episode's own picture for the whole screen: Settings > Picture quality rules its size.
static void bigPicture(const CatItem *c, const CatEp *e) {
  const char *t = strstr(e->thumb, "/t/p/w780/"), *u = NULL;
  if (t) {
    snprintf(card.big, sizeof card.big, "%.*s/t/p/w1280/%s", (int)(t - e->thumb), e->thumb, t + 10);
    return;
  }
  if (!e->thumb[0] || strstr(e->thumb, "episodes.metahub.space")) {
    CatItem ep = *c;
    ep.season = e->season; ep.episode2 = e->episode2;
    u = hero_art_url_episode(&ep);
  }
  snprintf(card.big, sizeof card.big, "%s", u ? u : e->thumb);
}

static void factsLine(int season, int episode, double stoppedAt) {
  char ago[64];
  int many = 0;
  size_t n = (size_t)snprintf(card.facts, sizeof card.facts, i18n("Season %d, episode %d"), season, episode);
  switch (recap_ago(lastMs, prog_now_ms(), &many)) {
    case RECAP_AGO_DAYS:   snprintf(ago, sizeof ago, i18n("%d days ago"), many); break;
    case RECAP_AGO_WEEKS:  snprintf(ago, sizeof ago, i18n("%d weeks ago"), many); break;
    case RECAP_AGO_MONTHS: snprintf(ago, sizeof ago, i18n("%d months ago"), many); break;
    case RECAP_AGO_YEAR:   snprintf(ago, sizeof ago, "%s", i18n("over a year ago")); break;
    default:               snprintf(ago, sizeof ago, i18n("%d years ago"), many); break;
  }
  if (n >= sizeof card.facts) return;
  n += (size_t)snprintf(card.facts + n, sizeof card.facts - n, "   %s", ago);
  if (card.stopped && n < sizeof card.facts) {
    snprintf(card.facts + n, sizeof card.facts - n, "   ");
    n += 3;
    if (n < sizeof card.facts)
      snprintf(card.facts + n, sizeof card.facts - n, i18n("You stopped after %d min"), (int)(stoppedAt / 60 + .5));
  }
}

// The show's episodes are here: which one the card is about, and what it says.
static void decide(const RecapNow *w, Uint32 now) {
  const CatItem *c = cat_item(w->idx);
  const CatEp *e = NULL;
  int n = cat_n_episodes(w->idx), what;
  RecapEp *list = calloc((size_t)n, sizeof *list), pick, target = { w->season, w->episode };
  ProgLog log;
  char key[96];
  double dur = 0;
  state = NOTHING;
  if (!list) return;
  for (int i = 0; i < n; i++) {
    const CatEp *x = cat_episode(w->idx, i);
    if (x) list[i] = (RecapEp){ x->season, x->episode2 };
  }
  what = recap_pick(list, n, target, last, w->resume, w->dur, &pick);
  free(list);
  if (!c || what == RECAP_NONE) return;
  for (int i = 0; i < n && !e; i++) {
    const CatEp *x = cat_episode(w->idx, i);
    if (x && x->season == pick.season && x->episode2 == pick.episode) e = x;
  }
  // A name alone reminds nobody of anything.
  if (!e || (!e->synopsis[0] && !e->thumb[0])) return;

  memset(&card, 0, sizeof card);
  card.stopped = what == RECAP_STOPPED;
  snprintf(card.id, sizeof card.id, "%s", c->imdb);
  if (e->name_str[0]) snprintf(card.name, sizeof card.name, "%s", e->name_str);
  else snprintf(card.name, sizeof card.name, i18n("Episode %d"), e->episode2);
  snprintf(card.story, sizeof card.story, "%s", e->synopsis);
  snprintf(card.thumb, sizeof card.thumb, "%s", e->thumb);
  { const char *b = hero_art_url(c); snprintf(card.backdrop, sizeof card.backdrop, "%s", b ? b : ""); }
  bigPicture(c, e);
  factsLine(pick.season, pick.episode, w->resume);
  if (card.stopped) snprintf(card.button, sizeof card.button, i18n("Resume episode %d"), w->episode);
  else if (w->season == pick.season) snprintf(card.button, sizeof card.button, i18n("Play episode %d"), w->episode);
  else snprintf(card.button, sizeof card.button, i18n("Play season %d, episode %d"), w->season, w->episode);

  // Seekr finds the right pictures by the length of the file: the one that was watched here
  // knows it best.
  prog_key(key, sizeof key, c->imdb, pick.season, pick.episode);
  if (prog_by_key(key, &log)) dur = log.durSec;
  if (dur < 60) dur = secondsOf(e->duration);
  recap_scenes_request(c->imdb, c->tmdb, pick.season, pick.episode, dur,
                       card.stopped && dur > 0 ? anim_clamp((float)(w->resume / dur), .05f, .95f) : 1.0, e->thumb);

  remember(c->imdb, prog_now_ms());
  state = UP; since = now; k = 0.0f;
  readMs = recap_read_ms(card.story); readAt = 0;
  sweep = 0.0f; sweepA = 1.0f; statusA = w->ready ? 0.0f : 1.0f;
  printf("[recap] S%dE%d before S%dE%d, %u ms to read\n", pick.season, pick.episode, w->season, w->episode, readMs);
  fflush(stdout);
}

// The best of the big picture, the small one and the title's that is not known to be missing.
static const char *picture(void) {
  if (card.big[0] && !tex_failed(card.big)) return card.big;
  if (card.thumb[0] && !tex_failed(card.thumb)) return card.thumb;
  return card.backdrop;
}

static void start(Uint32 now, int ready) {
  state = ready ? STAYS : AWAY;
  startedAt = now;
  printf("[recap] %s\n", ready ? "starts" : "closed, the source is not there yet");
  fflush(stdout);
}

// The event that opened the card can be younger than the frame it is drawn in.
static Uint32 passed(Uint32 now, Uint32 from) { return (Sint32)(now - from) > 0 ? now - from : 0; }

static int pressed;
void recap_update(float dt, Uint32 now, const RecapNow *n) {
  if (state == NOTHING) return;
  if (n->gone) {                      // the error takes the screen; on the way out nothing moves
    if (state == ASKING) recap_close();
    return;
  }
  if (dt > 0.033f) dt = 0.033f;
  if (state == ASKING) {
    if (cat_n_episodes(n->idx) > 0) decide(n, now);
    else if (n->ready || passed(now, since) > LIST_WAIT_MS) { printf("[recap] the episodes did not come in time\n"); recap_close(); }
    pressed = 0;
    if (state != UP) return;
  }
  statusA = anim_spring(statusA, n->ready ? 0.0f : 1.0f, dt, NV_SPRING_FOCUS);
  if (state == AWAY) {
    k = anim_policy_reduced ? 0.0f : k - dt / 0.40f;
    if (k <= 0.0f) recap_close();
    return;
  }
  if (state == STAYS) return;

  // Over the opening screen, once that is there and the picture is too.
  if (k < 1.0f) {
    const char *p = picture();
    int there = !p[0] || tex_get_hero(p) != 0 || passed(now, since) > PICTURE_WAIT_MS;
    if (k > 0.0f || (there && !app_snap_active())) k = anim_policy_reduced ? 1.0f : anim_clamp(k + dt / 0.55f, 0.0f, 1.0f);
  } else if (!readAt) readAt = now ? now : 1;
  if (readMs && readAt) sweep = anim_clamp((float)passed(now, readAt) / (float)readMs, 0.0f, 1.0f);
  if (!readMs) sweepA = anim_spring(sweepA, 0.0f, dt, NV_SPRING_FOCUS);
  if (pressed) start(now, n->ready);
  else if (readMs && sweep >= 1.0f && n->ready) start(now, 1);
}

int recap_event(SDL_Keycode key) {
  int ok = key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_SPACE || key == SDLK_PAUSE || key == SDLK_AUDIOPLAY;
  if (state == AWAY || state == STAYS) return ok && passed(SDL_GetTicks(), startedAt) < AFTER_OK_MS ? RECAP_EATEN : RECAP_NOT_MINE;
  if (state != UP) return RECAP_NOT_MINE;
  if (key == SDLK_ESCAPE || key == SDLK_AC_BACK || key == SDLK_BACKSPACE || key == SDLK_DELETE) return RECAP_LEAVE;
  if (ok) pressed = 1;
  // Any other key: somebody is reading, and nothing starts by itself any more.
  else readMs = 0;
  return RECAP_EATEN;
}

// --- the drawing ------------------------------------------------------------------

void recap_draw_back(float a, Uint32 now) {
  static RevealArt art;
  static char artOf[512];
  const char *p;
  GLuint t;
  float in;
  a *= recap_shown();
  if (a <= 0.003f) return;
  p = picture();
  if (strcmp(artOf, p)) { snprintf(artOf, sizeof artOf, "%s", p); reveal_settled(&art); }
  t = p[0] ? tex_get_hero(p) : 0;
  in = reveal_art(&art, t != 0, now);
  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0, NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, a);
  if (!t) return;
  gfx_tex_aspect_current = tex_aspect(p);
  gfx_drift(settings_art_drift());
  gfx_rect((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, t, GFX_HERO_FULL, 0, 0, 1.0f, 0, 0, 0, 0, a * in);
  gfx_drift(0);
  gfx_tex_aspect_current = 0.0f;
}

#define SCENE_H   182.0f
#define SCENE_GAP  22.0f
#define SCENE_Y  (NV_SCREEN_H - 48.0f - SCENE_H)
#define BUTTON_H   76.0f
#define TEXT_W   1080.0f
#define TEXT_STEP  44.0f

static void drawScenes(float x, float a, Uint32 now) {
  static RevealArt in[RECAP_SCENES];
  static char of[96];
  const float w = (NV_SCREEN_W - 2.0f * x - SCENE_GAP * (RECAP_SCENES - 1)) / RECAP_SCENES;   // margin to margin
  if (strcmp(of, card.id)) { snprintf(of, sizeof of, "%s", card.id); memset(in, 0, sizeof in); }
  for (int i = 0; i < RECAP_SCENES; i++) {
    GfxRect r = { x + (float)i * (w + SCENE_GAP), SCENE_Y, w, SCENE_H };
    float aspect, here;
    GLuint t = recap_scenes_picture(i, w, &aspect);
    here = a * reveal_art(&in[i], t != 0, now);
    if (!t || here <= 0.003f) continue;
    gfx_tex_aspect_current = aspect; gfx_card_force_cover_current = 1;
    gfx_rect(r, t, GFX_CARD, 0, 0, 0, 16.0f / SCENE_H, 1.0f, 1.0f, 1.0f, here);
    gfx_tex_aspect_current = 0; gfx_card_force_cover_current = 0;
  }
}

static void clicked(int a, int b) { (void)a; (void)b; if (state == UP) pressed = 1; }
static float drawButton(float x, float y, const float lit[3], float a) {
  TxtLine l = film_line(TXT_DK_WORD, card.button, 700);
  GfxRect r = { x, y, (float)l.w + 88.0f, BUTTON_H };
  film_glow(r, BUTTON_H * .5f, 50, .55f * a);
  gfx_color(r, .5f, lit[0], lit[1], lit[2], a);
  if (sweep > 0.0f && sweepA > 0.004f) {
    gfx_crop(r.x, r.y, r.w * sweep, r.h);
    gfx_color(r, .5f, 0, 0, 0, .22f * sweepA * a);
    gfx_no_crop();
  }
  film_ink(l, r.x + 44, r.y + (BUTTON_H - (float)l.h) * .5f, FILM_INK, a);
  if (pointer_active() && state == UP) pointer_target(r.x, r.y, r.w, r.h, NULL, clicked, 0, 0);
  return r.x + r.w;
}

void recap_draw(float a, const char *status, Uint32 now) {
  static char said[64];
  float x = settings_content_x(), y = NV_ONE_TEXT_Y, accent[3], right;
  const float *lit = accent;
  TxtLine l;
  float room;
  int lines;
  a *= ownText();
  if (a <= 0.003f) return;
  if (a < .99f) txt_boost(10);        // every line arrives in the same frame
  if (player_light()) lit = film_light(FILM_LIT);
  else settings_accent(&accent[0], &accent[1], &accent[2]);

  l = film_line(TXT_DK_TEXT, i18n("Where were we?"), 0);
  film_ink_on(l, x, y + 32, 42, lit, a);
  film_ink_on(film_line(TXT_DK_TEXT, card.facts, 1100), x + (float)l.w + 36.0f, y + 32, 42, FILM_SOFT, a);
  film_ink_on(film_line(TXT_DK_NAME, card.name, 1300), x, y + 118, 84, FILM_WHITE, a);
  y += 132.0f;
  lines = (int)((SCENE_Y - 22.0f - BUTTON_H - 18.0f - y) / TEXT_STEP + .05f);
  if (card.story[0])
    y += txt_block(TXT_DK_TEXT, card.story, 241, 240, 238, x, y, TEXT_W, TEXT_STEP, a, lines < 2 ? 2 : lines);
  // A short story leaves room to breathe above the button.
  room = SCENE_Y - 22.0f - BUTTON_H - y;
  y += room < 18.0f ? 18.0f : room > 60.0f ? 32.0f : 18.0f + (room - 18.0f) / 3.0f;
  right = drawButton(x, y, lit, a);
  // What it said last stays while it fades. The eyes are wide open: their lids are dark
  // discs, which show over a picture.
  if (status) snprintf(said, sizeof said, "%s", status);
  if (said[0] && statusA > 0.004f) {
    float cy = y + BUTTON_H * .5f, tx = right + 36.0f;
    l = film_line(TXT_DK_LABEL, said, 0);
    if (eyes_quiet()) { eyes_waiting(tx + 48.0f, cy, 24.0f, a * statusA, 1.0f, 0, now); tx += 118.0f; }
    film_ink(l, tx, cy - (float)l.h * .5f, FILM_WHITE, .85f * a * statusA);
  }
  drawScenes(x, a, now);
}
