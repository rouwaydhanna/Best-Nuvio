// "New episode" tag on Home posters. See new_episode.h.
#include "new_episode.h"
#include "schedule.h"
#include "dropped.h"
#include "watched_ep.h"
#include "trakt.h"
#include "gfx.h"
#include "text.h"
#include "layout.h"
#include "lang.h"
#include <string.h>
#include <stdio.h>

#define NE_MAX   160
#define NE_LIFE  30000u   // ms a memo entry is trusted
#define NE_FADE  260.0f   // ms, same as the screen crossfade
#define NE_H     26.0f
#define NE_PADX  10.0f

typedef struct {
  char id[24];
  int  has;
  Uint32 when;    // when it was computed
  Uint32 since;     // when `tem` became 1 (fade-in)
} NeMemo;

static NeMemo memo[NE_MAX];
static int nMemo, nextSub;
static int versionSchedule = -1, nWatched = -1;
static unsigned givenUp;

int new_episode_rule(int follows, int hasEp, int watched, int mapReady) {
  if (!follows || !hasEp || !mapReady) return 0;
  return watched != 1;
}

static int ehSeries(const CatItem *ci) {
  return ci && (!strcmp(ci->kind, "series") || ci->nSeasons > 0);
}

static void idSeries(const CatItem *ci, char *dst, size_t size) {
  const char *s = cat_id_source(ci);
  size_t i = 0;
  while (s[i] && s[i] != ':' && i + 1 < size) { dst[i] = s[i]; i++; }
  dst[i] = 0;
}

static int compute(const CatItem *ci, const char *id) {
  int t = 0, e = 0, hasEp, follows, watched, ready;
  hasEp = schedule_ep_recent(id, NV_NEW_EPISODE_DAYS, &t, &e);
  if (!hasEp || dropped_has(id)) return 0;
  follows = ci->inList || watched_ep_count(id) > 0 || schedule_reminder(id);
  ready = !trakt_active() || watched_ep_n() > 0;
  watched = watched_ep_state(id, t, e);
  return new_episode_rule(follows, hasEp, watched, ready);
}

int new_episode_has(const CatItem *ci) {
  char id[24];
  Uint32 now;
  int i, v, nv;
  if (!ehSeries(ci)) return 0;
  idSeries(ci, id, sizeof id);
  if (strncmp(id, "tt", 2)) return 0;
  now = SDL_GetTicks();
  // Anything that can change the answer empties the memo: the agenda got new
  // data, or the watched map changed (a sync, or the person marked an episode).
  v = schedule_version(); nv = watched_ep_n();
  if (v != versionSchedule || nv != nWatched || givenUp != dropped_revision()) {
    givenUp = dropped_revision();
    for (i = 0; i < nMemo; i++) memo[i].when = 0;
    versionSchedule = v; nWatched = nv;
  }
  for (i = 0; i < nMemo; i++) {
    if (strcmp(memo[i].id, id)) continue;
    if (!memo[i].when || now - memo[i].when > NE_LIFE) {
      int has = compute(ci, id);
      if (has && !memo[i].has) memo[i].since = now;
      memo[i].has = has; memo[i].when = now ? now : 1;
    }
    return memo[i].has;
  }
  { NeMemo *m = nMemo < NE_MAX ? &memo[nMemo++] : &memo[(nextSub++) % NE_MAX];
    snprintf(m->id, sizeof m->id, "%s", id);
    m->has = compute(ci, id);
    m->when = now ? now : 1;
    m->since = now;
    return m->has; }
}

static float fadeOf(const CatItem *ci) {
  char id[24];
  int i;
  idSeries(ci, id, sizeof id);
  for (i = 0; i < nMemo; i++)
    if (!strcmp(memo[i].id, id)) {
      float f = (float)(SDL_GetTicks() - memo[i].since) / NE_FADE;
      return f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
    }
  return 1.0f;
}

void new_episode_draw(const CatItem *ci, float x, float y, float w, float h, float alpha) {
  TxtLine l;
  float pw, px, py;
  if (alpha <= 0.004f || !new_episode_has(ci)) return;
  alpha *= fadeOf(ci);
  if (alpha <= 0.004f) return;
  l = txt_line(TXT_COND_MINI, i18n("New episode"), 255, 255, 255, 255);
  pw = (float)l.w + NE_PADX * 2.0f;
  if (pw > w - 16.0f) return;
  px = x + (w - pw) * 0.5f;
  py = y + h - NE_H - 12.0f;
  gfx_color((GfxRect){ px, py + 2.0f, pw, NE_H }, NV_RADIUS_PILL, 0, 0, 0, 0.35f * alpha);
  gfx_color((GfxRect){ px, py, pw, NE_H }, NV_RADIUS_PILL, 229 / 255.0f, 9 / 255.0f, 20 / 255.0f, 0.95f * alpha);
  txt_draw_alpha(l, px + NE_PADX, py + (NE_H - (float)l.h) * 0.5f, alpha);
}
