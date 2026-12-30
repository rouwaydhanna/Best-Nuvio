// See film_out.h.
//
// How LG's player wants to be loaded, fed and moved follows Kodi's MediaPipelineWebOS.cpp
// (https://github.com/xbmc/xbmc, copyright (C) 2026 Team Kodi, GPL-2.0-or-later) and what
// Native Jelly found out on its TVs (https://github.com/sostk/native-jelly, copyright (c)
// 2026 sostk, based on PlxNative, copyright (c) 2026 Gleb Linnik and contributors,
// GPL-3.0-or-later): how much it holds before it starts, how a jump is done, one nanosecond
// off every picture (LG's Dolby Vision looks its data up by a rounded time, and misses it
// for one picture in six otherwise).
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "film_out.h"
#include <stdio.h>

#if defined(__linux__) && !defined(__EMSCRIPTEN__) && (!defined(NV_MAC_VIDEO) || defined(NV_FILM_TEST))
#include "data.h"
#include "dolby_out.h"
#include "film_mat.h"
#include "film_nal.h"
#include "film_sound.h"
#include "js.h"
#include "app_id.h"
#include "starfish.h"
#include "truehd_out.h"
#include "tv_bus.h"
#include <pthread.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define SAY(...) do { printf("[film] " __VA_ARGS__); putchar('\n'); fflush(stdout); } while (0)

#define MS          1000000ll              // in ns
#ifndef RING
#define RING        (96u << 20)            // of the film, downloaded ahead
#endif
#define LANES_MAX   (48u << 20)            // taken apart and waiting
#define READ_AHEAD  (3000 * MS)            // so much of each lane waits
#define VIDEO_AHEAD (1600 * MS)            // so far ahead LG's player is fed
#define SOUND_AHEAD (3600 * MS)
#define PRIME_VIDEO (700 * MS)             // it holds so much before it starts
#define PRIME_SOUND (300 * MS)
#define PRIME_ALONE (2500 * MS)            // so much picture is enough when no sound comes
#define REFILL      (2000 * MS)            // after it ran dry
#define STILL_MS    4000                   // it should run and does not move: something is wrong
#define REFUSED_MS  1800000                // a soundbar that did not switch to TrueHD is not asked again for so long
#define AGAIN_MS    600                    // a decoder that was not free is asked for again after this
#define SMOOTH_MS   120000                 // running this long without trouble: the next trouble is a first one again
#define TRIES       2                      // so often the app may close on a start before this stays off

static int64_t now_ms(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

// --- between the threads -----------------------------------------------------------------

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;   // everything in this block
static unsigned turn;                    // of the film: a thread whose turn has passed only cleans up
static int      alive;                   // threads that are not done
static struct {
  int     state, go, play, placeDue;
  int64_t seek;                          // where to, -1 = nowhere new
  int     audio;                         // which of the list, -1 = no wish
  int     hands;                         // LG's player is asked for
  int64_t at;                            // where it is, or is going to
  int     audioNow;
} S;

static int mine(unsigned my) {
  int r;
  pthread_mutex_lock(&lock); r = my == turn; pthread_mutex_unlock(&lock);
  return r;
}
#define SHARED(what) do { pthread_mutex_lock(&lock); what; pthread_mutex_unlock(&lock); } while (0)

int    film_state(void)     { int r; SHARED(r = S.state); return r; }
int    film_gone(void)      { int r; SHARED(r = alive == 0); return r; }
void   film_go(void)        { SHARED(S.go = 1); }
void   film_play(void)      { SHARED(S.play = 1); }
void   film_pause(void)     { SHARED(S.play = 0); }
void   film_seek(double s)  { SHARED(S.seek = S.at = s > 0 ? (int64_t)(s * 1e9) : 0); }
void   film_audio(int i)    { SHARED(S.audio = i); }
void   film_hand_over(void) { SHARED(S.hands = 1); }
double film_at(void)        { double r; SHARED(r = (double)S.at / 1e9); return r; }
int    film_audio_now(void) { int r; SHARED(r = S.audio >= 0 ? S.audio : S.audioNow); return r; }
int    film_place_due(void) { int r; SHARED(r = S.placeDue; S.placeDue = 0); return r; }
void   film_stop(void)      { SHARED(turn++; S.state = FILM_OFF); }

// --- the note about a start ----------------------------------------------------------------

static int cut = -1;                     // starts that ended the app, one after the other
static const char NOTE[] = "film-start.txt";
static void noteWrite(int n) {
  char path[600];
  FILE *f;
  if (!data_path(path, sizeof path, NOTE)) return;
  if (!n) { remove(path); return; }
  if ((f = fopen(path, "w"))) { fprintf(f, "%d", n); fclose(f); }
}
static int cutRead(void) {
  char path[600];
  FILE *f;
  if (cut >= 0) return cut;
  cut = 0;
  if (data_path(path, sizeof path, NOTE) && (f = fopen(path, "r"))) {
    if (fscanf(f, "%d", &cut) != 1 || cut < 0) cut = 0;
    fclose(f);
  }
  if (cut) SAY("the app closed %d time(s) in a row while a film was starting here", cut);
  return cut;
}
int  film_cut_short(void) { return cutRead() >= TRIES; }
void film_again(void) { cut = 0; noteWrite(0); }

// Opening LG's library can take a while, and once never ended (lg_opening.h): so a thread
// does it, at the start of the app when the setting is on, and until it is done LG's own
// film player takes the films. The note stands meanwhile, as for a start that ends the app.
static int parts = -1;                   // it is there; -1 = not opened yet. Under `lock`
static void *prepare(void *u) {
  const int64_t since = now_ms();
  (void)u;
  noteWrite(cutRead() + 1);
  const int has = starfish_has();
  noteWrite(cutRead());
  SAY("LG's player %s, %lld ms", has ? "is ready" : "is not on this TV", (long long)(now_ms() - since));
  SHARED(parts = has);
  return NULL;
}
void film_prepare(void) {
  static int begun;
  pthread_t t;
  if (begun || film_cut_short()) return;
  begun = 1;
  if (pthread_create(&t, NULL, prepare, NULL)) begun = 0; else pthread_detach(t);
}
int  film_can(void) {
  int r;
  if (film_cut_short()) return 0;
  SHARED(r = parts);
  if (r < 0) film_prepare();
  return r > 0;
}
static int barTakes = -1;                // what the last film with TrueHD found; -1 = none yet. Under `lock`
int  film_truehd(void) { int r; SHARED(r = barTakes); return r != 0; }

// --- a film ----------------------------------------------------------------------------------

typedef struct Unit { struct Unit *next; int64_t ns; size_t n; uint8_t data[]; } Unit;
typedef struct { Unit *first, *last; size_t bytes; int64_t end; int64_t begin; } Lane;    // `end`: the latest time in it so far

enum { PH_LAND, PH_LOAD, PH_PRIME, PH_RUN, PH_OVER };

typedef struct {
  unsigned my, who;
  char  url[4096], window[64];
  char *headers[17];
  void (*tell)(const char *, unsigned);

  FilmSrc *src; FilmMkv m; FilmNal nal; FilmMat mat; int nalOpen;
  TvBus *bus;
  int   video, dolby;                    // its track; the Dolby Vision profile LG is told, 0 = none
  int   list[FILM_TRACKS], nList;        // the sound tracks that were told
  uint8_t atmos[FILM_TRACKS], bar;       // by track; the soundbar takes TrueHD
  const char *codec[FILM_TRACKS];
  int   audio;                           // of `list`, -1 = silent
  int   way;                             // FS_ of the one that plays

  Lane  v, a;
  int   phase, eof, eosSent, wait4key, matOn;
  int64_t cue, key;                      // the keyframe it starts from, as listed, and as found
  int64_t shift;                         // what LG's player calls a time, less the film's own
  int64_t fedV, fedA;                    // the latest it was given
  int   loaded, running, told, reloads, tried, dry, full;
  int64_t pos, reported, movedAt, landAt, loadAt, loadDue, smoothAt, primeAt, dryAt, toldAt, bufAt, saidAt;
  int   wantPlay, seeking, first;
  char  hdr[32]; int hdrTries;
} Film;

static int64_t refused;                  // when the soundbar did not switch, 0 = never
static Film *telling;                    // for film_audio_track

static void tell(Film *f, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void tell(Film *f, const char *fmt, ...) {
  static char s[24576];                  // one film at a time tells, see work()
  va_list a;
  va_start(a, fmt); vsnprintf(s, sizeof s, fmt, a); va_end(a);
  if (!mine(f->my)) return;
  telling = f;
  f->tell(s, f->who);
  telling = NULL;
}
const FilmTrack *film_audio_track(int i) { return telling && i >= 0 && i < telling->nList ? &telling->m.t[telling->list[i]] : NULL; }

static int lgIndex[FILM_TRACKS], ours[FILM_TRACKS], nLg;    // of the film that told last; under `lock`
int film_audio_lg(int i) { int r; SHARED(r = i >= 0 && i < nLg ? lgIndex[i] : -1); return r; }
int film_audio_ours(int i) { int r; SHARED(r = i >= 0 && i < nLg && ours[i]); return r; }

static char gaveUp[64];                  // why the last one ended here; under `lock`
void film_why(char *dst, size_t size) { SHARED(snprintf(dst, size, "%s", gaveUp)); }

static int stopAsked(void *u) { return !mine(((Film *)u)->my); }

static int finish(Film *f, int state, const char *why) {
  SAY("%s: %s", state == FILM_NOT_OURS ? "for LG's player" : state == FILM_LOST ? "taken away" : "back to LG's player", why);
  pthread_mutex_lock(&lock);
  if (f->my == turn) { S.state = state; snprintf(gaveUp, sizeof gaveUp, "%s", why); }
  pthread_mutex_unlock(&lock);
  return 0;
}

// ---- lanes ----

static void laneClear(Lane *l, int64_t from) {
  for (Unit *u = l->first, *n; u; u = n) { n = u->next; free(u); }
  *l = (Lane){ NULL, NULL, 0, from, -1 };
}
static int lanePut(Lane *l, int64_t ns, const uint8_t *data, size_t n) {
  Unit *u = malloc(sizeof *u + n);
  if (!u) return 0;
  u->next = NULL; u->ns = ns; u->n = n;
  memcpy(u->data, data, n);
  if (l->last) l->last->next = u; else l->first = u;
  l->last = u;
  l->bytes += n;
  if (ns > l->end) l->end = ns;
  if (l->begin < 0) l->begin = ns;
  return 1;
}
static void laneDrop(Lane *l) {
  Unit *u = l->first;
  l->first = u->next;
  if (!l->first) l->last = NULL;
  l->bytes -= u->n;
  free(u);
}

// ---- reading ----

static const FilmTrack *sound(const Film *f) { return f->audio >= 0 ? &f->m.t[f->list[f->audio]] : NULL; }

// An MKV rounds times to its milliseconds. A film of a steady rate knows better.
static int64_t steady(const FilmTrack *t, int64_t ns) {
  if (t->everyNs <= 0) return ns;
  const int64_t on = (ns + t->everyNs / 2) / t->everyNs * t->everyNs;
  return llabs(on - ns) <= MS ? on : ns;
}

static int burst(void *u, const uint8_t *data, int64_t ns) {
  Film *f = u;
  return lanePut(&f->a, ns, data, MAT_BURST);
}

// One piece of the file into its lane. 1 = done, 0 = not here yet, -1 = the end, -2 = broken.
static int take(Film *f) {
  FilmPiece p;
  const int r = fm_next(&f->m, &p);
  if (r != 1) return r;
  if (p.track == f->video) {
    const FilmTrack *t = &f->m.t[f->video];
    const uint8_t *made;
    size_t n;
    if (f->wait4key) {
      if (!p.key) return 1;
      f->wait4key = 0;
      f->key = steady(t, p.ns);
      f->v.end = f->a.end = f->key;
      while (f->a.first && f->a.first->ns < f->key) laneDrop(&f->a);
    }
    p.ns = steady(t, p.ns);
    if (p.ns < f->key) return 1;         // shown before the place it starts from, and made of pictures from before it
    if (!(n = nal_make(&f->nal, p.data, p.n, p.key, &made))) return 1;
    return lanePut(&f->v, p.ns, made, n) ? 1 : -2;
  }
  if (f->audio < 0 || p.track != f->list[f->audio] || p.ns < (f->wait4key ? f->cue : f->key)) return 1;
  if (f->way == FS_TRUEHD) {
    if (!f->matOn) {
      if (!mat_begins(p.data, p.n)) return 1;
      mat_start(&f->mat);
      f->matOn = 1;
    }
    if (!mat_put(&f->mat, p.data, p.n, p.ns, burst, f)) f->matOn = 0;     // on to the next place where it can begin
    return 1;
  }
  return lanePut(&f->a, p.ns, p.data, p.n) ? 1 : -2;
}

// Keeps the lanes filled. 0 = the source is broken.
static int fill(Film *f) {
  for (int i = 0; i < 200 && !f->eof; i++) {
    const int64_t from = f->wait4key ? 0 : f->pos > f->key ? f->pos : f->key;
    if (!f->wait4key && f->v.end - from > READ_AHEAD && (f->audio < 0 || f->a.end - from > READ_AHEAD)) break;
    if (f->v.bytes + f->a.bytes > LANES_MAX) break;
    switch (take(f)) {
      case 0: return 1;
      case -1: f->eof = 1; break;
      case -2: return 0;
    }
  }
  return 1;
}

// ---- opening ----

static int64_t msOf(int64_t ns) { return ns / MS; }

static void clean(const char *s, char *dst, size_t n) {
  size_t k = 0;
  for (; *s && k + 1 < n; s++) if ((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || *s == '-' || (*s >= '0' && *s <= '9')) dst[k++] = *s;
  dst[k] = 0;
}

static void tellTracks(Film *f) {
  char s[20000], lang[16];
  int n = snprintf(s, sizeof s, "{\"sourceInfo\":{\"duration\":%lld,\"audioTrackInfo\":[", (long long)msOf(f->m.durNs)), subs = 0;
  for (int i = 0; i < f->nList && n < (int)sizeof s - 400; i++) {
    const FilmTrack *t = &f->m.t[f->list[i]];
    clean(t->lang, lang, sizeof lang);
    n += snprintf(s + n, sizeof s - (size_t)n, "%s{\"language\":\"%s\",\"codec\":\"%s\",\"channels\":%d,\"immersive\":\"%s\"}", i ? "," : "",
                  lang[0] ? lang : "(null)", f->codec[f->list[i]], t->channels, f->atmos[f->list[i]] ? "ATMOS" : "none");
  }
  n += snprintf(s + n, sizeof s - (size_t)n, "],\"subtitleTrackInfo\":[");
  for (int i = 0; i < f->m.n && n < (int)sizeof s - 200; i++) {
    const FilmTrack *t = &f->m.t[i];
    // Those made of pictures the app adds itself, as with LG's player (video.c, readMkv).
    if (t->kind != FT_SUBTITLE || !strcmp(t->codec, "S_HDMV/PGS") || !strcmp(t->codec, "S_VOBSUB") || !strcmp(t->codec, "S_DVBSUB")) continue;
    clean(t->lang, lang, sizeof lang);
    n += snprintf(s + n, sizeof s - (size_t)n, "%s{\"trackNum\":%d,\"language\":\"%s\"}", subs ? "," : "", subs, lang[0] && strcmp(lang, "und") ? lang : "(null)");
    subs++;
  }
  snprintf(s + n, sizeof s - (size_t)n, "]}}");
  tell(f, "%s", s);
}

static double rate(const FilmTrack *t, int *num, int *den) {
  static const int R[][2] = { { 24000, 1001 }, { 24, 1 }, { 25, 1 }, { 30000, 1001 }, { 30, 1 }, { 48, 1 }, { 50, 1 }, { 60000, 1001 }, { 60, 1 } };
  *num = 24000; *den = 1001;
  if (t->everyNs <= 0) return 24000 / 1001.0;
  const double is = 1e9 / (double)t->everyNs;
  for (size_t i = 0; i < sizeof R / sizeof R[0]; i++)
    if (is > R[i][0] / (double)R[i][1] - .012 && is < R[i][0] / (double)R[i][1] + .012) { *num = R[i][0]; *den = R[i][1]; return is; }
  *num = (int)(is * 1000 + .5); *den = 1000;
  return is;
}

// What the file is, and whether it is one for us. 1 = yes, and everything about it was told.
static int openFilm(Film *f) {
  char why[80];
  uint64_t want = 0, seen = 0;
  int bar = 0, num, den;
  FilmPiece p;
  if (!(f->src = src_open(f->url, (const char *const *)f->headers, RING))) return finish(f, FILM_NOT_OURS, "no room for it");
  if (!fm_open(&f->m, f->src, stopAsked, f, why, sizeof why)) return finish(f, FILM_NOT_OURS, why);
  f->video = -1;
  for (int i = 0; i < f->m.n && i < 64; i++) {
    const FilmTrack *t = &f->m.t[i];
    if (t->kind == FT_VIDEO && f->video < 0) f->video = i;
    if (t->kind == FT_AUDIO) { want |= 1ull << i; bar |= sound_way(t) == FS_TRUEHD; }
  }
  if (f->video < 0) return finish(f, FILM_NOT_OURS, "no picture");
  const FilmTrack *v = &f->m.t[f->video];
  const int hevc = !strcmp(v->codec, "V_MPEGH/ISO/HEVC");
  if ((!hevc && strcmp(v->codec, "V_MPEG4/ISO/AVC")) || v->packed || !nal_open(&f->nal, hevc, v->priv, v->nPriv))
    return finish(f, FILM_NOT_OURS, v->codec);
  f->nalOpen = 1;
  // The first keyframe tells of Dolby Vision, and the first piece of each sound of Atmos.
  want |= 1ull << f->video;
  fm_want(&f->m, want);
  src_keep(f->src, 1);                   // most films start there, see begin()
  fm_seek(&f->m, 0);
  for (int n = 0, r; seen != want && n < 400 && !(n > 100 && seen >> f->video & 1); ) {
    if (!mine(f->my)) return 0;
    if ((r = fm_next(&f->m, &p)) < 0) break;
    if (!r) { src_wait(f->src, 50); if (src_failed(f->src)) break; continue; }
    n++;
    if (seen >> p.track & 1) continue;
    if (p.track == f->video) {
      if (!p.key) continue;
      const NalDolby d = nal_dolby(&f->nal, p.data, p.n);
      const int profile = v->dvProfile ? v->dvProfile : d.profile;
      if (d.data && (profile == 5 || profile == 7 || profile == 8)) { f->dolby = profile == 5 ? 5 : 8; f->nal.toOne = profile == 7; }
      SAY("%s %dx%d, Dolby Vision %d%s%s, light %d", v->codec, v->width, v->height, d.data ? profile : 0, d.second ? " in two layers" : "", f->nal.toOne ? ", made one" : "", v->transfer);
    } else {
      const FilmTrack *t = &f->m.t[p.track];
      if (!strcmp(t->codec, "A_TRUEHD") && !mat_begins(p.data, p.n)) continue;
      f->atmos[p.track] = (uint8_t)sound_atmos(t, p.data, p.n);
      f->codec[p.track] = sound_codec(t, p.data, p.n);
    }
    seen |= 1ull << p.track;
  }
  if (!(seen >> f->video & 1)) return finish(f, FILM_NOT_OURS, src_failed(f->src) ? "the source failed" : "no keyframe at the start");
  f->bar = (uint8_t)(bar && (!refused || now_ms() - refused > REFUSED_MS) && truehd_film_ready());
  if (bar) SHARED(barTakes = f->bar);
  if (!f->dolby && !f->bar) return finish(f, FILM_NOT_OURS, bar ? "TrueHD, but the sound does not go to a soundbar that takes it" : "no Dolby Vision and no TrueHD");
  if (!mine(f->my)) return 0;
  pthread_mutex_lock(&lock);
  for (int i = 0, lg = 0; i < f->m.n && i < 64; i++) {
    const FilmTrack *t = &f->m.t[i];
    if (t->kind != FT_AUDIO) continue;
    const int thd = !strcmp(t->codec, "A_TRUEHD");
    if (!f->codec[i]) f->codec[i] = sound_codec(t, NULL, 0);
    if (!thd || (f->bar && sound_way(t) == FS_TRUEHD)) { lgIndex[f->nList] = thd ? -1 : lg; ours[f->nList] = sound_way(t) != FS_NONE; f->list[f->nList++] = i; }
    if (!thd) lg++;                      // LG's player leaves TrueHD out of its list
  }
  nLg = f->nList;
  pthread_mutex_unlock(&lock);
  f->audio = f->nList ? 0 : -1;
  tell(f, "{\"mediaId\":\"film-%u\"}", f->my);
  tellTracks(f);
  tell(f, "{\"videoInfo\":{\"width\":%d,\"height\":%d,\"frameRate\":%.3f,\"bitRate\":%.0f}}", v->width, v->height, rate(v, &num, &den),
       f->m.durNs > 0 ? (double)src_total(f->src) * 8e9 / (double)f->m.durNs : 0.0);
  tell(f, "{\"duration\":%lld}", (long long)msOf(f->m.durNs));
  pthread_mutex_lock(&lock);
  if (f->my == turn) S.state = FILM_READY;
  pthread_mutex_unlock(&lock);
  return 1;
}

// ---- LG's player ----

static int loadIt(Film *f) {
  char s[3000], codec[16] = "", more[400] = "", with[40] = "", dv[120] = "";
  const FilmTrack *v = &f->m.t[f->video], *a = sound(f);
  int num, den, n;
  rate(v, &num, &den);
  if (a && f->way == FS_LG) {
    if (!sound_load(a, f->atmos[f->list[f->audio]], codec, sizeof codec, more, sizeof more)) return 0;
    snprintf(with, sizeof with, ",\"audio\":\"%s\"", codec);
  }
  if (f->dolby) snprintf(dv, sizeof dv, "\"DolbyHdrInfo\":{\"encryptionType\":\"clear\",\"profileId\":%d,\"trackType\":\"single\"},", f->dolby);
  n = snprintf(s, sizeof s,
    "{\"args\":[{\"mediaTransportType\":\"BUFFERSTREAM\",\"option\":{\"appId\":\"" NV_APP_ID "\",\"windowId\":\"%s\","
    "%s\"seekMode\":\"keep-rate\",\"useDroppedFrameEvent\":true,"
    "\"transmission\":{\"contentsType\":\"LIVE\",\"trickType\":\"client-side\"},"
    "\"adaptiveStreaming\":{\"adaptiveResolution\":true,\"maxWidth\":3840,\"maxHeight\":2160,\"maxFrameRate\":60},"
    "\"externalStreamingInfo\":{\"contents\":{\"codec\":{\"video\":\"%s\"%s},%s%s\"format\":\"RAW\",\"provider\":\"" NV_APP_ID "\","
    "\"esInfo\":{\"pauseAtDecodeTime\":true,\"seperatedPTS\":true,\"ptsToDecode\":0,\"videoWidth\":%d,\"videoHeight\":%d,"
    "\"videoFpsValue\":%d,\"videoFpsScale\":%d}},"
    "\"streamQualityInfo\":true,\"streamQualityInfoNonFlushable\":true,\"streamQualityInfoCorruptedFrame\":true,"
    "\"bufferingCtrInfo\":{\"preBufferByte\":0,\"bufferMinLevel\":0,\"bufferMaxLevel\":0,"
    "\"qBufferLevelVideo\":0,\"srcBufferLevelVideo\":{\"minimum\":0,\"maximum\":8388608},"
    "\"qBufferLevelAudio\":0,\"srcBufferLevelAudio\":{\"minimum\":0,\"maximum\":2097152}}}}}]}",
    f->window, a && f->way == FS_LG ? "" : "\"needAudio\":false,", f->nal.hevc ? "H265" : "H264", with, dv, more, v->width, v->height, num, den);
  if (n < 0 || n >= (int)sizeof s) return 0;
  if (f->first) noteWrite(cutRead() + 1);
  return starfish_load(s);
}

static void runIt(Film *f, int on) {
  if (f->running == on || !f->loaded) return;
  f->running = on;
  if (on) starfish_play(); else starfish_pause();
  f->reported = -1;
  f->movedAt = now_ms();
}

// Where it is now: LG's player says so five times a second, and it runs on in between.
static void look(Film *f) {
  const long long at = starfish_at();
  const int64_t now = now_ms();
  if (at >= 0 && at != f->reported) {
    const int64_t is = at - f->shift;
    if (is < f->key - 1000 * MS || is > f->fedV + 1000 * MS) return;     // from before a jump
    f->movedAt = now;
    if (f->reported < 0 && f->first) { f->first = 0; cut = 0; noteWrite(0); SAY("the first picture is there"); }
    f->reported = at;
    f->pos = is;
    if (f->seeking) { f->seeking = 0; f->reloads = 0; tell(f, "{\"seekDone\":true}"); f->toldAt = 0; }
  } else if (f->running && f->reported >= 0) {
    const int64_t on = now - f->movedAt;
    f->pos = f->reported - f->shift + (on > 250 ? 250 : on) * MS;
  }
  if (now - f->toldAt >= 200 && !f->seeking) {
    f->toldAt = now;
    pthread_mutex_lock(&lock);
    if (f->my == turn && S.seek < 0) S.at = f->pos;
    pthread_mutex_unlock(&lock);
    if (f->phase == PH_RUN) tell(f, "{\"currentTime\":%lld}", (long long)msOf(f->pos));
  }
}

// ---- going to a place ----

// The film from `to` on: in place, or with LG's player loaded anew (another sound needs it).
static void begin(Film *f, int64_t to, int fresh) {
  const FilmTrack *a = sound(f);
  int64_t from = to;
  // A short step forward must not end up behind where it began, when keyframes are far apart.
  if (f->phase == PH_RUN && to > f->pos + 1000 * MS)
    for (int i = 0; i < f->m.nCues; i++) if (f->m.cue[i].ns > f->pos + 200 * MS) { if (f->m.cue[i].ns > to) from = f->m.cue[i].ns; break; }
  runIt(f, 0);
  if (f->way == FS_TRUEHD) { if (fresh) truehd_film_close(); else truehd_film_jump(); }
  if (fresh && f->loaded) { starfish_close(); f->loaded = 0; }
  f->way = a ? sound_way(a) : FS_NONE;
  fm_want(&f->m, 1ull << f->video | (a ? 1ull << f->list[f->audio] : 0));
  f->cue = f->key = f->pos = fm_seek(&f->m, from + MS);    // the index has whole milliseconds
  src_keep(f->src, 0);
  laneClear(&f->v, f->cue); laneClear(&f->a, f->cue);
  f->fedV = f->fedA = f->cue;
  f->wait4key = 1; f->matOn = f->eof = f->eosSent = f->dry = 0;
  f->phase = PH_LAND; f->landAt = now_ms();
  f->reported = -1;
  SAY("to %.1f s, from the keyframe at %.1f s%s", (double)to / 1e9, (double)f->cue / 1e9, fresh ? ", loaded anew" : "");
}

// Hands over what is due. 0 = LG's player refuses it.
static int feed(Film *f) {
  Unit *u;
  int r;
  const int64_t from = f->pos > f->key ? f->pos : f->key;
  f->full = 0;
  while ((u = f->v.first) && u->ns - from <= (f->phase == PH_PRIME ? PRIME_ALONE : VIDEO_AHEAD)) {
    const int64_t at = u->ns + f->shift - 1;
    r = starfish_feed(STARFISH_VIDEO, u->data, (unsigned)u->n, at > 0 ? at : 0);
    if (r < 0) return 0;
    if (!r) { f->full = 1; break; }
    if (u->ns > f->fedV) f->fedV = u->ns;
    laneDrop(&f->v);
  }
  // A track whose sound starts late: LG's clock waits for it, so its beginning goes in at once.
  while ((u = f->a.first) && (u->ns - from <= SOUND_AHEAD || u->ns - f->a.begin < 2000 * MS)) {
    r = f->way == FS_TRUEHD ? truehd_film_feed(u->data, u->ns + f->shift) : starfish_feed(STARFISH_AUDIO, u->data, (unsigned)u->n, u->ns + f->shift);
    if (r < 0) return f->way == FS_TRUEHD;    // truehd_film_step says what it was
    if (!r) break;
    if (u->ns > f->fedA) f->fedA = u->ns;
    laneDrop(&f->a);
  }
  return 1;
}

// The best other sound of the same language that LG's player takes; -1 = there is none.
static int otherSound(const Film *f) {
  const FilmTrack *was = sound(f);
  int best = -1, top = -1;
  for (int i = 0; i < f->nList; i++) {
    const FilmTrack *t = &f->m.t[f->list[i]];
    if (sound_way(t) != FS_LG) continue;
    const int worth = (was && !strcmp(t->lang, was->lang) ? 1000 : 0) + (t->commentary ? 0 : 500) + (f->atmos[f->list[i]] ? 100 : 0) + t->channels * 4 + (strcmp(f->codec[f->list[i]], "dts_hd_ma") ? 0 : 1);
    if (worth > top) { best = i; top = worth; }
  }
  return best;
}

static void useSound(Film *f, int i) {
  f->audio = i;
  SHARED(S.audioNow = i);
}

// ---- what the viewer wants ----

// 0 = the film is over for us.
static int obey(Film *f) {
  int64_t to;
  int audio, hands, play;
  pthread_mutex_lock(&lock);
  to = S.seek; S.seek = -1; audio = S.audio; S.audio = -1; hands = S.hands; play = S.play;
  pthread_mutex_unlock(&lock);
  if (hands) return finish(f, FILM_BROKEN, "asked for");
  if (audio >= 0 && audio < f->nList && audio != f->audio) {
    const int way = sound_way(&f->m.t[f->list[audio]]);
    const int fresh = !(way == FS_TRUEHD && f->way == FS_TRUEHD);
    useSound(f, audio);
    if (way == FS_NONE) return finish(f, FILM_BROKEN, "a sound only LG's player has");
    if (f->phase != PH_LAND || f->loaded) tell(f, "{\"bufferingStart\":true}");
    f->dry = 1;
    if (to < 0) to = f->phase == PH_LAND ? f->cue : f->pos;
    begin(f, to, fresh);
    f->dry = 1;
  } else if (to >= 0) {
    const int dry = f->dry;
    begin(f, to, f->phase == PH_OVER || f->reloads);
    f->dry = dry;
    f->seeking = 1;
  }
  if (play != f->wantPlay) {
    f->wantPlay = play;
    if (f->phase == PH_RUN) {
      if (!f->dry) runIt(f, play);
      tell(f, play ? "{\"playing\":true}" : "{\"paused\":true}");
    }
  }
  return 1;
}

// ---- a step ----

static void askHdr(Film *f) {
  char reply[2048], mode[40] = "";
  starfish_hdr(f->hdr, sizeof f->hdr);
  if (!f->hdr[0]) {
    tv_bus_ask(f->bus, "settingsservice/getSystemSettings", "{\"category\":\"picture\",\"keys\":[\"pictureMode\"]}", reply, sizeof reply, 500);
    js_text(reply, reply + strlen(reply), "pictureMode", mode, sizeof mode);
    if (dolby_is("", mode) == DVT_YES) snprintf(f->hdr, sizeof f->hdr, "DolbyVision");
    else if (!strncasecmp(mode, "hdr", 3)) snprintf(f->hdr, sizeof f->hdr, f->m.t[f->video].transfer == 18 ? "HLG" : "HDR10");
  }
  if (f->hdr[0]) { SAY("the TV shows %s (its picture mode: %s)", f->hdr, mode[0] ? mode : "not asked"); tell(f, "{\"videoInfo\":{\"hdrType\":\"%s\"}}", f->hdr); }
}

// It does not go on. Loaded anew once, then it is LG's player's turn. 0 = the latter.
static int stuck(Film *f, const char *why) {
  if (f->reloads++) return finish(f, FILM_BROKEN, why);
  SAY("%s: loaded anew", why);
  begin(f, f->pos, 1);
  return 1;
}

// LG's player did not load. The TV may still be taking its decoder back from the film or
// the trailer before, so it is asked a second time a moment later. 0 = that was the second.
static int notLoaded(Film *f, const char *why) {
  if (f->tried++) return finish(f, FILM_BROKEN, why);
  SAY("%s: asked again in a moment", why);
  starfish_close(); f->loaded = 0;
  f->phase = PH_LAND; f->loadDue = now_ms() + AGAIN_MS;
  return 1;
}

// 0 = the film is over for us.
static int step(Film *f) {
  const int64_t now = now_ms();
  if (!obey(f)) return 0;
  if (!fill(f)) return finish(f, FILM_BROKEN, "the source failed");
  if (f->loaded && starfish_error() && f->phase != PH_OVER) {
    char why[48];
    snprintf(why, sizeof why, "LG's player says %d", starfish_error());
    if (f->phase == PH_LOAD) return notLoaded(f, why);
    return finish(f, f->first ? FILM_BROKEN : FILM_LOST, why);   // another app may have the TV's decoder now
  }
  if (f->way == FS_TRUEHD && f->loaded) {
    const int s = truehd_film_step();
    if (s == THD_MIXED || s == THD_FAILED) {
      const int other = otherSound(f);
      SAY("the soundbar does not take over the TrueHD");
      refused = now;
      SHARED(barTakes = 0);
      if (other < 0) return finish(f, FILM_BROKEN, "no other sound in it");
      useSound(f, other);
      if (f->phase == PH_RUN && !f->dry) tell(f, "{\"bufferingStart\":true}");
      begin(f, f->pos, 1);
      f->dry = f->told;
      return 1;
    }
  }
  switch (f->phase) {
    case PH_LAND:
      if (f->wait4key) {
        if (f->eof) return finish(f, FILM_BROKEN, "no keyframe there");
        break;
      }
      f->pos = f->fedV = f->fedA = f->key;
      if (f->loaded) {
        if (!starfish_seek(msOf(f->key))) return stuck(f, "LG's player refused a jump");
        f->shift = 0;
        f->phase = PH_PRIME; f->primeAt = now;
        break;
      }
      if (now < f->loadDue) break;
      if (!loadIt(f)) return notLoaded(f, "LG's player refused it");
      f->loaded = 1; f->shift = -f->key;
      f->phase = PH_LOAD; f->loadAt = now;
      break;
    case PH_LOAD:
      if (!starfish_loaded()) {
        if (now - f->loadAt > 10000) return finish(f, FILM_BROKEN, "LG's player never got ready");
        break;
      }
      SAY("loaded after %lld ms", (long long)(now - f->loadAt));
      f->tried = 0;
      if (f->way == FS_TRUEHD) truehd_film_open(starfish_pipeline(), f->atmos[f->list[f->audio]]);
      SHARED(S.placeDue = 1);
      f->phase = PH_PRIME; f->primeAt = now;
      break;
    case PH_PRIME: {
      if (!feed(f)) return finish(f, FILM_BROKEN, "LG's player takes no more");
      const int64_t v = f->fedV - f->key;
      const int all = f->eof && !f->v.first, heard = f->way != FS_LG || f->fedA - f->key >= PRIME_SOUND;
      // A big Blu-ray copy fills its 8 MB before those 0.7 s are in.
      if (!all && !(heard && (v >= PRIME_VIDEO || f->full)) && !(v >= PRIME_ALONE - 100 * MS || (f->full && now - f->primeAt > 2000))) break;
      // The soundbar takes a second to switch to TrueHD: at the start the film waits for it.
      if (f->way == FS_TRUEHD && !f->told && truehd_film_step() < THD_WAITING && now - f->primeAt < 4000) break;
      f->phase = PH_RUN;
      if (!f->told) { f->told = 1; tell(f, "{\"loadCompleted\":true}"); }
      f->movedAt = f->smoothAt = now;
      if (f->wantPlay) { runIt(f, 1); tell(f, "{\"playing\":true}"); }
      else {                             // it shows the picture there and waits
        if (f->seeking) { f->seeking = 0; tell(f, "{\"seekDone\":true}"); }
        tell(f, "{\"currentTime\":%lld}", (long long)msOf(f->pos));
      }
      if (f->dry) { f->dry = 0; tell(f, "{\"bufferingEnd\":true}"); }
      if (f->audio >= 0) {
        const int t = f->list[f->audio];
        tell(f, "{\"audioInfo\":{\"track\":%d,\"codec-name\":\"%s\",\"immersive\":\"%s\"}}", f->audio, f->codec[t], f->atmos[t] ? "ATMOS" : "none");
      }
      SHARED(if (f->my == turn) S.state = FILM_ON);
      break; }
    case PH_RUN:
      look(f);
      if (!feed(f)) return finish(f, FILM_BROKEN, "LG's player takes no more");
      if (f->eof && !f->v.first && !f->a.first && !f->eosSent) { f->eosSent = 1; starfish_eos(); }
      if (f->eosSent && (starfish_ended() || (f->pos > f->fedV - 1500 * MS && now - f->movedAt > 1500))) {
        SAY("the end"); tell(f, "{\"endOfStream\":true}"); f->running = 0; f->phase = PH_OVER;
        break;
      }
      if (f->running && !f->eof && !f->v.first && f->fedV - f->pos < 250 * MS) {
        SAY("ran dry at %.1f s", (double)f->pos / 1e9);
        f->dry = 1; f->dryAt = now;
        runIt(f, 0);
        tell(f, "{\"bufferingStart\":true}");
      } else if (f->dry && (f->eof || f->v.end - f->pos >= REFILL || (now - f->dryAt > 10000 && f->v.end - f->pos > 500 * MS))) {
        f->dry = 0;
        if (f->wantPlay) runIt(f, 1);
        tell(f, "{\"bufferingEnd\":true}");
      }
      if (!f->running) f->smoothAt = now;
      else if (now - f->smoothAt > SMOOTH_MS) f->reloads = 0;      // what went wrong is long ago
      if (f->running && now - f->movedAt > STILL_MS) return stuck(f, "it does not move");
      if (!f->hdr[0] && f->reported >= 0 && f->hdrTries < 5 && now - f->saidAt > 1500) { f->hdrTries++; f->saidAt = now; askHdr(f); }
      break;
  }
  if (f->told && now - f->bufAt >= 1000) {   // how far it has the film: what is taken apart, and the bytes behind that
    const double perNs = f->m.durNs > 0 ? (double)src_total(f->src) / (double)f->m.durNs : 0;
    double end = (double)f->v.end + (perNs > 0 ? (double)src_ahead(f->src, f->m.at) / perNs : 0);
    if (f->m.durNs > 0 && end > (double)f->m.durNs) end = (double)f->m.durNs;
    f->bufAt = now;
    tell(f, "{\"bufferRange\":{\"endTime\":%.1f}}", end / 1e9);
  }
  return 1;
}

static void *work(void *arg) {
  static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER;   // the film before may still be leaving
  Film *f = arg;
  pthread_mutex_lock(&one);
  if (mine(f->my)) {
    f->bus = tv_bus_open("roroflix-film");
    f->first = 1;
    if (openFilm(f)) {
      int64_t to = 0;
      const int64_t since = now_ms();
      while (mine(f->my)) {
        int go;
        SHARED(go = S.go);
        if (go || now_ms() - since > 3000) break;
        usleep(5000);
      }
      pthread_mutex_lock(&lock);
      if (S.seek >= 0) to = S.seek;
      S.seek = -1;
      if (S.audio >= 0 && S.audio < f->nList) f->audio = S.audio;
      S.audio = -1; S.audioNow = f->audio;
      pthread_mutex_unlock(&lock);
      const int way = f->audio >= 0 ? sound_way(sound(f)) : FS_NONE;
      if (!mine(f->my)) {}
      else if (f->audio >= 0 && way == FS_NONE) finish(f, FILM_BROKEN, "a sound only LG's player has");
      else if (!f->dolby && way != FS_TRUEHD) finish(f, FILM_BROKEN, "no Dolby Vision, and the sound is not TrueHD");
      else {
        SHARED(if (S.seek < 0) S.at = to);
        begin(f, to, 0);
        f->seeking = to > 0;
        while (mine(f->my) && step(f)) {
          // Often enough for the sound to follow the picture, and at once when something came.
          if (f->phase == PH_LAND || f->dry) src_wait(f->src, 10); else usleep(10000);
        }
      }
    }
    truehd_film_close();
    starfish_close();
    if (f->first) noteWrite(cutRead());
  }
  if (f->nalOpen) { SAY("over: Dolby Vision data on %u pictures, %u it could not rewrite", f->nal.data, f->nal.refused); nal_close(&f->nal); }
  laneClear(&f->v, 0); laneClear(&f->a, 0);
  fm_close(&f->m);
  if (f->src) src_close(f->src);
  tv_bus_close(f->bus);
  for (int i = 0; f->headers[i]; i++) free(f->headers[i]);
  free(f);
  pthread_mutex_unlock(&one);
  SHARED(alive--);
  return NULL;
}

void film_start(const FilmOrder *o) {
  Film *f = calloc(1, sizeof *f);
  pthread_t t;
  int ok = f != NULL;
  if (f) {
    snprintf(f->url, sizeof f->url, "%s", o->url);
    snprintf(f->window, sizeof f->window, "%s", o->window);
    for (int i = 0; o->headers && o->headers[i] && i < 16; i++) f->headers[i] = strdup(o->headers[i]);
    f->tell = o->tell; f->who = o->who;
    f->audio = -1;
  }
  pthread_mutex_lock(&lock);
  memset(&S, 0, sizeof S);
  S.seek = -1; S.audio = -1; S.audioNow = -1; S.state = FILM_OPENING;
  turn++;
  if (f) f->my = turn;
  if (f && (ok = !pthread_create(&t, NULL, work, f))) { alive++; pthread_detach(t); }
  if (!ok) S.state = FILM_NOT_OURS;
  pthread_mutex_unlock(&lock);
  if (!ok && f) { for (int i = 0; f->headers[i]; i++) free(f->headers[i]); free(f); }
}

#else
void   film_prepare(void) {}
int    film_can(void) { return 0; }
int    film_truehd(void) { return 0; }
void   film_start(const FilmOrder *o) { (void)o; }
void   film_stop(void) {}
int    film_gone(void) { return 1; }
int    film_state(void) { return FILM_OFF; }
void   film_go(void) {}
void   film_play(void) {}
void   film_pause(void) {}
void   film_seek(double s) { (void)s; }
void   film_audio(int i) { (void)i; }
void   film_hand_over(void) {}
double film_at(void) { return 0; }
int    film_audio_now(void) { return -1; }
const FilmTrack *film_audio_track(int i) { (void)i; return NULL; }
int    film_audio_lg(int i) { return i; }
int    film_audio_ours(int i) { (void)i; return 1; }
int    film_place_due(void) { return 0; }
void   film_why(char *dst, size_t size) { if (size) dst[0] = 0; }
int    film_cut_short(void) { return 0; }
void   film_again(void) {}
#endif
