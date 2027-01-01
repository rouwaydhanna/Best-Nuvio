#include "undo.h"
#include "watch_service.h"
#include "alerts.h"
#include "island.h"
#include "lang.h"
#include "anim.h"
#include "catalog.h"
#include "discovery.h"
#include "gfx.h"
#include "keyboard.h"
#include "layout.h"
#include "library.h"
#include "pointer.h"
#include "profiles.h"
#include "progress.h"
#include "saved.h"
#include "settings.h"
#include "simkl.h"
#include "sync_progress.h"
#include "text.h"
#include "trakt.h"
extern int trakt_watchlist_kind(const char *imdb, const char *kind, int add);
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define UNDO_MS     8000u
#define UNDO_RETRY  1000u   // Trakt takes one watchlist request at a time
#define UNDO_TRIES  20
#define UNDO_WAITING 8

typedef enum { UN_NONE, UN_RESUME, UN_UNSAVE, UN_DROP } UndoKind;
typedef struct {
  UndoKind what;
  char imdb[64], kind[16], key[192];
  int dests, profile, tries;
  Uint32 at;        // offered at / next try
  char name[160];
} Undo;

static Undo cur;                    // on screen
static Undo waiting[UNDO_WAITING];  // unsaves Trakt was too busy to take
static float a;
static UndoKind drawn;              // keeps the text while the pill fades out

static const char *words(UndoKind what) {
  return what == UN_RESUME ? "Removed from Continue Watching" : what == UN_DROP ? "Dropped until you play it again"
       : "Removed from your library";
}

static void *sendResume(void *u) {
  Undo *o = (Undo *)u;
  // Another profile by now: its records are not this one's. The tombstone left
  // in the right profile goes out with that profile's next sync. Played again
  // while the pill was up: what is out there by now is the new place.
  if (o->profile == profiles_active() && prog_removed_ms(o->imdb) > 0) {
    trakt_playback_clear(o->imdb);
    sync_progress_remove(o->key);
  }
  free(o);
  return NULL;
}

// 1 = done with it, 0 = try again later.
static int sendUnsave(Undo *o) {
  if ((o->dests & UNDO_SIMKL) && simkl_active()) simkl_list_kind(o->imdb, o->kind, 0);
  o->dests &= ~UNDO_SIMKL;
  if (!(o->dests & UNDO_TRAKT) || !trakt_active()) return 1;
  if (trakt_watchlist_kind(o->imdb, o->kind, 0)) return 1;
  if (++o->tries < UNDO_TRIES) return 0;
  printf("[undo] Trakt never took the removal of %s\n", o->imdb); fflush(stdout);
  return 1;
}

static void commit(void) {
  if (cur.what == UN_RESUME) {
    Undo *o = (Undo *)malloc(sizeof *o);
    pthread_t t;
    simkl_playback_remove(cur.imdb);   // goes out on its own thread
    if (o) {
      *o = cur;
      if (pthread_create(&t, NULL, sendResume, o) == 0) pthread_detach(t);
      else sendResume(o);
    }
  } else if (cur.what == UN_UNSAVE && !sendUnsave(&cur)) {
    int i, slot = 0;
    for (i = 0; i < UNDO_WAITING; i++) if (!waiting[i].what) { slot = i; break; }
    waiting[slot] = cur;
    waiting[slot].at = SDL_GetTicks() + UNDO_RETRY;
  }
  cur.what = UN_NONE;
}

static void offer(UndoKind what, const char *imdb) {
  commit();   // a second removal settles the first
  memset(&cur, 0, sizeof cur);
  cur.what = drawn = what;
  cur.profile = profiles_active();
  cur.at = SDL_GetTicks();
  snprintf(cur.imdb, sizeof cur.imdb, "%s", imdb);
  { int i = cat_index_by_imdb(imdb);
    const CatItem *c = i >= 0 ? cat_item(i) : NULL;
    if (c) snprintf(cur.name, sizeof cur.name, "%s", c->title_text); }
}
void undo_offer_resume(const char *imdb, const char *key) {
  if (!imdb || !*imdb) return;
  offer(UN_RESUME, imdb);
  snprintf(cur.key, sizeof cur.key, "%s", key ? key : "");
}
// Nothing waits here for the pill to go: dropped.c takes its time by itself.
void undo_offer_drop(const char *imdb) { if (imdb && *imdb) offer(UN_DROP, imdb); }
void undo_offer_unsave(const char *imdb, const char *kind, int dests) {
  if (!imdb || !*imdb) return;
  offer(UN_UNSAVE, imdb);
  snprintf(cur.kind, sizeof cur.kind, "%s", kind ? kind : "");
  cur.dests = dests;
}
void undo_forget(const char *imdb) {
  int i;
  if (cur.what == UN_UNSAVE && saved_same_title(cur.imdb, imdb)) cur.what = UN_NONE;
  for (i = 0; i < UNDO_WAITING; i++)
    if (waiting[i].what && saved_same_title(waiting[i].imdb, imdb)) waiting[i].what = UN_NONE;
}

static void undo(void) {
  UndoKind what = cur.what;
  cur.what = UN_NONE;
  if (what == UN_RESUME) {
    desc_restore_resume(cur.imdb);
    cat_reapply_progress();
  } else if (what == UN_DROP) {
    cw_service_undrop(cur.imdb);
    cat_reapply_progress();
  } else if (what == UN_UNSAVE) {
    saved_undo(cur.imdb);
    cat_set_in_list_imdb(cur.imdb, 1);
    library_toggle_list(-1);
    desc_rebuild_rows();
  }
  printf("[undo] %s is back\n", cur.imdb); fflush(stdout);
}

int undo_event(const SDL_Event *e) {
  SDL_Keycode k;
  int sc;
  if (cur.what == UN_NONE || e->type != SDL_KEYDOWN || e->key.repeat) return 0;
  k = e->key.keysym.sym;
  sc = e->key.keysym.scancode;
  if (k != SDLK_s && k != SDLK_PAGEUP && sc != NV_SCANCODE_BLUE && sc != NV_SCANCODE_CH_UP)
    return 0;
  undo();
  return 1;
}

void undo_update(float dt, Uint32 now) {
  int i;
  float target;
  if (cur.what && ((Sint32)(now - cur.at) >= (Sint32)UNDO_MS || cur.profile != profiles_active())) commit();
  for (i = 0; i < UNDO_WAITING; i++)
    if (waiting[i].what && (Sint32)(now - waiting[i].at) >= 0) {
      if (sendUnsave(&waiting[i])) waiting[i].what = UN_NONE;
      else waiting[i].at = now + UNDO_RETRY;
    }
  target = cur.what ? 1.0f : 0.0f;
  if (island_on()) {            // the clock offers it
    static IslandNote o;
    const char *what = i18n(words(cur.what));
    a = 0.0f;
    if (!cur.what) return;
    memset(&o, 0, sizeof o);
    o.kind = ISLAND_UNDO;
    snprintf(o.key, sizeof o.key, "u:%s:%u", cur.imdb, (unsigned)cur.at);
    snprintf(o.title, sizeof o.title, "%s", cur.name[0] ? cur.name : what);
    if (cur.name[0]) snprintf(o.line, sizeof o.line, "%s", what);
    snprintf(o.act, sizeof o.act, "%s", i18n("Undo"));
    o.icon = "plr_rotate-ccw";
    alerts_art(cur.imdb, o.poster, o.art, sizeof o.art);
    island_want(&o);
    return;
  }
  a = settings_animations_reduced() ? target : anim_spring(a, target, dt, NV_SPRING_SCREEN);
}

static void pointerUndo(int x, int y) { (void)x; (void)y; if (cur.what) undo(); }

void undo_draw(Uint32 now) {
  const float h = 72.0f, pad = 30.0f, capH = 38.0f;
  TxtLine t, key, u;
  float w, x, y, capW;
  (void)now;
  if (a < 0.01f || drawn == UN_NONE) return;
  t   = txt_line(TXT_BODY, words(drawn), 238, 239, 242, 255);
  key = txt_line(TXT_CAPTION2, "CH +", 238, 239, 242, 255);   // i18n-ok: name of the key on the remote
  u   = txt_line(TXT_BODY, "Undo", 255, 255, 255, 255);
  capW = (float)key.w + 24.0f;
  w = pad + (float)t.w + 36.0f + capW + 14.0f + (float)u.w + pad;
  x = (NV_SCREEN_W - w) * 0.5f;
  y = NV_SCREEN_H - 132.0f + (1.0f - a) * 28.0f;
  gfx_color((GfxRect){ x, y, w, h }, NV_RADIUS_PILL, 0.10f, 0.10f, 0.115f, 0.97f * a);
  txt_draw_alpha(t, x + pad, y + (h - (float)t.h) * 0.5f, a);
  x += pad + (float)t.w + 36.0f;
  gfx_color((GfxRect){ x, y + (h - capH) * 0.5f, capW, capH }, 9.0f / capH, 1, 1, 1, 0.16f * a);
  txt_draw_alpha(key, x + 12.0f, y + (h - (float)key.h) * 0.5f, a);
  txt_draw_alpha(u, x + capW + 14.0f, y + (h - (float)u.h) * 0.5f, a);
  if (pointer_active() && cur.what)
    pointer_target((NV_SCREEN_W - w) * 0.5f, y, w, h, NULL, pointerUndo, 0, 0);
}

void undo_flush(void) {
  int i;
  commit();
  for (i = 0; i < UNDO_WAITING; i++)
    if (waiting[i].what) { sendUnsave(&waiting[i]); waiting[i].what = UN_NONE; }
}
