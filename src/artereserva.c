#include "artereserva.h"
#include <pthread.h>
#include "descoberta.h"
#include "rede.h"
#include "js.h"
#include "trakt.h"
#include "artefontes.h"
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// Size of the resolver's memory key (arfMem, further below): the episode still
// is stored in it too.
#define ARF_CHAVE 32u

// images.metahub.space/<type>/<size>/<ttNNN>/img  ->  type and id.
// Only poster and background: logo has no counterpart in /find.
static int lerMetahub(const char *url, char *tipo, size_t tTipo, char *id, size_t tId) {
  static const char PREFIXO[] = "images.metahub.space/";
  const char *p = strstr(url, PREFIXO), *barra;
  size_t n;
  if (!p) return 0;
  p += sizeof PREFIXO - 1;
  barra = strchr(p, '/');
  if (!barra) return 0;
  n = (size_t)(barra - p);
  if (n + 1 > tTipo) return 0;
  memcpy(tipo, p, n); tipo[n] = 0;
  if (strcmp(tipo, "poster") && strcmp(tipo, "background")) return 0;
  p = strchr(barra + 1, '/');               // pula o tamanho (small/medium/large)
  if (!p) return 0;
  p++;
  barra = strchr(p, '/');
  n = barra ? (size_t)(barra - p) : strlen(p);
  if (n < 3 || n + 1 > tId || p[0] != 't' || p[1] != 't') return 0;
  memcpy(id, p, n); id[n] = 0;
  return 1;
}

// episodes.metahub.space/<ttNNN>/<temp>/<ep>/<tam>.jpg  ->  id, temporada, episodio.
static int lerStill(const char *url, char *id, size_t tId, int *temp, int *ep) {
  static const char PREFIXO[] = "episodes.metahub.space/";
  const char *p = strstr(url, PREFIXO), *barra;
  size_t n;
  if (!p) return 0;
  p += sizeof PREFIXO - 1;
  barra = strchr(p, '/');
  if (!barra) return 0;
  n = (size_t)(barra - p);
  if (n < 3 || n + 1 > tId || p[0] != 't' || p[1] != 't') return 0;
  memcpy(id, p, n); id[n] = 0;
  if (sscanf(barra + 1, "%d/%d/", temp, ep) != 2 || *temp < 0 || *ep < 1) return 0;
  return 1;
}

// ---------------------------------------------------------------------------
// EPISODE STILL WHEN THE NUMBERING DOES NOT MATCH (23/09/2026, One Piece on C9).
//
// MEASURED with curl on tt0388629: Cinemeta splits One Piece into 23 seasons of
// 8, 22, 17, 13... episodes counted from 1 in each one; TMDB (37854) splits it
// into another 23 — 61, 16, 14, 39... — and numbers it by the ABSOLUTE (season
// 2 starts at episode 62). Cinemeta's S2E3 is TMDB's episode 11;
// /tv/37854/season/2/episode/3 answers 404, and the metahub does not have
// those images either (404 on 2/3, 3/1...). Only Cinemeta's season 1 fit
// TMDB's, which is why the art vanished "from the 2nd season onwards".
//
// The matching, in this order (simulated on the series' 1179 episodes):
//   1. /tv/{id}/season/{t}/episode/{e} directly — and the date check: with
//      Cinemeta's `released` registered, a TMDB episode aired more than a day
//      away from it is ANOTHER episode, not the requested one.
//   2. by Cinemeta's absolute (position among the season > 0 episodes) the TMDB
//      season is found by the /tv/{id} counts; inside it the episode with the
//      SAME air date (or +-1 day) wins, the closest to the absolute when there
//      are two on the same day. 1120 of 1179 match by title. The absolute alone
//      would give 556: Cinemeta skips and merges specials, and the difference
//      grows along the series (S22E1 = absolute 1085 on Cinemeta, 1086 on TMDB).
//   3. with no matching date, the position by the absolute.
// Without the registered episodes (the series page has not opened yet in this
// session) only step 1 exists.
//
// Everything learned stays in the resolver's memory (arfMem): the TMDB id, the
// season counts and each episode's still — positive forever, "TMDB answered
// and there is none" for ARF_NEG_MS. Without that, every round of tex_cache's
// fallback (and every scroll that recreates the card) repeated the /find and the
// episode's 404: the three "HTTP 404 em api.themoviedb.org" lines in the log.
// ---------------------------------------------------------------------------
static int arfLer(const char *chave, char *valor, size_t n);
static void arfGravar(const char *chave, const char *valor);

// Days since 1970-01-01 of "YYYY-MM-DD..." (civil algorithm, no time zone: it
// is only to compare dates with each other). 0 = no date.
static long diaCivil(const char *s) {
  int a, m, d;
  long era, ano, doy, doe;
  if (!s || sscanf(s, "%4d-%2d-%2d", &a, &m, &d) != 3 || a < 1900 || m < 1 || m > 12 || d < 1 || d > 31)
    return 0;
  ano = a - (m <= 2);
  era = ano / 400;
  doe = ano - era * 400;
  doy = (153L * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  doe = doe * 365 + doe / 4 - doe / 100 + doy;
  return era * 146097L + doe - 719468L;
}

// CINEMETA'S EPISODES, PER SERIES: (season, episode, air day), in order; the
// absolute is the position + 1. Few series matter per session (the open one and
// the Continue watching one): 4 with LRU, ~38 KiB in BSS.
#define AEP_SERIES 4
#define AEP_MAX 1200
typedef struct { uint16_t temp, ep; int32_t dia; } AepItem;
typedef struct { char imdb[16]; int n; unsigned long uso; AepItem v[AEP_MAX]; } AepSerie;
static AepSerie aep[AEP_SERIES];
static unsigned long aepUso;
static pthread_mutex_t aepTrava = PTHREAD_MUTEX_INITIALIZER;

static int aepCmp(const void *a, const void *b) {
  const AepItem *x = a, *y = b;
  if (x->temp != y->temp) return x->temp < y->temp ? -1 : 1;
  return x->ep < y->ep ? -1 : x->ep > y->ep;
}

int arte_reserva_episodios(const char *imdb, const char *corpo) {
  AepItem *tmp;
  const char *p;
  int n = 0, i, alvo = 0;
  unsigned long menor = (unsigned long)-1;
  char id[16];
  if (!imdb || strncmp(imdb, "tt", 2) || !corpo) return 0;
  snprintf(id, sizeof id, "%.*s", (int)strcspn(imdb, ":"), imdb);
  tmp = malloc(sizeof(AepItem) * AEP_MAX);
  if (!tmp) return 0;
  for (p = js_array(corpo, NULL, "videos"); p && n < AEP_MAX; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p);
    char d[32] = "";
    int t = (int)js_num(p, f, "season", -1), e = (int)js_num(p, f, "episode", -1);
    if (t <= 0 || e <= 0 || t > 65535 || e > 65535) continue;
    js_texto(p, f, "released", d, sizeof d);
    tmp[n].temp = (uint16_t)t; tmp[n].ep = (uint16_t)e; tmp[n].dia = (int32_t)diaCivil(d);
    n++;
  }
  if (n) qsort(tmp, (size_t)n, sizeof *tmp, aepCmp);
  pthread_mutex_lock(&aepTrava);
  for (i = 0; i < AEP_SERIES; i++) {
    if (aep[i].uso && !strcmp(aep[i].imdb, id)) { alvo = i; break; }
    if (aep[i].uso < menor) { menor = aep[i].uso; alvo = i; }
  }
  snprintf(aep[alvo].imdb, sizeof aep[alvo].imdb, "%s", id);
  memcpy(aep[alvo].v, tmp, sizeof(AepItem) * (size_t)n);
  aep[alvo].n = n;
  aep[alvo].uso = ++aepUso;
  pthread_mutex_unlock(&aepTrava);
  free(tmp);
  return n;
}

// 1 = found (absolute and day); 0 = series or episode not registered.
static int aepLer(const char *id, int temp, int ep, int *absoluto, long *dia) {
  int i, k, ok = 0;
  pthread_mutex_lock(&aepTrava);
  for (i = 0; i < AEP_SERIES && !ok; i++) {
    if (!aep[i].uso || strcmp(aep[i].imdb, id)) continue;
    for (k = 0; k < aep[i].n; k++)
      if (aep[i].v[k].temp == temp && aep[i].v[k].ep == ep) {
        *absoluto = k + 1; *dia = aep[i].v[k].dia; ok = 1; break;
      }
    if (ok) aep[i].uso = ++aepUso;
  }
  pthread_mutex_unlock(&aepTrava);
  return ok;
}

// ONE TMDB SEASON, reduced to (day, still). Season 21 of One Piece is 532 KB of
// JSON and 197 episodes: without storing it, each of its cards would download
// the whole file again. 3 cells with LRU, ~53 KiB in BSS.
#define ATE_SLOTS 3
#define ATE_MAX 400
typedef struct { int32_t dia; char still[40]; } AteEp;
typedef struct { long idTv; int temp, n; unsigned long uso; AteEp v[ATE_MAX]; } AteTemp;
static AteTemp ate[ATE_SLOTS];
static unsigned long ateUso;
static pthread_mutex_t ateTrava = PTHREAD_MUTEX_INITIALIZER;

// Copies the season into `dst` (from memory or from TMDB). 1 = ok, -2 = no
// response (network or 404: nothing to store).
static int ateTemporada(const char *chave, long idTv, int temp, AteTemp *dst) {
  char api[300];
  char *resp;
  const char *p;
  int i, alvo = 0;
  unsigned long menor = (unsigned long)-1;
  pthread_mutex_lock(&ateTrava);
  for (i = 0; i < ATE_SLOTS; i++)
    if (ate[i].uso && ate[i].idTv == idTv && ate[i].temp == temp) {
      ate[i].uso = ++ateUso;
      *dst = ate[i];
      pthread_mutex_unlock(&ateTrava);
      return 1;
    }
  pthread_mutex_unlock(&ateTrava);
  snprintf(api, sizeof api, "https://api.themoviedb.org/3/tv/%ld/season/%d?api_key=%s", idTv, temp, chave);
  resp = rede_baixar(api, 8);
  if (!resp) return -2;
  memset(dst, 0, sizeof *dst);
  dst->idTv = idTv; dst->temp = temp;
  for (p = js_array(resp, NULL, "episodes"); p && dst->n < ATE_MAX; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p);
    char d[24] = "", c[128] = "";
    js_texto(p, f, "air_date", d, sizeof d);
    js_texto(p, f, "still_path", c, sizeof c);
    dst->v[dst->n].dia = (int32_t)diaCivil(d);
    if (c[0] == '/' && strlen(c) < sizeof dst->v[0].still)
      snprintf(dst->v[dst->n].still, sizeof dst->v[0].still, "%s", c);
    dst->n++;
  }
  free(resp);
  pthread_mutex_lock(&ateTrava);
  for (i = 0; i < ATE_SLOTS; i++) {
    if (ate[i].uso && ate[i].idTv == idTv && ate[i].temp == temp) { alvo = i; break; }
    if (ate[i].uso < menor) { menor = ate[i].uso; alvo = i; }
  }
  ate[alvo] = *dst;
  ate[alvo].uso = ++ateUso;
  pthread_mutex_unlock(&ateTrava);
  return 1;
}

// TMDB's season counts (> 0), "number:episodes,..." in the resolver's memory.
// Returns how many; -2 no response.
#define AR_TEMPS 128
static int tmdbTemporadas(const char *chave, const char *id, long idTv, int *num, int *cnt) {
  char mem[ARF_CHAVE], valor[256], api[300], *resp;
  const char *p, *s;
  int n = 0;
  snprintf(mem, sizeof mem, "tvtemps/%s", id);
  if (arfLer(mem, valor, sizeof valor) > 0) {
    for (s = valor; *s && n < AR_TEMPS; ) {
      int a, b, k;
      if (sscanf(s, "%d:%d%n", &a, &b, &k) != 2) break;
      num[n] = a; cnt[n] = b; n++;
      s += k;
      if (*s == ',') s++;
    }
    if (n) return n;
  }
  snprintf(api, sizeof api, "https://api.themoviedb.org/3/tv/%ld?api_key=%s", idTv, chave);
  resp = rede_baixar(api, 8);
  if (!resp) return -2;
  valor[0] = 0;
  for (p = js_array(resp, NULL, "seasons"); p && n < AR_TEMPS; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p);
    int a = (int)js_num(p, f, "season_number", -1), b = (int)js_num(p, f, "episode_count", 0);
    size_t L = strlen(valor);
    if (a <= 0 || b <= 0) continue;
    num[n] = a; cnt[n] = b; n++;
    if (L + 16 < sizeof valor) snprintf(valor + L, sizeof valor - L, "%s%d:%d", L ? "," : "", a, b);
    else valor[0] = 1;             // did not fit: does not store (the request just repeats)
  }
  free(resp);
  if (n && valor[0] != 1) arfGravar(mem, valor);
  return n;
}

// Inside an already downloaded season: the index of the episode aired on `dia`
// (exact, otherwise +-1), the closest to `pos` (0-based) when there is more than
// one. -1 = none.
static int ateCasarDia(const AteTemp *t, long dia, int pos) {
  int tol, i, melhor = -1, dist = 1 << 30;
  if (dia <= 0) return -1;
  for (tol = 0; tol <= 1 && melhor < 0; tol++)
    for (i = 0; i < t->n; i++) {
      long d = t->v[i].dia;
      int di = i > pos ? i - pos : pos - i;
      if (d <= 0 || (d != dia - tol && d != dia + tol)) continue;
      if (di < dist) { dist = di; melhor = i; }
    }
  return melhor;
}

// Steps 2 and 3. 1 = `caminho` filled; -1 = TMDB answered and there is none;
// -2 = no response.
static int stillPorAbsoluto(const char *chave, const char *id, long idTv, int absoluto,
                            long dia, char *caminho, size_t n) {
  int num[AR_TEMPS], cnt[AR_TEMPS], nt, k, antes = 0, i, idx, lado;
  static AteTemp t;                  // 17 KiB: off the network thread's stack
  static pthread_mutex_t tTrava = PTHREAD_MUTEX_INITIALIZER;
  int r = -1;
  nt = tmdbTemporadas(chave, id, idTv, num, cnt);
  if (nt < 0) return -2;
  if (nt == 0) return -1;
  for (k = 0; k < nt - 1 && antes + cnt[k] < absoluto; k++) antes += cnt[k];
  pthread_mutex_lock(&tTrava);
  if (ateTemporada(chave, idTv, num[k], &t) < 0) { pthread_mutex_unlock(&tTrava); return -2; }
  idx = ateCasarDia(&t, dia, absoluto - antes - 1);
  // The date fell outside this season: the neighboring one, only once
  // (Cinemeta's absolute runs one or two behind TMDB, and that crosses the
  // boundary).
  if (idx < 0 && dia > 0 && t.n > 0) {
    long primeiro = 0, ultimo = 0;
    for (i = 0; i < t.n; i++) if (t.v[i].dia > 0) { if (!primeiro) primeiro = t.v[i].dia; ultimo = t.v[i].dia; }
    lado = (primeiro && dia < primeiro - 1) ? -1 : (ultimo && dia > ultimo + 1) ? 1 : 0;
    if (lado && k + lado >= 0 && k + lado < nt) {
      int antesV = lado < 0 ? antes - cnt[k - 1] : antes + cnt[k];
      static AteTemp v;
      if (ateTemporada(chave, idTv, num[k + lado], &v) == 1) {
        int j = ateCasarDia(&v, dia, absoluto - antesV - 1);
        if (j >= 0) {
          if (v.v[j].still[0]) { snprintf(caminho, n, "%s", v.v[j].still); r = 1; }
          pthread_mutex_unlock(&tTrava);
          return r;
        }
      }
    }
  }
  if (idx < 0) idx = absoluto - antes - 1;      // passo 3: a posicao
  if (idx >= 0 && idx < t.n && t.v[idx].still[0]) { snprintf(caminho, n, "%s", t.v[idx].still); r = 1; }
  pthread_mutex_unlock(&tTrava);
  return r;
}

// Episode still. Only after the metahub fails, and the still is the whole
// Continue Watching card — worth the trips (and the memory spares them).
static int reservaStill(const char *chave, const char *id, int temp, int ep,
                        char *saida, size_t tam) {
  char api[300], caminho[128] = "", mem[ARF_CHAVE], tid[24], d[24] = "";
  char *resp;
  const char *v;
  long idTv = 0, dia = 0;
  int absoluto = 0, temInfo, r = -1;
  snprintf(mem, sizeof mem, "still/%s/%d/%d", id, temp, ep);
  r = arfLer(mem, caminho, sizeof caminho);
  if (r < 0) return 0;                               // it is already known that there is none
  if (r == 0) {
    char chaveId[ARF_CHAVE];
    snprintf(chaveId, sizeof chaveId, "tmdbid/%s", id);
    if (arfLer(chaveId, tid, sizeof tid) > 0 && tid[0] == 't') idTv = atol(tid + 1);
    if (idTv <= 0) {
      snprintf(api, sizeof api,
               "https://api.themoviedb.org/3/find/%s?api_key=%s&external_source=imdb_id", id, chave);
      resp = rede_baixar(api, 8);
      if (!resp) return 0;
      v = js_array(resp, NULL, "tv_results");
      if (v) idTv = (long)js_num(v, js_fim(v), "id", 0.0);
      free(resp);
      if (idTv <= 0) { arfGravar(mem, NULL); return 0; }
      snprintf(tid, sizeof tid, "t%ld", idTv);
      arfGravar(chaveId, tid);
    }
    temInfo = aepLer(id, temp, ep, &absoluto, &dia);
    snprintf(api, sizeof api,
             "https://api.themoviedb.org/3/tv/%ld/season/%d/episode/%d?api_key=%s", idTv, temp, ep, chave);
    // With the HTTP code: 404 is "TMDB does not have this number" (worth matching
    // and storing the negative); with no response at all it is the network, and
    // nothing is stored.
    { int st = 0;
      resp = rede_baixar_st(api, 8, NULL, &st);
      if (resp && (st < 200 || st >= 300)) { free(resp); resp = NULL; }
      if (!resp && st == 0) return 0; }
    r = -1;
    if (resp) {
      js_texto_raiz(resp, "still_path", caminho, sizeof caminho);
      js_texto_raiz(resp, "air_date", d, sizeof d);
      free(resp);
      if (caminho[0] == '/') r = 1;
      // Same number, another episode: TMDB aired this one far from Cinemeta's
      // date. Matching by date applies.
      if (r > 0 && temInfo && dia > 0 && diaCivil(d) > 0 &&
          (diaCivil(d) > dia + 1 || diaCivil(d) < dia - 1)) { r = -1; caminho[0] = 0; }
    }
    if (r < 0 && temInfo) {
      r = stillPorAbsoluto(chave, id, idTv, absoluto, dia, caminho, sizeof caminho);
      if (r > 0) { printf("[tex] still de %s S%dE%d casado pelo absoluto %d / data\n", id, temp, ep, absoluto); fflush(stdout); }
      if (r == -2) return 0;                          // no response: stores nothing
    }
    arfGravar(mem, r > 0 ? caminho : NULL);
    if (r < 0) return 0;
  }
  if (caminho[0] != '/') return 0;
  // On Samsung never `original`: the browser's decode returns the whole still
  // (3840 px on several series) and it was one such background that zeroed the
  // heap in record 1450 — see fundoOriginal() in artehero.c.
#ifdef __EMSCRIPTEN__
  snprintf(saida, tam, "https://image.tmdb.org/t/p/w1280%s", caminho);
#else
  snprintf(saida, tam, "https://image.tmdb.org/t/p/original%s", caminho);
#endif
  printf("[tex] reserva do TMDB para still de %s S%dE%d\n", id, temp, ep);
  fflush(stdout);
  return 1;
}

// Table (url -> imdb) for art from hosts that do not carry the id in the URL.
// The hash is only the starting point of a linear probe: the full key (bytes and
// size) is still compared, so a collision never picks another title's TMDB
// fallback.
//
// The arena stores only the bytes of the URLs actually registered, without
// duplicating those bytes in every table cell. The 2 MiB ceiling remains
// reserved in BSS by design (the table adds about 144 KiB), to keep usage
// predictable on WASM/Tizen; it is not an on-demand allocation. The registry
// lives for the process session and has no reset: after 4096 distinct URLs, or
// earlier if the arena is filled by long URLs, new fallbacks are explicitly
// omitted.
#define AR_REG 4096u
#define AR_URL_MAX 512u
#define AR_TEXT_MAX (2u * 1024u * 1024u)
typedef struct {
  uint32_t h;
  uint32_t off;
  uint16_t len;
  unsigned char poster, usado;
  char imdb[24];
} ArteRegistro;
static ArteRegistro reg[AR_REG];
static char regTexto[AR_TEXT_MAX];
static uint32_t regTextoN;
static pthread_mutex_t regTrava = PTHREAD_MUTEX_INITIALIZER;
static int regAvisouCheia, regAvisouTexto, regAvisouUrlLonga;

static uint32_t hashUrl(const char *u) {
  uint32_t h = 2166136261u;
  for (; *u; u++) { h ^= (unsigned char)*u; h *= 16777619u; }
  return h;
}

static int regSlot(const char *url, size_t n, uint32_t h, int *achou) {
  unsigned i = (unsigned)(h % AR_REG), passo;
  for (passo = 0; passo < AR_REG; passo++) {
    ArteRegistro *r = &reg[i];
    if (!r->usado) { *achou = 0; return (int)i; }
    if (r->h == h && r->len == n && !memcmp(regTexto + r->off, url, n)) {
      *achou = 1; return (int)i;
    }
    i = (i + 1u) % AR_REG;
  }
  *achou = 0;
  return -1;
}

int arte_reserva_registrar(const char *url, const char *imdb, int poster) {
  uint32_t h;
  size_t n;
  int achou, slot;
  if (!url || !url[0] || !imdb || strncmp(imdb, "tt", 2)) return 0;
  if (strstr(url, "images.metahub.space") || strstr(url, "image.tmdb.org") ||
      strstr(url, "episodes.metahub.space")) return 0; // those already resolve on their own
  n = strlen(url);
  if (n >= AR_URL_MAX) {
    pthread_mutex_lock(&regTrava);
    if (!regAvisouUrlLonga) {
      regAvisouUrlLonga = 1;
      fprintf(stderr, "[tex] reserva addon: URL excede limite de %u bytes\n", AR_URL_MAX - 1u);
    }
    pthread_mutex_unlock(&regTrava);
    return 0;
  }
  h = hashUrl(url);
  pthread_mutex_lock(&regTrava);
  slot = regSlot(url, n, h, &achou);
  if (slot < 0) {
    if (!regAvisouCheia) {
      regAvisouCheia = 1;
      fprintf(stderr, "[tex] reserva addon: tabela cheia (%u entradas), fallback omitido\n", AR_REG);
    }
    pthread_mutex_unlock(&regTrava);
    return 0;
  }
  if (!achou) {
    if (regTextoN + n > AR_TEXT_MAX) {
      if (!regAvisouTexto) {
        regAvisouTexto = 1;
        fprintf(stderr, "[tex] reserva addon: arena de URLs cheia (%u bytes), fallback omitido\n", AR_TEXT_MAX);
      }
      pthread_mutex_unlock(&regTrava);
      return 0;
    }
    reg[slot].h = h;
    reg[slot].off = regTextoN;
    reg[slot].len = (uint16_t)n;
    memcpy(regTexto + regTextoN, url, n);
    regTextoN += (uint32_t)n;
    reg[slot].usado = 1;
  }
  reg[slot].poster = poster ? 1 : 0;
  snprintf(reg[slot].imdb, sizeof reg[slot].imdb, "%.*s", (int)strcspn(imdb, ":"), imdb);
  pthread_mutex_unlock(&regTrava);
  return 1;
}

static int lerRegistro(const char *url, char *id, size_t nId, int *poster) {
  uint32_t h = hashUrl(url);
  size_t n = strlen(url);
  int achou, slot;
  int ok = 0;
  pthread_mutex_lock(&regTrava);
  slot = regSlot(url, n, h, &achou);
  if (slot >= 0 && achou) {
    snprintf(id, nId, "%s", reg[slot].imdb); *poster = reg[slot].poster; ok = 1;
  }
  pthread_mutex_unlock(&regTrava);
  return ok;
}

int arte_reserva_url(const char *url, char *saida, size_t tam) {
  char tipo[16], id[24], api[300], caminho[128] = "";
  const char *chave, *corpo, *v;
  char *resp;
  int poster, temp = 0, ep = 0;
  if (!url || !saida || tam < 80) return 0;
  chave = desc_chave_tmdb_reserva();
  if (!chave[0]) {
    // ONCE: it is the only way to know from the log that the fallback exists and
    // cannot act (#67: "the fallback didn't help" without a line to prove it).
    static int avisou;
    if (!avisou) { avisou = 1; printf("[tex] reserva do TMDB indisponivel: sem chave do TMDB neste pacote\n"); fflush(stdout); }
    return 0;
  }
  if (lerStill(url, id, sizeof id, &temp, &ep)) return reservaStill(chave, id, temp, ep, saida, tam);
  if (lerMetahub(url, tipo, sizeof tipo, id, sizeof id)) poster = !strcmp(tipo, "poster");
  else if (lerRegistro(url, id, sizeof id, &poster)) snprintf(tipo, sizeof tipo, "%s", poster ? "poster" : "background");
  else return 0;
  snprintf(api, sizeof api,
           "https://api.themoviedb.org/3/find/%s?api_key=%s&external_source=imdb_id",
           id, chave);
  // 8 s, like the image: this runs on the decode thread and is already the
  // second request for an art that just failed.
  resp = rede_baixar(api, 8);
  if (!resp) return 0;
  corpo = resp;
  // /find always answers both vectors; the full one tells the title's type,
  // which the metahub URL does not carry.
  v = js_array(corpo, NULL, "movie_results");
  if (!v) v = js_array(corpo, NULL, "tv_results");
  if (v) js_texto(v, js_fim(v), poster ? "poster_path" : "backdrop_path",
                  caminho, sizeof caminho);
  free(resp);
  if (caminho[0] != '/') return 0;
  // w342 is what the row draws (the 288 card promotes up to 2x without loss);
  // w1280 covers the hero and the detail through the same scaled decode as the
  // card.
  snprintf(saida, tam, "https://image.tmdb.org/t/p/%s%s", poster ? "w342" : "w1280", caminho);
  printf("[tex] reserva do TMDB para %s de %s\n", tipo, id);
  fflush(stdout);
  return 1;
}

// FIRST URL OF A LIST OF Trakt IMAGES ("fanart":["media.trakt.tv/..."]).
// Short copy of trakt.c's imagemTrakt, which is static and lives in a module
// that this one cannot drag into the test without network. MEASURED on 22/09
// with curl on /search/imdb/tt0111161?extended=full,images: the block comes
// inside movie/show, the url comes WITHOUT scheme and in /medium/ (.jpg.webp —
// webp.c reads it).
static int fanartTrakt(const char *corpo, char *dst, size_t n) {
  const char *p = strstr(corpo, "\"fanart\""), *ini;
  size_t L;
  if (!p) return 0;
  p = strchr(p + 8, '[');
  if (!p) return 0;
  while (*++p && (unsigned char)*p <= ' ') { }
  if (*p != '"') return 0;               // lista vazia: nao inventar arte
  ini = ++p;
  while (*p && *p != '"') p++;
  L = (size_t)(p - ini);
  if (!L || L + 9 >= n) return 0;
  if (!strncmp(ini, "http", 4)) snprintf(dst, n, "%.*s", (int)L, ini);
  else                          snprintf(dst, n, "https://%.*s", (int)L, ini);
  return 1;
}

// RESOLVER MEMORY (22/09/2026). MEASURED on C9: resolve_ms from 408 to
// 640 ms in 12% of downloads — each virtual url paid the query to TMDB or
// Trakt, serially and inside the network thread, even when the SAME title had
// already been resolved minutes before (w1280 card and original highlight are
// the same photo; art that left RAM and disk is downloaded again). It stores
// here what the query answered:
//
//   key = "<source>/<ttNNN>", WITHOUT the size: TMDB's w1280 and original are
//         the same backdrop_path, Trakt's medium and full the same fanart. Only
//         the source and IMDb id, never an API key or header.
//   value = the backdrop_path (TMDB) or the fanart's medium url (Trakt); the
//         requested size is applied on output, as before.
//   negative = the API ANSWERED and there is no background: it is valid for
//         ARF_NEG_MS and expires, because TMDB gains art over time. Network
//         failure and a missing key are not stored — they belong to the
//         connection/package, not to the title.
//
// FIXED table of ARF_N entries in BSS (~150 KiB), no malloc: when full, the
// least recently used leaves (LRU by counter). The linear search is under a
// mutex because tex_cache's two network threads resolve at the same time; 192
// strcmp do not show up next to a trip to TMDB.
// 384 and not 192 (23/09): a TMDB title now takes up to three cells (the TMDB
// id, the default and the other backdrop), plus Apple/anime.
// 512 and not 384 (23/09, One Piece): the episode still matched by date also
// lives here, one per episode, and scrolling a 197-episode season pushed out
// the backgrounds already resolved.
#define ARF_N 512u
#define ARF_VALOR 256u
#define ARF_NEG_MS (5u * 60u * 1000u)
typedef struct {
  char chave[ARF_CHAVE];
  char valor[ARF_VALOR];    // vazio = negativa
  unsigned long long vence; // only for negative; 0 = positive, does not win
  unsigned long uso;        // 0 = livre
} ArteFonteMem;
static ArteFonteMem arfMem[ARF_N];
static unsigned long arfUso;
static pthread_mutex_t arfTrava = PTHREAD_MUTEX_INITIALIZER;

static unsigned long long relogioMonotonico(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (unsigned long long)t.tv_sec * 1000ull + (unsigned long long)(t.tv_nsec / 1000000);
}
static unsigned long long (*arfRelogio)(void) = relogioMonotonico;

void arte_fonte_cache_limpar(void) {
  pthread_mutex_lock(&arfTrava);
  memset(arfMem, 0, sizeof arfMem);
  arfUso = 0;
  pthread_mutex_unlock(&arfTrava);
}

void arte_fonte_cache_relogio(unsigned long long (*ms)(void)) {
  arfRelogio = ms ? ms : relogioMonotonico;
}

// 1 = positiva (valor copiado), -1 = negativa em vigor, 0 = nao sabe.
static int arfLer(const char *chave, char *valor, size_t n) {
  unsigned i;
  int r = 0;
  unsigned long long agora = arfRelogio();
  pthread_mutex_lock(&arfTrava);
  for (i = 0; i < ARF_N; i++) {
    ArteFonteMem *m = &arfMem[i];
    if (!m->uso || strcmp(m->chave, chave)) continue;
    if (!m->valor[0]) {
      if (agora >= m->vence) { m->uso = 0; break; }   // negativa vencida: pergunta de novo
      r = -1;
    } else {
      snprintf(valor, n, "%s", m->valor);
      r = 1;
    }
    m->uso = ++arfUso;
    break;
  }
  pthread_mutex_unlock(&arfTrava);
  return r;
}

// `valor` NULL/empty = negative. A value larger than the cell is not stored (the
// query just repeats; truncating would give a wrong url).
static void arfGravar(const char *chave, const char *valor) {
  unsigned i, alvo = 0;
  unsigned long menor = (unsigned long)-1;
  if (valor && strlen(valor) >= ARF_VALOR) return;
  pthread_mutex_lock(&arfTrava);
  for (i = 0; i < ARF_N; i++) {
    ArteFonteMem *m = &arfMem[i];
    if (m->uso && !strcmp(m->chave, chave)) { alvo = i; break; }
    if (m->uso < menor) { menor = m->uso; alvo = i; }  // livre (0) ganha de tudo
  }
  { ArteFonteMem *m = &arfMem[alvo];
    snprintf(m->chave, sizeof m->chave, "%s", chave);
    snprintf(m->valor, sizeof m->valor, "%s", valor ? valor : "");
    m->vence = (valor && valor[0]) ? 0 : arfRelogio() + ARF_NEG_MS;
    m->uso = ++arfUso; }
  pthread_mutex_unlock(&arfTrava);
}

// THE REQUEST FOR A VIRTUAL URL, already parsed:
//   <source>/<size>/<id>[/<rest>]
// `resto` depends on the source (artereserva.h): the TMDB id ("m278"/"t1399") in
// tmdb/tmdbalt, and type/year/title in apple and anime.
typedef struct {
  char fonte[10], tamanho[12], id[40];
  char tipoTmdb;          // 'm' filme, 't' serie, 0 = nao veio
  long tmdbId;
  int serie, ano;
  char titulo[200];
} ArfPedido;

static int (*arfApple)(const char *imdb, const char *titulo, int ano, int serie,
                       char *modelo, size_t n);
void arte_fonte_definir_apple(int (*buscar)(const char *imdb, const char *titulo,
                                            int ano, int serie, char *modelo, size_t n)) {
  arfApple = buscar;
}

static int idValido(const char *fonte, const char *id) {
  if (!strncmp(id, "tt", 2) && id[2] >= '0' && id[2] <= '9') return 1;
  if (strcmp(fonte, "anime")) return 0;
  return !strncmp(id, "kitsu:", 6) || !strncmp(id, "mal:", 4) || !strncmp(id, "anilist:", 8);
}

// 1 = parsed; 0 = not virtual; -1 = malformed virtual.
static int lerPedido(const char *url, ArfPedido *p) {
  static const char PRE[] = ARTE_VIRTUAL_PREFIXO;
  const char *s, *b;
  size_t n;
  if (!url || strncmp(url, PRE, sizeof PRE - 1)) return 0;
  memset(p, 0, sizeof *p);
  s = url + sizeof PRE - 1;
  // fonte
  b = strchr(s, '/'); if (!b || (n = (size_t)(b - s)) == 0 || n >= sizeof p->fonte) return -1;
  memcpy(p->fonte, s, n); s = b + 1;
  b = strchr(s, '/'); if (!b || (n = (size_t)(b - s)) == 0 || n >= sizeof p->tamanho) return -1;
  memcpy(p->tamanho, s, n); s = b + 1;
  b = strchr(s, '/'); n = b ? (size_t)(b - s) : strlen(s);
  if (!n || n >= sizeof p->id) return -1;
  memcpy(p->id, s, n);
  s = b ? b + 1 : s + n;
  if (!idValido(p->fonte, p->id)) return -1;
  if (!strcmp(p->fonte, "tmdb") || !strcmp(p->fonte, "tmdbalt")) {
    if ((*s == 'm' || *s == 't') && s[1] >= '0' && s[1] <= '9') {
      p->tipoTmdb = *s; p->tmdbId = atol(s + 1); p->serie = *s == 't';
    }
  } else if (!strcmp(p->fonte, "apple") || !strcmp(p->fonte, "anime")) {
    if (*s == 'm' || *s == 's') { p->serie = *s == 's'; s++; }
    if (*s == '/') s++;
    p->ano = atoi(s);
    b = strchr(s, '/');
    if (b) af_decodificar(b + 1, p->titulo, sizeof p->titulo);
    if (!strcmp(p->fonte, "apple") && (!p->titulo[0] || p->ano <= 0)) return -1;
  }
#ifdef __EMSCRIPTEN__
  // Samsung: never the 3840 background (fundoOriginal() in artehero.c). The
  // virtual url is already born small there; this is the second lock, for a url
  // saved by another build or assembled by another path.
  if (!strcmp(p->tamanho, "original")) snprintf(p->tamanho, sizeof p->tamanho, "w1280");
  if (!strcmp(p->tamanho, "full") && !strcmp(p->fonte, "trakt"))
    snprintf(p->tamanho, sizeof p->tamanho, "medium");
#endif
  if (!strcmp(p->fonte, "tmdb") || !strcmp(p->fonte, "tmdbalt")) {
    if (strcmp(p->tamanho, "w780") && strcmp(p->tamanho, "w1280") && strcmp(p->tamanho, "original")) return -1;
  } else if (!strcmp(p->fonte, "trakt")) {
    if (strcmp(p->tamanho, "medium") && strcmp(p->tamanho, "full")) return -1;
  } else if (!strcmp(p->fonte, "apple")) {
    if (strcmp(p->tamanho, "1920") && strcmp(p->tamanho, "1280")) return -1;
  } else if (!strcmp(p->fonte, "anime")) {
    // Kitsu's wide strip always uses the large size.
  } else return -1;
  return 1;
}

// TMDB. `alt` 0 = the default backdrop_path, 1 = the OTHER backdrop (/images).
//
// WITH THE TMDB ID (Cinemeta sends `moviedb_id` in the catalog: 49 of 49 movies
// and 49 of 50 series at the top on 23/09, and the id matches the /find one in
// the 29 checked) there is no /find: ONE request,
// /{movie|tv}/{id}?append_to_response=images&include_image_language=null,en,
// answers the default and the other at once and fills both memory cells.
// Without the id, the usual /find (and it already brings the default); the other
// needs one more /images.
static int consultarTmdb(ArfPedido *p, int alt, char *valor, size_t n) {
  char api[400], chaveMem[ARF_CHAVE], padrao[160] = "", outro[160] = "", tid[24];
  const char *chave = desc_chave_tmdb_reserva(), *v;
  char *resp;
  char tipo = p->tipoTmdb;
  long id = p->tmdbId;
  if (!chave[0]) return -2;
  snprintf(chaveMem, sizeof chaveMem, "tmdbid/%s", p->id);
  if (id <= 0 && arfLer(chaveMem, tid, sizeof tid) > 0 && (tid[0] == 'm' || tid[0] == 't')) {
    tipo = tid[0]; id = atol(tid + 1);
  }
  if (id <= 0) {
    long achado = 0;
    snprintf(api, sizeof api,
             "https://api.themoviedb.org/3/find/%s?api_key=%s&external_source=imdb_id",
             p->id, chave);
    resp = rede_baixar(api, 8);
    if (!resp) return -2;
    v = js_array(resp, NULL, "movie_results");
    tipo = 'm';
    if (!v) { v = js_array(resp, NULL, "tv_results"); tipo = 't'; }
    if (v) {
      js_texto(v, js_fim(v), "backdrop_path", padrao, sizeof padrao);
      achado = (long)js_num(v, js_fim(v), "id", 0.0);
    }
    free(resp);
    if (achado > 0) {
      snprintf(tid, sizeof tid, "%c%ld", tipo, achado);
      arfGravar(chaveMem, tid);
      id = achado;
    }
    snprintf(chaveMem, sizeof chaveMem, "tmdb/%s", p->id);
    arfGravar(chaveMem, padrao[0] == '/' ? padrao : NULL);
    if (!alt) {
      if (padrao[0] != '/') return -1;
      snprintf(valor, n, "%s", padrao);
      return 1;
    }
    if (id <= 0) {
      // TMDB does not know the title: the negative applies to the other one too
      // (arte_fonte_resolver does not store the tmdb cells on its own).
      snprintf(chaveMem, sizeof chaveMem, "tmdbalt/%s", p->id);
      arfGravar(chaveMem, NULL);
      return -1;
    }
    snprintf(api, sizeof api,
             "https://api.themoviedb.org/3/%s/%ld/images?include_image_language=null,en&api_key=%s",
             tipo == 't' ? "tv" : "movie", id, chave);
  } else {
    snprintf(api, sizeof api,
             "https://api.themoviedb.org/3/%s/%ld?append_to_response=images&include_image_language=null,en&api_key=%s",
             tipo == 't' ? "tv" : "movie", id, chave);
  }
  resp = rede_baixar(api, 8);
  if (!resp) return -2;
  // The other excludes the default that /find gave, even when only /images
  // came (no backdrop_path at the root).
  { char padraoResp[160];
    af_tmdb_fundos(resp, padrao, padraoResp, sizeof padraoResp, outro, sizeof outro);
    if (padraoResp[0] == '/') snprintf(padrao, sizeof padrao, "%s", padraoResp); }
  free(resp);
  if (padrao[0] == '/') {
    snprintf(chaveMem, sizeof chaveMem, "tmdb/%s", p->id);
    arfGravar(chaveMem, padrao);
  }
  snprintf(chaveMem, sizeof chaveMem, "tmdbalt/%s", p->id);
  arfGravar(chaveMem, outro[0] == '/' ? outro : NULL);
  { const char *r = alt ? outro : padrao;
    if (r[0] != '/') return -1;
    snprintf(valor, n, "%s", r); }
  return 1;
}

static int consultarTrakt(ArfPedido *p, char *valor, size_t n) {
  // The app's PUBLIC key, no token: the lookup by id does not need a linked
  // account, and Trakt's background cannot depend on login.
  const char *cab[4];
  char chave[160], api[200];
  char *resp;
  int ok;
  if (!trakt_cabecalhos_publicos(cab, chave, sizeof chave)) return -2;
  snprintf(api, sizeof api,
           "https://api.trakt.tv/search/imdb/%s?type=movie,show&extended=full,images", p->id);
  resp = rede_baixar_com(api, 8, cab);
  if (!resp) return -2;
  ok = fanartTrakt(resp, valor, n);
  free(resp);
  return ok ? 1 : -1;
}

// Anime: its own id (kitsu:/mal:/anilist:, as the anime addons send) or a
// search by title+year for a Cinemeta tt. Kitsu first (the large strip is
// 3360 px), AniList if Kitsu does not have it.
static int anilist(const char *consulta, int ano, char *valor, size_t n) {
  static const char *const CAB[] = { "Content-Type: application/json", "Accept: application/json", NULL };
  char *resp = rede_postar("https://graphql.anilist.co", 8, CAB, consulta);
  int ok;
  if (!resp) return -2;
  ok = af_anilist_banner(resp, ano, valor, n);
  free(resp);
  return ok ? 1 : -1;
}
static int consultarAnime(ArfPedido *p, char *valor, size_t n) {
  char api[600], enc[400];
  char *resp;
  int ok;
  if (!strncmp(p->id, "kitsu:", 6)) {
    snprintf(api, sizeof api,
             "https://kitsu.io/api/edge/anime/%ld?fields[anime]=coverImage,subtype,startDate",
             atol(p->id + 6));
    resp = rede_baixar(api, 8);
    if (!resp) return -2;
    ok = af_kitsu_capa(resp, 0, p->serie, valor, n);
    free(resp);
    return ok ? 1 : -1;
  }
  if (!strncmp(p->id, "mal:", 4) || !strncmp(p->id, "anilist:", 8)) {
    int mal = p->id[0] == 'm';
    snprintf(api, sizeof api,
             "{\"query\":\"query{Media(%s:%ld,type:ANIME){bannerImage startDate{year}}}\"}",
             mal ? "idMal" : "id", atol(strchr(p->id, ':') + 1));
    return anilist(api, 0, valor, n);
  }
  if (!p->titulo[0]) return -1;
  af_codificar(p->titulo, enc, sizeof enc);
  snprintf(api, sizeof api,
           "https://kitsu.io/api/edge/anime?filter[text]=%s&page[limit]=5"
           "&fields[anime]=coverImage,subtype,startDate", enc);
  resp = rede_baixar(api, 8);
  if (resp) {
    ok = af_kitsu_capa(resp, p->ano, p->serie, valor, n);
    free(resp);
    if (ok) return 1;
  }
  { char tit[200]; size_t i, k = 0;
    // The title goes INSIDE a JSON string: quotes and backslash are dropped.
    for (i = 0; p->titulo[i] && k + 1 < sizeof tit; i++)
      if (p->titulo[i] != '"' && p->titulo[i] != '\\') tit[k++] = p->titulo[i];
    tit[k] = 0;
    snprintf(api, sizeof api,
             "{\"query\":\"query($s:String){Media(search:$s,type:ANIME){bannerImage startDate{year}}}\","
             "\"variables\":{\"s\":\"%s\"}}", tit); }
  return anilist(api, p->ano, valor, n);
}

static int consultarApple(ArfPedido *p, char *valor, size_t n) {
  int r;
  if (!arfApple) return -2;
  r = arfApple(p->id, p->titulo, p->ano, p->serie, valor, n);
  return r > 0 ? 1 : r == 0 ? -1 : -2;
}

// The real trip. 1 = `valor` filled; -1 = the API answered with no background
// (becomes a negative); -2 = could not ask (no key, network).
static int arfConsultar(ArfPedido *p, char *valor, size_t n) {
  if (!strcmp(p->fonte, "tmdb"))    return consultarTmdb(p, 0, valor, n);
  if (!strcmp(p->fonte, "tmdbalt")) return consultarTmdb(p, 1, valor, n);
  if (!strcmp(p->fonte, "trakt"))   return consultarTrakt(p, valor, n);
  if (!strcmp(p->fonte, "apple"))   return consultarApple(p, valor, n);
  if (!strcmp(p->fonte, "anime"))   return consultarAnime(p, valor, n);
  return -2;
}

// From the stored response to the url that gets downloaded, at the requested
// size.
static int montarFinal(const ArfPedido *p, const char *valor, char *saida, size_t tam) {
  if (!strcmp(p->fonte, "tmdb") || !strcmp(p->fonte, "tmdbalt")) {
    snprintf(saida, tam, "https://image.tmdb.org/t/p/%s%s", p->tamanho, valor);
    return 1;
  }
  if (!strcmp(p->fonte, "apple"))
    return af_apple_tamanho(valor, atoi(p->tamanho), saida, tam);
  if (!strcmp(p->fonte, "trakt")) {
    const char *m = strstr(valor, "/medium/");
    if (m && !strcmp(p->tamanho, "full") && strlen(valor) + 2 < tam)
      snprintf(saida, tam, "%.*s/full/%s", (int)(m - valor), valor, m + 8);
    else snprintf(saida, tam, "%s", valor);
    return 1;
  }
  snprintf(saida, tam, "%s", valor);
  return 1;
}

int arte_fonte_resolver(const char *url, char *saida, size_t tam) {
  ArfPedido p;
  char chave[ARF_CHAVE], valor[400];
  int r = lerPedido(url, &p);
  if (r == 0) return 0;
  if (r < 0 || !saida || tam < 80) return -1;
  snprintf(chave, sizeof chave, "%s/%s", p.fonte, p.id);
  r = arfLer(chave, valor, sizeof valor);
  if (r < 0) return -1;
  if (r == 0) {
    r = arfConsultar(&p, valor, sizeof valor);
    if (r == -2) return -1;
    // tmdb already stores both cells (default and other) on its own.
    if (strcmp(p.fonte, "tmdb") && strcmp(p.fonte, "tmdbalt")) arfGravar(chave, r > 0 ? valor : NULL);
    if (r < 0) return -1;
    printf("[tex] fundo %s de %s: %.90s\n", p.fonte, p.id, valor);
    fflush(stdout);
  }
  return montarFinal(&p, valor, saida, tam) ? 1 : -1;
}

int arte_fonte_resolvida(const char *url, char *saida, size_t tam) {
  ArfPedido p;
  char chave[ARF_CHAVE], valor[400];
  if (lerPedido(url, &p) != 1 || !saida || tam < 80) return 0;
  snprintf(chave, sizeof chave, "%s/%s", p.fonte, p.id);
  if (arfLer(chave, valor, sizeof valor) <= 0) return 0;
  return montarFinal(&p, valor, saida, tam);
}

// SIGNATURE OF THE DOWNLOADED BYTES: url -> (FNV-1a 64 of the body, size). It
// serves for "the chosen source returned the SAME image as the card" when the
// urls differ but the file is the same (the Cinemeta catalog and the metahub by
// id are the SAME file, 1763947 bytes in both in report 1669). It does NOT catch
// the same photo re-encoded (metahub x TMDB, see af_tmdb_fundos): that needs the
// decoded image. Fixed table with LRU, like the resolver's memory.
#define ARB_N 256u
typedef struct {
  uint32_t hUrl;
  uint64_t hBytes;
  long n;
  unsigned long uso;
} ArteBytes;
static ArteBytes arb[ARB_N];
static unsigned long arbUso;
static pthread_mutex_t arbTrava = PTHREAD_MUTEX_INITIALIZER;

// Only the first 256 KiB go into the hash (the whole size is compared
// separately): a 1.7 MB background would cost a few ms of the TV's CPU on every
// download, and two different JPEGs with the same size and the same initial
// 256 KiB do not show up in practice.
uint64_t arte_bytes_hash(const void *b, long n) {
  const unsigned char *p = (const unsigned char *)b;
  uint64_t h = 1469598103934665603ull;
  long i, lim = n < 262144L ? n : 262144L;
  for (i = 0; p && i < lim; i++) { h ^= p[i]; h *= 1099511628211ull; }
  return h;
}

void arte_bytes_registrar(const char *url, const void *b, long n) {
  uint32_t h;
  unsigned i, alvo = 0;
  unsigned long menor = (unsigned long)-1;
  uint64_t hb;
  if (!url || !url[0] || !b || n <= 0) return;
  h = hashUrl(url);
  hb = arte_bytes_hash(b, n);
  pthread_mutex_lock(&arbTrava);
  for (i = 0; i < ARB_N; i++) {
    if (arb[i].uso && arb[i].hUrl == h) { alvo = i; break; }
    if (arb[i].uso < menor) { menor = arb[i].uso; alvo = i; }
  }
  arb[alvo].hUrl = h; arb[alvo].hBytes = hb; arb[alvo].n = n; arb[alvo].uso = ++arbUso;
  pthread_mutex_unlock(&arbTrava);
}

static int arbLer(const char *url, uint64_t *hb, long *n) {
  uint32_t h = hashUrl(url);
  unsigned i;
  int ok = 0;
  pthread_mutex_lock(&arbTrava);
  for (i = 0; i < ARB_N; i++)
    if (arb[i].uso && arb[i].hUrl == h) { *hb = arb[i].hBytes; *n = arb[i].n; ok = 1; break; }
  pthread_mutex_unlock(&arbTrava);
  return ok;
}

int arte_mesma_imagem(const char *a, const char *b) {
  char ra[600], rb[600];
  uint64_t ha, hb;
  long na, nb;
  if (!a || !b || !a[0] || !b[0]) return 0;
  if (arte_fonte_resolvida(a, ra, sizeof ra)) a = ra;
  if (arte_fonte_resolvida(b, rb, sizeof rb)) b = rb;
  if (!strcmp(a, b)) return 1;
  if (arbLer(a, &ha, &na) && arbLer(b, &hb, &nb)) return na == nb && ha == hb;
  return 0;
}
