#include "historico.h"
#include "trakt.h"
#include "rede.h"
#include "js.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// Re-read at most this often: the Schedule is opened and closed often and the
// list only changes when something is watched.
#define HIST_INTERVALO 120

static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static HistItem lista[HIST_MAX];
static int nLista, versao, estado, fioVivo, temLista;
// Pages read so far (1 = only the first) and whether Trakt has no more.
static int paginas, fim;
static time_t ultimaVez;
static char credUsada[220];

// "2026-12-11T19:40:00.000Z" -> local day and time on the TV's clock.
static void quandoLocal(long long ms, char *data, size_t td, char *hora, size_t th) {
  time_t t = (time_t)(ms / 1000);
  struct tm lt;
  data[0] = hora[0] = 0;
  if (ms <= 0 || !localtime_r(&t, &lt)) return;
  strftime(data, td, "%Y-%m-%d", &lt);
  strftime(hora, th, "%H:%M", &lt);
}

// Object `nome` ("movie"/"show"/"episode") inside [p, f): its span.
static int objeto(const char *p, const char *f, const char *nome,
                  const char **oi, const char **of) {
  char chave[16];
  const char *o = p;
  size_t kl;
  snprintf(chave, sizeof chave, "\"%s\"", nome);
  kl = strlen(chave);
  // The same word can come first as a VALUE ("type":"episode"): skip any
  // occurrence that is not followed by ':' and an object.
  while ((o = strstr(o, chave)) != NULL && o < f) {
    const char *q = o + kl;
    while (q < f && (*q == ' ' || *q == '\t' || *q == '\n' || *q == '\r')) q++;
    if (q < f && *q == ':') {
      q++;
      while (q < f && (*q == ' ' || *q == '\t' || *q == '\n' || *q == '\r')) q++;
      if (q < f && *q == '{') {
        *oi = q;
        *of = js_fim(q);
        return *of != NULL && *of <= f;
      }
    }
    o += kl;
  }
  return 0;
}

// Ids of the object [o, of): "tt..." or "tmdb:<n>". Only the object's own
// "ids" (the first one inside it) — the episode's ids sit in its own object.
static void idDe(const char *o, const char *of, char *dst, size_t tam) {
  const char *ids = strstr(o, "\"ids\""), *io, *iff;
  char imdb[24] = "";
  long tmdb;
  dst[0] = 0;
  if (!ids || ids >= of) return;
  io = strchr(ids, '{');
  if (!io || io >= of) return;
  iff = js_fim(io);
  js_texto(io, iff, "imdb", imdb, sizeof imdb);
  tmdb = (long)js_num(io, iff, "tmdb", 0);
  if (!strncmp(imdb, "tt", 2)) snprintf(dst, tam, "%s", imdb);
  else if (tmdb > 0) snprintf(dst, tam, "tmdb:%ld", tmdb);
}

// The first `chave` value at THIS object's own level, not inside nested
// objects/arrays (the show's "title" must not be read from the episode).
static const char *nivel(const char *o, const char *of, const char *chave) {
  char k[40];
  int prof = 0, emStr = 0;
  size_t kl;
  const char *p;
  snprintf(k, sizeof k, "\"%s\"", chave);
  kl = strlen(k);
  for (p = o + 1; p < of; p++) {
    if (emStr) {
      if (*p == '\\') p++;
      else if (*p == '"') emStr = 0;
      continue;
    }
    if (*p == '{' || *p == '[') { prof++; continue; }
    if (*p == '}' || *p == ']') { prof--; continue; }
    if (*p == '"') {
      if (prof == 0 && (size_t)(of - p) > kl && !strncmp(p, k, kl)) return p;
      emStr = 1;
    }
  }
  return NULL;
}
static void textoNivel(const char *o, const char *of, const char *chave,
                       char *dst, size_t tam) {
  const char *p = nivel(o, of, chave);
  dst[0] = 0;
  if (p) js_texto(p, of, chave, dst, tam);
}
static double numNivel(const char *o, const char *of, const char *chave, double padrao) {
  const char *p = nivel(o, of, chave);
  return p ? js_num(p, of, chave, padrao) : padrao;
}

int historico_mesmo(const HistItem *a, const HistItem *b) {
  long long d = a->quandoMs - b->quandoMs;
  if (d < 0) d = -d;
  return a->filme == b->filme && !strcmp(a->imdb, b->imdb) &&
         a->temporada == b->temporada && a->episodio == b->episodio &&
         d < 6LL * 3600 * 1000;
}

int historico_ler(const char *corpo, HistItem *v, int max, int *brutos) {
  const char *p;
  int n = 0;
  if (brutos) *brutos = 0;
  if (!corpo || !v || max <= 0) return 0;
  p = strchr(corpo, '[');
  if (!p) return 0;
  p++;
  while (*p && n < max) {
    const char *f, *oi, *of, *ei, *ef;
    HistItem h;
    char quando[40] = "";
    int k, repetido = 0;
    while (*p && (unsigned char)*p <= ' ') p++;
    if (*p != '{') break;
    f = js_fim(p);
    if (!f) break;
    memset(&h, 0, sizeof h);
    if (brutos) (*brutos)++;
    textoNivel(p, f, "watched_at", quando, sizeof quando);
    h.quandoMs = quando[0] ? js_ms_iso(quando) : 0;
    if (objeto(p, f, "episode", &ei, &ef) && objeto(p, f, "show", &oi, &of)) {
      idDe(oi, of, h.imdb, sizeof h.imdb);
      textoNivel(oi, of, "title", h.titulo, sizeof h.titulo);
      h.ano = (int)numNivel(oi, of, "year", 0);
      h.duracao = (int)numNivel(ei, ef, "runtime", 0);
      if (!h.duracao) h.duracao = (int)numNivel(oi, of, "runtime", 0);
      h.temporada = (int)numNivel(ei, ef, "season", 0);
      h.episodio  = (int)numNivel(ei, ef, "number", 0);
      textoNivel(ei, ef, "title", h.nomeEp, sizeof h.nomeEp);
    } else if (objeto(p, f, "movie", &oi, &of)) {
      h.filme = 1;
      idDe(oi, of, h.imdb, sizeof h.imdb);
      textoNivel(oi, of, "title", h.titulo, sizeof h.titulo);
      h.ano = (int)numNivel(oi, of, "year", 0);
      h.duracao = (int)numNivel(oi, of, "runtime", 0);
    }
    p = js_prox(f);
    if (!p) p = "";
    if (!h.imdb[0] || !h.titulo[0]) continue;
    if (h.ano < 0) h.ano = 0;
    if (h.duracao < 0) h.duracao = 0;
    // A DOUBLE SCROBBLE (the same movie / episode twice within 6 hours) shows
    // once; a real rewatch days later is a watch of its own and stays.
    for (k = 0; k < n; k++)
      if (historico_mesmo(&v[k], &h)) { repetido = 1; break; }
    if (repetido) continue;
    quandoLocal(h.quandoMs, h.data, sizeof h.data, h.hora, sizeof h.hora);
    v[n++] = h;
  }
  return n;
}

typedef struct { const char *cab[4]; char aut[220], chave[140]; int pagina; } HistCab;

// Appends `novo` to the list, skipping double scrobbles of what is already
// there. Called under the lock.
static void acrescentar(const HistItem *novo, int nn) {
  int i, k;
  for (i = 0; i < nn && nLista < HIST_MAX; i++) {
    int rep = 0;
    for (k = nLista - 1; k >= 0 && k >= nLista - 60; k--)
      if (historico_mesmo(&lista[k], &novo[i])) { rep = 1; break; }
    if (!rep) lista[nLista++] = novo[i];
  }
}

static void *fio(void *arg) {
  HistCab *c = arg;
  HistItem *novo = calloc(HIST_PAGINA, sizeof *novo);
  char url[200];
  char *corpo;
  int n = 0, brutos = 0;
  snprintf(url, sizeof url,
           "https://api.trakt.tv/sync/history?extended=full&page=%d&limit=%d",
           c->pagina, HIST_PAGINA);
  corpo = novo ? rede_baixar_com(url, 20, c->cab) : NULL;
  if (corpo) n = historico_ler(corpo, novo, HIST_PAGINA, &brutos);
  pthread_mutex_lock(&trava);
  if (corpo && !strcmp(credUsada, c->aut)) {
    if (c->pagina == 1) {
      // A REFRESH OF PAGE 1 keeps the older pages already loaded: the new
      // page goes in front, then what was loaded and is older than its end.
      HistItem *velho = malloc(sizeof *velho * (size_t)(nLista ? nLista : 1));
      int nv = nLista, i;
      long long corte = n > 0 ? novo[n - 1].quandoMs : 0;
      if (velho && nv) memcpy(velho, lista, sizeof *velho * (size_t)nv);
      nLista = 0;
      acrescentar(novo, n);
      if (velho && paginas > 1)
        for (i = 0; i < nv; i++)
          if (velho[i].quandoMs < corte) acrescentar(&velho[i], 1);
      free(velho);
      if (paginas < 1) { paginas = 1; fim = brutos < HIST_PAGINA; }
    } else {
      acrescentar(novo, n);
      paginas = c->pagina;
      fim = brutos < HIST_PAGINA;
    }
    if (nLista >= HIST_MAX) fim = 1;
    temLista = 1;
    estado = HIST_PRONTO;
  } else if (!corpo) {
    estado = temLista ? HIST_PRONTO : HIST_ERRO;
  }
  versao++;
  fioVivo = 0;
  pthread_mutex_unlock(&trava);
  if (!corpo) fprintf(stderr, "[historico] Trakt history page %d failed\n", c->pagina);
  free(corpo);
  free(novo);
  free(c);
  return NULL;
}

// Starts the worker for `pagina`. Under the lock.
static void lancar(const HistCab *cab, int pagina) {
  HistCab *c = malloc(sizeof *c);
  pthread_t t;
  if (!c) return;
  *c = *cab;
  c->cab[0] = c->aut; c->cab[2] = c->chave;   // point into the copy
  c->pagina = pagina;
  if (pthread_create(&t, NULL, fio, c) == 0) {
    pthread_detach(t);
    fioVivo = 1;
  } else free(c);
}

void historico_pedir(void) {
  HistCab cab;
  int ligado = trakt_cabecalhos(cab.cab, cab.aut, sizeof cab.aut, cab.chave, sizeof cab.chave);
  time_t agora = time(NULL);
  pthread_mutex_lock(&trava);
  if (!ligado) cab.aut[0] = 0;
  if (strcmp(credUsada, cab.aut)) {
    // Another account (or none): the old list is not this owner's.
    snprintf(credUsada, sizeof credUsada, "%s", cab.aut);
    nLista = 0; temLista = 0; ultimaVez = 0; paginas = 0; fim = 0;
    estado = ligado ? HIST_CARREGANDO : HIST_SEM_CONTA;
    versao++;
  }
  if (ligado && !fioVivo && (ultimaVez == 0 || agora - ultimaVez >= HIST_INTERVALO)) {
    ultimaVez = agora;
    if (!temLista) estado = HIST_CARREGANDO;
    lancar(&cab, 1);
  }
  pthread_mutex_unlock(&trava);
}

int historico_mais(void) {
  HistCab cab;
  int ok = 0;
  if (!trakt_cabecalhos(cab.cab, cab.aut, sizeof cab.aut, cab.chave, sizeof cab.chave)) return 0;
  pthread_mutex_lock(&trava);
  if (!fioVivo && temLista && !fim && paginas >= 1 && !strcmp(credUsada, cab.aut)) {
    lancar(&cab, paginas + 1);
    ok = fioVivo;
    versao++;
  }
  pthread_mutex_unlock(&trava);
  return ok;
}

int historico_tem_mais(void) {
  int v;
  pthread_mutex_lock(&trava); v = temLista && !fim; pthread_mutex_unlock(&trava);
  return v;
}
int historico_buscando(void) {
  int v;
  pthread_mutex_lock(&trava); v = fioVivo; pthread_mutex_unlock(&trava);
  return v;
}

int historico_versao(void) {
  int v;
  pthread_mutex_lock(&trava); v = versao; pthread_mutex_unlock(&trava);
  return v;
}
int historico_estado(void) {
  int v;
  pthread_mutex_lock(&trava); v = estado; pthread_mutex_unlock(&trava);
  return v;
}
int historico_copiar(HistItem *v, int max) {
  int n;
  pthread_mutex_lock(&trava);
  n = nLista < max ? nLista : max;
  if (n > 0) memcpy(v, lista, sizeof *v * (size_t)n);
  pthread_mutex_unlock(&trava);
  return n;
}

void historico_definir_teste(const char *corpo) {
  int brutos;
  pthread_mutex_lock(&trava);
  nLista = historico_ler(corpo, lista, HIST_MAX, &brutos);
  temLista = 1;
  paginas = 1;
  fim = 0;   // so captures show the "Load more" row
  estado = HIST_PRONTO;
  versao++;
  pthread_mutex_unlock(&trava);
}
