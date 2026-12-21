#include "director.h"
#include "lang.h"
#include "discovery.h"
#include "net.h"
#include "js.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdint.h>
#include <time.h>
#include <ctype.h>

#define DIR_MAX 16
typedef struct {
  char name_str[96];
  int state;               // 0 empty, 1 in flight, 2 ready, 3 failed
  unsigned attempts;
  uint64_t retryEm;
  long tmdb;
  char photo[200], hero[200], bio[1400], meta[220], known[240];
} Sheet;
static Sheet sheets[DIR_MAX];
static int nSheets;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static uint64_t nowMs(void) {
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
  return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

static uint64_t delayRetry(unsigned attempts) {
  static const uint64_t wait_ms[] = { 1500, 5000, 30000, 300000 };
  unsigned i = attempts ? attempts - 1 : 0;
  if (i >= sizeof wait_ms / sizeof wait_ms[0]) i = sizeof wait_ms / sizeof wait_ms[0] - 1;
  return wait_ms[i];
}

static int sameName(const char *a, const char *b) {
  while (a && *a == ' ') a++;
  while (b && *b == ' ') b++;
  if (!a || !b) return 0;
  while (*a && *b) {
    if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
    a++; b++;
  }
  while (*a == ' ') a++;
  while (*b == ' ') b++;
  return *a == 0 && *b == 0;
}

static int eDirection(const char *department) {
  return department && (!strcasecmp(department, "Directing") ||
          !strcasecmp(department, "Director") ||
          !strcasecmp(department, "Direção") ||
          !strcasecmp(department, "Direccíon"));
}

static void failed(Sheet *f) {
  pthread_mutex_lock(&lock);
  f->state = 3;
  f->retryEm = nowMs() + delayRetry(f->attempts);
  pthread_mutex_unlock(&lock);
}

static Sheet *find(const char *name_str) {
  for (int i = 0; i < nSheets; i++)
    if (!strcasecmp(sheets[i].name_str, name_str)) return &sheets[i];
  return NULL;
}

static void encode(const char *s, char *dst, size_t cap) {
  size_t z = 0;
  for (const unsigned char *c = (const unsigned char *)s; *c && z + 4 < cap; c++) {
    if ((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9'))
      dst[z++] = *c;
    else if (*c == ' ') dst[z++] = '+';
    else { snprintf(dst + z, 4, "%%%02X", *c); z += 3; }
  }
  dst[z] = 0;
}

static void *fetch(void *arg) {
  Sheet *f = arg;
  const char *key2 = desc_key_tmdb();
  char url[700], enc[300], *body_text;
  long id = 0;
  char photo[200] = "", hero[200] = "", known[240] = "", bio[1400] = "", birth[16] = "", place[120] = "";
  if (!key2 || !key2[0]) goto crash;
  encode(f->name_str, enc, sizeof enc);
  snprintf(url, sizeof url, "https://api.themoviedb.org/3/search/person?api_key=%s"
           "&language=%s&query=%s", key2, desc_tmdb_lang(), enc);
  body_text = net_download(url, 15);
  if (!body_text) goto crash;
  { const char *r = js_array(body_text, NULL, "results");
    while (r && !id) {
      const char *fr = js_end(r);
      char cam[128] = "", person[96] = "", department[64] = "";
      js_text(r, fr, "name", person, sizeof person);
      js_text(r, fr, "known_for_department", department, sizeof department);
      // The result has to match the requested name. If TMDB states
      // another department, we reject the namesake instead of stealing the
      // portrait of an actor with the same name. An empty department will
      // still be confirmed by the person's endpoint.
      if (sameName(person, f->name_str) &&
          (!department[0] || eDirection(department))) {
        id = (long)js_num(r, fr, "id", 0.0);
        if (js_text(r, fr, "profile_path", cam, sizeof cam) && cam[0] == '/')
          // w500 and not original, and the previous reason was WRONG.
          //
          // The comment that was here said that "the cache limits the decode to
          // the real drawing size, so it doesn't weigh the whole screen". The
          // cache limits the FINAL TEXTURE (NV_TEX_LARG_MAX 640, or 1920 on the
          // hero); the DECODE always happens at full size, and only then is the
          // image reduced. An `original` portrait from TMDB is around 2000x3000,
          // which makes 24 MB in ABGR8888 in a single allocation.
          //
          // MEASURED ON THE TV: with the heap FIXED at 256 MiB (the device
          // accepts reserving but refuses to grow), after ~90 s of navigation the
          // app aborted asking for 31.5 MiB contiguous — exactly one such image.
          // malloc showed 100 MiB and there were 59.5 MiB free in the heap, i.e.
          // there was space left but not CONTIGUOUS.
          //
          // Asking for smaller solves it at the source: it spends no network,
          // spends no decode and doesn't depend on the heap having a whole large
          // block.
          snprintf(photo, sizeof photo, "https://image.tmdb.org/t/p/w500%s", cam);
          { const char *k = js_array(r, fr, "known_for"); size_t z = 0; int n = 0;
          while (k && n < 4) {
            const char *fk = js_end(k); char t[96] = "";
            if (!js_text(k, fk, "title", t, sizeof t)) js_text(k, fk, "name", t, sizeof t);
            if (!hero[0]) {
              char camHero[128] = "";
              if (js_text(k, fk, "backdrop_path", camHero, sizeof camHero) && camHero[0] == '/')
                // w1280 and not original: the hero's cap is 1920
                // (NV_TEX_HERO_LARG_MAX) and an `original` backdrop from TMDB is
                // 3840x2160, which decodes to 33 MB. w1280 costs 3.7 MB — nine
                // times less — for a difference that couch distance doesn't pay
                // for. See the note above about decode x final texture.
                snprintf(hero, sizeof hero, "https://image.tmdb.org/t/p/w1280%s", camHero);
            }
            if (t[0]) {
              if (z && z + 5 < sizeof known) { memcpy(known + z, " \xc2\xb7 ", 4); z += 4; }
              size_t l = strlen(t); if (z + l + 1 >= sizeof known) break;
              memcpy(known + z, t, l); z += l; known[z] = 0; n++;
            }
            k = js_next(fk);
          } }
      }
      r = js_next(fr);
    }
  }
  free(body_text);
  if (!id) goto crash;
  for (int try = 0; try < 2 && !bio[0]; try++) {
    snprintf(url, sizeof url, "https://api.themoviedb.org/3/person/%ld?api_key=%s&language=%s",
             id, key2, try ? "en-US" : desc_tmdb_lang());
    body_text = net_download(url, 15);
    if (!body_text) continue;
    { char department[64] = "";
      js_text(body_text, NULL, "known_for_department", department, sizeof department);
      if (department[0] && !eDirection(department)) { free(body_text); goto crash; }
    }
    js_text(body_text, NULL, "biography", bio, sizeof bio);
    if (!try) {
      js_text(body_text, NULL, "birthday", birth, sizeof birth);
      js_text(body_text, NULL, "place_of_birth", place, sizeof place);
    }
    free(body_text);
  }
  // Paragraph breaks become a space: the hero fits three lines.
  for (char *p = bio; *p; p++) if (*p == '\n' || *p == '\r') *p = ' ';
  pthread_mutex_lock(&lock);
  f->tmdb = id;
  snprintf(f->photo, sizeof f->photo, "%s", photo);
  snprintf(f->hero, sizeof f->hero, "%s", hero);
  snprintf(f->bio, sizeof f->bio, "%s", bio);
  snprintf(f->known, sizeof f->known, "%s", known);
  { char data[64] = ""; size_t z;
    if (birth[0]) desc_data_long(birth, data, sizeof data);
    snprintf(f->meta, sizeof f->meta, "Director");
    z = strlen(f->meta);
    if (data[0]) z += snprintf(f->meta + z, sizeof f->meta - z, i18n(" · Born %s"), data);
    if (place[0] && z < sizeof f->meta) snprintf(f->meta + z, sizeof f->meta - z, " \xc2\xb7 %s", place);
  }
  f->state = 2;
  f->attempts = 0;
  f->retryEm = 0;
  pthread_mutex_unlock(&lock);
  printf("[director] %s: tmdb=%ld bio=%d known='%s'\n", f->name_str, id, (int)strlen(bio), known);
  fflush(stdout);
  return NULL;
crash:
  // Doesn't publish a partial photo before the identity is confirmed. The next
  // call may try again with backoff, without blocking the draw thread.
  failed(f);
  return NULL;
}

void director_request(const char *name_str) {
  if (!name_str || !name_str[0]) return;
  uint64_t now = nowMs();
  pthread_mutex_lock(&lock);
  Sheet *f = find(name_str);
  if (!f) {
    if (nSheets >= DIR_MAX) { pthread_mutex_unlock(&lock); return; }
    f = &sheets[nSheets++]; memset(f, 0, sizeof *f);
    snprintf(f->name_str, sizeof f->name_str, "%s", name_str);
  }
  if (f->state == 1 || f->state == 2 ||
      (f->state == 3 && now < f->retryEm)) {
    pthread_mutex_unlock(&lock); return;
  }
  f->state = 1;
  f->attempts++;
  pthread_mutex_unlock(&lock);
  pthread_t t; pthread_attr_t at;
  pthread_attr_init(&at); pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
  if (pthread_create(&t, &at, fetch, f) != 0) {
    // Even the local failure to create the thread has to enter the same backoff
    // as network failures; otherwise every frame would try to create another.
    failed(f);
  }
  pthread_attr_destroy(&at);
}

static int sheetReady(const char *name_str) {
  int ready = 0;
  pthread_mutex_lock(&lock);
  { const Sheet *f = name_str ? find(name_str) : NULL;
    ready = f && f->state == 2; }
  pthread_mutex_unlock(&lock);
  return ready;
}
int director_ready(const char *name_str) { return sheetReady(name_str); }
const char *director_photo(const char *name_str) {
  static char photoRet[200];
  pthread_mutex_lock(&lock);
  const Sheet *f = name_str ? find(name_str) : NULL;
  // The image is only published together with the confirmed identity; a
  // partial response can never dress the detail with a namesake's photo.
  if (f && f->photo[0] && f->state == 2)
    snprintf(photoRet, sizeof photoRet, "%s", f->photo);
  else
    photoRet[0] = 0;
  pthread_mutex_unlock(&lock);
  return photoRet;
}
const char *director_hero(const char *name_str) {
  static char heroRet[200];
  pthread_mutex_lock(&lock);
  { const Sheet *f = name_str ? find(name_str) : NULL;
    if (f && f->hero[0] && f->state == 2)
      snprintf(heroRet, sizeof heroRet, "%s", f->hero);
    else
      heroRet[0] = 0;
  }
  pthread_mutex_unlock(&lock);
  return heroRet;
}
const char *director_bio(const char *name_str) {
  static char value[1400]; value[0] = 0;
  pthread_mutex_lock(&lock);
  { const Sheet *f = name_str ? find(name_str) : NULL;
    if (f && f->state == 2) snprintf(value, sizeof value, "%s", f->bio); }
  pthread_mutex_unlock(&lock); return value;
}
const char *director_meta(const char *name_str) {
  static char value[220]; value[0] = 0;
  pthread_mutex_lock(&lock);
  { const Sheet *f = name_str ? find(name_str) : NULL;
    if (f && f->state == 2) snprintf(value, sizeof value, "%s", f->meta); }
  pthread_mutex_unlock(&lock); return value;
}
const char *director_known(const char *name_str) {
  static char value[240]; value[0] = 0;
  pthread_mutex_lock(&lock);
  { const Sheet *f = name_str ? find(name_str) : NULL;
    if (f && f->state == 2) snprintf(value, sizeof value, "%s", f->known); }
  pthread_mutex_unlock(&lock); return value;
}
