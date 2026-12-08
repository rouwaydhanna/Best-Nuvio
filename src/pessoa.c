#include "pessoa.h"
#include "descoberta.h"
#include "rede.h"
#include "js.h"
#include <pthread.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include <stdlib.h>

#define TMDB "https://api.themoviedb.org/3"

// Named because sorting by popularity needs a temporary variable of
// the same type, and an anonymous struct doesn't allow declaring another.
typedef struct {
  char t[120], p[80], y[8], po[160], im[16];
  // The combined_credits credit does NOT have an imdb_id — that field only exists on the
  // title's detailed endpoint. Without keeping the TMDB id and the type, there was no
  // way to translate the credit into anything Cinemeta understands, and OK did
  // nothing (the `im` stayed always empty).
  long tmdb;
  char tipo[8];          // "movie" ou "tv"
  double pop;
  int votos;
} Credito;
static Credito cred[PES_MAX];
static int nCred;

static char nome[80], foto[200], bio[1400], area[24];
static long idPedido, idEmCurso;
static char nomeSemente[80], fotoSemente[200];
static int  pronta, falhou, fioVivo;
static pthread_t fio;
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;

// known_for_department comes in English from TMDB even with language=pt-BR.
static const char *traduzArea(const char *s) {
  if (!strcmp(s, "Acting"))    return "Atua\xc3\xa7\xc3\xa3" "o";
  if (!strcmp(s, "Directing")) return "Dire\xc3\xa7\xc3\xa3" "o";
  if (!strcmp(s, "Writing"))   return "Roteiro";
  if (!strcmp(s, "Production"))return "Produ\xc3\xa7\xc3\xa3" "o";
  if (!strcmp(s, "Sound"))     return "Som";
  if (!strcmp(s, "Camera"))    return "Fotografia";
  return s;
}

int pessoa_papel_eh_si_mesmo(const char *papel) {
  static const char *const T[] = { "Self", "Himself", "Herself", "Themselves", "Host",
                                   "Narrator (voice)", "Guest", NULL };
  int i;
  if (!papel || !*papel) return 0;
  for (i = 0; T[i]; i++) {
    size_t n = strlen(T[i]);
    if (!strncasecmp(papel, T[i], n) && (!papel[n] || papel[n] == ' ' || papel[n] == '-' ||
                                          papel[n] == '(' || papel[n] == ','))
      return 1;
  }
  return 0;
}

#define PES_LIDOS 400   // credits read before sorting: TMDB lists them by date

// Reads the profile and the filmography out of TMDB's /person reply and, when
// `id` is still the one asked for, publishes them. Shared by the network
// thread and pessoa_definir_json (tests, preview).
static int publicar(long id, const char *corpo) {
  char n[80] = "", f[160] = "", b[1400] = "", a[24] = "";
  Credito *ach = malloc(sizeof(Credito) * PES_LIDOS);
  int k = 0;
  if (!ach) return -1;

  js_texto(corpo, NULL, "name", n, sizeof n);
  js_texto(corpo, NULL, "biography", b, sizeof b);
  js_texto(corpo, NULL, "known_for_department", a, sizeof a);
  { char caminho[128] = "";
    if (js_texto(corpo, NULL, "profile_path", caminho, sizeof caminho) &&
        caminho[0] == '/')
      snprintf(f, sizeof f, "https://image.tmdb.org/t/p/w342%s", caminho); }

  // `combined_credits.cast` — the array comes after the key, and js_array finds the
  // first "cast" in the document. The root object has no other "cast", so
  // it's this one. EVERY credit is read before sorting: TMDB lists them by
  // date, so stopping at PES_MAX kept the oldest 24, not the best known.
  { const char *p = js_array(corpo, NULL, "cast");
    while (p && k < PES_LIDOS) {
      const char *fim = js_fim(p);
      char data[16] = "", caminho[128] = "";
      if (!fim) break;
      ach[k].t[0] = ach[k].p[0] = ach[k].y[0] = ach[k].po[0] = ach[k].im[0] = 0;
      // Filme tem "title"/"release_date"; serie tem "name"/"first_air_date".
      if (!js_texto(p, fim, "title", ach[k].t, sizeof ach[k].t))
        js_texto(p, fim, "name", ach[k].t, sizeof ach[k].t);
      js_texto(p, fim, "character", ach[k].p, sizeof ach[k].p);
      if (!js_texto(p, fim, "release_date", data, sizeof data))
        js_texto(p, fim, "first_air_date", data, sizeof data);
      if (strlen(data) >= 4) { memcpy(ach[k].y, data, 4); ach[k].y[4] = 0; }
      if (js_texto(p, fim, "poster_path", caminho, sizeof caminho) &&
          caminho[0] == '/')
        snprintf(ach[k].po, sizeof ach[k].po,
                 "https://image.tmdb.org/t/p/w342%s", caminho);
      js_texto(p, fim, "imdb_id", ach[k].im, sizeof ach[k].im);
      ach[k].tmdb = (long)js_num(p, fim, "id", 0.0);
      ach[k].tipo[0] = 0;
      js_texto(p, fim, "media_type", ach[k].tipo, sizeof ach[k].tipo);
      ach[k].pop = js_num(p, fim, "popularity", 0.0);
      ach[k].votos = (int)js_num(p, fim, "vote_count", 0.0);
      // Talk shows, news, award shows and "Herself" cameos are not the work
      // the person is known for, and they flood the top by popularity.
      { char gen[64] = "";
        const char *g = strstr(p, "\"genre_ids\"");
        int fala = 0;
        if (g && g < fim) {
          const char *ab = strchr(g, '['), *fe = ab ? strchr(ab, ']') : NULL;
          if (ab && fe && fe < fim) {
            size_t L = (size_t)(fe - ab) < sizeof gen - 1 ? (size_t)(fe - ab) : sizeof gen - 1;
            memcpy(gen, ab, L); gen[L] = 0;
            fala = strstr(gen, "10767") || strstr(gen, "10763");
          }
        }
        if (fala || pessoa_papel_eh_si_mesmo(ach[k].p)) ach[k].t[0] = 0; }
      // Same title twice (two characters in one series): keep the first.
      { int d;
        for (d = 0; ach[k].t[0] && d < k; d++)
          if (ach[d].tmdb == ach[k].tmdb && !strcmp(ach[d].tipo, ach[k].tipo)) ach[k].t[0] = 0; }
      if (ach[k].t[0]) k++;
      p = js_prox(fim);
    } }

  // KNOWN FOR first: by vote count (how many people rated it, which tracks
  // how well known the work is and does not swing week to week the way
  // popularity does), popularity breaking ties. Talk shows and cameos as
  // themselves were dropped above.
  { int i, j;
    for (i = 1; i < k; i++) {
      Credito tmp = ach[i];
      for (j = i; j > 0 && (ach[j-1].votos < tmp.votos ||
                            (ach[j-1].votos == tmp.votos && ach[j-1].pop < tmp.pop)); j--)
        ach[j] = ach[j-1];
      ach[j] = tmp;
    } }
  if (k > PES_MAX) k = PES_MAX;

  pthread_mutex_lock(&trava);
  if (id == idPedido) {
    snprintf(nome, sizeof nome, "%s", n[0] ? n : nomeSemente);
    snprintf(foto, sizeof foto, "%s", f[0] ? f : fotoSemente);
    snprintf(bio,  sizeof bio,  "%s", b);
    snprintf(area, sizeof area, "%s", a[0] ? traduzArea(a) : "");
    memcpy(cred, ach, sizeof(Credito) * (size_t)k);
    nCred = k;
    pronta = 1; falhou = 0;
  }
  pthread_mutex_unlock(&trava);
  free(ach);
  printf("[pessoa] %ld %s -> %d creditos\n", id, n, k); fflush(stdout);
  return k;
}

static void *buscar(void *arg) {
  // The built-in key, like cast photos and the art fallback: the filmography
  // was empty for every account with the TMDB integration off (Roro,
  // 2026-12-08), which is how accounts from the web app start.
  const char *chave = desc_chave_tmdb_reserva();
  (void)arg;
  for (;;) {
    char url[400], *corpo;
    long id;
    pthread_mutex_lock(&trava);
    // A person asked for while this thread was busy is fetched next, instead
    // of being dropped (opening a second face quickly used to stay empty).
    id = idEmCurso = idPedido;
    pthread_mutex_unlock(&trava);
    if (!chave || !chave[0]) corpo = NULL;
    else {
      // The SAME request as the web (castDetailScreen.js:204): the profile and the
      // combined credits in a single call.
      snprintf(url, sizeof url,
               "%s/person/%ld?api_key=%s&language=%s"
               "&append_to_response=combined_credits", TMDB, id, chave, desc_tmdb_idioma());
      corpo = rede_baixar(url, 20);
    }
    if (corpo) { publicar(id, corpo); free(corpo); }
    pthread_mutex_lock(&trava);
    if (!corpo && id == idPedido) {
      // Failed: say so, and forget the id so opening the face again retries.
      falhou = 1; idPedido = 0;
    }
    if (idPedido > 0 && idPedido != id) { pthread_mutex_unlock(&trava); continue; }
    fioVivo = 0;
    pthread_mutex_unlock(&trava);
    return NULL;
  }
}

void pessoa_pedir(long tmdbId, const char *nomeConhecido, const char *fotoConhecida) {
  if (tmdbId <= 0) return;
  pthread_mutex_lock(&trava);
  if (idPedido == tmdbId) { pthread_mutex_unlock(&trava); return; }
  idPedido = tmdbId;
  nCred = 0; pronta = 0; falhou = 0; bio[0] = 0; area[0] = 0;
  // The name and photo the cast already had go in right away, so the screen opens
  // with content instead of empty while the network responds.
  snprintf(nomeSemente, sizeof nomeSemente, "%s", nomeConhecido ? nomeConhecido : "");
  snprintf(fotoSemente, sizeof fotoSemente, "%s", fotoConhecida ? fotoConhecida : "");
  snprintf(nome, sizeof nome, "%s", nomeSemente);
  snprintf(foto, sizeof foto, "%s", fotoSemente);
  // A thread already running picks the new id up when it finishes.
  if (fioVivo) { pthread_mutex_unlock(&trava); return; }
  fioVivo = 1;
  pthread_mutex_unlock(&trava);
  if (pthread_create(&fio, NULL, buscar, NULL) != 0) {
    pthread_mutex_lock(&trava); fioVivo = 0; falhou = 1; idPedido = 0; pthread_mutex_unlock(&trava);
  } else pthread_detach(fio);
}

int pessoa_definir_json(long tmdbId, const char *nomeConhecido, const char *json) {
  pthread_mutex_lock(&trava);
  idPedido = tmdbId; nCred = 0; pronta = 0; falhou = 0;
  snprintf(nomeSemente, sizeof nomeSemente, "%s", nomeConhecido ? nomeConhecido : "");
  fotoSemente[0] = 0;
  snprintf(nome, sizeof nome, "%s", nomeSemente);
  foto[0] = 0;
  pthread_mutex_unlock(&trava);
  return json ? publicar(tmdbId, json) : -1;
}

int  pessoa_estado(void)     { return pronta ? 1 : falhou ? -1 : 0; }

int  pessoa_pronta(void)     { return pronta; }
const char *pessoa_nome(void){ return nome; }
const char *pessoa_foto(void){ return foto; }
const char *pessoa_bio(void) { return bio; }
const char *pessoa_area(void){ return area; }

int pessoa_n_creditos(void)  { return nCred; }
const char *pessoa_credito_titulo(int i) {
  return (i >= 0 && i < nCred) ? cred[i].t : "";
}
const char *pessoa_credito_papel(int i) {
  return (i >= 0 && i < nCred) ? cred[i].p : "";
}
const char *pessoa_credito_ano(int i) {
  return (i >= 0 && i < nCred) ? cred[i].y : "";
}
const char *pessoa_credito_poster(int i) {
  return (i >= 0 && i < nCred) ? cred[i].po : "";
}
const char *pessoa_credito_imdb(int i) {
  return (i >= 0 && i < nCred) ? cred[i].im : "";
}
long pessoa_credito_tmdb(int i) {
  return (i >= 0 && i < nCred) ? cred[i].tmdb : 0;
}
const char *pessoa_credito_tipo(int i) {
  return (i >= 0 && i < nCred) ? cred[i].tipo : "";
}
