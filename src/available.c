// Stream availability on Home cards. See available.h.
#include "available.h"
#include "source_cache.h"
#include "source_filter.h"
#include "home_release.h"
#include "fake_sources.h"
#include "plugins.h"
#include "streams.h"
#include "badges.h"
#include "debrid.h"
#include "addons.h"
#include "settings.h"
#include "gfx.h"
#include "text.h"
#include "layout.h"
#include "lang.h"
#include "data.h"
#include <sys/stat.h>
#include <time.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// HOW LONG AN ANSWER HOLDS. Found sources rarely disappear, so 6 h. "None"
// is what changes on release day, so it is asked again after 30 min. No addon
// answering at all is the network, not the title: 2 min, and nothing is drawn.
// In SECONDS of wall clock, because the answers are kept on disk
// (disponivel.txt) and must survive restarting the app.
#define AVAIL_WORTH_HAS_S   (6L * 3600L)
#define AVAIL_WORTH_NO_S   (30L * 60L)
#define AVAIL_WORTH_CRASH_S (2L * 60L)
// How long an expired answer is still remembered, for avail_watchable alone.
#define AVAIL_KEEP_S (14L * 24L * 3600L)
#define AVAIL_MAX 768
// Lookups running at the same time (each asks every addon with AVAIL_THREADS).
#define AVAIL_JOBS 3
// Cards the Home offers per frame: the focused one, its neighbours, the
// visible Continue watching cards.
#define AVAIL_CAND_MAX 32
// Threads per lookup: the real search uses ADD_THREADS; a background check asks
// fewer addons at once so it never competes much with what is on screen.
#define AVAIL_THREADS 3

typedef struct {
  unsigned h;         // hash of id: the per-card lookups compare this first
  char id[80];
  AvailInfo info;      // estado AVAIL_NOTHING = failed (no addon answered)
  long em;            // time(NULL) when it was stored
  int used;
  int old;            // expired already when it was read from disk: no badge from it
  int hides;          // answered with "Hide bad sources" on: the other way it counts anew
} Entry;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static Entry cache[AVAIL_MAX];
static int next;               // ring: the oldest entry is replaced
static int busy;               // lookup threads running
static volatile int cancel;     // bumped by avail_yield: running lookups drop out
static char fetching[AVAIL_JOBS][80];   // ids in flight ("" = free slot)
static int loaded;             // disponivel.txt read

static int focusSig = -2;          // last focus signature from the Home
static Uint32 focusSince, lastRound;

// This frame's wish list from the Home (avail_candidate), consumed by avail_step.
static struct { char id[80], kind[8]; int prio; } cand[AVAIL_CAND_MAX];
static int nCand;

void avail_id(const CatItem *ci, char *dst, size_t n) {
  int t, e;
  if (!n) return;
  dst[0] = 0;
  if (!ci || !ci->imdb[0]) return;
  if (!strcmp(ci->kind, "movie")) { snprintf(dst, n, "%s", cat_id_source(ci)); return; }
  if (strcmp(ci->kind, "series")) return;
  t = ci->seasonSource > 0 ? ci->seasonSource : ci->season > 0 ? ci->season : 1;
  e = ci->episode2 > 0 ? ci->episode2 : 1;
  snprintf(dst, n, "%s:%d:%d", cat_id_source(ci), t, e);
}

static const char *serviceOf(uint64_t m) {
  static const struct { const char *id, *name_str; } t[] = {
    { "p-netflix", "Netflix" }, { "p-prime", "Prime Video" }, { "p-appletv", "Apple TV+" },
    { "p-disney", "Disney+" }, { "p-max", "Max" }, { "p-hulu", "Hulu" },
    { "p-peacock", "Peacock" }, { "p-paramount", "Paramount+" }, { "p-crave", "Crave" },
    { "p-crunchyroll", "Crunchyroll" },
  };
  size_t i;
  for (i = 0; i < sizeof t / sizeof *t; i++) if (badges_has(m, t[i].id)) return t[i].name_str;
  return "";
}

// A movie still in theaters often HAS sources: camera recordings. Those are not
// "out on a streaming platform", which is the question Roro asked, so they never
// count. With "Hide bad sources" the app does not show them either, and the card
// says "No sources"; without it they get their own gray "CAM" pill.
static void summarize(const char *id, const char *kind, Stream *l, int n, int hides, AvailInfo *o) {
  int i, cams = 0, votes[16] = {0}, k, best = -1;
  const char *names[16];
  int nNames = 0;
  SourceHidden h;
  memset(o, 0, sizeof *o);
  memset(&h, 0, sizeof h);
  // The same rules as the list of the title (setList in streams.c).
  if (hides) {
    int film = !strcmp(kind, "movie");
    SourceRules rules = { film, film ? home_release_minutes(id) : 0, film ? home_release_early(id) : 0, fake_sources_known, (void *)id };
    int k = 0;
    for (i = 0; i < n; i++) if (l[i].url[0] || debrid_active()) l[k++] = l[i];
    n = source_filter(l, k, &rules, &h);
  }
  for (i = 0; i < n; i++) {
    const Stream *s = &l[i];
    uint64_t m = s->badges;
    // Same rule as the source list: a torrent without a url only plays with a
    // debrid service (streams.c stream_set_list).
    if (!s->url[0] && !debrid_active()) continue;
    if (source_is_cam(s)) { cams++; continue; }
    o->sources++;
    if (s->height_px > o->height_px) o->height_px = s->height_px;
    if (s->dolbyVision || badges_has(m, "v-dv") || badges_has(m, "a-atmos-dv") ||
        badges_has(m, "a-truehd-dv") || badges_has(m, "a-dd-dv")) o->dv = 1;
    if (badges_source_hdr(m)) o->hdr = 1;
    // The service MOST sources name, not the first one: one odd release
    // tagged AMZN among ten NF ones should not label the card Prime Video.
    { const char *sv = serviceOf(m);
      if (sv[0]) {
        for (k = 0; k < nNames && strcmp(names[k], sv); k++) {}
        if (k == nNames && nNames < 16) names[nNames++] = sv;
        if (k < 16) votes[k]++;
      } }
  }
  // The same minimum as the list of the title (stream_set_found). The plugins are
  // not asked here: with them the title may still have enough, unless it is a film that
  // is only in cinemas.
  if (hides && !source_enough(l, n, &h) && (h.onlyCinema || !plugins_active())) {
    memset(o, 0, sizeof *o);
    nNames = 0;
  }
  for (k = 0; k < nNames; k++) if (best < 0 || votes[k] > votes[best]) best = k;
  if (best >= 0) snprintf(o->service, sizeof o->service, "%s", names[best]);
  o->state = o->sources ? AVAIL_HAS : cams ? AVAIL_SO_CAM : AVAIL_NO;
}

// --- cache -----------------------------------------------------------------------
static unsigned hashId(const char *s) {
  unsigned h = 2166136261u;
  while (*s) { h ^= (unsigned char)*s++; h *= 16777619u; }
  return h;
}

static Entry *find(const char *id) {
  unsigned h = hashId(id);
  int i;
  for (i = 0; i < AVAIL_MAX; i++)
    if (cache[i].h == h && cache[i].used && !strcmp(cache[i].id, id)) return &cache[i];
  return NULL;
}

static long validity(const Entry *e) {
  return e->info.state == AVAIL_HAS ? AVAIL_WORTH_HAS_S
       : e->info.state == AVAIL_NOTHING ? AVAIL_WORTH_CRASH_S : AVAIL_WORTH_NO_S;
}
static int fresh(const Entry *e) {
  return e && e->hides == settings_hide_bad_sources() && time(NULL) - e->em < validity(e);
}

static int kept(const Entry *e) {
  return e->hides == settings_hide_bad_sources() && time(NULL) - e->em < AVAIL_KEEP_S;
}

// --- disk: one line per answer, rewritten after each new one ----------------
// "<id>\t<estado>\t<altura>\t<dv>\t<hdr>\t<fontes>\t<servico>\t<em>\t<hides>"
// Lines without the last field are from before "Hide bad sources": asked again. Its 2 says
// the line was judged by the rules of 2.26.3: a film found to have sources before them
// ("Dune: Part Three", in cinemas) is asked again too.
#define AVAIL_RULES 2
static void path_str(char *dst, size_t n) {
  if (!data_path(dst, (unsigned)n, "disponivel.txt")) dst[0] = 0;
}

static void load(void) {   // with `trava` held
  char c[600], l[256];
  FILE *f;
  loaded = 1;
  path_str(c, sizeof c);
  if (!c[0] || !(f = fopen(c, "r"))) return;
  while (fgets(l, sizeof l, f)) {
    Entry e;
    char *field[9], *p = l;
    int k = 0;
    memset(&e, 0, sizeof e);
    l[strcspn(l, "\r\n")] = 0;
    while (k < 9) { field[k++] = p; p = strchr(p, '\t'); if (!p) break; *p++ = 0; }
    if (k < 9) continue;
    snprintf(e.id, sizeof e.id, "%s", field[0]);
    e.info.state = atoi(field[1]); e.info.height_px = atoi(field[2]);
    e.info.dv = atoi(field[3]); e.info.hdr = atoi(field[4]); e.info.sources = atoi(field[5]);
    snprintf(e.info.service, sizeof e.info.service, "%s", field[6]);
    e.em = atol(field[7]); e.hides = atoi(field[8]);
    if (!(e.hides & AVAIL_RULES) && e.hides && e.info.state == AVAIL_HAS && !strchr(e.id, ':')) continue;
    e.hides &= 1;
    e.used = 1; e.h = hashId(e.id);
    if (!e.id[0] || e.info.state < AVAIL_HAS || !kept(&e)) continue;
    e.old = !fresh(&e);
    cache[next] = e; next = (next + 1) % AVAIL_MAX;
  }
  fclose(f);
}

static void write_out(void) {   // with `trava` held
  char c[600], tmp[620];
  FILE *f;
  int i;
  path_str(c, sizeof c);
  if (!c[0]) return;
  snprintf(tmp, sizeof tmp, "%s.tmp", c);
  if (!(f = fopen(tmp, "w"))) return;
  for (i = 0; i < AVAIL_MAX; i++) {
    const Entry *e = &cache[(next + i) % AVAIL_MAX];   // oldest first
    if (!e->used || e->info.state < AVAIL_HAS || !kept(e)) continue;
    fprintf(f, "%s\t%d\t%d\t%d\t%d\t%d\t%s\t%ld\t%d\n", e->id, e->info.state, e->info.height_px,
            e->info.dv, e->info.hdr, e->info.sources, e->info.service, e->em, e->hides | AVAIL_RULES);
  }
  fclose(f);
  rename(tmp, c);
  data_mark_dirty(1);
}

static void store(const char *id, const AvailInfo *info, int hides) {
  Entry *e = find(id);
  // Nobody answered: what was known stays, and is asked again as soon as a failure is.
  if (e && info->state == AVAIL_NOTHING && e->info.state >= AVAIL_HAS && e->hides == hides) {
    e->old = 0;
    e->em = (long)time(NULL) - validity(e) + AVAIL_WORTH_CRASH_S;
    return;
  }
  if (!e) { e = &cache[next]; next = (next + 1) % AVAIL_MAX; }
  memset(e, 0, sizeof *e);
  snprintf(e->id, sizeof e->id, "%s", id);
  e->h = hashId(e->id);
  e->info = *info;
  e->hides = hides;
  e->em = (long)time(NULL);
  e->used = 1;
}

static int emFlight(const char *id) {
  int k;
  for (k = 0; k < AVAIL_JOBS; k++) if (!strcmp(fetching[k], id)) return 1;
  return 0;
}

// --- the lookup thread -------------------------------------------------------
typedef struct { char id[80], kind[8]; int slot, gen; } Request;

static int wasCancelled(void *u) { const Request *p = u; return cancel != p->gen; }

static void *thread(void *u) {
  Request *p = u;
  Stream *l = NULL;
  int replied = 0, n, hides = settings_hide_bad_sources();
  AvailInfo info;
  n = addons_query_counting(p->id, p->kind, AVAIL_THREADS, wasCancelled, p, &l, &replied);
  pthread_mutex_lock(&lock);
  if (n >= 0 && cancel == p->gen) {
    if (n == 0 && replied == 0) memset(&info, 0, sizeof info);   // network, not title
    else summarize(p->id, p->kind, l, n, hides, &info);
    store(p->id, &info, hides);
    if (info.state >= AVAIL_HAS) write_out();
    printf("[available] %s: %d sources, %d real, best %dp%s (%d addons answered)\n",
           p->id, n, info.sources, info.height_px,
           info.state == AVAIL_SO_CAM ? ", so CAM" : "", replied);
  } else {
    printf("[available] %s: yielded to the real search\n", p->id);
  }
  busy--;
  fetching[p->slot][0] = 0;
  pthread_mutex_unlock(&lock);
  fflush(stdout);
  free(l);
  free(p);
  return NULL;
}

void avail_yield(void) {
  pthread_mutex_lock(&lock);
  if (busy) cancel++;
  pthread_mutex_unlock(&lock);
}

// Keeps the AVAIL_CAND_MAX best (lowest priority) cards that still need a
// lookup; the Home may offer hundreds per round.
void avail_candidate(const CatItem *ci, int prio) {
  char id[80];
  int k, worst = 0, free_;
  Entry *e;
  if (!ci) return;
  avail_id(ci, id, sizeof id);
  if (!id[0]) return;
  for (k = 0; k < nCand; k++)
    if (!strcmp(cand[k].id, id)) { if (prio < cand[k].prio) cand[k].prio = prio; return; }
  if (nCand >= AVAIL_CAND_MAX) {
    for (k = 1; k < nCand; k++) if (cand[k].prio > cand[worst].prio) worst = k;
    if (cand[worst].prio <= prio) return;
  }
  pthread_mutex_lock(&lock);
  if (!loaded) load();
  e = find(id);
  free_ = !fresh(e) && !emFlight(id);
  pthread_mutex_unlock(&lock);
  if (!free_) return;
  k = nCand < AVAIL_CAND_MAX ? nCand++ : worst;
  snprintf(cand[k].id, sizeof cand[k].id, "%s", id);
  snprintf(cand[k].kind, sizeof cand[k].kind, "%s", ci->kind);
  cand[k].prio = prio;
}

int avail_wants_candidates(Uint32 now, int sig) {
  return settings_availability() && avail_wants_lookups(now, sig);
}

int avail_wants_lookups(Uint32 now, int sig) {
  int frees;
  if (sig != focusSig) { focusSig = sig; focusSince = now; }
  // Nothing new starts while the person is moving: the focus must rest.
  if (now - focusSince < AVAIL_WAIT_MS || now - lastRound < 250u) return 0;
  if (addons_busy() || addons_n() <= 0) return 0;
  pthread_mutex_lock(&lock);
  frees = AVAIL_JOBS - busy;
  pthread_mutex_unlock(&lock);
  if (frees <= 0) return 0;
  lastRound = now;
  nCand = 0;
  return 1;
}

int avail_answered(const CatItem *ci) {
  char id[80];
  Entry *e;
  int r;
  if (!settings_availability()) return 1;
  avail_id(ci, id, sizeof id);
  if (!id[0]) return 1;
  pthread_mutex_lock(&lock);
  if (!loaded) load();
  e = find(id);
  r = e && !e->old;
  pthread_mutex_unlock(&lock);
  return r;
}

void avail_step(void) {
  int frees;
  if (!nCand) return;
  pthread_mutex_lock(&lock);
  if (!loaded) load();
  frees = AVAIL_JOBS - busy;
  while (frees > 0) {
    int k, best = -1, slot;
    Request *p;
    pthread_t t;
    pthread_attr_t at;
    for (k = 0; k < nCand; k++) {
      if (cand[k].prio < 0) continue;
      if (fresh(find(cand[k].id)) || emFlight(cand[k].id)) continue;
      if (best < 0 || cand[k].prio < cand[best].prio) best = k;
    }
    if (best < 0) break;
    for (slot = 0; slot < AVAIL_JOBS && fetching[slot][0]; slot++) {}
    if (slot >= AVAIL_JOBS) break;
    cand[best].prio = -1;
    p = calloc(1, sizeof *p);
    if (!p) break;
    snprintf(p->id, sizeof p->id, "%s", cand[best].id);
    snprintf(p->kind, sizeof p->kind, "%s", cand[best].kind);
    p->slot = slot; p->gen = cancel;
    snprintf(fetching[slot], sizeof fetching[slot], "%s", p->id);
    busy++;
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&t, &at, thread, p) != 0) { busy--; fetching[slot][0] = 0; free(p); frees = 0; }
    pthread_attr_destroy(&at);
    frees--;
  }
  pthread_mutex_unlock(&lock);
  nCand = 0;
}

int avail_info(const CatItem *ci, AvailInfo *out) {
  char id[80];
  Entry *e;
  int r;
  if (out) memset(out, 0, sizeof *out);
  avail_id(ci, id, sizeof id);
  if (!id[0]) return AVAIL_NOTHING;
  pthread_mutex_lock(&lock);
  if (!loaded) load();
  e = find(id);
  if (e && e->old) e = NULL;
  // An old answer stays on screen while the new one is fetched: a title that
  // had 4K this morning almost surely still has it.
  if (e && out) *out = e->info;
  r = e ? e->info.state : emFlight(id) ? AVAIL_FETCHING : AVAIL_NOTHING;
  if (!e && out) out->state = r;
  pthread_mutex_unlock(&lock);
  return r;
}

int avail_watchable(const CatItem *ci) {
  char id[80];
  Entry *e;
  int state = AVAIL_NOTHING, early;
  avail_id(ci, id, sizeof id);
  if (!id[0]) return 1;                       // a channel: nothing to look up
  pthread_mutex_lock(&lock);
  if (!loaded) load();
  e = find(id);
  if (e && e->hides == settings_hide_bad_sources()) state = e->info.state;
  pthread_mutex_unlock(&lock);
  if (state == AVAIL_HAS) return 1;
  // The plugins are not asked in the background: with them, "none" is not the last word.
  if (state != AVAIL_NOTHING && !plugins_active()) return 0;
  early = strcmp(ci->kind, "movie") ? 0 : home_release_early(id);
  if (early == 1) return 0;
  return state == AVAIL_NOTHING ? -1 : 1;
}

// --- drawing ---------------------------------------------------------------------
// Smaller than the Sources sheet pills (32 px): these sit on the art.
#define AVAIL_H    26.0f
#define AVAIL_PADX 9.0f
#define AVAIL_GAP  6.0f

static float pill(float x, float y, const char *txt, unsigned color, int dark, float a) {
  int c = dark ? 18 : 248;
  TxtLine l = txt_line(TXT_COND_MINI, txt, c, c, c, 255);
  float w = (float)l.w + AVAIL_PADX * 2.0f;
  float r = ((color >> 16) & 255) / 255.0f, g = ((color >> 8) & 255) / 255.0f, b = (color & 255) / 255.0f;
  gfx_color((GfxRect){ x, y + 2.0f, w, AVAIL_H }, NV_RADIUS_PILL, 0, 0, 0, 0.30f * a);
  gfx_color((GfxRect){ x, y, w, AVAIL_H }, NV_RADIUS_PILL, r, g, b, 0.94f * a);
  txt_draw_alpha(l, x + AVAIL_PADX, y + (AVAIL_H - (float)l.h) * 0.5f, a);
  return w;
}

// QUIET AT REST: a row of ten posters with ten yellow and red pills shouted
// louder than the posters. Out of focus the badge is dark glass with light
// text; the colour comes in with the card's focus spring. Same text, same
// width, so nothing moves.
static float pillF(float x, float y, const char *txt, unsigned color, int dark, float focus, float a) {
  float q = settings_quiet_badges() ? 1.0f - focus : 0.0f, w = 0.0f;
  if (q <= 0.004f) return pill(x, y, txt, color, dark, a);
  { TxtLine l = txt_line(TXT_COND_MINI, txt, 232, 234, 239, 255);
    w = (float)l.w + AVAIL_PADX * 2.0f;
    gfx_color((GfxRect){ x, y, w, AVAIL_H }, NV_RADIUS_PILL, 0.05f, 0.05f, 0.06f, 0.72f * q * a);
    txt_draw_alpha(l, x + AVAIL_PADX, y + (AVAIL_H - (float)l.h) * 0.5f, q * a); }
  if (focus > 0.004f) pill(x, y, txt, color, dark, focus * a);
  return w;
}

static float pillWidth(const char *txt) {
  TxtLine l = txt_line(TXT_COND_MINI, txt, 0, 0, 0, 255);
  return (float)l.w + AVAIL_PADX * 2.0f;
}

static unsigned colorService(const char *s) {
  if (!strcmp(s, "Netflix")) return 0xE50914u;
  if (!strcmp(s, "Prime Video")) return 0x00A8E1u;
  if (!strcmp(s, "Disney+")) return 0x113CCFu;
  if (!strcmp(s, "Max")) return 0x5822B4u;
  if (!strcmp(s, "Hulu")) return 0x1CE783u;
  if (!strcmp(s, "Paramount+")) return 0x0064FFu;
  if (!strcmp(s, "Crunchyroll")) return 0xF47521u;
  if (!strcmp(s, "Crave")) return 0x1A3D6Du;
  return 0x2B2B2Eu;
}

void avail_draw(const CatItem *ci, float x, float y, float maxW, float focus, float alpha) {
  AvailInfo d;
  float px, lim;
  const char *res = NULL;
  unsigned color = 0;
  int dark = 0;
  if (!settings_availability() || alpha <= 0.004f) return;
  avail_info(ci, &d);
  px = x + 12.0f; y += 12.0f; lim = x + maxW - 12.0f;
  switch (d.state) {
    case AVAIL_NO:
      pill(px, y, i18n("No sources"), 0x30343Cu, 0, (0.92f) * alpha);
      return;
    case AVAIL_SO_CAM:
      pill(px, y, "CAM", 0x5A606Cu, 0, (0.92f) * alpha);
      return;
    case AVAIL_HAS: break;
    default: return;
  }
  if (d.height_px >= 2160) { res = "4K"; color = 0xE8A317u; dark = 1; }
  else if (d.height_px >= 1440) { res = "1440p"; color = 0x2F6FEDu; }
  else if (d.height_px >= 1080) { res = "1080p"; color = 0x2F6FEDu; }
  else if (d.height_px >= 720) { res = "720p"; color = 0x2E9E5Bu; }
  else if (d.height_px > 0) { res = "SD"; color = 0x5A606Cu; }
  else { res = i18n("Available"); color = 0x2E9E5Bu; }
  if (focus < 0.0f) focus = 0.0f; else if (focus > 1.0f) focus = 1.0f;
  px += pillF(px, y, res, color, dark, focus, alpha) + AVAIL_GAP;
  // The service on every card (when it fits): it tells "on Netflix" apart
  // from "out somewhere" while scanning a row. DV/HDR come AFTER it and only
  // with the focus, fading with it, so nothing already on screen moves.
  if (d.service[0] && px + pillWidth(d.service) <= lim)
    px += pillF(px, y, d.service, colorService(d.service),
                 !strcmp(d.service, "Hulu") || !strcmp(d.service, "Prime Video"), focus, alpha) + AVAIL_GAP;
  if (focus < 0.01f) return;
  if (d.dv && px + pillWidth("DV") <= lim)
    pill(px, y, "DV", 0x7B3FE4u, 0, focus * alpha);
  else if (d.hdr && px + pillWidth("HDR") <= lim)
    pill(px, y, "HDR", 0xF08A24u, 1, focus * alpha);
}
