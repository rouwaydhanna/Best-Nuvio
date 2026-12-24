#include "people.h"
#include "person.h"
#include "known_from.h"
#include "discovery.h"
#include "net.h"
#include "js.h"
#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PE_TMDB  "https://api.themoviedb.org/3"
#define PE_KEPT  12                      // answers kept: erasing a letter asks nothing again
#define PE_ALL   400                     // titles read of one person

// --- Reading -----------------------------------------------------------------
static const char *jobOf(const char *department) {
  static const char *const T[][2] = {
    { "Acting", "Actor" }, { "Directing", "Director" }, { "Writing", "Writer" }, { "Creator", "Creator" },
    { "Production", "Producer" }, { "Sound", "Composer" }, { "Camera", "Camera" }, { NULL, NULL } };
  for (int i = 0; T[i][0]; i++) if (!strcmp(department, T[i][0])) return T[i][1];
  return "";
}

int people_read(const char *json, PersonHit *out, int max) {
  int n = 0;
  for (const char *p = json ? js_array(json, NULL, "results") : NULL, *f; p && n < max; p = js_next(f)) {
    PersonHit *h = &out[n];
    char v[160] = "";
    const char *k, *known;
    if (!(f = js_end(p))) break;
    memset(h, 0, sizeof *h);
    // "known_for" is a list of titles with an "id" and a "name" of their own, and nothing
    // says it comes after the person's.
    js_text_root_em(p, f, "name", h->name, sizeof h->name);
    js_text_root_em(p, f, "known_for_department", v, sizeof v);
    snprintf(h->job, sizeof h->job, "%s", jobOf(v));
    if (js_text_root_em(p, f, "profile_path", v, sizeof v) && v[0] == '/')
      snprintf(h->photo, sizeof h->photo, "https://image.tmdb.org/t/p/w185%s", v);
    known = js_array(p, f, "known_for");
    for (k = known; k; ) {
      const char *fk = js_end(k);
      int votes;
      if (!fk) break;
      votes = (int)js_num(k, fk, "vote_count", 0.0);
      if (!h->known[0] || votes > h->votes) {
        char t[128] = "";
        if (js_text(k, fk, "title", t, sizeof t) || js_text(k, fk, "name", t, sizeof t)) {
          snprintf(h->known, sizeof h->known, "%s", t);
          h->votes = votes;
        }
      }
      k = js_next(fk);
    }
    // The person's own number, wherever it stands: before the list or after it.
    { const char *end_list = known ? strstr(p, "\"known_for\"") : NULL, *a = p, *b = end_list ? end_list : f;
      h->tmdb = (long)js_num(a, b, "id", 0.0);
      if (h->tmdb <= 0 && known) {
        for (k = known, a = f; k; k = js_next(a)) if (!(a = js_end(k))) break;
        if (a) h->tmdb = (long)js_num(a, f, "id", 0.0);
      } }
    if (h->tmdb > 0 && h->name[0] && h->known[0]) n++;
  }
  return n;
}

static size_t squeeze(const char *s, char *dst, size_t size) {   // letters and digits only
  size_t n = 0;
  for (; *s && n + 1 < size; s++) if (isalnum((unsigned char)*s)) dst[n++] = *s;
  dst[n] = 0;
  return n;
}
int people_rank(const char *name, const char *term) {
  char n[160], t[160];
  size_t lt = squeeze(term, t, sizeof t);
  if (!lt) return 3;
  squeeze(name, n, sizeof n);
  if (!strcmp(n, t)) return 0;
  if (!strncmp(n, t, lt)) return 1;
  for (const char *p = name; *p; p++)
    if (p > name && !isalnum((unsigned char)p[-1]) && isalnum((unsigned char)*p)) {
      squeeze(p, n, sizeof n);
      if (!strncmp(n, t, lt)) return 2;
    }
  return 3;
}

typedef struct { ShowcaseItem v; int votes; double pop; } Credit;
static int better(const void *a, const void *b) {
  const Credit *x = a, *y = b;
  if (x->votes != y->votes) return x->votes < y->votes ? 1 : -1;
  return x->pop < y->pop ? 1 : x->pop > y->pop ? -1 : 0;
}
// Behind the camera only what makes it theirs counts: a producer's name is on a hundred things.
static int theirs(const char *job) {
  static const char *const T[] = { "Director", "Co-Director", "Creator", "Writer", "Screenplay",
                                   "Original Music Composer", NULL };
  for (int i = 0; T[i]; i++) if (!strcmp(job, T[i])) return 1;
  return 0;
}
int people_credits(const char *json, ShowcaseItem **out) {
  Credit *c = json ? calloc(PE_ALL, sizeof *c) : NULL;
  int n = 0;
  *out = NULL;
  if (!c) return 0;
  for (int crew = 0; crew < 2; crew++)
    for (const char *p = js_array(json, NULL, crew ? "crew" : "cast"), *f; p && n < PE_ALL; p = js_next(f)) {
      Credit *q = &c[n];
      char role[80] = "";
      int i;
      const char *g;
      if (!(f = js_end(p))) break;
      js_text(p, f, crew ? "job" : "character", role, sizeof role);
      if (crew ? !theirs(role) : person_role_eh_si_same(role)) continue;
      if (!showcase_tmdb_item(p, f, "movie", &q->v)) continue;
      // Talk shows and the news are not what somebody plays in.
      if ((g = strstr(p, "\"genre_ids\"")) != NULL && g < f && (g = strchr(g, '[')) != NULL && g < f) {
        char ids[64];
        const char *e = strchr(g, ']');
        size_t len = e && e < f ? (size_t)(e - g) : 0;
        if (len >= sizeof ids) len = sizeof ids - 1;
        memcpy(ids, g, len); ids[len] = 0;
        if (strstr(ids, "10767") || strstr(ids, "10763")) continue;
      }
      q->votes = (int)js_num(p, f, "vote_count", 0.0);
      q->pop = js_num(p, f, "popularity", 0.0);
      for (i = 0; i < n; i++) if (c[i].v.tmdb == q->v.tmdb && !strcmp(c[i].v.kind, q->v.kind)) break;
      if (i == n) n++;
    }
  qsort(c, (size_t)n, sizeof *c, better);
  if (n && (*out = malloc((size_t)n * sizeof **out)) != NULL)
    for (int i = 0; i < n; i++) (*out)[i] = c[i].v;
  else n = 0;
  free(c);
  return n;
}

// --- People by name ------------------------------------------------------------
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  signal_ = PTHREAD_COND_INITIALIZER;
static struct { char term[128]; int n; PersonHit v[PEOPLE_HITS]; } kept[PE_KEPT];
static int      nextKept, live;
static char     want[128];               // the last thing asked
static int      shown = -1;              // its answer in `kept`, -1 = not there yet
static int      lost;                    // the network failed for `want`
static unsigned gen;

static int keptAt(const char *term) {
  for (int i = 0; i < PE_KEPT; i++) if (kept[i].term[0] && !strcmp(kept[i].term, term)) return i;
  return -1;
}
static void encode(const char *s, char *dst, size_t size) {
  size_t n = 0;
  for (const unsigned char *c = (const unsigned char *)s; *c && n + 4 < size; c++) {
    if (isalnum(*c)) dst[n++] = (char)*c;
    else { snprintf(dst + n, 4, "%%%02X", *c); n += 3; }
  }
  dst[n] = 0;
}
static void *worker(void *u) {
  static PersonHit v[PEOPLE_HITS];
  (void)u;
  pthread_mutex_lock(&lock);
  for (;;) {
    char term[128], enc[400], url[700], *body_text;
    int n, i;
    if (!want[0] || shown >= 0 || lost) { pthread_cond_wait(&signal_, &lock); continue; }
    snprintf(term, sizeof term, "%s", want);
    pthread_mutex_unlock(&lock);
    encode(term, enc, sizeof enc);
    snprintf(url, sizeof url, PE_TMDB "/search/person?api_key=%s&language=%s&include_adult=false&query=%s",
             desc_key_tmdb_fallback(), desc_tmdb_lang(), enc);
    body_text = net_download(url, 8);
    n = people_read(body_text, v, PEOPLE_HITS);
    pthread_mutex_lock(&lock);
    if (body_text) {
      i = nextKept; nextKept = (nextKept + 1) % PE_KEPT;
      if (i == shown) { i = nextKept; nextKept = (nextKept + 1) % PE_KEPT; }
      snprintf(kept[i].term, sizeof kept[i].term, "%s", term);
      memcpy(kept[i].v, v, (size_t)n * sizeof *v);
      kept[i].n = n;
      if (!strcmp(want, term)) { shown = i; gen++; }
    } else if (!strcmp(want, term)) { lost = 1; gen++; }
    free(body_text);
  }
  return NULL;
}

void people_ask(const char *term) {
  pthread_mutex_lock(&lock);
  if (strcmp(want, term)) {
    snprintf(want, sizeof want, "%s", term);
    lost = !desc_key_tmdb_fallback() || !desc_key_tmdb_fallback()[0];
    shown = want[0] ? keptAt(want) : -1;
    gen++;
    if (want[0] && shown < 0 && !lost) {
      if (!live) {
        pthread_t t;
        if (pthread_create(&t, NULL, worker, NULL) == 0) { pthread_detach(t); live = 1; }
        else lost = 1;
      }
      pthread_cond_signal(&signal_);
    }
  }
  pthread_mutex_unlock(&lock);
}
int people_waiting(void) {
  int r;
  pthread_mutex_lock(&lock);
  r = want[0] && shown < 0 && !lost;
  pthread_mutex_unlock(&lock);
  return r;
}
unsigned people_gen(void) {
  unsigned r;
  pthread_mutex_lock(&lock);
  r = gen;
  pthread_mutex_unlock(&lock);
  return r;
}
int people_found(PersonHit *out, int max) {
  int n = 0;
  pthread_mutex_lock(&lock);
  if (shown >= 0) {
    n = kept[shown].n < max ? kept[shown].n : max;
    memcpy(out, kept[shown].v, (size_t)n * sizeof *out);
  }
  pthread_mutex_unlock(&lock);
  return n;
}

// --- What one of them is in ------------------------------------------------------
// The whole list comes in one answer and is kept: the next pages only look up their ids.
int people_titles(long tmdb, int kind, int page, ShowcaseItem **out, int *total, int *later) {
  static ShowcaseItem *all;              // of find.c's one worker
  static int nAll;
  static long whose;
  int from = (page - 1) * PEOPLE_PAGE, n = 0, k = 0;
  *out = NULL;
  *total = *later = 0;
  if (whose != tmdb) {
    char url[300], *body_text;
    snprintf(url, sizeof url, PE_TMDB "/person/%ld/combined_credits?api_key=%s&language=%s",
             tmdb, desc_key_tmdb_fallback(), desc_tmdb_lang());
    if (!(body_text = net_download(url, 15))) return 0;
    free(all);
    nAll = people_credits(body_text, &all);
    whose = tmdb;
    free(body_text);
  }
  if (!nAll || !(*out = malloc(PEOPLE_PAGE * sizeof **out))) return 0;
  for (int i = 0; i < nAll; i++) {
    int shows = !strcmp(all[i].kind, "series");
    if (kind && shows != (kind == 2)) continue;
    if (k >= from && n < PEOPLE_PAGE) (*out)[n++] = all[i];
    else if (k >= from && known_seen(shows ? "tv" : "movie", all[i].tmdb, NULL)) ++*later;
    k++;
  }
  *total = k;
  if (!n) { free(*out); *out = NULL; return 0; }
  showcase_resolve(*out, n);
  return n;
}
