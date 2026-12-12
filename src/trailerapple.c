#include "trailerapple.h"
#include "descoberta.h"
#include "rede.h"
#include "js.h"
#include "dados.h"
#include "ajustes.h"
#include <SDL2/SDL.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include <sys/stat.h>
#include <dirent.h>

#define TA_MAX 32
typedef struct {
  char imdb[16];
  char url[1024];       // master da Apple (ABR completo)
  char toca[600];       // LG: file:// of the master reduced to ONE variant; Samsung: URL of its media playlist (varianteMidia); or empty
  int  tocaQual;        // quality ceiling with which `toca` was built
  int  trocouH264;      // premium died and was swapped for H.264 this run
  int  premium;         // `toca` holds a 4K/HEVC/HDR variant (not the H.264 SDR one)
  long expira;
  int  emVoo, respondeu;
  char motivo[64];      // why there's no trailer, for the on-screen notice (not on disk)
} Entrada;
static Entrada tab[TA_MAX];
static int nTab, prox;
static SDL_mutex *mtx;

#define UTS_HOST "https://tv.apple.com/api/uts/v3"
#define UTS_QUERY "caller=web&sf=143441&v=76&pfm=appletv&locale=en-US&l=en&utsk=6e3013c6d6fae3c2::::::235656c069bb0efb"
static const char *const CABS[] = { "Accept: application/json", "Origin: https://tv.apple.com", NULL };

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
  if (nTab < TA_MAX) e = &tab[nTab++];
  else { e = &tab[prox]; prox = (prox + 1) % TA_MAX; }
  memset(e, 0, sizeof *e);
  snprintf(e->imdb, sizeof e->imdb, "%s", imdb);
  return e;
}

static void caminhoDisco(const char *imdb, char *dst, unsigned tam) {
  char pasta[512];
  dst[0] = 0;
  if (!dados_caminho(pasta, sizeof pasta, "trailer")) return;
  mkdir(pasta, 0755);
  snprintf(dst, tam, "%s/%s-apple", pasta, imdb);
}
static int lerDisco(Entrada *e) {
  char c[600], linha[1200];
  FILE *f;
  caminhoDisco(e->imdb, c, sizeof c);
  if (!c[0] || !(f = fopen(c, "r"))) return 0;
  if (!fgets(linha, sizeof linha, f)) { fclose(f); return 0; }
  e->expira = atol(linha);
  e->url[0] = 0;
  // The playable playlist is rebuilt from the master on disk on first use.
  // Without this the entry kept tocaQual 0 from the memset, which IS the
  // default ceiling ("Máxima" = 0): trailerapple_url never rebuilt it and every
  // Apple trailer remembered from an earlier session never played — the
  // "trailers stop after reopening the app" (Roro, 06/12/2026).
  e->toca[0] = 0; e->tocaQual = -1;
  if (fgets(linha, sizeof linha, f)) { linha[strcspn(linha, "\r\n")] = 0; if (strcmp(linha, "-")) snprintf(e->url, sizeof e->url, "%s", linha); }
#ifdef __EMSCRIPTEN__
  e->toca[0] = 0;
  if (fgets(linha, sizeof linha, f)) { linha[strcspn(linha, "\r\n")] = 0; if (strcmp(linha, "-")) snprintf(e->toca, sizeof e->toca, "%s", linha); }
#endif
  fclose(f);
  return 1;
}
static void gravarDisco(const Entrada *e) {
  char c[600];
  FILE *f;
  caminhoDisco(e->imdb, c, sizeof c);
  if (!c[0] || !(f = fopen(c, "w"))) return;
  // Third line: Samsung's media variant ("-" on the LG, which builds the reduced
  // one from the master on disk). An old cache without it is redone (see
  // trailerapple_pedir).
  fprintf(f, "%ld\n%s\n%s\n", e->expira, e->url[0] ? e->url : "-", e->toca[0] && strncmp(e->toca, "file://", 7) ? e->toca : "-");
  fclose(f);
  dados_marcar_sujo(1);   // IDBFS (Samsung): cache re-obtivel, descarga leve
}
static int valido(const Entrada *e) { return e->respondeu && e->expira > (long)time(NULL); }

static void caminhoMaster(const char *imdb, char *dst, unsigned tam, const char *sufixo) {
  char pasta[512];
  dst[0] = 0;
  if (!dados_caminho(pasta, sizeof pasta, "trailer")) return;
  snprintf(dst, tam, "%s/%s-apple%s", pasta, imdb, sufixo);
}

// ONE VARIANT, NOT THE ABR. Measured on the C9 (20/09/2026): given the whole
// master, the uMS starts with the lowest variant (556x232) and climbs
// gradually — and each switch changes the frame size, which invalidates the
// source crop calculated in the previous videoInfo. A master reduced to one
// variant (with its audio group) plays fixed at the chosen definition from the
// first frame. Choice: the largest width that fits under the Settings ceiling,
// without Dolby Vision (dvh1/dvhe: a muted background trailer is no place to
// change the TV's mode), avc1 preferred over hvc1 at the same width (decodes on
// any LG).
static int atributo(const char *linha, const char *nome, char *dst, unsigned tam) {
  const char *p = linha;
  size_t n = strlen(nome);
  unsigned k = 0;
  while ((p = strstr(p, nome)) != NULL) {
    if ((p == linha || p[-1] == ',' || p[-1] == ':') && p[n] == '=') {
      p += n + 1;
      if (*p == '"') { p++; while (*p && *p != '"' && k + 1 < tam) dst[k++] = *p++; }
      else while (*p && *p != ',' && *p != '\r' && *p != '\n' && k + 1 < tam) dst[k++] = *p++;
      dst[k] = 0;
      return 1;
    }
    p += n;
  }
  dst[0] = 0;
  return 0;
}

// 4K, HEVC AND HDR, WITH THE H.264 SAFETY NET (Roro, 09/12, after 1.6.18's
// The Dark Knight). With the ceiling at Maximum the widest non-Dolby-Vision
// variant is tried first, as before. If its pipeline dies before the first
// frame (trailer.c asks trailerapple_premium_falhou), the same trailer is
// rebuilt on the best H.264 SDR variant and reloaded in place. The TV's
// verdict is kept in trailer/.premium ("failures successes"): two failures
// with no success ever and this TV gets H.264 straight away from then on.
static int premiumFalhas = -1, premiumOk;
#define PF_MAX 16
static char premiumNao[PF_MAX][24];   // titles whose premium variant died here
static int nPremiumNao;
static void premiumLer(void) {
  char c[600];
  FILE *f;
  if (premiumFalhas >= 0) return;
  premiumFalhas = 0; premiumOk = 0;
  if (!dados_caminho(c, sizeof c, "trailer/.premium-v2")) return;
  if ((f = fopen(c, "r")) != NULL) { if (fscanf(f, "%d %d", &premiumFalhas, &premiumOk) < 1) premiumFalhas = 0; fclose(f); }
}
static void premiumGravar(void) {
  char c[600];
  FILE *f;
  if (!dados_caminho(c, sizeof c, "trailer/.premium-v2")) return;
  if ((f = fopen(c, "w")) != NULL) { fprintf(f, "%d %d\n", premiumFalhas, premiumOk); fclose(f); }
}
static int premiumPermitido(const char *imdb) {
  int i;
  premiumLer();
  if (premiumFalhas >= 2 && !premiumOk) return 0;
  for (i = 0; i < nPremiumNao; i++) if (!strcmp(premiumNao[i], imdb)) return 0;
  return 1;
}

// Drops NAME=value (quoted or not) and its comma from an EXT-X-STREAM-INF line.
static void tirarAtributo(char *inf, const char *nome) {
  size_t n = strlen(nome);
  char *p = inf;
  while ((p = strstr(p, nome)) != NULL) {
    char *fimA;
    if (!((p > inf && (p[-1] == ',' || p[-1] == ':')) && p[n] == '=')) { p += n; continue; }
    fimA = p + n + 1;
    if (*fimA == '"') { fimA = strchr(fimA + 1, '"'); fimA = fimA ? fimA + 1 : p + strlen(p); }
    else while (*fimA && *fimA != ',' && *fimA != '\r' && *fimA != '\n') fimA++;
    if (p[-1] == ',') p--;            // ",NAME=v" -> ""
    else if (*fimA == ',') fimA++;    // ":NAME=v," -> ":"
    memmove(p, fimA, strlen(fimA) + 1);
  }
}

static int montarReduzido(const char *imdb, int teto, char *saida, unsigned tam, int *premium) {
  char cm[600], cr[600], linha[2048];
  char melhorInf[2048] = "", melhorUri[1024] = "", melhorAudio[128] = "";
  int melhorW = 0, melhorAvc = 0, melhorClasse = 0;
  int tentaPremium = !teto && premiumPermitido(imdb);
  FILE *f, *g;
  if (premium) *premium = 0;
  caminhoMaster(imdb, cm, sizeof cm, ".m3u8");
  caminhoMaster(imdb, cr, sizeof cr, "-play.m3u8");
  if (!cm[0] || !(f = fopen(cm, "r"))) return 0;
  // Passo 1: escolher a variante.
  while (fgets(linha, sizeof linha, f)) {
    char res[32], cod[128], aud[128], uri[1024], faixa[16];
    int w = 0, avc, classe;
    if (strncmp(linha, "#EXT-X-STREAM-INF:", 18)) continue;
    atributo(linha, "RESOLUTION", res, sizeof res);
    atributo(linha, "CODECS", cod, sizeof cod);
    atributo(linha, "AUDIO", aud, sizeof aud);
    atributo(linha, "VIDEO-RANGE", faixa, sizeof faixa);
    w = atoi(res);
    if (w <= 0) continue;
    if (strstr(cod, "dvh1") || strstr(cod, "dvhe")) continue;
    if (teto && w > (teto >= 1080 ? 1920 : teto >= 720 ? 1280 : 864)) continue;
    avc = strstr(cod, "avc1") != NULL;
    // H.264 SDR FIRST, AT ANY WIDTH (Roro, 09/12, 1.6.18): The Dark Knight's
    // master has a 3840px HEVC variant, which won on width, and the C4's
    // pipeline died on it before the first frame, every reload. Apple's avc1
    // variants go up to 1920, plenty for a trailer. Class: 3 avc1 SDR,
    // 2 HEVC SDR, 1 anything HDR (PQ/HLG); higher class wins, then width.
    classe = (faixa[0] && strcmp(faixa, "SDR")) ? 1 : avc ? 3 : 2;
    // Premium first: width decides, any class (avc1 still wins a tie).
    if (tentaPremium) classe = avc ? 1 : 0;
    if (!fgets(uri, sizeof uri, f)) break;
    uri[strcspn(uri, "\r\n")] = 0;
    if (uri[0] == '#' || strncmp(uri, "http", 4)) continue;
    if (tentaPremium ? (w > melhorW || (w == melhorW && classe > melhorClasse))
                     : (classe > melhorClasse || (classe == melhorClasse && w > melhorW))) {
      melhorClasse = classe;
      melhorW = w; melhorAvc = avc;
      snprintf(melhorInf, sizeof melhorInf, "%s", linha);
      snprintf(melhorUri, sizeof melhorUri, "%s", uri);
      snprintf(melhorAudio, sizeof melhorAudio, "%s", aud);
    }
  }
  if (!melhorW) { fclose(f); return 0; }
  // GROUPS THE REDUCED PLAYLIST DOESN'T CARRY (Roro, 12/12, 1.6.29: The Dark
  // Knight died before the first frame on the 4K HEVC AND on the 1080p H.264
  // variant, so the codec was never it). Apple's line names SUBTITLES and
  // CLOSED-CAPTIONS groups, and the reduced master only copies the audio
  // EXT-X-MEDIA: a variant pointing at groups that don't exist is invalid HLS,
  // and the LG engine kills the pipeline over it. Content steering's
  // PATHWAY-ID / STABLE-VARIANT-ID go too (no steering manifest here).
  tirarAtributo(melhorInf, "SUBTITLES");
  tirarAtributo(melhorInf, "CLOSED-CAPTIONS");
  tirarAtributo(melhorInf, "PATHWAY-ID");
  tirarAtributo(melhorInf, "STABLE-VARIANT-ID");
  // Step 2: write the reduced one with the variant's audio group.
  g = fopen(cr, "w");
  if (!g) { fclose(f); return 0; }
  fprintf(g, "#EXTM3U\n#EXT-X-VERSION:6\n#EXT-X-INDEPENDENT-SEGMENTS\n");
  rewind(f);
  while (fgets(linha, sizeof linha, f)) {
    char grp[128];
    if (strncmp(linha, "#EXT-X-MEDIA:", 13)) continue;
    if (!strstr(linha, "TYPE=AUDIO")) continue;
    atributo(linha, "GROUP-ID", grp, sizeof grp);
    if (melhorAudio[0] && !strcmp(grp, melhorAudio)) { fputs(linha, g); break; }
  }
  fputs(melhorInf, g);
  fprintf(g, "%s\n", melhorUri);
  fclose(g);
  // THE SILENT TWIN, "-mudo.m3u8": the same variant with no audio group, so the
  // pipeline has no audio to play at all. Every trailer opens muted, and on
  // Roro's C4 (webOS 24) neither setVolume nor audioOutput:false silenced it
  // (06/12/2026). Apple ships the audio as a separate rendition, which is what
  // makes this possible; trailer.c swaps to "-play" when the sound is turned on.
  { char cs[600], inf[2048];
    char *a;
    caminhoMaster(imdb, cs, sizeof cs, "-mudo.m3u8");
    snprintf(inf, sizeof inf, "%s", melhorInf);
    // Drops the AUDIO="..." attribute (and the comma before it).
    if ((a = strstr(inf, ",AUDIO=")) != NULL || (a = strstr(inf, "AUDIO=")) != NULL) {
      char *fimA = a + (a[0] == ',' ? 7 : 6);
      if (*fimA == '"') { fimA = strchr(fimA + 1, '"'); fimA = fimA ? fimA + 1 : a + strlen(a); }
      else while (*fimA && *fimA != ',' && *fimA != '\r' && *fimA != '\n') fimA++;
      if (a[0] != ',' && *fimA == ',') fimA++;
      memmove(a, fimA, strlen(fimA) + 1);
    }
    // CODECS keeps only the video codec: a declared audio codec with no audio
    // rendition made some HLS engines wait for audio that never comes.
    { char cod[128];
      if (atributo(inf, "CODECS", cod, sizeof cod)) {
        char so[128] = "", *t, *salvo = NULL;
        for (t = strtok_r(cod, ",", &salvo); t; t = strtok_r(NULL, ",", &salvo))
          if (!strncmp(t, "avc1", 4) || !strncmp(t, "hvc1", 4) || !strncmp(t, "hev1", 4) ||
              !strncmp(t, "dvh", 3)) { snprintf(so, sizeof so, "%s", t); break; }
        if (so[0]) {
          char *c0 = strstr(inf, "CODECS=\"");
          char *c1 = c0 ? strchr(c0 + 8, '"') : NULL;
          if (c0 && c1) {
            char novo[2048];
            snprintf(novo, sizeof novo, "%.*sCODECS=\"%s\"%s", (int)(c0 - inf), inf, so, c1 + 1);
            snprintf(inf, sizeof inf, "%s", novo);
          }
        }
      } }
    if (cs[0] && (g = fopen(cs, "w")) != NULL) {
      fprintf(g, "#EXTM3U\n#EXT-X-VERSION:6\n#EXT-X-INDEPENDENT-SEGMENTS\n");
      fputs(inf, g);
      if (inf[0] && inf[strlen(inf) - 1] != '\n') fputc('\n', g);
      fprintf(g, "%s\n", melhorUri);
      fclose(g);
    }
  }
  fclose(f);
  // The whole chosen line, so a failing variant names its codec, range and rate.
  { char inf[2048]; snprintf(inf, sizeof inf, "%s", melhorInf); inf[strcspn(inf, "\r\n")] = 0;
    printf("[trailer] apple %s: variante %dpx %s%s (teto %d): %s\n", imdb, melhorW, melhorAvc ? "avc1" : "hvc1",
           tentaPremium ? " premium" : "", teto, inf + 18); }
  if (premium) *premium = tentaPremium && !(melhorAvc && !strstr(melhorInf, "VIDEO-RANGE=PQ") &&
                                           !strstr(melhorInf, "VIDEO-RANGE=HLG") && melhorW <= 1920);
  fflush(stdout);
  // The silent one is what plays by default (see above).
  { char cs[600]; struct stat st;
    caminhoMaster(imdb, cs, sizeof cs, "-mudo.m3u8");
    if (cs[0] && stat(cs, &st) == 0) snprintf(saida, tam, "file://%s", cs);
    else snprintf(saida, tam, "file://%s", cr); }
  return 1;
}

#ifdef __EMSCRIPTEN__
// SAMSUNG: NEVER THE MASTER IN THE <video>. Proven on the Tizen 10 emulator
// (winpc, 22/09/2026, muse-server klog): given Apple's master (93 to 165
// #EXT-X-STREAM-INF, three CDN "pathways", content steering), Samsung's HLS
// engine (STREAMING_ENGINE, inside muse-server — the SYSTEM's media server, not
// the app's) sometimes builds the wrong variant table ("total streams are = 4"
// for the same master that another time gave 7) and, on the first ABR switch
// ("Bitrate Change: 0 -> 3"), asks for variant 3 with a garbage-memory URL
// (".../MZPlayLocal.woa/hls/%A5%DE%96..."). From then on it repeats the request
// every 10 ms forever; the closing of the element gets stuck on it and
// muse-server complains "[DEADLOCK] player ... does not return value within
// (90) second" and restarts itself. Meanwhile NO <video> plays: it is the
// owner's "played a trailer and then none plays anymore", and the total silence
// of log 1646 (neither error nor playing).
//
// The remedy is the same as the LG's reduced one, by another path: the MEDIA
// playlist of a single variant (video only, avc1, at the ceiling's width).
// Without a master there is no table, no ABR switch, no corrupted URL. Measured
// on the same emulator, four titles in a row creating and destroying the
// element: `playing` at 1,1 to 3,2 s, at the chosen definition from the first
// frame (the master took 10,5 s and started at 556x232). The price: no audio —
// Apple delivers the audio in a separate playlist, and an <audio> next to the
// <video> froze the video on the emulator (two players at once). In the
// background the trailer is muted, and full screen too (owner, 22/09/2026:
// "trailer fica mudo" — nothing switches to YouTube because of sound; see
// trailerfonte.h).
//
// Choice: same as montarReduzido (largest width that fits under the ceiling,
// without Dolby Vision), but avc1 MANDATORY when it exists: it decodes on any
// Samsung and it is what the emulator proved. hvc1 only when the title has no
// avc1. The master's URIs are absolute; a relative one is discarded (resolving
// it against the master would be redoing precisely what Samsung's engine gets
// wrong).
static int varianteMidia(const char *master, int teto, char *dst, unsigned tam) {
  const char *p = master;
  char melhorUri[1024] = "";
  int melhorW = 0, melhorAvc = 0;
  if (!master) return 0;
  while ((p = strstr(p, "#EXT-X-STREAM-INF:")) != NULL) {
    char linha[2048], res[32], cod[128], uri[1024];
    const char *fimLinha = strchr(p, '\n'), *u, *fimU;
    size_t n;
    int w, avc;
    if (!fimLinha) break;
    n = (size_t)(fimLinha - p);
    if (n >= sizeof linha) n = sizeof linha - 1;
    memcpy(linha, p, n); linha[n] = 0;
    u = fimLinha + 1;
    fimU = strchr(u, '\n');
    n = fimU ? (size_t)(fimU - u) : strlen(u);
    if (n >= sizeof uri) n = sizeof uri - 1;
    memcpy(uri, u, n); uri[n] = 0;
    uri[strcspn(uri, "\r")] = 0;
    p = fimLinha;
    atributo(linha, "RESOLUTION", res, sizeof res);
    atributo(linha, "CODECS", cod, sizeof cod);
    w = atoi(res);
    if (w <= 0 || strncmp(uri, "http", 4)) continue;
    if (strstr(cod, "dvh1") || strstr(cod, "dvhe")) continue;
    if (teto && w > (teto >= 1080 ? 1920 : teto >= 720 ? 1280 : 864)) continue;
    avc = strstr(cod, "avc1") != NULL;
    if ((avc && !melhorAvc) || (avc == melhorAvc && w > melhorW)) {
      melhorW = w; melhorAvc = avc;
      snprintf(melhorUri, sizeof melhorUri, "%s", uri);
    }
  }
  if (!melhorW) return 0;
  snprintf(dst, tam, "%s", melhorUri);
  printf("[trailer] apple: variante de midia %dpx %s (teto %d), sem master\n", melhorW, melhorAvc ? "avc1" : "hvc1", teto);
  fflush(stdout);
  return 1;
}
#endif

// NORMALIZATION same as tvOS's: lowercase, no accents (only the two-byte Latin
// block, which is what a movie title has), "&" becomes " and ", everything that
// is not a letter or digit becomes a space, spaces collapsed. Articles STAY:
// "The Batman" and "Batman" are different movies.
static void normalizar(const char *s, char *dst, unsigned tam) {
  static const char *const acent = "ÀÁÂÃÄÅàáâãäåÈÉÊËèéêëÌÍÎÏìíîïÒÓÔÕÖØòóôõöøÙÚÛÜùúûüÝýÿÑñÇç";
  static const char *const base  = "AAAAAAaaaaaaEEEEeeeeIIIIiiiiOOOOOOooooooUUUUuuuuYyyNnCc";
  unsigned k = 0;
  int espaco = 1;
  const unsigned char *p = (const unsigned char *)s;
  while (*p && k + 2 < tam) {
    int c = -1;
    if (*p == '&') { c = ' '; /* " and " abaixo */
      if (!espaco && k + 1 < tam) dst[k++] = ' ';
      if (k + 4 < tam) { memcpy(dst + k, "and ", 4); k += 4; }
      espaco = 1; p++; continue; }
    if (*p < 0x80) { c = *p++; }
    else if ((*p & 0xE0) == 0xC0 && p[1]) {
      const char *q = acent; int i = 0; c = ' ';
      while (*q) { if ((unsigned char)q[0] == p[0] && (unsigned char)q[1] == p[1]) { c = base[i]; break; } q += 2; i++; }
      p += 2;
    } else { c = ' '; while ((*p & 0xC0) == 0x80 || *p >= 0xC0) { p++; if (!*p) break; if ((*p & 0xC0) != 0x80) break; } }
    if (isalnum(c)) { dst[k++] = (char)tolower(c); espaco = 0; }
    else if (!espaco) { dst[k++] = ' '; espaco = 1; }
  }
  while (k && dst[k - 1] == ' ') k--;
  dst[k] = 0;
}

static int anoDe(const char *meta) {
  const char *p = meta;
  while (p && *p) {
    if (isdigit((unsigned char)p[0]) && isdigit((unsigned char)p[1]) && isdigit((unsigned char)p[2]) && isdigit((unsigned char)p[3]) &&
        !isdigit((unsigned char)p[4])) { int a = atoi(p); if (a > 1880 && a < 2100) return a; }
    p++;
  }
  return 0;
}

static void urlEncode(const char *s, char *dst, unsigned tam) {
  static const char hex[] = "0123456789ABCDEF";
  unsigned k = 0;
  for (; *s && k + 4 < tam; s++) {
    unsigned char c = (unsigned char)*s;
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') dst[k++] = (char)c;
    else { dst[k++] = '%'; dst[k++] = hex[c >> 4]; dst[k++] = hex[c & 15]; }
  }
  dst[k] = 0;
}

static int anoAtual(void) {
  time_t t = time(NULL);
  struct tm tmv;
  gmtime_r(&t, &tmv);
  return tmv.tm_year + 1900;
}

static int anoDeEpoca(double ms) {
  time_t t = (time_t)(ms / 1000.0);
  struct tm tmv;
  if (ms <= 0) return 0;
  gmtime_r(&t, &tmv);
  return tmv.tm_year + 1900;
}

// THE KEY AT THE TOP LEVEL of the object, and not the first occurrence: a
// search item carries genres[0].type="Genre" and genres[0].id BEFORE its own
// type/id, and js_texto (which finds the first) returned the genre. Walks the
// object skipping each nested value whole. Returns the pointer to the key (for
// js_texto/js_num to read from there) or NULL.
static const char *chaveTopo(const char *obj, const char *fim, const char *chave) {
  const char *p = obj;
  size_t n = strlen(chave);
  if (!p || *p != '{') return NULL;
  p++;
  while (p < fim && *p) {
    const char *k;
    while (p < fim && (*p == ' ' || *p == ',' || *p == '\n' || *p == '\r' || *p == '\t')) p++;
    if (p >= fim || *p == '}') return NULL;
    if (*p != '"') return NULL;
    k = p + 1;
    p = k;
    while (p < fim && *p && *p != '"') { if (*p == '\\') p++; p++; }
    if (p >= fim) return NULL;
    if ((size_t)(p - k) == n && !strncmp(k, chave, n)) return k - 1;
    p++;
    while (p < fim && (*p == ' ' || *p == ':')) p++;
    if (*p == '{' || *p == '[') p = js_fim(p);
    else if (*p == '"') { p++; while (p < fim && *p && *p != '"') { if (*p == '\\') p++; p++; } if (p < fim) p++; }
    else while (p < fim && *p && *p != ',' && *p != '}') p++;
  }
  return NULL;
}

// THE ART THAT THE SAME SEARCH ALREADY BRINGS (23/09/2026). Each search item
// comes with images.shelfImageBackground: the title's key art, 3840x2160,
// WITHOUT the name written on it (checked on Dune: Part Two — two figures
// against the sunset, no lettering), served by mzstatic at any size through the
// "{w}x{h}.{f}" template. MEASURED on the C9: 1920x1080.jpg = 300 KB in
// 0,25-0,29 s with a new connection (mzstatic is at 30 ms; TMDB at 150). It is
// the "Apple TV" source of the hero: no extra request when the trailer has
// already looked up the title.
static void arteDoItem(const char *it, const char *ie, char *arte, unsigned tam) {
  const char *b = strstr(it, "\"shelfImageBackground\"");
  if (!arte || !tam) return;
  arte[0] = 0;
  if (!b || b > ie) return;
  if (!js_texto(b, ie, "url", arte, tam) || !strstr(arte, "{w}x{h}") ||
      strncmp(arte, "https://", 8)) arte[0] = 0;
}

// Search: a single id with the right type, same normalized title and year +-1.
// Two distinct candidates = none (a same-year remake is the case where guessing
// goes wrong). No network: `corpo` is the /search response.
// How many matching titles the last search on THIS thread found (0, 1 or 2+).
static __thread int buscaAchados;
static int escolherNaBusca(const char *corpo, const char *titulo, int ano, int serie,
                           char *id, unsigned tam, char *arte, unsigned tamArte) {
  char norm[256], achado[80] = "", arteAchada[600] = "";
  const char *fim, *shelves, *sh;
  int n = 0;
  if (arte && tamArte) arte[0] = 0;
  normalizar(titulo, norm, sizeof norm);
  if (!norm[0] || !corpo) return 0;
  fim = corpo + strlen(corpo);
  shelves = js_array(corpo, fim, "shelves");
  for (sh = shelves; sh; sh = js_prox(js_fim(sh))) {
    const char *she = js_fim(sh), *it;
    for (it = js_array(sh, she, "items"); it; it = js_prox(js_fim(it))) {
      const char *ie = js_fim(it);
      char tipo[16] = "", iid[80], tit[256], tn[256];
      const char *kt = chaveTopo(it, ie, "type"), *ki = chaveTopo(it, ie, "id"),
                 *kn = chaveTopo(it, ie, "title"), *kd = chaveTopo(it, ie, "releaseDate");
      int a;
      if (kt) js_texto(kt, ie, "type", tipo, sizeof tipo);
      if (strcmp(tipo, serie ? "Show" : "Movie")) continue;
      if (!ki || !kn || !js_texto(ki, ie, "id", iid, sizeof iid) || !js_texto(kn, ie, "title", tit, sizeof tit)) continue;
      normalizar(tit, tn, sizeof tn);
      if (strcmp(tn, norm)) continue;
      a = kd ? anoDeEpoca(js_num(kd, ie, "releaseDate", 0)) : 0;
      // An upcoming movie can be listed with no release date yet (Spider-Man:
      // Beyond the Spider-Verse, 12/2026): accepted only when the catalog's
      // year is this year or later; two matches still count as none.
      if (!a ? ano < anoAtual() : abs(a - ano) > 1) continue;
      if (achado[0] && strcmp(achado, iid)) { n = 2; break; }
      if (!achado[0]) {
        snprintf(achado, sizeof achado, "%s", iid); n = 1;
        arteDoItem(it, ie, arteAchada, sizeof arteAchada);
      }
    }
    if (n > 1) break;
  }
  buscaAchados = n;
  if (n != 1) return 0;
  snprintf(id, tam, "%s", achado);
  if (arte && tamArte) snprintf(arte, tamArte, "%s", arteAchada);
  return 1;
}

static int buscarId(const char *titulo, int ano, int serie, char *id, unsigned tam,
                    char *arte, unsigned tamArte) {
  char norm[256], enc[768], url[1100];
  char *corpo;
  int r;
  normalizar(titulo, norm, sizeof norm);
  if (!norm[0]) return 0;
  urlEncode(titulo, enc, sizeof enc);
  snprintf(url, sizeof url, UTS_HOST "/search?" UTS_QUERY "&searchTerm=%s", enc);
  corpo = rede_baixar_com(url, 12, CABS);
  if (!corpo) return -1;
  // A refusal can come back as a 200 with no results (throttling). Only a
  // body that has the search's own shape may count as "no trailer": anything
  // else is "no answer", which is not remembered.
  if (!strstr(corpo, "\"shelves\"")) { free(corpo); return -1; }
  r = escolherNaBusca(corpo, titulo, ano, serie, id, tam, arte, tamArte);
  free(corpo);
  return r;
}

// ART BY IMDb, filled in by the trailer search (at no cost) or by
// trailerapple_arte (one search, without the movie page or the HLS master).
#define TA_ARTE_MAX 64
typedef struct { char imdb[16]; char modelo[600]; int sabida; } ArteApple;
static ArteApple tabArte[TA_ARTE_MAX];
static int proxArte;
// Its OWN static lock: trailerapple_arte runs on tex_cache's network threads,
// which can arrive before any trailerapple_pedir — and trancar()'s SDL_mutex is
// born lazily, with no protection against two threads.
static pthread_mutex_t arteTrava = PTHREAD_MUTEX_INITIALIZER;
static void guardarArte(const char *imdb, const char *modelo) {
  int i;
  ArteApple *a = NULL;
  for (i = 0; i < TA_ARTE_MAX; i++) if (tabArte[i].sabida && !strcmp(tabArte[i].imdb, imdb)) { a = &tabArte[i]; break; }
  if (!a) { a = &tabArte[proxArte]; proxArte = (proxArte + 1) % TA_ARTE_MAX; }
  snprintf(a->imdb, sizeof a->imdb, "%s", imdb);
  snprintf(a->modelo, sizeof a->modelo, "%s", modelo ? modelo : "");
  a->sabida = 1;
}

int trailerapple_arte(const char *imdb, const char *titulo, int ano, int serie,
                      char *modelo, size_t n) {
  char id[80], arte[600] = "";
  int i, r;
  if (!imdb || !imdb[0] || !titulo || !titulo[0] || ano <= 0 || !modelo || !n) return 0;
  pthread_mutex_lock(&arteTrava);
  for (i = 0; i < TA_ARTE_MAX; i++)
    if (tabArte[i].sabida && !strcmp(tabArte[i].imdb, imdb)) {
      snprintf(modelo, n, "%s", tabArte[i].modelo);
      pthread_mutex_unlock(&arteTrava);
      return modelo[0] ? 1 : 0;
    }
  pthread_mutex_unlock(&arteTrava);
  r = buscarId(titulo, ano, serie, id, sizeof id, arte, sizeof arte);
  // Without a type tag the catalog gets it wrong (see buscar): try the other.
  if (r == 0) r = buscarId(titulo, ano, !serie, id, sizeof id, arte, sizeof arte);
  if (r < 0) return -1;
  pthread_mutex_lock(&arteTrava);
  guardarArte(imdb, r > 0 ? arte : "");
  pthread_mutex_unlock(&arteTrava);
  snprintf(modelo, n, "%s", r > 0 ? arte : "");
  return modelo[0] ? 1 : 0;
}

// backgroundVideo first (it is the loop that Apple itself plays behind the title
// and brings the 4K more often), movieClips after. canvas.shelves NOT: it is
// "more like this", the trailer of ANOTHER movie.
static int hlsDe(const char *id, int serie, char *url, unsigned tam) {
  char u[1100];
  char *corpo;
  const char *fim, *data, *content, *bg, *assets, *pl;
  int ok = 0;
  snprintf(u, sizeof u, UTS_HOST "/%s/%s?" UTS_QUERY, serie ? "shows" : "movies", id);
  corpo = rede_baixar_com(u, 12, CABS);
  if (!corpo) return -1;
  if (!strstr(corpo, "\"data\"")) { free(corpo); return -1; }
  fim = corpo + strlen(corpo);
  data = strstr(corpo, "\"data\"");
  content = data ? strstr(data, "\"content\"") : NULL;
  bg = content ? strstr(content, "\"backgroundVideo\"") : NULL;
  assets = bg ? strstr(bg, "\"assets\"") : NULL;
  if (assets && js_texto(assets, fim, "hlsUrl", url, tam) && url[0]) ok = 1;
  if (!ok) {
    pl = data ? strstr(data, "\"playables\"") : NULL;
    if (pl) { const char *mc = strstr(pl, "\"movieClips\"");
      if (mc && js_texto(mc, fim, "hlsUrl", url, tam) && url[0]) ok = 1; }
  }
  free(corpo);
  return ok;
}

typedef struct { char imdb[16], titulo[200], meta[96]; int serie; } Pedido;

// THE YEAR FROM TMDB when the catalog has none (Roro's photo on Werwulf,
// 09/12: "Apple: no year in catalog"). Upcoming titles often come without a
// year in the addon's meta; the Apple search needs one to tell remakes apart.
// Uses the app's TMDB key directly (like the art fallback), not the setting.
static int anoTmdb(const char *id, int serie) {
  const char *ch = desc_chave_tmdb_reserva();
  char url[400], data[16] = "";
  char *corpo;
  if (!ch || !ch[0] || !id) return 0;
  if (!strncmp(id, "tmdb:", 5))
    snprintf(url, sizeof url, "https://api.themoviedb.org/3/%s/%ld?api_key=%s",
             serie ? "tv" : "movie", atol(id + 5), ch);
  else if (!strncmp(id, "tt", 2))
    snprintf(url, sizeof url, "https://api.themoviedb.org/3/find/%s?api_key=%s&external_source=imdb_id", id, ch);
  else return 0;
  corpo = rede_baixar(url, 12);
  if (!corpo) return 0;
  if (!js_texto(corpo, NULL, "release_date", data, sizeof data) || !data[0])
    js_texto(corpo, NULL, "first_air_date", data, sizeof data);
  free(corpo);
  return anoDe(data);
}

static void *buscar(void *arg) {
  Pedido *p = arg;
  char id[80], url[1024] = "";
  int ano = anoDe(p->meta), r = 0, semResposta = 0, achados = 0, temPagina = 0;
  Entrada *e;
  if (!ano) {
    ano = anoTmdb(p->imdb, p->serie);
    printf("[trailer] apple %s: ano do catalogo ausente, TMDB diz %d\n", p->imdb, ano);
  }
  if (ano) {
    int serie = p->serie;
    char arte[600] = "";
    r = buscarId(p->titulo, ano, serie, id, sizeof id, arte, sizeof arte);
    // The catalog does not always tag the type ("continue watching" item
    // without `tipo`, collection): without matching as requested, it tries the
    // other type. A movie and a series with the same name and year is a rare
    // case; not finding the trailer of an Apple series for lack of a tag was the
    // common case.
    achados = buscaAchados;
    if (r == 0) { serie = !serie; r = buscarId(p->titulo, ano, serie, id, sizeof id, arte, sizeof arte);
                  if (buscaAchados > achados) achados = buscaAchados; }
    if (r >= 0) { pthread_mutex_lock(&arteTrava); guardarArte(p->imdb, r > 0 ? arte : ""); pthread_mutex_unlock(&arteTrava); }
    if (r < 0) semResposta = 1;
    else if (r == 1) { temPagina = 1; r = hlsDe(id, serie, url, sizeof url); if (r < 0) semResposta = 1; }
  }
#ifdef __EMSCRIPTEN__
  char midia[600] = "";
  if (url[0]) {
    // Samsung: the master is only READ here, never handed to the <video> (see
    // varianteMidia). Without a usable variant Apple counts as "no trailer" and
    // the caller falls to YouTube.
    char *m = rede_baixar_com(url, 12, NULL);
    if (!m) semResposta = 1;
    else if (!varianteMidia(m, ajustes_trailer_qualidade(), midia, sizeof midia)) url[0] = 0;
    free(m);
  }
#else
  if (url[0]) {
    // The master goes to disk: it is what the reduced one of a variant comes from.
    // (On Samsung the master does not go to the <video>: see varianteMidia.)
    char cm[600];
    char *m = rede_baixar_com(url, 12, CABS);
    caminhoMaster(p->imdb, cm, sizeof cm, ".m3u8");
    if (m && cm[0] && strstr(m, "#EXT-X-STREAM-INF")) {
      FILE *g = fopen(cm, "w"); if (g) { fputs(m, g); fclose(g); }
    } else semResposta = 1;   // no master on disk = nothing to play; ask again later
    free(m);
  }
#endif
  printf("[trailer] apple %s (%s %d): %s\n", p->imdb, p->titulo, ano,
         semResposta ? "sem resposta" : url[0] ? "HLS" : !ano ? "sem ano" : "sem trailer");
  fflush(stdout);
  trancar();
  e = reservar(p->imdb);
  e->emVoo = 0; e->respondeu = 1;
  snprintf(e->url, sizeof e->url, "%s", url);
  e->toca[0] = 0; e->tocaQual = -1;
  snprintf(e->motivo, sizeof e->motivo, "%s",
           semResposta ? "no answer" : url[0] ? "found" : !ano ? "no year in catalog" :
           temPagina ? "listed, but no trailer video" :
           achados > 1 ? "several titles match" : "not in Apple TV search");
#ifdef __EMSCRIPTEN__
  // The variant is valid for the ceiling at the time of the search. Changing the
  // ceiling in Settings only takes effect on the next search (a hit lasts 1 h):
  // keeping the whole master per title to redo the choice would cost ~80 KB x
  // TA_MAX of heap on the TV.
  if (url[0]) { snprintf(e->toca, sizeof e->toca, "%s", midia); e->tocaQual = ajustes_trailer_qualidade(); }
#endif
  // Found: a week (Apple's HLS address does not change for a title; the lookup
  // is three requests, and doing them hourly for every poster is what got the
  // app throttled). Not found: three days. No answer: not kept, and new
  // lookups wait a minute (esfriarAte) instead of hammering a refusing server.
  // An upcoming title gets its trailer any day now: "not found" lasts one day.
  e->expira = semResposta ? 0 : (long)time(NULL) + (url[0] ? 7 * 86400 : !ano ? 3600 : ano >= anoAtual() ? 86400 : 3 * 86400);
  if (!semResposta) gravarDisco(e);
  else { esfriarAte = time(NULL) + 60; snprintf(ultimaFalha, sizeof ultimaFalha, "%s", e->motivo); }
  destrancar();
  free(p);
  return NULL;
}

// ONE-TIME CLEANUP (1.5.44): earlier builds remembered a refused lookup as "no
// trailer" for 12 h (Apple) or a day (IMDb). After a burst of poster trailers
// that left whole sessions without trailers ("trailer not found" on every
// title). The trailer folder is only a cache, so it is emptied once.
void trailer_cache_limpar_uma_vez(void) {
  static int feito;
  char pasta[512], marca[600];
  struct stat st;
  if (feito) return;
  feito = 1;
  if (!dados_caminho(pasta, sizeof pasta, "trailer")) return;
  // v3 (1.6.5, Roro 09/12): "Apple: none (saved answer)" on an upcoming movie
  // whose trailer came out after the answer was saved. Emptied once more.
  // v4 (1.6.7): "no year in catalog" answers were kept 3 days; the year now
  // comes from TMDB, so they are asked again.
  snprintf(marca, sizeof marca, "%s/.limpo-v4", pasta);
  if (stat(marca, &st) == 0) return;
  { DIR *d = opendir(pasta);
    int n = 0;
    if (d) {
      struct dirent *de;
      while ((de = readdir(d)) != NULL) {
        char c[1100];
        if (de->d_name[0] == '.') continue;
        snprintf(c, sizeof c, "%s/%s", pasta, de->d_name);
        if (remove(c) == 0) n++;
      }
      closedir(d);
    }
    printf("[trailer] cache antigo limpo: %d arquivo(s)\n", n);
    fflush(stdout); }
  mkdir(pasta, 0755);
  { FILE *f = fopen(marca, "w"); if (f) { fputs("4\n", f); fclose(f); } }
}

void trailerapple_pedir(const char *imdb, const char *titulo, const char *meta, int serie) {
  trailer_cache_limpar_uma_vez();
  Entrada *e;
  Pedido *p;
  pthread_t f;
  if (!imdb || !imdb[0] || !titulo || !titulo[0]) return;
  trancar();
  e = reservar(imdb);
  if (!e->respondeu && !e->emVoo && lerDisco(e)) {
    // The disk answer is only valid with the master alongside: without it there is
    // no reduced one, and the whole master (ABR) will not do — the frame changes
    // size midway and the crop comes out wrong.
    char cm[600];
    struct stat st;
    caminhoMaster(imdb, cm, sizeof cm, ".m3u8");
#ifdef __EMSCRIPTEN__
    // A cache from before this version keeps only the master: without a media
    // variant it is no use (the master no longer goes to the <video>), so it
    // searches again.
    (void)st; (void)cm; e->respondeu = !e->url[0] || e->toca[0];
#else
    e->respondeu = !e->url[0] || (cm[0] && stat(cm, &st) == 0);
#endif
  }
  if (e->emVoo || valido(e)) { destrancar(); return; }
  // COOLING DOWN after a lookup got no answer: say "no trailer for now" without
  // asking (not saved, expira 0), so the screen moves on and the next request
  // for this title after the pause asks again.
  if (time(NULL) < esfriarAte) { e->respondeu = 1; e->expira = 0; e->url[0] = 0; snprintf(e->motivo, sizeof e->motivo, "paused, last: %s", ultimaFalha[0] ? ultimaFalha : "?"); destrancar(); return; }
  e->emVoo = 1; e->respondeu = 0;
  destrancar();
  p = calloc(1, sizeof *p);
  if (!p) return;
  snprintf(p->imdb, sizeof p->imdb, "%s", imdb);
  snprintf(p->titulo, sizeof p->titulo, "%s", titulo);
  snprintf(p->meta, sizeof p->meta, "%s", meta ? meta : "");
  p->serie = serie;
  if (pthread_create(&f, NULL, buscar, p) == 0) pthread_detach(f);
  else { free(p); trancar(); e->emVoo = 0; destrancar(); }
}

#ifndef __EMSCRIPTEN__
// The imdb id from a reduced playlist's path: ".../trailer/<id>-apple-play.m3u8".
static int idDoCaminho(const char *url, char *id, size_t n) {
  const char *b = url ? strrchr(url, '/') : NULL, *fim;
  if (!b || !(fim = strstr(b, "-apple-")) || (size_t)(fim - b - 1) >= n) return 0;
  snprintf(id, n, "%.*s", (int)(fim - b - 1), b + 1);
  return id[0] != 0;
}
int trailerapple_premium_falhou(const char *url) {
  char id[24];
  Entrada *e;
  int r = 0;
  if (!idDoCaminho(url, id, sizeof id)) return 0;
  trancar();
  e = achar(id);
  if (e && e->premium) {
    premiumLer();
    premiumFalhas++;
    premiumGravar();
    if (nPremiumNao < PF_MAX) snprintf(premiumNao[nPremiumNao++], sizeof premiumNao[0], "%s", id);
    e->tocaQual = ajustes_trailer_qualidade();
    r = montarReduzido(id, e->tocaQual, e->toca, sizeof e->toca, &e->premium);
    e->trocouH264 = r;
    if (!r) e->toca[0] = 0;
    printf("[trailer] apple %s: variante premium morreu nesta TV (falhas %d, sucessos %d): %s\n",
           id, premiumFalhas, premiumOk, r ? "H.264 no lugar" : "sem outra");
    fflush(stdout);
  }
  destrancar();
  return r;
}
// The H.264 stand-in died too: the premium variant wasn't the culprit, so its
// failure is taken back off the TV's record.
void trailerapple_h264_falhou(const char *url) {
  char id[24];
  Entrada *e;
  if (!idDoCaminho(url, id, sizeof id)) return;
  trancar();
  e = achar(id);
  if (e && e->trocouH264) {
    e->trocouH264 = 0;
    premiumLer();
    if (premiumFalhas > 0) { premiumFalhas--; premiumGravar(); }
    if (nPremiumNao > 0 && !strcmp(premiumNao[nPremiumNao - 1], id)) nPremiumNao--;
    printf("[trailer] apple %s: H.264 tambem morreu, a falha nao era da variante premium\n", id);
    fflush(stdout);
  }
  destrancar();
}
void trailerapple_premium_tocou(const char *url) {
  char id[24];
  Entrada *e;
  if (!idDoCaminho(url, id, sizeof id)) return;
  trancar();
  e = achar(id);
  if (e && e->premium) {
    premiumLer();
    if (!premiumOk) { premiumOk = 1; premiumGravar(); }
  }
  destrancar();
}
#endif

const char *trailerapple_url(const char *imdb) {
  // A COPY, not a pointer into the table: a lookup thread can recycle the slot
  // (reservar) between this return and the caller's use. Main thread only.
  static char copia[2][600];
  static int vez;
  Entrada *e;
  const char *r = NULL;
  if (!imdb || !imdb[0]) return NULL;
  trancar();
  e = achar(imdb);
  if (e && valido(e) && e->url[0]) {
#ifdef __EMSCRIPTEN__
    r = e->toca[0] ? e->toca : NULL;
#else
    int teto = ajustes_trailer_qualidade();
    if (e->tocaQual != teto) {
      e->tocaQual = teto;
      if (!montarReduzido(imdb, teto, e->toca, sizeof e->toca, &e->premium)) e->toca[0] = 0;
    }
    // Without a reduced one, without Apple: the caller falls to IMDb.
    r = e->toca[0] ? e->toca : NULL;
#endif
  }
  if (r) { vez ^= 1; snprintf(copia[vez], sizeof copia[vez], "%s", r); r = copia[vez]; }
  destrancar();
  return r;
}

const char *trailerapple_motivo(const char *imdb) {
  static char copia[64];
  Entrada *e = NULL;
  int i;
  copia[0] = 0;
  if (!imdb || !imdb[0]) return copia;
  trancar();
  for (i = 0; i < nTab; i++) if (!strcmp(tab[i].imdb, imdb)) { e = &tab[i]; break; }
  if (!e) snprintf(copia, sizeof copia, "not asked");
  else if (!e->respondeu) snprintf(copia, sizeof copia, "asking");
  else if (e->motivo[0]) snprintf(copia, sizeof copia, "%s", e->motivo);
  else snprintf(copia, sizeof copia, "%s", e->url[0] ? "found" : "none (saved answer)");
  destrancar();
  return copia;
}

int trailerapple_respondeu(const char *imdb) {
  Entrada *e;
  int r;
  if (!imdb || !imdb[0]) return 1;
  trancar();
  e = achar(imdb);
  r = !e || e->respondeu;
  destrancar();
  return r;
}
