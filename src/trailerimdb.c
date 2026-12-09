#include "trailerimdb.h"
#include "trailerapple.h"
#include "rede.h"
#include "js.h"
#include "dados.h"
#include "ajustes.h"
#include "descoberta.h"
#include <SDL2/SDL.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include <sys/stat.h>

#ifndef NV_REC_URL
#define NV_REC_URL ""
#endif

#define TR_MAX 32
// Up to four definitions per title (IMDb serves 1080p, 720p, 480p and SD); the
// reader picks by the Settings ceiling.
#define DEF_MAX 4
typedef struct {
  char imdb[24];       // "tt..." or "tmdb:<n>" (TMDB-keyed cards, resolved in buscar)
  int  n;
  int  alt[DEF_MAX];
  char url[DEF_MAX][1024];
  char nome[64];
  char motivo[64];    // why there's no trailer, for the on-screen notice (not on disk)
  long expira;        // epoch; 0 = sem trailer (resposta negativa)
  int  emVoo, respondeu;
} Entrada;
static Entrada tab[TR_MAX];
static int nTab, prox;
static SDL_mutex *mtx;

static time_t esfriarAte;   // no new lookup before this (see buscar)
static char ultimaFalha[48];   // the failed lookup that started the pause (notice)
static void trancar(void)   { if (!mtx) mtx = SDL_CreateMutex(); SDL_LockMutex(mtx); }
static void destrancar(void){ SDL_UnlockMutex(mtx); }

static Entrada *achar(const char *imdb) {
  int i;
  for (i = 0; i < nTab; i++) if (!strcmp(tab[i].imdb, imdb)) return &tab[i];
  return NULL;
}
static Entrada *reservar(const char *imdb) {
  Entrada *e = achar(imdb);
  if (e) return e;
  if (nTab < TR_MAX) e = &tab[nTab++];
  else { e = &tab[prox]; prox = (prox + 1) % TR_MAX; }
  memset(e, 0, sizeof *e);
  snprintf(e->imdb, sizeof e->imdb, "%s", imdb);
  return e;
}

// "Expires=1790035589" dentro da URL assinada.
static long expiraDe(const char *url) {
  const char *p = strstr(url, "Expires=");
  return p ? atol(p + 8) : 0;
}

static void caminhoDisco(const char *imdb, char *dst, unsigned tam) {
  char pasta[512];
  dst[0] = 0;
  if (!dados_caminho(pasta, sizeof pasta, "trailer")) return;
  mkdir(pasta, 0755);
  snprintf(dst, tam, "%s/%s", pasta, imdb);
}

// Format: line 1 "expires name", then one "height url" line per definition.
static int lerDisco(Entrada *e) {
  char c[600], linha[1200];
  FILE *f;
  caminhoDisco(e->imdb, c, sizeof c);
  if (!c[0] || !(f = fopen(c, "r"))) return 0;
  if (!fgets(linha, sizeof linha, f)) { fclose(f); return 0; }
  linha[strcspn(linha, "\r\n")] = 0;
  e->expira = atol(linha);
  { const char *sp = strchr(linha, ' ');
    snprintf(e->nome, sizeof e->nome, "%s", sp ? sp + 1 : ""); }
  e->n = 0;
  while (e->n < DEF_MAX && fgets(linha, sizeof linha, f)) {
    const char *sp;
    linha[strcspn(linha, "\r\n")] = 0;
    sp = strchr(linha, ' ');
    if (!sp || atoi(linha) <= 0) continue;
    e->alt[e->n] = atoi(linha);
    snprintf(e->url[e->n], sizeof e->url[e->n], "%s", sp + 1);
    e->n++;
  }
  fclose(f);
  return 1;
}
static void gravarDisco(const Entrada *e) {
  char c[600];
  FILE *f;
  int i;
  caminhoDisco(e->imdb, c, sizeof c);
  if (!c[0] || !(f = fopen(c, "w"))) return;
  fprintf(f, "%ld %s\n", e->expira, e->nome);
  for (i = 0; i < e->n; i++) fprintf(f, "%d %s\n", e->alt[i], e->url[i]);
  fclose(f);
  dados_marcar_sujo(1);   // IDBFS (Samsung): cache re-obtivel, descarga leve
}

static int valido(const Entrada *e) {
  // One hour of slack: the URL must not expire in the middle of the trailer.
  return e->respondeu && e->expira > (long)time(NULL) + 3600;
}

// Collects all the MP4s from playbackURLs (one URL per definition) into `e`, in
// descending order of height. Returns the largest height, 0 with no MP4.
// THE TRAILER, NOT JUST THE FIRST VIDEO (Roro, 09/12: Spider-Man: Beyond the
// Spider-Verse had no trailer although one is out). primaryVideos(first:1)
// is often a clip, teaser or featurette, or one without MP4s. Now six come
// back: the first whose name says "Trailer" and has MP4s wins, else the first
// with MP4s.
static int escolherNo(const char *no, const char *fim, Entrada *e);
static int escolher(const char *json, Entrada *e) {
  const char *fimTudo = json + strlen(json);
  const char *no = strstr(json, "\"node\""), *prox;
  Entrada melhor;
  int achouTrailer = 0, achou = 0;
  memset(&melhor, 0, sizeof melhor);
  for (; no; no = prox) {
    const char *fim;
    prox = strstr(no + 6, "\"node\"");
    fim = prox ? prox : fimTudo;
    {
      Entrada t;
      memset(&t, 0, sizeof t);
      if (!escolherNo(no, fim, &t)) continue;
      { char baixo[160]; int i;
        for (i = 0; t.nome[i] && i < (int)sizeof baixo - 1; i++) baixo[i] = (char)tolower((unsigned char)t.nome[i]);
        baixo[i] = 0;
        if (strstr(baixo, "trailer") && !achouTrailer) { melhor = t; achouTrailer = achou = 1; break; } }
      if (!achou) { melhor = t; achou = 1; }
    }
  }
  if (!achou) { e->n = 0; return 0; }
  memcpy(e->nome, melhor.nome, sizeof e->nome);
  e->n = melhor.n;
  memcpy(e->alt, melhor.alt, sizeof e->alt);
  memcpy(e->url, melhor.url, sizeof e->url);
  return e->n ? e->alt[0] : 0;
}
static int escolherNo(const char *no, const char *fim, Entrada *e) {
  const char *p;
  e->n = 0;
  if (!no) return 0;
  { const char *n2 = strstr(no, "\"name\"");
    if (n2 && n2 < fim) js_texto(n2, fim, "value", e->nome, sizeof e->nome); }
  p = js_array(no, fim, "playbackURLs");
  for (; p; p = js_prox(js_fim(p))) {
    const char *pe = js_fim(p);
    char mime[16], def[16], u[1024];
    int alt, i, j;
    js_texto(p, pe, "videoMimeType", mime, sizeof mime);
    js_texto(p, pe, "videoDefinition", def, sizeof def);
    if (strcmp(mime, "MP4")) continue;
    // "DEF_1080p", "DEF_720p", "DEF_480p"; "DEF_SD" conta como 360.
    alt = !strcmp(def, "DEF_SD") ? 360 : atoi(def + (strncmp(def, "DEF_", 4) ? 0 : 4));
    if (alt <= 0) continue;
    if (!js_texto(p, pe, "url", u, sizeof u)) continue;
    for (i = 0; i < e->n && e->alt[i] > alt; i++) ;
    if (i < e->n && e->alt[i] == alt) continue;
    if (e->n >= DEF_MAX) { if (i >= DEF_MAX) continue; e->n = DEF_MAX - 1; }
    for (j = e->n; j > i; j--) { e->alt[j] = e->alt[j - 1]; memcpy(e->url[j], e->url[j - 1], sizeof e->url[j]); }
    e->alt[i] = alt;
    snprintf(e->url[i], sizeof e->url[i], "%s", u);
    e->n++;
  }
  return e->n ? e->alt[0] : 0;
}

// TMDB-KEYED CARDS (Roro, 09/12: Spider-Man: Beyond the Spider-Verse had no
// trailer). Discover, TMDB addon rows and TMDB search results key their cards
// "tmdb:<n>", and the IMDb question needs the tt id, so those titles never asked
// IMDb at all. The thread first asks TMDB for the title's imdb_id (movie or tv
// by the card's type; unknown type tries movie, then tv). Writes "" when TMDB
// has none yet, -1 when there was no answer.
static int imdbDoTmdb(const char *id, int serie, char *tt, size_t n) {
  const char *chave = desc_chave_tmdb_reserva();
  long num = atol(id + 5 + (id[5] == 'm' || id[5] == 't'));
  int k, semResposta = 0;
  tt[0] = 0;
  if (id[5] == 'm') serie = 0;
  else if (id[5] == 't') serie = 1;
  if (!chave || !chave[0] || num <= 0) return 0;
  for (k = 0; k < 2; k++) {
    int s = serie < 0 ? k : serie;
    char url[300], *corpo;
    if (serie >= 0 && k) break;
    snprintf(url, sizeof url, "https://api.themoviedb.org/3/%s/%ld/external_ids?api_key=%s",
             s ? "tv" : "movie", num, chave);
    corpo = rede_baixar(url, 15);
    if (!corpo) { semResposta = 1; continue; }
    js_texto_raiz(corpo, "imdb_id", tt, n);
    free(corpo);
    if (!strncmp(tt, "tt", 2)) return 1;
    tt[0] = 0;
  }
  return semResposta ? -1 : 0;
}

// What the answer held, for the notice: how many videos and which formats.
static void contarVideos(const char *json, int *nos, int *mp4, int *outros) {
  const char *p;
  *nos = *mp4 = *outros = 0;
  for (p = strstr(json, "\"node\""); p; p = strstr(p + 6, "\"node\"")) (*nos)++;
  for (p = strstr(json, "\"videoMimeType\""); p; p = strstr(p + 15, "\"videoMimeType\"")) {
    if (!strncmp(p + 15, ":\"MP4\"", 7)) (*mp4)++; else (*outros)++;
  }
}

// ---------------------------------------------------------------------------
// iTunes preview, the in-app source after IMDb (Roro, 09/12: "it's nicer if
// trailers play inside the app"). IMDb answers 403 to the TV on every door, so
// titles Apple TV doesn't list went straight to the YouTube hand-off. Apple's
// public iTunes Search API lists most films sold or rented on iTunes with a
// "previewUrl": the studio trailer as a plain H.264 .m4v on Apple's CDN, which
// uMS plays like the IMDb MP4s (sound in the same file, muted by volume).
// The question needs the title and year, which come from TMDB (find by the tt
// id, or the movie/tv record for a tmdb: id). Series ask for tvSeason entries
// of the show's name.
static int imdbBarrado;   // IMDb refused this run with 403: don't knock again

static void codificarUrl(const char *s, char *d, size_t n) {
  static const char hex[] = "0123456789ABCDEF";
  size_t k = 0;
  for (; *s && k + 4 < n; s++) {
    unsigned char c = (unsigned char)*s;
    if (isalnum(c) || c == '-' || c == '_' || c == '.') d[k++] = (char)c;
    else if (c == ' ') d[k++] = '+';
    else { d[k++] = '%'; d[k++] = hex[c >> 4]; d[k++] = hex[c & 15]; }
  }
  d[k] = 0;
}
// Lower-case letters and digits only, "&" read as "and": "Spider-Man: Across
// the Spider-Verse" and "Spider-Man Across The Spider Verse" compare equal.
static void normalizar(const char *s, char *d, size_t n) {
  size_t k = 0;
  for (; *s && k + 4 < n; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '&') { d[k++] = 'a'; d[k++] = 'n'; d[k++] = 'd'; }
    else if (c >= 0x80) d[k++] = (char)c;
    else if (isalnum(c)) d[k++] = (char)tolower(c);
  }
  d[k] = 0;
}

// Title, year and kind from TMDB. 1 found, 0 none, -1 no answer.
static int tituloTmdb(const char *id, const char *tt, int serie, char *titulo, size_t n, int *ano, int *ehSerie) {
  const char *chave = desc_chave_tmdb_reserva();
  char url[320], data[16] = "";
  char *corpo;
  int k;
  titulo[0] = 0; *ano = 0; *ehSerie = 0;
  if (!chave || !chave[0]) return 0;
  if (!strncmp(id, "tmdb:", 5)) {
    long num = atol(id + 5 + (id[5] == 'm' || id[5] == 't'));
    if (id[5] == 'm') serie = 0; else if (id[5] == 't') serie = 1;
    for (k = 0; k < 2; k++) {
      int s = serie < 0 ? k : serie;
      if (serie >= 0 && k) break;
      snprintf(url, sizeof url, "https://api.themoviedb.org/3/%s/%ld?api_key=%s", s ? "tv" : "movie", num, chave);
      if (!(corpo = rede_baixar(url, 15))) return -1;
      js_texto_raiz(corpo, s ? "name" : "title", titulo, n);
      js_texto_raiz(corpo, s ? "first_air_date" : "release_date", data, sizeof data);
      free(corpo);
      if (titulo[0]) { *ano = atoi(data); *ehSerie = s; return 1; }
    }
    return 0;
  }
  snprintf(url, sizeof url, "https://api.themoviedb.org/3/find/%s?api_key=%s&external_source=imdb_id", tt, chave);
  if (!(corpo = rede_baixar(url, 15))) return -1;
  for (k = 0; k < 2 && !titulo[0]; k++) {
    int s = serie == 1 ? !k : k;
    const char *fimC = corpo + strlen(corpo);
    const char *el = js_array(corpo, fimC, s ? "tv_results" : "movie_results");
    const char *fe = el && *el == '{' ? js_fim(el) : NULL;
    if (!fe) continue;
    js_texto(el, fe, s ? "name" : "title", titulo, n);
    js_texto(el, fe, s ? "first_air_date" : "release_date", data, sizeof data);
    if (titulo[0]) { *ano = atoi(data); *ehSerie = s; }
  }
  free(corpo);
  return titulo[0] ? 1 : 0;
}

// Height from Apple's file name: "...640x352.h264lc.U.p.m4v" -> 352.
static int alturaDe(const char *url) {
  const char *p;
  int alt = 0;
  for (p = url; (p = strchr(p, 'x')) != NULL; p++) {
    const char *q = p - 1;
    int a = 0;
    if (q < url || !isdigit((unsigned char)*q) || !isdigit((unsigned char)p[1])) continue;
    a = atoi(p + 1);
    if (a >= 144 && a <= 2160) alt = a;
  }
  return alt ? alt : 360;
}

// Fills e with the iTunes preview. 1 found, 0 none, -1 no answer.
static int buscarItunes(const char *id, const char *tt, int serie, Entrada *e, char *motivo, size_t nm) {
  char titulo[160], alvo[160], termo[400], url[600];
  int ano = 0, ehSerie = 0, r, melhor = -1, anoMelhor = 0;
  char *corpo;
  const char *el, *fimC;
  r = tituloTmdb(id, tt, serie, titulo, sizeof titulo, &ano, &ehSerie);
  if (r <= 0) { snprintf(motivo, nm, "%s", r < 0 ? "TMDB no answer" : "title not on TMDB"); return r; }
  normalizar(titulo, alvo, sizeof alvo);
  codificarUrl(titulo, termo, sizeof termo);
  snprintf(url, sizeof url, ehSerie
    ? "https://itunes.apple.com/search?term=%s&media=tvShow&entity=tvSeason&country=US&limit=25"
    : "https://itunes.apple.com/search?term=%s&media=movie&entity=movie&country=US&limit=25", termo);
  corpo = rede_baixar(url, 15);
  printf("[trailer] itunes %s: \"%s\" (%d, %s) -> %s\n", id, titulo, ano, ehSerie ? "serie" : "filme", corpo ? "resposta" : "sem resposta");
  if (!corpo) { snprintf(motivo, nm, "no answer"); return -1; }
  fimC = corpo + strlen(corpo);
  // Best match: same normalized name; for films the year closest to TMDB's
  // (within one year: iTunes dates the US release, TMDB the first one).
  for (el = js_array(corpo, fimC, "results"); el && *el == '{'; el = js_prox(js_fim(el))) {
    const char *fe = js_fim(el);
    char nome[200], nn[200], prev[1024], data[16] = "";
    int dif;
    if (!fe) break;
    prev[0] = 0;
    js_texto(el, fe, "previewUrl", prev, sizeof prev);
    js_texto(el, fe, ehSerie ? "artistName" : "trackName", nome, sizeof nome);
    js_texto(el, fe, "releaseDate", data, sizeof data);
    normalizar(nome, nn, sizeof nn);
    if (!prev[0] || strcmp(nn, alvo)) continue;
    dif = ano && atoi(data) ? abs(atoi(data) - ano) : 0;
    if (!ehSerie && dif > 1) continue;
    // Films: the year closest to TMDB's. Series: the newest season.
    if (melhor < 0 || (ehSerie ? atoi(data) > anoMelhor : dif < melhor)) {
      melhor = dif; anoMelhor = atoi(data);
      e->n = 1;
      e->alt[0] = alturaDe(prev);
      snprintf(e->url[0], sizeof e->url[0], "%s", prev);
    }
  }
  free(corpo);
  printf("[trailer] itunes %s: %s\n", id, e->n ? e->url[0] : "nenhum");
  fflush(stdout);
  snprintf(motivo, nm, "%s", e->n ? "found" : "not in iTunes");
  return e->n ? 1 : 0;
}

static void *buscar(void *arg) {
  char imdb[24], tt[24], motivo[64] = "";
  int stGet = 0, stPost = 0;
  char consulta[512];
  char *corpo;
  Entrada lida;
  static const char *const cabs[] = {
    "Accept: application/json",
    "Content-Type: application/json",
    "Referer: https://www.imdb.com/",
    NULL };
  Entrada *e;
  int serie = ((const char *)arg)[0] - '1';   // '0' unknown, '1' movie, '2' series
  snprintf(imdb, sizeof imdb, "%s", (const char *)arg + 1);
  free(arg);
  snprintf(tt, sizeof tt, "%s", imdb);
  if (!strncmp(imdb, "tmdb:", 5)) {
    int r = imdbDoTmdb(imdb, serie, tt, sizeof tt);
    printf("[trailer] imdb %s: tmdb -> %s\n", imdb, r > 0 ? tt : r < 0 ? "sem resposta" : "sem imdb_id");
    fflush(stdout);
#ifndef __EMSCRIPTEN__
    if (r == 0) {   // no IMDb id yet: the title can still be on iTunes
      char mi[40] = "";
      memset(&lida, 0, sizeof lida);
      snprintf(lida.nome, sizeof lida.nome, "Trailer");
      if (buscarItunes(imdb, tt, serie, &lida, mi, sizeof mi) > 0) {
        trancar();
        e = reservar(imdb);
        e->emVoo = 0; e->respondeu = 1; e->n = lida.n;
        memcpy(e->alt, lida.alt, sizeof e->alt);
        memcpy(e->url, lida.url, sizeof e->url);
        snprintf(e->nome, sizeof e->nome, "%s", lida.nome);
        snprintf(e->motivo, sizeof e->motivo, "iTunes: found");
        e->expira = (long)time(NULL) + 7 * 86400;
        gravarDisco(e);
        destrancar();
        return NULL;
      }
    }
#endif
    if (r <= 0) {
      trancar();
      Entrada *e = reservar(imdb);
      e->emVoo = 0; e->respondeu = 1; e->n = 0;
      snprintf(e->motivo, sizeof e->motivo, "%s", r < 0 ? "TMDB no answer" : "TMDB has no IMDb id");
      // No imdb id yet (a new title): ask again in a day. No answer: not kept.
      e->expira = r < 0 ? 0 : (long)time(NULL) + 86400;
      if (r == 0) gravarDisco(e);
      else { esfriarAte = time(NULL) + 60; snprintf(ultimaFalha, sizeof ultimaFalha, "%s", e->motivo); }
      destrancar();
      return NULL;
    }
  }
  // %7B = {  %22 = "  %28 = (  %29 = )  %3A = :  %7D = }
  snprintf(consulta, sizeof consulta,
    "https://api.graphql.imdb.com/?query=%%7Btitle%%28id%%3A%%22%s%%22%%29%%7BprimaryVideos%%28first%%3A6%%29%%7Bedges%%7Bnode%%7Bname%%7Bvalue%%7DplaybackURLs%%7Burl%%20videoMimeType%%20videoDefinition%%7D%%7D%%7D%%7D%%7D%%7D",
    tt);
#ifdef __EMSCRIPTEN__
  // SAMSUNG (#136): the browser does not let the Referer through and the API does
  // not send CORS to a wgt — the same query goes through the recommendations
  // service, which returns the raw response. Without it in the build there is no
  // way (and trailerfonte_imdb_tizen already took IMDb out of the order).
  (void)cabs;
  if (NV_REC_URL[0]) snprintf(consulta, sizeof consulta, "%s/v1/trailer/imdb?id=%s", NV_REC_URL, tt);
  else consulta[0] = 0;
  corpo = consulta[0] ? rede_baixar(consulta, 15) : NULL;
#else
  stGet = 0;
  corpo = NULL;
  if (!imdbBarrado) {
    corpo = rede_baixar_st(consulta, 15, cabs, &stGet);
    printf("[trailer] imdb %s: GET -> %d (%.60s)\n", imdb, stGet, corpo ? corpo : "");
  }
#endif
#ifndef __EMSCRIPTEN__
  // SECOND DOOR (Roro, 09/12: no trailer for The Dark Knight either). The GET
  // with the query in the URL is what worked in 09/2026; IMDb has since put a
  // bot wall (AWS WAF) in front of more of its hosts, and the documented way in
  // is a POST with a JSON body. When the GET comes back empty or refused, the
  // same question goes as a POST, first to the same host, then graphql.imdb.com.
  if (!imdbBarrado && (!corpo || strstr(corpo, "\"errors\"") || !strstr(corpo, "\"title\""))) {
    static const char *const hosts[] = { "https://api.graphql.imdb.com/", "https://graphql.imdb.com/" };
    char json[512];
    int h;
    printf("[trailer] imdb %s: GET %s, tentando POST\n", imdb, corpo ? "recusado" : "sem resposta");
    snprintf(json, sizeof json,
      "{\"query\":\"{title(id:\\\"%s\\\"){primaryVideos(first:6){edges{node{name{value}playbackURLs{url videoMimeType videoDefinition}}}}}}\"}",
      tt);
    for (h = 0; h < 2; h++) {
      int st = 0;
      char *r = rede_postar_st(hosts[h], 15, cabs, json, &st);
      stPost = st;
      printf("[trailer] imdb %s: POST %s -> %d (%.60s)\n", imdb, hosts[h], st, r ? r : "");
      if (r && !strstr(r, "\"errors\"") && strstr(r, "\"title\"")) { free(corpo); corpo = r; break; }
      free(r);
    }
    // 403 on GET and on both POSTs: the WAF turns this TV away. Every later
    // title would get the same, so IMDb is skipped until the app restarts.
    if (stGet == 403 && stPost == 403 && (!corpo || !strstr(corpo, "\"title\""))) imdbBarrado = 1;
  }
  if (imdbBarrado && !corpo) snprintf(motivo, sizeof motivo, "blocked (403)");
#endif
  // A GraphQL refusal is a 200 with "errors" and no title: that is "no answer",
  // never "this title has no trailer" (that one was kept for a day, and after
  // a burst of poster trailers every title said "no trailer").
  if (corpo && (strstr(corpo, "\"errors\"") || !strstr(corpo, "\"title\""))) {
    printf("[trailer] imdb %s: resposta recusada (%.80s)\n", imdb, corpo);
    free(corpo); corpo = NULL;
    if (imdbBarrado) snprintf(motivo, sizeof motivo, "blocked (403)");
    else snprintf(motivo, sizeof motivo, "refused (GET %d, POST %d)", stGet, stPost);
  } else if (!corpo && !motivo[0]) snprintf(motivo, sizeof motivo, "no answer (GET %d, POST %d)", stGet, stPost);
  if (corpo) {
    int nos, mp4, outros;
    contarVideos(corpo, &nos, &mp4, &outros);
    printf("[trailer] imdb %s: %d videos, %d MP4, %d outros formatos\n", imdb, nos, mp4, outros);
    snprintf(motivo, sizeof motivo, "%d videos, %d MP4, %d other", nos, mp4, outros);
  }
  memset(&lida, 0, sizeof lida);
  snprintf(lida.nome, sizeof lida.nome, "Trailer");
  { int alt = corpo ? escolher(corpo, &lida) : 0;
    printf("[trailer] imdb %s: %s%dp (%d definicoes)\n", imdb,
           !corpo ? "sem resposta " : alt ? "MP4 ate " : "sem trailer ", alt, lida.n);
    fflush(stdout); }
#ifndef __EMSCRIPTEN__
  // No IMDb MP4: the iTunes preview, still inside the app.
  if (!lida.n) {
    char mi[40] = "", m2[64];
    int ri;
    memset(&lida, 0, sizeof lida);
    snprintf(lida.nome, sizeof lida.nome, "Trailer");
    ri = buscarItunes(imdb, tt, serie, &lida, mi, sizeof mi);
    snprintf(m2, sizeof m2, "%.24s; iTunes: %s", motivo[0] ? motivo : "none", mi);
    snprintf(motivo, sizeof motivo, "%s", m2);
    if (ri > 0) {
      trancar();
      e = reservar(imdb);
      e->emVoo = 0; e->respondeu = 1;
      e->n = lida.n;
      memcpy(e->alt, lida.alt, sizeof e->alt);
      memcpy(e->url, lida.url, sizeof e->url);
      snprintf(e->nome, sizeof e->nome, "%s", lida.nome);
      snprintf(e->motivo, sizeof e->motivo, "%s", motivo);
      e->expira = (long)time(NULL) + 7 * 86400;   // Apple's CDN links don't expire
      gravarDisco(e);
      destrancar();
      free(corpo);
      return NULL;
    }
    // iTunes answered "not there": that is an answer, kept for a day, and
    // no reason to pause the next title's lookup.
    if (ri == 0 && !corpo) {
      trancar();
      e = reservar(imdb);
      e->emVoo = 0; e->respondeu = 1; e->n = 0;
      snprintf(e->motivo, sizeof e->motivo, "%s", motivo);
      e->expira = (long)time(NULL) + 86400;
      gravarDisco(e);
      destrancar();
      return NULL;
    }
  }
#endif
  trancar();
  e = reservar(imdb);
  e->emVoo = 0; e->respondeu = 1;
  e->n = lida.n;
  memcpy(e->alt, lida.alt, sizeof e->alt);
  memcpy(e->url, lida.url, sizeof e->url);
  snprintf(e->nome, sizeof e->nome, "%s", lida.nome);
  snprintf(e->motivo, sizeof e->motivo, "%s", motivo);
  // No response: does not write (tries again on the next opening). No trailer:
  // valid for a day. With a trailer: valid until the signature expires.
  e->expira = !corpo ? 0 : e->n ? expiraDe(e->url[0]) : (long)time(NULL) + 86400;
  if (corpo) gravarDisco(e);
  else { esfriarAte = time(NULL) + 60; snprintf(ultimaFalha, sizeof ultimaFalha, "%s", e->motivo); }
  destrancar();
  free(corpo);
  return NULL;
}

void trailerimdb_pedir(const char *imdb) { trailerimdb_pedir_tipo(imdb, -1); }
void trailerimdb_pedir_tipo(const char *imdb, int serie) {
  Entrada *e;
  pthread_t f;
  char *arg;
  if (!imdb || (strncmp(imdb, "tt", 2) && strncmp(imdb, "tmdb:", 5)) || strlen(imdb) >= sizeof e->imdb) return;
  trailer_cache_limpar_uma_vez();
  trancar();
  e = reservar(imdb);
  if (!e->respondeu && !e->emVoo && lerDisco(e)) e->respondeu = 1;
  if (e->emVoo || valido(e)) { destrancar(); return; }
  // Cooling down after a lookup got no answer (see trailerapple.c).
  if (time(NULL) < esfriarAte) { e->respondeu = 1; e->expira = 0; e->n = 0; snprintf(e->motivo, sizeof e->motivo, "paused, last: %s", ultimaFalha[0] ? ultimaFalha : "?"); destrancar(); return; }
  e->emVoo = 1; e->respondeu = 0;
  destrancar();
  arg = malloc(strlen(imdb) + 2);
  if (!arg) return;
  arg[0] = (char)('1' + (serie < 0 ? -1 : serie ? 1 : 0));
  strcpy(arg + 1, imdb);
  if (pthread_create(&f, NULL, buscar, arg) == 0) pthread_detach(f);
  else { free(arg); trancar(); e->emVoo = 0; destrancar(); }
}

const char *trailerimdb_url(const char *imdb, const char **nome) {
  // A copy, for the same reason as trailerapple_url. Main thread only.
  static char copia[2][1024], copiaNome[2][64];
  static int vez;
  Entrada *e;
  const char *r = NULL;
  if (!imdb || !imdb[0]) return NULL;
  trancar();
  e = achar(imdb);
  if (e && valido(e) && e->n) {
    // The Settings ceiling: the largest definition that does not exceed it; with
    // none below the ceiling, the smallest there is.
    int teto = ajustes_trailer_qualidade(), i, k = e->n - 1;
    for (i = 0; i < e->n; i++) if (!teto || e->alt[i] <= teto) { k = i; break; }
    vez ^= 1;
    snprintf(copia[vez], sizeof copia[vez], "%s", e->url[k]);
    snprintf(copiaNome[vez], sizeof copiaNome[vez], "%s", e->nome);
    r = copia[vez];
    if (nome) *nome = copiaNome[vez];
  }
  destrancar();
  return r;
}

const char *trailerimdb_motivo(const char *imdb) {
  static char copia[64];
  Entrada *e;
  copia[0] = 0;
  if (!imdb || !imdb[0]) return copia;
  trancar();
  e = achar(imdb);
  if (!e) snprintf(copia, sizeof copia, "not asked");
  else if (!e->respondeu) snprintf(copia, sizeof copia, "asking");
  else if (e->motivo[0]) snprintf(copia, sizeof copia, "%s", e->motivo);
  else snprintf(copia, sizeof copia, "%s", e->n ? "found" : "none (saved answer)");
  destrancar();
  return copia;
}

int trailerimdb_respondeu(const char *imdb) {
  Entrada *e;
  int r;
  if (!imdb || !imdb[0]) return 1;
  trancar();
  e = achar(imdb);
  r = !e || e->respondeu;
  destrancar();
  return r;
}
