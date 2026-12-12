// See chegada.h.
#include "chegada.h"
#include "catalogo.h"
#include "descoberta.h"
#include "vitrine.h"
#include "agenda.h"
#include "dados.h"
#include "rede.h"
#include "js.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define CH_ARQ        "streaming-filmes.txt"
#define CH_MAX        160
#define CH_VALIDADE_S (12 * 3600)
#define CH_REDE_S     15
#define CH_POR_RODADA 60

typedef struct {
  char imdb[24];
  long tmdb;
  char titulo[160];
  long long checado;   // epoch seconds of the last answered check; 0 = never
  char digital[12];    // ISO; "" = none known
  int  flat;           // -1 never answered, 0 not on a service, 1 on one
  char prov[64];
  char chegou[12];     // ISO day a check first saw it on a service after a 0
  int  seguido;        // in the current tracked list (not saved)
} ChReg;

static ChReg regs[CH_MAX];
static int nRegs, carregado, sujo;
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static int fioVivo;

static char *(*baixarTeste)(const char *, int, const char *const *, int *);
void chegada_rede_teste(char *(*fn)(const char *, int, const char *const *, int *)) { baixarTeste = fn; }

static char *baixar(const char *url) {
  int s = 0;
  char *c = baixarTeste ? baixarTeste(url, CH_REDE_S, NULL, &s)
                        : rede_baixar_st(url, CH_REDE_S, NULL, &s);
  if (c && (s < 200 || s >= 300)) { free(c); c = NULL; }
  return c;
}

static void hojeIso(char *dst, size_t tam) {
  time_t t = time(NULL);
  struct tm tmv;
  dst[0] = 0;
  if (localtime_r(&t, &tmv))
    snprintf(dst, tam, "%04d-%02d-%02d", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday);
}

// ---- disk -------------------------------------------------------------------
// imdb \t tmdb \t checado \t digital \t flat \t prov \t chegou \t titulo
// "-" stands for an empty field (strtok-free split keeps it simple anyway).
static void campo(char **p, char *dst, size_t tam) {
  char *s = *p, *e = s ? strchr(s, '\t') : NULL;
  size_t k;
  dst[0] = 0;
  if (!s) return;
  k = e ? (size_t)(e - s) : strlen(s);
  if (k >= tam) k = tam - 1;
  memcpy(dst, s, k); dst[k] = 0;
  if (!strcmp(dst, "-")) dst[0] = 0;
  *p = e ? e + 1 : NULL;
}

static void carregar(void) {
  char *t, *linha, *prox;
  if (carregado) return;
  carregado = 1;
  t = dados_ler(CH_ARQ);
  if (!t) return;
  for (linha = t; linha && *linha && nRegs < CH_MAX; linha = prox) {
    char *p = linha, f[200];
    ChReg r;
    prox = strchr(linha, '\n');
    if (prox) *prox++ = 0;
    memset(&r, 0, sizeof r);
    campo(&p, r.imdb, sizeof r.imdb);
    if (strncmp(r.imdb, "tt", 2)) continue;
    campo(&p, f, sizeof f); r.tmdb = atol(f);
    campo(&p, f, sizeof f); r.checado = atoll(f);
    campo(&p, r.digital, sizeof r.digital);
    campo(&p, f, sizeof f); r.flat = f[0] ? atoi(f) : -1;
    campo(&p, r.prov, sizeof r.prov);
    campo(&p, r.chegou, sizeof r.chegou);
    campo(&p, r.titulo, sizeof r.titulo);
    regs[nRegs++] = r;
  }
  free(t);
}

static void gravarTrancado(void) {
  size_t cap = (size_t)nRegs * 480 + 16, k = 0;
  char *s = malloc(cap);
  int i;
  if (!s) return;
  s[0] = 0;
  for (i = 0; i < nRegs; i++) {
    const ChReg *r = &regs[i];
    int w = snprintf(s + k, cap - k, "%s\t%ld\t%lld\t%s\t%d\t%s\t%s\t%s\n",
                     r->imdb, r->tmdb, r->checado, r->digital[0] ? r->digital : "-",
                     r->flat, r->prov[0] ? r->prov : "-", r->chegou[0] ? r->chegou : "-",
                     r->titulo[0] ? r->titulo : "-");
    if (w < 0 || (size_t)w >= cap - k) break;
    k += (size_t)w;
  }
  dados_gravar(CH_ARQ, s);
  free(s);
}

void chegada_passo(void) {
  pthread_mutex_lock(&trava);
  if (sujo && !fioVivo) { gravarTrancado(); sujo = 0; }
  pthread_mutex_unlock(&trava);
}

static ChReg *acharTrancado(const char *imdb) {
  int i;
  for (i = 0; i < nRegs; i++) if (!strcmp(regs[i].imdb, imdb)) return &regs[i];
  return NULL;
}

// ---- parse --------------------------------------------------------------------
// The object value of root-ish key `chave` ("release_dates", "watch/providers").
// TMDB emits them at the root, after every other movie field; a plain search
// for `"chave":{` cannot hit a nested key of the same name because none of the
// movie's other fields is called that.
static const char *objeto(const char *corpo, const char *chave, const char **fim) {
  char agulha[64];
  const char *p;
  snprintf(agulha, sizeof agulha, "\"%s\":{", chave);
  p = strstr(corpo, agulha);
  if (!p) return NULL;
  p += strlen(agulha) - 1;
  *fim = js_fim(p);
  return *fim ? p : NULL;
}

static void digitalDe(const char *ini, const char *fim, const char *pais, char *dst, size_t tam) {
  const char *e;
  dst[0] = 0;
  for (e = js_array(ini, fim, "results"); e && e < fim; e = js_prox(js_fim(e))) {
    const char *ef = js_fim(e), *d;
    char cod[8] = "";
    if (!ef) break;
    js_texto_raiz_em(e, ef, "iso_3166_1", cod, sizeof cod);
    if (strcmp(cod, pais)) continue;
    for (d = js_array(e, ef, "release_dates"); d && d < ef; d = js_prox(js_fim(d))) {
      const char *df = js_fim(d);
      char quando[40] = "";
      if (!df) break;
      if ((int)js_num(d, df, "type", 0.0) != 4) continue;
      js_texto(d, df, "release_date", quando, sizeof quando);
      if (strlen(quando) < 10) continue;
      quando[10] = 0;
      if (!dst[0] || strcmp(quando, dst) < 0) snprintf(dst, tam, "%s", quando);
    }
    return;
  }
}

int chegada_ler_tmdb(const char *corpo, const char *regiao,
                     char *digital, size_t tDig, int *flat,
                     char *prov, size_t tProv) {
  const char *o, *of = NULL;
  char pais[3] = "US";
  digital[0] = 0; prov[0] = 0; *flat = 0;
  if (!corpo || *corpo != '{' || !strstr(corpo, "\"release_dates\"")) return 0;
  if (regiao && strlen(regiao) == 2) snprintf(pais, sizeof pais, "%s", regiao);
  if ((o = objeto(corpo, "release_dates", &of)) != NULL) {
    digitalDe(o, of, pais, digital, tDig);
    if (!digital[0] && strcmp(pais, "US")) digitalDe(o, of, "US", digital, tDig);
  }
  if ((o = objeto(corpo, "watch/providers", &of)) != NULL) {
    char agulha[16];
    const char *r, *rf;
    snprintf(agulha, sizeof agulha, "\"%s\":{", pais);
    r = strstr(o, agulha);
    if (r && r < of) {
      static const char *const TIPOS[] = { "flatrate", "free", "ads" };
      int k;
      r += strlen(agulha) - 1;
      rf = js_fim(r);
      for (k = 0; rf && k < 3 && !*flat; k++) {
        const char *p = js_array(r, rf, TIPOS[k]);
        if (p && p < rf && *p == '{') {
          *flat = 1;
          js_texto_raiz_em(p, js_fim(p), "provider_name", prov, tProv);
        }
      }
    }
  }
  return 1;
}

// ---- check ----------------------------------------------------------------------
typedef struct { char imdb[24]; char titulo[160]; long tmdb; } ChAlvo;

static long tmdbDe(const char *imdb, const char *chave) {
  char url[300];
  char *c;
  long id = 0;
  snprintf(url, sizeof url, "https://api.themoviedb.org/3/find/%s?api_key=%s&external_source=imdb_id",
           imdb, chave);
  c = baixar(url);
  if (c) {
    const char *v = js_array(c, NULL, "movie_results");
    if (v && *v == '{') id = (long)js_num(v, js_fim(v), "id", 0.0);
    free(c);
  }
  return id;
}

static void checarUm(const ChAlvo *a, const char *regiao, const char *chave) {
  char url[400], digital[12], prov[64], hoje[12];
  char *c;
  long id = a->tmdb;
  int flat, ok;
  if (id <= 0) id = tmdbDe(a->imdb, chave);
  if (id <= 0) return;
  snprintf(url, sizeof url,
           "https://api.themoviedb.org/3/movie/%ld?api_key=%s&append_to_response=release_dates,watch/providers",
           id, chave);
  c = baixar(url);
  if (!c) return;
  ok = chegada_ler_tmdb(c, regiao, digital, sizeof digital, &flat, prov, sizeof prov);
  free(c);
  if (!ok) return;
  // The SAME "today" as chegada_eventos (agenda_hoje: the TV's clock, or the
  // tests' fixed day). With the raw clock here, the arrival day and the day it
  // was compared against came from different sources, and the test started
  // failing once the real date passed its fixed "today".
  hojeIso(hoje, sizeof hoje);
  { const char *h = agenda_hoje();
    if (h && strlen(h) == 10) snprintf(hoje, sizeof hoje, "%s", h); }
  pthread_mutex_lock(&trava);
  { ChReg *r = acharTrancado(a->imdb);
    if (!r && nRegs < CH_MAX) {
      r = &regs[nRegs++];
      memset(r, 0, sizeof *r);
      snprintf(r->imdb, sizeof r->imdb, "%s", a->imdb);
      r->flat = -1;
    }
    if (r) {
      r->tmdb = id;
      if (a->titulo[0]) snprintf(r->titulo, sizeof r->titulo, "%s", a->titulo);
      r->checado = (long long)time(NULL);
      snprintf(r->digital, sizeof r->digital, "%s", digital);
      if (flat && r->flat == 0) snprintf(r->chegou, sizeof r->chegou, "%s", hoje);
      if (!flat) r->chegou[0] = 0;
      r->flat = flat;
      snprintf(r->prov, sizeof r->prov, "%s", prov);
      sujo = 1;
      printf("[chegada] %s tmdb=%ld digital=%s flat=%d prov=%s\n",
             a->imdb, id, digital[0] ? digital : "-", flat, prov[0] ? prov : "-");
    } }
  pthread_mutex_unlock(&trava);
}

typedef struct { ChAlvo *alvos; int n; char regiao[3]; char chave[160]; } ChTrabalho;

static void rodar(ChTrabalho *t) {
  int i;
  for (i = 0; i < t->n; i++) checarUm(&t->alvos[i], t->regiao, t->chave);
}

static void *fio(void *p) {
  ChTrabalho *t = p;
  rodar(t);
  free(t->alvos);
  free(t);
  pthread_mutex_lock(&trava);
  fioVivo = 0;
  pthread_mutex_unlock(&trava);
  return NULL;
}

static int ehFilme(const CatItem *ci) {
  return ci && !strcmp(ci->tipo, "movie") && ci->nTemporadas <= 0;
}

void chegada_atualizar(void) {
  const char *chave = desc_chave_tmdb();
  ChAlvo *alvos;
  int i, n, q = 0;
  long long agora = (long long)time(NULL);
  if (!chave || !chave[0]) chave = desc_chave_tmdb_reserva();
  pthread_mutex_lock(&trava);
  carregar();
  if (fioVivo || !chave || !chave[0]) { pthread_mutex_unlock(&trava); return; }
  for (i = 0; i < nRegs; i++) regs[i].seguido = 0;
  pthread_mutex_unlock(&trava);

  alvos = calloc(CH_POR_RODADA, sizeof *alvos);
  if (!alvos) return;
  n = cat_n();
  for (i = 0; i < n; i++) {
    const CatItem *ci = cat_item(i);
    ChReg *r;
    int velho;
    if (!ci || !ci->naLista || !ehFilme(ci) || strncmp(ci->imdb, "tt", 2)) continue;
    if (ci->progresso >= 90) continue;
    pthread_mutex_lock(&trava);
    r = acharTrancado(ci->imdb);
    if (r) {
      r->seguido = 1;
      if (ci->titulo[0] && strcmp(r->titulo, ci->titulo)) {
        snprintf(r->titulo, sizeof r->titulo, "%s", ci->titulo); sujo = 1;
      }
    }
    velho = !r || agora - r->checado >= CH_VALIDADE_S;
    pthread_mutex_unlock(&trava);
    if (!velho || q >= CH_POR_RODADA) continue;
    { int j, dup = 0;
      for (j = 0; j < q; j++) if (!strcmp(alvos[j].imdb, ci->imdb)) dup = 1;
      if (dup) continue; }
    snprintf(alvos[q].imdb, sizeof alvos[q].imdb, "%s", ci->imdb);
    snprintf(alvos[q].titulo, sizeof alvos[q].titulo, "%s", ci->titulo);
    alvos[q].tmdb = r ? r->tmdb : ci->tmdb;
    q++;
  }
  if (!q) { free(alvos); return; }
  { ChTrabalho *t = calloc(1, sizeof *t);
    pthread_t th;
    if (!t) { free(alvos); return; }
    t->alvos = alvos; t->n = q;
    vitrine_regiao_ler(t->regiao);
    snprintf(t->chave, sizeof t->chave, "%s", chave);
    pthread_mutex_lock(&trava);
    fioVivo = 1;
    pthread_mutex_unlock(&trava);
    printf("[chegada] checking %d movie(s), region %s\n", q, t->regiao);
    if (pthread_create(&th, NULL, fio, t) == 0) pthread_detach(th);
    else {
      free(alvos); free(t);
      pthread_mutex_lock(&trava); fioVivo = 0; pthread_mutex_unlock(&trava);
    } }
}

void chegada_checar_agora(const char *const *imdbs, const char *const *titulos,
                          int n, const char *regiao, const char *chave) {
  ChTrabalho t;
  int i;
  memset(&t, 0, sizeof t);
  pthread_mutex_lock(&trava);
  carregar();
  pthread_mutex_unlock(&trava);
  t.alvos = calloc((size_t)(n > 0 ? n : 1), sizeof *t.alvos);
  if (!t.alvos) return;
  for (i = 0; i < n; i++) {
    snprintf(t.alvos[i].imdb, sizeof t.alvos[i].imdb, "%s", imdbs[i]);
    snprintf(t.alvos[i].titulo, sizeof t.alvos[i].titulo, "%s", titulos[i]);
  }
  t.n = n;
  snprintf(t.regiao, sizeof t.regiao, "%s", regiao);
  snprintf(t.chave, sizeof t.chave, "%s", chave);
  rodar(&t);
  free(t.alvos);
  pthread_mutex_lock(&trava);
  for (i = 0; i < nRegs; i++) {
    int j;
    for (j = 0; j < n; j++) if (!strcmp(regs[i].imdb, imdbs[j])) regs[i].seguido = 1;
  }
  pthread_mutex_unlock(&trava);
}

void chegada_esquecer(void) {
  pthread_mutex_lock(&trava);
  nRegs = 0; carregado = 1; sujo = 0;
  pthread_mutex_unlock(&trava);
  dados_apagar(CH_ARQ);
}

// Days from `iso` to `hoje` (positive = in the past). Large number when invalid.
static int diasDesde(const char *iso, const char *hoje) {
  struct tm a, b;
  time_t ta, tb;
  memset(&a, 0, sizeof a); memset(&b, 0, sizeof b);
  if (strlen(iso) < 10 || sscanf(iso, "%d-%d-%d", &a.tm_year, &a.tm_mon, &a.tm_mday) != 3) return 100000;
  if (sscanf(hoje, "%d-%d-%d", &b.tm_year, &b.tm_mon, &b.tm_mday) != 3) return 100000;
  a.tm_year -= 1900; a.tm_mon -= 1; a.tm_hour = 12;
  b.tm_year -= 1900; b.tm_mon -= 1; b.tm_hour = 12;
  ta = mktime(&a); tb = mktime(&b);
  if (ta == (time_t)-1 || tb == (time_t)-1) return 100000;
  return (int)((tb - ta + 43200) / 86400);
}

int chegada_eventos(ChEvento *saida, int max) {
  char hoje[12];
  int i, q = 0;
  hojeIso(hoje, sizeof hoje);
  { const char *h = agenda_hoje();   // the tests' fixed "today", when set
    if (h && strlen(h) == 10) snprintf(hoje, sizeof hoje, "%s", h); }
  pthread_mutex_lock(&trava);
  for (i = 0; i < nRegs && q < max; i++) {
    const ChReg *r = &regs[i];
    int d;
    if (!r->seguido) continue;
    d = r->digital[0] ? diasDesde(r->digital, hoje) : 100000;
    if (d >= 0 && d <= CH_JANELA_DIAS) {
      ChEvento *e = &saida[q++];
      memset(e, 0, sizeof *e);
      snprintf(e->imdb, sizeof e->imdb, "%s", r->imdb);
      snprintf(e->titulo, sizeof e->titulo, "%s", r->titulo);
      snprintf(e->data, sizeof e->data, "%s", r->digital);
      if (r->flat == 1) snprintf(e->prov, sizeof e->prov, "%s", r->prov);
      e->digital = 1;
      continue;
    }
    d = r->chegou[0] ? diasDesde(r->chegou, hoje) : 100000;
    if (r->flat == 1 && d >= 0 && d <= CH_JANELA_DIAS) {
      ChEvento *e = &saida[q++];
      memset(e, 0, sizeof *e);
      snprintf(e->imdb, sizeof e->imdb, "%s", r->imdb);
      snprintf(e->titulo, sizeof e->titulo, "%s", r->titulo);
      snprintf(e->data, sizeof e->data, "%s", r->chegou);
      snprintf(e->prov, sizeof e->prov, "%s", r->prov);
      e->digital = 0;
    }
  }
  pthread_mutex_unlock(&trava);
  return q;
}
