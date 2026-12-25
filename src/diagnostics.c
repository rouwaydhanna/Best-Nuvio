// On-demand diagnostic of the addons and of the art path, and the OPTIMIZER
// that applies a profile only after proving it does not make things worse.
//
// This module measures what is under Nuvio's control and makes clear when a
// defect is on the external server. No full URL, token or personal title
// enters the report that is sent.
//
// THE FLOW, in the order it happens:
//   1. diagnostic thread: manifests, catalogs, video sources and the
//      manifests' assets (as it always was);
//   2. diagnostic thread: EACH ART SOURCE the app knows how to use for
//      background and logo (catalog, Metahub, TMDB via /find, Trakt via
//      /search/imdb, logo), on the same sample of up to 3 titles: resolution,
//      download, bytes, size;
//   3. draw thread: the art sample through the TEXTURE CACHE, three times —
//      cold (fills the disk), BEFORE (current profile, warm disk) and AFTER
//      (the applied candidate, the same sample forgotten and requested again).
//      It is the draw thread because tex_get and tex_forget touch GL
//      textures;
//   4. comparison (ptv_decide): worse -> the previous one comes back BY
//      ITSELF and the screen says why; within the noise (no gain beyond the
//      margin) -> the previous one also comes back, `mantido_ruido`; measured
//      gain -> the profile stays and goes to disk;
//   5. diagnostic thread: report and upload.
//
// THE SPEED TEST ("Teste de velocidade", its own button) runs BY ITSELF, on
// another thread and with state outside `d`: the time of each addon's sources
// endpoint and 8 s of body from up to 3 real sources of different hosts,
// counted and discarded; the calculation that becomes "up to X GB per movie"
// lives in throughput.c. When it has run, the NUMBERS go into the report (vazao*
// keys), never a url or host.
//
// THE HIGHLIGHT SOURCE (user setting) NEVER changes by itself: the
// per-source measurement becomes a PROPOSAL written on the screen, and only
// the "Aplicar sugestao" button changes the setting — with the same retest and
// the same automatic rollback.
#include "diagnostics.h"
#include "addons.h"
#include "hero_art.h"
#include "art_fallback.h"
#include "catalog.h"
#include "notices.h"
#include "data.h"
#include "gfx.h"
#include "lang.h"
#include "settings.h"
#include "layout.h"
#include "tv_profile.h"
#include "net.h"
#include "auto_source.h"
#include "streams.h"
#include "source_filter.h"
#include "source_notice.h"
#include "throughput.h"
#include "tex_cache.h"
#include "text.h"
#include "js.h"
#include <stdatomic.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef NV_VERSION
#define NV_VERSION "dev"
#endif
#ifndef NV_DIAG_AUTO_OPT
/* ON since 22/09/2026. It stayed off while there was no retest: applying a
 * profile without comparing was inventing a gain. Now the candidate only stays
 * if the SAME sample, measured before and after through the texture cache, did
 * not get worse; if it did, the previous one comes back by itself
 * (finishComparison). -DNV_DIAG_AUTO_OPT=0 goes back to report-only mode for
 * a measurement build. */
#define NV_DIAG_AUTO_OPT 1
#endif

#define DIAG_MAX_ADDONS 16
#define DIAG_MAX_ASSETS 12
#define DIAG_TIMEOUT_S  6
#define DIAG_SESSION_MS (8u * 60u * 1000u)
#define DIAG_MANIFEST_MAX (512L * 1024L)
#define DIAG_STREAM_MAX   (1024L * 1024L)
#define DIAG_ASSET_MAX    (12L * 1024L * 1024L)
// Sample: 3 titles (the same as the video sources) and up to 10 arts through
// the cache.
#define DIAG_MAX_TITLES 3
#define DIAG_MAX_ARTS   10
// Width of the poster requested in the sample: the home's standing card (212
// dp) with decode slack. The exact number doesn't matter; what matters is that
// it is the SAME across the passes.
#define DIAG_LARG_POSTER 240.0f
// Deadline of ONE pass through the cache. 12 s covers 10 arts with a warm disk
// even on the Samsung (a 1280 background decoded in ~1.5 s, measured on 17/09);
// whatever goes beyond that counts as a failure of the pass, and does not hang
// the diagnostic.
#define DIAG_PASS_DEADLINE_MS 12000u
// If the screen leaves the stage in the middle of the passes (the side bar
// opens on top), the diagnostic thread gives up after 90 s and undoes the
// experiment by itself.
#define DIAG_PASSES_MAX_MS 90000u

typedef enum {
  DR_UNUSED = 0, DR_OK, DR_DISABLED, DR_OFFLINE, DR_AUTH,
  DR_NOT_FOUND, DR_RATE_LIMIT, DR_INVALID, DR_EMPTY, DR_SERVER,
  DR_INCOMPATIBLE
} DiagResult;

// What the automatic application did, for the screen and for the report.
typedef enum {
  DA_NONE = 0,
  DA_KEPT,          // candidate applied, retest passed on the margin (ptv_decide)
  DA_RESTORED_AUTO,  // reteste piorou: o anterior voltou sozinho
  DA_SAME,            // the candidate is what is already in force
  DA_NO_SAMPLE,      // no art to compare
  DA_NO_CHECKPOINT,   // could not write the checkpoint: nothing applied
  DA_OFF,        // build with NV_DIAG_AUTO_OPT=0
  DA_CANCELLED,        // Back in the middle: the previous one came back
  DA_RESTORED_MANUAL, // the person asked for the previous one
  DA_NOISE             // did not get worse, but did not gain beyond the margin: the previous one came
// back
} DiagApp;

// The "Aplicar sugestao" button for the highlight art.
typedef enum { DS_NONE = 0, DS_PROPOSAL, DS_TESTING, DS_KEPT, DS_UNDONE } DiagSugState;

typedef struct {
  char name_str[64];
  char host[160];
  char result[32];
  int active;
  int http;
  int bytes;
  int manifest_ms;
  int catalog_http;
  int catalog_ms;
  int catalog_ok;
  int stream_ms;
  int asset_ms;
  int asset_bytes;
  int catalog;
  int stream;
  int subtitle;
} DiagAddon;

typedef struct {
  char url[512];
  int hero;
  int made_it, ok, ms;
} DiagArt;

typedef struct {
  _Atomic int state; // 0 stopped, 1 running, 2 ready, 3 cancelled, 4 failed
  _Atomic int phase;   // 1 addons, 2 art sources, 3 cold, 4 before, 5 after, 6 upload
  _Atomic int total;
  _Atomic int made_ones;
  _Atomic int cancelled;
  _Atomic int probesReady;   // fio -> desenho: fases 1 e 2 acabaram
  _Atomic int passesReady;   // desenho -> fio: comparacao decidida
  _Atomic int experiment;     // candidate live, still without a verdict
  _Atomic int sending;
  _Atomic int sugReady;       // the suggestion thread finished the measurement
  SDL_Thread *thread, *threadSend, *threadSug;
  DiagnosticsMode mode;
  char id[40];
  DiagAddon addon[DIAG_MAX_ADDONS];
  int nAddon;
  int nAssets;
  int imagesOk;
  int imagesFailures;
  int assetsMs;
  int assetsBytes;
  char assetUrl[DIAG_MAX_ASSETS][512];
  int manifestMs;
  int catalogMs;
  int streamMs;
  int manifestOk;
  int manifestFailures;
  int catalogOk;
  int catalogFailures;
  int streamOk;
  int streamFailures;
  // Sample of titles, COPIED on the draw thread: artehero returns a static
  // buffer and cat_item changes when the catalog reloads.
  CatItem title_text[DIAG_MAX_TITLES];
  int nTitle;
  char sourceUrl[DIAG_MAX_TITLES][PTV_N_SOURCES][512];
  PtvSource source2[PTV_N_SOURCES];
  // The CARD of each title with the settings in force, and the signature of what
  // each download returned (real url + FNV of the bytes): it is what decides
  // `igual_ao_card` per source (measureSourcesOfArt).
  char cardUrl[DIAG_MAX_TITLES][512];
  char realUrl[DIAG_MAX_TITLES][PTV_N_SOURCES][600];
  unsigned long long hashArt[DIAG_MAX_TITLES][PTV_N_SOURCES];
  long bytesArt[DIAG_MAX_TITLES][PTV_N_SOURCES];
  int sourcesMs;
  // Passes through the texture cache.
  DiagArt art_img[DIAG_MAX_ARTS];
  int nArt;
  int pass;              // 0 none, 1 cold, 2 before, 3 after
  Uint32 passIni;
  int passWorst;
  long passDesp0;
  // VISIBLE art evicted from startup until the cold pass: the out-of-memory
  // signal that justifies raising the budget (ptv_decide).
  long despSession;
  PtvMeasure medCold, medBefore, medAfter;
  PtvProfile perfBefore, perfCand;
  int lockedMb;
  char *cfgBefore;         // the approved profile that was in force before (or NULL)
  DiagApp app;
  const char *reason;
  // Highlight art suggestion.
  PtvSuggestion sug;
  DiagSugState sugState;
  int sugComputed;
  int sugSourceBefore, sugDifBefore;
  char sugUrlA[DIAG_MAX_TITLES][512], sugUrlB[DIAG_MAX_TITLES][512];
  PtvMeasure sugA, sugB;
  const char *sugReason;
  int sent;
  int sendFailed;
  char logId[96];
  int intro;
  int button;
  Uint32 startMs;
  int coveragePartial;
  // The speed test finished AFTER the upload: the report was reassembled with it
  // and the "Enviar de novo" (Send again) shows up (buttonVisible).
  int throughputPending;
  char error[128];
  char report[20000];
} Diagnostics;

static Diagnostics d;
static int focusMode;
// On the goal choice: 0 = the goal cards, 1 = the speed test button below
// them (up and down swap).
static int focusLine;

// ---------------------------------------------------------------------------
// SPEED TEST (throughput.h): its OWN state, outside `d`.
//
// Outside `d` because it runs by itself, before or after the diagnostic, and
// the diagnostic's "Testar de novo" zeroes the whole `d` — the throughput
// result has to survive that to go into the report. A single thread, the same
// pattern as the others (atomic state, joined in joinThreads, canceled by Back);
// the two tests never run at the same time, so that one doesn't measure the
// network busy with the other.
#define EMPTY_BY_ADDON   3    // candidatas guardadas por addon
#define EMPTY_MAX_CAND    24
#define EMPTY_ATTEMPTS  6    // urls tocadas no maximo (resolucao + medida)
// Seconds of body per source. #ifndef only so tests/throughput.sh can shorten it.
#ifndef EMPTY_WINDOW_S
#define EMPTY_WINDOW_S    8
#endif
#define EMPTY_TITLES     2    // 2nd title only if the 1st brought no measurable source
#define EMPTY_BUDGET_MS 45000u  // past this, it doesn't start another source
// The Range starts 5 MB INTO the file: the start of an MKV/MP4 is header, and
// the CDN usually serves it from a warm cache — it would measure the cache, not
// the source.
#define EMPTY_START_BYTE (5L * 1024L * 1024L)
// Cap of bytes per source, only against a wrong calculation: the bytes are
// discarded and none of this stays in memory. 8 s at 1 Gbps is 1 GB.
#define EMPTY_CEILING_BYTES  (1536LL * 1024LL * 1024LL)

typedef enum {
  VR_OK = 0, VR_NO_ADDONS, VR_NO_SOURCES, VR_NOTICE, VR_REFUSED,
  VR_NO_REPLY, VR_BROWSER, VR_SHORT, VR_CANCELLED, VR_N
} EmptyResult;

typedef struct {
  int measured;       // 0 = off or no sources in the manifest
  int ms, http, ok;
  int sources;       // streams in the answer
  int candidates;   // with a measurable direct link
} EmptyAddon;

typedef struct {
  int kbps[THROUGHPUT_SEC_MAX];
  int n;
  ThroughputSummary r;
  int http;
  long long bytes;
  unsigned long ms;
} EmptySource;

typedef struct {
  char url[4096];
  char cab[512];
  long points;
  unsigned char above;
} EmptyCand;

typedef struct {
  _Atomic int state;     // 0 parado, 1 rodando, 2 pronto, 3 cancelado
  _Atomic int phase;       // 1 add-ons, 2 fontes
  _Atomic int total, made_ones, cancelled;
  _Atomic int nSource;     // thread -> draw: source[k] already written for k < nSource
  SDL_Thread *thread;
  int is_open;             // the screen shows the test in place of the diagnostic
  int mode;               // FONTEAUTO_*, read on the draw thread
  char title_text[EMPTY_TITLES][64];
  int nTitle;
  EmptyAddon addon[DIAG_MAX_ADDONS];
  int nAddon;
  EmptyCand cand[EMPTY_MAX_CAND];
  int nCand;
  EmptySource source2[THROUGHPUT_SOURCES_MAX];
  int tried;
  int failures[VR_N];
  int sample[THROUGHPUT_SAMPLES_MAX];
  int nSample;
  ThroughputSummary summary;
  EmptyResult result;
  Uint32 startMs, sourceIniMs;
} Throughput;

static Throughput vz;
static int quitScreen;
// THE SETTINGS SHORTCUT (Ajustes › Diagnóstico › Teste de velocidade).
// `pedido` is the message from diagnostics_open_speed to the
// diagnostics_start that comes right after; `soSpeed` is the screen
// opened ONLY for the test: no presentation, no goal choice, and the result's
// Back leaves the screen instead of falling into the choice the person never
// saw.
static int speedRequested, soSpeed;
static int introGlobal;
static int introDecided;

static const char *bottleneckMain(void);

static int presentationView(void) {
  char *brand = data_read("diagnostico-otimizacao-intro.cfg");
  int view = brand != NULL;
  free(brand);
  return view;
}

static int sessionExpired(void) {
  return d.startMs && SDL_GetTicks() - d.startMs >= DIAG_SESSION_MS;
}

static NetControl controlDiagnostics(long maxBytes) {
  NetControl c;
  c.max_bytes = maxBytes;
  c.cancelled = (volatile int *)&d.cancelled;
  return c;
}

// NO data_fs_lock AROUND data_write/ler/apagar: each one already locks
// internally, and Tizen's lock is not recursive. The two together on the draw
// thread froze the Samsung at the presentation's OK (issue #113, 1.4.2); on
// the LG the lock is empty and nothing showed. tests/diagnostics.sh turns the
// real lock on.
static void markPresentationView(void) {
  data_write("diagnostico-otimizacao-intro.cfg", "versao=1\n");
}

static void fieldSafe(char *dst, size_t cap, const char *src) {
  size_t n = 0;
  if (!dst || !cap) return;
  if (!src) src = "";
  while (*src && n + 1 < cap) {
    unsigned char c = (unsigned char)*src++;
    dst[n++] = (c < 0x20 || c == '|' || c == '=' || c == '\n' || c == '\r') ? '_' : (char)c;
  }
  dst[n] = 0;
}

static const char *resultName(DiagResult r) {
  switch (r) {
    case DR_OK: return "ok";
    case DR_DISABLED: return "desativado";
    case DR_OFFLINE: return "sem_resposta";
    case DR_AUTH: return "autenticacao";
    case DR_NOT_FOUND: return "nao_encontrado";
    case DR_RATE_LIMIT: return "limite";
    case DR_INVALID: return "invalido";
    case DR_EMPTY: return "vazio";
    case DR_SERVER: return "erro_servidor";
    case DR_INCOMPATIBLE: return "incompativel";
    default: return "desconhecido";
  }
}

static const char *appName(DiagApp a) {
  switch (a) {
    case DA_KEPT: return "aplicada";
    case DA_RESTORED_AUTO: return "restaurada_auto";
    case DA_SAME: return "ja_no_perfil";
    case DA_NO_SAMPLE: return "sem_amostra";
    case DA_NO_CHECKPOINT: return "sem_checkpoint";
    case DA_OFF: return "padrao_mantido";
    case DA_CANCELLED: return "cancelada";
    case DA_RESTORED_MANUAL: return "restaurada_manual";
    case DA_NOISE: return "mantido_ruido";
    default: return "sem_acao";
  }
}

static int jsonValid(const char *body_text) {
  const char *end_pos;
  if (!body_text || (body_text[0] != '{' && body_text[0] != '[')) return 0;
  end_pos = js_end(body_text);
  if (!end_pos || end_pos == body_text) return 0;
  while (*end_pos && (unsigned char)*end_pos <= ' ') end_pos++;
  return *end_pos == 0;
}

static DiagResult classify(int status, const char *body_text) {
  if (status == 401 || status == 403) return DR_AUTH;
  if (status == 404) return DR_NOT_FOUND;
  if (status == 429) return DR_RATE_LIMIT;
  if (status >= 500) return DR_SERVER;
  if (!body_text) return DR_OFFLINE;
  if (!body_text[0]) return DR_EMPTY;
  if (!jsonValid(body_text)) return DR_INVALID;
  return DR_OK;
}

// Id of the sample title `ordem`. Reads the COPY made on the draw thread: the
// catalog may reload while the diagnostic thread runs.
static const char *sampleTitle(int order) {
  if (d.nTitle > 0) return d.title_text[order % d.nTitle].imdb;
  return "tt0111161";
}

// The SOURCES ENDPOINT of addon `i` for movie `id`, measured. It is the SAME
// request in both tests: the diagnostic only counts time and status (and
// throws the body away); the speed test also takes from it the candidates to
// measure.
static char *downloadSourcesAddon(int i, const char *id, const NetControl *control,
                               NetMeasure *measure) {
  char url[ADD_REQUEST_URL_MAX];
  { char resource[160];
    snprintf(resource, sizeof resource, "/stream/movie/%s.json", id);
    if (!addons_build_url(i, resource, url, sizeof url)) return 0; }
  return net_download_measured_control(url, DIAG_TIMEOUT_S, NULL, control, measure);
}

static int sourcesAnswered(const char *body_text, const NetMeasure *m) {
  return body_text && m->status >= 200 && m->status < 300 && !m->limited && jsonValid(body_text);
}

static int extractUrl(const char *json, const char *field, char *dst, size_t cap) {
  const char *p, *q;
  size_t n;
  if (!json || !field || !dst || cap < 2) return 0;
  dst[0] = 0;
  p = strstr(json, field);
  if (!p) return 0;
  p = strchr(p, ':');
  if (!p) return 0;
  p++;
  while (*p == ' ' || *p == '\t') p++;
  if (*p != '"') return 0;
  p++;
  q = p;
  while (*q && *q != '"') {
    if (*q == '\\' && q[1]) q += 2; else q++;
  }
  n = (size_t)(q - p);
  if (!n || n >= cap) return 0;
  memcpy(dst, p, n);
  dst[n] = 0;
  return !strncmp(dst, "http://", 7) || !strncmp(dst, "https://", 8);
}

static void measureAsset(const char *url) {
  Uint32 start;
  long n = 0;
  char *body_text;
  NetMeasure measure;
  NetControl control = controlDiagnostics(DIAG_ASSET_MAX);
  if (!url || !*url || d.nAssets >= DIAG_MAX_ASSETS || atomic_load(&d.cancelled)) return;
  if (sessionExpired()) { d.coveragePartial = 1; return; }
  snprintf(d.assetUrl[d.nAssets], sizeof d.assetUrl[d.nAssets], "%s", url);
  start = SDL_GetTicks();
  body_text = net_download_bin_measured_control(url, DIAG_TIMEOUT_S, NULL, &control, &n, &measure);
  d.assetsMs += (int)(SDL_GetTicks() - start);
  if (body_text && n > 0) {
    d.imagesOk++;
    d.assetsBytes += (int)(n > 2147483647L ? 2147483647L : n);
  } else if (!measure.cancelled) d.imagesFailures++;
  d.nAssets++;
  if (measure.cancelled) atomic_store(&d.cancelled, 1);
  free(body_text);
}

// ONE ART FROM ONE SOURCE: resolution (only virtual url: TMDB /find or Trakt
// /search/imdb, with no cache — it is the cost that tex_cache's network thread
// pays once per title) and download, with bytes and the size read from the
// header. Outside the draw thread: only network and arithmetic.
static int measureUrlArt(const char *url, int *resolveMs, int *downloadMs,
                        long *bytes, int *w, int *h,
                        char *final, size_t nFinal, unsigned long long *hash) {
  char real[600];
  const char *target = url;
  Uint32 t0;
  long n = 0;
  char *body_text;
  NetMeasure measure;
  NetControl control = controlDiagnostics(DIAG_ASSET_MAX);
  *resolveMs = *downloadMs = 0; *bytes = 0; *w = *h = 0;
  if (!url || !*url) return 0;
  t0 = SDL_GetTicks();
  { int r = art_source_resolve(url, real, sizeof real);
    *resolveMs = (int)(SDL_GetTicks() - t0);
    if (r < 0) return 0;
    if (r > 0) target = real; }
  body_text = net_download_bin_measured_control(target, DIAG_TIMEOUT_S, NULL, &control, &n, &measure);
  *downloadMs = (int)measure.ms;
  if (measure.cancelled) atomic_store(&d.cancelled, 1);
  if (!body_text || n <= 0 || measure.status >= 400) { free(body_text); return 0; }
  *bytes = n;
  ptv_dimensions((const unsigned char *)body_text, n, w, h);
  if (final && nFinal) snprintf(final, nFinal, "%s", target);
  if (hash) *hash = art_bytes_hash(body_text, n);
  free(body_text);
  return 1;
}

// THE SAME ART AS THE CARD? Same real url (TMDB's size and Trakt's medium/full
// don't count: it is the same photo) or same bytes. The Cinemeta catalog and
// metahub by id land here by the bytes (1763947 in both in report 1669). The
// same photo RE-ENCODED (metahub x TMDB backdrop) does not: that would need
// comparing pixels, and the report says the comparison is by file.
static void keyArt(const char *u, char *k, size_t n) {
  const char *p = strstr(u, "/t/p/");
  if (p && (p = strchr(p + 5, '/')) != NULL) { snprintf(k, n, "tmdb%s", p); return; }
  if (strstr(u, "media.trakt.tv/") && ((p = strstr(u, "/medium/")) || (p = strstr(u, "/full/")))) {
    snprintf(k, n, "trakt%s", strchr(p + 1, '/')); return;
  }
  snprintf(k, n, "%s", u);
}
static int sameArt(int t, int a, int b) {
  char ka[640], kb[640];
  if (!d.realUrl[t][a][0] || !d.realUrl[t][b][0]) return 0;
  keyArt(d.realUrl[t][a], ka, sizeof ka);
  keyArt(d.realUrl[t][b], kb, sizeof kb);
  if (!strcmp(ka, kb)) return 1;
  return d.bytesArt[t][a] == d.bytesArt[t][b] && d.hashArt[t][a] == d.hashArt[t][b];
}

// The background sources (catalog, Metahub, TMDB, Trakt, Apple TV,
// anime and the other from TMDB) and the logo, per title; then the title's
// CARD — which is almost always one of the urls already measured (the
// catalog's) and so costs no download — and the comparison of each source with
// it.
static void measureSourcesOfArt(void) {
  int t, f;
  for (t = 0; t < d.nTitle; t++) {
    int card = -1;
    for (f = 1; f < PTV_N_SOURCES; f++) {
      PtvSource *s = &d.source2[f];
      int rMs, dMs, w, h;
      long b;
      if (!d.sourceUrl[t][f][0]) continue;
      if (atomic_load(&d.cancelled)) return;
      if (sessionExpired()) { d.coveragePartial = 1; return; }
      if (measureUrlArt(d.sourceUrl[t][f], &rMs, &dMs, &b, &w, &h,
                       d.realUrl[t][f], sizeof d.realUrl[t][f], &d.hashArt[t][f])) {
        s->ok++;
        s->bytes += b;
        s->downloadOkMs += dMs;
        d.bytesArt[t][f] = b;
        if (w > 0) { s->width = w; s->height_px = h; }
      } else s->failures++;
      s->resolveMs += rMs;
      s->downloadMs += dMs;
      if (dMs > s->downloadWorstMs) s->downloadWorstMs = dMs;
      d.sourcesMs += rMs + dMs;
      atomic_fetch_add(&d.made_ones, 1);
    }
    for (f = 1; f <= PTV_SOURCE_BG_MAX && card < 0; f++)
      if (d.cardUrl[t][0] && !strcmp(d.cardUrl[t], d.sourceUrl[t][f]) && d.realUrl[t][f][0]) card = f;
    if (card < 0 && d.cardUrl[t][0]) {
      // Card outside the sources (still, poster, addon url): downloads once,
      // outside the per-source times, in cell 0 (no source uses 0).
      int rMs, dMs, w, h;
      long b;
      if (measureUrlArt(d.cardUrl[t], &rMs, &dMs, &b, &w, &h,
                       d.realUrl[t][0], sizeof d.realUrl[t][0], &d.hashArt[t][0])) {
        d.bytesArt[t][0] = b;
        card = 0;
      }
    }
    if (card < 0) continue;
    for (f = 1; f <= PTV_SOURCE_BG_MAX; f++)
      if (f != card && d.realUrl[t][f][0] && sameArt(t, f, card)) d.source2[f].equal++;
    // The source that IS the card counts as equal to it, by definition.
    if (card > 0) d.source2[card].equal++;
  }
}

// ---------------------------------------------------------------------------
// PROFILE: apply, restore, persist.

static void applyProfileTex(const PtvProfile *pf, int locked) {
  // The budget only changes when there is no manual choice (Settings,
  // NV_TEX_MB_FIXED of alto-cache, NUVIO_TEX_MB): the profile changes what
  // "Automatico" means.
  if (!locked) tex_set_budget_auto_mb(pf->texMb);
  tex_set_threads_net(pf->threadsNet);
  tex_set_ceiling_hero(pf->heroLarg);
}

static void profileCurrent(PtvProfile *pf, int *locked, long *mem) {
  int mb = 0, fixed = 0;
  long m = 0;
  tex_budget_info(&mb, &m, &fixed, NULL);
  pf->texMb = mb;
  pf->threadsNet = tex_threads_net();
  pf->heroLarg = tex_ceiling_hero_profile();
  if (pf->heroLarg <= 0) pf->heroLarg = ptv_hero_max(ptv_platform(), m);
  if (locked) *locked = fixed ? mb : 0;
  if (mem) *mem = m;
}

static const char *modeName(void) {
  return d.mode == DIAG_PERF ? "desempenho" : "qualidade";
}

static void restoreBefore(void) {
  applyProfileTex(&d.perfBefore, d.lockedMb);
  printf("[diagnostics] previous profile restored: %d MB, %d threads, hero %d\n",
         d.perfBefore.texMb, d.perfBefore.threadsNet, d.perfBefore.heroLarg);
  fflush(stdout);
}

// Whoever takes the experiment undoes it. Draw thread (Back, worse retest) or
// diagnostic thread (screen off stage): the atomic swap guarantees only once.
static int undoExperiment(void) {
  if (atomic_exchange(&d.experiment, 0) != 1) return 0;
  restoreBefore();
  data_erase("diagnostico-otimizacao.checkpoint");
  return 1;
}

// Candidate live. 0 = nothing applied (d.aplicacao says why).
static int applyCandidate(void) {
  long mem = 0;
  char ck[256];
  int ok;
  profileCurrent(&d.perfBefore, &d.lockedMb, &mem);
  ptv_candidate(ptv_platform(), mem,
                d.mode == DIAG_PERF ? PTV_PERF : PTV_QUALITY,
                d.lockedMb, &d.perfCand);
#if !NV_DIAG_AUTO_OPT
  d.app = DA_OFF;
  return 0;
#endif
  if (!memcmp(&d.perfCand, &d.perfBefore, sizeof d.perfCand)) {
    d.app = DA_SAME;
    return 0;
  }
  // CHECKPOINT BEFORE TOUCHING ANYTHING: the candidate lives only in memory until
  // the verdict, so a shutdown in the middle doesn't leave it saved. The file
  // exists so the next startup knows the experiment was interrupted and erases
  // the trace, and so the report can tell it. Without being able to write it,
  // nothing changes.
  snprintf(ck, sizeof ck,
           "versao=2\nestado=experiment_pending\ntex_mb=%d\nfios_rede=%d\nheroi=%d\ntravado=%d\n",
           d.perfBefore.texMb, d.perfBefore.threadsNet, d.perfBefore.heroLarg, d.lockedMb);
  ok = data_write("diagnostico-otimizacao.checkpoint", ck);
  free(d.cfgBefore);
  d.cfgBefore = data_read("diagnostico-otimizacao.cfg");
  if (!ok) {
    snprintf(d.error, sizeof d.error, "%s", "Could not save the checkpoint");
    d.app = DA_NO_CHECKPOINT;
    return 0;
  }
  applyProfileTex(&d.perfCand, d.lockedMb);
  atomic_store(&d.experiment, 1);
  printf("[diagnostics] candidate %s live: %d MB, %d threads, hero %d (before %d/%d/%d)\n",
         modeName(), d.perfCand.texMb, d.perfCand.threadsNet, d.perfCand.heroLarg,
         d.perfBefore.texMb, d.perfBefore.threadsNet, d.perfBefore.heroLarg);
  fflush(stdout);
  return 1;
}

// The verdict has a MARGIN (ptv_decide): worse restores; within the noise it
// also goes back to the previous one, writing nothing, so the TV doesn't switch
// profile on every round; only a measured gain (or the hero that Quality asks
// for, or memory with visible art evicted) stays.
static void finishComparison(void) {
  const char *m = NULL;
  PtvDecision dec;
  if (atomic_load(&d.experiment) != 1) return;
  dec = ptv_decide(&d.perfBefore, &d.perfCand, &d.medBefore, &d.medAfter, d.despSession, &m);
  if (dec != PTV_DEC_APPLY) {
    undoExperiment();
    d.app = dec == PTV_DEC_RESTORE ? DA_RESTORED_AUTO : DA_NOISE;
    d.reason = m;
  } else {
    char cfg[256];
    atomic_store(&d.experiment, 0);
    ptv_serialize(&d.perfCand, modeName(), cfg, sizeof cfg);
    data_write("diagnostico-otimizacao.cfg", cfg);
    data_erase("diagnostico-otimizacao.checkpoint");
    d.app = DA_KEPT;
  }
  printf("[diagnostics] retest: before %d ms/%d failures/worst %d ms, after %d ms/%d failures/worst %d ms -> %s%s%s\n",
         d.medBefore.artsMs, d.medBefore.failures, d.medBefore.worstFrameMs,
         d.medAfter.artsMs, d.medAfter.failures, d.medAfter.worstFrameMs,
         appName(d.app), m ? ": " : "", m ? m : "");
  fflush(stdout);
}

// "Restaurar anterior" (Restore previous), after a profile was kept.
static void restoreManual(void) {
  if (d.app != DA_KEPT) return;
  restoreBefore();
  if (d.cfgBefore) data_write("diagnostico-otimizacao.cfg", d.cfgBefore);
  else data_erase("diagnostico-otimizacao.cfg");
  d.app = DA_RESTORED_MANUAL;
}

// ---------------------------------------------------------------------------
// PASSES THROUGH THE TEXTURE CACHE (draw thread).

static void buildSampleArts(void) {
  int i, t, source2 = settings_hero_source(), dif = settings_hero_art_different();
  d.nArt = 0;
  // The HIGHLIGHT BACKGROUND with the settings in force: it is the most
  // expensive art the app asks for (1920 on the LG) and the one that depends on
  // the hero cap.
  for (t = 0; t < d.nTitle && d.nArt < DIAG_MAX_ARTS; t++) {
    const char *u = hero_art_url_highlight(&d.title_text[t], source2, dif);
    if (!u || !*u) continue;
    snprintf(d.art_img[d.nArt].url, sizeof d.art_img[d.nArt].url, "%s", u);
    d.art_img[d.nArt++].hero = 1;
  }
  for (i = 0; i < cat_n() && d.nArt < DIAG_MAX_ARTS; i++) {
    const CatItem *c = cat_item(i);
    int j, repeated2 = 0;
    if (!c || !c->poster[0]) continue;
    for (j = 0; j < d.nArt; j++) if (!strcmp(d.art_img[j].url, c->poster)) repeated2 = 1;
    if (repeated2) continue;
    snprintf(d.art_img[d.nArt].url, sizeof d.art_img[d.nArt].url, "%s", c->poster);
    d.art_img[d.nArt++].hero = 0;
  }
  // Without a catalog (first opening, empty account): the manifests' assets.
  for (i = 0; i < d.nAssets && d.nArt < DIAG_MAX_ARTS; i++) {
    if (!d.assetUrl[i][0]) continue;
    snprintf(d.art_img[d.nArt].url, sizeof d.art_img[d.nArt].url, "%s", d.assetUrl[i]);
    d.art_img[d.nArt++].hero = 0;
  }
}

static void forgetSample(void) {
  int i;
  for (i = 0; i < d.nArt; i++) tex_forget(d.art_img[i].url);
}

static void passStart(int which) {
  int i;
  d.pass = which;
  d.passIni = SDL_GetTicks();
  d.passWorst = 0;
  d.passDesp0 = tex_dumps_hot_total;
  for (i = 0; i < d.nArt; i++) { d.art_img[i].made_it = 0; d.art_img[i].ok = 0; d.art_img[i].ms = 0; }
  atomic_store(&d.phase, 2 + which);
}

// 1 when the pass finished, with `m` filled in.
static int passStep(PtvMeasure *m) {
  Uint32 now = SDL_GetTicks(), dt = now - d.passIni;
  int i, pend = 0, bigger = 0;
  for (i = 0; i < d.nArt; i++) {
    DiagArt *a = &d.art_img[i];
    GLuint t;
    if (a->made_it) continue;
    t = a->hero ? tex_get_hero(a->url) : tex_get_larg(a->url, DIAG_LARG_POSTER);
    if (t) { a->made_it = 1; a->ok = 1; a->ms = (int)dt; }
    else if (tex_failed(a->url)) { a->made_it = 1; a->ok = 0; }
    else pend++;
  }
  if (pend && dt < DIAG_PASS_DEADLINE_MS) return 0;
  memset(m, 0, sizeof *m);
  for (i = 0; i < d.nArt; i++) {
    if (d.art_img[i].ok) { m->ready++; if (d.art_img[i].ms > bigger) bigger = d.art_img[i].ms; }
    else m->failures++;
  }
  m->artsMs = pend ? (int)dt : bigger;
  m->worstFrameMs = d.passWorst;
  m->dumpsHot = (int)(tex_dumps_hot_total - d.passDesp0);
  return 1;
}

static void passesAdvance(void) {
  PtvMeasure m;
  if (!d.pass) {
    buildSampleArts();
    if (!d.nArt) {
      d.app = DA_NO_SAMPLE;
      atomic_store(&d.passesReady, 1);
      return;
    }
    d.despSession = tex_dumps_hot_total;
    passStart(1);
    return;
  }
  if (!passStep(&m)) return;
  if (d.pass == 1) {
    d.medCold = m;
    forgetSample();
    passStart(2);
  } else if (d.pass == 2) {
    d.medBefore = m;
    if (!applyCandidate()) { d.pass = 0; atomic_store(&d.passesReady, 1); return; }
    forgetSample();
    passStart(3);
  } else {
    d.medAfter = m;
    finishComparison();
    d.pass = 0;
    atomic_store(&d.passesReady, 1);
  }
}

// ---------------------------------------------------------------------------
// SUGGESTION FOR THE HIGHLIGHT ART.

// Which of the measured sources this url is, for title `t`. Matches by the
// exact url that was measured; without a match, by host.
static int sourceDaUrl(int t, const char *u) {
  int f;
  if (!u) return 0;
  for (f = 1; f <= PTV_SOURCE_BG_MAX; f++)
    if (d.sourceUrl[t][f][0] && !strcmp(d.sourceUrl[t][f], u)) return f;
  return ptv_source_da_url(u);
}

static void computeSuggestion(void) {
  int source2 = settings_hero_source(), dif = settings_hero_art_different();
  int hero, card, t;
  d.sugState = DS_NONE;
  if (!d.nTitle) return;
  hero = sourceDaUrl(0, hero_art_url_highlight(&d.title_text[0], source2, dif));
  card = dif ? PTV_SOURCE_CATALOG
             : sourceDaUrl(0, hero_art_url_card_source(&d.title_text[0], source2, dif));
  // With another art, the card and the catalog; what counts as "equal" was
  // already measured per title (PtvSource.iguais), and the card's source is so by
  // definition.
  if (!ptv_suggest_highlight(d.source2, hero, card, source2, dif, &d.sug)) return;
  // THE SAME PHOTO AS THE CARD DOES NOT COUNT AS ANOTHER ART
  // (hero_art_url_highlight): the proposed source may fall back to the slow one
  // for some title. It checks over the whole sample; if it falls back, the
  // proposal becomes turning the other art off.
  if (d.sug.different)
    for (t = 0; t < d.nTitle; t++)
      if (sourceDaUrl(t, hero_art_url_highlight(&d.title_text[t], d.sug.source2, 1)) == d.sug.slow) {
        d.sug.different = 0;
        d.sug.source2 = source2;
        break;
      }
  d.sugState = DS_PROPOSAL;
}

static int suggestionWorker(void *arg) {
  int rep, t;
  (void)arg;
  memset(&d.sugA, 0, sizeof d.sugA);
  memset(&d.sugB, 0, sizeof d.sugB);
  // A and B INTERLEAVED, two rounds: the TV's network oscillates over time, and
  // measuring all the As and then all the Bs would attribute the oscillation to
  // the source.
  for (rep = 0; rep < 2; rep++)
    for (t = 0; t < d.nTitle; t++) {
      int k;
      for (k = 0; k < 2; k++) {
        const char *u = k ? d.sugUrlB[t] : d.sugUrlA[t];
        PtvMeasure *m = k ? &d.sugB : &d.sugA;
        int rMs, dMs, w, h;
        long b;
        if (!u[0] || atomic_load(&d.cancelled)) continue;
        if (measureUrlArt(u, &rMs, &dMs, &b, &w, &h, NULL, 0, NULL)) m->ready++;
        else m->failures++;
        m->artsMs += rMs + dMs;
      }
    }
  atomic_store(&d.sugReady, 1);
  return 0;
}

static void applySuggestion(void) {
  int t;
  if (d.sugState != DS_PROPOSAL || d.threadSug) return;
  d.sugSourceBefore = settings_hero_source();
  d.sugDifBefore = settings_hero_art_different();
  for (t = 0; t < d.nTitle; t++) {
    const char *a = hero_art_url_highlight(&d.title_text[t], d.sugSourceBefore, d.sugDifBefore);
    snprintf(d.sugUrlA[t], sizeof d.sugUrlA[t], "%s", a ? a : "");
  }
  for (t = 0; t < d.nTitle; t++) {
    const char *b = hero_art_url_highlight(&d.title_text[t], d.sug.source2, d.sug.different);
    snprintf(d.sugUrlB[t], sizeof d.sugUrlB[t], "%s", b ? b : "");
  }
  settings_set_highlight(d.sug.source2, d.sug.different);
  atomic_store(&d.cancelled, 0);
  atomic_store(&d.sugReady, 0);
  d.sugState = DS_TESTING;
  d.threadSug = SDL_CreateThread(suggestionWorker, "nuvio-diag-arte", NULL);
  if (!d.threadSug) {
    settings_set_highlight(d.sugSourceBefore, d.sugDifBefore);
    d.sugState = DS_UNDONE;
    d.sugReason = "Could not start the test";
  }
}

static void finishSuggestion(void) {
  const char *m = NULL;
  if (d.threadSug) { SDL_WaitThread(d.threadSug, NULL); d.threadSug = NULL; }
  if (ptv_after_worst(&d.sugA, &d.sugB, &m) || atomic_load(&d.cancelled)) {
    settings_set_highlight(d.sugSourceBefore, d.sugDifBefore);
    d.sugState = DS_UNDONE;
    d.sugReason = m ? m : "The test was cancelled.";
  } else d.sugState = DS_KEPT;
  printf("[diagnostics] highlight suggestion: before %d ms/%d failures, after %d ms/%d failures -> %s\n",
         d.sugA.artsMs, d.sugA.failures, d.sugB.artsMs, d.sugB.failures,
         d.sugState == DS_KEPT ? "kept" : "undone");
  fflush(stdout);
}

// ---------------------------------------------------------------------------
// REPORT AND DIAGNOSTIC THREAD.

static const char *throughputName(EmptyResult r) {
  static const char *const NAMES[VR_N] = {
    "ok", "sem_addons", "sem_fontes", "aviso", "recusado", "sem_resposta",
    "navegador", "curto", "cancelado"
  };
  return r >= 0 && r < VR_N ? NAMES[r] : "desconhecido";
}

static void buildReport(void) {
  int texItems = 0, texPend = 0, texHot = 0, texSlots = 0;
  int texMb = 0, threads = 0, threadsMax = 0, i;
  long texBytes = 0, texLimit = 0, memTotal = 0;
  char *p = d.report;
  size_t left = sizeof d.report;
  int wrote;
  tex_stats(&texItems, &texPend, &texBytes, &texHot, NULL);
  tex_budget_info(&texMb, &memTotal, NULL, &texSlots);
  texLimit = tex_budget_bytes();
  tex_threads_info(&threads, &threadsMax);
  d.report[0] = 0;
#define APPENDS(...) do { wrote = snprintf(p, left, __VA_ARGS__); \
    if (wrote > 0 && (size_t)wrote < left) { p += wrote; left -= (size_t)wrote; } } while (0)
  APPENDS("diagnostico=v2\nid=%s\nversao=%s\nmodo=%s\naddons=%d\nmanifest_ok=%d\nmanifest_falhas=%d\nmanifest_ms=%d\ncatalog_ok=%d\ncatalog_falhas=%d\ncatalog_ms=%d\nassets=%d\nassets_ok=%d\nassets_falhas=%d\nassets_ms=%d\nassets_bytes=%d\nstreams_ok=%d\nstreams_falhas=%d\nstreams_ms=%d\ntex_itens=%d\ntex_pendentes=%d\ntex_quentes=%d\ntex_bytes=%ld\ntex_limite=%ld\ntex_orcamento_mb=%d\nmem_total_mb=%ld\nthreads_usadas=%d\nthreads_disponiveis=%d\ngargalo=%s\naplicacao=%s\ncobertura=%s\n",
    d.id, NV_VERSION, modeName(), d.nAddon, d.manifestOk, d.manifestFailures, d.manifestMs,
    d.catalogOk, d.catalogFailures, d.catalogMs, d.nAssets, d.imagesOk,
    d.imagesFailures, d.assetsMs, d.assetsBytes, d.streamOk, d.streamFailures,
    d.streamMs, texItems, texPend, texHot, texBytes, texLimit, texMb,
    memTotal, threads, threadsMax, bottleneckMain(), appName(d.app),
    d.coveragePartial ? "parcial" : "completa");
  APPENDS("perfil_antes=%d|%d|%d\nperfil_candidato=%d|%d|%d\ntravado_mb=%d\n",
             d.perfBefore.texMb, d.perfBefore.threadsNet, d.perfBefore.heroLarg,
             d.perfCand.texMb, d.perfCand.threadsNet, d.perfCand.heroLarg, d.lockedMb);
  APPENDS("amostra_artes=%d\nartes_frio_ms=%d\nartes_antes_ms=%d\nartes_depois_ms=%d\nartes_falhas_antes=%d\nartes_falhas_depois=%d\npior_quadro_antes_ms=%d\npior_quadro_depois_ms=%d\ndespejos_quentes_depois=%d\nmotivo=%s\n",
             d.nArt, d.medCold.artsMs, d.medBefore.artsMs, d.medAfter.artsMs,
             d.medBefore.failures, d.medAfter.failures, d.medBefore.worstFrameMs,
             d.medAfter.worstFrameMs, d.medAfter.dumpsHot, d.reason ? d.reason : "");
  // New keys (23/09): what ptv_decide used beyond the ones above. An old
  // report doesn't have them; the aggregator reads both forms.
  APPENDS("despejos_quentes_antes=%d\ndespejos_quentes_sessao=%ld\nmargem_ganho=%d%%|%dms\n",
             d.medBefore.dumpsHot, d.despSession, PTV_GAIN_PCT, PTV_GAIN_MIN_MS);
  APPENDS("destaque_fonte=%d\ndestaque_diferente=%d\n", settings_hero_source(),
             settings_hero_art_different());
  for (i = 1; i < PTV_N_SOURCES; i++) {
    const PtvSource *f = &d.source2[i];
    // `iguais` = in how many titles the art was the same as the card; the logo is
    // not a background and is always 0. A source not measured (no key, not an
    // anime, no year for Apple) comes out with ok=0 and falhas=0.
    // download_ms is still the SUM (the aggregator and old reports read it that
    // way); download_medio_ms (only the ones that succeeded) and
    // download_pior_ms (one request) go at the end, so an exceeded deadline
    // doesn't hide in the sum. -1 = no download succeeded.
    APPENDS("arte_fonte=%s|ok=%d|falhas=%d|resolve_ms=%d|download_ms=%d|bytes=%ld|largura=%d|altura=%d|iguais=%d|igual_ao_card=%d|download_medio_ms=%d|download_pior_ms=%d\n",
               ptv_source_name(i), f->ok, f->failures, f->resolveMs, f->downloadMs,
               f->bytes, f->width, f->height_px, f->equal, f->equal > 0,
               f->ok > 0 ? f->downloadOkMs / f->ok : -1, f->downloadWorstMs);
  }
  if (d.sugState == DS_PROPOSAL)
    APPENDS("sugestao_destaque=alvo:%s|diferente:%d|lenta:%s|ms_lenta=%d|base:%s|ms_base=%d|motivo:%s\n",
               ptv_source_name(d.sug.target > 0 ? d.sug.target : d.sug.source2), d.sug.different,
               ptv_source_name(d.sug.slow), d.sug.msSlow, ptv_source_name(d.sug.base), d.sug.msBase,
               d.sug.reason == PTV_REASON_SAME ? "igual_ao_card" : "lenta");
  else APPENDS("sugestao_destaque=-\n");
  for (i = 0; i < d.nAddon && left > 40; i++) {
    DiagAddon *a = &d.addon[i];
    APPENDS("addon=%s|host=%s|active=%d|result=%s|http=%d|bytes=%d|manifest_ms=%d|catalog_http=%d|catalog_ms=%d|catalog_ok=%d|stream_ms=%d|asset_ms=%d|catalog=%d|stream=%d|subtitle=%d\n",
               a->name_str, a->host, a->active, a->result, a->http,
               a->bytes, a->manifest_ms, a->catalog_http, a->catalog_ms,
               a->catalog_ok, a->stream_ms, a->asset_ms,
               a->catalog, a->stream, a->subtitle);
  }
  // SPEED TEST, when it ran on this screen. NUMBERS ONLY: no url, host, token
  // or title — the addon and the source go by NUMBER (addon N is the N-th
  // addon= line above, when the diagnostic also ran).
  if (atomic_load(&vz.state) == 2) {
    int nf = atomic_load(&vz.nSource);
    APPENDS("vazao=v1\nvazao_resultado=%s\nvazao_modo=%s\nvazao_mediana_kbps=%d\nvazao_p20_kbps=%d\nvazao_otimo_kbps=%d\nvazao_maximo_kbps=%d\nvazao_amostras=%d\nvazao_fontes_medidas=%d\nvazao_fontes_tentadas=%d\nvazao_candidatas=%d\n",
               throughputName(vz.result), vz.mode == AUTO_SOURCE_FIRST ? "primeira" : "melhor",
               vz.summary.medianKbps, vz.summary.p20Kbps, vz.summary.greatKbps,
               vz.summary.maxKbps, vz.nSample, nf, vz.tried, vz.nCand);
    APPENDS("vazao_falhas=aviso:%d|recusado:%d|sem_resposta:%d|navegador:%d|curto:%d\n",
               vz.failures[VR_NOTICE], vz.failures[VR_REFUSED], vz.failures[VR_NO_REPLY],
               vz.failures[VR_BROWSER], vz.failures[VR_SHORT]);
    for (i = 0; i < nf && left > 40; i++) {
      const EmptySource *f = &vz.source2[i];
      APPENDS("vazao_fonte=%d|mediana_kbps=%d|p20_kbps=%d|segundos=%d|mb=%lld|http=%d\n",
                 i + 1, f->r.medianKbps, f->r.p20Kbps, f->n, f->bytes / 1000000LL, f->http);
    }
    for (i = 0; i < vz.nAddon && left > 40; i++) {
      const EmptyAddon *a = &vz.addon[i];
      if (!a->measured) continue;
      APPENDS("vazao_addon=%d|ms=%d|http=%d|ok=%d|streams=%d|diretas=%d\n",
                 i + 1, a->ms, a->http, a->ok, a->sources, a->candidates);
    }
  }
#undef APPENDS
}

static int diagnosticsWorker(void *arg) {
  int i;
  int catalogTested = 0, streamTested = 0;
  NetControl control;
  (void)arg;
  d.nAddon = addons_n();
  if (d.nAddon > DIAG_MAX_ADDONS) d.nAddon = DIAG_MAX_ADDONS;
  { int urls = 0, t, f;
    for (t = 0; t < d.nTitle; t++)
      for (f = 1; f < PTV_N_SOURCES; f++) if (d.sourceUrl[t][f][0]) urls++;
    atomic_store(&d.total, d.nAddon + urls); }
  atomic_store(&d.phase, 1);
  control = controlDiagnostics(DIAG_MANIFEST_MAX);
  for (i = 0; i < d.nAddon; i++) {
    DiagAddon *a = &d.addon[i];
    const char *base = addons_base(i);
    char url[ADD_REQUEST_URL_MAX], safe[200], *body_text;
    int status = 0;
    NetMeasure measure;
    memset(a, 0, sizeof *a);
    fieldSafe(a->name_str, sizeof a->name_str, addons_name(i));
    net_url_public(base, safe, sizeof safe);
    fieldSafe(a->host, sizeof a->host, safe);
    a->active = addons_active(i);
    if (sessionExpired()) { d.coveragePartial = 1; break; }
    if (!a->active) {
      snprintf(a->result, sizeof a->result, "%s", resultName(DR_DISABLED));
      atomic_fetch_add(&d.made_ones, 1);
      continue;
    }
    if (!addons_build_url(i, "/manifest.json", url, sizeof url)) {
      atomic_fetch_add(&d.made_ones, 1);
      continue;
    }
    body_text = net_download_measured_control(url, DIAG_TIMEOUT_S, NULL, &control, &measure);
    a->manifest_ms = (int)measure.ms;
    d.manifestMs += a->manifest_ms;
    a->http = measure.status;
    status = measure.status;
    if (body_text) a->bytes = (int)measure.bytes;
    { DiagResult r = classify(status, body_text);
      if (r == DR_OK) d.manifestOk++;
      else if (r != DR_DISABLED) d.manifestFailures++;
      snprintf(a->result, sizeof a->result, "%s", resultName(r));
      if (body_text && jsonValid(body_text) && body_text[0] == '{') {
        addons_manifest_read(i, body_text);
        a->catalog = addons_provides(i, ADD_CATALOG);
        a->stream = addons_provides(i, ADD_STREAM);
        a->subtitle = addons_provides(i, ADD_SUBTITLE);
        if (r == DR_OK && !a->catalog && !a->stream && !a->subtitle)
          snprintf(a->result, sizeof a->result, "%s", resultName(DR_INCOMPATIBLE));
      }
    }
    if (measure.cancelled) {
      atomic_store(&d.cancelled, 1);
      free(body_text);
      break;
    }
    if (body_text && jsonValid(body_text) && body_text[0] == '{') {
      if (a->catalog && catalogTested < 6 && !sessionExpired()) {
        char catalogUrl[800];
        char *catalog;
        snprintf(catalogUrl, sizeof catalogUrl, "%s/catalog/movie/%s.json", base,
                 sampleTitle(catalogTested));
        control = controlDiagnostics(2L * 1024L * 1024L);
        catalog = net_download_measured_control(catalogUrl, DIAG_TIMEOUT_S, NULL, &control, &measure);
        a->catalog_http = measure.status;
        a->catalog_ms = (int)measure.ms;
        a->catalog_ok = catalog && !measure.limited && jsonValid(catalog);
        d.catalogMs += a->catalog_ms;
        if (a->catalog_ok) d.catalogOk++; else d.catalogFailures++;
        catalogTested++;
        if (measure.cancelled) atomic_store(&d.cancelled, 1);
        free(catalog);
      }
      if (a->stream && streamTested < 6 && !sessionExpired()) {
        char *streams;
        control = controlDiagnostics(DIAG_STREAM_MAX);
        streams = downloadSourcesAddon(i, sampleTitle(streamTested), &control, &measure);
        a->stream_ms = (int)measure.ms;
        d.streamMs += a->stream_ms;
        if (sourcesAnswered(streams, &measure)) d.streamOk++;
        else d.streamFailures++;
        streamTested++;
        if (measure.cancelled) atomic_store(&d.cancelled, 1);
        free(streams);
      }
      if (d.nAssets < DIAG_MAX_ASSETS) {
        char asset[800];
        if (extractUrl(body_text, "logo", asset, sizeof asset)) measureAsset(asset);
        if (extractUrl(body_text, "poster", asset, sizeof asset)) measureAsset(asset);
        if (extractUrl(body_text, "background", asset, sizeof asset)) measureAsset(asset);
      }
    }
    free(body_text);
    atomic_fetch_add(&d.made_ones, 1);
    if (atomic_load(&d.cancelled)) break;
    if (sessionExpired()) { d.coveragePartial = 1; break; }
  }
  if (!atomic_load(&d.cancelled)) {
    atomic_store(&d.phase, 2);
    measureSourcesOfArt();
  }
  // Hands over to the draw thread (passes through the cache and comparison) and
// waits.
  atomic_store(&d.probesReady, 1);
  { Uint32 ini = SDL_GetTicks();
    while (!atomic_load(&d.passesReady) && !atomic_load(&d.cancelled)) {
      if (SDL_GetTicks() - ini > DIAG_PASSES_MAX_MS) {
        // The screen left the stage in the middle: without a verdict, the candidate
// doesn't stay.
        atomic_store(&d.cancelled, 1);
        if (undoExperiment()) d.app = DA_CANCELLED;
        break;
      }
      SDL_Delay(30);
    } }
  if (!atomic_load(&d.cancelled)) {
    atomic_store(&d.phase, 6);
    buildReport();
    data_write("diagnostico-otimizacao.txt", d.report);
    printf("[diagnostics] report start id=%s addons=%d assets=%d streams_ok=%d streams_failures=%d app=%s\n",
           d.id, d.nAddon, d.nAssets, d.streamOk, d.streamFailures, appName(d.app));
    printf("[diagnostics] report end\n");
    fflush(stdout);
    // The report goes on through an upload of its own, with the correlated
    // execution. The session's general log doesn't enter this path. It only
    // counts as sent with the response's `log_id` (notices.c:
    // extractLogId).
    d.sent = notices_send_diagnostics(d.id, d.report,
                                          d.logId, sizeof d.logId);
    d.sendFailed = !d.sent;
  }
  if (atomic_load(&d.cancelled)) atomic_store(&d.state, 3);
  else atomic_store(&d.state, 2);
  return 0;
}

static int sendWorker(void *arg) {
  (void)arg;
  d.sent = notices_send_diagnostics(d.id, d.report,
                                        d.logId, sizeof d.logId);
  d.sendFailed = !d.sent;
  if (d.sent) d.throughputPending = 0;
  atomic_store(&d.sending, 0);
  return 0;
}

// ---------------------------------------------------------------------------
// SPEED TEST: own thread (throughputWorker), state in `v`.
//
// 1. add-ons: each active addon's sources endpoint (downloadSourcesAddon, same as
//    the diagnostic's), with each one's response time; of the sources that come
//    back, up to 3 per addon remain, in the order of the automatic source;
// 2. sources: the candidates of all addons, again in the automatic-source order
//    (stream_points + auto_source_queue, the Settings mode), and up to 3 of them
//    from DIFFERENT HOSTS — link resolved the way source verification does it,
//    and 8 s of body counted and discarded (net_measure_throughput);
// 3. the calculation (throughput_summarize): median and p20 of all per-second samples.
//
// DIRECT LINK ONLY: a torrent without url (infoHash only) would require telling
// the debrid to resolve it, and a source marked as not cached would tell the
// service to DOWNLOAD (#130). A notice link (slate, downloading.mp4, error clip)
// would measure the notice server. All three are left out before any request,
// and so is what "Hide bad sources" would not play.

// Splits the proxyHeaders ("Name: value" per line) into a vector for net.h,
// like playlistEmpty in streams.c. `copia` holds the lines.
static const char *const *vecHeaders(const char *cab, char *copy, size_t n,
                                          const char **vet, int max) {
  char *l, *ctx = NULL;
  int k = 0;
  if (!cab || !*cab) return NULL;
  snprintf(copy, n, "%s", cab);
  for (l = strtok_r(copy, "\n", &ctx); l && k < max - 1; l = strtok_r(NULL, "\n", &ctx))
    vet[k++] = l;
  vet[k] = NULL;
  return k ? vet : NULL;
}

static int candidateMeasurable(const Stream *s) {
  return s->url[0] && !strncmp(s->url, "http", 4) && !s->outsideCache &&
         !source_notice(s->url) &&
         !(settings_hide_bad_sources() && (source_is_cam(s) || source_is_lure(s) || source_few_seeders(s)));
}

// Up to EMPTY_BY_ADDON sources of this addon, in the order the automatic mode
// would try them. Returns how many entered vz.cand.
static int collectCandidates(const Stream *list, int n) {
  long *pts;
  unsigned char *above, *outside;
  int queue[EMPTY_BY_ADDON], nf, q, entered = 0;
  if (n < 1 || vz.nCand >= EMPTY_MAX_CAND) return 0;
  pts = malloc(sizeof *pts * (size_t)n);
  above = calloc((size_t)n, 1);
  outside = calloc((size_t)n, 1);
  if (!pts || !above || !outside) { free(pts); free(above); free(outside); return 0; }
  for (q = 0; q < n; q++) {
    pts[q] = stream_points(&list[q]);
    above[q] = (unsigned char)!stream_fits_no_ceiling(&list[q]);
    outside[q] = (unsigned char)!candidateMeasurable(&list[q]);
  }
  nf = auto_source_queue(vz.mode, n, -1, pts, above, outside, EMPTY_BY_ADDON, queue);
  for (q = 0; q < nf && vz.nCand < EMPTY_MAX_CAND; q++) {
    EmptyCand *c = &vz.cand[vz.nCand++];
    snprintf(c->url, sizeof c->url, "%s", list[queue[q]].url);
    snprintf(c->cab, sizeof c->cab, "%s", list[queue[q]].headers);
    c->points = pts[queue[q]];
    c->above = above[queue[q]];
    entered++;
  }
  free(pts); free(above); free(outside);
  return entered;
}

static void throughputAddons(void) {
  NetControl ctl;
  int t, i;
  ctl.max_bytes = DIAG_STREAM_MAX;
  ctl.cancelled = (volatile int *)&vz.cancelled;
  for (t = 0; t < vz.nTitle && !vz.nCand; t++) {
    for (i = 0; i < vz.nAddon; i++) {
      EmptyAddon *a = &vz.addon[i];
      NetMeasure m;
      Stream *list = NULL;
      char *body_text;
      int n = 0;
      if (atomic_load(&vz.cancelled)) return;
      if (!addons_active(i) || (addons_probed(i) && !addons_provides(i, ADD_STREAM))) {
        if (t == 0) atomic_fetch_add(&vz.made_ones, 1);
        continue;
      }
      body_text = downloadSourcesAddon(i, vz.title_text[t], &ctl, &m);
      if (m.cancelled) { free(body_text); atomic_store(&vz.cancelled, 1); return; }
      if (sourcesAnswered(body_text, &m)) n = stream_extract(body_text, addons_name(i), &list);
      if (n < 0) n = 0;
      // The time per addon is that of the 1st title: the 2nd only exists when no
      // addon brought a measurable source, and adding the two would measure
      // something else.
      if (t == 0) {
        a->measured = 1;
        a->ms = (int)m.ms;
        a->http = m.status;
        a->ok = sourcesAnswered(body_text, &m);
      }
      if (n > a->sources) a->sources = n;
      a->candidates += collectCandidates(list, n);
      if (t == 0) {
        printf("[throughput] addon %d: %d ms, HTTP %d, %d sources, %d with a direct link\n",
               i + 1, a->ms, a->http, n, a->candidates);
        fflush(stdout);
        atomic_fetch_add(&vz.made_ones, 1);
      }
      free(list);
      free(body_text);
    }
  }
}

// Failure category of a measurement, for the screen and the report.
static EmptyResult crashDaMeasure(const NetThroughput *r, int samples) {
  if (r->cancelled) return VR_CANCELLED;
  if (r->status >= 400) return VR_REFUSED;
  if (r->error == -1) return VR_BROWSER;
  if (!r->status) return VR_NO_REPLY;
  return samples > 0 ? VR_OK : VR_SHORT;
}

static int measureOneSource(const EmptyCand *c, char hosts[][96], int nHosts) {
  char end_pos[4096], end2[4096], copy[512], host[96];
  const char *vet[8];
  const char *const *cab = vecHeaders(c->cab, copy, sizeof copy, vet, 8);
  const char *target = c->url;
  EmptySource *f = &vz.source2[atomic_load(&vz.nSource)];
  NetThroughput r;
  int n, k;
  EmptyResult cat;
  vz.tried++;
  // RESOLVED THE WAY SOURCE VERIFICATION RESOLVES (verifyOne in streams.c):
  // the addon's link redirects to the debrid's CDN, and it is that end that
  // says whether it is a notice and which host it is. A source with
  // proxyHeaders goes direct (the resolution sends no header, and the CDN that
  // checks Referer would refuse).
  if (!cab) {
    if (net_url_final(c->url, DIAG_TIMEOUT_S, end_pos, sizeof end_pos)) target = end_pos;
    else {
#ifdef __EMSCRIPTEN__
      vz.failures[VR_BROWSER]++;
#else
      vz.failures[VR_NO_REPLY]++;
#endif
      printf("[throughput] source %d/%d: the link didn't resolve\n", vz.tried, EMPTY_ATTEMPTS);
      fflush(stdout);
      return 0;
    }
  }
  if (source_notice(target)) {
    vz.failures[VR_NOTICE]++;
    printf("[throughput] source %d/%d: notice link, not measured\n", vz.tried, EMPTY_ATTEMPTS);
    fflush(stdout);
    return 0;
  }
  throughput_host(target, host, sizeof host);
  for (k = 0; k < nHosts; k++)
    if (!strcmp(hosts[k], host)) return -1;   // host already measured: the next one
  memset(f, 0, sizeof *f);
  vz.sourceIniMs = SDL_GetTicks();
  n = net_measure_throughput(target, cab, EMPTY_WINDOW_S, EMPTY_START_BYTE, EMPTY_CEILING_BYTES,
                       (volatile int *)&vz.cancelled, f->kbps, THROUGHPUT_SEC_MAX, &r,
                       end2, sizeof end2);
  // 416: the file is smaller than the offset. From the start, then.
  if (r.status == 416 && !r.cancelled)
    n = net_measure_throughput(target, cab, EMPTY_WINDOW_S, 0, EMPTY_CEILING_BYTES,
                         (volatile int *)&vz.cancelled, f->kbps, THROUGHPUT_SEC_MAX, &r,
                         end2, sizeof end2);
  if (r.cancelled) { atomic_store(&vz.cancelled, 1); return 0; }
  if (n > 0 && end2[0] && source_notice(end2)) {
    vz.failures[VR_NOTICE]++;
    printf("[throughput] source %d/%d: redirected to a notice, discarded\n", vz.tried, EMPTY_ATTEMPTS);
    fflush(stdout);
    return 0;
  }
  cat = crashDaMeasure(&r, n);
  if (cat != VR_OK) {
    vz.failures[cat]++;
    printf("[throughput] source %d/%d: no measure (HTTP %d, error %d)\n", vz.tried,
           EMPTY_ATTEMPTS, r.status, r.error);
    fflush(stdout);
    return 0;
  }
  f->n = n;
  f->http = r.status;
  f->bytes = r.bytes;
  f->ms = r.ms;
  throughput_summarize(f->kbps, n, &f->r);
  for (k = 0; k < n && vz.nSample < THROUGHPUT_SAMPLES_MAX; k++) vz.sample[vz.nSample++] = f->kbps[k];
  snprintf(hosts[nHosts], 96, "%s", host);
  printf("[throughput] source %d/%d: %.1f Mbps median, p20 %.1f, %lu s, %lld MB\n",
         atomic_load(&vz.nSource) + 1, THROUGHPUT_SOURCES_MAX, f->r.medianKbps / 1000.0,
         f->r.p20Kbps / 1000.0, (f->ms + 500UL) / 1000UL, f->bytes / 1000000LL);
  fflush(stdout);
  atomic_fetch_add(&vz.nSource, 1);
  atomic_fetch_add(&vz.made_ones, 1);
  return 1;
}

static void throughputSources(void) {
  long pts[EMPTY_MAX_CAND];
  unsigned char above[EMPTY_MAX_CAND];
  int queue[EMPTY_MAX_CAND], nf, q;
  char hosts[THROUGHPUT_SOURCES_MAX][96];
  for (q = 0; q < vz.nCand; q++) { pts[q] = vz.cand[q].points; above[q] = vz.cand[q].above; }
  nf = auto_source_queue(vz.mode, vz.nCand, -1, pts, above, NULL, EMPTY_MAX_CAND, queue);
  for (q = 0; q < nf; q++) {
    int nSource = atomic_load(&vz.nSource);
    if (nSource >= THROUGHPUT_SOURCES_MAX || vz.tried >= EMPTY_ATTEMPTS) break;
    if (atomic_load(&vz.cancelled)) break;
    // Budget: with one source measured, it doesn't start another that would go past
// 45 s.
    if (nSource > 0 && SDL_GetTicks() - vz.startMs > EMPTY_BUDGET_MS) break;
    measureOneSource(&vz.cand[queue[q]], hosts, nSource);
  }
}

static int throughputWorker(void *arg) {
  int k, bigger = 0;
  (void)arg;
  atomic_store(&vz.phase, 1);
  throughputAddons();
  if (!atomic_load(&vz.cancelled)) {
    atomic_store(&vz.phase, 2);
    throughputSources();
  }
  if (atomic_load(&vz.cancelled)) vz.result = VR_CANCELLED;
  else if (throughput_summarize(vz.sample, vz.nSample, &vz.summary)) vz.result = VR_OK;
  else {
    int some = 0;
    for (k = 0; k < vz.nAddon; k++) if (vz.addon[k].measured) some = 1;
    vz.result = !some ? VR_NO_ADDONS : !vz.nCand ? VR_NO_SOURCES : VR_NO_REPLY;
    // The failure that happened MOST gives the reason; a tie keeps the first.
    for (k = VR_NOTICE; k < VR_N; k++)
      if (vz.failures[k] > bigger) { bigger = vz.failures[k]; vz.result = (EmptyResult)k; }
  }
  if (vz.result == VR_OK) stream_set_speed(vz.summary.maxKbps);
  if (vz.result == VR_OK)
    printf("[throughput] result: optimal %.1f Mbps, max %.1f Mbps (median %.1f, p20 %.1f, %d samples, %d source(s))\n",
           vz.summary.greatKbps / 1000.0, vz.summary.maxKbps / 1000.0,
           vz.summary.medianKbps / 1000.0, vz.summary.p20Kbps / 1000.0, vz.nSample,
           atomic_load(&vz.nSource));
  else
    printf("[throughput] result: no measure (%d)\n", (int)vz.result);
  fflush(stdout);
  atomic_store(&vz.state, atomic_load(&vz.cancelled) ? 3 : 2);
  return 0;
}

// Draw thread: copies what the thread will need (the catalog reloads, the
// setting may change) and fires it.
static void startThroughput(void) {
  int i;
  if (atomic_load(&vz.state) == 1 || atomic_load(&d.state) == 1 || d.threadSug) return;
  if (vz.thread) { SDL_WaitThread(vz.thread, NULL); vz.thread = NULL; }
  memset(&vz, 0, sizeof vz);
  vz.is_open = 1;
  vz.mode = settings_source_first() ? AUTO_SOURCE_FIRST : AUTO_SOURCE_BEST;
  // A catalog MOVIE, which is what /stream/movie/ answers; with none, a
  // classic that every sources addon has.
  for (i = 0; i < cat_n() && vz.nTitle < EMPTY_TITLES - 1; i++) {
    const CatItem *c = cat_item(i);
    if (!c || strncmp(c->imdb, "tt", 2) || strcmp(c->kind, "movie")) continue;
    snprintf(vz.title_text[vz.nTitle++], sizeof vz.title_text[0], "%s", c->imdb);
  }
  snprintf(vz.title_text[vz.nTitle++], sizeof vz.title_text[0], "%s", "tt0111161");
  vz.nAddon = addons_n();
  if (vz.nAddon > DIAG_MAX_ADDONS) vz.nAddon = DIAG_MAX_ADDONS;
  atomic_store(&vz.total, vz.nAddon + THROUGHPUT_SOURCES_MAX);
  vz.startMs = SDL_GetTicks();
  atomic_store(&vz.state, 1);
  vz.thread = SDL_CreateThread(throughputWorker, "nuvio-diag-vazao", NULL);
  if (!vz.thread) {
    vz.result = VR_NO_REPLY;
    atomic_store(&vz.state, 3);
  }
}

// The test is over (draw thread). With a diagnostic report already
// assembled, it is reassembled with the throughput and the "Enviar de novo"
// (Send again) shows up: the report that already went out didn't have it.
static void finishThroughput(void) {
  if (vz.thread) { SDL_WaitThread(vz.thread, NULL); vz.thread = NULL; }
  if (atomic_load(&vz.state) != 2 || atomic_load(&d.state) != 2 || !d.report[0] ||
      atomic_load(&d.sending))
    return;
  buildReport();
  data_write("diagnostico-otimizacao.txt", d.report);
  if (d.sent) d.throughputPending = 1;
}

static void joinThreads(int waitAll) {
  if (d.thread && (waitAll || atomic_load(&d.state) != 1)) {
    SDL_WaitThread(d.thread, NULL); d.thread = NULL;
  }
  if (d.threadSend && (waitAll || !atomic_load(&d.sending))) {
    SDL_WaitThread(d.threadSend, NULL); d.threadSend = NULL;
  }
}

void diagnostics_start(void) {
  // GOING BACK FROM THE SCREEN IN THE MIDDLE OF A TEST must not zero the state:
  // the thread still writes to `d`. The side bar lets you leave during the
  // test.
  if (atomic_load(&d.state) == 1 || d.threadSug || atomic_load(&d.sending) ||
      atomic_load(&vz.state) == 1) {
    quitScreen = 0;
    // The shortcut with a speed test ALREADY running (the side bar lets you
    // leave in the middle): shows what is running, instead of starting
    // another.
    if (speedRequested && atomic_load(&vz.state) == 1) {
      vz.is_open = 1;
      soSpeed = 1;
    }
    speedRequested = 0;
    return;
  }
  joinThreads(1);
  free(d.cfgBefore);
  memset(&d, 0, sizeof d);
  if (vz.thread) { SDL_WaitThread(vz.thread, NULL); vz.thread = NULL; }
  memset(&vz, 0, sizeof vz);
  focusMode = 0;
  focusLine = 0;
  quitScreen = 0;
  d.intro = !presentationView();
  data_uuid(d.id, sizeof d.id);
  soSpeed = 0;
  if (speedRequested) {
    speedRequested = 0;
    // The presentation is NOT marked as seen: it explains the diagnostic, and
    // whoever only measured the network has not read it yet.
    d.intro = 0;
    soSpeed = 1;
    startThroughput();
  }
}

void diagnostics_open_speed(void) { speedRequested = 1; }

// STARTUP: the approved profile comes back into force, and an interrupted
// experiment (pending checkpoint) is just erased — the candidate was never
// saved as approved, so what holds is the .cfg from before it.
void diagnostics_recover_checkpoint(void) {
  char *ck = data_read("diagnostico-otimizacao.checkpoint");
  char *cfg;
  if (ck) {
    printf("[diagnostics] experiment interrupted in the previous session: candidate discarded\n");
    data_erase("diagnostico-otimizacao.checkpoint");
    free(ck);
  }
  cfg = data_read("diagnostico-otimizacao.cfg");
  if (cfg) {
    PtvProfile pf;
    long mem = 0;
    int fixed = 0;
    tex_budget_info(NULL, &mem, &fixed, NULL);
    if (ptv_read(cfg, &pf)) {
      ptv_limit(ptv_platform(), mem, &pf);
      applyProfileTex(&pf, fixed);
      printf("[diagnostics] approved profile applied: %d MB, %d threads, hero %d\n",
             pf.texMb, pf.threadsNet, pf.heroLarg);
    }
    free(cfg);
  }
}

static void startTest(void) {
  int intro = d.intro, i, t, f;
  if (atomic_load(&d.state) == 1 || d.threadSug || atomic_load(&d.sending)) return;
  // One test at a time: the diagnostic would measure the network busy with the
// throughput.
  if (atomic_load(&vz.state) == 1) return;
  joinThreads(1);
  free(d.cfgBefore);
  memset(&d, 0, sizeof d);
  d.intro = intro;
  d.startMs = SDL_GetTicks();
  data_uuid(d.id, sizeof d.id);
  d.mode = focusMode ? DIAG_PERF : DIAG_QUALITY;
  // SAMPLE COPIED HERE, on the draw thread: the first three titles with an IMDb
  // id, and for each one the url of each art source (artehero returns a static
  // buffer, and the home's drawing reuses it every frame).
  for (i = 0; i < cat_n() && d.nTitle < DIAG_MAX_TITLES; i++) {
    const CatItem *c = cat_item(i);
    if (!c || strncmp(c->imdb, "tt", 2)) continue;
    d.title_text[d.nTitle++] = *c;
  }
  for (t = 0; t < d.nTitle; t++) {
    const char *c = hero_art_url_card_source(&d.title_text[t], settings_hero_source(),
                                            settings_hero_art_different());
    snprintf(d.cardUrl[t], sizeof d.cardUrl[t], "%s", c ? c : "");
    for (f = 1; f <= PTV_SOURCE_BG_MAX; f++) {
      // Index 6 of the report is legacy from fanart.tv. Anime stays at 7
      // in the diagnostic protocol, but moved to 6 in the Settings list.
      const char *u = f == PTV_SOURCE_FANART ? NULL :
                      hero_art_url_source(&d.title_text[t],
                        f == PTV_SOURCE_ANIME ? HERO_ART_ANIME : f);
      snprintf(d.sourceUrl[t][f], sizeof d.sourceUrl[t][f], "%s", u ? u : "");
    }
    if (d.title_text[t].logo[0]) {
      const char *u = hero_art_url_logo(d.title_text[t].logo);
      snprintf(d.sourceUrl[t][PTV_SOURCE_LOGO], sizeof d.sourceUrl[t][PTV_SOURCE_LOGO], "%s", u ? u : "");
    }
  }
  atomic_store(&d.state, 1);
  d.thread = SDL_CreateThread(diagnosticsWorker, "nuvio-diagnostico", NULL);
  if (!d.thread) {
    snprintf(d.error, sizeof d.error, "%s", "Could not start the test");
    atomic_store(&d.state, 4);
  }
}

// ---------------------------------------------------------------------------
// BUTTONS OF THE RESULT SCREEN. The TV remote has no letter keys, and the
// colored ones already have owners (red = log panel, green = DOM panel on
// Tizen, blue = Salvos): the action becomes a button navigable by left/right.

enum { B_RETEST, B_RESTORE, B_SUGGESTION, B_RESEND, B_SPEED, B_GOAL, B_N };
static const char *const BUTTON_LABEL[B_N] = {
  "Test again", "Restore previous", "Apply suggestion", "Send again",
  "Speed test", "Change goal"
};

static int buttonVisible(int b) {
  switch (b) {
    case B_RESTORE: return d.app == DA_KEPT;
    case B_SUGGESTION: return d.sugState == DS_PROPOSAL;
    case B_RESEND: return (d.sendFailed || d.throughputPending) && d.report[0] &&
                            !atomic_load(&d.sending);
    default: return 1;
  }
}

static int buttonsVisible(int *list) {
  int b, n = 0;
  for (b = 0; b < B_N; b++) if (buttonVisible(b)) list[n++] = b;
  return n;
}

static void triggerButton(int b) {
  switch (b) {
    case B_RETEST: startTest(); break;
    case B_RESTORE: restoreManual(); break;
    case B_SUGGESTION: applySuggestion(); break;
    case B_RESEND:
      atomic_store(&d.sending, 1);
      d.threadSend = SDL_CreateThread(sendWorker, "nuvio-diag-envio", NULL);
      if (!d.threadSend) atomic_store(&d.sending, 0);
      break;
    case B_SPEED: startThroughput(); break;
    case B_GOAL: atomic_store(&d.state, 0); focusLine = 0; break;
  }
  d.button = 0;
}

static int keyBack(const SDL_Event *e) {
  SDL_Keycode k = e->key.keysym.sym;
  return k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
         e->key.keysym.scancode == NV_SCANCODE_BACK;
}

void diagnostics_event(const SDL_Event *e) {
  SDL_Keycode k;
  int state;
  if (!e || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  state = atomic_load(&d.state);
  if (d.intro) {
    if (keyBack(e)) {
      quitScreen = 1;
    } else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      markPresentationView();
      d.intro = 0;
    }
    return;
  }
  // SPEED TEST ON SCREEN: Back cancels what is running, or closes the result and
  // goes back to what was there (goal or diagnostic result).
  if (vz.is_open) {
    int ve = atomic_load(&vz.state);
    if (keyBack(e)) {
      if (ve == 1) atomic_store(&vz.cancelled, 1);
      else {
        vz.is_open = 0;
        // Opened by the shortcut: there is no goal or result behind it, goes back to
        // Settings (app.c).
        if (soSpeed) { soSpeed = 0; quitScreen = 1; }
      }
    } else if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && ve != 1) {
      startThroughput();
    }
    return;
  }
  if (keyBack(e)) {
    if (state == 1 || d.sugState == DS_TESTING) atomic_store(&d.cancelled, 1);
    else quitScreen = 1;
    return;
  }
  if (state == 1 || d.sugState == DS_TESTING) return;
  if (state == 2) {
    int list[B_N], n = buttonsVisible(list);
    if (d.button >= n) d.button = n - 1;
    if (k == SDLK_LEFT && d.button > 0) { d.button--; return; }
    if (k == SDLK_RIGHT && d.button < n - 1) { d.button++; return; }
    if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && n > 0) triggerButton(list[d.button]);
    return;
  }
  if (state == 0) {
    if (k == SDLK_DOWN) { focusLine = 1; return; }
    if (k == SDLK_UP) { focusLine = 0; return; }
    if (focusLine == 1) {
      if (k == SDLK_RETURN || k == SDLK_KP_ENTER) startThroughput();
      return;
    }
  }
  if (k == SDLK_LEFT || k == SDLK_RIGHT) { focusMode = !focusMode; return; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER) startTest();
}

void diagnostics_update(float dt, Uint32 now) {
  (void)now;
  joinThreads(0);
  if (vz.thread && atomic_load(&vz.state) != 1) finishThroughput();
  if (d.pass) {
    int ms = (int)(dt * 1000.0f + 0.5f);
    if (ms > d.passWorst) d.passWorst = ms;
  }
  if (atomic_load(&d.state) == 1) {
    if (atomic_load(&d.cancelled)) {
      // Back in the middle: the candidate leaves before anything else.
      if (undoExperiment()) d.app = DA_CANCELLED;
      d.pass = 0;
      atomic_store(&d.passesReady, 1);
    } else if (atomic_load(&d.probesReady) && !atomic_load(&d.passesReady)) {
      if (!d.sugComputed) { d.sugComputed = 1; computeSuggestion(); }
      passesAdvance();
    }
  }
  if (d.sugState == DS_TESTING && atomic_load(&d.sugReady)) finishSuggestion();
}

// ---------------------------------------------------------------------------
// DESENHO.

static void miniCard(GfxRect r, int kind, const char *label2) {
  TxtLine t;
  gfx_color(r, 18.0f / r.h, 0.11f, 0.12f, 0.15f, 1.0f);
  if (kind == 0) {
    gfx_color((GfxRect){ r.x + 18, r.y + 18, r.w * 0.34f, r.h - 36 }, 8.0f / r.h, 0.34f, 0.46f, 0.70f, 1.0f);
    gfx_color((GfxRect){ r.x + r.w * 0.42f, r.y + 28, r.w * 0.48f, 10 }, 0.5f, 0.86f, 0.88f, 0.92f, 0.8f);
    gfx_color((GfxRect){ r.x + r.w * 0.42f, r.y + 54, r.w * 0.34f, 8 }, 0.5f, 0.45f, 0.55f, 0.68f, 0.8f);
  } else if (kind == 1) {
    int i;
    for (i = 0; i < 5; i++) {
      float bh = 24.0f + (float)((i * 17) % 54);
      gfx_color((GfxRect){ r.x + 24.0f + i * 34.0f, r.y + r.h - 34.0f - bh, 20.0f, bh },
              0.25f, 0.30f + i * 0.06f, 0.68f, 0.70f + i * 0.04f, 1.0f);
    }
    gfx_color((GfxRect){ r.x + 20, r.y + r.h - 30, r.w - 40, 2 }, 0.5f, 0.54f, 0.58f, 0.66f, 0.9f);
  } else {
    int i;
    for (i = 0; i < 7; i++)
      gfx_color((GfxRect){ r.x + 18.0f + i * (r.w - 36.0f) / 7.0f, r.y + 28,
                         (r.w - 54.0f) / 7.0f, r.h - 56 },
              5.0f / r.h, i == 3 ? 0.75f : 0.28f, i == 3 ? 0.58f : 0.34f,
              i == 3 ? 0.38f : 0.42f, 1.0f);
  }
  t = txt_line_cut(TXT_CAPTION, i18n(label2), 206, 210, 220, 255, r.w);
  txt_draw(t, r.x, r.y + r.h + 14.0f);
}

/* The screen uses the same vector primitives as the rest of the app. They are
 * equivalent to the web version's SVGs, but do not depend on an external image
 * or font to show up on the TV's first frame. */
static void panel(GfxRect r, float ar, float ag, float ab) {
  gfx_color(r, 22.0f / r.h, 0.055f, 0.065f, 0.085f, 0.97f);
  gfx_light_corner(r, 26.0f / r.h, 150.0f, -70.0f, 500.0f, ar, ag, ab, 0.11f);
  gfx_color((GfxRect){ r.x, r.y, r.w, 2.0f }, 1.0f, ar, ag, ab, 0.48f);
}

static void panelTitle(GfxRect r, const char *title_text, const char *subtitle) {
  txt_draw(txt_line_cut(TXT_BODY, i18n(title_text), 238, 242, 248, 255, r.w - 56.0f),
               r.x + 28.0f, r.y + 22.0f);
  if (subtitle)
    txt_draw(txt_line_cut(TXT_CAPTION, i18n(subtitle), 154, 164, 178, 255, r.w - 56.0f),
                 r.x + 28.0f, r.y + 58.0f);
}

static float limitPct(float n) {
  if (n < 0.0f) return 0.0f;
  if (n > 100.0f) return 100.0f;
  return n;
}

static void barProgress(GfxRect r, float pct, float ar, float ag, float ab,
                           int animated, Uint32 now) {
  float w = r.w * limitPct(pct) / 100.0f;
  gfx_color(r, 9.0f / r.h, 0.10f, 0.12f, 0.15f, 1.0f);
  if (w > 1.0f)
    gfx_color((GfxRect){ r.x, r.y, w, r.h }, 9.0f / r.h, ar, ag, ab, 0.96f);
  // THE RUNNING SHINE stays INSIDE the fill (owner, 26/09/2026: "the moving
  // thing starts outside the bar and ends after, it's misaligned"). It went
  // from 80 px before the bar to 80 px after the end of the filled part, with
  // no clipping, and was shorter and with a different radius than the bar. Now
  // the stretch is cut at both ends of the filled part and has its height and
  // radius: it reads as light passing through the material, not a loose piece
  // on top.
  if (animated && w > 24.0f) {
    float larg = w < 240.0f ? w * 0.35f : 84.0f;
    float x0 = r.x - larg + fmodf((float)now * 0.24f, w + larg);
    float x1 = x0 + larg;
    if (x0 < r.x) x0 = r.x;
    if (x1 > r.x + w) x1 = r.x + w;
    if (x1 - x0 > 1.0f)
      gfx_color((GfxRect){ x0, r.y, x1 - x0, r.h }, 9.0f / r.h, 1.0f, 1.0f, 1.0f, 0.16f);
  }
}

// Bars with EACH ONE'S LABEL below it, centered. The single label with spaces
// ("Manifestos   Catalogos...") did not line up with the bars in English.
static void chartBars(GfxRect r, const int *values, const char *const *labels,
                          int n, float ar, float ag, float ab) {
  int i, bigger = 1;
  float width;
  if (n < 1) return;
  for (i = 0; i < n; i++) if (values[i] > bigger) bigger = values[i];
  width = (r.w - (float)(n - 1) * 24.0f) / (float)n;
  gfx_color((GfxRect){ r.x, r.y + r.h - 2.0f, r.w, 2.0f }, 1.0f, 0.25f, 0.29f, 0.36f, 0.85f);
  for (i = 0; i < n; i++) {
    float h = (r.h - 12.0f) * (float)values[i] / (float)bigger;
    float x = r.x + i * (width + 24.0f);
    TxtLine l = txt_line_cut(TXT_CAPTION, i18n(labels[i]), 150, 160, 174, 255, width);
    if (h < 3.0f && values[i] > 0) h = 3.0f;
    gfx_color((GfxRect){ x, r.y + r.h - h, width, h }, 7.0f / (h > 7.0f ? h : 7.0f), ar, ag, ab,
            values[i] == bigger ? 0.98f : 0.58f);
    txt_draw(l, x + (width - l.w) * 0.5f, r.y + r.h + 10.0f);
  }
}

// LABEL ON THE LEFT, VALUE ALIGNED TO THE RIGHT OF THE PANEL, and each with
// its own maximum width. The value used to start at a fixed x (r.w - 290) and
// grow to the right: "300 MB · 0 pendentes · 0 quentes · 450 slots" crossed
// the edge and overlapped the neighboring panel (C9 capture, 22/09).
static void metric(GfxRect r, float y, const char *label2, const char *value,
                    int cr, int cg, int cb) {
  float colValue = r.w * 0.52f - 28.0f;
  TxtLine v = txt_line_cut(TXT_BODY, value, cr, cg, cb, 255, colValue);
  txt_draw(txt_line_cut(TXT_CAPTION, i18n(label2), 154, 164, 178, 255,
                               r.w - 56.0f - v.w - 24.0f),
               r.x + 28.0f, y + 3.0f);
  txt_draw(v, r.x + r.w - 28.0f - v.w, y);
}

static const char *bottleneckMain(void) {
  int arts = d.assetsMs + d.sourcesMs;
  int bigger = arts;
  const char *name_str = "Artwork, logos and backdrops";
  if (d.streamMs > bigger) { bigger = d.streamMs; name_str = "Video sources"; }
  if (d.catalogMs > bigger) { bigger = d.catalogMs; name_str = "Catalogs"; }
  if (d.manifestMs > bigger) { bigger = d.manifestMs; name_str = "Manifests"; }
  return bigger > 0 ? name_str : "No bottleneck identified";
}

static int coveragePercent(void) {
  int total = atomic_load(&d.total);
  int made_it = atomic_load(&d.made_ones);
  if (d.coveragePartial && total > 0) return (made_it * 100) / total;
  return total > 0 ? 100 : 0;
}

// The sheet centers in the area TO THE RIGHT OF THE RAIL when it is opened from
// inside the screen (the fixed rail is drawn on top of it, afterwards). The
// first opening's comes from diagnostics_intro_draw, which covers
// everything including the rail: this one centers on the whole screen.
static void drawPresentation(int firstIntro) {
  GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  float rail = firstIntro ? 0.0f : settings_rail_width_pinned();
  GfxRect card = { rail + (NV_SCREEN_W - rail - 1620.0f) * 0.5f, 136.0f, 1620.0f, 808.0f };
  float ar, ag, ab;
  settings_accent(&ar, &ag, &ab);
  gfx_color(screen, 0.0f, 0, 0, 0, 0.78f);
  gfx_color(card, 30.0f / card.h, 0.055f, 0.058f, 0.068f, 0.98f);
  gfx_light_corner(card, 30.0f / card.h, 160.0f, -80.0f, 620.0f, ar, ag, ab, 0.20f);
  txt_draw(txt_line(TXT_TITLE2, i18n("Before you start"), 255, 255, 255, 255),
               card.x + 64.0f, card.y + 42.0f);
  txt_draw(txt_line(TXT_BODY, i18n("What will be measured"), 178, 182, 190, 255),
               card.x + 64.0f, card.y + 124.0f);
  miniCard((GfxRect){ card.x + 64.0f, card.y + 180.0f, 320.0f, 142.0f }, 0, "Artwork, logos and backdrops");
  miniCard((GfxRect){ card.x + 412.0f, card.y + 180.0f, 320.0f, 142.0f }, 1, "Timings, bytes and failures");
  miniCard((GfxRect){ card.x + 760.0f, card.y + 180.0f, 320.0f, 142.0f }, 2, "Video sources");
  txt_block(TXT_BODY, i18n("The app reads manifests and catalogs, tests artwork and video sources, and compares this TV's loading path."),
            192, 196, 206, card.x + 64.0f, card.y + 388.0f, card.w - 128.0f, 34.0f, 1, 3);
  txt_block(TXT_BODY, i18n("There will be network tests and data usage. The technical report will be sent automatically to support."),
            214, 190, 170, card.x + 64.0f, card.y + 500.0f, card.w - 128.0f, 34.0f, 1, 3);
  txt_draw(txt_line(TXT_CAPTION, i18n("Does not change watched status, history, progress or scrobbling."), 164, 168, 178, 255),
               card.x + 64.0f, card.y + 650.0f);
  txt_draw(txt_line(TXT_CAPTION,
                         i18n(firstIntro ? "OK continues · Back closes" : "OK starts · Back cancels"),
                         172, 176, 184, 255),
               card.x + 64.0f, card.y + card.h - 48.0f);
}

void diagnostics_intro_first_turn(void) {
  if (introDecided) return;
  introDecided = 1;
  introGlobal = !presentationView();
}

int diagnostics_intro_is_open(void) { return introGlobal; }

void diagnostics_intro_dismiss(int markView) {
  introDecided = 1;
  introGlobal = 0;
  if (markView) markPresentationView();
}

void diagnostics_intro_event(const SDL_Event *e) {
  SDL_Keycode k;
  if (!introGlobal || !e || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    markPresentationView();
    introGlobal = 0;
  } else if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
             k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
    introGlobal = 0;
  }
}

void diagnostics_intro_update(float dt, Uint32 now) {
  (void)dt;
  (void)now;
}

void diagnostics_intro_draw(Uint32 now) {
  (void)now;
  if (introGlobal) drawPresentation(1);
}

// "128 → 300 MB": the before and after of a parameter, with the unit
// translated.
static void beforeAfter(char *v, size_t cap, int a, int b, const char *unit) {
  if (a == b) snprintf(v, cap, "%d %s", b, i18n(unit));
  else snprintf(v, cap, "%d → %d %s", a, b, i18n(unit));
}

static void linesOfProfile(GfxRect r, float y, float step, const PtvProfile *a,
                           const PtvProfile *b) {
  char v[96];
  beforeAfter(v, sizeof v, a->texMb, b->texMb, "MB");
  metric(r, y, "Memory for images", v, 220, 226, 236);
  beforeAfter(v, sizeof v, a->threadsNet, b->threadsNet, "fios");
  metric(r, y + step, "Artwork network threads", v, 220, 226, 236);
  beforeAfter(v, sizeof v, a->heroLarg, b->heroLarg, "px");
  metric(r, y + 2.0f * step, "Full-screen backdrop width", v, 220, 226, 236);
}

// USABLE AREA OF THE SCREEN (26/09, "in the diagnostic there are several").
// All the panels were measured on the whole screen, between tvOS's margins of
// 80; with the FIXED rail the 144 on the left are its, and the left panel, the
// title and the buttons were born underneath. x0/W come from
// settings_area_content: collapsed it is the usual 80..1840, fixed it is
// 224..1840 — and the columns are split from W instead of hardcoded numbers.
static float areaX(void) { float x; settings_area_content(NV_MARGIN_X, NV_MARGIN_X, &x, NULL); return x; }
static float areaW(void) { float w; settings_area_content(NV_MARGIN_X, NV_MARGIN_X, NULL, &w); return w; }
// Two columns with the usual gap of 80: 840 + 80 + 840 on the whole screen.
static float columnW(void) { return (areaW() - 80.0f) * 0.5f; }

static void drawButtons(float y, float ar, float ag, float ab) {
  int list[B_N], n = buttonsVisible(list), i;
  float x = areaX(), sum = 0.0f, slack = 64.0f, will = 20.0f;
  if (d.button >= n) d.button = n > 0 ? n - 1 : 0;
  // WITH SIX BUTTONS (suggestion, restore and resend together, rare) the row went
  // past the right margin: measure first and shrink the spacing to fit.
  for (i = 0; i < n; i++)
    sum += (float)txt_line(TXT_BODY, i18n(BUTTON_LABEL[list[i]]), 232, 236, 244, 255).w;
  if (sum + (float)n * slack + (float)(n - 1) * will > areaW()) {
    slack = 36.0f;
    will = 12.0f;
  }
  for (i = 0; i < n; i++) {
    int focus = i == d.button;
    TxtLine t = txt_line(TXT_BODY, i18n(BUTTON_LABEL[list[i]]),
                           focus ? 16 : 232, focus ? 18 : 236, focus ? 22 : 244, 255);
    float w = (float)t.w + slack;
    if (focus) gfx_color((GfxRect){ x, y, w, 60.0f }, 0.5f, ar, ag, ab, 1.0f);
    else gfx_color((GfxRect){ x, y, w, 60.0f }, 0.5f, 0.13f, 0.15f, 0.19f, 1.0f);
    txt_draw(t, x + slack * 0.5f, y + (60.0f - (float)t.h) * 0.5f);
    x += w + will;
  }
}

static const char *textApp(int *color) {
  *color = 0;
  switch (d.app) {
    case DA_KEPT: *color = 1; return "Profile applied: the retest did not get worse";
    case DA_RESTORED_AUTO: *color = 2; return "Restored automatically: the retest got worse";
    case DA_SAME: *color = 1; return "This TV is already on the chosen profile";
    case DA_NO_SAMPLE: *color = 2; return "No artwork to compare: nothing was applied";
    case DA_NO_CHECKPOINT: *color = 2; return "Could not save the checkpoint";
    case DA_OFF: return "Automatic application is off in this build";
    case DA_CANCELLED: *color = 2; return "Cancelled: previous settings restored";
    case DA_RESTORED_MANUAL: *color = 1; return "Previous configuration restored";
    case DA_NOISE: *color = 1; return "Difference within noise: the current profile was kept";
    default: return "Nothing was applied";
  }
}

static const char *nameSourceSetting(int f) {
  return f <= 0 ? "Automatic" : ptv_source_label(f);
}

static void drawSources(GfxRect r, float ar, float ag, float ab) {
  int f, bigger = 1, slow = 0, msSlow = -1;
  char v[96];
  int lines = 0, line = 0;
  float step;
  panelTitle(r, "Artwork by source", "Average time per image: lookup and download");
  for (f = 1; f < PTV_N_SOURCES; f++) {
    int ms = ptv_source_ms(&d.source2[f]);
    if (ms > bigger) bigger = ms;
    if (ms > msSlow) { msSlow = ms; slow = f; }
    if (d.source2[f].ok || d.source2[f].failures) lines++;
  }
  // The sources don't fit at 36 px in the 180 px above the proposal: only the
  // ones that were measured (without anime or without a year for Apple, the
  // line doesn't even exist), with the step shrinking down to 20 px.
  step = lines > 5 ? 180.0f / (float)lines : 36.0f;
  if (step < 20.0f) step = 20.0f;
  for (f = 1; f < PTV_N_SOURCES; f++) {
    const PtvSource *s = &d.source2[f];
    int ms = ptv_source_ms(s);
    float y;
    if (!s->ok && !s->failures && lines > 0) continue;
    y = r.y + 90.0f + (float)(line++) * step;
    float bx = r.x + 190.0f, bw = r.w * 0.34f;
    int highlight = f == slow && ms > 0;
    txt_draw(txt_line_cut(TXT_CAPTION, i18n(ptv_source_label(f)), highlight ? 244 : 190,
                                 highlight ? 206 : 198, highlight ? 150 : 210, 255, 150.0f),
                 r.x + 28.0f, y + 2.0f);
    gfx_color((GfxRect){ bx, y + 8.0f, bw, 12.0f }, 0.5f, 0.10f, 0.12f, 0.15f, 1.0f);
    if (ms > 0)
      gfx_color((GfxRect){ bx, y + 8.0f, bw * (float)ms / (float)bigger, 12.0f }, 0.5f,
              highlight ? 0.95f : ar, highlight ? 0.62f : ag, highlight ? 0.36f : ab, 0.95f);
    if (!s->ok && !s->failures) snprintf(v, sizeof v, "%s", i18n("not measured"));
    else if (ms < 0) snprintf(v, sizeof v, "%s", i18n("falhou"));
    else if (s->equal > 0 && f <= PTV_SOURCE_BG_MAX)
      snprintf(v, sizeof v, i18n("%d ms · same as the card"), ms);
    else if (s->width > 0)
      snprintf(v, sizeof v, i18n("%d ms · %d×%d · %d failed"), ms, s->width, s->height_px, s->failures);
    else snprintf(v, sizeof v, i18n("%d ms · %d failed"), ms, s->failures);
    { TxtLine t = txt_line_cut(TXT_CAPTION, v, 210, 216, 226, 255, r.w - (bx - r.x) - bw - 48.0f);
      txt_draw(t, r.x + r.w - 28.0f - t.w, y + 2.0f); }
  }
  // THE PROPOSAL WRITTEN BEFORE ANY CHANGE: what is slow, how much, and what the
  // button will swap. The setting only changes on the button's OK.
  { float y = r.y + 276.0f, lw = r.w - 56.0f;
    char a[200], b[200];
    if (d.sugState == DS_PROPOSAL || d.sugState == DS_TESTING) {
      if (d.sug.reason == PTV_REASON_SAME && d.sug.target > 0)
        snprintf(a, sizeof a, i18n("Hero on %s repeats the card image; %s is different art, %d ms."),
                 i18n(ptv_source_label(d.sug.slow)), i18n(ptv_source_label(d.sug.target)),
                 ptv_source_ms(&d.source2[d.sug.target]));
      else
        snprintf(a, sizeof a, i18n("Hero from %s: %d ms per image; %s: %d ms."),
                 i18n(ptv_source_label(d.sug.slow)), d.sug.msSlow,
                 i18n(ptv_source_label(d.sug.base)), d.sug.msBase);
      if (!d.sug.different)
        snprintf(b, sizeof b, "%s", i18n("Will change: Different hero artwork, from On to Off."));
      else
        snprintf(b, sizeof b, i18n("Will change: Hero background, from %s to %s."),
                 i18n(nameSourceSetting(settings_hero_source())), i18n(nameSourceSetting(d.sug.source2)));
      if (d.sugState == DS_TESTING) snprintf(b, sizeof b, "%s", i18n("Retesting the hero artwork…"));
      txt_draw(txt_line_cut(TXT_CAPTION, a, 244, 206, 150, 255, lw), r.x + 28.0f, y);
      txt_draw(txt_line_cut(TXT_CAPTION, b, 214, 220, 230, 255, lw), r.x + 28.0f, y + 28.0f);
    } else if (d.sugState == DS_KEPT) {
      txt_draw(txt_line_cut(TXT_CAPTION, i18n("Suggestion applied: the hero got faster in the retest."),
                                   170, 220, 190, 255, lw), r.x + 28.0f, y + 14.0f);
    } else if (d.sugState == DS_UNDONE) {
      snprintf(a, sizeof a, i18n("Suggestion undone automatically: %s"), i18n(d.sugReason ? d.sugReason : ""));
      txt_draw(txt_line_cut(TXT_CAPTION, a, 240, 170, 150, 255, lw), r.x + 28.0f, y + 14.0f);
    } else {
      txt_draw(txt_line_cut(TXT_CAPTION, i18n("The hero source is not slower than the card's."),
                                   170, 178, 190, 255, lw), r.x + 28.0f, y + 14.0f);
    }
  }
}

// ---------------------------------------------------------------------------
// SPEED TEST SCREEN. Two panels: on the left what matters to the owner (speed,
// optimal, maximum, tip), on the right where it came from (each addon's time
// and each source's throughput).

static char sepDecimal(void) { return settings_lang_english() ? '.' : ','; }

static const char *textCrashThroughput(EmptyResult r, const char **detail) {
  *detail = NULL;
  switch (r) {
    case VR_NO_ADDONS: return "No active source add-on to test.";
    case VR_NO_SOURCES:
      *detail = "Torrents without a link and sources not cached on the debrid are not downloaded.";
      return "No source with a direct link to measure.";
    case VR_NOTICE:
      *detail = "The link led to a warning video: expired or not cached.";
      return "The sources answered with a warning video.";
    case VR_REFUSED: return "The source server refused the download.";
    case VR_BROWSER:
      *detail = "The source server doesn't allow access from the Samsung app (CORS). No number was estimated.";
      return "Couldn't measure the stream from the TV browser.";
    case VR_SHORT: return "The source answered but didn't send enough data.";
    case VR_CANCELLED: return "The test was cancelled.";
    default: return "The source didn't answer in time.";
  }
}

// "up to 12 GB per 2 h movie · 4.5 GB per episode", for `kbps`.
static void lineSize(char *dst, size_t n, const char *formatTranslated, int kbps) {
  char movie[16], ep[16];
  char sep = sepDecimal();
  throughput_fmt_gb(movie, sizeof movie, throughput_gb(kbps, THROUGHPUT_MOVIE_S), sep);
  throughput_fmt_gb(ep, sizeof ep, throughput_gb(kbps, THROUGHPUT_EPISODE_S), sep);
  snprintf(dst, n, formatTranslated, movie, ep);
}

static void drawThroughputSummary(GfxRect r, float ar, float ag, float ab, Uint32 now) {
  int ve = atomic_load(&vz.state);
  char a[200], b[32], c[32];
  float lw = r.w;
  (void)now;
  if (ve == 1) {
    int made_it = atomic_load(&vz.made_ones), total = atomic_load(&vz.total);
    int phase = atomic_load(&vz.phase), nf = atomic_load(&vz.nSource);
    float pct = total > 0 ? 100.0f * (float)made_it / (float)total : 0.0f;
    // Within the source being measured, the window's time moves the bar.
    if (phase == 2 && nf < THROUGHPUT_SOURCES_MAX && vz.sourceIniMs && total > 0) {
      float inside = (float)(SDL_GetTicks() - vz.sourceIniMs) / (EMPTY_WINDOW_S * 1000.0f);
      if (inside > 1.0f) inside = 1.0f;
      pct += 100.0f * inside / (float)total;
    }
    if (pct > 99.0f) pct = 99.0f;
    txt_draw(txt_line(TXT_BODY, i18n("Speed test"), 238, 242, 248, 255), r.x, r.y);
    txt_draw(txt_line_cut(TXT_CAPTION, i18n(phase <= 1 ? "Asking each add-on for sources"
                                                             : "Downloading a piece of each source"),
                                 160, 170, 182, 255, lw), r.x, r.y + 43.0f);
    snprintf(a, sizeof a, "%d%%", (int)pct);
    txt_draw(txt_line(TXT_TITLE2, a, 246, 249, 255, 255), r.x, r.y + 96.0f);
    { float trackY = r.y + 194.0f, filled = r.w * pct / 100.0f;
      float marker = fmaxf(12.0f, fminf(r.w - 12.0f, filled));
      gfx_color((GfxRect){ r.x, trackY, r.w, 10.0f }, 0.5f, 0.18f, 0.20f, 0.24f, 1.0f);
      if (filled > 1.0f)
        gfx_color((GfxRect){ r.x, trackY, filled, 10.0f }, 0.5f, ar, ag, ab, 1.0f);
      gfx_color((GfxRect){ r.x + marker - 12.0f, trackY - 7.0f, 24.0f, 24.0f },
              0.5f, ar, ag, ab, 1.0f); }
    snprintf(a, sizeof a, i18n("%d of %d"), made_it < vz.nAddon ? made_it : vz.nAddon, vz.nAddon);
    txt_draw(txt_line(TXT_HEADLINE, a, 238, 242, 248, 255), r.x, r.y + 246.0f);
    txt_draw(txt_line(TXT_CAPTION, i18n("Add-ons"), 156, 166, 178, 255),
                 r.x, r.y + 289.0f);
    snprintf(a, sizeof a, i18n("%d of %d"), nf, THROUGHPUT_SOURCES_MAX);
    txt_draw(txt_line(TXT_HEADLINE, a, 238, 242, 248, 255), r.x + r.w * 0.55f, r.y + 246.0f);
    txt_draw(txt_line(TXT_CAPTION, i18n("Sources measured"), 156, 166, 178, 255),
                 r.x + r.w * 0.55f, r.y + 289.0f);
    gfx_color((GfxRect){ r.x, r.y + 373.0f, r.w, 1.0f }, 1.0f,
            0.25f, 0.27f, 0.30f, 1.0f);
    { const char *stages[2] = { "Checks add-ons", "Measures video sources" };
      for (int i = 0; i < 2; i++) {
        int active = (phase <= 1 ? 0 : 1) == i;
        float x = r.x + (i ? r.w * 0.55f : 0.0f);
        gfx_color((GfxRect){ x, r.y + 400.0f, 16.0f, 16.0f }, 0.5f,
                active ? ar : 0.25f, active ? ag : 0.27f, active ? ab : 0.30f, 1.0f);
        txt_draw(txt_line_cut(TXT_BODY, i18n(stages[i]),
                                     active ? 238 : 156, active ? 242 : 166,
                                     active ? 248 : 178, 255, r.w * 0.42f),
                     x + 29.0f, r.y + 391.0f);
      } }
    txt_block(TXT_CAPTION, i18n("Downloads up to 3 sources from different servers for 8 s each, starting mid-file; the data is discarded."),
              170, 178, 190, r.x, r.y + 550.0f, lw, 30.0f, 1, 3);
    return;
  }
  if (vz.result != VR_OK) {
    const char *det, *txt = textCrashThroughput(vz.result, &det);
    txt_draw(txt_line(TXT_BODY, i18n("Speed test"), 238, 242, 248, 255), r.x, r.y);
    txt_draw(txt_line(TXT_CAPTION, i18n("No measurement"), 160, 170, 182, 255), r.x, r.y + 43.0f);
    txt_block(TXT_HEADLINE, i18n(txt), 244, 196, 150, r.x, r.y + 118.0f, lw, 39.0f, 1, 2);
    if (det) txt_block(TXT_CAPTION, i18n(det), 190, 196, 206, r.x, r.y + 215.0f, lw, 30.0f, 1, 3);
    snprintf(a, sizeof a, i18n("%d of %d"), vz.tried, EMPTY_ATTEMPTS);
    metric((GfxRect){ r.x - 28.0f, r.y, r.w + 28.0f, 0 }, r.y + 385.0f,
            "Sources tried", a, 214, 220, 230);
    return;
  }
  txt_draw(txt_line(TXT_BODY, i18n("Speed test"), 238, 242, 248, 255), r.x, r.y);
  txt_draw(txt_line_cut(TXT_CAPTION, i18n("File size that plays without stopping on this TV"),
                               160, 170, 182, 255, lw), r.x, r.y + 43.0f);
  throughput_fmt_mbps(b, sizeof b, vz.summary.medianKbps, sepDecimal());
  throughput_fmt_mbps(c, sizeof c, vz.summary.p20Kbps, sepDecimal());
  snprintf(a, sizeof a, i18n("Speed: %s Mbps (worst stretch %s Mbps)"), b, c);
  txt_draw(txt_line_cut(TXT_BODY, a, 238, 242, 248, 255, lw), r.x, r.y + 98.0f);
  gfx_color((GfxRect){ r.x, r.y + 155.0f, r.w, 1.0f }, 1.0f,
          0.25f, 0.27f, 0.30f, 1.0f);

  lineSize(a, sizeof a, i18n("Optimal: up to %s GB per 2 h movie · %s GB per episode"), vz.summary.greatKbps);
  txt_draw(txt_line_cut(TXT_BODY, a, 170, 222, 190, 255, lw), r.x, r.y + 189.0f);
  throughput_fmt_mbps(b, sizeof b, vz.summary.greatKbps, sepDecimal());
  snprintf(a, sizeof a, i18n("Files up to %s Mbps play without stopping, even on the worst stretches."), b);
  txt_draw(txt_line_cut(TXT_CAPTION, a, 170, 178, 190, 255, lw), r.x, r.y + 229.0f);
  gfx_color((GfxRect){ r.x, r.y + 283.0f, r.w, 1.0f }, 1.0f,
          0.25f, 0.27f, 0.30f, 1.0f);

  lineSize(a, sizeof a, i18n("Maximum: up to %s GB per 2 h movie · %s GB per episode"), vz.summary.maxKbps);
  txt_draw(txt_line_cut(TXT_BODY, a, 244, 214, 150, 255, lw), r.x, r.y + 314.0f);
  throughput_fmt_mbps(b, sizeof b, vz.summary.maxKbps, sepDecimal());
  snprintf(a, sizeof a, i18n("Up to %s Mbps plays, but may pause when the network dips."), b);
  txt_draw(txt_line_cut(TXT_CAPTION, a, 170, 178, 190, 255, lw), r.x, r.y + 354.0f);

  txt_draw(txt_line_cut(TXT_BODY, i18n(throughput_hint(vz.summary.greatKbps)),
                               (int)(ar * 255.0f), (int)(ag * 255.0f), (int)(ab * 255.0f), 255, lw),
               r.x, r.y + 426.0f);
  snprintf(a, sizeof a, i18n("%d of %d tried · %d seconds"), atomic_load(&vz.nSource),
           vz.tried, vz.nSample);
  metric((GfxRect){ r.x - 28.0f, r.y, r.w + 28.0f, 0 }, r.y + 491.0f,
          "Sources measured", a, 214, 220, 230);
  txt_block(TXT_CAPTION, i18n("2 h movie and 45 min episode; the file size shows in the source name."),
            160, 170, 182, r.x, r.y + 572.0f, lw, 30.0f, 1, 2);
}

static void drawThroughputOrigin(GfxRect r, float ar, float ag, float ab) {
  int i, line = 0, measured = 0, nf = atomic_load(&vz.nSource), biggerMs = 1;
  int ve = atomic_load(&vz.state);
  char val[96];
  txt_draw(txt_line(TXT_BODY, i18n("Add-ons and sources"), 238, 242, 248, 255), r.x, r.y);
  txt_draw(txt_line_cut(TXT_CAPTION, i18n("Each add-on's response and each source's throughput"),
                               154, 164, 178, 255, r.w), r.x, r.y + 43.0f);
  txt_draw(txt_line(TXT_CAPTION, i18n("Add-ons"), 184, 194, 208, 255),
               r.x, r.y + 99.0f);
  for (i = 0; i < vz.nAddon; i++) {
    if (vz.addon[i].measured) measured++;
    if (vz.addon[i].ms > biggerMs) biggerMs = vz.addon[i].ms;
  }
  // During the add-ons phase the numbers are still being written by the
  // thread; they only show after it.
  if (ve == 1 && atomic_load(&vz.phase) < 2) measured = 0;
  for (i = 0; i < vz.nAddon && line < 6 && measured; i++) {
    const EmptyAddon *a = &vz.addon[i];
    float y = r.y + 142.0f + (float)line * 38.0f;
    float bx = r.x + r.w * 0.38f, bw = r.w * 0.18f;
    TxtLine t;
    if (!a->measured) continue;
    line++;
    txt_draw(txt_line_cut(TXT_CAPTION, addons_name(i), 190, 198, 210, 255,
                                 r.w * 0.35f), r.x, y + 2.0f);
    gfx_color((GfxRect){ bx, y + 8.0f, bw, 12.0f }, 0.5f, 0.10f, 0.12f, 0.15f, 1.0f);
    if (a->ok)
      gfx_color((GfxRect){ bx, y + 8.0f, bw * (float)a->ms / (float)biggerMs, 12.0f }, 0.5f,
              ar, ag, ab, 0.95f);
    if (a->ok) snprintf(val, sizeof val, i18n("%d ms · %d sources"), a->ms, a->sources);
    else if (a->http) snprintf(val, sizeof val, i18n("HTTP %d"), a->http);
    else snprintf(val, sizeof val, "%s", i18n("falhou"));
    t = txt_line_cut(TXT_CAPTION, val, 210, 216, 226, 255,
                        r.w - (bx - r.x) - bw - 12.0f);
    txt_draw(t, r.x + r.w - t.w, y + 2.0f);
  }
  if (!line)
    txt_draw(txt_line_cut(TXT_CAPTION, i18n(ve == 1 ? "Measuring…" : "No source add-on answered."),
                                 170, 178, 190, 255, r.w), r.x, r.y + 145.0f);
  gfx_color((GfxRect){ r.x, r.y + 412.0f, r.w, 1.0f }, 1.0f,
          0.25f, 0.27f, 0.30f, 1.0f);
  // Throughput of each source: thin lines stay legible even with only one.
  { float y = r.y + 439.0f;
    txt_draw(txt_line(TXT_BODY, i18n("Throughput per source"), 238, 242, 248, 255), r.x, y);
    if (nf > 0) {
      int bigger = 1;
      float barX = r.x + 46.0f, barW = r.w - 185.0f;
      if (barW < 80.0f) barW = 80.0f;
      for (i = 0; i < nf; i++)
        if (vz.source2[i].r.medianKbps > bigger) bigger = vz.source2[i].r.medianKbps;
      for (i = 0; i < nf; i++) {
        char n[4], b[16];
        float rowY = y + 57.0f + i * 44.0f;
        TxtLine value;
        snprintf(n, sizeof n, "%02d", i + 1);
        txt_draw(txt_line(TXT_CAPTION, n, 160, 170, 182, 255), r.x, rowY - 8.0f);
        gfx_color((GfxRect){ barX, rowY, barW, 8.0f }, 0.5f,
                0.17f, 0.19f, 0.23f, 1.0f);
        if (vz.source2[i].r.medianKbps > 0)
          gfx_color((GfxRect){ barX, rowY,
                             barW * (float)vz.source2[i].r.medianKbps / (float)bigger, 8.0f },
                  0.5f, ar, ag, ab, i ? 0.62f : 0.98f);
        throughput_fmt_mbps(b, sizeof b, vz.source2[i].r.medianKbps, sepDecimal());
        snprintf(val, sizeof val, "%s Mbps", b);
        value = txt_line_cut(TXT_CAPTION, val, 218, 224, 234, 255, 128.0f);
        txt_draw(value, r.x + r.w - value.w, rowY - 8.0f);
      }
    } else {
      txt_draw(txt_line_cut(TXT_CAPTION, i18n(ve == 1 ? "Measuring…" : "No source measured."),
                                   170, 178, 190, 255, r.w), r.x, y + 48.0f);
    }
  }
}

static void drawThroughput(float y0, float ar, float ag, float ab, Uint32 now) {
  float x0 = areaX(), W = areaW(), we = W * 0.53f;
  GfxRect left = { x0, y0, we, 640.0f };
  GfxRect dir = { x0 + we + 80.0f, y0, W - we - 80.0f, 640.0f };
  // The data sits on the app's background, without the two cards of the old
// screen.
  gfx_color((GfxRect){ dir.x - 40.0f, y0, 1.0f, 620.0f }, 1.0f,
          0.24f, 0.26f, 0.30f, 1.0f);
  drawThroughputSummary(left, ar, ag, ab, now);
  drawThroughputOrigin(dir, ar, ag, ab);
  txt_draw(txt_line(TXT_CAPTION, i18n(atomic_load(&vz.state) == 1 ? "Back cancels the test"
                                                                          : "OK tests again · Back closes"),
                         172, 176, 184, 255),
               x0, y0 + 666.0f);
}

void diagnostics_draw(Uint32 now) {
  int state = atomic_load(&d.state);
  int made_it = atomic_load(&d.made_ones), total = atomic_load(&d.total);
  int items = 0, pend = 0, hot = 0, threads = 0, threadsMax = 0;
  long bytes = 0, bytesHot = 0, memTotal = 0, limit = 0;
  float ar, ag, ab, yContent, x0 = areaX(), W = areaW(), cw = columnW();
  char v[160];
  settings_accent(&ar, &ag, &ab);
  tex_stats(&items, &pend, &bytes, &hot, &bytesHot);
  tex_budget_info(NULL, &memTotal, NULL, NULL);
  limit = tex_budget_bytes();
  tex_threads_info(&threads, &threadsMax);
  // The main navigation takes the top center of the screen. The diagnostic's
  // header starts below it, including on the results and on the throughput.
  { const float yHeader = 162.0f;
    TxtLine ttl = txt_line_cut(TXT_TITLE2, i18n("Diagnostics and optimization"),
                                  255, 255, 255, 255, W);
    txt_draw(ttl, x0, yHeader);
    if (state == 0 && !vz.is_open) {
      TxtLine sub = txt_line_cut(TXT_BODY, i18n("Test this TV's add-ons, artwork and sources; the report is sent to support."),
                                     178, 182, 190, 255, W);
      txt_draw(sub, x0, yHeader + (float)ttl.h + 6.0f);
      yContent = yHeader + (float)ttl.h + 6.0f + (float)sub.h + 22.0f;
    } else {
      // Results and a test in progress need the subtitle's space to keep the
      // buttons and the navigation hint inside the safe area.
      yContent = yHeader + (float)ttl.h + 18.0f;
    } }

  if (vz.is_open) {
    drawThroughput(yContent, ar, ag, ab, now);
  } else if (state == 0) {
    // Start screen: open choice, TV measurements and the test's path.
    // The controls stay in the footer, inside the fixed rail's usable area.
    const float y = yContent, leftW = W * 0.48f;
    const float rightX = x0 + leftW + 68.0f;
    const float rightW = x0 + W - rightX;
    const float stageW = W / 5.0f;
    static const char *const STEPS[5] = {
      "Checks add-ons",
      "Measures artwork sources",
      "Compares the current cache",
      "Tests a new profile",
      "Keeps or restores",
    };
    PtvProfile current, cand;
    int locked, i;
    long mem;
    profileCurrent(&current, &locked, &mem);
    ptv_candidate(ptv_platform(), mem, focusMode ? PTV_PERF : PTV_QUALITY,
                  locked, &cand);
    txt_draw(txt_line(TXT_BODY, i18n("Goal"), 238, 242, 248, 255), x0, y);
    txt_draw(txt_line_cut(TXT_CAPTION, i18n("Left and right choose the goal"),
                                 154, 164, 178, 255, leftW), x0, y + 40.0f);
    // The two choices share one line; the underline marks the active one without
    // creating two cards competing with the TV summary.
    gfx_color((GfxRect){ x0, y + 139.0f, leftW, 2.0f }, 1.0f,
            0.21f, 0.23f, 0.27f, 1.0f);
    for (i = 0; i < 2; i++) {
      int chosen = focusMode == i;
      float tabX = x0 + (float)i * leftW * 0.5f;
      TxtLine name_str = txt_line(TXT_BODY, i18n(i ? "Performance" : "Quality"),
                                chosen ? 244 : 142, chosen ? 246 : 150,
                                chosen ? 250 : 162, 255);
      txt_draw(name_str, tabX + (leftW * 0.5f - name_str.w) * 0.5f, y + 91.0f);
      if (chosen) gfx_color((GfxRect){ tabX, y + 137.0f, leftW * 0.5f, 5.0f },
                            1.0f, ar, ag, ab, focusLine ? 0.62f : 1.0f);
    }
    txt_block(TXT_HEADLINE, i18n(focusMode ? "Lighter sources, less prefetch and lower memory pressure"
                                           : "Sharpness at the displayed resolution with current preferences preserved"),
              238, 242, 248, x0, y + 168.0f, leftW - 12.0f, 40.0f, 1, 2);
    txt_block(TXT_CAPTION, i18n("If the retest of the same sample gets worse, the previous profile comes back by itself and the screen says why."),
              154, 164, 178, x0, y + 274.0f, leftW - 16.0f, 28.0f, 1, 2);

    txt_draw(txt_line(TXT_BODY, i18n("What changes on this TV"), 238, 242, 248, 255),
                 rightX, y);
    { GfxRect measures = { rightX - 28.0f, y, rightW + 28.0f, 0.0f };
      linesOfProfile(measures, y + 80.0f, 75.0f, &current, &cand); }
    for (i = 0; i < 3; i++)
      gfx_color((GfxRect){ rightX, y + 122.0f + i * 75.0f, rightW, 1.0f },
              1.0f, 0.18f, 0.20f, 0.23f, 1.0f);
    if (locked)
      txt_draw(txt_line_cut(TXT_CAPTION, i18n("Image memory was chosen in Settings and stays as is."),
                                   244, 218, 152, 255, rightW), rightX, y + 313.0f);

    gfx_color((GfxRect){ x0, y + 365.0f, W, 2.0f }, 1.0f,
            ar, ag, ab, 0.42f);
    txt_draw(txt_line(TXT_BODY, i18n("How it works"), 238, 242, 248, 255),
                 x0, y + 384.0f);
    txt_draw(txt_line(TXT_CAPTION, i18n("Five steps, in this order"),
                           154, 164, 178, 255), x0, y + 425.0f);
    gfx_color((GfxRect){ x0 + stageW * 0.5f, y + 481.0f, W - stageW, 2.0f },
            1.0f, 0.28f, 0.30f, 0.33f, 1.0f);
    for (i = 0; i < 5; i++) {
      char n[4];
      float cx = x0 + stageW * (i + 0.5f);
      snprintf(n, sizeof n, "%d", i + 1);
      gfx_color((GfxRect){ cx - 22.0f, y + 460.0f, 44.0f, 44.0f }, 0.5f,
              ar, ag, ab, 1.0f);
      { TxtLine t = txt_line(TXT_CAPTION, n, 16, 18, 22, 255);
        txt_draw(t, cx - t.w * 0.5f, y + 482.0f - t.h * 0.5f); }
      { TxtLine t = txt_line_cut(TXT_CAPTION, i18n(STEPS[i]), 220, 226, 236,
                                     255, stageW - 20.0f);
        txt_draw(t, cx - t.w * 0.5f, y + 514.0f); }
    }
    txt_draw(txt_line_cut(TXT_CAPTION, i18n("Up to 3 titles, 6 sources and 12 images; eight-minute limit"),
                                 160, 170, 182, 255, W), x0, y + 576.0f);
    txt_draw(txt_line_cut(TXT_CAPTION, i18n("The compact report is stored locally and only marked sent after server confirmation."),
                                 160, 170, 182, 255, W), x0, y + 605.0f);
    txt_draw(txt_line_cut(TXT_CAPTION, i18n("Does not change watched status, history, progress or scrobbling."),
                                 160, 170, 182, 255, W), x0, y + 634.0f);
    { TxtLine ok = txt_line(TXT_BODY, i18n(focusLine ? "OK starts the speed test"
                                                       : "OK starts diagnostics"),
                              ar * 255.0f, ag * 255.0f, ab * 255.0f, 255);
      int focus = focusLine == 1;
      TxtLine t = txt_line(TXT_BODY, i18n("Speed test"), focus ? 16 : 232,
                             focus ? 18 : 236, focus ? 22 : 244, 255);
      float w = (float)t.w + 64.0f, x = x0 + W - w;
      float yActions = y + 677.0f;
      txt_draw(ok, x0, yActions + 20.0f);
      // Cut BEFORE the button: with the fixed rail the line lost 144 and the hint
      // bumped into it.
      txt_draw(txt_line_cut(TXT_CAPTION, i18n(focusLine ? "Up: back to the goal · Back exits"
                                                               : "Down: speed test · Back exits"),
                                   172, 176, 184, 255, x - 32.0f - (x0 + ok.w + 32.0f)),
                   x0 + ok.w + 32.0f, yActions + 24.0f);
      // The same button as the result screen (drawButtons), on the right.
      if (focus) gfx_color((GfxRect){ x, yActions, w, 60.0f }, 0.5f, ar, ag, ab, 1.0f);
      else gfx_color((GfxRect){ x, yActions, w, 60.0f }, 0.5f, 0.13f, 0.15f, 0.19f, 1.0f);
      txt_draw(t, x + 32.0f, yActions + (60.0f - (float)t.h) * 0.5f); }
  } else if (state == 1) {
    // The progress takes the usable width: progress, path and TV measurements.
    // The measurements no longer compete for space with a list inside a card.
    float y = yContent + 10.0f, stageW = W / 6.0f, measureW = W / 4.0f;
    static const char *const STAGES[6] = {
      "Probing manifests, catalogs and sources",
      "Measuring each artwork source",
      "Artwork with a cold cache",
      "Artwork with the current profile",
      "Artwork with the candidate profile",
      "Saving and sending the report",
    };
    static const char *const STAGES_SHORT[6] = {
      "Add-ons", "Artwork", "Cold cache", "Current profile", "Candidate profile", "Report",
    };
    int phase = atomic_load(&d.phase), i;
    float pct;
    if (phase < 1) phase = 1;
    if (phase > 6) phase = 6;
    // 60% for the network probes (the bulk of the time), the rest per stage.
    pct = phase <= 2 ? (total > 0 ? 60.0f * (float)made_it / (float)total : 4.0f)
                    : 60.0f + (float)(phase - 2) * 9.0f;
    txt_draw(txt_line(TXT_BODY, i18n("Diagnostics running"), 238, 242, 248, 255),
                 x0, y);
    txt_draw(txt_line_cut(TXT_CAPTION, i18n(STAGES[phase - 1]), 160, 170, 182,
                                 255, W - 180.0f), x0, y + 43.0f);
    snprintf(v, sizeof v, "%d%%", (int)pct);
    { TxtLine value = txt_line(TXT_TITLE2, v, 246, 249, 255, 255);
      txt_draw(value, x0 + W - value.w, y - 8.0f); }
    { float filled = W * pct / 100.0f;
      float marker = fmaxf(12.0f, fminf(W - 12.0f, filled));
      gfx_color((GfxRect){ x0, y + 116.0f, W, 10.0f }, 0.5f,
              0.18f, 0.20f, 0.24f, 1.0f);
      if (filled > 1.0f)
        gfx_color((GfxRect){ x0, y + 116.0f, filled, 10.0f }, 0.5f,
                ar, ag, ab, 1.0f);
      gfx_color((GfxRect){ x0 + marker - 12.0f, y + 109.0f, 24.0f, 24.0f },
              0.5f, ar, ag, ab, 1.0f); }

    txt_draw(txt_line(TXT_BODY, i18n("Diagnostic stages"), 238, 242, 248, 255),
                 x0, y + 182.0f);
    gfx_color((GfxRect){ x0 + stageW * 0.5f, y + 264.0f, W - stageW, 2.0f },
            1.0f, 0.25f, 0.27f, 0.30f, 1.0f);
    if (phase > 1)
      gfx_color((GfxRect){ x0 + stageW * 0.5f, y + 264.0f,
                         stageW * (float)(phase - 1), 2.0f },
              1.0f, ar, ag, ab, 0.86f);
    for (i = 0; i < 6; i++) {
      float cx = x0 + stageW * (i + 0.5f);
      int made = i + 1 < phase, current = i + 1 == phase;
      float diam = current ? 42.0f : 32.0f;
      TxtLine label2;
      gfx_color((GfxRect){ cx - diam * 0.5f, y + 265.0f - diam * 0.5f, diam, diam },
              0.5f, made || current ? ar : 0.22f, made || current ? ag : 0.24f,
              made || current ? ab : 0.28f, made ? 0.75f : 1.0f);
      { char n[4]; TxtLine number;
        snprintf(n, sizeof n, "%d", i + 1);
        number = txt_line(TXT_CAPTION, n, made || current ? 16 : 166,
                          made || current ? 18 : 174, made || current ? 22 : 186, 255);
        txt_draw(number, cx - number.w * 0.5f, y + 265.0f - number.h * 0.5f); }
      label2 = txt_line_cut(TXT_CAPTION, i18n(STAGES_SHORT[i]),
                              made || current ? 230 : 150, made || current ? 234 : 160,
                              made || current ? 242 : 174, 255, stageW - 16.0f);
      txt_draw(label2, cx - label2.w * 0.5f, y + 303.0f);
    }
    gfx_color((GfxRect){ x0, y + 379.0f, W, 1.0f }, 1.0f,
            0.25f, 0.27f, 0.30f, 1.0f);
    { const char *labels[4] = {
        "Network steps", "Memory used by images", "Threads in use",
        "Full-screen backdrop width"
      };
      char values[4][64];
      snprintf(values[0], sizeof values[0], i18n("%d of %d"), made_it, total);
      if (limit > 0)
        snprintf(values[1], sizeof values[1], "%ld / %ld MB",
                 bytes / (1024L * 1024L), limit / (1024L * 1024L));
      else snprintf(values[1], sizeof values[1], "%s", i18n("unavailable"));
      snprintf(values[2], sizeof values[2], i18n("%d of %d"), threads, threadsMax);
      snprintf(values[3], sizeof values[3], "%d px", tex_ceiling_hero());
      for (i = 0; i < 4; i++) {
        float mx = x0 + measureW * i;
        txt_draw(txt_line_cut(TXT_HEADLINE, values[i], 238, 242, 248, 255,
                                     measureW - 24.0f), mx, y + 415.0f);
        txt_draw(txt_line_cut(TXT_CAPTION, i18n(labels[i]), 156, 166, 178,
                                     255, measureW - 24.0f), mx, y + 465.0f);
      } }
    txt_draw(txt_line_cut(TXT_CAPTION,
                                 i18n("Back cancels and stops this session requests."),
                                 176, 184, 194, 255, W), x0, y + 618.0f);
  } else if (state == 2) {
    GfxRect tl = { x0, yContent, cw, 340.0f };
    GfxRect tr = { x0 + cw + 80.0f, yContent, cw, 340.0f };
    GfxRect bl = { x0, yContent + 360.0f, cw, 300.0f };
    GfxRect br = { x0 + cw + 80.0f, yContent + 360.0f, cw, 300.0f };
    static const char *const STAGE_ROT[4] = { "Manifests", "Catalogs", "Artwork", "Sources" };
    int times[4];
    int coverage = coveragePercent(), color;
    const char *txtAp;
    times[0] = d.manifestMs; times[1] = d.catalogMs;
    times[2] = d.assetsMs + d.sourcesMs; times[3] = d.streamMs;
    panel(tl, ar, ag, ab);
    panel(tr, ar, ag, ab);
    panel(bl, ar, ag, ab);
    panel(br, ar, ag, ab);
    panelTitle(tl, "Overall result", d.coveragePartial ? "Partial sample coverage" : "Sample complete");
    snprintf(v, sizeof v, "%d%%", coverage);
    txt_draw(txt_line(TXT_TITLE2, v, ar * 255.0f, ag * 255.0f, ab * 255.0f, 255), tl.x + 28.0f, tl.y + 92.0f);
    barProgress((GfxRect){ tl.x + 28.0f, tl.y + 170.0f, tl.w - 56.0f, 14.0f }, (float)coverage, ar, ag, ab, 0, now);
    metric(tl, tl.y + 206.0f, "Main bottleneck", i18n(bottleneckMain()), 244, 224, 172);
    { int ok = d.imagesOk, fal = d.imagesFailures, k;
      for (k = 1; k < PTV_N_SOURCES; k++) { ok += d.source2[k].ok; fal += d.source2[k].failures; }
      snprintf(v, sizeof v, i18n("%d ok · %d failed"), ok, fal); }
    metric(tl, tl.y + 250.0f, "Artwork", v, 210, 218, 230);
    snprintf(v, sizeof v, "%s", i18n(atomic_load(&d.sending) ? "sending…"
                                    : d.sendFailed ? "saved; sending failed"
                                    : d.sent ? "sent to support" : "saved locally"));
    metric(tl, tl.y + 294.0f, "Report", v, d.sendFailed ? 240 : 170, d.sendFailed ? 170 : 220, d.sendFailed ? 150 : 190);

    drawSources(tr, ar, ag, ab);

    panelTitle(bl, "Time per step", "Largest total time in the sample; a single failure does not fail the add-on.");
    chartBars((GfxRect){ bl.x + 32.0f, bl.y + 94.0f, bl.w - 64.0f, 80.0f }, times, STAGE_ROT, 4, ar, ag, ab);
    snprintf(v, sizeof v, "%ld / %ld MB", bytes / (1024L * 1024L), limit > 0 ? limit / (1024L * 1024L) : 0L);
    metric(bl, bl.y + 218.0f, "Memory used by images", v, 220, 226, 236);
    snprintf(v, sizeof v, i18n("%d pending · %d on screen"), pend, hot);
    metric(bl, bl.y + 254.0f, "Image queue", v, 176, 188, 202);

    txtAp = textApp(&color);
    panelTitle(br, "What was applied", d.mode == DIAG_PERF ? "Performance" : "Quality");
    txt_draw(txt_line_cut(TXT_BODY, i18n(txtAp), color == 1 ? 170 : color == 2 ? 244 : 214,
                                 color == 1 ? 222 : color == 2 ? 196 : 220, color == 1 ? 190 : color == 2 ? 150 : 230,
                                 255, br.w - 56.0f),
                 br.x + 28.0f, br.y + 92.0f);
    if (d.reason)
      txt_draw(txt_line_cut(TXT_CAPTION, i18n(d.reason), 240, 176, 150, 255, br.w - 56.0f),
                   br.x + 28.0f, br.y + 128.0f);
    // The TESTED CANDIDATE shows as before -> after whenever it went live,
    // whether or not it stayed: the verdict above says which of the two holds.
    // Without a candidate (equal, no sample), only what holds now.
    { int tested = d.app == DA_KEPT || d.app == DA_RESTORED_AUTO ||
                    d.app == DA_RESTORED_MANUAL || d.app == DA_CANCELLED ||
                    d.app == DA_NOISE;
      PtvProfile current_;
      int tr_;
      long m_;
      profileCurrent(&current_, &tr_, &m_);
      if (tested) linesOfProfile(br, br.y + 158.0f, 32.0f, &d.perfBefore, &d.perfCand);
      else linesOfProfile(br, br.y + 158.0f, 32.0f, &current_, &current_); }
    if (d.medBefore.artsMs || d.medAfter.artsMs) {
      snprintf(v, sizeof v, "%d → %d ms", d.medBefore.artsMs, d.medAfter.artsMs);
      metric(br, br.y + 254.0f, "Artwork, same sample", v, 214, 220, 230);
    }
    drawButtons(yContent + 680.0f, ar, ag, ab);
    txt_draw(txt_line(TXT_CAPTION, i18n("Left and right choose · OK confirms · Back exits"), 172, 176, 184, 255),
                 x0, yContent + 755.0f);
  } else {
    int color;
    float px = x0 + (W - 1400.0f) * 0.5f;   // 260 on the whole screen
    panel((GfxRect){ px, 260.0f, 1400.0f, 360.0f }, ar, ag, ab);
    txt_draw(txt_line(TXT_TITLE2, i18n(d.error[0] ? d.error : "The test was cancelled."), 240, 190, 180, 255), px + 60.0f, 340.0f);
    txt_draw(txt_line(TXT_BODY, i18n(d.app == DA_CANCELLED ? textApp(&color)
                                          : "No configuration was changed."), 182, 190, 202, 255), px + 60.0f, 420.0f);
    txt_draw(txt_line(TXT_CAPTION, i18n("OK tries again · Back exits"), 172, 176, 184, 255), px + 60.0f, 540.0f);
  }
  if (d.intro) drawPresentation(0);
}

int diagnostics_wants_quit(void) { return quitScreen; }

void diagnostics_end(void) {
  atomic_store(&d.cancelled, 1);
  if (d.thread) { SDL_WaitThread(d.thread, NULL); d.thread = NULL; }
  if (d.threadSug) {
    SDL_WaitThread(d.threadSug, NULL); d.threadSug = NULL;
    if (d.sugState == DS_TESTING) settings_set_highlight(d.sugSourceBefore, d.sugDifBefore);
  }
  if (d.threadSend) { SDL_WaitThread(d.threadSend, NULL); d.threadSend = NULL; }
  atomic_store(&vz.cancelled, 1);
  if (vz.thread) { SDL_WaitThread(vz.thread, NULL); vz.thread = NULL; }
  undoExperiment();
}
