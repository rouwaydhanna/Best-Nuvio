// See starfish.h.
//
// The library is C++ and LG gives no header to apps. The names below are its functions as
// the linker knows them; `self` is a block of memory far larger than any version of the
// object, in which its constructor builds it.
//
// Derived in part from `src/starfish.c` and `src/audio_bypass.c` of Native Jelly
// (https://github.com/sostk/native-jelly, copyright (c) 2026 sostk, based on PlxNative,
// copyright (c) 2026 Gleb Linnik and contributors, GPL-3.0-or-later) and from Kodi's
// MediaPipelineWebOS.cpp (https://github.com/xbmc/xbmc, copyright (C) 2026 Team Kodi,
// GPL-2.0-or-later).
#ifndef _GNU_SOURCE
#define _GNU_SOURCE   // dladdr
#endif
#include "starfish.h"
#include "js.h"
#include "lg_opening.h"
#include <pthread.h>
#include <stdio.h>
#include <string.h>

#if defined(__linux__) && !defined(__EMSCRIPTEN__) && (!defined(NV_MAC_VIDEO) || defined(NV_STARFISH_TEST))
#include <dlfcn.h>
#include <stdlib.h>
#include <unistd.h>

#define SAY(...) do { printf("[starfish] " __VA_ARGS__); putchar('\n'); fflush(stdout); } while (0)

// The numbers of its events that mean something here (Kodi's PF_EVENT_TYPE_*, checked by
// Native Jelly on webOS 4 to 26). From 29 on they are two lower before webOS 5.
enum { EV_FRAME = 0, EV_ERROR = 18, EV_UNLOADED = 23, EV_END = 28, EV_DROPPED = 48 };

typedef void (*Heard)(int, long long, const char *, void *);
static struct {
  void (*ctor)(void *, const char *);
  void (*dtor)(void *);
  int  (*load)(void *, const char *, Heard, void *);
  int  (*loaded)(void *);
  int  (*play)(void *);
  int  (*pause)(void *);
  int  (*unload)(void *);
  int  (*foreground)(void *);
  void (*feed)(void *, void *, const char *);   // returns std::string, so its place comes first
  int  (*seek)(void *, const char *);
  int  (*eos)(void *);
  int  all;
} lib;

#define SELF_SIZE 65536
static void *self;          // the object now in use
static int   taken;         // it took the film: only then does it say when it has let go
static unsigned turn;       // of the film: an event of an older one is dropped

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;   // the notes of the TV's thread
static struct { long long at; int error, unloaded, ended, dropped, told; char hdr[32]; } N;

static void find(void) {
  void *l;
  pthread_mutex_lock(&lg_opening);
  l = dlopen("libplayerAPIs.so.1", RTLD_LAZY | RTLD_GLOBAL);
  if (!l) l = dlopen("libplayerAPIs.so", RTLD_LAZY | RTLD_GLOBAL);
  pthread_mutex_unlock(&lg_opening);
  if (!l) { SAY("%s", dlerror()); return; }
#define F(field, sym) do { *(void **)&lib.field = dlsym(l, sym); if (!lib.field) { SAY("%s is missing", sym); return; } } while (0)
  F(ctor,       "_ZN17StarfishMediaAPIsC1EPKc");
  F(dtor,       "_ZN17StarfishMediaAPIsD1Ev");
  F(load,       "_ZN17StarfishMediaAPIs4LoadEPKcPFvixS1_PvES2_");
  F(loaded,     "_ZN17StarfishMediaAPIs15isLoadCompletedEv");
  F(play,       "_ZN17StarfishMediaAPIs4PlayEv");
  F(pause,      "_ZN17StarfishMediaAPIs5PauseEv");
  F(unload,     "_ZN17StarfishMediaAPIs6UnloadEv");
  F(foreground, "_ZN17StarfishMediaAPIs16notifyForegroundEv");
  F(feed,       "_ZN17StarfishMediaAPIs4FeedB5cxx11EPKc");
  F(seek,       "_ZN17StarfishMediaAPIs4SeekEPKc");
  F(eos,        "_ZN17StarfishMediaAPIs7pushEOSEv");
#undef F
  lib.all = 1;
}
int starfish_has(void) {
  static pthread_once_t once = PTHREAD_ONCE_INIT;
  pthread_once(&once, find);
  return lib.all;
}

// ---- its pipeline ----
//
// LG's library makes it with gst_pipeline_new. This program exports the same name
// (tools/arm.sh), so the call comes by here on its way to GStreamer's.

static void *pipeline;      // ours until starfish_close, so it cannot vanish under the sound
static struct { void *(*make)(const char *), *(*ref)(void *); void (*unref)(void *); } G;
static void findG(void) {
  void *g = dlopen("libgstreamer-1.0.so.0", RTLD_LAZY);
  if (!g) return;
  *(void **)&G.ref = dlsym(g, "gst_object_ref");
  *(void **)&G.unref = dlsym(g, "gst_object_unref");
  *(void **)&G.make = dlsym(g, "gst_pipeline_new");
}
static void keep(void *p) {   // instead of the one before; NULL = none
  void *old;
  if (p) G.ref(p);
  pthread_mutex_lock(&lock); old = pipeline; pipeline = p; pthread_mutex_unlock(&lock);
  if (old) G.unref(old);
}
void *gst_pipeline_new(const char *name);
void *gst_pipeline_new(const char *name) {
  static pthread_once_t once = PTHREAD_ONCE_INIT;
  Dl_info who;
  void *p, *by = __builtin_return_address(0);
  pthread_once(&once, findG);
  if (!G.make) return NULL;
  p = G.make(name);
  // The newest that LG's libpf makes for our film is the one that plays it.
  if (p && self && G.ref && G.unref && dladdr(by, &who) && who.dli_fname && strstr(who.dli_fname, "/libpf")) keep(p);
  return p;
}
void *starfish_pipeline(void) {
  void *p;
  pthread_mutex_lock(&lock); p = pipeline; pthread_mutex_unlock(&lock);
  return p;
}

// ---- what it tells, on a thread of its own ----

static void heard(int type, long long num, const char *text, void *whose) {
  char hdr[32];
  pthread_mutex_lock(&lock);
  if ((unsigned)(size_t)whose != turn) { pthread_mutex_unlock(&lock); return; }
  if (type == EV_FRAME) N.at = num;
  else {
    if (type == EV_ERROR && !N.error) N.error = num ? (int)num : -1;
    if (type == EV_UNLOADED) N.unloaded = 1;
    if (type == EV_END) N.ended = 1;
    if (type == EV_DROPPED) N.dropped += (int)num;
    if (text && js_text(text, text + strlen(text), "hdrType", hdr, sizeof hdr) && hdr[0] && strcmp(hdr, N.hdr)) {
      snprintf(N.hdr, sizeof N.hdr, "%s", hdr);
      N.told = 0;
    }
    // The first ones say how it starts; the rest come five times a second.
    if (N.told < 60 || type == EV_ERROR || type == EV_UNLOADED) { N.told++; SAY("event %d %lld %.500s", type, num, text ? text : ""); }
  }
  pthread_mutex_unlock(&lock);
}

#define NOTE(name, ret, expr) ret name(void) { ret r; pthread_mutex_lock(&lock); r = expr; pthread_mutex_unlock(&lock); return r; }
NOTE(starfish_at, long long, N.at)
NOTE(starfish_error, int, N.error)
NOTE(starfish_dropped, int, N.dropped)
NOTE(starfish_ended, int, N.ended)
void starfish_hdr(char *dst, int size) {
  pthread_mutex_lock(&lock); snprintf(dst, (size_t)size, "%s", N.hdr); pthread_mutex_unlock(&lock);
}

// ---- the calls ----

int starfish_load(const char *payload) {
  int r;
  if (self || !starfish_has()) return 0;
  pthread_mutex_lock(&lock);
  memset(&N, 0, sizeof N); N.at = -1; turn++;
  pthread_mutex_unlock(&lock);
  // NEVER GIVEN BACK, 64 kB a time: a late call of the library's has only this address to
  // know the object by.
  if (posix_memalign(&self, 16, SELF_SIZE)) { self = NULL; return 0; }
  memset(self, 0, SELF_SIZE);
  SAY("load %s", payload);
  lib.ctor(self, NULL);   // no name: it then takes one that a native app may use
  lib.foreground(self);
  taken = r = lib.load(self, payload, heard, (void *)(size_t)turn) & 0xff;
  SAY("load -> %d", r);
  return r;
}
int starfish_loaded(void) { return self && (lib.loaded(self) & 0xff); }
int starfish_play(void)   { int r = self ? lib.play(self) & 0xff : 0;  SAY("play -> %d", r); return r; }
int starfish_pause(void)  { int r = self ? lib.pause(self) & 0xff : 0; SAY("pause -> %d", r); return r; }

int starfish_feed(int kind, const void *data, unsigned size, long long ns) {
  char load[160];
  // Room for a std::string: a pointer to the text, its length, and 16 bytes in which a
  // short text lies. "Ok" and "BufferFull" are short, so nothing has to be freed.
  void *answer[8] = { 0 };
  const char *s;
  if (!self) return -1;
  snprintf(load, sizeof load, "{\"bufferAddr\":\"%p\",\"bufferSize\":%u,\"pts\":%lld,\"esData\":%d}", data, size, ns, kind);
  lib.feed(answer, self, load);
  s = answer[0];
  if (s && strstr(s, "Ok")) return 1;
  if (s && strstr(s, "BufferFull")) return 0;
  SAY("feed -> %.80s", s ? s : "nothing");
  return -1;
}

int starfish_seek(long long ms) {
  char at[32];
  int r;
  if (!self) return 0;
  snprintf(at, sizeof at, "%lld", ms < 0 ? 0 : ms);   // it refuses a time below zero
  r = lib.seek(self, at) & 0xff;
  pthread_mutex_lock(&lock); N.at = -1; N.ended = 0; pthread_mutex_unlock(&lock);
  SAY("seek %s -> %d", at, r);
  return r;
}
int starfish_eos(void) { int r = self ? lib.eos(self) & 0xff : 0; SAY("end of the film -> %d", r); return r; }

void starfish_close(void) {
  int i, gone = 0;
  if (!self) return;
  SAY("unload -> %d", lib.unload(self) & 0xff);
  for (i = 0; taken && i < 300 && !gone; i++) {
    pthread_mutex_lock(&lock); gone = N.unloaded; pthread_mutex_unlock(&lock);
    if (!gone) usleep(10000);
  }
  keep(NULL);
  if (gone) { usleep(50000); lib.dtor(self); }   // its last call back may still be on its way out
  else SAY("no word that it is unloaded; it stays");
  pthread_mutex_lock(&lock); turn++; pthread_mutex_unlock(&lock);
  self = NULL;
  SAY("closed");
}

#else
int   starfish_has(void) { return 0; }
int   starfish_load(const char *payload) { (void)payload; return 0; }
int   starfish_loaded(void) { return 0; }
int   starfish_play(void) { return 0; }
int   starfish_pause(void) { return 0; }
int   starfish_feed(int kind, const void *data, unsigned size, long long ns) { (void)kind; (void)data; (void)size; (void)ns; return -1; }
int   starfish_seek(long long ms) { (void)ms; return 0; }
int   starfish_eos(void) { return 0; }
int   starfish_ended(void) { return 0; }
void  starfish_close(void) {}
long long starfish_at(void) { return -1; }
int   starfish_error(void) { return 0; }
void  starfish_hdr(char *dst, int size) { snprintf(dst, (size_t)size, "%s", ""); }
int   starfish_dropped(void) { return 0; }
void *starfish_pipeline(void) { return NULL; }
#endif
