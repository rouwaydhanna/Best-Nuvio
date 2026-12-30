#include "deck.h"
#include "anim.h"
#include "badges.h"
#include "episodes.h"
#include "eyes.h"
#include "film_light.h"
#include "gfx.h"
#include "guests.h"
#include "source_card.h"
#include "hero_art.h"
#include "known_from.h"
#include "intro.h"
#include "lang.h"
#include "layout.h"
#include "person.h"
#include "player.h"
#include "pointer.h"
#include "queue.h"
#include "reveal.h"
#include "scene_cast.h"
#include "seekr.h"
#include "settings.h"
#include "sleep.h"
#include "streams.h"
#include "tex_cache.h"
#include "text.h"
#include "tracks.h"
#include "video.h"
#include "watched_ep.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <time.h>

// Everything is placed on the 1920 x 1080 page Roro approved: what a number says there
// it says here. Three states share the pieces: the controls, a row open, seeking.
#define SIDE     96.0f
#define WIDE     1728.0f
#define ROW_Y    768.0f
#define CARD_H   268.0f        // every card: its words are inside, so nothing hangs under the row
#define GAP      28.0f
#define SOURCE_W 468.0f
#define SLIDE    60.0f

// In the order they stand on screen: what is changed most often first.
enum { W_SUBS, W_AUDIO, W_EPISODES, W_QUEUE, W_CAST, W_SOURCE, W_PICTURE, W_N };
static const char *WORD[W_N] = { "Subtitles", "Audio", "Episodes", "Up next", "Cast", "Source", "Picture" };

// What the cards of a row stand for. Below these, a key is an index: the episode in the
// catalog, the person, the audio track, the source...
enum { K_BEFORE = 100001, K_AFTER, K_TIMING, K_SIZE, K_COLOR, K_ALL_SUBS, K_ALL_SOURCES,
       K_SHAPE, K_SPEED, K_SLEEP, K_START, K_INFO, K_EMPTY, K_GUEST = 200000, K_PICK = 300000 };
#define ROW_MAX 640
typedef struct {
  int word, person, season, n, at, key[ROW_MAX];
  float x, v;                          // how far it is scrolled, and how fast
} Row;
static Row rows[2];                    // the row shown, and the one it took the place of
static int live;                       // which is which
static float swapK = 1.0f; static int swapDir = 1;
static int isOpen, inRow, word, edit, hover, fresh = 1;
static int personAt; static char personName[64];
static float kPos, vPos;                 // where the eye is: it glides to the moment
static float kRow, vRow, kSeek, vSeek, kShown, kPlay = 1.0f, kSkip, kLook, kIn;
static char skipText[64]; static float skipFill; static int skipCredits;
static RevealFocus focW[W_N], focWin[W_N], focC[2][32], focMark[4];
static RevealArt artC[2][32], fromC[2][32];
static TracksPick picks[10]; static int nPicks;
static int order[9], nOrder, orderOf = -1;
static Guest guests[GUESTS_MAX]; static int nGuests;
// Who of the cast is in the scene (scene_cast.c): they stand first and have a ring in the
// film's color, the others are dimmer. The order is made when the row opens; whoever is
// recognized later gets the ring where they are.
static SceneFace there[SCENE_CAST_MAX]; static int nThere;
static int firstKey[SCENE_CAST_MAX], nFirst;
static float ringC[2][32], anyThere; static int ringFresh;
static DeckAsk asked;
static DeckNow seen;                   // of this frame, for the clicks

void deck_reset(void) {
  isOpen = inRow = edit = hover = 0; fresh = 1; word = 0;
  kRow = vRow = kSeek = vSeek = kShown = kSkip = kLook = kIn = 0.0f;
  swapK = 1.0f; rows[0].n = rows[1].n = 0; orderOf = -1; nGuests = nThere = nFirst = 0; anyThere = 0.0f;
  memset(&asked, 0, sizeof asked);
}
int deck_row_is_open(void) { return isOpen; }
const char *deck_word(void) { return isOpen ? WORD[word] : ""; }
DeckAsk deck_clicked(void) { DeckAsk a = asked; memset(&asked, 0, sizeof asked); return a; }

// --- the words ---------------------------------------------------------------

// The cast comes with the title's details, often after the film has started: from the
// catalog, not from the copy made when it was opened.
static const CatItem *people(const DeckNow *n) {
  const CatItem *c = cat_item(n->idx);
  return c && n->c && !strcmp(c->imdb, n->c->imdb) && c->nCast > 0 ? c : n->c;
}

static const char *castName(const DeckNow *n, int k) {
  if (k >= K_GUEST) return k - K_GUEST < nGuests ? guests[k - K_GUEST].name_str : "";
  return n->c && k >= 1 && k <= people(n)->nCast ? people(n)->cast[k - 1].name_str : "";
}
static int isThere(const DeckNow *n, int k) {
  const char *name = castName(n, k);
  for (int i = 0; i < nThere && name[0]; i++) if (!strcasecmp(there[i].name_str, name)) return 1;
  return 0;
}
static void whoFirst(const DeckNow *n) {
  nFirst = 0;
  for (int t = 0; t < nThere; t++) {
    int all = n->c ? people(n)->nCast : 0;
    for (int i = 0; i < all + nGuests; i++) {
      int k = i < all ? i + 1 : K_GUEST + i - all;
      if (!strcasecmp(there[t].name_str, castName(n, k))) { firstKey[nFirst++] = k; break; }
    }
  }
}
static int isFirst(int k) { for (int i = 0; i < nFirst; i++) if (firstKey[i] == k) return 1; return 0; }

static int queueOf(const CatItem *c, int *out, int max) {
  int n = 0;
  for (int i = 0; i < queue_n() && n < max; i++) {
    const QueueItem *q = queue_item(i);
    if (q && !(c && c->imdb[0] && !strcmp(q->imdb, c->imdb))) out[n++] = i;
  }
  return n;
}
static int hasWord(int w, const DeckNow *n) {
  int o[1];
  switch (w) {
    case W_EPISODES: return n->season > 0;
    case W_QUEUE:    return n->season <= 0 && queueOf(n->c, o, 1) > 0;
    case W_CAST:     return n->c && (people(n)->nCast > 0 || nGuests > 0);
    default:         return 1;
  }
}
static int wordStep(int w, int dir, const DeckNow *n) {
  for (int i = w + dir; i >= 0 && i < W_N; i += dir) if (hasWord(i, n)) return i;
  return w;
}
static const float SPEEDS[] = { 0.75f, 1.0f, 1.25f, 1.5f, 2.0f };
static int speedAt(void) {
  int best = 1;
  for (int i = 0; i < 5; i++)
    if (fabs(SPEEDS[i] - video_speed_current()) < fabs(SPEEDS[best] - video_speed_current())) best = i;
  return best;
}
static const char *sizeName(const Stream *s) {
  return s->height_px >= 2000 ? "4K" : s->height_px >= 1080 ? "1080p" : s->height_px >= 720 ? "720p" : s->height_px > 0 ? "SD" : "?";
}
static const char *hdrName(const Stream *s) {
  static char name[24];
  const char *h = s->dolbyVision ? "Dolby Vision" : badges_source_hdr(s->badges), *more = h ? strstr(h, " source") : NULL;
  snprintf(name, sizeof name, "%.*s", more ? (int)(more - h) : 23, h ? h : "");
  return name;
}
// "English · Atmos 5.1": the two halves of an audio track's name.
static void audioParts(int i, char *lang, size_t nl, char *kind, size_t nk) {
  const VideoTrack *t = video_audio(i);
  const char *l = t ? t->label2 : "", *sep = strstr(l, "\xc2\xb7"), *end = sep ? sep : l + strlen(l);
  while (end > l && end[-1] == ' ') end--;           // the label has two spaces on each side of the dot
  if (sep) for (sep += 2; *sep == ' ';) sep++;
  snprintf(lang, nl, "%.*s", (int)(end - l), l);
  snprintf(kind, nk, "%s", sep ? sep : "");
}
static void wordValue(int w, const DeckNow *n, char *d, size_t size) {
  char a[96], b[96];
  d[0] = 0;
  switch (w) {
    case W_EPISODES:
      snprintf(d, size, i18n("Season %d"), isOpen && rows[live].word == w ? rows[live].season : n->season); break;
    case W_QUEUE: { int o[QUEUE_MAX], q = queueOf(n->c, o, QUEUE_MAX);
      snprintf(d, size, q == 1 ? i18n("%d title") : i18n("%d titles"), q); break; }
    case W_CAST:
      if (isOpen && word == w && rows[live].person) snprintf(d, size, "%s", personName);
      else if (nThere) snprintf(d, size, i18n("%d in this scene"), nThere);
      else snprintf(d, size, i18n("%d people"), (n->c ? people(n)->nCast : 0) + nGuests);
      break;
    case W_SUBS: tracks_sub_name(d, size); break;
    case W_AUDIO:
      if (video_n_audio() > 0) { audioParts(video_audio_current(), a, sizeof a, b, sizeof b); snprintf(d, size, "%s", b[0] ? b : a); }
      else snprintf(d, size, "%s", i18n("Original"));
      break;
    case W_SOURCE: {
      const Stream *s = stream_item(stream_current());
      if (s) snprintf(d, size, "%s %s", sizeName(s), hdrName(s));
      else if (video_width() > 0) snprintf(d, size, "%s", video_width() >= 3800 ? "4K" : video_width() >= 1900 ? "1080p" : "720p");
      break; }
    case W_PICTURE:
      snprintf(d, size, "%s", player_aspect_label(player_aspect()));
      if (speedAt() != 1) { snprintf(a, sizeof a, "%s, %g\xc3\x97", d, video_speed_current()); snprintf(d, size, "%s", a); }
      break;
  }
}

// --- the rows ----------------------------------------------------------------

static float cardW(const Row *r, int i) {
  if (r->key[i] > 100000 && r->key[i] < K_GUEST) return 348.0f;
  return r->word == W_EPISODES || r->word == W_QUEUE ? 440.0f : r->word == W_SOURCE ? SOURCE_W : r->word == W_CAST ? (r->person ? 516.0f : 304.0f) : 348.0f;
}
// Only the first card and the last can be of another width.
static float cardX(const Row *r, int i) {
  return i <= 0 ? 0.0f : cardW(r, 0) + GAP + (i - 1) * (cardW(r, r->n > 2 ? 1 : 0) + GAP);
}
static float rowRight(const Row *r) {
  float all = r->n > 0 ? cardX(r, r->n - 1) + cardW(r, r->n - 1) : 0.0f;
  return all > WIDE ? all - WIDE : 0.0f;
}
static float rowTo(const Row *r) {
  float near = r->at > 0 ? cardX(r, r->at) - cardX(r, r->at - 1) : 0.0f;
  return anim_clamp(cardX(r, r->at) - near, 0.0f, rowRight(r));
}
static void add(Row *r, int key) { if (r->n < ROW_MAX) r->key[r->n++] = key; }

static void fill(Row *r, const DeckNow *n) {
  int had = r->n > 0 && r->at < r->n ? r->key[r->at] : 0, i;
  r->n = 0;
  switch (r->word) {
    case W_EPISODES: {
      int before = 0, after = 0;
      for (i = 0; i < cat_n_episodes(n->idx); i++) {
        const CatEp *e = cat_episode(n->idx, i);
        if (e && e->season > 0 && e->season < r->season) before = 1;
        if (e && e->season > r->season) after = 1;
      }
      if (before) add(r, K_BEFORE);
      for (i = 0; i < cat_n_episodes(n->idx) && r->n < ROW_MAX - 1; i++) {
        const CatEp *e = cat_episode(n->idx, i);
        if (e && e->season == r->season) add(r, i + 1);
      }
      if (after) add(r, K_AFTER);
      break; }
    case W_QUEUE: { int o[QUEUE_MAX], q = queueOf(n->c, o, QUEUE_MAX);
      for (i = 0; i < q; i++) add(r, o[i] + 1);
      break; }
    case W_CAST:
      if (r->person) for (i = 0; i < person_n_credits(); i++) add(r, i + 1);
      else {
        for (i = 0; i < nFirst; i++) if (castName(n, firstKey[i])[0]) add(r, firstKey[i]);
        for (i = 0; n->c && i < people(n)->nCast; i++) if (!isFirst(i + 1)) add(r, i + 1);
        for (i = 0; i < nGuests; i++) if (!isFirst(K_GUEST + i)) add(r, K_GUEST + i);
      }
      break;
    case W_SUBS:
      nPicks = tracks_picks(picks, 10);
      for (i = 0; i < nPicks; i++) add(r, K_PICK + i);
      add(r, K_TIMING); add(r, K_SIZE); add(r, K_COLOR); add(r, K_ALL_SUBS);
      break;
    case W_AUDIO: for (i = 0; i < video_n_audio(); i++) add(r, i + 1); break;
    case W_SOURCE:
      if (orderOf != stream_n()) { orderOf = stream_n(); nOrder = stream_order(order, 8); }
      { int cur = stream_current(), in = 0;
        for (i = 0; i < nOrder; i++) { add(r, order[i] + 1); if (order[i] == cur) in = 1; }
        if (!in && cur >= 0 && cur < stream_n()) add(r, cur + 1); }
      add(r, K_ALL_SOURCES);
      break;
    case W_PICTURE: add(r, K_SHAPE); add(r, K_SPEED); add(r, K_SLEEP); add(r, K_START); add(r, K_INFO); break;
  }
  if (!r->n) add(r, K_EMPTY);
  // Subtitles and episodes can arrive with the row on the screen: the focus stays on its card.
  if (had && (r->at >= r->n || r->key[r->at] != had))
    for (i = 0; i < r->n; i++) if (r->key[i] == had) { r->at = i; break; }
  if (r->at >= r->n) r->at = r->n - 1;
}
// Another row takes the place of this one. `dir` is the side it comes from.
static Row *change(int w, int dir, const DeckNow *n) {
  Row *r;
  if (isOpen && rows[live].n) { swapK = anim_policy_reduced ? 1.0f : 0.0f; swapDir = dir; }
  live = !live; r = &rows[live];
  r->word = word = w; r->person = 0; r->season = n->season > 0 ? n->season : 1; r->n = r->at = 0; r->v = 0;
  edit = 0; hover = 0;
  if (w == W_SOURCE) orderOf = -1;
  memset(focC[live], 0, sizeof focC[live]); memset(artC[live], 0, sizeof artC[live]); memset(fromC[live], 0, sizeof fromC[live]);
  ringFresh = 1;
  return r;
}
static void settle(Row *r) { r->x = rowTo(r); r->v = 0; }
static void openWord(int w, int dir, const DeckNow *n) {
  Row *r = change(w, dir, n);
  if (w == W_CAST) whoFirst(n);
  fill(r, n);
  // It opens on what is on now.
  for (int i = 0; i < r->n; i++) {
    int k = r->key[i];
    const CatEp *e = w == W_EPISODES && k < 100000 ? cat_episode(n->idx, k - 1) : NULL;
    if ((e && e->season == n->season && e->episode2 == n->episode2) ||
        (w == W_SUBS && k >= K_PICK && picks[k - K_PICK].on) ||
        (w == W_AUDIO && k - 1 == video_audio_current()) ||
        (w == W_SOURCE && k - 1 == stream_current())) { r->at = i; break; }
  }
  settle(r);
}
void deck_row_open(const DeckNow *n) {
  if (isOpen) return;
  if (fresh || !hasWord(word, n)) word = wordStep(-1, 1, n);
  fresh = 0; inRow = 0;
  rows[0].n = rows[1].n = 0;
  openWord(word, 1, n);
  swapK = 1.0f; isOpen = 1;
}
void deck_row_close(void) { isOpen = inRow = edit = 0; }

static void season(int dir, const DeckNow *n) {
  int from = rows[live].season, to = 0;
  Row *r;
  for (int i = 0; i < cat_n_episodes(n->idx); i++) {
    const CatEp *e = cat_episode(n->idx, i);
    if (!e || e->season <= 0 || (e->season - from) * dir <= 0) continue;
    if (!to || (e->season - to) * dir < 0) to = e->season;
  }
  if (!to) return;
  r = change(W_EPISODES, dir, n);
  r->season = to;
  fill(r, n);
  // Forward starts at the first episode, backward at the last, next to where one was.
  r->at = dir > 0 ? (r->key[0] == K_BEFORE && r->n > 1) : r->n - 1 - (r->key[r->n - 1] == K_AFTER && r->n > 1);
  settle(r);
}

static DeckAsk act(const DeckNow *n) {
  Row *r = &rows[live];
  int k = r->at < r->n ? r->key[r->at] : K_EMPTY;
  DeckAsk a = { .what = DECK_DONE };
  switch (k) {
    case K_BEFORE: season(-1, n); return a;
    case K_AFTER:  season(1, n); return a;
    case K_TIMING: case K_SIZE: edit = edit == k ? 0 : k; return a;
    case K_COLOR:  tracks_style_adjust(TRACKS_STYLE_COLOR, 1); return a;
    case K_ALL_SUBS:    a.what = DECK_TRACKS; return a;
    case K_ALL_SOURCES: a.what = DECK_SOURCES; return a;
    case K_SHAPE:  a.what = DECK_SHAPE; return a;
    case K_SPEED:  video_speed(SPEEDS[(speedAt() + 1) % 5]); return a;
    case K_SLEEP:  sleep_cycle(SDL_GetTicks()); return a;
    case K_START:  a.what = DECK_START_OVER; return a;
    case K_INFO:   a.what = DECK_INFO; return a;
    case K_EMPTY:  return a;
  }
  switch (r->word) {
    case W_EPISODES: { const CatEp *e = cat_episode(n->idx, k - 1);
      if (!e) break;
      if (e->season == n->season && e->episode2 == n->episode2) a.what = DECK_CLOSE;
      else { a.what = DECK_EPISODE; a.season = e->season; a.episode2 = e->episode2; }
      break; }
    case W_QUEUE: { const QueueItem *q = queue_item(k - 1);
      if (q) { a.what = DECK_QUEUE; snprintf(a.imdb, sizeof a.imdb, "%s", q->imdb); }
      break; }
    case W_CAST: {
      int g = k - K_GUEST; long id = 0; const char *photo = "", *name = "";
      if (r->person) break;               // what they have been in is there to be read
      if (g >= 0 && g < nGuests) { id = guests[g].tmdb; name = guests[g].name_str; photo = guests[g].photo; }
      else if (n->c && k <= people(n)->nCast) { const CatItem *c = people(n);
        id = c->cast[k - 1].tmdb; name = c->cast[k - 1].name_str; photo = c->cast[k - 1].photo; }
      if (id <= 0) break;
      personAt = r->at; snprintf(personName, sizeof personName, "%s", name);
      person_request(id, name, photo);
      r = change(W_CAST, 1, n); r->person = 1; fill(r, n); settle(r);
      break; }
    case W_SUBS:  if (k >= K_PICK && k - K_PICK < nPicks) tracks_pick(picks[k - K_PICK].id); break;
    case W_AUDIO: if (k - 1 != video_audio_current()) tracks_pick_audio(k - 1); break;
    case W_SOURCE: if (k - 1 != stream_current()) { a.what = DECK_SOURCE; a.source = k - 1; } break;
  }
  return a;
}
static void backToCast(const DeckNow *n) {
  Row *r = change(W_CAST, -1, n);
  r->at = personAt; fill(r, n); settle(r);
}
static void turn(int dir) {
  if (edit == K_TIMING) tracks_delay(dir * 100);
  else tracks_style_adjust(TRACKS_STYLE_SIZE, dir);
}

DeckAsk deck_key(SDL_Keycode k, const DeckNow *n) {
  DeckAsk a = { .what = DECK_DONE };
  Row *r = &rows[live];
  int ok = k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE;
  int back = k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE || k == SDLK_DELETE;
  int dir = k == SDLK_LEFT ? -1 : k == SDLK_RIGHT ? 1 : 0;
  if (dir || k == SDLK_UP || k == SDLK_DOWN) hover = 0;
  if (edit) {
    if (dir) turn(dir);
    else if (ok || back) edit = 0;
    else if (k == SDLK_UP) { edit = 0; inRow = 0; }
  } else if (!inRow) {
    int to = dir ? wordStep(word, dir, n) : word;
    if (to != word) openWord(to, dir, n);
    if (k == SDLK_DOWN || ok) inRow = 1;
    if (k == SDLK_UP || back) a.what = DECK_CLOSE;
  } else {
    if (dir && r->at + dir >= 0 && r->at + dir < r->n) r->at += dir;
    if (ok) return act(n);
    if (k == SDLK_UP || back) {
      if (back && r->person) backToCast(n);
      else inRow = 0;
    }
  }
  return a;
}

// --- pointer -----------------------------------------------------------------

static void overCard(int i, int b) { (void)b; if (i < rows[live].n) { inRow = hover = 1; rows[live].at = i; } }
static void clickCard(int i, int b) { overCard(i, b); if (!edit) asked = act(&seen); else edit = 0; }
static void clickWord(int w, int b) {
  (void)b;
  if (!isOpen) { word = w; fresh = 0; deck_row_open(&seen); }
  else if (w != word) openWord(w, w > word ? 1 : -1, &seen);
  inRow = 0; asked.what = DECK_DONE;
}
static void stayUp(int a, int b) { (void)a; (void)b; asked.what = DECK_WAKE; }
static void clickEye(int a, int b) { (void)a; (void)b; asked.what = DECK_PLAY; }
static void clickSkip(int a, int b) { (void)a; (void)b; asked.what = DECK_SKIP; }
static void clickBar(int a, int b) {
  (void)a; (void)b;
  asked.what = DECK_SEEK;
  asked.sec = anim_clamp((pointer_x() - SIDE) / WIDE, 0.0f, 1.0f) * seen.dur;
}

// --- movement ----------------------------------------------------------------

static float go(float *v, float cur, float to, float dt, float w) {
  if (anim_policy_reduced) { *v = 0; return to; }
  cur = anim_spring2(v, cur, to, dt, w);
  if (fabsf(to - cur) < .0005f && fabsf(*v) < .002f) { *v = 0; return to; }
  return cur;
}
static float playedPart(const DeckNow *n) { return n->dur > 1 ? anim_clamp((float)(n->pos / n->dur), 0, 1) : 0; }
void deck_update(float dt, Uint32 now, const DeckNow *n) {
  (void)now;
  if (n->c && n->season > 0 && !strcmp(n->c->kind, "series"))
    nGuests = guests_copy(n->c->imdb, n->season, n->episode2, guests, GUESTS_MAX);
  else nGuests = 0;
  if (kShown <= .01f && !isOpen) {      // nothing on screen: the next time starts afresh
    fresh = 1; kRow = vRow = 0;
    kSeek = n->seeking ? 1.0f : 0.0f; vSeek = 0;
    kPos = playedPart(n); vPos = 0;
  }
  kPos = go(&vPos, kPos, playedPart(n), dt, 20.0f);
  kShown = anim_policy_reduced ? (float)n->up : anim_spring(kShown, n->up ? 1.0f : 0.0f, dt, n->up ? 11.0f : 14.0f);
  if (kShown < .004f && !n->up) kShown = 0;
  kRow = go(&vRow, kRow, isOpen ? 1.0f : 0.0f, dt, 12.0f);
  // On their way out the pieces stay where they are, instead of turning into the others.
  if (n->up) kSeek = go(&vSeek, kSeek, n->seeking ? 1.0f : 0.0f, dt, 14.0f);
  kPlay = anim_spring(kPlay, n->playing ? 1.0f : 0.0f, dt, 16.0f);
  kLook = anim_spring(kLook, !n->seeking || n->pos == n->from ? 0.0f : n->pos > n->from ? 1.0f : -1.0f, dt, 14.0f);
  kIn = anim_spring(kIn, isOpen && inRow ? 1.0f : 0.0f, dt, 14.0f);
  if (n->skip) snprintf(skipText, sizeof skipText, "%s", n->skip);
  if (n->skip) { skipFill = n->skipFill; skipCredits = n->skipCredits; }
  kSkip = anim_spring(kSkip, n->skip && !isOpen && !n->seeking ? 1.0f : 0.0f, dt, 10.0f);
  if (kSkip < .004f) kSkip = 0;
  if (swapK < 1.0f) swapK = anim_clamp(swapK + dt / .30f, 0.0f, 1.0f);
  nThere = scene_cast_found(there);
  anyThere = kShown <= .01f ? nThere > 0 : anim_spring(anyThere, nThere ? 1.0f : 0.0f, dt, NV_SPRING_BLUR);
  if (isOpen) {
    Row *r = &rows[live];
    fill(r, n);
    for (int i = 0; r->word == W_CAST && !r->person && i < r->n && i < 32; i++) {
      float to = isThere(n, r->key[i]) ? 1.0f : 0.0f;
      ringC[live][i] = ringFresh ? to : anim_spring(ringC[live][i], to, dt, NV_SPRING_BLUR);
    }
    ringFresh = 0;
    if (!hover) r->x = go(&r->v, r->x, rowTo(r), dt, NV_SPRING2_SCROLL);
  }
}
float deck_subtitle_top(void) { return 636.0f - 68.0f * kRow; }

// --- drawing -----------------------------------------------------------------

static float mix3(float ctl, float row, float seek) { return ctl + (row - ctl) * kRow + (seek - ctl) * kSeek; }
static float ramp(float t) { return anim_smooth(anim_clamp(t, 0.0f, 1.0f)); }
static void hms(char *b, size_t n, double sec) {
  int t = sec > 0 ? (int)(sec + .5) : 0;
  if (t >= 3600) snprintf(b, n, "%d:%02d:%02d", t / 3600, t / 60 % 60, t % 60);
  else snprintf(b, n, "%d:%02d", t / 60, t % 60);
}
static int minutesLeft(const DeckNow *n) {
  int m = (int)((n->dur - n->pos) / 60.0 / fmax(.25, video_speed_current()) + .5);
  return m > 1 ? m : 1;
}

void deck_veil(float a) {
  float ramps = anim_mix(.64f, .86f, kRow), h = anim_mix(.53f, .66f, kRow);   // the shader's ramps, on less of the screen
  GfxRect r = { 0, NV_SCREEN_H * (1.0f - h), NV_SCREEN_W, NV_SCREEN_H * h }, top = { 0, 0, NV_SCREEN_W, 260 };
  if (a <= .003f) return;
  gfx_rect(r, 0, GFX_FILM_VEIL, ramps, kRow, 0, 0, 0, 0, 0, a * (1.0f - .2f * kSeek));
  gfx_rect(top, 0, GFX_VEIL_TOP, 0, 0, 0, 0, 0, 0, 0, .5f * a * (1.0f - kSeek));
}

static void drawTitle(const DeckNow *n, float a, float y) {
  const char *art = n->c ? hero_art_logo_session(n->c) : NULL, *name = n->line ? strstr(n->line, " \xc2\xb7 ") : NULL;
  GLuint logo = art ? tex_get_larg_any(art, 400) : 0;
  float bottom = y + 816.0f;
  if (n->season > 0) {
    char code[24];
    TxtLine l, t;
    snprintf(code, sizeof code, i18n("S%d E%d"), n->season, n->episode2);
    l = film_line(TXT_DK_TITLE, code, 0);
    film_ink_on(l, SIDE, bottom, 56, film_light(FILM_LIT), a);
    if (name) {
      t = film_line(TXT_DK_TITLE, name + 4, 900.0f - l.w);
      film_ink_on(t, SIDE + l.w + 20.0f, bottom, 56, FILM_WHITE, a);
    }
    bottom -= 64.0f;
  }
  if (logo) {
    float ar = tex_aspect(art), w = 400.0f, h = ar > 0 ? w / ar : 100.0f;
    if (h > 136.0f) { h = 136.0f; w = h * ar; }
    gfx_tex_aspect_current = 0;
    gfx_rect((GfxRect){ SIDE, bottom - h, w, h }, logo, tex_brand_dark(art) ? GFX_BRAND : GFX_TEXT, 0, 0, 0, 0, 1, 1, 1, a);
  } else {
    TxtLine l = film_line(TXT_DK_NAME, n->c ? n->c->title_text : "", 1000);
    film_ink_on(l, SIDE, bottom, 92, FILM_WHITE, a);
  }
}
static void clockAt(char *d, size_t size, time_t t) {
  struct tm lt;
  localtime_r(&t, &lt); strftime(d, size, "%H:%M", &lt);
}
static void drawLeft(const DeckNow *n, float a, float y) {
  char s[16], at[8], ends[64];
  TxtLine unit = film_line(TXT_DK_TITLE, i18n("min left"), 0), e;
  float right = SIDE + WIDE, size = .62f, h = film_figures_h(size), w;
  snprintf(s, sizeof s, "%d", minutesLeft(n));
  film_ink_on(unit, right - unit.w, y + 759.0f, 56, film_light(FILM_LIT), a);
  w = film_figures(s, 0, 0, size, 0, FILM_WHITE, 0);
  film_figures(s, right - unit.w - 14.0f - w, y + 727.0f - h * .5f, size, 0, FILM_WHITE, a);
  clockAt(at, sizeof at, time(NULL) + (time_t)fmax(0, (n->dur - n->pos) / fmax(.25, video_speed_current())));
  snprintf(ends, sizeof ends, i18n("Ends at %s"), at);
  e = film_line(TXT_DK_END, ends, 0);
  film_ink_on(e, right - e.w, y + 814.0f, 48, FILM_SOFT, a);
}

static void drawBar(Uint32 now, const DeckNow *n, float a, float y) {
  float top = mix3(856, 592, 936) + y, h = mix3(40, 24, 64), round_ = mix3(13, 12, 18);
  float f = anim_clamp(kPos, 0, 1), px = SIDE + WIDE * f;
  float x = anim_clamp(px, 100, 1820), cy = top + h * .5f, s = mix3(.92f, .56f, 1.2f);
  GfxRect r = { SIDE, top, WIDE, h };
  IntroSpan span[8];
  int ns = n->dur > 60 ? intro_spans(span, 8) : 0, mark = 0;
  film_glow((GfxRect){ r.x, r.y + 10, r.w, r.h }, round_, 50, .30f * a);
  gfx_color((GfxRect){ r.x - 2, r.y - 2, r.w + 4, r.h + 4 }, (round_ + 2) / (h + 4), 1, 1, 1, .14f * a);
  film_bar(r, f, round_, a);
  if (pointer_active()) pointer_target(r.x, r.y - 30, r.w, r.h + 60, stayUp, clickBar, 0, 0);
  for (int i = 0; i < ns; i++) {
    float from = SIDE + WIDE * (float)(span[i].start / n->dur), to = span[i].end_pos > 0 ? SIDE + WIDE * (float)(span[i].end_pos / n->dur) : SIDE + WIDE;
    int credits = span[i].kind == INTRO_CREDITS;
    if (from >= SIDE + WIDE - 8 || span[i].start < 0) continue;
    if (from > SIDE + 8) gfx_color((GfxRect){ from, r.y, 5, r.h }, 0, 0, 0, 0, a);
    if (to < SIDE + WIDE - 8) gfx_color((GfxRect){ to, r.y, 5, r.h }, 0, 0, 0, 0, a);
    if (mark < 4) {            // named while seeking, where it helps; the words stand there otherwise
      TxtLine l = film_line(TXT_DK_SUB, i18n(credits ? "Credits" : span[i].kind == INTRO_SUMMARY ? "Recap" : "Intro"), 0);
      float mx = anim_clamp((from + to - l.w) * .5f, SIDE, SIDE + WIDE - l.w);
      float seenA = reveal_focus(&focMark[mark++], fabsf(mx + l.w * .5f - x) > 60.0f + l.w * .5f, now);
      film_ink(l, mx, top + h + 14 + (40 - l.h) * .5f, FILM_SOFT, a * seenA * ramp(kSeek * 1.6f - .6f));
    }
  }
  { int eye = eyes_quiet();
    float ink = eye ? 1.0f : .04f, g = 38.0f * s, gx = x + (eye ? 9.0f : 0.0f) * kLook * s;
    GfxRect icon = { gx - g * .5f, cy - g * .5f, g, g };
    gfx_film_eye(x, cy, 46.0f * s, kLook, (float)eye, a);
    gfx_icon(icon, "plr_pause_fill", ink, ink, ink, a * kPlay);
    gfx_icon(icon, "plr_play_fill", ink, ink, ink, a * (1.0f - kPlay));
    if (pointer_active()) pointer_target(x - 46 * s, cy - 46 * s, 92 * s, 92 * s, stayUp, clickEye, 0, 0); }
  { char t[24];
    float at = a * ramp(1 - kRow * 5) * ramp(1 - kSeek * 5);
    TxtLine l;
    if (at <= .003f) return;
    hms(t, sizeof t, n->pos);
    l = film_line(TXT_DK_TIME, t, 0);
    film_ink(l, anim_clamp(x - l.w * .5f, SIDE, SIDE + WIDE - l.w), 920.0f + y + (40 - l.h) * .5f, FILM_WHITE, at); }
}

static void drawWords(Uint32 now, const DeckNow *n, float a, float y) {
  int shown[W_N], m = 0;
  float top = mix3(964, 640, 964) + y, wide;
  for (int w = 0; w < W_N; w++) if (hasWord(w, n)) shown[m++] = w;
  if (!m) return;
  wide = 1788.0f / m;
  for (int i = 0; i < m; i++) {
    int w = shown[i];
    char value[128];
    float x = 66.0f + i * wide, at = reveal_focus(&focW[w], isOpen && word == w, now), f = reveal_focus(&focWin[w], isOpen && word == w && !inRow, now);
    float ink[3], aw = a * (1.0f - .14f * kRow * (1.0f - at));
    TxtLine l = film_line(TXT_DK_WORD, i18n(WORD[w]), wide - 60), v;
    GfxRect r;
    wordValue(w, n, value, sizeof value);
    v = film_line(TXT_DK_SUB, value, wide - 60);
    r = (GfxRect){ x, top, (l.w > v.w ? l.w : v.w) + 60.0f, 96 };
    if (at > .01f) gfx_color(r, 28.0f / 96, 1, 1, 1, .13f * at * (1 - f) * a);
    film_fill(r, 28, f, a);
    film_between(ink, FILM_WHITE, FILM_INK, f);
    film_ink_on(l, x + 30, top + 54, 50, ink, aw);
    film_between(ink, film_light(FILM_LIT), FILM_INK, f);
    film_ink_on(v, x + 30, top + 89, 36, ink, aw);
    if (pointer_active() && a > .3f) pointer_target(x, top, wide - 10, 96, stayUp, clickWord, w, 0);
  }
}

// The words of a card without a picture: small above, large in the middle, small below.
static void cardText(GfxRect r, const char *em, const char *big, const char *sub, int on, float dim, float a) {
  static const TxtStyle SIZE[] = { TXT_DK_VALUE, TXT_DK_TITLE, TXT_DK_CARD };
  float x = r.x + 28, w = r.w - 48;
  const float *lit = film_light(FILM_LIT);
  TxtLine l = film_line(TXT_DK_LABEL, em, w - (on ? 34 : 0));
  int i = 0;
  film_ink(l, x, r.y + 24 + (38 - l.h) * .5f, on ? lit : FILM_SOFT, a * dim);
  while (i < 2 && film_line(SIZE[i], big, 0).w > w) i++;
  if (i < 2 || film_line(TXT_DK_CARD, big, 0).w <= w) {
    l = film_line(SIZE[i], big, w);
    film_ink(l, x, r.y + 123 - l.h * .5f, on ? lit : FILM_WHITE, a * dim);
  } else txt_block(TXT_DK_CARD, big, 255, 255, 255, x, r.y + 84, w, 42, a * dim, 2);
  l = film_line(TXT_DK_SUB, sub, w);
  film_ink(l, x, r.y + r.h - 24 - (36 + l.h) * .5f, FILM_SOFT, a * dim);
  if (on) {
    film_glow((GfxRect){ r.x + r.w - 48, r.y + 32, 22, 22 }, 11, 22, .6f * a * dim);
    gfx_color((GfxRect){ r.x + r.w - 48, r.y + 32, 22, 22 }, .5f, lit[0], lit[1], lit[2], a * dim);
  }
}
// A source: whose it is, the picture's size and the file's, and what tells it from the next.
static void cardSource(GfxRect r, const Stream *st, const SourceCard *c, const char *em, int on, float dim, float a) {
  // The words keep their place and their room while the card grows around them.
  float x = r.x + (r.w - SOURCE_W) * .5f + 24, w = SOURCE_W - 48, top = r.y + (r.h - CARD_H) * .5f, y = top + 126;
  const float *lit = film_light(FILM_LIT);
  TxtLine l = film_line(TXT_DK_LABEL, em, w - (on ? 34 : 0));
  film_ink_on(l, x, top + 57, 38, on ? lit : FILM_SOFT, a * dim);
  film_ink_on(film_line(TXT_DK_VALUE, sizeName(st), 0), x, top + 120, 64, on ? lit : FILM_WHITE, a * dim);
  l = film_line(TXT_DK_TIME, c->size, 0);
  film_ink_on(l, x + w - l.w, top + 116, 50, on ? lit : FILM_WHITE, a * dim);
  for (int i = 0; i < 2; i++) {
    char s[128];
    snprintf(s, sizeof s, "%s", i ? c->sound : c->picture);
    if (!s[0]) continue;
    if (i && film_line(TXT_DK_LABEL, s, 0).w > w) snprintf(s, sizeof s, "%s", c->soundShort);
    while (film_line(TXT_DK_LABEL, s, 0).w > w && source_card_shorten(s)) {}
    film_ink_on(film_line(TXT_DK_LABEL, s, w), x, y + 38, 38, FILM_WHITE, a * dim * .92f);
    y += 40;
  }
  if (c->people[0]) {
    char s[128];
    GfxRect dot = { x + 1, y + 13, 14, 14 };
    gfx_color(dot, .5f, (float)(c->health >> 16) / 255, (float)(c->health >> 8 & 255) / 255, (float)(c->health & 255) / 255, a * dim);
    snprintf(s, sizeof s, "%s%s%s", c->people, em != c->addon && c->addon[0] ? ", " : "", em != c->addon ? c->addon : "");
    if (film_line(TXT_DK_SUB, s, 0).w > w - 26) snprintf(s, sizeof s, "%s", c->people);
    l = film_line(TXT_DK_SUB, s, w - 26);
    film_ink_on(l, x + 26, y + 38, 38, FILM_SOFT, a * dim);
  }
  if (on) {
    GfxRect dot = { x + w - 22, top + 28, 22, 22 };
    film_glow(dot, 11, 22, .6f * a * dim);
    gfx_color(dot, .5f, lit[0], lit[1], lit[2], a * dim);
  }
}
static void cardPicture(GfxRect r, const char *url, RevealArt *art, Uint32 now, float dim, float a, int blur) {
  GLuint t = url && *url ? tex_get_larg(url, r.w) : 0;
  float in = reveal_art(art, t != 0, now), k = dim * 1.25f;
  if (t && blur) t = gfx_blurred(t, url);
  if (in < 1 || !t) film_card(r, 20, dim, a);
  if (!t) return;
  gfx_tex_aspect_current = tex_aspect(url); gfx_card_force_cover_current = 1;
  gfx_rect(r, t, GFX_CARD, 0, 0, 0, 20 / r.h, k, k, k, a * in);      // it shows art at 80%: 1.25 is as it is
  gfx_tex_aspect_current = 0; gfx_card_force_cover_current = 0;
}
// The words of a card with a picture stand on its lower part, over a shade.
static void over(GfxRect r, float scale, const char *name, const char *sub, int on, float dim, float a, float lift) {
  const float *deep = film_light(FILM_DEEP);
  float x = r.x + 18 * scale, w = r.w - 34 * scale, y = r.y + r.h - (sub[0] ? 90 : 54) * scale - lift;
  TxtLine l = film_line(TXT_DK_CARD, name, w), s = film_line(TXT_DK_SUB, sub, w);
  gfx_rect(r, 0, GFX_VEIL_CARD, 1, 0, 0, 20 / r.h, deep[0], deep[1], deep[2], a);
  film_ink(l, x, y + (42 - l.h) * .5f, FILM_WHITE, a * dim);
  film_ink(s, x, y + 40 + (36 - s.h) * .5f, on ? film_light(FILM_LIT) : FILM_WHITE, a * dim * (on ? 1 : .86f));
}
static void watchedCheck(float x, float y, float d, float a) {
  const float *lit = film_light(FILM_LIT);
  gfx_color((GfxRect){ x, y, d, d }, .5f, 0, 0, 0, a);
  gfx_icon((GfxRect){ x + d * .18f, y + d * .18f, d * .64f, d * .64f }, "check", lit[0], lit[1], lit[2], a);
}
// What somebody has been in: the poster, whole, and next to it the year, the title and
// who they play. Without a poster the title's initials stand in its place.
static void cardCredit(GfxRect r, float s, int i, RevealArt *art, Uint32 now, float dim, float a) {
  const char *url = person_credit_poster(i), *title = person_credit_title(i);
  GfxRect p = { r.x + 14 * s, r.y + 14 * s, 160 * s, 240 * s };
  float x = p.x + p.w + 24 * s, w = r.x + r.w - 22 * s - x;
  TxtLine l;
  film_card(r, 20, dim, a);
  gfx_color(p, 20 / p.h, 1, 1, 1, .06f * a);
  if (url[0] && !tex_failed(url)) cardPicture(p, url, art, now, dim, a, 0);
  else film_initials(title, p.x + p.w * .5f, p.y + p.h * .5f, .5f * s, a * dim);
  l = film_line(TXT_DK_LABEL, person_credit_year(i), w);
  film_ink(l, x, r.y + 22 * s + (38 - l.h) * .5f, film_light(FILM_LIT), a * dim);
  { const char *seenIt = known_seen_text(person_credit_kind(i), person_credit_tmdb(i));
    int all = known_seen(person_credit_kind(i), person_credit_tmdb(i), NULL) == 2;
    txt_block(TXT_DK_CARD, title, 255, 255, 255, x, r.y + 66 * s, w, 40, a * dim, seenIt[0] ? 2 : 3);
    // Watched: the check of the episodes, and the word. Of a show in part, how much.
    if (all) watchedCheck(x, r.y + 168 * s, 34 * s, a * dim);
    if (seenIt[0]) {
      l = film_line(TXT_DK_SUB, seenIt, w - (all ? 46 : 0));
      film_ink(l, x + (all ? 46 * s : 0), r.y + 185 * s - l.h * .5f, FILM_WHITE, a * dim);
    } }
  l = film_line(TXT_DK_SUB, person_credit_role(i), w);
  film_ink(l, x, r.y + r.h - 20 * s - (36 + l.h) * .5f, FILM_SOFT, a * dim);
}
// The picture of a title in the queue, which only keeps its name: the catalog's, or for
// one that is on none of the rows the picture kept under its IMDb number.
static const char *queuePicture(const QueueItem *q) {
  static char far[96];
  const char *pic = hero_art_url_card(cat_item(cat_index_by_imdb(q->imdb)));
  if (pic && pic[0] && !tex_failed(pic)) return pic;
  for (int i = 0; i < 2 && !strncmp(q->imdb, "tt", 2); i++) {
    snprintf(far, sizeof far, "https://images.metahub.space/%s/medium/%s/img", i ? "poster" : "background", q->imdb);
    if (!tex_failed(far)) return far;
  }
  return "";
}
static void drawCard(const Row *r, int slot, int i, float x, float y, Uint32 now, const DeckNow *n, float a) {
  int k = r->key[i], current = slot == live, on = 0;
  float f = reveal_focus(&focC[slot][i % 32], current && inRow && r->at == i, now);
  float dim = 1.0f - .3f * (current ? kIn : 0) * (1 - f), s = 1 + .045f * f, w = cardW(r, i);
  int face = r->word == W_CAST && !r->person && k < 100000, guest = k >= K_GUEST && k < K_PICK, ep = r->word == W_EPISODES && k < 100000;
  float h = CARD_H;
  GfxRect c = { x - w * (s - 1) * .5f, y - h * (s - 1) * .5f, w * s, h * s };
  RevealArt *art = &artC[slot][i % 32];
  char em[96] = "", big[128] = "", sub[128] = "";
  if (f > .01f) film_glow(c, 20, 70, .75f * f * a);
  if (pointer_active() && current && a > .5f) pointer_target(x, y, w, h, overCard, clickCard, i, 0);

  if (ep) {
    const CatEp *e = cat_episode(n->idx, k - 1);
    int seenEp;
    if (!e) return;
    on = e->season == n->season && e->episode2 == n->episode2;
    seenEp = !on && n->c && watched_ep_state(cat_id_source(n->c), e->season, e->episode2) == 1;
    { const char *pic = e->thumb[0] && !tex_failed(e->thumb) ? e->thumb : n->c ? hero_art_url_card(n->c) : "";
      cardPicture(c, pic, art, now, dim, a, settings_blur_not_watched() && !on && !seenEp); }
    if (seenEp) watchedCheck(c.x + c.w - 58 * s, c.y + 14 * s, 44 * s, a);
    if (e->name_str[0]) snprintf(big, sizeof big, "%d  %s", e->episode2, e->name_str);
    else snprintf(big, sizeof big, i18n("Episode %d"), e->episode2);
    if (on) snprintf(sub, sizeof sub, i18n("Playing, %d min left"), minutesLeft(n));
    else {
      const CatEp *next = player_next_episode();
      if (next && next->season == e->season && next->episode2 == e->episode2)
        snprintf(sub, sizeof sub, e->duration[0] ? i18n("Next, %s") : i18n("Next"), e->duration);
      else snprintf(sub, sizeof sub, "%s", e->duration[0] ? e->duration : e->data);
    }
    over(c, s, big, sub, on, dim, a, on ? 26 * s : 0);
    if (on) film_bar((GfxRect){ c.x + 18 * s, c.y + c.h - 30 * s, c.w - 36 * s, 12 * s }, n->dur > 1 ? (float)(n->pos / n->dur) : 0, 7 * s, a);
    film_frame(c, 20, f, a);
    return;
  }
  if (face || guest) {
    int g = k - K_GUEST;
    const char *name, *role, *photo;
    KnownFrom from;
    float more, ring;
    const CatItem *who = n->c ? people(n) : NULL;
    if (guest ? g >= nGuests : !who || k > who->nCast) return;
    name = guest ? guests[g].name_str : who->cast[k - 1].name_str;
    role = guest ? guests[g].role : who->cast[k - 1].role;
    photo = guest ? guests[g].photo : who->cast[k - 1].photo;
    ring = ringC[slot][i % 32];
    dim *= 1.0f - .45f * anyThere * (1 - ring) * (1 - f);
    if (ring > .01f) film_glow(c, 20, 34, .45f * ring * (1 - f) * a);
    more = reveal_art(&fromC[slot][i % 32], known_from(guest ? guests[g].tmdb : who->cast[k - 1].tmdb, who ? who : n->c, role, &from), now);
    cardPicture(c, photo, art, now, dim, a, 0);
    // What they have been seen in stands under the character, and lifts the two lines above
    // it: the check of whatever has been watched and the title, as "Seen in" left it no room.
    over(c, s, name, role[0] ? role : guest ? i18n("Guest star") : "", 0, dim, a, 34 * s * more);
    if (more > 0) {
      TxtLine l = film_line(TXT_DK_SUB, from.title, w - 70);
      watchedCheck(c.x + 17 * s, c.y + c.h - 46 * s, 28 * s, a * dim * more);
      film_ink(l, c.x + 53 * s, c.y + c.h - 32 * s - l.h * .5f, film_light(FILM_LIT), a * dim * more);
    }
    if (!photo[0] || tex_failed(photo)) film_initials(name, c.x + c.w * .5f, c.y + c.h * .38f, .6f * s, a * dim);
    film_frame(c, 20, f, a);
    if (ring > .01f) { const float *lit = film_light(FILM_LIT); gfx_ring(c, 20 / c.h, 4, lit[0], lit[1], lit[2], ring * (1 - f) * a); }
    return;
  }
  if (r->word == W_QUEUE && k < 100000) {
    const QueueItem *q = queue_item(k - 1);
    const char *pic, *kind;
    if (!q) return;
    pic = queuePicture(q);
    kind = i18n(!strcmp(q->kind, "series") ? "TV Show" : "Movie");
    if (i == 0) snprintf(sub, sizeof sub, "%s, %s", i18n("Up next"), kind); else snprintf(sub, sizeof sub, "%s", kind);
    cardPicture(c, pic, art, now, dim, a, 0);
    over(c, s, q->title_text, sub, i == 0, dim, a, 0);
    if (!pic[0]) film_initials(q->title_text, c.x + c.w * .5f, c.y + c.h * .38f, .6f * s, a * dim);
    film_frame(c, 20, f, a);
    return;
  }
  if (r->person && k < 100000) {
    if (k > person_n_credits()) return;
    cardCredit(c, s, k - 1, art, now, dim, a);
    film_frame(c, 20, f, a);
    return;
  }

  film_card(c, 20, dim, a);
  if (k >= K_PICK) {
    const TracksPick *p = &picks[k - K_PICK];
    if (k - K_PICK >= nPicks) return;
    on = p->on;
    snprintf(em, sizeof em, "%s", on ? i18n("On now") : p->id < 0 ? i18n("No subtitles") : p->from);
    snprintf(big, sizeof big, "%s", p->name_str);
    snprintf(sub, sizeof sub, "%s", p->id < 0 ? i18n("Only the film") : on && p->more ? i18n("OK for another one") : on ? p->from : "");
  } else if (r->word == W_AUDIO && k < 100000) {
    on = k - 1 == video_audio_current();
    if (on) snprintf(em, sizeof em, "%s", i18n("On now")); else snprintf(em, sizeof em, i18n("Track %d"), k);
    audioParts(k - 1, big, sizeof big, sub, sizeof sub);
  } else if (r->word == W_SOURCE && k < 100000) {
    const Stream *st = stream_item(k - 1);
    const SourceCard *words;
    if (!st) return;
    on = k - 1 == stream_current();
    words = source_card_of(k - 1);
    cardSource(c, st, words, on ? i18n("Playing") : i == 0 ? i18n("Best for this TV") : words->addon, on, dim, a);
    film_frame(c, 20, f, a);
    return;
  } else switch (k) {
    case K_BEFORE: case K_AFTER: {
      int to = 0, eps = 0;
      for (int j = 0; j < cat_n_episodes(n->idx); j++) {
        const CatEp *e = cat_episode(n->idx, j);
        int d = k == K_AFTER ? 1 : -1;
        if (e && e->season > 0 && (e->season - r->season) * d > 0 && (!to || (e->season - to) * d < 0)) { to = e->season; eps = 0; }
        if (e && e->season == to) eps++;
      }
      snprintf(em, sizeof em, "%s", i18n(k == K_AFTER ? "Then" : "Before"));
      snprintf(big, sizeof big, i18n("Season %d"), to);
      snprintf(sub, sizeof sub, eps == 1 ? i18n("%d episode") : i18n("%d episodes"), eps);
      break; }
    case K_TIMING: case K_SIZE:
      snprintf(em, sizeof em, "%s", i18n(k == K_TIMING ? "Timing" : "Size"));
      if (k == K_TIMING) snprintf(big, sizeof big, "%+.1f s", player_sub_style()->delayMs / 1000.0);
      else tracks_style_value(TRACKS_STYLE_SIZE, big, sizeof big);
      if (edit == k) { char t[128]; snprintf(t, sizeof t, "\xe2\x80\xb9 %s \xe2\x80\xba", big); snprintf(big, sizeof big, "%s", t); }
      snprintf(sub, sizeof sub, "%s", i18n(edit == k ? "Left, Right, then OK" : "OK to adjust"));
      break;
    case K_COLOR:
      snprintf(em, sizeof em, "%s", i18n("Color")); tracks_style_value(TRACKS_STYLE_COLOR, big, sizeof big);
      snprintf(sub, sizeof sub, "%s", i18n("OK for the next one")); break;
    case K_ALL_SUBS:
      snprintf(em, sizeof em, "%s", i18n("Everything")); snprintf(big, sizeof big, "%s", i18n("All subtitles"));
      snprintf(sub, sizeof sub, "%s", i18n("Languages and style")); break;
    case K_ALL_SOURCES:
      snprintf(em, sizeof em, "%s", i18n("Everything")); snprintf(big, sizeof big, "%s", i18n("All sources"));
      if (stream_n() > 0) snprintf(sub, sizeof sub, stream_n() == 1 ? i18n("%d source") : i18n("%d sources"), stream_n());
      break;
    case K_SHAPE:
      snprintf(em, sizeof em, "%s", i18n("Shape")); snprintf(big, sizeof big, "%s", player_aspect_label(player_aspect()));
      snprintf(sub, sizeof sub, "%s", i18n("OK for the next one")); break;
    case K_SPEED:
      snprintf(em, sizeof em, "%s", i18n("Speed")); snprintf(big, sizeof big, "%g\xc3\x97", video_speed_current());
      snprintf(sub, sizeof sub, "0.75\xc3\x97 - 2\xc3\x97"); break;
    case K_SLEEP: {
      const char *l = sleep_label(now), *v = strchr(l, ':');
      snprintf(em, sizeof em, "%s", i18n("Sleep timer"));
      snprintf(big, sizeof big, "%s", sleep_on() && v ? v + 2 : i18n("Off"));
      if (big[0] >= 'a' && big[0] <= 'z') big[0] -= 32;
      snprintf(sub, sizeof sub, "%s", i18n("Pauses the film")); break; }
    case K_START:
      snprintf(em, sizeof em, "%s", i18n("From the top")); snprintf(big, sizeof big, "%s", i18n("Start over"));
      snprintf(sub, sizeof sub, "%s", i18n("Back to 0:00")); break;
    case K_INFO:
      snprintf(em, sizeof em, "%s", i18n("Technical info")); snprintf(big, sizeof big, "%s", i18n(n->info[0][0] ? "On" : "Off"));
      snprintf(sub, sizeof sub, "%s", i18n("Size, format, buffer")); break;
    case K_EMPTY:
      if (r->person && person_state() == 0) snprintf(big, sizeof big, "%s", i18n("Loading"));
      else if (r->word == W_AUDIO) { snprintf(em, sizeof em, "%s", i18n("On now")); snprintf(big, sizeof big, "%s", i18n("Original")); }
      else snprintf(big, sizeof big, "%s", i18n("Nothing found"));
      break;
  }
  film_frame(c, 20, f, a);
  cardText(c, em, big, sub, on, dim, a);
}

static void drawRow(int slot, Uint32 now, const DeckNow *n, float a, float dx, float y) {
  const Row *r = &rows[slot];
  if (a <= .004f) return;
  // The card in focus goes last, over its neighbors.
  for (int pass = 0; pass < 2; pass++)
    for (int i = 0; i < r->n; i++) {
      float x = SIDE + cardX(r, i) - r->x + dx;
      if ((i == r->at) != pass || x + cardW(r, i) < -40 || x > NV_SCREEN_W + 40) continue;
      drawCard(r, slot, i, x, y, now, n, a);
    }
}

static void drawSeek(const DeckNow *n, float a) {
  SeekrPreview f[SEEKR_PREVIEWS];
  float px = SIDE + WIDE * anim_clamp(kPos, 0, 1);
  float x = anim_clamp(px - 320, 96, 1184), scale = n->pos >= 3595 || n->dur >= 7200 ? .66f : .8f, w, wd, tx, d = (float)(n->pos - n->from);
  char t[24], by[32], amount[24];
  int pic = -1, has;
  TxtLine l;
  seekr_track(n->pos, f);
  has = f[2].valid;
  { static const int NEAR[] = { 2, 1, 3, 0, 4 };        // while its own is still coming down
    for (int i = 0; i < SEEKR_PREVIEWS && pic < 0; i++) if (f[NEAR[i]].valid && f[NEAR[i]].tex) pic = NEAR[i]; }
  hms(t, sizeof t, n->pos);
  w = film_figures(t, 0, 0, scale, 1, FILM_WHITE, 0);
  hms(amount, sizeof amount, fabsf(d));
  snprintf(by, sizeof by, "%s%s", d < 0 ? "\xe2\x88\x92" : "+", amount);
  l = film_line(TXT_DK_VALUE, by, 0); wd = (float)l.w;
  if (has) {
    GfxRect r = { x, 528, 640, 360 };
    const float *lit = film_light(FILM_LIT);
    film_glow(r, 26, 60, .5f * a);
    if (pic >= 0) {
      gfx_tex_aspect_current = f[pic].aspect; gfx_card_force_cover_current = 1;
      gfx_rect(r, f[pic].tex, GFX_CARD, 0, 0, 0, 26 / r.h, 1.25f, 1.25f, 1.25f, a);
      gfx_tex_aspect_current = 0; gfx_card_force_cover_current = 0;
    } else gfx_color(r, 26 / r.h, .06f, .06f, .07f, a);
    gfx_ring(r, 26 / r.h, 6, lit[0], lit[1], lit[2], a);
    tx = x < 700 ? x + 688 : x - 48 - w;
  } else tx = anim_clamp(px - w * .5f, SIDE, SIDE + WIDE - w);     // no pictures: the time alone
  film_figures(t, tx, 764 - film_figures_h(scale) * .5f, scale, 1, FILM_WHITE, a);
  if (fabsf(d) >= .5f)
    film_ink(l, !has ? tx + (w - wd) * .5f : x < 700 ? tx + 4 : tx + w - wd - 4, 826 + (64 - l.h) * .5f, film_light(FILM_LIT), a);
}

static void drawSkip(float a, float shown) {
  TxtLine l = film_line(TXT_DK_WORD, skipText, 0);
  const float *lit = film_light(FILM_LIT), *acc = film_light(FILM_ACC);
  // On the credits it comes and goes with the controls, in its place among them.
  float at = skipCredits ? 1.0f : shown;
  float up = 46.0f * at, w = l.w + 92 + up, s = a * kSkip * (skipCredits ? shown : 1.0f);
  GfxRect r = { SIDE + WIDE - w, anim_mix(916, 556, at) + (1 - kSkip) * 40, w, 88 };
  if (s <= .004f || !l.tex) return;
  film_glow(r, 44, 60, .6f * s);
  gfx_color(r, .5f, .03f, .03f, .04f, .78f * s);
  if (skipFill > .002f) {
    gfx_crop(r.x, r.y, r.w * anim_clamp(skipFill, 0, 1), r.h);
    gfx_color(r, .5f, acc[0], acc[1], acc[2], .75f * s);
    gfx_no_crop();
  }
  gfx_ring(r, .5f, 5, lit[0], lit[1], lit[2], s);
  // With the controls up, Up is what presses it.
  gfx_icon((GfxRect){ r.x + 40, r.y + 26, 36, 36 }, "plr_chevron-up", 1, 1, 1, s * ramp(at * 2 - 1));
  film_ink(l, r.x + 46 + up, r.y + (88 - l.h) * .5f, FILM_WHITE, s);
  if (pointer_active()) pointer_target(r.x, r.y, r.w, r.h, stayUp, clickSkip, 0, 0);
}
static void drawInfo(const DeckNow *n, float a) {
  TxtLine l[4];
  float w = 0;
  int m = 0;
  for (int i = 0; i < 4; i++) if (n->info[i][0]) { l[m] = film_line(TXT_DK_LABEL, n->info[i], 1100); if (l[m].w > w) w = (float)l[m].w; m++; }
  if (!m) return;
  gfx_color((GfxRect){ SIDE, 60, w + 60, m * 42.0f + 44 }, 20.0f / (m * 42.0f + 44), 0, 0, 0, .62f * a);
  for (int i = 0; i < m; i++) film_ink(l[i], SIDE + 30, 82 + i * 42.0f + (42 - l[i].h) * .5f, FILM_WHITE, a);
}
void deck_toast(const char *text, float a) {
  TxtLine l = film_line(TXT_DK_TEXT, text, 1500);
  const float *lit = film_light(FILM_LIT);
  GfxRect r = { (NV_SCREEN_W - l.w - 88) * .5f, 58, l.w + 88.0f, 84 };
  if (!l.tex) return;
  gfx_color(r, .5f, .03f, .03f, .04f, .86f * a);
  gfx_ring(r, .5f, 3, lit[0], lit[1], lit[2], .6f * a);
  film_ink(l, r.x + 44, r.y + (84 - l.h) * .5f, FILM_WHITE, a);
}

void deck_draw(Uint32 now, const DeckNow *n, float a, float screen) {
  float y = (1.0f - ramp(kShown)) * SLIDE, calm = a * ramp(1 - kSeek * 2.2f);
  seen = *n;
  if (n->info[0][0]) drawInfo(n, screen);
  if (kSkip > 0) drawSkip(screen * ramp(1 - kRow * 3) * ramp(1 - kSeek * 3), ramp(kShown) * (1 - kSeek));
  if (a <= .004f) return;
  if (swapK < 1.0f || (kRow > .01f && kRow < .99f) || kShown < .99f) txt_boost(10);
  { float t = calm * ramp(1 - kRow * 2.2f);
    if (t > .004f) { drawTitle(n, t, y - SLIDE * kRow); drawLeft(n, t, y - SLIDE * kRow); } }
  { char at[8];
    TxtLine l;
    clockAt(at, sizeof at, time(NULL));
    l = film_line(TXT_DK_TITLE, at, 0);
    film_ink(l, SIDE + WIDE - l.w, 54 + (56 - l.h) * .5f, FILM_WHITE, calm); }
  if (kSeek > .01f) drawSeek(n, a * ramp(kSeek * 1.6f - .3f));
  drawBar(now, n, a, y);
  if (calm > .004f) drawWords(now, n, calm, y);
  if (kRow > .01f) {
    float ra = calm * ramp(kRow * 1.6f - .3f), ry = ROW_Y + (1 - kRow) * 200, in = ramp(swapK);
    if (swapK < 1.0f) drawRow(!live, now, n, ra * ramp(1 - swapK * 2), -swapDir * 90 * in, ry);
    drawRow(live, now, n, ra * (swapK < 1 ? ramp(swapK * 1.6f - .4f) : 1), swapDir * 90 * (1 - in), ry);
  }
}
