#include "dropped.h"
#include "trakt.h"
#include "data.h"
#include "js.h"
#include "net.h"
#include "profiles.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define MAX 1000
#define SETTLE_SEC 10        // longer than the Undo pill stays (undo.c)
#define LATE_SEC 120         // a list asked for right after ours may not have it yet

// Written in the file: the numbers stay.
typedef enum {
  ST_NEW = 1,                // dropped here, Trakt does not know
  ST_TAKEN = 2,              // Trakt took it, and its list never had it yet. It leaves out shows
                             // without a single episode watched: not being there says nothing
  ST_LISTED = 3,             // it is on Trakt's list. Gone from there = back
  ST_BACK = 4,               // back here, Trakt does not know
  ST_BACK_TAKEN = 5          // Trakt knows; the list may still say otherwise for a moment
} State;
typedef struct { long tt, tmdb, at, sent; int state, tried; unsigned serial; } Show;

static Show shows[MAX];
static int nShows, loaded = -1;          // `loaded`: whose file this is
static unsigned revision = 1, serials, answers;
static int live, failures;
static long tryAt;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static int isDropped(const Show *s) { return s->state <= ST_LISTED; }

// The ones below: with `lock` held.
static void fileOf(char *dst, size_t n, int profile) { snprintf(dst, n, "dropped-p%d.txt", profile); }
static void writeFile(void) {
  char name[32], *out;
  size_t n = 0, cap = (size_t)nShows * 72 + 1;
  fileOf(name, sizeof name, loaded);
  if (!nShows) { data_erase(name); return; }
  if (!(out = malloc(cap))) return;
  for (int i = 0; i < nShows; i++)
    n += (size_t)snprintf(out + n, cap - n, "%ld\t%ld\t%d\t%ld\n", shows[i].tt, shows[i].tmdb, shows[i].state, shows[i].at);
  data_write(name, out);
  free(out);
}
static void ready(void) {
  int p = profiles_active();
  char name[32], *text, *line, *save = NULL;
  if (p == loaded) return;
  loaded = p; nShows = 0; tryAt = 0; failures = 0; revision++;
  fileOf(name, sizeof name, p);
  text = data_read(name);
  for (line = text ? strtok_r(text, "\n", &save) : NULL; line && nShows < MAX; line = strtok_r(NULL, "\n", &save)) {
    Show s;
    memset(&s, 0, sizeof s);
    if (sscanf(line, "%ld\t%ld\t%d\t%ld", &s.tt, &s.tmdb, &s.state, &s.at) != 4 || (s.tt <= 0 && s.tmdb <= 0) ||
        s.state < ST_NEW || s.state > ST_BACK_TAKEN) continue;
    s.tried = 1;             // it may have gone out before the app was closed
    s.serial = ++serials;
    shows[nShows++] = s;
  }
  free(text);
}
// "tt0123:1:2" -> tt, "tmdb:45:1:2" -> tmdb. 0 when it is neither.
static int numbers(const char *id, long *tt, long *tmdb) {
  *tt = *tmdb = 0;
  if (!id) return 0;
  if (!strncmp(id, "tt", 2)) *tt = atol(id + 2);
  else if (!strncmp(id, "tmdb:", 5)) *tmdb = atol(id + 5);
  return *tt > 0 || *tmdb > 0;
}
static int find(long tt, long tmdb) {
  for (int i = 0; i < nShows; i++)
    if ((tt && shows[i].tt == tt) || (tmdb && shows[i].tmdb == tmdb)) return i;
  return -1;
}
static void leave(int i) { shows[i] = shows[--nShows]; }
static Show *enter(long tt, long tmdb) {
  Show *s;
  if (nShows == MAX) return NULL;
  s = &shows[nShows++];
  memset(s, 0, sizeof *s);
  s->tt = tt; s->tmdb = tmdb;
  return s;
}
static void set(Show *s, State state) { s->state = state; s->at = (long)time(NULL); s->serial = ++serials; }

int dropped_has(const char *id) {
  long tt, tmdb;
  int i, has;
  if (!numbers(id, &tt, &tmdb)) return 0;
  pthread_mutex_lock(&lock);
  ready();
  i = find(tt, tmdb);
  has = i >= 0 && isDropped(&shows[i]);
  pthread_mutex_unlock(&lock);
  return has;
}

unsigned dropped_revision(void) {
  unsigned r;
  pthread_mutex_lock(&lock); ready(); r = revision; pthread_mutex_unlock(&lock);
  return r;
}

void dropped_add(const char *id) {
  long tt, tmdb;
  int i;
  Show *s;
  if (!numbers(id, &tt, &tmdb)) return;
  pthread_mutex_lock(&lock);
  ready();
  i = find(tt, tmdb);
  s = i >= 0 ? &shows[i] : enter(tt, tmdb);
  if (s && !(i >= 0 && isDropped(s))) {
    set(s, ST_NEW);
    revision++; tryAt = 0;
    writeFile();
    printf("[dropped] %s\n", id); fflush(stdout);
  }
  pthread_mutex_unlock(&lock);
}

void dropped_back(const char *id) {
  long tt, tmdb;
  int i;
  if (!numbers(id, &tt, &tmdb)) return;
  pthread_mutex_lock(&lock);
  ready();
  i = find(tt, tmdb);
  if (i >= 0 && isDropped(&shows[i])) {
    if (shows[i].state == ST_NEW && !shows[i].tried) leave(i);      // Trakt never heard of it
    else set(&shows[i], ST_BACK);
    revision++; tryAt = 0;
    writeFile();
    printf("[dropped] %s is back\n", id); fflush(stdout);
  }
  pthread_mutex_unlock(&lock);
}

// ---------------------------------------------------------------------------
// Telling Trakt
static int nextToSend(void) {
  const long now = (long)time(NULL);
  for (int i = 0; i < nShows; i++) {
    if (shows[i].state == ST_BACK) return i;
    if (shows[i].state == ST_NEW && (now < shows[i].at || now - shows[i].at >= SETTLE_SEC)) return i;
  }
  return -1;
}

// The HTTP status, 0 when there was no answer.
static int sendOne(const Show *s) {
  const char *cab[4];
  char aut[220], key[140], ids[48], body[120];
  int status = 0, back = s->state == ST_BACK;
  if (!trakt_headers(cab, aut, sizeof aut, key, sizeof key)) return 0;
  if (s->tt) snprintf(ids, sizeof ids, "{\"imdb\":\"tt%07ld\"}", s->tt);
  else snprintf(ids, sizeof ids, "{\"tmdb\":%ld}", s->tmdb);
  snprintf(body, sizeof body, "{\"shows\":[{\"ids\":%s}]}", ids);
  free(net_post_st(back ? "https://api.trakt.tv/users/hidden/dropped/remove" : "https://api.trakt.tv/users/hidden/dropped",
                   20, cab, body, &status));
  printf("[dropped] Trakt: %s %s -> HTTP %d\n", back ? "back" : "drop", ids, status); fflush(stdout);
  return status;
}

static void *sender(void *u) {
  (void)u;
  for (;;) {
    Show s;
    int i, status, whose;
    pthread_mutex_lock(&lock);
    ready();
    i = trakt_active() ? nextToSend() : -1;
    if (i < 0) { live = 0; pthread_mutex_unlock(&lock); return NULL; }
    shows[i].tried = 1;
    s = shows[i]; whose = loaded;
    pthread_mutex_unlock(&lock);
    status = sendOne(&s);
    pthread_mutex_lock(&lock);
    // No answer, the token, somebody in between (403), too many requests, Trakt down: later.
    // Any other answer is a last word; a show Trakt does not know stays dropped here.
    if (!status || status == 401 || status == 403 || status == 408 || status == 429 || status >= 500) {
      static const int AGAIN[] = { 15, 60, 300, 900 };
      tryAt = (long)time(NULL) + AGAIN[failures < 3 ? failures : 3];
      failures++; live = 0;
      pthread_mutex_unlock(&lock);
      return NULL;
    }
    failures = 0; answers++;
    // Changed its mind meanwhile, or another profile by now: that one has its own turn.
    for (i = 0; whose == loaded && i < nShows; i++)
      if (shows[i].serial == s.serial) {
        shows[i].state = s.state == ST_BACK ? ST_BACK_TAKEN : ST_TAKEN;
        shows[i].sent = (long)time(NULL);
        writeFile();
      }
    pthread_mutex_unlock(&lock);
  }
}

void dropped_pump(long nowSec) {
  pthread_t t;
  if (!trakt_active() || trakt_refused()) return;   // refused: the renewal comes first
  if (pthread_mutex_trylock(&lock)) return;
  ready();
  if (!live && nowSec >= tryAt && nextToSend() >= 0) {
    live = 1;
    if (pthread_create(&t, NULL, sender, NULL)) live = 0; else pthread_detach(t);
  }
  pthread_mutex_unlock(&lock);
}

// ---------------------------------------------------------------------------
// What Trakt has
int dropped_read(const char *const *cab) {
  static char there[MAX];
  char *json;
  unsigned before;
  int whose, n = 0, changed = 0, touched = 0, cut = 0;
  const long now = (long)time(NULL);
  pthread_mutex_lock(&lock);
  ready(); whose = loaded; before = answers;
  pthread_mutex_unlock(&lock);
  json = trakt_download_pages("https://api.trakt.tv/users/hidden/dropped?type=show", 100, cab);
  if (json && !trakt_pages_whole()) { free(json); json = NULL; }
  if (!json) return 0;
  pthread_mutex_lock(&lock);
  ready();
  // One of ours arrived while the list was on its way, or the profile changed.
  if (whose != loaded || before != answers) { pthread_mutex_unlock(&lock); free(json); return 0; }
  memset(there, 0, sizeof there);
  for (const char *p = js_root_array(json); p; p = js_next(js_end(p))) {
    const char *f = js_end(p), *o = p, *of, *ids;
    char imdb[24] = "";
    long tt, tmdb;
    int i;
    if (!f) { cut = 1; break; }
    // "type":"show" comes before "show":{...}: the object is the one with a brace.
    while ((o = strstr(o, "\"show\"")) && o < f) { o += 6; o += strspn(o, " :"); if (*o == '{') break; }
    if (!o || o >= f || !(of = js_end(o)) || !(ids = strstr(o, "\"ids\"")) || ids >= of) continue;
    js_text(ids, of, "imdb", imdb, sizeof imdb);
    tt = !strncmp(imdb, "tt", 2) ? atol(imdb + 2) : 0;
    tmdb = (long)js_num(ids, of, "tmdb", 0);
    if (tt <= 0 && tmdb <= 0) continue;
    n++;
    i = find(tt, tmdb);
    if (i < 0) {
      Show *s = enter(tt, tmdb);
      if (!s) { cut = 1; break; }
      set(s, ST_LISTED);
      i = nShows - 1; changed = 1;
    } else {
      Show *s = &shows[i];
      if (!s->tt && tt) { s->tt = tt; touched = 1; }
      if (!s->tmdb && tmdb) { s->tmdb = tmdb; touched = 1; }
      if (s->state == ST_BACK_TAKEN && now - s->sent >= LATE_SEC) { set(s, ST_LISTED); changed = 1; }   // dropped again elsewhere
      else if (s->state == ST_NEW || s->state == ST_TAKEN) { s->state = ST_LISTED; touched = 1; }
    }
    there[i] = 1;
  }
  for (int i = nShows - 1; i >= 0 && !cut; i--) {
    if (there[i] || (shows[i].state != ST_LISTED && shows[i].state != ST_BACK_TAKEN)) continue;
    if (isDropped(&shows[i])) changed = 1;       // taken back, or an episode of it watched somewhere
    leave(i); touched = 1;                       // the last one takes its place: that one was looked at
  }
  if (changed) revision++;
  if (changed || touched) writeFile();
  pthread_mutex_unlock(&lock);
  free(json);
  printf("[dropped] Trakt has %d%s\n", n, changed ? ", which is news" : ""); fflush(stdout);
  return 1;
}

void dropped_reload(void) {
  pthread_mutex_lock(&lock); loaded = -1; pthread_mutex_unlock(&lock);
}

void dropped_forget(void) {
  char name[32];
  pthread_mutex_lock(&lock);
  for (int p = 1; p <= 8; p++) { fileOf(name, sizeof name, p); data_erase(name); }
  nShows = 0; loaded = -1; revision++;
  pthread_mutex_unlock(&lock);
}
