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
//      It is the draw thread because tex_obter and tex_esquecer touch GL
//      textures;
//   4. comparison (ptv_decidir): worse -> the previous one comes back BY
//      ITSELF and the screen says why; within the noise (no gain beyond the
//      margin) -> the previous one also comes back, `mantido_ruido`; measured
//      gain -> the profile stays and goes to disk;
//   5. diagnostic thread: report and upload.
//
// THE SPEED TEST ("Teste de velocidade", its own button) runs BY ITSELF, on
// another thread and with state outside `d`: the time of each addon's sources
// endpoint and 8 s of body from up to 3 real sources of different hosts,
// counted and discarded; the calculation that becomes "up to X GB per movie"
// lives in vazao.c. When it has run, the NUMBERS go into the report (vazao*
// keys), never a url or host.
//
// THE HIGHLIGHT SOURCE (user setting) NEVER changes by itself: the
// per-source measurement becomes a PROPOSAL written on the screen, and only
// the "Aplicar sugestao" button changes the setting — with the same retest and
// the same automatic rollback.
#include "diagnostico.h"
#include "addons.h"
#include "artehero.h"
#include "artereserva.h"
#include "catalogo.h"
#include "avisos.h"
#include "dados.h"
#include "gfx.h"
#include "idioma.h"
#include "ajustes.h"
#include "layout.h"
#include "perfiltv.h"
#include "rede.h"
#include "fonteauto.h"
#include "streams.h"
#include "vazao.h"
#include "tex_cache.h"
#include "text.h"
#include "js.h"
#include <stdatomic.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef NV_VERSAO
#define NV_VERSAO "dev"
#endif
#ifndef NV_DIAG_AUTO_OPT
/* ON since 22/09/2026. It stayed off while there was no retest: applying a
 * profile without comparing was inventing a gain. Now the candidate only stays
 * if the SAME sample, measured before and after through the texture cache, did
 * not get worse; if it did, the previous one comes back by itself
 * (concluirComparacao). -DNV_DIAG_AUTO_OPT=0 goes back to report-only mode for
 * a measurement build. */
#define NV_DIAG_AUTO_OPT 1
#endif

#define DIAG_MAX_ADDONS 16
#define DIAG_MAX_ASSETS 12
#define DIAG_TIMEOUT_S  6
#define DIAG_SESSAO_MS (8u * 60u * 1000u)
#define DIAG_MANIFEST_MAX (512L * 1024L)
#define DIAG_STREAM_MAX   (1024L * 1024L)
#define DIAG_ASSET_MAX    (12L * 1024L * 1024L)
// Sample: 3 titles (the same as the video sources) and up to 10 arts through
// the cache.
#define DIAG_MAX_TITULOS 3
#define DIAG_MAX_ARTES   10
// Width of the poster requested in the sample: the home's standing card (212
// dp) with decode slack. The exact number doesn't matter; what matters is that
// it is the SAME across the passes.
#define DIAG_LARG_CARTAZ 240.0f
// Deadline of ONE pass through the cache. 12 s covers 10 arts with a warm disk
// even on the Samsung (a 1280 background decoded in ~1.5 s, measured on 17/09);
// whatever goes beyond that counts as a failure of the pass, and does not hang
// the diagnostic.
#define DIAG_PASSE_PRAZO_MS 12000u
// If the screen leaves the stage in the middle of the passes (the side bar
// opens on top), the diagnostic thread gives up after 90 s and undoes the
// experiment by itself.
#define DIAG_PASSES_MAX_MS 90000u

typedef enum {
  DR_UNUSED = 0, DR_OK, DR_DESATIVADO, DR_OFFLINE, DR_AUTH,
  DR_NOT_FOUND, DR_RATE_LIMIT, DR_INVALIDO, DR_VAZIO, DR_SERVIDOR,
  DR_INCOMPATIVEL
} DiagResultado;

// What the automatic application did, for the screen and for the report.
typedef enum {
  DA_NENHUM = 0,
  DA_MANTIDO,          // candidato aplicado, reteste passou na margem (ptv_decidir)
  DA_RESTAURADO_AUTO,  // reteste piorou: o anterior voltou sozinho
  DA_IGUAL,            // the candidate is what is already in force
  DA_SEM_AMOSTRA,      // nenhuma arte para comparar
  DA_SEM_CHECKPOINT,   // could not write the checkpoint: nothing applied
  DA_DESLIGADO,        // build com NV_DIAG_AUTO_OPT=0
  DA_CANCELADO,        // Back in the middle: the previous one came back
  DA_RESTAURADO_MANUAL, // the person asked for the previous one
  DA_RUIDO             // did not get worse, but did not gain beyond the margin: the previous one came
// back
} DiagAplicacao;

// The "Aplicar sugestao" button for the highlight art.
typedef enum { DS_NENHUMA = 0, DS_PROPOSTA, DS_TESTANDO, DS_MANTIDA, DS_DESFEITA } DiagSugEstado;

typedef struct {
  char nome[64];
  char host[160];
  char resultado[32];
  int ativo;
  int http;
  int bytes;
  int manifest_ms;
  int catalog_http;
  int catalog_ms;
  int catalog_ok;
  int stream_ms;
  int asset_ms;
  int asset_bytes;
  int catalogo;
  int stream;
  int legenda;
} DiagAddon;

typedef struct {
  char url[512];
  int heroi;
  int feito, ok, ms;
} DiagArte;

typedef struct {
  _Atomic int estado; // 0 parado, 1 rodando, 2 pronto, 3 cancelado, 4 falhou
  _Atomic int fase;   // 1 addons, 2 art sources, 3 cold, 4 before, 5 after, 6 upload
  _Atomic int total;
  _Atomic int feitos;
  _Atomic int cancelado;
  _Atomic int sondasProntas;   // fio -> desenho: fases 1 e 2 acabaram
  _Atomic int passesProntos;   // desenho -> fio: comparacao decidida
  _Atomic int experimento;     // candidate live, still without a verdict
  _Atomic int enviando;
  _Atomic int sugPronta;       // the suggestion thread finished the measurement
  SDL_Thread *fio, *fioEnvio, *fioSug;
  DiagnosticoModo modo;
  char id[40];
  DiagAddon addon[DIAG_MAX_ADDONS];
  int nAddon;
  int nAssets;
  int imagensOk;
  int imagensFalhas;
  int assetsMs;
  int assetsBytes;
  char assetUrl[DIAG_MAX_ASSETS][512];
  int manifestMs;
  int catalogMs;
  int streamMs;
  int manifestOk;
  int manifestFalhas;
  int catalogOk;
  int catalogFalhas;
  int streamOk;
  int streamFalhas;
  // Sample of titles, COPIED on the draw thread: artehero returns a static
  // buffer and cat_item changes when the catalog reloads.
  CatItem titulo[DIAG_MAX_TITULOS];
  int nTitulo;
  char fonteUrl[DIAG_MAX_TITULOS][PTV_N_FONTES][512];
  PtvFonte fonte[PTV_N_FONTES];
  // The CARD of each title with the settings in force, and the signature of what
  // each download returned (real url + FNV of the bytes): it is what decides
  // `igual_ao_card` per source (medirFontesDeArte).
  char cardUrl[DIAG_MAX_TITULOS][512];
  char realUrl[DIAG_MAX_TITULOS][PTV_N_FONTES][600];
  unsigned long long hashArte[DIAG_MAX_TITULOS][PTV_N_FONTES];
  long bytesArte[DIAG_MAX_TITULOS][PTV_N_FONTES];
  int fontesMs;
  // Passes through the texture cache.
  DiagArte arte[DIAG_MAX_ARTES];
  int nArte;
  int passe;              // 0 none, 1 cold, 2 before, 3 after
  Uint32 passeIni;
  int passePior;
  long passeDesp0;
  // VISIBLE art evicted from startup until the cold pass: the out-of-memory
  // signal that justifies raising the budget (ptv_decidir).
  long despSessao;
  PtvMedida medFrio, medAntes, medDepois;
  PtvPerfil perfAntes, perfCand;
  int travadoMb;
  char *cfgAntes;         // the approved profile that was in force before (or NULL)
  DiagAplicacao aplicacao;
  const char *motivo;
  // Highlight art suggestion.
  PtvSugestao sug;
  DiagSugEstado sugEstado;
  int sugCalculada;
  int sugFonteAntes, sugDifAntes;
  char sugUrlA[DIAG_MAX_TITULOS][512], sugUrlB[DIAG_MAX_TITULOS][512];
  PtvMedida sugA, sugB;
  const char *sugMotivo;
  int enviado;
  int envioFalhou;
  char registroId[96];
  int intro;
  int botao;
  Uint32 inicioMs;
  int coberturaParcial;
  // The speed test finished AFTER the upload: the report was reassembled with it
  // and the "Enviar de novo" (Send again) shows up (botaoVisivel).
  int vazaoPendente;
  char erro[128];
  char relatorio[20000];
} Diagnostico;

static Diagnostico d;
static int focoModo;
// On the goal choice: 0 = the goal cards, 1 = the speed test button below
// them (up and down swap).
static int focoLinha;

// ---------------------------------------------------------------------------
// SPEED TEST (vazao.h): its OWN state, outside `d`.
//
// Outside `d` because it runs by itself, before or after the diagnostic, and
// the diagnostic's "Testar de novo" zeroes the whole `d` — the throughput
// result has to survive that to go into the report. A single thread, the same
// pattern as the others (atomic state, joined in juntarFios, canceled by Back);
// the two tests never run at the same time, so that one doesn't measure the
// network busy with the other.
#define VAZ_POR_ADDON   3    // candidatas guardadas por addon
#define VAZ_MAX_CAND    24
#define VAZ_TENTATIVAS  6    // urls tocadas no maximo (resolucao + medida)
// Seconds of body per source. #ifndef only so tests/vazao.sh can shorten it.
#ifndef VAZ_JANELA_S
#define VAZ_JANELA_S    8
#endif
#define VAZ_TITULOS     2    // 2nd title only if the 1st brought no measurable source
#define VAZ_ORCAMENTO_MS 45000u  // past this, it doesn't start another source
// The Range starts 5 MB INTO the file: the start of an MKV/MP4 is header, and
// the CDN usually serves it from a warm cache — it would measure the cache, not
// the source.
#define VAZ_INICIO_BYTE (5L * 1024L * 1024L)
// Cap of bytes per source, only against a wrong calculation: the bytes are
// discarded and none of this stays in memory. 8 s at 1 Gbps is 1 GB.
#define VAZ_TETO_BYTES  (1536LL * 1024LL * 1024LL)

typedef enum {
  VR_OK = 0, VR_SEM_ADDONS, VR_SEM_FONTES, VR_AVISO, VR_RECUSADO,
  VR_SEM_RESPOSTA, VR_NAVEGADOR, VR_CURTO, VR_CANCELADO, VR_N
} VazResultado;

typedef struct {
  int medido;       // 0 = off or no sources in the manifest
  int ms, http, ok;
  int fontes;       // streams na resposta
  int candidatas;   // com link direto medivel
} VazAddon;

typedef struct {
  int kbps[VAZAO_SEG_MAX];
  int n;
  VazaoResumo r;
  int http;
  long long bytes;
  unsigned long ms;
} VazFonte;

typedef struct {
  char url[4096];
  char cab[512];
  long pontos;
  unsigned char acima;
} VazCand;

typedef struct {
  _Atomic int estado;     // 0 parado, 1 rodando, 2 pronto, 3 cancelado
  _Atomic int fase;       // 1 add-ons, 2 fontes
  _Atomic int total, feitos, cancelado;
  _Atomic int nFonte;     // thread -> draw: source[k] already written for k < nFonte
  SDL_Thread *fio;
  int aberto;             // the screen shows the test in place of the diagnostic
  int modo;               // FONTEAUTO_*, read on the draw thread
  char titulo[VAZ_TITULOS][64];
  int nTitulo;
  VazAddon addon[DIAG_MAX_ADDONS];
  int nAddon;
  VazCand cand[VAZ_MAX_CAND];
  int nCand;
  VazFonte fonte[VAZAO_FONTES_MAX];
  int tentadas;
  int falhas[VR_N];
  int amostra[VAZAO_AMOSTRAS_MAX];
  int nAmostra;
  VazaoResumo resumo;
  VazResultado resultado;
  Uint32 inicioMs, fonteIniMs;
} Vazao;

static Vazao vz;
static int sairTela;
// THE SETTINGS SHORTCUT (Ajustes › Diagnóstico › Teste de velocidade).
// `pedido` is the message from diagnostico_abrir_velocidade to the
// diagnostico_iniciar that comes right after; `soVelocidade` is the screen
// opened ONLY for the test: no presentation, no goal choice, and the result's
// Back leaves the screen instead of falling into the choice the person never
// saw.
static int velocidadePedida, soVelocidade;
static int introGlobal;
static int introDecidido;

static const char *gargaloPrincipal(void);

static int apresentacaoVista(void) {
  char *marca = dados_ler("diagnostico-otimizacao-intro.cfg");
  int vista = marca != NULL;
  free(marca);
  return vista;
}

static int sessaoExpirada(void) {
  return d.inicioMs && SDL_GetTicks() - d.inicioMs >= DIAG_SESSAO_MS;
}

static RedeControle controleDiagnostico(long maxBytes) {
  RedeControle c;
  c.max_bytes = maxBytes;
  c.cancelado = (volatile int *)&d.cancelado;
  return c;
}

// NO dados_fs_travar AROUND dados_gravar/ler/apagar: each one already locks
// internally, and Tizen's lock is not recursive. The two together on the draw
// thread froze the Samsung at the presentation's OK (issue #113, 1.4.2); on
// the LG the lock is empty and nothing showed. tests/diagnostico.sh turns the
// real lock on.
static void marcarApresentacaoVista(void) {
  dados_gravar("diagnostico-otimizacao-intro.cfg", "versao=1\n");
}

static void campoSeguro(char *dst, size_t cap, const char *src) {
  size_t n = 0;
  if (!dst || !cap) return;
  if (!src) src = "";
  while (*src && n + 1 < cap) {
    unsigned char c = (unsigned char)*src++;
    dst[n++] = (c < 0x20 || c == '|' || c == '=' || c == '\n' || c == '\r') ? '_' : (char)c;
  }
  dst[n] = 0;
}

static const char *resultadoNome(DiagResultado r) {
  switch (r) {
    case DR_OK: return "ok";
    case DR_DESATIVADO: return "desativado";
    case DR_OFFLINE: return "sem_resposta";
    case DR_AUTH: return "autenticacao";
    case DR_NOT_FOUND: return "nao_encontrado";
    case DR_RATE_LIMIT: return "limite";
    case DR_INVALIDO: return "invalido";
    case DR_VAZIO: return "vazio";
    case DR_SERVIDOR: return "erro_servidor";
    case DR_INCOMPATIVEL: return "incompativel";
    default: return "desconhecido";
  }
}

static const char *aplicacaoNome(DiagAplicacao a) {
  switch (a) {
    case DA_MANTIDO: return "aplicada";
    case DA_RESTAURADO_AUTO: return "restaurada_auto";
    case DA_IGUAL: return "ja_no_perfil";
    case DA_SEM_AMOSTRA: return "sem_amostra";
    case DA_SEM_CHECKPOINT: return "sem_checkpoint";
    case DA_DESLIGADO: return "padrao_mantido";
    case DA_CANCELADO: return "cancelada";
    case DA_RESTAURADO_MANUAL: return "restaurada_manual";
    case DA_RUIDO: return "mantido_ruido";
    default: return "sem_acao";
  }
}

static int jsonValido(const char *corpo) {
  const char *fim;
  if (!corpo || (corpo[0] != '{' && corpo[0] != '[')) return 0;
  fim = js_fim(corpo);
  if (!fim || fim == corpo) return 0;
  while (*fim && (unsigned char)*fim <= ' ') fim++;
  return *fim == 0;
}

static DiagResultado classificar(int status, const char *corpo) {
  if (status == 401 || status == 403) return DR_AUTH;
  if (status == 404) return DR_NOT_FOUND;
  if (status == 429) return DR_RATE_LIMIT;
  if (status >= 500) return DR_SERVIDOR;
  if (!corpo) return DR_OFFLINE;
  if (!corpo[0]) return DR_VAZIO;
  if (!jsonValido(corpo)) return DR_INVALIDO;
  return DR_OK;
}

// Id of the sample title `ordem`. Reads the COPY made on the draw thread: the
// catalog may reload while the diagnostic thread runs.
static const char *amostraTitulo(int ordem) {
  if (d.nTitulo > 0) return d.titulo[ordem % d.nTitulo].imdb;
  return "tt0111161";
}

// The SOURCES ENDPOINT of addon `i` for movie `id`, measured. It is the SAME
// request in both tests: the diagnostic only counts time and status (and
// throws the body away); the speed test also takes from it the candidates to
// measure.
static char *baixarFontesAddon(int i, const char *id, const RedeControle *controle,
                               RedeMedida *medida) {
  char url[ADD_REQUEST_URL_MAX];
  { char recurso[160];
    snprintf(recurso, sizeof recurso, "/stream/movie/%s.json", id);
    if (!addons_montar_url(i, recurso, url, sizeof url)) return 0; }
  return rede_baixar_medido_controle(url, DIAG_TIMEOUT_S, NULL, controle, medida);
}

static int fontesRespondeu(const char *corpo, const RedeMedida *m) {
  return corpo && m->status >= 200 && m->status < 300 && !m->limitado && jsonValido(corpo);
}

static int extrairUrl(const char *json, const char *campo, char *dst, size_t cap) {
  const char *p, *q;
  size_t n;
  if (!json || !campo || !dst || cap < 2) return 0;
  dst[0] = 0;
  p = strstr(json, campo);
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

static void medirAsset(const char *url) {
  Uint32 inicio;
  long n = 0;
  char *corpo;
  RedeMedida medida;
  RedeControle controle = controleDiagnostico(DIAG_ASSET_MAX);
  if (!url || !*url || d.nAssets >= DIAG_MAX_ASSETS || atomic_load(&d.cancelado)) return;
  if (sessaoExpirada()) { d.coberturaParcial = 1; return; }
  snprintf(d.assetUrl[d.nAssets], sizeof d.assetUrl[d.nAssets], "%s", url);
  inicio = SDL_GetTicks();
  corpo = rede_baixar_bin_medido_controle(url, DIAG_TIMEOUT_S, NULL, &controle, &n, &medida);
  d.assetsMs += (int)(SDL_GetTicks() - inicio);
  if (corpo && n > 0) {
    d.imagensOk++;
    d.assetsBytes += (int)(n > 2147483647L ? 2147483647L : n);
  } else if (!medida.cancelado) d.imagensFalhas++;
  d.nAssets++;
  if (medida.cancelado) atomic_store(&d.cancelado, 1);
  free(corpo);
}

// ONE ART FROM ONE SOURCE: resolution (only virtual url: TMDB /find or Trakt
// /search/imdb, with no cache — it is the cost that tex_cache's network thread
// pays once per title) and download, with bytes and the size read from the
// header. Outside the draw thread: only network and arithmetic.
static int medirUrlArte(const char *url, int *resolveMs, int *downloadMs,
                        long *bytes, int *w, int *h,
                        char *final, size_t nFinal, unsigned long long *hash) {
  char real[600];
  const char *alvo = url;
  Uint32 t0;
  long n = 0;
  char *corpo;
  RedeMedida medida;
  RedeControle controle = controleDiagnostico(DIAG_ASSET_MAX);
  *resolveMs = *downloadMs = 0; *bytes = 0; *w = *h = 0;
  if (!url || !*url) return 0;
  t0 = SDL_GetTicks();
  { int r = arte_fonte_resolver(url, real, sizeof real);
    *resolveMs = (int)(SDL_GetTicks() - t0);
    if (r < 0) return 0;
    if (r > 0) alvo = real; }
  corpo = rede_baixar_bin_medido_controle(alvo, DIAG_TIMEOUT_S, NULL, &controle, &n, &medida);
  *downloadMs = (int)medida.ms;
  if (medida.cancelado) atomic_store(&d.cancelado, 1);
  if (!corpo || n <= 0 || medida.status >= 400) { free(corpo); return 0; }
  *bytes = n;
  ptv_dimensoes((const unsigned char *)corpo, n, w, h);
  if (final && nFinal) snprintf(final, nFinal, "%s", alvo);
  if (hash) *hash = arte_bytes_hash(corpo, n);
  free(corpo);
  return 1;
}

// THE SAME ART AS THE CARD? Same real url (TMDB's size and Trakt's medium/full
// don't count: it is the same photo) or same bytes. The Cinemeta catalog and
// metahub by id land here by the bytes (1763947 in both in report 1669). The
// same photo RE-ENCODED (metahub x TMDB backdrop) does not: that would need
// comparing pixels, and the report says the comparison is by file.
static void chaveArte(const char *u, char *k, size_t n) {
  const char *p = strstr(u, "/t/p/");
  if (p && (p = strchr(p + 5, '/')) != NULL) { snprintf(k, n, "tmdb%s", p); return; }
  if (strstr(u, "media.trakt.tv/") && ((p = strstr(u, "/medium/")) || (p = strstr(u, "/full/")))) {
    snprintf(k, n, "trakt%s", strchr(p + 1, '/')); return;
  }
  snprintf(k, n, "%s", u);
}
static int mesmaArte(int t, int a, int b) {
  char ka[640], kb[640];
  if (!d.realUrl[t][a][0] || !d.realUrl[t][b][0]) return 0;
  chaveArte(d.realUrl[t][a], ka, sizeof ka);
  chaveArte(d.realUrl[t][b], kb, sizeof kb);
  if (!strcmp(ka, kb)) return 1;
  return d.bytesArte[t][a] == d.bytesArte[t][b] && d.hashArte[t][a] == d.hashArte[t][b];
}

// The background sources (catalog, Metahub, TMDB, Trakt, Apple TV,
// anime and the other from TMDB) and the logo, per title; then the title's
// CARD — which is almost always one of the urls already measured (the
// catalog's) and so costs no download — and the comparison of each source with
// it.
static void medirFontesDeArte(void) {
  int t, f;
  for (t = 0; t < d.nTitulo; t++) {
    int card = -1;
    for (f = 1; f < PTV_N_FONTES; f++) {
      PtvFonte *s = &d.fonte[f];
      int rMs, dMs, w, h;
      long b;
      if (!d.fonteUrl[t][f][0]) continue;
      if (atomic_load(&d.cancelado)) return;
      if (sessaoExpirada()) { d.coberturaParcial = 1; return; }
      if (medirUrlArte(d.fonteUrl[t][f], &rMs, &dMs, &b, &w, &h,
                       d.realUrl[t][f], sizeof d.realUrl[t][f], &d.hashArte[t][f])) {
        s->ok++;
        s->bytes += b;
        s->downloadOkMs += dMs;
        d.bytesArte[t][f] = b;
        if (w > 0) { s->largura = w; s->altura = h; }
      } else s->falhas++;
      s->resolveMs += rMs;
      s->downloadMs += dMs;
      if (dMs > s->downloadPiorMs) s->downloadPiorMs = dMs;
      d.fontesMs += rMs + dMs;
      atomic_fetch_add(&d.feitos, 1);
    }
    for (f = 1; f <= PTV_FONTE_FUNDO_MAX && card < 0; f++)
      if (d.cardUrl[t][0] && !strcmp(d.cardUrl[t], d.fonteUrl[t][f]) && d.realUrl[t][f][0]) card = f;
    if (card < 0 && d.cardUrl[t][0]) {
      // Card outside the sources (still, poster, addon url): downloads once,
      // outside the per-source times, in cell 0 (no source uses 0).
      int rMs, dMs, w, h;
      long b;
      if (medirUrlArte(d.cardUrl[t], &rMs, &dMs, &b, &w, &h,
                       d.realUrl[t][0], sizeof d.realUrl[t][0], &d.hashArte[t][0])) {
        d.bytesArte[t][0] = b;
        card = 0;
      }
    }
    if (card < 0) continue;
    for (f = 1; f <= PTV_FONTE_FUNDO_MAX; f++)
      if (f != card && d.realUrl[t][f][0] && mesmaArte(t, f, card)) d.fonte[f].iguais++;
    // The source that IS the card counts as equal to it, by definition.
    if (card > 0) d.fonte[card].iguais++;
  }
}

// ---------------------------------------------------------------------------
// PERFIL: aplicar, restaurar, persistir.

static void aplicarPerfilTex(const PtvPerfil *pf, int travado) {
  // The budget only changes when there is no manual choice (Settings,
  // NV_TEX_MB_FIXO of alto-cache, NUVIO_TEX_MB): the profile changes what
  // "Automatico" means.
  if (!travado) tex_definir_orcamento_auto_mb(pf->texMb);
  tex_definir_fios_rede(pf->fiosRede);
  tex_definir_teto_heroi(pf->heroiLarg);
}

static void perfilAtual(PtvPerfil *pf, int *travado, long *mem) {
  int mb = 0, fixo = 0;
  long m = 0;
  tex_orcamento_info(&mb, &m, &fixo, NULL);
  pf->texMb = mb;
  pf->fiosRede = tex_fios_rede();
  pf->heroiLarg = tex_teto_heroi_perfil();
  if (pf->heroiLarg <= 0) pf->heroiLarg = ptv_heroi_max(ptv_plataforma(), m);
  if (travado) *travado = fixo ? mb : 0;
  if (mem) *mem = m;
}

static const char *modoNome(void) {
  return d.modo == DIAG_DESEMPENHO ? "desempenho" : "qualidade";
}

static void restaurarAntes(void) {
  aplicarPerfilTex(&d.perfAntes, d.travadoMb);
  printf("[diagnostico] perfil anterior restaurado: %d MB, %d fios, heroi %d\n",
         d.perfAntes.texMb, d.perfAntes.fiosRede, d.perfAntes.heroiLarg);
  fflush(stdout);
}

// Whoever takes the experiment undoes it. Draw thread (Back, worse retest) or
// diagnostic thread (screen off stage): the atomic swap guarantees only once.
static int desfazerExperimento(void) {
  if (atomic_exchange(&d.experimento, 0) != 1) return 0;
  restaurarAntes();
  dados_apagar("diagnostico-otimizacao.checkpoint");
  return 1;
}

// Candidate live. 0 = nothing applied (d.aplicacao says why).
static int aplicarCandidato(void) {
  long mem = 0;
  char ck[256];
  int ok;
  perfilAtual(&d.perfAntes, &d.travadoMb, &mem);
  ptv_candidato(ptv_plataforma(), mem,
                d.modo == DIAG_DESEMPENHO ? PTV_DESEMPENHO : PTV_QUALIDADE,
                d.travadoMb, &d.perfCand);
#if !NV_DIAG_AUTO_OPT
  d.aplicacao = DA_DESLIGADO;
  return 0;
#endif
  if (!memcmp(&d.perfCand, &d.perfAntes, sizeof d.perfCand)) {
    d.aplicacao = DA_IGUAL;
    return 0;
  }
  // CHECKPOINT BEFORE TOUCHING ANYTHING: the candidate lives only in memory until
  // the verdict, so a shutdown in the middle doesn't leave it saved. The file
  // exists so the next startup knows the experiment was interrupted and erases
  // the trace, and so the report can tell it. Without being able to write it,
  // nothing changes.
  snprintf(ck, sizeof ck,
           "versao=2\nestado=experiment_pending\ntex_mb=%d\nfios_rede=%d\nheroi=%d\ntravado=%d\n",
           d.perfAntes.texMb, d.perfAntes.fiosRede, d.perfAntes.heroiLarg, d.travadoMb);
  ok = dados_gravar("diagnostico-otimizacao.checkpoint", ck);
  free(d.cfgAntes);
  d.cfgAntes = dados_ler("diagnostico-otimizacao.cfg");
  if (!ok) {
    snprintf(d.erro, sizeof d.erro, "%s", "Não foi possível salvar o checkpoint");
    d.aplicacao = DA_SEM_CHECKPOINT;
    return 0;
  }
  aplicarPerfilTex(&d.perfCand, d.travadoMb);
  atomic_store(&d.experimento, 1);
  printf("[diagnostico] candidato %s no ar: %d MB, %d fios, heroi %d (antes %d/%d/%d)\n",
         modoNome(), d.perfCand.texMb, d.perfCand.fiosRede, d.perfCand.heroiLarg,
         d.perfAntes.texMb, d.perfAntes.fiosRede, d.perfAntes.heroiLarg);
  fflush(stdout);
  return 1;
}

// The verdict has a MARGIN (ptv_decidir): worse restores; within the noise it
// also goes back to the previous one, writing nothing, so the TV doesn't switch
// profile on every round; only a measured gain (or the hero that Quality asks
// for, or memory with visible art evicted) stays.
static void concluirComparacao(void) {
  const char *m = NULL;
  PtvDecisao dec;
  if (atomic_load(&d.experimento) != 1) return;
  dec = ptv_decidir(&d.perfAntes, &d.perfCand, &d.medAntes, &d.medDepois, d.despSessao, &m);
  if (dec != PTV_DEC_APLICAR) {
    desfazerExperimento();
    d.aplicacao = dec == PTV_DEC_RESTAURAR ? DA_RESTAURADO_AUTO : DA_RUIDO;
    d.motivo = m;
  } else {
    char cfg[256];
    atomic_store(&d.experimento, 0);
    ptv_serializar(&d.perfCand, modoNome(), cfg, sizeof cfg);
    dados_gravar("diagnostico-otimizacao.cfg", cfg);
    dados_apagar("diagnostico-otimizacao.checkpoint");
    d.aplicacao = DA_MANTIDO;
  }
  printf("[diagnostico] reteste: antes %d ms/%d falhas/pior %d ms, depois %d ms/%d falhas/pior %d ms -> %s%s%s\n",
         d.medAntes.artesMs, d.medAntes.falhas, d.medAntes.piorQuadroMs,
         d.medDepois.artesMs, d.medDepois.falhas, d.medDepois.piorQuadroMs,
         aplicacaoNome(d.aplicacao), m ? ": " : "", m ? m : "");
  fflush(stdout);
}

// "Restaurar anterior" (Restore previous), after a profile was kept.
static void restaurarManual(void) {
  if (d.aplicacao != DA_MANTIDO) return;
  restaurarAntes();
  if (d.cfgAntes) dados_gravar("diagnostico-otimizacao.cfg", d.cfgAntes);
  else dados_apagar("diagnostico-otimizacao.cfg");
  d.aplicacao = DA_RESTAURADO_MANUAL;
}

// ---------------------------------------------------------------------------
// PASSES THROUGH THE TEXTURE CACHE (draw thread).

static void montarAmostraArtes(void) {
  int i, t, fonte = ajustes_hero_fonte(), dif = ajustes_hero_arte_diferente();
  d.nArte = 0;
  // The HIGHLIGHT BACKGROUND with the settings in force: it is the most
  // expensive art the app asks for (1920 on the LG) and the one that depends on
  // the hero cap.
  for (t = 0; t < d.nTitulo && d.nArte < DIAG_MAX_ARTES; t++) {
    const char *u = artehero_url_destaque(&d.titulo[t], fonte, dif);
    if (!u || !*u) continue;
    snprintf(d.arte[d.nArte].url, sizeof d.arte[d.nArte].url, "%s", u);
    d.arte[d.nArte++].heroi = 1;
  }
  for (i = 0; i < cat_n() && d.nArte < DIAG_MAX_ARTES; i++) {
    const CatItem *c = cat_item(i);
    int j, repetido = 0;
    if (!c || !c->poster[0]) continue;
    for (j = 0; j < d.nArte; j++) if (!strcmp(d.arte[j].url, c->poster)) repetido = 1;
    if (repetido) continue;
    snprintf(d.arte[d.nArte].url, sizeof d.arte[d.nArte].url, "%s", c->poster);
    d.arte[d.nArte++].heroi = 0;
  }
  // Without a catalog (first opening, empty account): the manifests' assets.
  for (i = 0; i < d.nAssets && d.nArte < DIAG_MAX_ARTES; i++) {
    if (!d.assetUrl[i][0]) continue;
    snprintf(d.arte[d.nArte].url, sizeof d.arte[d.nArte].url, "%s", d.assetUrl[i]);
    d.arte[d.nArte++].heroi = 0;
  }
}

static void esquecerAmostra(void) {
  int i;
  for (i = 0; i < d.nArte; i++) tex_esquecer(d.arte[i].url);
}

static void passeIniciar(int qual) {
  int i;
  d.passe = qual;
  d.passeIni = SDL_GetTicks();
  d.passePior = 0;
  d.passeDesp0 = tex_despejos_quentes_total;
  for (i = 0; i < d.nArte; i++) { d.arte[i].feito = 0; d.arte[i].ok = 0; d.arte[i].ms = 0; }
  atomic_store(&d.fase, 2 + qual);
}

// 1 when the pass finished, with `m` filled in.
static int passePasso(PtvMedida *m) {
  Uint32 agora = SDL_GetTicks(), dt = agora - d.passeIni;
  int i, pend = 0, maior = 0;
  for (i = 0; i < d.nArte; i++) {
    DiagArte *a = &d.arte[i];
    GLuint t;
    if (a->feito) continue;
    t = a->heroi ? tex_obter_hero(a->url) : tex_obter_larg(a->url, DIAG_LARG_CARTAZ);
    if (t) { a->feito = 1; a->ok = 1; a->ms = (int)dt; }
    else if (tex_falhou(a->url)) { a->feito = 1; a->ok = 0; }
    else pend++;
  }
  if (pend && dt < DIAG_PASSE_PRAZO_MS) return 0;
  memset(m, 0, sizeof *m);
  for (i = 0; i < d.nArte; i++) {
    if (d.arte[i].ok) { m->prontas++; if (d.arte[i].ms > maior) maior = d.arte[i].ms; }
    else m->falhas++;
  }
  m->artesMs = pend ? (int)dt : maior;
  m->piorQuadroMs = d.passePior;
  m->despejosQuentes = (int)(tex_despejos_quentes_total - d.passeDesp0);
  return 1;
}

static void passesAvancar(void) {
  PtvMedida m;
  if (!d.passe) {
    montarAmostraArtes();
    if (!d.nArte) {
      d.aplicacao = DA_SEM_AMOSTRA;
      atomic_store(&d.passesProntos, 1);
      return;
    }
    d.despSessao = tex_despejos_quentes_total;
    passeIniciar(1);
    return;
  }
  if (!passePasso(&m)) return;
  if (d.passe == 1) {
    d.medFrio = m;
    esquecerAmostra();
    passeIniciar(2);
  } else if (d.passe == 2) {
    d.medAntes = m;
    if (!aplicarCandidato()) { d.passe = 0; atomic_store(&d.passesProntos, 1); return; }
    esquecerAmostra();
    passeIniciar(3);
  } else {
    d.medDepois = m;
    concluirComparacao();
    d.passe = 0;
    atomic_store(&d.passesProntos, 1);
  }
}

// ---------------------------------------------------------------------------
// SUGGESTION FOR THE HIGHLIGHT ART.

// Which of the measured sources this url is, for title `t`. Matches by the
// exact url that was measured; without a match, by host.
static int fonteDaUrl(int t, const char *u) {
  int f;
  if (!u) return 0;
  for (f = 1; f <= PTV_FONTE_FUNDO_MAX; f++)
    if (d.fonteUrl[t][f][0] && !strcmp(d.fonteUrl[t][f], u)) return f;
  return ptv_fonte_da_url(u);
}

static void calcularSugestao(void) {
  int fonte = ajustes_hero_fonte(), dif = ajustes_hero_arte_diferente();
  int hero, card, t;
  d.sugEstado = DS_NENHUMA;
  if (!d.nTitulo) return;
  hero = fonteDaUrl(0, artehero_url_destaque(&d.titulo[0], fonte, dif));
  card = dif ? PTV_FONTE_CATALOGO
             : fonteDaUrl(0, artehero_url_card_fonte(&d.titulo[0], fonte, dif));
  // With another art, the card and the catalog; what counts as "equal" was
  // already measured per title (PtvFonte.iguais), and the card's source is so by
  // definition.
  if (!ptv_sugerir_destaque(d.fonte, hero, card, fonte, dif, &d.sug)) return;
  // THE SAME PHOTO AS THE CARD DOES NOT COUNT AS ANOTHER ART
  // (artehero_url_destaque): the proposed source may fall back to the slow one
  // for some title. It checks over the whole sample; if it falls back, the
  // proposal becomes turning the other art off.
  if (d.sug.diferente)
    for (t = 0; t < d.nTitulo; t++)
      if (fonteDaUrl(t, artehero_url_destaque(&d.titulo[t], d.sug.fonte, 1)) == d.sug.lenta) {
        d.sug.diferente = 0;
        d.sug.fonte = fonte;
        break;
      }
  d.sugEstado = DS_PROPOSTA;
}

static int sugestaoWorker(void *arg) {
  int rep, t;
  (void)arg;
  memset(&d.sugA, 0, sizeof d.sugA);
  memset(&d.sugB, 0, sizeof d.sugB);
  // A and B INTERLEAVED, two rounds: the TV's network oscillates over time, and
  // measuring all the As and then all the Bs would attribute the oscillation to
  // the source.
  for (rep = 0; rep < 2; rep++)
    for (t = 0; t < d.nTitulo; t++) {
      int k;
      for (k = 0; k < 2; k++) {
        const char *u = k ? d.sugUrlB[t] : d.sugUrlA[t];
        PtvMedida *m = k ? &d.sugB : &d.sugA;
        int rMs, dMs, w, h;
        long b;
        if (!u[0] || atomic_load(&d.cancelado)) continue;
        if (medirUrlArte(u, &rMs, &dMs, &b, &w, &h, NULL, 0, NULL)) m->prontas++;
        else m->falhas++;
        m->artesMs += rMs + dMs;
      }
    }
  atomic_store(&d.sugPronta, 1);
  return 0;
}

static void aplicarSugestao(void) {
  int t;
  if (d.sugEstado != DS_PROPOSTA || d.fioSug) return;
  d.sugFonteAntes = ajustes_hero_fonte();
  d.sugDifAntes = ajustes_hero_arte_diferente();
  for (t = 0; t < d.nTitulo; t++) {
    const char *a = artehero_url_destaque(&d.titulo[t], d.sugFonteAntes, d.sugDifAntes);
    snprintf(d.sugUrlA[t], sizeof d.sugUrlA[t], "%s", a ? a : "");
  }
  for (t = 0; t < d.nTitulo; t++) {
    const char *b = artehero_url_destaque(&d.titulo[t], d.sug.fonte, d.sug.diferente);
    snprintf(d.sugUrlB[t], sizeof d.sugUrlB[t], "%s", b ? b : "");
  }
  ajustes_definir_destaque(d.sug.fonte, d.sug.diferente);
  atomic_store(&d.cancelado, 0);
  atomic_store(&d.sugPronta, 0);
  d.sugEstado = DS_TESTANDO;
  d.fioSug = SDL_CreateThread(sugestaoWorker, "nuvio-diag-arte", NULL);
  if (!d.fioSug) {
    ajustes_definir_destaque(d.sugFonteAntes, d.sugDifAntes);
    d.sugEstado = DS_DESFEITA;
    d.sugMotivo = "Não foi possível iniciar o teste";
  }
}

static void concluirSugestao(void) {
  const char *m = NULL;
  if (d.fioSug) { SDL_WaitThread(d.fioSug, NULL); d.fioSug = NULL; }
  if (ptv_depois_pior(&d.sugA, &d.sugB, &m) || atomic_load(&d.cancelado)) {
    ajustes_definir_destaque(d.sugFonteAntes, d.sugDifAntes);
    d.sugEstado = DS_DESFEITA;
    d.sugMotivo = m ? m : "O teste foi cancelado.";
  } else d.sugEstado = DS_MANTIDA;
  printf("[diagnostico] sugestao de destaque: antes %d ms/%d falhas, depois %d ms/%d falhas -> %s\n",
         d.sugA.artesMs, d.sugA.falhas, d.sugB.artesMs, d.sugB.falhas,
         d.sugEstado == DS_MANTIDA ? "mantida" : "desfeita");
  fflush(stdout);
}

// ---------------------------------------------------------------------------
// REPORT AND DIAGNOSTIC THREAD.

static const char *vazaoNome(VazResultado r) {
  static const char *const NOMES[VR_N] = {
    "ok", "sem_addons", "sem_fontes", "aviso", "recusado", "sem_resposta",
    "navegador", "curto", "cancelado"
  };
  return r >= 0 && r < VR_N ? NOMES[r] : "desconhecido";
}

static void montarRelatorio(void) {
  int texItens = 0, texPend = 0, texQuentes = 0, texSlots = 0;
  int texMb = 0, fios = 0, fiosMax = 0, i;
  long texBytes = 0, texLimite = 0, memTotal = 0;
  char *p = d.relatorio;
  size_t left = sizeof d.relatorio;
  int wrote;
  tex_estatisticas(&texItens, &texPend, &texBytes, &texQuentes, NULL);
  tex_orcamento_info(&texMb, &memTotal, NULL, &texSlots);
  texLimite = tex_orcamento_bytes();
  tex_threads_info(&fios, &fiosMax);
  d.relatorio[0] = 0;
#define ACRESCENTA(...) do { wrote = snprintf(p, left, __VA_ARGS__); \
    if (wrote > 0 && (size_t)wrote < left) { p += wrote; left -= (size_t)wrote; } } while (0)
  ACRESCENTA("diagnostico=v2\nid=%s\nversao=%s\nmodo=%s\naddons=%d\nmanifest_ok=%d\nmanifest_falhas=%d\nmanifest_ms=%d\ncatalog_ok=%d\ncatalog_falhas=%d\ncatalog_ms=%d\nassets=%d\nassets_ok=%d\nassets_falhas=%d\nassets_ms=%d\nassets_bytes=%d\nstreams_ok=%d\nstreams_falhas=%d\nstreams_ms=%d\ntex_itens=%d\ntex_pendentes=%d\ntex_quentes=%d\ntex_bytes=%ld\ntex_limite=%ld\ntex_orcamento_mb=%d\nmem_total_mb=%ld\nthreads_usadas=%d\nthreads_disponiveis=%d\ngargalo=%s\naplicacao=%s\ncobertura=%s\n",
    d.id, NV_VERSAO, modoNome(), d.nAddon, d.manifestOk, d.manifestFalhas, d.manifestMs,
    d.catalogOk, d.catalogFalhas, d.catalogMs, d.nAssets, d.imagensOk,
    d.imagensFalhas, d.assetsMs, d.assetsBytes, d.streamOk, d.streamFalhas,
    d.streamMs, texItens, texPend, texQuentes, texBytes, texLimite, texMb,
    memTotal, fios, fiosMax, gargaloPrincipal(), aplicacaoNome(d.aplicacao),
    d.coberturaParcial ? "parcial" : "completa");
  ACRESCENTA("perfil_antes=%d|%d|%d\nperfil_candidato=%d|%d|%d\ntravado_mb=%d\n",
             d.perfAntes.texMb, d.perfAntes.fiosRede, d.perfAntes.heroiLarg,
             d.perfCand.texMb, d.perfCand.fiosRede, d.perfCand.heroiLarg, d.travadoMb);
  ACRESCENTA("amostra_artes=%d\nartes_frio_ms=%d\nartes_antes_ms=%d\nartes_depois_ms=%d\nartes_falhas_antes=%d\nartes_falhas_depois=%d\npior_quadro_antes_ms=%d\npior_quadro_depois_ms=%d\ndespejos_quentes_depois=%d\nmotivo=%s\n",
             d.nArte, d.medFrio.artesMs, d.medAntes.artesMs, d.medDepois.artesMs,
             d.medAntes.falhas, d.medDepois.falhas, d.medAntes.piorQuadroMs,
             d.medDepois.piorQuadroMs, d.medDepois.despejosQuentes, d.motivo ? d.motivo : "");
  // New keys (23/09): what ptv_decidir used beyond the ones above. An old
  // report doesn't have them; the aggregator reads both forms.
  ACRESCENTA("despejos_quentes_antes=%d\ndespejos_quentes_sessao=%ld\nmargem_ganho=%d%%|%dms\n",
             d.medAntes.despejosQuentes, d.despSessao, PTV_GANHO_PCT, PTV_GANHO_MIN_MS);
  ACRESCENTA("destaque_fonte=%d\ndestaque_diferente=%d\n", ajustes_hero_fonte(),
             ajustes_hero_arte_diferente());
  for (i = 1; i < PTV_N_FONTES; i++) {
    const PtvFonte *f = &d.fonte[i];
    // `iguais` = in how many titles the art was the same as the card; the logo is
    // not a background and is always 0. A source not measured (no key, not an
    // anime, no year for Apple) comes out with ok=0 and falhas=0.
    // download_ms is still the SUM (the aggregator and old reports read it that
    // way); download_medio_ms (only the ones that succeeded) and
    // download_pior_ms (one request) go at the end, so an exceeded deadline
    // doesn't hide in the sum. -1 = no download succeeded.
    ACRESCENTA("arte_fonte=%s|ok=%d|falhas=%d|resolve_ms=%d|download_ms=%d|bytes=%ld|largura=%d|altura=%d|iguais=%d|igual_ao_card=%d|download_medio_ms=%d|download_pior_ms=%d\n",
               ptv_fonte_nome(i), f->ok, f->falhas, f->resolveMs, f->downloadMs,
               f->bytes, f->largura, f->altura, f->iguais, f->iguais > 0,
               f->ok > 0 ? f->downloadOkMs / f->ok : -1, f->downloadPiorMs);
  }
  if (d.sugEstado == DS_PROPOSTA)
    ACRESCENTA("sugestao_destaque=alvo:%s|diferente:%d|lenta:%s|ms_lenta=%d|base:%s|ms_base=%d|motivo:%s\n",
               ptv_fonte_nome(d.sug.alvo > 0 ? d.sug.alvo : d.sug.fonte), d.sug.diferente,
               ptv_fonte_nome(d.sug.lenta), d.sug.msLenta, ptv_fonte_nome(d.sug.base), d.sug.msBase,
               d.sug.motivo == PTV_MOTIVO_IGUAL ? "igual_ao_card" : "lenta");
  else ACRESCENTA("sugestao_destaque=-\n");
  for (i = 0; i < d.nAddon && left > 40; i++) {
    DiagAddon *a = &d.addon[i];
    ACRESCENTA("addon=%s|host=%s|active=%d|result=%s|http=%d|bytes=%d|manifest_ms=%d|catalog_http=%d|catalog_ms=%d|catalog_ok=%d|stream_ms=%d|asset_ms=%d|catalog=%d|stream=%d|subtitle=%d\n",
               a->nome, a->host, a->ativo, a->resultado, a->http,
               a->bytes, a->manifest_ms, a->catalog_http, a->catalog_ms,
               a->catalog_ok, a->stream_ms, a->asset_ms,
               a->catalogo, a->stream, a->legenda);
  }
  // SPEED TEST, when it ran on this screen. NUMBERS ONLY: no url, host, token
  // or title — the addon and the source go by NUMBER (addon N is the N-th
  // addon= line above, when the diagnostic also ran).
  if (atomic_load(&vz.estado) == 2) {
    int nf = atomic_load(&vz.nFonte);
    ACRESCENTA("vazao=v1\nvazao_resultado=%s\nvazao_modo=%s\nvazao_mediana_kbps=%d\nvazao_p20_kbps=%d\nvazao_otimo_kbps=%d\nvazao_maximo_kbps=%d\nvazao_amostras=%d\nvazao_fontes_medidas=%d\nvazao_fontes_tentadas=%d\nvazao_candidatas=%d\n",
               vazaoNome(vz.resultado), vz.modo == FONTEAUTO_PRIMEIRA ? "primeira" : "melhor",
               vz.resumo.medianaKbps, vz.resumo.p20Kbps, vz.resumo.otimoKbps,
               vz.resumo.maximoKbps, vz.nAmostra, nf, vz.tentadas, vz.nCand);
    ACRESCENTA("vazao_falhas=aviso:%d|recusado:%d|sem_resposta:%d|navegador:%d|curto:%d\n",
               vz.falhas[VR_AVISO], vz.falhas[VR_RECUSADO], vz.falhas[VR_SEM_RESPOSTA],
               vz.falhas[VR_NAVEGADOR], vz.falhas[VR_CURTO]);
    for (i = 0; i < nf && left > 40; i++) {
      const VazFonte *f = &vz.fonte[i];
      ACRESCENTA("vazao_fonte=%d|mediana_kbps=%d|p20_kbps=%d|segundos=%d|mb=%lld|http=%d\n",
                 i + 1, f->r.medianaKbps, f->r.p20Kbps, f->n, f->bytes / 1000000LL, f->http);
    }
    for (i = 0; i < vz.nAddon && left > 40; i++) {
      const VazAddon *a = &vz.addon[i];
      if (!a->medido) continue;
      ACRESCENTA("vazao_addon=%d|ms=%d|http=%d|ok=%d|streams=%d|diretas=%d\n",
                 i + 1, a->ms, a->http, a->ok, a->fontes, a->candidatas);
    }
  }
#undef ACRESCENTA
}

static int diagnosticoWorker(void *arg) {
  int i;
  int catalogTestados = 0, streamTestados = 0;
  RedeControle controle;
  (void)arg;
  d.nAddon = addons_n();
  if (d.nAddon > DIAG_MAX_ADDONS) d.nAddon = DIAG_MAX_ADDONS;
  { int urls = 0, t, f;
    for (t = 0; t < d.nTitulo; t++)
      for (f = 1; f < PTV_N_FONTES; f++) if (d.fonteUrl[t][f][0]) urls++;
    atomic_store(&d.total, d.nAddon + urls); }
  atomic_store(&d.fase, 1);
  controle = controleDiagnostico(DIAG_MANIFEST_MAX);
  for (i = 0; i < d.nAddon; i++) {
    DiagAddon *a = &d.addon[i];
    const char *base = addons_base(i);
    char url[ADD_REQUEST_URL_MAX], safe[200], *corpo;
    int status = 0;
    RedeMedida medida;
    memset(a, 0, sizeof *a);
    campoSeguro(a->nome, sizeof a->nome, addons_nome(i));
    rede_url_publica(base, safe, sizeof safe);
    campoSeguro(a->host, sizeof a->host, safe);
    a->ativo = addons_ativo(i);
    if (sessaoExpirada()) { d.coberturaParcial = 1; break; }
    if (!a->ativo) {
      snprintf(a->resultado, sizeof a->resultado, "%s", resultadoNome(DR_DESATIVADO));
      atomic_fetch_add(&d.feitos, 1);
      continue;
    }
    if (!addons_montar_url(i, "/manifest.json", url, sizeof url)) {
      atomic_fetch_add(&d.feitos, 1);
      continue;
    }
    corpo = rede_baixar_medido_controle(url, DIAG_TIMEOUT_S, NULL, &controle, &medida);
    a->manifest_ms = (int)medida.ms;
    d.manifestMs += a->manifest_ms;
    a->http = medida.status;
    status = medida.status;
    if (corpo) a->bytes = (int)medida.bytes;
    { DiagResultado r = classificar(status, corpo);
      if (r == DR_OK) d.manifestOk++;
      else if (r != DR_DESATIVADO) d.manifestFalhas++;
      snprintf(a->resultado, sizeof a->resultado, "%s", resultadoNome(r));
      if (corpo && jsonValido(corpo) && corpo[0] == '{') {
        addons_manifesto_lido(i, corpo);
        a->catalogo = addons_fornece(i, ADD_CATALOGO);
        a->stream = addons_fornece(i, ADD_STREAM);
        a->legenda = addons_fornece(i, ADD_LEGENDA);
        if (r == DR_OK && !a->catalogo && !a->stream && !a->legenda)
          snprintf(a->resultado, sizeof a->resultado, "%s", resultadoNome(DR_INCOMPATIVEL));
      }
    }
    if (medida.cancelado) {
      atomic_store(&d.cancelado, 1);
      free(corpo);
      break;
    }
    if (corpo && jsonValido(corpo) && corpo[0] == '{') {
      if (a->catalogo && catalogTestados < 6 && !sessaoExpirada()) {
        char catalogUrl[800];
        char *catalogo;
        snprintf(catalogUrl, sizeof catalogUrl, "%s/catalog/movie/%s.json", base,
                 amostraTitulo(catalogTestados));
        controle = controleDiagnostico(2L * 1024L * 1024L);
        catalogo = rede_baixar_medido_controle(catalogUrl, DIAG_TIMEOUT_S, NULL, &controle, &medida);
        a->catalog_http = medida.status;
        a->catalog_ms = (int)medida.ms;
        a->catalog_ok = catalogo && !medida.limitado && jsonValido(catalogo);
        d.catalogMs += a->catalog_ms;
        if (a->catalog_ok) d.catalogOk++; else d.catalogFalhas++;
        catalogTestados++;
        if (medida.cancelado) atomic_store(&d.cancelado, 1);
        free(catalogo);
      }
      if (a->stream && streamTestados < 6 && !sessaoExpirada()) {
        char *streams;
        controle = controleDiagnostico(DIAG_STREAM_MAX);
        streams = baixarFontesAddon(i, amostraTitulo(streamTestados), &controle, &medida);
        a->stream_ms = (int)medida.ms;
        d.streamMs += a->stream_ms;
        if (fontesRespondeu(streams, &medida)) d.streamOk++;
        else d.streamFalhas++;
        streamTestados++;
        if (medida.cancelado) atomic_store(&d.cancelado, 1);
        free(streams);
      }
      if (d.nAssets < DIAG_MAX_ASSETS) {
        char asset[800];
        if (extrairUrl(corpo, "logo", asset, sizeof asset)) medirAsset(asset);
        if (extrairUrl(corpo, "poster", asset, sizeof asset)) medirAsset(asset);
        if (extrairUrl(corpo, "background", asset, sizeof asset)) medirAsset(asset);
      }
    }
    free(corpo);
    atomic_fetch_add(&d.feitos, 1);
    if (atomic_load(&d.cancelado)) break;
    if (sessaoExpirada()) { d.coberturaParcial = 1; break; }
  }
  if (!atomic_load(&d.cancelado)) {
    atomic_store(&d.fase, 2);
    medirFontesDeArte();
  }
  // Hands over to the draw thread (passes through the cache and comparison) and
// waits.
  atomic_store(&d.sondasProntas, 1);
  { Uint32 ini = SDL_GetTicks();
    while (!atomic_load(&d.passesProntos) && !atomic_load(&d.cancelado)) {
      if (SDL_GetTicks() - ini > DIAG_PASSES_MAX_MS) {
        // The screen left the stage in the middle: without a verdict, the candidate
// doesn't stay.
        atomic_store(&d.cancelado, 1);
        if (desfazerExperimento()) d.aplicacao = DA_CANCELADO;
        break;
      }
      SDL_Delay(30);
    } }
  if (!atomic_load(&d.cancelado)) {
    atomic_store(&d.fase, 6);
    montarRelatorio();
    dados_gravar("diagnostico-otimizacao.txt", d.relatorio);
    printf("[diagnostico] relatorio inicio id=%s addons=%d assets=%d streams_ok=%d streams_falhas=%d aplicacao=%s\n",
           d.id, d.nAddon, d.nAssets, d.streamOk, d.streamFalhas, aplicacaoNome(d.aplicacao));
    printf("[diagnostico] relatorio fim\n");
    fflush(stdout);
    // The report goes on through an upload of its own, with the correlated
    // execution. The session's general log doesn't enter this path. It only
    // counts as sent with the response's `registro_id` (avisos.c:
    // extrairRegistroId).
    d.enviado = avisos_enviar_diagnostico(d.id, d.relatorio,
                                          d.registroId, sizeof d.registroId);
    d.envioFalhou = !d.enviado;
  }
  if (atomic_load(&d.cancelado)) atomic_store(&d.estado, 3);
  else atomic_store(&d.estado, 2);
  return 0;
}

static int envioWorker(void *arg) {
  (void)arg;
  d.enviado = avisos_enviar_diagnostico(d.id, d.relatorio,
                                        d.registroId, sizeof d.registroId);
  d.envioFalhou = !d.enviado;
  if (d.enviado) d.vazaoPendente = 0;
  atomic_store(&d.enviando, 0);
  return 0;
}

// ---------------------------------------------------------------------------
// SPEED TEST: own thread (vazaoWorker), state in `v`.
//
// 1. add-ons: each active addon's sources endpoint (baixarFontesAddon, same as
//    the diagnostic's), with each one's response time; of the sources that come
//    back, up to 3 per addon remain, in the order of the automatic source;
// 2. sources: the candidates of all addons, again in the automatic-source order
//    (stream_pontos + fonteauto_fila, the Settings mode), and up to 3 of them
//    from DIFFERENT HOSTS — link resolved the way source verification does it,
//    and 8 s of body counted and discarded (rede_medir_vazao);
// 3. the calculation (vazao_resumir): median and p20 of all per-second samples.
//
// DIRECT LINK ONLY: a torrent without url (infoHash only) would require telling
// the debrid to resolve it, and a source marked as not cached would tell the
// service to DOWNLOAD (#130). A notice link (slate, downloading.mp4, error clip)
// would measure the notice server. All three are left out before any request.

// Splits the proxyHeaders ("Name: value" per line) into a vector for rede.h,
// like playlistVazia in streams.c. `copia` holds the lines.
static const char *const *vetorCabecalhos(const char *cab, char *copia, size_t n,
                                          const char **vet, int max) {
  char *l, *ctx = NULL;
  int k = 0;
  if (!cab || !*cab) return NULL;
  snprintf(copia, n, "%s", cab);
  for (l = strtok_r(copia, "\n", &ctx); l && k < max - 1; l = strtok_r(NULL, "\n", &ctx))
    vet[k++] = l;
  vet[k] = NULL;
  return k ? vet : NULL;
}

static int candidataMedivel(const Stream *s) {
  return s->url[0] && !strncmp(s->url, "http", 4) && !s->foraCache &&
         !vazao_url_aviso(s->url);
}

// Up to VAZ_POR_ADDON sources of this addon, in the order the automatic mode
// would try them. Returns how many entered vz.cand.
static int coletarCandidatas(const Stream *lista, int n) {
  long *pts;
  unsigned char *acima, *fora;
  int fila[VAZ_POR_ADDON], nf, q, entrou = 0;
  if (n < 1 || vz.nCand >= VAZ_MAX_CAND) return 0;
  pts = malloc(sizeof *pts * (size_t)n);
  acima = calloc((size_t)n, 1);
  fora = calloc((size_t)n, 1);
  if (!pts || !acima || !fora) { free(pts); free(acima); free(fora); return 0; }
  for (q = 0; q < n; q++) {
    pts[q] = stream_pontos(&lista[q]);
    acima[q] = (unsigned char)!stream_cabe_no_teto(&lista[q]);
    fora[q] = (unsigned char)!candidataMedivel(&lista[q]);
  }
  nf = fonteauto_fila(vz.modo, n, -1, pts, acima, fora, VAZ_POR_ADDON, fila);
  for (q = 0; q < nf && vz.nCand < VAZ_MAX_CAND; q++) {
    VazCand *c = &vz.cand[vz.nCand++];
    snprintf(c->url, sizeof c->url, "%s", lista[fila[q]].url);
    snprintf(c->cab, sizeof c->cab, "%s", lista[fila[q]].cabecalhos);
    c->pontos = pts[fila[q]];
    c->acima = acima[fila[q]];
    entrou++;
  }
  free(pts); free(acima); free(fora);
  return entrou;
}

static void vazaoAddons(void) {
  RedeControle ctl;
  int t, i;
  ctl.max_bytes = DIAG_STREAM_MAX;
  ctl.cancelado = (volatile int *)&vz.cancelado;
  for (t = 0; t < vz.nTitulo && !vz.nCand; t++) {
    for (i = 0; i < vz.nAddon; i++) {
      VazAddon *a = &vz.addon[i];
      RedeMedida m;
      Stream *lista = NULL;
      char *corpo;
      int n = 0;
      if (atomic_load(&vz.cancelado)) return;
      if (!addons_ativo(i) || (addons_sondado(i) && !addons_fornece(i, ADD_STREAM))) {
        if (t == 0) atomic_fetch_add(&vz.feitos, 1);
        continue;
      }
      corpo = baixarFontesAddon(i, vz.titulo[t], &ctl, &m);
      if (m.cancelado) { free(corpo); atomic_store(&vz.cancelado, 1); return; }
      if (fontesRespondeu(corpo, &m)) n = stream_extrair(corpo, addons_nome(i), &lista);
      if (n < 0) n = 0;
      // The time per addon is that of the 1st title: the 2nd only exists when no
      // addon brought a measurable source, and adding the two would measure
      // something else.
      if (t == 0) {
        a->medido = 1;
        a->ms = (int)m.ms;
        a->http = m.status;
        a->ok = fontesRespondeu(corpo, &m);
      }
      if (n > a->fontes) a->fontes = n;
      a->candidatas += coletarCandidatas(lista, n);
      if (t == 0) {
        printf("[vazao] addon %d: %d ms, HTTP %d, %d fontes, %d com link direto\n",
               i + 1, a->ms, a->http, n, a->candidatas);
        fflush(stdout);
        atomic_fetch_add(&vz.feitos, 1);
      }
      free(lista);
      free(corpo);
    }
  }
}

// Failure category of a measurement, for the screen and the report.
static VazResultado falhaDaMedida(const RedeVazao *r, int amostras) {
  if (r->cancelado) return VR_CANCELADO;
  if (r->status >= 400) return VR_RECUSADO;
  if (r->erro == -1) return VR_NAVEGADOR;
  if (!r->status) return VR_SEM_RESPOSTA;
  return amostras > 0 ? VR_OK : VR_CURTO;
}

static int medirUmaFonte(const VazCand *c, char hosts[][96], int nHosts) {
  char fim[4096], fim2[4096], copia[512], host[96];
  const char *vet[8];
  const char *const *cab = vetorCabecalhos(c->cab, copia, sizeof copia, vet, 8);
  const char *alvo = c->url;
  VazFonte *f = &vz.fonte[atomic_load(&vz.nFonte)];
  RedeVazao r;
  int n, k;
  VazResultado cat;
  vz.tentadas++;
  // RESOLVED THE WAY SOURCE VERIFICATION RESOLVES (verificarUma in streams.c):
  // the addon's link redirects to the debrid's CDN, and it is that end that
  // says whether it is a notice and which host it is. A source with
  // proxyHeaders goes direct (the resolution sends no header, and the CDN that
  // checks Referer would refuse).
  if (!cab) {
    if (rede_url_final(c->url, DIAG_TIMEOUT_S, fim, sizeof fim)) alvo = fim;
    else {
#ifdef __EMSCRIPTEN__
      vz.falhas[VR_NAVEGADOR]++;
#else
      vz.falhas[VR_SEM_RESPOSTA]++;
#endif
      printf("[vazao] fonte %d/%d: o link nao resolveu\n", vz.tentadas, VAZ_TENTATIVAS);
      fflush(stdout);
      return 0;
    }
  }
  if (vazao_url_aviso(alvo)) {
    vz.falhas[VR_AVISO]++;
    printf("[vazao] fonte %d/%d: link de aviso, nao medida\n", vz.tentadas, VAZ_TENTATIVAS);
    fflush(stdout);
    return 0;
  }
  vazao_host(alvo, host, sizeof host);
  for (k = 0; k < nHosts; k++)
    if (!strcmp(hosts[k], host)) return -1;   // host already measured: the next one
  memset(f, 0, sizeof *f);
  vz.fonteIniMs = SDL_GetTicks();
  n = rede_medir_vazao(alvo, cab, VAZ_JANELA_S, VAZ_INICIO_BYTE, VAZ_TETO_BYTES,
                       (volatile int *)&vz.cancelado, f->kbps, VAZAO_SEG_MAX, &r,
                       fim2, sizeof fim2);
  // 416: the file is smaller than the offset. From the start, then.
  if (r.status == 416 && !r.cancelado)
    n = rede_medir_vazao(alvo, cab, VAZ_JANELA_S, 0, VAZ_TETO_BYTES,
                         (volatile int *)&vz.cancelado, f->kbps, VAZAO_SEG_MAX, &r,
                         fim2, sizeof fim2);
  if (r.cancelado) { atomic_store(&vz.cancelado, 1); return 0; }
  if (n > 0 && fim2[0] && vazao_url_aviso(fim2)) {
    vz.falhas[VR_AVISO]++;
    printf("[vazao] fonte %d/%d: redirecionou para aviso, descartada\n", vz.tentadas, VAZ_TENTATIVAS);
    fflush(stdout);
    return 0;
  }
  cat = falhaDaMedida(&r, n);
  if (cat != VR_OK) {
    vz.falhas[cat]++;
    printf("[vazao] fonte %d/%d: sem medida (HTTP %d, erro %d)\n", vz.tentadas,
           VAZ_TENTATIVAS, r.status, r.erro);
    fflush(stdout);
    return 0;
  }
  f->n = n;
  f->http = r.status;
  f->bytes = r.bytes;
  f->ms = r.ms;
  vazao_resumir(f->kbps, n, &f->r);
  for (k = 0; k < n && vz.nAmostra < VAZAO_AMOSTRAS_MAX; k++) vz.amostra[vz.nAmostra++] = f->kbps[k];
  snprintf(hosts[nHosts], 96, "%s", host);
  printf("[vazao] fonte %d/%d: %.1f Mbps mediana, p20 %.1f, %lu s, %lld MB\n",
         atomic_load(&vz.nFonte) + 1, VAZAO_FONTES_MAX, f->r.medianaKbps / 1000.0,
         f->r.p20Kbps / 1000.0, (f->ms + 500UL) / 1000UL, f->bytes / 1000000LL);
  fflush(stdout);
  atomic_fetch_add(&vz.nFonte, 1);
  atomic_fetch_add(&vz.feitos, 1);
  return 1;
}

static void vazaoFontes(void) {
  long pts[VAZ_MAX_CAND];
  unsigned char acima[VAZ_MAX_CAND];
  int fila[VAZ_MAX_CAND], nf, q;
  char hosts[VAZAO_FONTES_MAX][96];
  for (q = 0; q < vz.nCand; q++) { pts[q] = vz.cand[q].pontos; acima[q] = vz.cand[q].acima; }
  nf = fonteauto_fila(vz.modo, vz.nCand, -1, pts, acima, NULL, VAZ_MAX_CAND, fila);
  for (q = 0; q < nf; q++) {
    int nFonte = atomic_load(&vz.nFonte);
    if (nFonte >= VAZAO_FONTES_MAX || vz.tentadas >= VAZ_TENTATIVAS) break;
    if (atomic_load(&vz.cancelado)) break;
    // Budget: with one source measured, it doesn't start another that would go past
// 45 s.
    if (nFonte > 0 && SDL_GetTicks() - vz.inicioMs > VAZ_ORCAMENTO_MS) break;
    medirUmaFonte(&vz.cand[fila[q]], hosts, nFonte);
  }
}

static int vazaoWorker(void *arg) {
  int k, maior = 0;
  (void)arg;
  atomic_store(&vz.fase, 1);
  vazaoAddons();
  if (!atomic_load(&vz.cancelado)) {
    atomic_store(&vz.fase, 2);
    vazaoFontes();
  }
  if (atomic_load(&vz.cancelado)) vz.resultado = VR_CANCELADO;
  else if (vazao_resumir(vz.amostra, vz.nAmostra, &vz.resumo)) vz.resultado = VR_OK;
  else {
    int algum = 0;
    for (k = 0; k < vz.nAddon; k++) if (vz.addon[k].medido) algum = 1;
    vz.resultado = !algum ? VR_SEM_ADDONS : !vz.nCand ? VR_SEM_FONTES : VR_SEM_RESPOSTA;
    // The failure that happened MOST gives the reason; a tie keeps the first.
    for (k = VR_AVISO; k < VR_N; k++)
      if (vz.falhas[k] > maior) { maior = vz.falhas[k]; vz.resultado = (VazResultado)k; }
  }
  if (vz.resultado == VR_OK)
    printf("[vazao] resultado: otimo %.1f Mbps, maximo %.1f Mbps (mediana %.1f, p20 %.1f, %d amostras, %d fonte(s))\n",
           vz.resumo.otimoKbps / 1000.0, vz.resumo.maximoKbps / 1000.0,
           vz.resumo.medianaKbps / 1000.0, vz.resumo.p20Kbps / 1000.0, vz.nAmostra,
           atomic_load(&vz.nFonte));
  else
    printf("[vazao] resultado: sem medida (%d)\n", (int)vz.resultado);
  fflush(stdout);
  atomic_store(&vz.estado, atomic_load(&vz.cancelado) ? 3 : 2);
  return 0;
}

// Draw thread: copies what the thread will need (the catalog reloads, the
// setting may change) and fires it.
static void iniciarVazao(void) {
  int i;
  if (atomic_load(&vz.estado) == 1 || atomic_load(&d.estado) == 1 || d.fioSug) return;
  if (vz.fio) { SDL_WaitThread(vz.fio, NULL); vz.fio = NULL; }
  memset(&vz, 0, sizeof vz);
  vz.aberto = 1;
  vz.modo = ajustes_fonte_primeira() ? FONTEAUTO_PRIMEIRA : FONTEAUTO_MELHOR;
  // A catalog MOVIE, which is what /stream/movie/ answers; with none, a
  // classic that every sources addon has.
  for (i = 0; i < cat_n() && vz.nTitulo < VAZ_TITULOS - 1; i++) {
    const CatItem *c = cat_item(i);
    if (!c || strncmp(c->imdb, "tt", 2) || strcmp(c->tipo, "movie")) continue;
    snprintf(vz.titulo[vz.nTitulo++], sizeof vz.titulo[0], "%s", c->imdb);
  }
  snprintf(vz.titulo[vz.nTitulo++], sizeof vz.titulo[0], "%s", "tt0111161");
  vz.nAddon = addons_n();
  if (vz.nAddon > DIAG_MAX_ADDONS) vz.nAddon = DIAG_MAX_ADDONS;
  atomic_store(&vz.total, vz.nAddon + VAZAO_FONTES_MAX);
  vz.inicioMs = SDL_GetTicks();
  atomic_store(&vz.estado, 1);
  vz.fio = SDL_CreateThread(vazaoWorker, "nuvio-diag-vazao", NULL);
  if (!vz.fio) {
    vz.resultado = VR_SEM_RESPOSTA;
    atomic_store(&vz.estado, 3);
  }
}

// The test is over (draw thread). With a diagnostic report already
// assembled, it is reassembled with the throughput and the "Enviar de novo"
// (Send again) shows up: the report that already went out didn't have it.
static void concluirVazao(void) {
  if (vz.fio) { SDL_WaitThread(vz.fio, NULL); vz.fio = NULL; }
  if (atomic_load(&vz.estado) != 2 || atomic_load(&d.estado) != 2 || !d.relatorio[0] ||
      atomic_load(&d.enviando))
    return;
  montarRelatorio();
  dados_gravar("diagnostico-otimizacao.txt", d.relatorio);
  if (d.enviado) d.vazaoPendente = 1;
}

static void juntarFios(int esperarTodos) {
  if (d.fio && (esperarTodos || atomic_load(&d.estado) != 1)) {
    SDL_WaitThread(d.fio, NULL); d.fio = NULL;
  }
  if (d.fioEnvio && (esperarTodos || !atomic_load(&d.enviando))) {
    SDL_WaitThread(d.fioEnvio, NULL); d.fioEnvio = NULL;
  }
}

void diagnostico_iniciar(void) {
  // GOING BACK FROM THE SCREEN IN THE MIDDLE OF A TEST must not zero the state:
  // the thread still writes to `d`. The side bar lets you leave during the
  // test.
  if (atomic_load(&d.estado) == 1 || d.fioSug || atomic_load(&d.enviando) ||
      atomic_load(&vz.estado) == 1) {
    sairTela = 0;
    // The shortcut with a speed test ALREADY running (the side bar lets you
    // leave in the middle): shows what is running, instead of starting
    // another.
    if (velocidadePedida && atomic_load(&vz.estado) == 1) {
      vz.aberto = 1;
      soVelocidade = 1;
    }
    velocidadePedida = 0;
    return;
  }
  juntarFios(1);
  free(d.cfgAntes);
  memset(&d, 0, sizeof d);
  if (vz.fio) { SDL_WaitThread(vz.fio, NULL); vz.fio = NULL; }
  memset(&vz, 0, sizeof vz);
  focoModo = 0;
  focoLinha = 0;
  sairTela = 0;
  d.intro = !apresentacaoVista();
  dados_uuid(d.id, sizeof d.id);
  soVelocidade = 0;
  if (velocidadePedida) {
    velocidadePedida = 0;
    // The presentation is NOT marked as seen: it explains the diagnostic, and
    // whoever only measured the network has not read it yet.
    d.intro = 0;
    soVelocidade = 1;
    iniciarVazao();
  }
}

void diagnostico_abrir_velocidade(void) { velocidadePedida = 1; }

// STARTUP: the approved profile comes back into force, and an interrupted
// experiment (pending checkpoint) is just erased — the candidate was never
// saved as approved, so what holds is the .cfg from before it.
void diagnostico_recuperar_checkpoint(void) {
  char *ck = dados_ler("diagnostico-otimizacao.checkpoint");
  char *cfg;
  if (ck) {
    printf("[diagnostico] experimento interrompido na sessao anterior: candidato descartado\n");
    dados_apagar("diagnostico-otimizacao.checkpoint");
    free(ck);
  }
  cfg = dados_ler("diagnostico-otimizacao.cfg");
  if (cfg) {
    PtvPerfil pf;
    long mem = 0;
    int fixo = 0;
    tex_orcamento_info(NULL, &mem, &fixo, NULL);
    if (ptv_ler(cfg, &pf)) {
      ptv_limitar(ptv_plataforma(), mem, &pf);
      aplicarPerfilTex(&pf, fixo);
      printf("[diagnostico] perfil aprovado aplicado: %d MB, %d fios, heroi %d\n",
             pf.texMb, pf.fiosRede, pf.heroiLarg);
    }
    free(cfg);
  }
}

static void iniciarTeste(void) {
  int intro = d.intro, i, t, f;
  if (atomic_load(&d.estado) == 1 || d.fioSug || atomic_load(&d.enviando)) return;
  // One test at a time: the diagnostic would measure the network busy with the
// throughput.
  if (atomic_load(&vz.estado) == 1) return;
  juntarFios(1);
  free(d.cfgAntes);
  memset(&d, 0, sizeof d);
  d.intro = intro;
  d.inicioMs = SDL_GetTicks();
  dados_uuid(d.id, sizeof d.id);
  d.modo = focoModo ? DIAG_DESEMPENHO : DIAG_QUALIDADE;
  // SAMPLE COPIED HERE, on the draw thread: the first three titles with an IMDb
  // id, and for each one the url of each art source (artehero returns a static
  // buffer, and the home's drawing reuses it every frame).
  for (i = 0; i < cat_n() && d.nTitulo < DIAG_MAX_TITULOS; i++) {
    const CatItem *c = cat_item(i);
    if (!c || strncmp(c->imdb, "tt", 2)) continue;
    d.titulo[d.nTitulo++] = *c;
  }
  for (t = 0; t < d.nTitulo; t++) {
    const char *c = artehero_url_card_fonte(&d.titulo[t], ajustes_hero_fonte(),
                                            ajustes_hero_arte_diferente());
    snprintf(d.cardUrl[t], sizeof d.cardUrl[t], "%s", c ? c : "");
    for (f = 1; f <= PTV_FONTE_FUNDO_MAX; f++) {
      // Index 6 of the report is legacy from fanart.tv. Anime stays at 7
      // in the diagnostic protocol, but moved to 6 in the Settings list.
      const char *u = f == PTV_FONTE_FANART ? NULL :
                      artehero_url_fonte(&d.titulo[t],
                        f == PTV_FONTE_ANIME ? ARTEHERO_ANIME : f);
      snprintf(d.fonteUrl[t][f], sizeof d.fonteUrl[t][f], "%s", u ? u : "");
    }
    if (d.titulo[t].logo[0]) {
      const char *u = artehero_url_logo(d.titulo[t].logo);
      snprintf(d.fonteUrl[t][PTV_FONTE_LOGO], sizeof d.fonteUrl[t][PTV_FONTE_LOGO], "%s", u ? u : "");
    }
  }
  atomic_store(&d.estado, 1);
  d.fio = SDL_CreateThread(diagnosticoWorker, "nuvio-diagnostico", NULL);
  if (!d.fio) {
    snprintf(d.erro, sizeof d.erro, "%s", "Não foi possível iniciar o teste");
    atomic_store(&d.estado, 4);
  }
}

// ---------------------------------------------------------------------------
// BUTTONS OF THE RESULT SCREEN. The TV remote has no letter keys, and the
// colored ones already have owners (red = log panel, green = DOM panel on
// Tizen, blue = Salvos): the action becomes a button navigable by left/right.

enum { B_RETESTAR, B_RESTAURAR, B_SUGESTAO, B_REENVIAR, B_VELOCIDADE, B_OBJETIVO, B_N };
static const char *const BOTAO_ROTULO[B_N] = {
  "Testar de novo", "Restaurar anterior", "Aplicar sugestão", "Enviar de novo",
  "Teste de velocidade", "Trocar objetivo"
};

static int botaoVisivel(int b) {
  switch (b) {
    case B_RESTAURAR: return d.aplicacao == DA_MANTIDO;
    case B_SUGESTAO: return d.sugEstado == DS_PROPOSTA;
    case B_REENVIAR: return (d.envioFalhou || d.vazaoPendente) && d.relatorio[0] &&
                            !atomic_load(&d.enviando);
    default: return 1;
  }
}

static int botoesVisiveis(int *lista) {
  int b, n = 0;
  for (b = 0; b < B_N; b++) if (botaoVisivel(b)) lista[n++] = b;
  return n;
}

static void acionarBotao(int b) {
  switch (b) {
    case B_RETESTAR: iniciarTeste(); break;
    case B_RESTAURAR: restaurarManual(); break;
    case B_SUGESTAO: aplicarSugestao(); break;
    case B_REENVIAR:
      atomic_store(&d.enviando, 1);
      d.fioEnvio = SDL_CreateThread(envioWorker, "nuvio-diag-envio", NULL);
      if (!d.fioEnvio) atomic_store(&d.enviando, 0);
      break;
    case B_VELOCIDADE: iniciarVazao(); break;
    case B_OBJETIVO: atomic_store(&d.estado, 0); focoLinha = 0; break;
  }
  d.botao = 0;
}

static int teclaVoltar(const SDL_Event *e) {
  SDL_Keycode k = e->key.keysym.sym;
  return k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
         e->key.keysym.scancode == NV_SCANCODE_BACK;
}

void diagnostico_evento(const SDL_Event *e) {
  SDL_Keycode k;
  int estado;
  if (!e || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  estado = atomic_load(&d.estado);
  if (d.intro) {
    if (teclaVoltar(e)) {
      sairTela = 1;
    } else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      marcarApresentacaoVista();
      d.intro = 0;
    }
    return;
  }
  // SPEED TEST ON SCREEN: Back cancels what is running, or closes the result and
  // goes back to what was there (goal or diagnostic result).
  if (vz.aberto) {
    int ve = atomic_load(&vz.estado);
    if (teclaVoltar(e)) {
      if (ve == 1) atomic_store(&vz.cancelado, 1);
      else {
        vz.aberto = 0;
        // Opened by the shortcut: there is no goal or result behind it, goes back to
        // Settings (app.c).
        if (soVelocidade) { soVelocidade = 0; sairTela = 1; }
      }
    } else if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && ve != 1) {
      iniciarVazao();
    }
    return;
  }
  if (teclaVoltar(e)) {
    if (estado == 1 || d.sugEstado == DS_TESTANDO) atomic_store(&d.cancelado, 1);
    else sairTela = 1;
    return;
  }
  if (estado == 1 || d.sugEstado == DS_TESTANDO) return;
  if (estado == 2) {
    int lista[B_N], n = botoesVisiveis(lista);
    if (d.botao >= n) d.botao = n - 1;
    if (k == SDLK_LEFT && d.botao > 0) { d.botao--; return; }
    if (k == SDLK_RIGHT && d.botao < n - 1) { d.botao++; return; }
    if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && n > 0) acionarBotao(lista[d.botao]);
    return;
  }
  if (estado == 0) {
    if (k == SDLK_DOWN) { focoLinha = 1; return; }
    if (k == SDLK_UP) { focoLinha = 0; return; }
    if (focoLinha == 1) {
      if (k == SDLK_RETURN || k == SDLK_KP_ENTER) iniciarVazao();
      return;
    }
  }
  if (k == SDLK_LEFT || k == SDLK_RIGHT) { focoModo = !focoModo; return; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER) iniciarTeste();
}

void diagnostico_atualizar(float dt, Uint32 agora) {
  (void)agora;
  juntarFios(0);
  if (vz.fio && atomic_load(&vz.estado) != 1) concluirVazao();
  if (d.passe) {
    int ms = (int)(dt * 1000.0f + 0.5f);
    if (ms > d.passePior) d.passePior = ms;
  }
  if (atomic_load(&d.estado) == 1) {
    if (atomic_load(&d.cancelado)) {
      // Back in the middle: the candidate leaves before anything else.
      if (desfazerExperimento()) d.aplicacao = DA_CANCELADO;
      d.passe = 0;
      atomic_store(&d.passesProntos, 1);
    } else if (atomic_load(&d.sondasProntas) && !atomic_load(&d.passesProntos)) {
      if (!d.sugCalculada) { d.sugCalculada = 1; calcularSugestao(); }
      passesAvancar();
    }
  }
  if (d.sugEstado == DS_TESTANDO && atomic_load(&d.sugPronta)) concluirSugestao();
}

// ---------------------------------------------------------------------------
// DESENHO.

static void miniCartao(GfxRect r, int tipo, const char *rotulo) {
  TxtLinha t;
  gfx_cor(r, 18.0f / r.h, 0.11f, 0.12f, 0.15f, 1.0f);
  if (tipo == 0) {
    gfx_cor((GfxRect){ r.x + 18, r.y + 18, r.w * 0.34f, r.h - 36 }, 8.0f / r.h, 0.34f, 0.46f, 0.70f, 1.0f);
    gfx_cor((GfxRect){ r.x + r.w * 0.42f, r.y + 28, r.w * 0.48f, 10 }, 0.5f, 0.86f, 0.88f, 0.92f, 0.8f);
    gfx_cor((GfxRect){ r.x + r.w * 0.42f, r.y + 54, r.w * 0.34f, 8 }, 0.5f, 0.45f, 0.55f, 0.68f, 0.8f);
  } else if (tipo == 1) {
    int i;
    for (i = 0; i < 5; i++) {
      float bh = 24.0f + (float)((i * 17) % 54);
      gfx_cor((GfxRect){ r.x + 24.0f + i * 34.0f, r.y + r.h - 34.0f - bh, 20.0f, bh },
              0.25f, 0.30f + i * 0.06f, 0.68f, 0.70f + i * 0.04f, 1.0f);
    }
    gfx_cor((GfxRect){ r.x + 20, r.y + r.h - 30, r.w - 40, 2 }, 0.5f, 0.54f, 0.58f, 0.66f, 0.9f);
  } else {
    int i;
    for (i = 0; i < 7; i++)
      gfx_cor((GfxRect){ r.x + 18.0f + i * (r.w - 36.0f) / 7.0f, r.y + 28,
                         (r.w - 54.0f) / 7.0f, r.h - 56 },
              5.0f / r.h, i == 3 ? 0.75f : 0.28f, i == 3 ? 0.58f : 0.34f,
              i == 3 ? 0.38f : 0.42f, 1.0f);
  }
  t = txt_linha_corta(TXT_CAPTION, i18n(rotulo), 206, 210, 220, 255, r.w);
  txt_desenhar(t, r.x, r.y + r.h + 14.0f);
}

/* The screen uses the same vector primitives as the rest of the app. They are
 * equivalent to the web version's SVGs, but do not depend on an external image
 * or font to show up on the TV's first frame. */
static void painel(GfxRect r, float ar, float ag, float ab) {
  gfx_cor(r, 22.0f / r.h, 0.055f, 0.065f, 0.085f, 0.97f);
  gfx_luz_canto(r, 26.0f / r.h, 150.0f, -70.0f, 500.0f, ar, ag, ab, 0.11f);
  gfx_cor((GfxRect){ r.x, r.y, r.w, 2.0f }, 1.0f, ar, ag, ab, 0.48f);
}

static void painelTitulo(GfxRect r, const char *titulo, const char *subtitulo) {
  txt_desenhar(txt_linha_corta(TXT_BODY, i18n(titulo), 238, 242, 248, 255, r.w - 56.0f),
               r.x + 28.0f, r.y + 22.0f);
  if (subtitulo)
    txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n(subtitulo), 154, 164, 178, 255, r.w - 56.0f),
                 r.x + 28.0f, r.y + 58.0f);
}

static float limitePct(float n) {
  if (n < 0.0f) return 0.0f;
  if (n > 100.0f) return 100.0f;
  return n;
}

static void barraProgresso(GfxRect r, float pct, float ar, float ag, float ab,
                           int animado, Uint32 agora) {
  float w = r.w * limitePct(pct) / 100.0f;
  gfx_cor(r, 9.0f / r.h, 0.10f, 0.12f, 0.15f, 1.0f);
  if (w > 1.0f)
    gfx_cor((GfxRect){ r.x, r.y, w, r.h }, 9.0f / r.h, ar, ag, ab, 0.96f);
  // THE RUNNING SHINE stays INSIDE the fill (owner, 26/09/2026: "the moving
  // thing starts outside the bar and ends after, it's misaligned"). It went
  // from 80 px before the bar to 80 px after the end of the filled part, with
  // no clipping, and was shorter and with a different radius than the bar. Now
  // the stretch is cut at both ends of the filled part and has its height and
  // radius: it reads as light passing through the material, not a loose piece
  // on top.
  if (animado && w > 24.0f) {
    float larg = w < 240.0f ? w * 0.35f : 84.0f;
    float x0 = r.x - larg + fmodf((float)agora * 0.24f, w + larg);
    float x1 = x0 + larg;
    if (x0 < r.x) x0 = r.x;
    if (x1 > r.x + w) x1 = r.x + w;
    if (x1 - x0 > 1.0f)
      gfx_cor((GfxRect){ x0, r.y, x1 - x0, r.h }, 9.0f / r.h, 1.0f, 1.0f, 1.0f, 0.16f);
  }
}

// Bars with EACH ONE'S LABEL below it, centered. The single label with spaces
// ("Manifestos   Catalogos...") did not line up with the bars in English.
static void graficoBarras(GfxRect r, const int *valores, const char *const *rotulos,
                          int n, float ar, float ag, float ab) {
  int i, maior = 1;
  float largura;
  if (n < 1) return;
  for (i = 0; i < n; i++) if (valores[i] > maior) maior = valores[i];
  largura = (r.w - (float)(n - 1) * 24.0f) / (float)n;
  gfx_cor((GfxRect){ r.x, r.y + r.h - 2.0f, r.w, 2.0f }, 1.0f, 0.25f, 0.29f, 0.36f, 0.85f);
  for (i = 0; i < n; i++) {
    float h = (r.h - 12.0f) * (float)valores[i] / (float)maior;
    float x = r.x + i * (largura + 24.0f);
    TxtLinha l = txt_linha_corta(TXT_CAPTION, i18n(rotulos[i]), 150, 160, 174, 255, largura);
    if (h < 3.0f && valores[i] > 0) h = 3.0f;
    gfx_cor((GfxRect){ x, r.y + r.h - h, largura, h }, 7.0f / (h > 7.0f ? h : 7.0f), ar, ag, ab,
            valores[i] == maior ? 0.98f : 0.58f);
    txt_desenhar(l, x + (largura - l.w) * 0.5f, r.y + r.h + 10.0f);
  }
}

// LABEL ON THE LEFT, VALUE ALIGNED TO THE RIGHT OF THE PANEL, and each with
// its own maximum width. The value used to start at a fixed x (r.w - 290) and
// grow to the right: "300 MB · 0 pendentes · 0 quentes · 450 slots" crossed
// the edge and overlapped the neighboring panel (C9 capture, 22/09).
static void metrica(GfxRect r, float y, const char *rotulo, const char *valor,
                    int cr, int cg, int cb) {
  float colValor = r.w * 0.52f - 28.0f;
  TxtLinha v = txt_linha_corta(TXT_BODY, valor, cr, cg, cb, 255, colValor);
  txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n(rotulo), 154, 164, 178, 255,
                               r.w - 56.0f - v.w - 24.0f),
               r.x + 28.0f, y + 3.0f);
  txt_desenhar(v, r.x + r.w - 28.0f - v.w, y);
}

static const char *gargaloPrincipal(void) {
  int artes = d.assetsMs + d.fontesMs;
  int maior = artes;
  const char *nome = "Artes, logos e fundos";
  if (d.streamMs > maior) { maior = d.streamMs; nome = "Fontes de vídeo"; }
  if (d.catalogMs > maior) { maior = d.catalogMs; nome = "Catálogos"; }
  if (d.manifestMs > maior) { maior = d.manifestMs; nome = "Manifestos"; }
  return maior > 0 ? nome : "Sem gargalo identificado";
}

static int coberturaPercentual(void) {
  int total = atomic_load(&d.total);
  int feito = atomic_load(&d.feitos);
  if (d.coberturaParcial && total > 0) return (feito * 100) / total;
  return total > 0 ? 100 : 0;
}

// The sheet centers in the area TO THE RIGHT OF THE RAIL when it is opened from
// inside the screen (the fixed rail is drawn on top of it, afterwards). The
// first opening's comes from diagnostico_intro_desenhar, which covers
// everything including the rail: this one centers on the whole screen.
static void desenharApresentacao(int primeiraAbertura) {
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  float rail = primeiraAbertura ? 0.0f : ajustes_rail_largura_fixa();
  GfxRect cartao = { rail + (NV_TELA_W - rail - 1620.0f) * 0.5f, 136.0f, 1620.0f, 808.0f };
  float ar, ag, ab;
  ajustes_acento(&ar, &ag, &ab);
  gfx_cor(tela, 0.0f, 0, 0, 0, 0.78f);
  gfx_cor(cartao, 30.0f / cartao.h, 0.055f, 0.058f, 0.068f, 0.98f);
  gfx_luz_canto(cartao, 30.0f / cartao.h, 160.0f, -80.0f, 620.0f, ar, ag, ab, 0.20f);
  txt_desenhar(txt_linha(TXT_TITULO2, i18n("Antes de começar"), 255, 255, 255, 255),
               cartao.x + 64.0f, cartao.y + 42.0f);
  txt_desenhar(txt_linha(TXT_BODY, i18n("O que será medido"), 178, 182, 190, 255),
               cartao.x + 64.0f, cartao.y + 124.0f);
  miniCartao((GfxRect){ cartao.x + 64.0f, cartao.y + 180.0f, 320.0f, 142.0f }, 0, "Artes, logos e fundos");
  miniCartao((GfxRect){ cartao.x + 412.0f, cartao.y + 180.0f, 320.0f, 142.0f }, 1, "Tempos, bytes e falhas");
  miniCartao((GfxRect){ cartao.x + 760.0f, cartao.y + 180.0f, 320.0f, 142.0f }, 2, "Fontes de vídeo");
  txt_bloco(TXT_BODY, i18n("O app lê manifestos e catálogos, testa artes e fontes de vídeo e compara o caminho de carregamento desta TV."),
            192, 196, 206, cartao.x + 64.0f, cartao.y + 388.0f, cartao.w - 128.0f, 34.0f, 1, 3);
  txt_bloco(TXT_BODY, i18n("Haverá testes de rede e consumo de dados. O relatório técnico será enviado automaticamente ao suporte."),
            214, 190, 170, cartao.x + 64.0f, cartao.y + 500.0f, cartao.w - 128.0f, 34.0f, 1, 3);
  txt_desenhar(txt_linha(TXT_CAPTION, i18n("Não altera assistidos, histórico, progresso ou scrobbling."), 164, 168, 178, 255),
               cartao.x + 64.0f, cartao.y + 650.0f);
  txt_desenhar(txt_linha(TXT_CAPTION,
                         i18n(primeiraAbertura ? "OK continua · Voltar fecha" : "OK começa · Voltar cancela"),
                         172, 176, 184, 255),
               cartao.x + 64.0f, cartao.y + cartao.h - 48.0f);
}

void diagnostico_intro_primeira_vez(void) {
  if (introDecidido) return;
  introDecidido = 1;
  introGlobal = !apresentacaoVista();
}

int diagnostico_intro_aberto(void) { return introGlobal; }

void diagnostico_intro_dispensar(int marcarVista) {
  introDecidido = 1;
  introGlobal = 0;
  if (marcarVista) marcarApresentacaoVista();
}

void diagnostico_intro_evento(const SDL_Event *e) {
  SDL_Keycode k;
  if (!introGlobal || !e || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    marcarApresentacaoVista();
    introGlobal = 0;
  } else if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
             k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
    introGlobal = 0;
  }
}

void diagnostico_intro_atualizar(float dt, Uint32 agora) {
  (void)dt;
  (void)agora;
}

void diagnostico_intro_desenhar(Uint32 agora) {
  (void)agora;
  if (introGlobal) desenharApresentacao(1);
}

// "128 → 300 MB": the before and after of a parameter, with the unit
// translated.
static void antesDepois(char *v, size_t cap, int a, int b, const char *unidade) {
  if (a == b) snprintf(v, cap, "%d %s", b, i18n(unidade));
  else snprintf(v, cap, "%d → %d %s", a, b, i18n(unidade));
}

static void linhasDoPerfil(GfxRect r, float y, float passo, const PtvPerfil *a,
                           const PtvPerfil *b) {
  char v[96];
  antesDepois(v, sizeof v, a->texMb, b->texMb, "MB");
  metrica(r, y, "Memória para imagens", v, 220, 226, 236);
  antesDepois(v, sizeof v, a->fiosRede, b->fiosRede, "fios");
  metrica(r, y + passo, "Fios de rede das artes", v, 220, 226, 236);
  antesDepois(v, sizeof v, a->heroiLarg, b->heroiLarg, "px");
  metrica(r, y + 2.0f * passo, "Largura do fundo em tela cheia", v, 220, 226, 236);
}

// USABLE AREA OF THE SCREEN (26/09, "in the diagnostic there are several").
// All the panels were measured on the whole screen, between tvOS's margins of
// 80; with the FIXED rail the 144 on the left are its, and the left panel, the
// title and the buttons were born underneath. x0/W come from
// ajustes_area_conteudo: collapsed it is the usual 80..1840, fixed it is
// 224..1840 — and the columns are split from W instead of hardcoded numbers.
static float areaX(void) { float x; ajustes_area_conteudo(NV_MARGEM_X, NV_MARGEM_X, &x, NULL); return x; }
static float areaW(void) { float w; ajustes_area_conteudo(NV_MARGEM_X, NV_MARGEM_X, NULL, &w); return w; }
// Two columns with the usual gap of 80: 840 + 80 + 840 on the whole screen.
static float colunaW(void) { return (areaW() - 80.0f) * 0.5f; }

static void desenharBotoes(float y, float ar, float ag, float ab) {
  int lista[B_N], n = botoesVisiveis(lista), i;
  float x = areaX(), soma = 0.0f, folga = 64.0f, vao = 20.0f;
  if (d.botao >= n) d.botao = n > 0 ? n - 1 : 0;
  // WITH SIX BUTTONS (suggestion, restore and resend together, rare) the row went
  // past the right margin: measure first and shrink the spacing to fit.
  for (i = 0; i < n; i++)
    soma += (float)txt_linha(TXT_BODY, i18n(BOTAO_ROTULO[lista[i]]), 232, 236, 244, 255).w;
  if (soma + (float)n * folga + (float)(n - 1) * vao > areaW()) {
    folga = 36.0f;
    vao = 12.0f;
  }
  for (i = 0; i < n; i++) {
    int foco = i == d.botao;
    TxtLinha t = txt_linha(TXT_BODY, i18n(BOTAO_ROTULO[lista[i]]),
                           foco ? 16 : 232, foco ? 18 : 236, foco ? 22 : 244, 255);
    float w = (float)t.w + folga;
    if (foco) gfx_cor((GfxRect){ x, y, w, 60.0f }, 0.5f, ar, ag, ab, 1.0f);
    else gfx_cor((GfxRect){ x, y, w, 60.0f }, 0.5f, 0.13f, 0.15f, 0.19f, 1.0f);
    txt_desenhar(t, x + folga * 0.5f, y + (60.0f - (float)t.h) * 0.5f);
    x += w + vao;
  }
}

static const char *textoAplicacao(int *cor) {
  *cor = 0;
  switch (d.aplicacao) {
    case DA_MANTIDO: *cor = 1; return "Perfil aplicado: o reteste não piorou";
    case DA_RESTAURADO_AUTO: *cor = 2; return "Restaurado sozinho: o reteste piorou";
    case DA_IGUAL: *cor = 1; return "Esta TV já está no perfil escolhido";
    case DA_SEM_AMOSTRA: *cor = 2; return "Sem artes para comparar: nada foi aplicado";
    case DA_SEM_CHECKPOINT: *cor = 2; return "Não foi possível salvar o checkpoint";
    case DA_DESLIGADO: return "Aplicação automática desligada neste build";
    case DA_CANCELADO: *cor = 2; return "Cancelado: configuração anterior restaurada";
    case DA_RESTAURADO_MANUAL: *cor = 1; return "Configuração anterior restaurada";
    case DA_RUIDO: *cor = 1; return "Diferença dentro do ruído: o perfil atual foi mantido";
    default: return "Nada foi aplicado";
  }
}

static const char *nomeFonteAjuste(int f) {
  return f <= 0 ? "Automático" : ptv_fonte_rotulo(f);
}

static void desenharFontes(GfxRect r, float ar, float ag, float ab) {
  int f, maior = 1, lenta = 0, msLenta = -1;
  char v[96];
  int linhas = 0, linha = 0;
  float passo;
  painelTitulo(r, "Artes por fonte", "Tempo médio por arte: consulta e download");
  for (f = 1; f < PTV_N_FONTES; f++) {
    int ms = ptv_fonte_ms(&d.fonte[f]);
    if (ms > maior) maior = ms;
    if (ms > msLenta) { msLenta = ms; lenta = f; }
    if (d.fonte[f].ok || d.fonte[f].falhas) linhas++;
  }
  // The sources don't fit at 36 px in the 180 px above the proposal: only the
  // ones that were measured (without anime or without a year for Apple, the
  // line doesn't even exist), with the step shrinking down to 20 px.
  passo = linhas > 5 ? 180.0f / (float)linhas : 36.0f;
  if (passo < 20.0f) passo = 20.0f;
  for (f = 1; f < PTV_N_FONTES; f++) {
    const PtvFonte *s = &d.fonte[f];
    int ms = ptv_fonte_ms(s);
    float y;
    if (!s->ok && !s->falhas && linhas > 0) continue;
    y = r.y + 90.0f + (float)(linha++) * passo;
    float bx = r.x + 190.0f, bw = r.w * 0.34f;
    int destaque = f == lenta && ms > 0;
    txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n(ptv_fonte_rotulo(f)), destaque ? 244 : 190,
                                 destaque ? 206 : 198, destaque ? 150 : 210, 255, 150.0f),
                 r.x + 28.0f, y + 2.0f);
    gfx_cor((GfxRect){ bx, y + 8.0f, bw, 12.0f }, 0.5f, 0.10f, 0.12f, 0.15f, 1.0f);
    if (ms > 0)
      gfx_cor((GfxRect){ bx, y + 8.0f, bw * (float)ms / (float)maior, 12.0f }, 0.5f,
              destaque ? 0.95f : ar, destaque ? 0.62f : ag, destaque ? 0.36f : ab, 0.95f);
    if (!s->ok && !s->falhas) snprintf(v, sizeof v, "%s", i18n("não medida"));
    else if (ms < 0) snprintf(v, sizeof v, "%s", i18n("falhou"));
    else if (s->iguais > 0 && f <= PTV_FONTE_FUNDO_MAX)
      snprintf(v, sizeof v, i18n("%d ms · igual ao card"), ms);
    else if (s->largura > 0)
      snprintf(v, sizeof v, i18n("%d ms · %d×%d · %d falhas"), ms, s->largura, s->altura, s->falhas);
    else snprintf(v, sizeof v, i18n("%d ms · %d falhas"), ms, s->falhas);
    { TxtLinha t = txt_linha_corta(TXT_CAPTION, v, 210, 216, 226, 255, r.w - (bx - r.x) - bw - 48.0f);
      txt_desenhar(t, r.x + r.w - 28.0f - t.w, y + 2.0f); }
  }
  // THE PROPOSAL WRITTEN BEFORE ANY CHANGE: what is slow, how much, and what the
  // button will swap. The setting only changes on the button's OK.
  { float y = r.y + 276.0f, lw = r.w - 56.0f;
    char a[200], b[200];
    if (d.sugEstado == DS_PROPOSTA || d.sugEstado == DS_TESTANDO) {
      if (d.sug.motivo == PTV_MOTIVO_IGUAL && d.sug.alvo > 0)
        snprintf(a, sizeof a, i18n("Destaque em %s repete a imagem do card; %s é outra arte, %d ms."),
                 i18n(ptv_fonte_rotulo(d.sug.lenta)), i18n(ptv_fonte_rotulo(d.sug.alvo)),
                 ptv_fonte_ms(&d.fonte[d.sug.alvo]));
      else
        snprintf(a, sizeof a, i18n("Destaque em %s: %d ms por arte; %s: %d ms."),
                 i18n(ptv_fonte_rotulo(d.sug.lenta)), d.sug.msLenta,
                 i18n(ptv_fonte_rotulo(d.sug.base)), d.sug.msBase);
      if (!d.sug.diferente)
        snprintf(b, sizeof b, "%s", i18n("Vai mudar: Destaque com outra arte, de Ligado para Desligado."));
      else
        snprintf(b, sizeof b, i18n("Vai mudar: Background do hero, de %s para %s."),
                 i18n(nomeFonteAjuste(ajustes_hero_fonte())), i18n(nomeFonteAjuste(d.sug.fonte)));
      if (d.sugEstado == DS_TESTANDO) snprintf(b, sizeof b, "%s", i18n("Retestando a arte do destaque…"));
      txt_desenhar(txt_linha_corta(TXT_CAPTION, a, 244, 206, 150, 255, lw), r.x + 28.0f, y);
      txt_desenhar(txt_linha_corta(TXT_CAPTION, b, 214, 220, 230, 255, lw), r.x + 28.0f, y + 28.0f);
    } else if (d.sugEstado == DS_MANTIDA) {
      txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n("Sugestão aplicada: o destaque ficou mais rápido no reteste."),
                                   170, 220, 190, 255, lw), r.x + 28.0f, y + 14.0f);
    } else if (d.sugEstado == DS_DESFEITA) {
      snprintf(a, sizeof a, i18n("Sugestão desfeita sozinha: %s"), i18n(d.sugMotivo ? d.sugMotivo : ""));
      txt_desenhar(txt_linha_corta(TXT_CAPTION, a, 240, 170, 150, 255, lw), r.x + 28.0f, y + 14.0f);
    } else {
      txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n("A fonte do destaque não está mais lenta que a do card."),
                                   170, 178, 190, 255, lw), r.x + 28.0f, y + 14.0f);
    }
  }
}

// ---------------------------------------------------------------------------
// SPEED TEST SCREEN. Two panels: on the left what matters to the owner (speed,
// optimal, maximum, tip), on the right where it came from (each addon's time
// and each source's throughput).

static char sepDecimal(void) { return ajustes_idioma_ingles() ? '.' : ','; }

static const char *textoFalhaVazao(VazResultado r, const char **detalhe) {
  *detalhe = NULL;
  switch (r) {
    case VR_SEM_ADDONS: return "Nenhum add-on de fontes ativo para testar.";
    case VR_SEM_FONTES:
      *detalhe = "Torrents sem link e fontes fora de cache no debrid não são baixados.";
      return "Nenhuma fonte com link direto para medir.";
    case VR_AVISO:
      *detalhe = "O link levou a um vídeo de aviso: expirado ou fora de cache.";
      return "As fontes responderam com vídeo de aviso.";
    case VR_RECUSADO: return "O servidor da fonte recusou o download.";
    case VR_NAVEGADOR:
      *detalhe = "O servidor da fonte não libera acesso pelo app da Samsung (CORS). Nenhum número foi estimado.";
      return "Não foi possível medir o stream pelo navegador da TV.";
    case VR_CURTO: return "A fonte respondeu, mas não entregou dados suficientes.";
    case VR_CANCELADO: return "O teste foi cancelado.";
    default: return "A fonte não respondeu a tempo.";
  }
}

// "até 12 GB por filme de 2 h · 4,5 GB por episódio", for `kbps`.
static void linhaTamanho(char *dst, size_t n, const char *formatoTraduzido, int kbps) {
  char filme[16], ep[16];
  char sep = sepDecimal();
  vazao_fmt_gb(filme, sizeof filme, vazao_gb(kbps, VAZAO_FILME_S), sep);
  vazao_fmt_gb(ep, sizeof ep, vazao_gb(kbps, VAZAO_EPISODIO_S), sep);
  snprintf(dst, n, formatoTraduzido, filme, ep);
}

static void desenharVazaoResumo(GfxRect r, float ar, float ag, float ab, Uint32 agora) {
  int ve = atomic_load(&vz.estado);
  char a[200], b[32], c[32];
  float lw = r.w;
  (void)agora;
  if (ve == 1) {
    int feito = atomic_load(&vz.feitos), total = atomic_load(&vz.total);
    int fase = atomic_load(&vz.fase), nf = atomic_load(&vz.nFonte);
    float pct = total > 0 ? 100.0f * (float)feito / (float)total : 0.0f;
    // Within the source being measured, the window's time moves the bar.
    if (fase == 2 && nf < VAZAO_FONTES_MAX && vz.fonteIniMs && total > 0) {
      float dentro = (float)(SDL_GetTicks() - vz.fonteIniMs) / (VAZ_JANELA_S * 1000.0f);
      if (dentro > 1.0f) dentro = 1.0f;
      pct += 100.0f * dentro / (float)total;
    }
    if (pct > 99.0f) pct = 99.0f;
    txt_desenhar(txt_linha(TXT_BODY, i18n("Teste de velocidade"), 238, 242, 248, 255), r.x, r.y);
    txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n(fase <= 1 ? "Perguntando as fontes a cada add-on"
                                                             : "Baixando um trecho de cada fonte"),
                                 160, 170, 182, 255, lw), r.x, r.y + 43.0f);
    snprintf(a, sizeof a, "%d%%", (int)pct);
    txt_desenhar(txt_linha(TXT_TITULO2, a, 246, 249, 255, 255), r.x, r.y + 96.0f);
    { float trackY = r.y + 194.0f, preenchido = r.w * pct / 100.0f;
      float marcador = fmaxf(12.0f, fminf(r.w - 12.0f, preenchido));
      gfx_cor((GfxRect){ r.x, trackY, r.w, 10.0f }, 0.5f, 0.18f, 0.20f, 0.24f, 1.0f);
      if (preenchido > 1.0f)
        gfx_cor((GfxRect){ r.x, trackY, preenchido, 10.0f }, 0.5f, ar, ag, ab, 1.0f);
      gfx_cor((GfxRect){ r.x + marcador - 12.0f, trackY - 7.0f, 24.0f, 24.0f },
              0.5f, ar, ag, ab, 1.0f); }
    snprintf(a, sizeof a, i18n("%d de %d"), feito < vz.nAddon ? feito : vz.nAddon, vz.nAddon);
    txt_desenhar(txt_linha(TXT_HEADLINE, a, 238, 242, 248, 255), r.x, r.y + 246.0f);
    txt_desenhar(txt_linha(TXT_CAPTION, i18n("Add-ons"), 156, 166, 178, 255),
                 r.x, r.y + 289.0f);
    snprintf(a, sizeof a, i18n("%d de %d"), nf, VAZAO_FONTES_MAX);
    txt_desenhar(txt_linha(TXT_HEADLINE, a, 238, 242, 248, 255), r.x + r.w * 0.55f, r.y + 246.0f);
    txt_desenhar(txt_linha(TXT_CAPTION, i18n("Fontes medidas"), 156, 166, 178, 255),
                 r.x + r.w * 0.55f, r.y + 289.0f);
    gfx_cor((GfxRect){ r.x, r.y + 373.0f, r.w, 1.0f }, 1.0f,
            0.25f, 0.27f, 0.30f, 1.0f);
    { const char *etapas[2] = { "Consulta add-ons", "Mede fontes de vídeo" };
      for (int i = 0; i < 2; i++) {
        int ativo = (fase <= 1 ? 0 : 1) == i;
        float x = r.x + (i ? r.w * 0.55f : 0.0f);
        gfx_cor((GfxRect){ x, r.y + 400.0f, 16.0f, 16.0f }, 0.5f,
                ativo ? ar : 0.25f, ativo ? ag : 0.27f, ativo ? ab : 0.30f, 1.0f);
        txt_desenhar(txt_linha_corta(TXT_BODY, i18n(etapas[i]),
                                     ativo ? 238 : 156, ativo ? 242 : 166,
                                     ativo ? 248 : 178, 255, r.w * 0.42f),
                     x + 29.0f, r.y + 391.0f);
      } }
    txt_bloco(TXT_CAPTION, i18n("Baixa por 8 s até 3 fontes de servidores diferentes, começando no meio do arquivo; os dados são descartados."),
              170, 178, 190, r.x, r.y + 550.0f, lw, 30.0f, 1, 3);
    return;
  }
  if (vz.resultado != VR_OK) {
    const char *det, *txt = textoFalhaVazao(vz.resultado, &det);
    txt_desenhar(txt_linha(TXT_BODY, i18n("Teste de velocidade"), 238, 242, 248, 255), r.x, r.y);
    txt_desenhar(txt_linha(TXT_CAPTION, i18n("Sem medida"), 160, 170, 182, 255), r.x, r.y + 43.0f);
    txt_bloco(TXT_HEADLINE, i18n(txt), 244, 196, 150, r.x, r.y + 118.0f, lw, 39.0f, 1, 2);
    if (det) txt_bloco(TXT_CAPTION, i18n(det), 190, 196, 206, r.x, r.y + 215.0f, lw, 30.0f, 1, 3);
    snprintf(a, sizeof a, i18n("%d de %d"), vz.tentadas, VAZ_TENTATIVAS);
    metrica((GfxRect){ r.x - 28.0f, r.y, r.w + 28.0f, 0 }, r.y + 385.0f,
            "Fontes tentadas", a, 214, 220, 230);
    return;
  }
  txt_desenhar(txt_linha(TXT_BODY, i18n("Teste de velocidade"), 238, 242, 248, 255), r.x, r.y);
  txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n("Tamanho de arquivo que toca sem parar nesta TV"),
                               160, 170, 182, 255, lw), r.x, r.y + 43.0f);
  vazao_fmt_mbps(b, sizeof b, vz.resumo.medianaKbps, sepDecimal());
  vazao_fmt_mbps(c, sizeof c, vz.resumo.p20Kbps, sepDecimal());
  snprintf(a, sizeof a, i18n("Velocidade: %s Mbps (pior trecho %s Mbps)"), b, c);
  txt_desenhar(txt_linha_corta(TXT_BODY, a, 238, 242, 248, 255, lw), r.x, r.y + 98.0f);
  gfx_cor((GfxRect){ r.x, r.y + 155.0f, r.w, 1.0f }, 1.0f,
          0.25f, 0.27f, 0.30f, 1.0f);

  linhaTamanho(a, sizeof a, i18n("Ótimo: até %s GB por filme de 2 h · %s GB por episódio"), vz.resumo.otimoKbps);
  txt_desenhar(txt_linha_corta(TXT_BODY, a, 170, 222, 190, 255, lw), r.x, r.y + 189.0f);
  vazao_fmt_mbps(b, sizeof b, vz.resumo.otimoKbps, sepDecimal());
  snprintf(a, sizeof a, i18n("Arquivos de até %s Mbps tocam sem parar, mesmo nos piores trechos."), b);
  txt_desenhar(txt_linha_corta(TXT_CAPTION, a, 170, 178, 190, 255, lw), r.x, r.y + 229.0f);
  gfx_cor((GfxRect){ r.x, r.y + 283.0f, r.w, 1.0f }, 1.0f,
          0.25f, 0.27f, 0.30f, 1.0f);

  linhaTamanho(a, sizeof a, i18n("Máximo: até %s GB por filme de 2 h · %s GB por episódio"), vz.resumo.maximoKbps);
  txt_desenhar(txt_linha_corta(TXT_BODY, a, 244, 214, 150, 255, lw), r.x, r.y + 314.0f);
  vazao_fmt_mbps(b, sizeof b, vz.resumo.maximoKbps, sepDecimal());
  snprintf(a, sizeof a, i18n("Até %s Mbps toca, mas pode pausar quando a rede cai."), b);
  txt_desenhar(txt_linha_corta(TXT_CAPTION, a, 170, 178, 190, 255, lw), r.x, r.y + 354.0f);

  txt_desenhar(txt_linha_corta(TXT_BODY, i18n(vazao_dica(vz.resumo.otimoKbps)),
                               (int)(ar * 255.0f), (int)(ag * 255.0f), (int)(ab * 255.0f), 255, lw),
               r.x, r.y + 426.0f);
  snprintf(a, sizeof a, i18n("%d de %d tentadas · %d segundos"), atomic_load(&vz.nFonte),
           vz.tentadas, vz.nAmostra);
  metrica((GfxRect){ r.x - 28.0f, r.y, r.w + 28.0f, 0 }, r.y + 491.0f,
          "Fontes medidas", a, 214, 220, 230);
  txt_bloco(TXT_CAPTION, i18n("Filme de 2 h e episódio de 45 min; o tamanho do arquivo aparece no nome da fonte."),
            160, 170, 182, r.x, r.y + 572.0f, lw, 30.0f, 1, 2);
}

static void desenharVazaoOrigem(GfxRect r, float ar, float ag, float ab) {
  int i, linha = 0, medidos = 0, nf = atomic_load(&vz.nFonte), maiorMs = 1;
  int ve = atomic_load(&vz.estado);
  char val[96];
  txt_desenhar(txt_linha(TXT_BODY, i18n("Add-ons e fontes"), 238, 242, 248, 255), r.x, r.y);
  txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n("Resposta de cada add-on e vazão de cada fonte"),
                               154, 164, 178, 255, r.w), r.x, r.y + 43.0f);
  txt_desenhar(txt_linha(TXT_CAPTION, i18n("Add-ons"), 184, 194, 208, 255),
               r.x, r.y + 99.0f);
  for (i = 0; i < vz.nAddon; i++) {
    if (vz.addon[i].medido) medidos++;
    if (vz.addon[i].ms > maiorMs) maiorMs = vz.addon[i].ms;
  }
  // During the add-ons phase the numbers are still being written by the
  // thread; they only show after it.
  if (ve == 1 && atomic_load(&vz.fase) < 2) medidos = 0;
  for (i = 0; i < vz.nAddon && linha < 6 && medidos; i++) {
    const VazAddon *a = &vz.addon[i];
    float y = r.y + 142.0f + (float)linha * 38.0f;
    float bx = r.x + r.w * 0.38f, bw = r.w * 0.18f;
    TxtLinha t;
    if (!a->medido) continue;
    linha++;
    txt_desenhar(txt_linha_corta(TXT_CAPTION, addons_nome(i), 190, 198, 210, 255,
                                 r.w * 0.35f), r.x, y + 2.0f);
    gfx_cor((GfxRect){ bx, y + 8.0f, bw, 12.0f }, 0.5f, 0.10f, 0.12f, 0.15f, 1.0f);
    if (a->ok)
      gfx_cor((GfxRect){ bx, y + 8.0f, bw * (float)a->ms / (float)maiorMs, 12.0f }, 0.5f,
              ar, ag, ab, 0.95f);
    if (a->ok) snprintf(val, sizeof val, i18n("%d ms · %d fontes"), a->ms, a->fontes);
    else if (a->http) snprintf(val, sizeof val, i18n("HTTP %d"), a->http);
    else snprintf(val, sizeof val, "%s", i18n("falhou"));
    t = txt_linha_corta(TXT_CAPTION, val, 210, 216, 226, 255,
                        r.w - (bx - r.x) - bw - 12.0f);
    txt_desenhar(t, r.x + r.w - t.w, y + 2.0f);
  }
  if (!linha)
    txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n(ve == 1 ? "Medindo…" : "Nenhum add-on de fontes respondeu."),
                                 170, 178, 190, 255, r.w), r.x, r.y + 145.0f);
  gfx_cor((GfxRect){ r.x, r.y + 412.0f, r.w, 1.0f }, 1.0f,
          0.25f, 0.27f, 0.30f, 1.0f);
  // Throughput of each source: thin lines stay legible even with only one.
  { float y = r.y + 439.0f;
    txt_desenhar(txt_linha(TXT_BODY, i18n("Vazão por fonte"), 238, 242, 248, 255), r.x, y);
    if (nf > 0) {
      int maior = 1;
      float barraX = r.x + 46.0f, barraW = r.w - 185.0f;
      if (barraW < 80.0f) barraW = 80.0f;
      for (i = 0; i < nf; i++)
        if (vz.fonte[i].r.medianaKbps > maior) maior = vz.fonte[i].r.medianaKbps;
      for (i = 0; i < nf; i++) {
        char n[4], b[16];
        float rowY = y + 57.0f + i * 44.0f;
        TxtLinha valor;
        snprintf(n, sizeof n, "%02d", i + 1);
        txt_desenhar(txt_linha(TXT_CAPTION, n, 160, 170, 182, 255), r.x, rowY - 8.0f);
        gfx_cor((GfxRect){ barraX, rowY, barraW, 8.0f }, 0.5f,
                0.17f, 0.19f, 0.23f, 1.0f);
        if (vz.fonte[i].r.medianaKbps > 0)
          gfx_cor((GfxRect){ barraX, rowY,
                             barraW * (float)vz.fonte[i].r.medianaKbps / (float)maior, 8.0f },
                  0.5f, ar, ag, ab, i ? 0.62f : 0.98f);
        vazao_fmt_mbps(b, sizeof b, vz.fonte[i].r.medianaKbps, sepDecimal());
        snprintf(val, sizeof val, "%s Mbps", b);
        valor = txt_linha_corta(TXT_CAPTION, val, 218, 224, 234, 255, 128.0f);
        txt_desenhar(valor, r.x + r.w - valor.w, rowY - 8.0f);
      }
    } else {
      txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n(ve == 1 ? "Medindo…" : "Nenhuma fonte medida."),
                                   170, 178, 190, 255, r.w), r.x, y + 48.0f);
    }
  }
}

static void desenharVazao(float y0, float ar, float ag, float ab, Uint32 agora) {
  float x0 = areaX(), W = areaW(), we = W * 0.53f;
  GfxRect esq = { x0, y0, we, 640.0f };
  GfxRect dir = { x0 + we + 80.0f, y0, W - we - 80.0f, 640.0f };
  // The data sits on the app's background, without the two cards of the old
// screen.
  gfx_cor((GfxRect){ dir.x - 40.0f, y0, 1.0f, 620.0f }, 1.0f,
          0.24f, 0.26f, 0.30f, 1.0f);
  desenharVazaoResumo(esq, ar, ag, ab, agora);
  desenharVazaoOrigem(dir, ar, ag, ab);
  txt_desenhar(txt_linha(TXT_CAPTION, i18n(atomic_load(&vz.estado) == 1 ? "Voltar cancela o teste"
                                                                          : "OK testa de novo · Voltar fecha"),
                         172, 176, 184, 255),
               x0, y0 + 666.0f);
}

void diagnostico_desenhar(Uint32 agora) {
  int estado = atomic_load(&d.estado);
  int feito = atomic_load(&d.feitos), total = atomic_load(&d.total);
  int itens = 0, pend = 0, quentes = 0, fios = 0, fiosMax = 0;
  long bytes = 0, bytesQuentes = 0, memTotal = 0, limite = 0;
  float ar, ag, ab, yConteudo, x0 = areaX(), W = areaW(), cw = colunaW();
  char v[160];
  ajustes_acento(&ar, &ag, &ab);
  tex_estatisticas(&itens, &pend, &bytes, &quentes, &bytesQuentes);
  tex_orcamento_info(NULL, &memTotal, NULL, NULL);
  limite = tex_orcamento_bytes();
  tex_threads_info(&fios, &fiosMax);
  // The main navigation takes the top center of the screen. The diagnostic's
  // header starts below it, including on the results and on the throughput.
  { const float yCabecalho = 162.0f;
    TxtLinha tit = txt_linha_corta(TXT_TITULO2, i18n("Diagnóstico e otimização"),
                                  255, 255, 255, 255, W);
    txt_desenhar(tit, x0, yCabecalho);
    if (estado == 0 && !vz.aberto) {
      TxtLinha sub = txt_linha_corta(TXT_BODY, i18n("Teste os addons, artes e fontes desta TV; o relatório é enviado ao suporte."),
                                     178, 182, 190, 255, W);
      txt_desenhar(sub, x0, yCabecalho + (float)tit.h + 6.0f);
      yConteudo = yCabecalho + (float)tit.h + 6.0f + (float)sub.h + 22.0f;
    } else {
      // Results and a test in progress need the subtitle's space to keep the
      // buttons and the navigation hint inside the safe area.
      yConteudo = yCabecalho + (float)tit.h + 18.0f;
    } }

  if (vz.aberto) {
    desenharVazao(yConteudo, ar, ag, ab, agora);
  } else if (estado == 0) {
    // Start screen: open choice, TV measurements and the test's path.
    // The controls stay in the footer, inside the fixed rail's usable area.
    const float y = yConteudo, esquerdaW = W * 0.48f;
    const float direitaX = x0 + esquerdaW + 68.0f;
    const float direitaW = x0 + W - direitaX;
    const float etapaW = W / 5.0f;
    static const char *const PASSOS[5] = {
      "Consulta add-ons",
      "Mede fontes de arte",
      "Compara o cache atual",
      "Testa novo perfil",
      "Mantém ou restaura",
    };
    PtvPerfil atual, cand;
    int travado, i;
    long mem;
    perfilAtual(&atual, &travado, &mem);
    ptv_candidato(ptv_plataforma(), mem, focoModo ? PTV_DESEMPENHO : PTV_QUALIDADE,
                  travado, &cand);
    txt_desenhar(txt_linha(TXT_BODY, i18n("Objetivo"), 238, 242, 248, 255), x0, y);
    txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n("Esquerda e direita escolhem o objetivo"),
                                 154, 164, 178, 255, esquerdaW), x0, y + 40.0f);
    // The two choices share one line; the underline marks the active one without
    // creating two cards competing with the TV summary.
    gfx_cor((GfxRect){ x0, y + 139.0f, esquerdaW, 2.0f }, 1.0f,
            0.21f, 0.23f, 0.27f, 1.0f);
    for (i = 0; i < 2; i++) {
      int escolhido = focoModo == i;
      float tabX = x0 + (float)i * esquerdaW * 0.5f;
      TxtLinha nome = txt_linha(TXT_BODY, i18n(i ? "Desempenho" : "Qualidade"),
                                escolhido ? 244 : 142, escolhido ? 246 : 150,
                                escolhido ? 250 : 162, 255);
      txt_desenhar(nome, tabX + (esquerdaW * 0.5f - nome.w) * 0.5f, y + 91.0f);
      if (escolhido) gfx_cor((GfxRect){ tabX, y + 137.0f, esquerdaW * 0.5f, 5.0f },
                            1.0f, ar, ag, ab, focoLinha ? 0.62f : 1.0f);
    }
    txt_bloco(TXT_HEADLINE, i18n(focoModo ? "Fontes mais leves, menos antecipação e menor pressão de memória"
                                           : "Nitidez na resolução exibida e preferências atuais preservadas"),
              238, 242, 248, x0, y + 168.0f, esquerdaW - 12.0f, 40.0f, 1, 2);
    txt_bloco(TXT_CAPTION, i18n("Se o reteste da mesma amostra piorar, o perfil anterior volta sozinho e a tela diz o motivo."),
              154, 164, 178, x0, y + 274.0f, esquerdaW - 16.0f, 28.0f, 1, 2);

    txt_desenhar(txt_linha(TXT_BODY, i18n("O que muda nesta TV"), 238, 242, 248, 255),
                 direitaX, y);
    { GfxRect medidas = { direitaX - 28.0f, y, direitaW + 28.0f, 0.0f };
      linhasDoPerfil(medidas, y + 80.0f, 75.0f, &atual, &cand); }
    for (i = 0; i < 3; i++)
      gfx_cor((GfxRect){ direitaX, y + 122.0f + i * 75.0f, direitaW, 1.0f },
              1.0f, 0.18f, 0.20f, 0.23f, 1.0f);
    if (travado)
      txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n("A memória para imagens foi escolhida em Ajustes e não muda."),
                                   244, 218, 152, 255, direitaW), direitaX, y + 313.0f);

    gfx_cor((GfxRect){ x0, y + 365.0f, W, 2.0f }, 1.0f,
            ar, ag, ab, 0.42f);
    txt_desenhar(txt_linha(TXT_BODY, i18n("Como funciona"), 238, 242, 248, 255),
                 x0, y + 384.0f);
    txt_desenhar(txt_linha(TXT_CAPTION, i18n("Cinco etapas, nesta ordem"),
                           154, 164, 178, 255), x0, y + 425.0f);
    gfx_cor((GfxRect){ x0 + etapaW * 0.5f, y + 481.0f, W - etapaW, 2.0f },
            1.0f, 0.28f, 0.30f, 0.33f, 1.0f);
    for (i = 0; i < 5; i++) {
      char n[4];
      float cx = x0 + etapaW * (i + 0.5f);
      snprintf(n, sizeof n, "%d", i + 1);
      gfx_cor((GfxRect){ cx - 22.0f, y + 460.0f, 44.0f, 44.0f }, 0.5f,
              ar, ag, ab, 1.0f);
      { TxtLinha t = txt_linha(TXT_CAPTION, n, 16, 18, 22, 255);
        txt_desenhar(t, cx - t.w * 0.5f, y + 482.0f - t.h * 0.5f); }
      { TxtLinha t = txt_linha_corta(TXT_CAPTION, i18n(PASSOS[i]), 220, 226, 236,
                                     255, etapaW - 20.0f);
        txt_desenhar(t, cx - t.w * 0.5f, y + 514.0f); }
    }
    txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n("Até 3 títulos, 6 fontes e 12 imagens; limite de 8 minutos"),
                                 160, 170, 182, 255, W), x0, y + 576.0f);
    txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n("O relatório compacto é guardado localmente e só fica como enviado após confirmação do servidor."),
                                 160, 170, 182, 255, W), x0, y + 605.0f);
    txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n("Não altera assistidos, histórico, progresso ou scrobbling."),
                                 160, 170, 182, 255, W), x0, y + 634.0f);
    { TxtLinha ok = txt_linha(TXT_BODY, i18n(focoLinha ? "OK inicia o teste de velocidade"
                                                       : "OK inicia o diagnóstico"),
                              ar * 255.0f, ag * 255.0f, ab * 255.0f, 255);
      int foco = focoLinha == 1;
      TxtLinha t = txt_linha(TXT_BODY, i18n("Teste de velocidade"), foco ? 16 : 232,
                             foco ? 18 : 236, foco ? 22 : 244, 255);
      float w = (float)t.w + 64.0f, x = x0 + W - w;
      float yAcoes = y + 677.0f;
      txt_desenhar(ok, x0, yAcoes + 20.0f);
      // Cut BEFORE the button: with the fixed rail the line lost 144 and the hint
      // bumped into it.
      txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n(focoLinha ? "Para cima volta ao objetivo · Voltar sai"
                                                               : "Para baixo: teste de velocidade · Voltar sai"),
                                   172, 176, 184, 255, x - 32.0f - (x0 + ok.w + 32.0f)),
                   x0 + ok.w + 32.0f, yAcoes + 24.0f);
      // The same button as the result screen (desenharBotoes), on the right.
      if (foco) gfx_cor((GfxRect){ x, yAcoes, w, 60.0f }, 0.5f, ar, ag, ab, 1.0f);
      else gfx_cor((GfxRect){ x, yAcoes, w, 60.0f }, 0.5f, 0.13f, 0.15f, 0.19f, 1.0f);
      txt_desenhar(t, x + 32.0f, yAcoes + (60.0f - (float)t.h) * 0.5f); }
  } else if (estado == 1) {
    // The progress takes the usable width: progress, path and TV measurements.
    // The measurements no longer compete for space with a list inside a card.
    float y = yConteudo + 10.0f, etapaW = W / 6.0f, medidaW = W / 4.0f;
    static const char *const ETAPAS[6] = {
      "Sondando manifestos, catálogos e fontes",
      "Medindo cada fonte de arte",
      "Artes com o cache frio",
      "Artes com o perfil atual",
      "Artes com o perfil candidato",
      "Gravando e enviando o relatório",
    };
    static const char *const ETAPAS_CURTAS[6] = {
      "Add-ons", "Artes", "Cache frio", "Perfil atual", "Perfil candidato", "Relatório",
    };
    int fase = atomic_load(&d.fase), i;
    float pct;
    if (fase < 1) fase = 1;
    if (fase > 6) fase = 6;
    // 60% for the network probes (the bulk of the time), the rest per stage.
    pct = fase <= 2 ? (total > 0 ? 60.0f * (float)feito / (float)total : 4.0f)
                    : 60.0f + (float)(fase - 2) * 9.0f;
    txt_desenhar(txt_linha(TXT_BODY, i18n("Diagnóstico em andamento"), 238, 242, 248, 255),
                 x0, y);
    txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n(ETAPAS[fase - 1]), 160, 170, 182,
                                 255, W - 180.0f), x0, y + 43.0f);
    snprintf(v, sizeof v, "%d%%", (int)pct);
    { TxtLinha valor = txt_linha(TXT_TITULO2, v, 246, 249, 255, 255);
      txt_desenhar(valor, x0 + W - valor.w, y - 8.0f); }
    { float enchido = W * pct / 100.0f;
      float marcador = fmaxf(12.0f, fminf(W - 12.0f, enchido));
      gfx_cor((GfxRect){ x0, y + 116.0f, W, 10.0f }, 0.5f,
              0.18f, 0.20f, 0.24f, 1.0f);
      if (enchido > 1.0f)
        gfx_cor((GfxRect){ x0, y + 116.0f, enchido, 10.0f }, 0.5f,
                ar, ag, ab, 1.0f);
      gfx_cor((GfxRect){ x0 + marcador - 12.0f, y + 109.0f, 24.0f, 24.0f },
              0.5f, ar, ag, ab, 1.0f); }

    txt_desenhar(txt_linha(TXT_BODY, i18n("Etapas do diagnóstico"), 238, 242, 248, 255),
                 x0, y + 182.0f);
    gfx_cor((GfxRect){ x0 + etapaW * 0.5f, y + 264.0f, W - etapaW, 2.0f },
            1.0f, 0.25f, 0.27f, 0.30f, 1.0f);
    if (fase > 1)
      gfx_cor((GfxRect){ x0 + etapaW * 0.5f, y + 264.0f,
                         etapaW * (float)(fase - 1), 2.0f },
              1.0f, ar, ag, ab, 0.86f);
    for (i = 0; i < 6; i++) {
      float cx = x0 + etapaW * (i + 0.5f);
      int feita = i + 1 < fase, atual = i + 1 == fase;
      float diam = atual ? 42.0f : 32.0f;
      TxtLinha rotulo;
      gfx_cor((GfxRect){ cx - diam * 0.5f, y + 265.0f - diam * 0.5f, diam, diam },
              0.5f, feita || atual ? ar : 0.22f, feita || atual ? ag : 0.24f,
              feita || atual ? ab : 0.28f, feita ? 0.75f : 1.0f);
      { char n[4]; TxtLinha numero;
        snprintf(n, sizeof n, "%d", i + 1);
        numero = txt_linha(TXT_CAPTION, n, feita || atual ? 16 : 166,
                          feita || atual ? 18 : 174, feita || atual ? 22 : 186, 255);
        txt_desenhar(numero, cx - numero.w * 0.5f, y + 265.0f - numero.h * 0.5f); }
      rotulo = txt_linha_corta(TXT_CAPTION, i18n(ETAPAS_CURTAS[i]),
                              feita || atual ? 230 : 150, feita || atual ? 234 : 160,
                              feita || atual ? 242 : 174, 255, etapaW - 16.0f);
      txt_desenhar(rotulo, cx - rotulo.w * 0.5f, y + 303.0f);
    }
    gfx_cor((GfxRect){ x0, y + 379.0f, W, 1.0f }, 1.0f,
            0.25f, 0.27f, 0.30f, 1.0f);
    { const char *rotulos[4] = {
        "Etapas de rede", "Memória usada por imagens", "Fios em uso",
        "Largura do fundo em tela cheia"
      };
      char valores[4][64];
      snprintf(valores[0], sizeof valores[0], i18n("%d de %d"), feito, total);
      if (limite > 0)
        snprintf(valores[1], sizeof valores[1], "%ld / %ld MB",
                 bytes / (1024L * 1024L), limite / (1024L * 1024L));
      else snprintf(valores[1], sizeof valores[1], "%s", i18n("indisponível"));
      snprintf(valores[2], sizeof valores[2], i18n("%d de %d"), fios, fiosMax);
      snprintf(valores[3], sizeof valores[3], "%d px", tex_teto_heroi());
      for (i = 0; i < 4; i++) {
        float mx = x0 + medidaW * i;
        txt_desenhar(txt_linha_corta(TXT_HEADLINE, valores[i], 238, 242, 248, 255,
                                     medidaW - 24.0f), mx, y + 415.0f);
        txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n(rotulos[i]), 156, 166, 178,
                                     255, medidaW - 24.0f), mx, y + 465.0f);
      } }
    txt_desenhar(txt_linha_corta(TXT_CAPTION,
                                 i18n("Voltar cancela e interrompe as requisições da sessão."),
                                 176, 184, 194, 255, W), x0, y + 618.0f);
  } else if (estado == 2) {
    GfxRect tl = { x0, yConteudo, cw, 340.0f };
    GfxRect tr = { x0 + cw + 80.0f, yConteudo, cw, 340.0f };
    GfxRect bl = { x0, yConteudo + 360.0f, cw, 300.0f };
    GfxRect br = { x0 + cw + 80.0f, yConteudo + 360.0f, cw, 300.0f };
    static const char *const ETAPA_ROT[4] = { "Manifestos", "Catálogos", "Artes", "Fontes" };
    int tempos[4];
    int cobertura = coberturaPercentual(), cor;
    const char *txtAp;
    tempos[0] = d.manifestMs; tempos[1] = d.catalogMs;
    tempos[2] = d.assetsMs + d.fontesMs; tempos[3] = d.streamMs;
    painel(tl, ar, ag, ab);
    painel(tr, ar, ag, ab);
    painel(bl, ar, ag, ab);
    painel(br, ar, ag, ab);
    painelTitulo(tl, "Resultado geral", d.coberturaParcial ? "Cobertura parcial da amostra" : "Amostra concluída");
    snprintf(v, sizeof v, "%d%%", cobertura);
    txt_desenhar(txt_linha(TXT_TITULO2, v, ar * 255.0f, ag * 255.0f, ab * 255.0f, 255), tl.x + 28.0f, tl.y + 92.0f);
    barraProgresso((GfxRect){ tl.x + 28.0f, tl.y + 170.0f, tl.w - 56.0f, 14.0f }, (float)cobertura, ar, ag, ab, 0, agora);
    metrica(tl, tl.y + 206.0f, "Gargalo principal", i18n(gargaloPrincipal()), 244, 224, 172);
    { int ok = d.imagensOk, fal = d.imagensFalhas, k;
      for (k = 1; k < PTV_N_FONTES; k++) { ok += d.fonte[k].ok; fal += d.fonte[k].falhas; }
      snprintf(v, sizeof v, i18n("%d ok · %d falhas"), ok, fal); }
    metrica(tl, tl.y + 250.0f, "Artes", v, 210, 218, 230);
    snprintf(v, sizeof v, "%s", i18n(atomic_load(&d.enviando) ? "enviando…"
                                    : d.envioFalhou ? "guardado; envio falhou"
                                    : d.enviado ? "enviado ao suporte" : "guardado localmente"));
    metrica(tl, tl.y + 294.0f, "Relatório", v, d.envioFalhou ? 240 : 170, d.envioFalhou ? 170 : 220, d.envioFalhou ? 150 : 190);

    desenharFontes(tr, ar, ag, ab);

    painelTitulo(bl, "Tempo por etapa", "Maior tempo agregado da amostra; falha isolada não derruba o addon.");
    graficoBarras((GfxRect){ bl.x + 32.0f, bl.y + 94.0f, bl.w - 64.0f, 80.0f }, tempos, ETAPA_ROT, 4, ar, ag, ab);
    snprintf(v, sizeof v, "%ld / %ld MB", bytes / (1024L * 1024L), limite > 0 ? limite / (1024L * 1024L) : 0L);
    metrica(bl, bl.y + 218.0f, "Memória usada por imagens", v, 220, 226, 236);
    snprintf(v, sizeof v, i18n("%d pendentes · %d quentes"), pend, quentes);
    metrica(bl, bl.y + 254.0f, "Fila de imagens", v, 176, 188, 202);

    txtAp = textoAplicacao(&cor);
    painelTitulo(br, "O que foi aplicado", d.modo == DIAG_DESEMPENHO ? "Desempenho" : "Qualidade");
    txt_desenhar(txt_linha_corta(TXT_BODY, i18n(txtAp), cor == 1 ? 170 : cor == 2 ? 244 : 214,
                                 cor == 1 ? 222 : cor == 2 ? 196 : 220, cor == 1 ? 190 : cor == 2 ? 150 : 230,
                                 255, br.w - 56.0f),
                 br.x + 28.0f, br.y + 92.0f);
    if (d.motivo)
      txt_desenhar(txt_linha_corta(TXT_CAPTION, i18n(d.motivo), 240, 176, 150, 255, br.w - 56.0f),
                   br.x + 28.0f, br.y + 128.0f);
    // The TESTED CANDIDATE shows as before -> after whenever it went live,
    // whether or not it stayed: the verdict above says which of the two holds.
    // Without a candidate (equal, no sample), only what holds now.
    { int testado = d.aplicacao == DA_MANTIDO || d.aplicacao == DA_RESTAURADO_AUTO ||
                    d.aplicacao == DA_RESTAURADO_MANUAL || d.aplicacao == DA_CANCELADO ||
                    d.aplicacao == DA_RUIDO;
      PtvPerfil atual_;
      int tr_;
      long m_;
      perfilAtual(&atual_, &tr_, &m_);
      if (testado) linhasDoPerfil(br, br.y + 158.0f, 32.0f, &d.perfAntes, &d.perfCand);
      else linhasDoPerfil(br, br.y + 158.0f, 32.0f, &atual_, &atual_); }
    if (d.medAntes.artesMs || d.medDepois.artesMs) {
      snprintf(v, sizeof v, "%d → %d ms", d.medAntes.artesMs, d.medDepois.artesMs);
      metrica(br, br.y + 254.0f, "Artes, mesma amostra", v, 214, 220, 230);
    }
    desenharBotoes(yConteudo + 680.0f, ar, ag, ab);
    txt_desenhar(txt_linha(TXT_CAPTION, i18n("Esquerda e direita escolhem · OK confirma · Voltar sai"), 172, 176, 184, 255),
                 x0, yConteudo + 755.0f);
  } else {
    int cor;
    float px = x0 + (W - 1400.0f) * 0.5f;   // 260 on the whole screen
    painel((GfxRect){ px, 260.0f, 1400.0f, 360.0f }, ar, ag, ab);
    txt_desenhar(txt_linha(TXT_TITULO2, i18n(d.erro[0] ? d.erro : "O teste foi cancelado."), 240, 190, 180, 255), px + 60.0f, 340.0f);
    txt_desenhar(txt_linha(TXT_BODY, i18n(d.aplicacao == DA_CANCELADO ? textoAplicacao(&cor)
                                          : "Nenhuma configuração foi alterada."), 182, 190, 202, 255), px + 60.0f, 420.0f);
    txt_desenhar(txt_linha(TXT_CAPTION, i18n("OK tenta de novo · Voltar sai"), 172, 176, 184, 255), px + 60.0f, 540.0f);
  }
  if (d.intro) desenharApresentacao(0);
}

int diagnostico_quer_sair(void) { return sairTela; }

void diagnostico_encerrar(void) {
  atomic_store(&d.cancelado, 1);
  if (d.fio) { SDL_WaitThread(d.fio, NULL); d.fio = NULL; }
  if (d.fioSug) {
    SDL_WaitThread(d.fioSug, NULL); d.fioSug = NULL;
    if (d.sugEstado == DS_TESTANDO) ajustes_definir_destaque(d.sugFonteAntes, d.sugDifAntes);
  }
  if (d.fioEnvio) { SDL_WaitThread(d.fioEnvio, NULL); d.fioEnvio = NULL; }
  atomic_store(&vz.cancelado, 1);
  if (vz.fio) { SDL_WaitThread(vz.fio, NULL); vz.fio = NULL; }
  desfazerExperimento();
}
