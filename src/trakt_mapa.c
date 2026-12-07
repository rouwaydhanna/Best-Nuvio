// See trakt_mapa.h.
#include "trakt_mapa.h"
#include "trakt.h"
#include "rede.h"
#include "js.h"
#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { int s, e; char t[64]; } MapaEp;
typedef struct {
  char imdb[24];
  MapaEp *tk; int nTk;      // Trakt's list, NULL = not fetched / failed
  MapaEp *ad; int nAd;      // last addon list seen
  long long uso;
} MapaSerie;

#define MAPA_MAX 24
static MapaSerie series[MAPA_MAX];
static long long relogio;
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;

// Lowercase letters and digits only; "Episode 12"-style placeholders are
// dropped, they would "match" across numberings.
static void normalizar(const char *in, char *out, size_t cap) {
  size_t n = 0;
  for (const unsigned char *p = (const unsigned char *)in; *p && n + 1 < cap; p++)
    if (isalnum(*p)) out[n++] = (char)tolower(*p);
    else if (*p >= 0x80) out[n++] = (char)*p;
  out[n] = 0;
  if (!strncmp(out, "episode", 7)) {
    const char *q = out + 7;
    while (isdigit((unsigned char)*q)) q++;
    if (!*q) out[0] = 0;
  }
}

static int cmpEp(const void *a, const void *b) {
  const MapaEp *x = a, *y = b;
  return x->s != y->s ? x->s - y->s : x->e - y->e;
}

// Episodes of a "videos" array (addon) or of Trakt's seasons?extended=episodes.
static MapaEp *lerAddon(const char *meta, int *n) {
  int cap = 0; MapaEp *v = NULL; *n = 0;
  for (const char *p = js_array(meta, js_fim(meta), "videos"); p; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p);
    int s = (int)js_num(p, f, "season", -1), e = (int)js_num(p, f, "episode", -1);
    if (s < 1 || e < 1) continue;
    int dup = 0;
    for (int i = 0; i < *n && !dup; i++) dup = v[i].s == s && v[i].e == e;
    if (dup) continue;
    if (*n == cap) { cap = cap ? cap * 2 : 64; MapaEp *nv = realloc(v, cap * sizeof *v); if (!nv) break; v = nv; }
    char t[160] = "";
    js_texto(p, f, "title", t, sizeof t);
    if (!t[0]) js_texto(p, f, "name", t, sizeof t);
    v[*n].s = s; v[*n].e = e; normalizar(t, v[*n].t, sizeof v[*n].t);
    (*n)++;
  }
  if (*n) qsort(v, *n, sizeof *v, cmpEp);
  return v;
}

static MapaEp *baixarTrakt(const char *imdb, int *n) {
  const char *cab[4]; char aut[200], chave[140], url[160];
  *n = 0;
  if (!trakt_cabecalhos(cab, aut, sizeof aut, chave, sizeof chave) &&
      !trakt_cabecalhos_publicos(cab, chave, sizeof chave)) return NULL;
  snprintf(url, sizeof url, "https://api.trakt.tv/shows/%s/seasons?extended=episodes", imdb);
  char *b = rede_baixar_com(url, 15, cab);
  if (!b) return NULL;
  int cap = 0; MapaEp *v = NULL;
  for (const char *sp = js_raiz_array(b); sp; sp = js_prox(js_fim(sp))) {
    const char *sf = js_fim(sp);
    for (const char *ep = js_array(sp, sf, "episodes"); ep; ep = js_prox(js_fim(ep))) {
      const char *ef = js_fim(ep);
      int s = (int)js_num(ep, ef, "season", -1), e = (int)js_num(ep, ef, "number", -1);
      if (s < 1 || e < 1) continue;
      if (*n == cap) { cap = cap ? cap * 2 : 64; MapaEp *nv = realloc(v, cap * sizeof *v); if (!nv) goto fim; v = nv; }
      char t[160] = "";
      js_texto(ep, ef, "title", t, sizeof t);
      v[*n].s = s; v[*n].e = e; normalizar(t, v[*n].t, sizeof v[*n].t);
      (*n)++;
    }
  }
fim:
  free(b);
  // An empty list is an answer too (Trakt doesn't know the show): keep it
  // non-NULL so it is cached and not fetched again on every rebuild.
  if (*n) qsort(v, *n, sizeof *v, cmpEp);
  else if (!v) v = malloc(sizeof *v);
  return v;
}

static int indice(const MapaEp *v, int n, int s, int e) {
  for (int i = 0; i < n; i++) if (v[i].s == s && v[i].e == e) return i;
  return -1;
}

// (s,e) of list `de` to list `para`. 1 and *os/*oe when it changes.
static int mapear(const MapaEp *de, int nDe, const MapaEp *para, int nPara,
                  int s, int e, int *os, int *oe) {
  if (!de || !para || indice(para, nPara, s, e) >= 0) return 0;
  int i = indice(de, nDe, s, e);
  if (i < 0) return 0;
  int alvo = -1;
  if (de[i].t[0]) {
    int quantos = 0;
    for (int k = 0; k < nDe; k++) if (!strcmp(de[k].t, de[i].t)) quantos++;
    for (int k = 0; k < nPara && quantos == 1; k++)
      if (!strcmp(para[k].t, de[i].t)) { if (alvo >= 0) { alvo = -1; break; } alvo = k; }
  }
  if (alvo < 0 && i < nPara) alvo = i;
  if (alvo < 0) return 0;
  *os = para[alvo].s; *oe = para[alvo].e;
  return *os != s || *oe != e;
}

static MapaSerie *achar(const char *imdb) {
  for (int i = 0; i < MAPA_MAX; i++) if (series[i].imdb[0] && !strcmp(series[i].imdb, imdb)) return &series[i];
  return NULL;
}

static void idShow(const char *in, char *out, size_t cap) {
  size_t i = 0;
  for (; in[i] && in[i] != ':' && i + 1 < cap; i++) out[i] = in[i];
  out[i] = 0;
}

int trakt_mapa_para_addon(const char *imdb0, int s, int e, const char *meta, int *os, int *oe) {
  char imdb[24];
  if (!imdb0 || !meta || s < 1 || e < 1) return 0;
  idShow(imdb0, imdb, sizeof imdb);
  if (strncmp(imdb, "tt", 2)) return 0;
  int nAd; MapaEp *ad = lerAddon(meta, &nAd);
  if (!ad) return 0;
  if (indice(ad, nAd, s, e) >= 0) {
    // Addon already has it: nothing to do, but remember the list for writes.
    pthread_mutex_lock(&trava);
    MapaSerie *m = achar(imdb);
    if (m) { free(m->ad); m->ad = ad; m->nAd = nAd; ad = NULL; m->uso = ++relogio; }
    pthread_mutex_unlock(&trava);
    free(ad);
    return 0;
  }
  pthread_mutex_lock(&trava);
  MapaSerie *m = achar(imdb);
  int temTk = m && m->tk;
  pthread_mutex_unlock(&trava);
  MapaEp *tk = NULL; int nTk = 0;
  if (!temTk) {
    tk = baixarTrakt(imdb, &nTk);
    if (!tk) { free(ad); return 0; }
  }
  pthread_mutex_lock(&trava);
  m = achar(imdb);
  if (!m) {
    m = &series[0];
    for (int i = 0; i < MAPA_MAX; i++) {
      if (!series[i].imdb[0]) { m = &series[i]; break; }
      if (series[i].uso < m->uso) m = &series[i];
    }
    free(m->tk); free(m->ad);
    memset(m, 0, sizeof *m);
    snprintf(m->imdb, sizeof m->imdb, "%s", imdb);
  }
  if (tk) { free(m->tk); m->tk = tk; m->nTk = nTk; }
  free(m->ad); m->ad = ad; m->nAd = nAd; m->uso = ++relogio;
  int r = mapear(m->tk, m->nTk, m->ad, m->nAd, s, e, os, oe);
  pthread_mutex_unlock(&trava);
  if (r) { printf("[trakt mapa] %s S%dE%d -> S%dE%d\n", imdb, s, e, *os, *oe); fflush(stdout); }
  return r;
}

int trakt_mapa_para_trakt(const char *imdb0, int s, int e, int *os, int *oe) {
  char imdb[24];
  if (!imdb0 || s < 1 || e < 1) return 0;
  idShow(imdb0, imdb, sizeof imdb);
  pthread_mutex_lock(&trava);
  MapaSerie *m = achar(imdb);
  int r = m ? mapear(m->ad, m->nAd, m->tk, m->nTk, s, e, os, oe) : 0;
  pthread_mutex_unlock(&trava);
  return r;
}
