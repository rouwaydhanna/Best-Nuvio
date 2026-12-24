#include "person.h"
#include "discovery.h"
#include "known_from.h"
#include "net.h"
#include "js.h"
#include <pthread.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include <stdlib.h>

#define TMDB "https://api.themoviedb.org/3"

static PersonCredit cred[PES_MAX];
static int nCred;

static char name_str[80], photo[200], bio[1400], area[24];
static long idRequest, idEmProgress;
static char nameSeed[80], photoSeed[200];
static int  ready, failed, threadLive;
static pthread_t thread;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

// known_for_department comes in English from TMDB even with language=pt-BR.
static const char *translatesArea(const char *s) {
  if (!strcmp(s, "Acting"))    return "Atua\xc3\xa7\xc3\xa3" "o";
  if (!strcmp(s, "Directing")) return "Dire\xc3\xa7\xc3\xa3" "o";
  if (!strcmp(s, "Writing"))   return "Roteiro";
  if (!strcmp(s, "Production"))return "Produ\xc3\xa7\xc3\xa3" "o";
  if (!strcmp(s, "Sound"))     return "Som";
  if (!strcmp(s, "Camera"))    return "Fotografia";
  return s;
}

int person_role_eh_si_same(const char *role) {
  static const char *const T[] = { "Self", "Himself", "Herself", "Themselves", "Host",
                                   "Narrator (voice)", "Guest", NULL };
  int i;
  if (!role || !*role) return 0;
  for (i = 0; T[i]; i++) {
    size_t n = strlen(T[i]);
    if (!strncasecmp(role, T[i], n) && (!role[n] || role[n] == ' ' || role[n] == '-' ||
                                          role[n] == '(' || role[n] == ','))
      return 1;
  }
  return 0;
}

#define PES_READ 400   // credits read before sorting: TMDB lists them by date

int person_credits_read(const char *json, PersonCredit *out, int max) {
  // `combined_credits.cast` — the array comes after the key, and js_array finds the
  // first "cast" in the document. The root object has no other "cast", so
  // it's this one.
  int k = 0;
  for (const char *p = js_array(json, NULL, "cast"), *end_pos; p && k < max; p = js_next(end_pos)) {
    PersonCredit *c = &out[k];
    char data[16] = "", path_str[128] = "";
    if (!(end_pos = js_end(p))) break;
    memset(c, 0, sizeof *c);
    // Filme tem "title"/"release_date"; serie tem "name"/"first_air_date".
    if (!js_text(p, end_pos, "title", c->t, sizeof c->t)) js_text(p, end_pos, "name", c->t, sizeof c->t);
    js_text(p, end_pos, "character", c->p, sizeof c->p);
    if (!js_text(p, end_pos, "release_date", data, sizeof data))
      js_text(p, end_pos, "first_air_date", data, sizeof data);
    if (strlen(data) >= 4) { memcpy(c->y, data, 4); c->y[4] = 0; }
    if (js_text(p, end_pos, "poster_path", path_str, sizeof path_str) && path_str[0] == '/')
      snprintf(c->po, sizeof c->po, "https://image.tmdb.org/t/p/w342%s", path_str);
    js_text(p, end_pos, "imdb_id", c->im, sizeof c->im);
    // The combined_credits credit does NOT have an imdb_id: that field only exists on the
    // title's detailed endpoint. The TMDB id and the type are what Cinemeta's id is found by.
    c->tmdb = (long)js_num(p, end_pos, "id", 0.0);
    js_text(p, end_pos, "media_type", c->kind, sizeof c->kind);
    js_text(p, end_pos, "credit_id", c->id, sizeof c->id);
    c->pop = js_num(p, end_pos, "popularity", 0.0);
    c->votes = (int)js_num(p, end_pos, "vote_count", 0.0);
    c->episodes = (int)js_num(p, end_pos, "episode_count", 0.0);
    c->order = (int)js_num(p, end_pos, "order", -1.0);
    // Talk shows, news, award shows and "Herself" cameos are not the work
    // the person is known for, and they flood the top by popularity.
    { char gen[64] = "";
      const char *g = strstr(p, "\"genre_ids\"");
      int speech = 0;
      if (g && g < end_pos) {
        const char *ab = strchr(g, '['), *fe = ab ? strchr(ab, ']') : NULL;
        if (ab && fe && fe < end_pos) {
          size_t L = (size_t)(fe - ab) < sizeof gen - 1 ? (size_t)(fe - ab) : sizeof gen - 1;
          memcpy(gen, ab, L); gen[L] = 0;
          speech = strstr(gen, "10767") || strstr(gen, "10763");
        }
      }
      if (c->t[0] && !speech && !person_role_eh_si_same(c->p)) k++; }
  }
  return k;
}

// Reads the profile and the filmography out of TMDB's /person reply and, when
// `id` is still the one asked for, publishes them. Shared by the network
// thread and person_set_json (tests, preview).
static int publish(long id, const char *body_text) {
  char n[80] = "", f[160] = "", b[1400] = "", a[24] = "";
  PersonCredit *ach = malloc(sizeof *ach * PES_READ);
  int k = 0;
  if (!ach) return -1;

  js_text(body_text, NULL, "name", n, sizeof n);
  js_text(body_text, NULL, "biography", b, sizeof b);
  js_text(body_text, NULL, "known_for_department", a, sizeof a);
  { char path_str[128] = "";
    if (js_text(body_text, NULL, "profile_path", path_str, sizeof path_str) &&
        path_str[0] == '/')
      snprintf(f, sizeof f, "https://image.tmdb.org/t/p/w342%s", path_str); }

  // EVERY credit is read before sorting: TMDB lists them by date, so stopping at
  // PES_BEST kept the oldest 24, not the best known. Same title twice (two characters
  // in one series): keep the first.
  { int all = person_credits_read(body_text, ach, PES_READ);
    for (int i = 0; i < all; i++) {
      int twice = 0;
      for (int d = 0; d < k && !twice; d++) twice = ach[d].tmdb == ach[i].tmdb && !strcmp(ach[d].kind, ach[i].kind);
      if (!twice) { if (k != i) ach[k] = ach[i]; k++; }
    } }

  // KNOWN FOR first: by vote count (how many people rated it, which tracks
  // how well known the work is and does not swing week to week the way
  // popularity does), popularity breaking ties. Talk shows and cameos as
  // themselves were dropped above.
  { int i, j;
    for (i = 1; i < k; i++) {
      PersonCredit tmp = ach[i];
      for (j = i; j > 0 && (ach[j-1].votes < tmp.votes ||
                            (ach[j-1].votes == tmp.votes && ach[j-1].pop < tmp.pop)); j--)
        ach[j] = ach[j-1];
      ach[j] = tmp;
    } }
  // Past the best known ones only what has been watched here stays.
  { int m = k < PES_BEST ? k : PES_BEST;
    for (int i = m; i < k && m < PES_MAX; i++) if (known_seen(ach[i].kind, ach[i].tmdb, NULL)) ach[m++] = ach[i];
    k = m; }

  pthread_mutex_lock(&lock);
  if (id == idRequest) {
    snprintf(name_str, sizeof name_str, "%s", n[0] ? n : nameSeed);
    snprintf(photo, sizeof photo, "%s", f[0] ? f : photoSeed);
    snprintf(bio,  sizeof bio,  "%s", b);
    snprintf(area, sizeof area, "%s", a[0] ? translatesArea(a) : "");
    memcpy(cred, ach, sizeof *ach * (size_t)k);
    nCred = k;
    ready = 1; failed = 0;
  }
  pthread_mutex_unlock(&lock);
  free(ach);
  printf("[person] %ld %s -> %d credits\n", id, n, k); fflush(stdout);
  return k;
}

static void *fetch(void *arg) {
  // The built-in key, like cast photos and the art fallback: the filmography
  // was empty for every account with the TMDB integration off (Roro,
  // 2026-12-08), which is how accounts from the web app start.
  const char *key2 = desc_key_tmdb_fallback();
  (void)arg;
  for (;;) {
    char url[400], *body_text;
    long id;
    pthread_mutex_lock(&lock);
    // A person asked for while this thread was busy is fetched next, instead
    // of being dropped (opening a second face quickly used to stay empty).
    id = idEmProgress = idRequest;
    pthread_mutex_unlock(&lock);
    if (!key2 || !key2[0]) body_text = NULL;
    else {
      // The SAME request as the web (castDetailScreen.js:204): the profile and the
      // combined credits in a single call.
      snprintf(url, sizeof url,
               "%s/person/%ld?api_key=%s&language=%s"
               "&append_to_response=combined_credits", TMDB, id, key2, desc_tmdb_lang());
      body_text = net_download(url, 20);
    }
    if (body_text) { publish(id, body_text); free(body_text); }
    pthread_mutex_lock(&lock);
    if (!body_text && id == idRequest) {
      // Failed: say so, and forget the id so opening the face again retries.
      failed = 1; idRequest = 0;
    }
    if (idRequest > 0 && idRequest != id) { pthread_mutex_unlock(&lock); continue; }
    threadLive = 0;
    pthread_mutex_unlock(&lock);
    return NULL;
  }
}

void person_request(long tmdbId, const char *nameKnown, const char *photoKnown) {
  if (tmdbId <= 0) return;
  pthread_mutex_lock(&lock);
  if (idRequest == tmdbId) { pthread_mutex_unlock(&lock); return; }
  idRequest = tmdbId;
  nCred = 0; ready = 0; failed = 0; bio[0] = 0; area[0] = 0;
  // The name and photo the cast already had go in right away, so the screen opens
  // with content instead of empty while the network responds.
  snprintf(nameSeed, sizeof nameSeed, "%s", nameKnown ? nameKnown : "");
  snprintf(photoSeed, sizeof photoSeed, "%s", photoKnown ? photoKnown : "");
  snprintf(name_str, sizeof name_str, "%s", nameSeed);
  snprintf(photo, sizeof photo, "%s", photoSeed);
  // A thread already running picks the new id up when it finishes.
  if (threadLive) { pthread_mutex_unlock(&lock); return; }
  threadLive = 1;
  pthread_mutex_unlock(&lock);
  if (pthread_create(&thread, NULL, fetch, NULL) != 0) {
    pthread_mutex_lock(&lock); threadLive = 0; failed = 1; idRequest = 0; pthread_mutex_unlock(&lock);
  } else pthread_detach(thread);
}

int person_set_json(long tmdbId, const char *nameKnown, const char *json) {
  pthread_mutex_lock(&lock);
  idRequest = tmdbId; nCred = 0; ready = 0; failed = 0;
  snprintf(nameSeed, sizeof nameSeed, "%s", nameKnown ? nameKnown : "");
  photoSeed[0] = 0;
  snprintf(name_str, sizeof name_str, "%s", nameSeed);
  photo[0] = 0;
  pthread_mutex_unlock(&lock);
  return json ? publish(tmdbId, json) : -1;
}

int  person_state(void)     { return ready ? 1 : failed ? -1 : 0; }

int  person_ready(void)     { return ready; }
const char *person_name(void){ return name_str; }
const char *person_photo(void){ return photo; }
const char *person_bio(void) { return bio; }
const char *person_area(void){ return area; }

int person_n_credits(void)  { return nCred; }
const char *person_credit_title(int i) {
  return (i >= 0 && i < nCred) ? cred[i].t : "";
}
const char *person_credit_role(int i) {
  return (i >= 0 && i < nCred) ? cred[i].p : "";
}
const char *person_credit_year(int i) {
  return (i >= 0 && i < nCred) ? cred[i].y : "";
}
const char *person_credit_poster(int i) {
  return (i >= 0 && i < nCred) ? cred[i].po : "";
}
const char *person_credit_imdb(int i) {
  return (i >= 0 && i < nCred) ? cred[i].im : "";
}
long person_credit_tmdb(int i) {
  return (i >= 0 && i < nCred) ? cred[i].tmdb : 0;
}
const char *person_credit_kind(int i) {
  return (i >= 0 && i < nCred) ? cred[i].kind : "";
}
