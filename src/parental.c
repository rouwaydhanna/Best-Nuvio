#include "parental.h"
#include "net.h"
#include "js.h"
#include <pthread.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

// Endereco em js/config.js do app web: PARENTAL_GUIDE_API_URL.
#define PG_URL "https://api.tiffara.com/titles/%s/parentsGuide"

// THE ORDER matters: it's the same one the web lists the categories in
// (parentalGuideRepository.js:86), and so the same one they appear in on screen.
static const struct { const char *key2, *label2; } CATS[PG_MAX] = {
  { "SEXUAL_CONTENT",              "Nudity" },
  { "VIOLENCE",                    "Viol\xc3\xaa" "ncia" },
  { "PROFANITY",                   "Linguagem Impr\xc3\xb3" "pria" },
  { "ALCOHOL_DRUGS",               "Drogas/\xc3\x81" "lcool" },
  { "FRIGHTENING_INTENSE_SCENES",  "Conte\xc3\xba" "do Assustador" },
};

static const struct { const char *level, *label2; } LEVELS[] = {
  { "mild",     "Mild" },
  { "moderate", "Moderate" },
  { "severe",   "Severe" },
  { NULL, NULL }
};

static struct { const char *label2, *gravity; } lines[PG_MAX];
static int  nLines;
static char idRequest[16];
static char idEmProgress[16];
static int  threadLive;
static pthread_t thread;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static const char *labelLevel(const char *level) {
  int i;
  for (i = 0; LEVELS[i].level; i++)
    if (!strcmp(LEVELS[i].level, level)) return LEVELS[i].label2;
  return NULL;
}

// DOMINANT severity of a category, by the web's rule (resolveSeverity):
// the most-voted level among those different from "none"; discarded when "none"
// has as many votes as it or more. Without that second half, every movie
// would show all five lines, because there is always some vote on everything.
static const char *dominant(const char *ini, const char *end_pos) {
  const char *bq = js_array(ini, end_pos, "severityBreakdowns");
  char best[16] = "";
  double vBest = 0.0, vNone = 0.0;
  while (bq) {
    const char *bf = js_end(bq);
    char level[16] = "";
    double votes;
    js_text(bq, bf, "severityLevel", level, sizeof level);
    votes = js_num(bq, bf, "voteCount", 0.0);
    if (!strcmp(level, "none")) {
      vNone = votes;
    } else if (level[0] && votes > vBest) {
      vBest = votes;
      snprintf(best, sizeof best, "%s", level);
    }
    bq = js_next(bf);
  }
  if (!best[0] || vBest <= vNone) return NULL;
  return labelLevel(best);
}

// THE THREAD SERVES THE LAST REQUEST, and not just the first.
//
// It used to be: `parental_request` stored the new id in `idRequest` and, if a thread was already
// in flight, RETURNED DOING NOTHING. The thread in flight was fetching the OLD id and,
// at the end, only publishes if `id == idRequest` — which no longer matches. That is: the
// new request was registered and never served, and the old one's result
// was discarded. Nobody retried.
//
// On screen this is rawldon's report (#31): "sometimes the badges appear
// correctly, but most of the time they are missing". Opening a title while
// the previous one's query was still in flight — which is the common case, because
// the query takes up to 8 s — left that title without a badge forever.
//
// The fix is the same pattern as desc_episodes/desc_episodes_pending: instead of
// giving up, the thread looks again before dying and restarts if the target changed.
static void *fetch(void *arg) {
  char url[160], id[16];
  char *body_text;
  (void)arg;
  for (;;) {
  pthread_mutex_lock(&lock);
  snprintf(id, sizeof id, "%s", idEmProgress);
  pthread_mutex_unlock(&lock);

  snprintf(url, sizeof url, PG_URL, id);
  body_text = net_download(url, 8);
  if (body_text) {
    struct { const char *r, *g; } found[PG_MAX];
    int n = 0, k;
    // One pass per category and not one over the array: this way the screen's order is
    // that of CATS, and not the order the API returned.
    for (k = 0; k < PG_MAX; k++) {
      const char *q = js_array(body_text, NULL, "parentsGuide");
      while (q) {
        const char *f = js_end(q);
        char cat[48] = "";
        js_text(q, f, "category", cat, sizeof cat);
        if (!strcmp(cat, CATS[k].key2)) {
          const char *g = dominant(q, f);
          if (g) { found[n].r = CATS[k].label2; found[n].g = g; n++; }
          break;
        }
        q = js_next(f);
      }
    }
    free(body_text);
    pthread_mutex_lock(&lock);
    // Only publishes if the title is still this one: switching movies during the search
    // would leave the previous one's warning on the next one's screen.
    if (!strcmp(id, idRequest)) {
      for (k = 0; k < n; k++) {
        lines[k].label2 = found[k].r;
        lines[k].gravity = found[k].g;
      }
      nLines = n;
    }
    pthread_mutex_unlock(&lock);
    printf("[parental] %s -> %d lines\n", id, n); fflush(stdout);
  }
  // DID THE TARGET CHANGE WHILE I WAS FETCHING? Then there is a pending request nobody
  // else will serve: `parental_request` doesn't create a thread when one already exists.
  pthread_mutex_lock(&lock);
  if (strcmp(idRequest, id)) {
    snprintf(idEmProgress, sizeof idEmProgress, "%s", idRequest);
    pthread_mutex_unlock(&lock);
    continue;
  }
  threadLive = 0;
  pthread_mutex_unlock(&lock);
  return NULL;
  }
}

void parental_request(const char *imdb) {
  if (!imdb || imdb[0] != 't') return;
  pthread_mutex_lock(&lock);
  if (!strcmp(idRequest, imdb)) { pthread_mutex_unlock(&lock); return; }
  snprintf(idRequest, sizeof idRequest, "%s", imdb);
  nLines = 0;
  if (threadLive) { pthread_mutex_unlock(&lock); return; }
  snprintf(idEmProgress, sizeof idEmProgress, "%s", imdb);
  threadLive = 1;
  pthread_mutex_unlock(&lock);
  if (pthread_create(&thread, NULL, fetch, NULL) != 0) threadLive = 0;
  else pthread_detach(thread);
}

int parental_n(void) {
  int n;
  pthread_mutex_lock(&lock);
  n = nLines;
  pthread_mutex_unlock(&lock);
  return n;
}
// UNDER THE LOCK, like parental_n. These two read `nLines` and `linhas` while
// the search thread rewrote them holding the mutex — the drawing could see
// the new count with the old line. It's ~10 calls per frame; the mutex
// costs nothing here, and the returned pointer points to a literal (CATS/NIVEIS),
// which doesn't change after release.
const char *parental_label(int i) {
  const char *r = "";
  pthread_mutex_lock(&lock);
  if (i >= 0 && i < nLines) r = lines[i].label2;
  pthread_mutex_unlock(&lock);
  return r;
}
const char *parental_gravity(int i) {
  const char *r = "";
  pthread_mutex_lock(&lock);
  if (i >= 0 && i < nLines) r = lines[i].gravity;
  pthread_mutex_unlock(&lock);
  return r;
}
