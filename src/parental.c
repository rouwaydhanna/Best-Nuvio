#include "parental.h"
#include "rede.h"
#include "js.h"
#include <pthread.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

// Endereco em js/config.js do app web: PARENTAL_GUIDE_API_URL.
#define PG_URL "https://api.tiffara.com/titles/%s/parentsGuide"

// THE ORDER matters: it's the same one the web lists the categories in
// (parentalGuideRepository.js:86), and so the same one they appear in on screen.
static const struct { const char *chave, *rotulo; } CATS[PG_MAX] = {
  { "SEXUAL_CONTENT",              "Nudez" },
  { "VIOLENCE",                    "Viol\xc3\xaa" "ncia" },
  { "PROFANITY",                   "Linguagem Impr\xc3\xb3" "pria" },
  { "ALCOHOL_DRUGS",               "Drogas/\xc3\x81" "lcool" },
  { "FRIGHTENING_INTENSE_SCENES",  "Conte\xc3\xba" "do Assustador" },
};

static const struct { const char *nivel, *rotulo; } NIVEIS[] = {
  { "mild",     "Leve" },
  { "moderate", "Moderado" },
  { "severe",   "Severo" },
  { NULL, NULL }
};

static struct { const char *rotulo, *gravidade; } linhas[PG_MAX];
static int  nLinhas;
static char idPedido[16];
static char idEmCurso[16];
static int  fioVivo;
static pthread_t fio;
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;

static const char *rotuloNivel(const char *nivel) {
  int i;
  for (i = 0; NIVEIS[i].nivel; i++)
    if (!strcmp(NIVEIS[i].nivel, nivel)) return NIVEIS[i].rotulo;
  return NULL;
}

// DOMINANT severity of a category, by the web's rule (resolveSeverity):
// the most-voted level among those different from "none"; discarded when "none"
// has as many votes as it or more. Without that second half, every movie
// would show all five lines, because there is always some vote on everything.
static const char *dominante(const char *ini, const char *fim) {
  const char *bq = js_array(ini, fim, "severityBreakdowns");
  char melhor[16] = "";
  double vMelhor = 0.0, vNone = 0.0;
  while (bq) {
    const char *bf = js_fim(bq);
    char nivel[16] = "";
    double votos;
    js_texto(bq, bf, "severityLevel", nivel, sizeof nivel);
    votos = js_num(bq, bf, "voteCount", 0.0);
    if (!strcmp(nivel, "none")) {
      vNone = votos;
    } else if (nivel[0] && votos > vMelhor) {
      vMelhor = votos;
      snprintf(melhor, sizeof melhor, "%s", nivel);
    }
    bq = js_prox(bf);
  }
  if (!melhor[0] || vMelhor <= vNone) return NULL;
  return rotuloNivel(melhor);
}

// THE THREAD SERVES THE LAST REQUEST, and not just the first.
//
// It used to be: `parental_pedir` stored the new id in `idPedido` and, if a thread was already
// in flight, RETURNED DOING NOTHING. The thread in flight was fetching the OLD id and,
// at the end, only publishes if `id == idPedido` — which no longer matches. That is: the
// new request was registered and never served, and the old one's result
// was discarded. Nobody retried.
//
// On screen this is rawldon's report (#31): "sometimes the badges appear
// correctly, but most of the time they are missing". Opening a title while
// the previous one's query was still in flight — which is the common case, because
// the query takes up to 8 s — left that title without a badge forever.
//
// The fix is the same pattern as desc_episodios/desc_episodios_pendente: instead of
// giving up, the thread looks again before dying and restarts if the target changed.
static void *buscar(void *arg) {
  char url[160], id[16];
  char *corpo;
  (void)arg;
  for (;;) {
  pthread_mutex_lock(&trava);
  snprintf(id, sizeof id, "%s", idEmCurso);
  pthread_mutex_unlock(&trava);

  snprintf(url, sizeof url, PG_URL, id);
  corpo = rede_baixar(url, 8);
  if (corpo) {
    struct { const char *r, *g; } achado[PG_MAX];
    int n = 0, k;
    // One pass per category and not one over the array: this way the screen's order is
    // that of CATS, and not the order the API returned.
    for (k = 0; k < PG_MAX; k++) {
      const char *q = js_array(corpo, NULL, "parentsGuide");
      while (q) {
        const char *f = js_fim(q);
        char cat[48] = "";
        js_texto(q, f, "category", cat, sizeof cat);
        if (!strcmp(cat, CATS[k].chave)) {
          const char *g = dominante(q, f);
          if (g) { achado[n].r = CATS[k].rotulo; achado[n].g = g; n++; }
          break;
        }
        q = js_prox(f);
      }
    }
    free(corpo);
    pthread_mutex_lock(&trava);
    // Only publishes if the title is still this one: switching movies during the search
    // would leave the previous one's warning on the next one's screen.
    if (!strcmp(id, idPedido)) {
      for (k = 0; k < n; k++) {
        linhas[k].rotulo = achado[k].r;
        linhas[k].gravidade = achado[k].g;
      }
      nLinhas = n;
    }
    pthread_mutex_unlock(&trava);
    printf("[parental] %s -> %d linhas\n", id, n); fflush(stdout);
  }
  // DID THE TARGET CHANGE WHILE I WAS FETCHING? Then there is a pending request nobody
  // else will serve: `parental_pedir` doesn't create a thread when one already exists.
  pthread_mutex_lock(&trava);
  if (strcmp(idPedido, id)) {
    snprintf(idEmCurso, sizeof idEmCurso, "%s", idPedido);
    pthread_mutex_unlock(&trava);
    continue;
  }
  fioVivo = 0;
  pthread_mutex_unlock(&trava);
  return NULL;
  }
}

void parental_pedir(const char *imdb) {
  if (!imdb || imdb[0] != 't') return;
  pthread_mutex_lock(&trava);
  if (!strcmp(idPedido, imdb)) { pthread_mutex_unlock(&trava); return; }
  snprintf(idPedido, sizeof idPedido, "%s", imdb);
  nLinhas = 0;
  if (fioVivo) { pthread_mutex_unlock(&trava); return; }
  snprintf(idEmCurso, sizeof idEmCurso, "%s", imdb);
  fioVivo = 1;
  pthread_mutex_unlock(&trava);
  if (pthread_create(&fio, NULL, buscar, NULL) != 0) fioVivo = 0;
  else pthread_detach(fio);
}

int parental_n(void) {
  int n;
  pthread_mutex_lock(&trava);
  n = nLinhas;
  pthread_mutex_unlock(&trava);
  return n;
}
// UNDER THE LOCK, like parental_n. These two read `nLinhas` and `linhas` while
// the search thread rewrote them holding the mutex — the drawing could see
// the new count with the old line. It's ~10 calls per frame; the mutex
// costs nothing here, and the returned pointer points to a literal (CATS/NIVEIS),
// which doesn't change after release.
const char *parental_rotulo(int i) {
  const char *r = "";
  pthread_mutex_lock(&trava);
  if (i >= 0 && i < nLinhas) r = linhas[i].rotulo;
  pthread_mutex_unlock(&trava);
  return r;
}
const char *parental_gravidade(int i) {
  const char *r = "";
  pthread_mutex_lock(&trava);
  if (i >= 0 && i < nLinhas) r = linhas[i].gravidade;
  pthread_mutex_unlock(&trava);
  return r;
}
