#include "mkvass.h"

#include "rede.h"
#include "legenda.h"
#include "assrender.h"
#include "dados.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include <math.h>
#include <limits.h>

// --- parametros --------------------------------------------------------------

// How much AHEAD of the playhead to harvest. 90 s is the high end of the range the spike
// suggested (60-90): it covers a short seek forward without waiting, and still
// keeps the request queue small.
#ifndef MKVASS_JANELA_SEG
#define MKVASS_JANELA_SEG 90.0
#endif
// Blocks that STARTED up to this far behind the playhead still count: a long line
// or an 8 s sign that started before the seek needs to show up.
#define MKVASS_ATRAS_SEG 8.0
// Cap of Ranges per wall-clock second. The network thread competes with the pipeline for the SAME
// connection/server (see the 320 KB note in mkv.c); 8 small
// requests per second is a fraction of what a video segment costs.
#ifndef MKVASS_RANGES_POR_SEG
#define MKVASS_RANGES_POR_SEG 8
#endif
// Two blocks of the SAME Cluster less than this apart go out in a single Range:
// downloading 64 KB of video in the middle costs less than one more round trip on the TV.
#define MKVASS_JUNTAR      (64L * 1024)
// First read of the file: SeekHead, Info and Tracks live in the first KB
// in everything ffmpeg and mkvmerge produce. If SeekHead points outside, the
// element is fetched where it says.
#define MKVASS_CAB         (16L * 1024)
// In the PREFETCH (before the video, with no connection contention) the first read
// is larger: 64 KB usually brings Tracks, Chapters and the small fonts, and the
// same chunk serves video.c's probe (mkvass_cabecalho) without another request
// over the network while the video plays.
#define MKVASS_CAB_PRE     (64L * 1024)
// How much MEDIA the prefetch harvests before releasing the video: the first
// 2.5 min from where the player will start. The rest comes in the background,
// as always.
#ifndef MKVASS_PREBUSCA_SEG
#define MKVASS_PREBUSCA_SEG 150.0
#endif
// Window per block: BlockGroup header + the line. A fansub line is
// 60-200 bytes; 512 is plenty and avoids the second Range to complete it.
#define MKVASS_BLOCO       512L
// Cap of the Cues element. A 3 h movie with a cue per subtitle block and per
// video keyframe comes to a few hundred KB.
#define MKVASS_CUES_MAX    (4L * 1024 * 1024)
#define MKVASS_CUES_1      (256L * 1024)
// Cap of blocks and body. The same cap as legenda.c (LEG_MAX_CUES): the overlay
// does not accept more than this anyway.
#define MKVASS_MAX_PONTOS  8000
#define MKVASS_CORPO_MAX   (16L * 1024 * 1024)
// Consecutive Range failures before giving up (NOGO_REDE). Between one and the next
// the thread BACKS OFF (0.5, 1, 2, 4 s): before it was a fixed 500 ms, and five requests in
// 2.5 s against a CDN that had just refused a connection only repeated the refusal.
// NOGO_REDE is not the end: faixas.c tries again with backoff, without limit, while the
// track is selected (see mkvass_recuo_ms).
#define MKVASS_FALHAS_MAX  5
// Smaller scan window, after deadline overruns: each overrun cuts the
// window in half down to here. 64 KB still covers a Cluster's header and
// dozens of subtitle blocks.
#define MKVASS_VARRE_CH_MIN (64L * 1024)
// Duration when the block does not bring BlockDuration (SimpleBlock). Rare in
// subtitles — ffmpeg and mkvmerge write BlockGroup — but a value is better than
// a zero-second event that never shows up.
#define MKVASS_DUR_PADRAO  3.0
// A line that starts up to this far ahead of the playhead is URGENT: the batch goes to the
// overlay as soon as it arrives, without waiting for the pass (which costs 1-2 s because of the
// Ranges cap). With flicker-free delivery (legenda_atualizar_corpo) this is cheap.
#define MKVASS_URGENTE_SEG 20.0
// Outside the urgent case, one delivery every this much at most: each delivery reparses
// the whole body (legenda.c and libass).
#define MKVASS_ENTREGA_MS  2000L
// Ranges IN PARALLEL. Measured on the C9 with the Debridio source (23/09): ~1.2 s per
// Range, any size — one at a time harvested one line every 1.2 s, and the
// 90 s window took 49 s. Three more connections (the pipeline already uses one or
// two) triple the pace without contending for bandwidth: each request is ~1 KB.
#ifndef MKVASS_PARALELOS
#define MKVASS_PARALELOS   3
#endif
#define MKVASS_PREBUSCA    8
// SCAN (#92, webOS 25): when the index has NO CuePoint for the subtitle track
// (mkvmerge --cues none, a remux that only indexes the video) or has them without
// CueRelativePosition, the block can only be found by reading the Cluster. Instead of
// giving up and handing the track to the TV's renderer (the "flickers and cuts half
// the sentence"), the module SCANS the Clusters: windows of MKVASS_VARRE_CH bytes,
// skipping over the video/audio payload that goes past the window (the next
// request starts at the end of the block, without downloading it). It costs bandwidth — it downloads a good part
// of the file, not 0.07% — so it only kicks in when the index is no use, and
// warns in the log. 512 KB is the compromise between round trips (~1.2 s each on the C9)
// and the MKVASS_RANGES_POR_SEG cap: at most 4 MB/s of extra reading.
#define MKVASS_VARRE_CH    (512L * 1024)
// Cap on one track block read whole during the scan. An ASS line is
// dozens of bytes; a vector drawing, a few KB. More than this is video
// with the track number by coincidence.
#define MKVASS_VARRE_BLOCO (1L * 1024 * 1024)
// WINDOW of the scan, in seconds of media ahead of the playhead. It is what
// limits the traffic: without an index, each second of window costs a second of
// VIDEO in bytes, not a few lines — on a 1.4 GB MKV scanning everything would double
// the playback traffic. The scan NEVER leaves the window: when it ends
// the thread sleeps until the playhead moves, and a seek restarts at the new position.
// (The tests compile with a smaller value to prove the proportion.)
#ifndef MKVASS_VARRE_JANELA_SEG
#define MKVASS_VARRE_JANELA_SEG 120.0
#endif
// Behind the playhead: the Cluster that contains the position always counts; beyond it,
// only what was left behind recently (short seek backwards).
#define MKVASS_VARRE_ATRAS_SEG 30.0
// Minimum VIDEO buffer slack for the scan to request bytes. Below this
// it pauses: video has priority over subtitles on the same connection.
// The player reports it (mkvass_folga); without information (Tizen, which only gives
// a percentage) there is no pause.
#define MKVASS_VARRE_FOLGA_SEG 20.0
// Already-scanned chunks kept in the mode with NO Cues at all (so the jump by
// bitrate does not reread what already came).
#define MKVASS_COB 32

// --- EBML --------------------------------------------------------------------
//
// The same readers as mkv.c, repeated here on purpose: mkv.c is "header
// only" by contract, and including its .c to share three static
// functions would tie the two modules together in the worst way. It is twenty lines.

static int larguraDe(unsigned char b) {
  int i;
  for (i = 0; i < 8; i++) if (b & (0x80 >> i)) return i + 1;
  return 0;
}

static unsigned long lerId(const unsigned char *p, long resta, int *usou) {
  int w, i; unsigned long v = 0;
  if (resta < 1) return 0;
  w = larguraDe(p[0]);
  if (w < 1 || w > 4 || resta < w) return 0;
  for (i = 0; i < w; i++) v = (v << 8) | p[i];
  *usou = w;
  return v;
}

// -1 invalido, -2 tamanho desconhecido.
static long lerTam(const unsigned char *p, long resta, int *usou) {
  int w, i, todosUm = 1; unsigned long v;
  if (resta < 1) return -1;
  w = larguraDe(p[0]);
  if (w < 1 || w > 8 || resta < w) return -1;
  v = p[0] & (0xFF >> w);
  if ((unsigned char)(p[0] & (0xFF >> w)) != (unsigned char)(0xFF >> w)) todosUm = 0;
  for (i = 1; i < w; i++) { if (p[i] != 0xFF) todosUm = 0; v = (v << 8) | p[i]; }
  *usou = w;
  if (todosUm) return -2;
  return (long)v;
}

// DATA vint (the track number in the Block): mask removed, without the
// "unknown" case.
static long lerVint(const unsigned char *p, long resta, int *usou) {
  int w, i; unsigned long v;
  if (resta < 1) return -1;
  w = larguraDe(p[0]);
  if (w < 1 || w > 8 || resta < w) return -1;
  v = p[0] & (0xFF >> w);
  for (i = 1; i < w; i++) v = (v << 8) | p[i];
  *usou = w;
  return (long)v;
}

static unsigned long lerUint(const unsigned char *p, long n) {
  unsigned long v = 0; long i;
  if (n < 1 || n > 8) return 0;
  for (i = 0; i < n; i++) v = (v << 8) | p[i];
  return v;
}

// Iterates over an element's children: on each call returns id, pointer to the
// data and size; 0 when it ended or when something does not close.
typedef struct { const unsigned char *p; long n, o; } Iter;
static int proximo(Iter *it, unsigned long *id, const unsigned char **dados, long *tam) {
  int ui = 0, ut = 0; long t;
  if (it->o >= it->n) return 0;
  *id = lerId(it->p + it->o, it->n - it->o, &ui);
  if (!*id) return 0;
  t = lerTam(it->p + it->o + ui, it->n - it->o - ui, &ut);
  if (t < 0) return 0;
  it->o += ui + ut;
  if (it->o + t > it->n) return 0;
  *dados = it->p + it->o; *tam = t;
  it->o += t;
  return 1;
}

#define ID_EBML        0x1A45DFA3UL
#define ID_SEGMENT     0x18538067UL
#define ID_SEEKHEAD    0x114D9B74UL
#define ID_SEEK        0x4DBBUL
#define ID_SEEKID      0x53ABUL
#define ID_SEEKPOS     0x53ACUL
#define ID_INFO        0x1549A966UL
#define ID_TSSCALE     0x2AD7B1UL
#define ID_TRACKS      0x1654AE6BUL
#define ID_TRACKENTRY  0xAEUL
#define ID_TRACKNUMBER 0xD7UL
#define ID_TRACKTYPE   0x83UL
#define ID_CODECID     0x86UL
#define ID_CODECPRIV   0x63A2UL
#define ID_CUES        0x1C53BB6BUL
#define ID_CUEPOINT    0xBBUL
#define ID_CUETIME     0xB3UL
#define ID_CUETRACKPOS 0xB7UL
#define ID_CUETRACK    0xF7UL
#define ID_CUECLUSTER  0xF1UL
#define ID_CUERELPOS   0xF0UL
#define ID_CLUSTER     0x1F43B675UL
#define ID_TIMESTAMP   0xE7UL
#define ID_BLOCKGROUP  0xA0UL
#define ID_BLOCK       0xA1UL
#define ID_BLOCKDUR    0x9BUL
#define ID_SIMPLEBLOCK 0xA3UL
#define ID_ATTACHMENTS 0x1941A469UL
#define ID_ATTACHEDFILE 0x61A7UL
#define ID_FILENAME     0x466EUL
#define ID_FILEMIMETYPE 0x4660UL
#define ID_FILEDATA     0x465CUL

// --- estado ------------------------------------------------------------------

typedef struct {
  long          cluster;   // ABSOLUTE position of the Cluster element in the file
  long          rel;       // CueRelativePosition: from the Cluster's DATA
  unsigned long tempo;     // CueTime, em unidades de TimestampScale
  unsigned char colhido;   // 0 no; 1 yes; 2 gave up (block does not match)
  long          cursor;    // scan: where to resume inside the chunk (0 = from the start)
  double        cursorTs;  // time of the Cluster at the cursor (-1 = unknown). While
                           // it is past the window, the thread sleeps WITHOUT touching the network.
} Ponto;

typedef struct { double tempo; unsigned char colhido; } PontoPublicado;

// Scan with no Cues at all: chunk already read, in bytes and in media time.
typedef struct { long b0, b1; double t0, t1; } Cob;
// Scan byte window: [ini, ini+n) of the file, in a single buffer.
// `eof`: the server returned less than requested with no known end.
typedef struct { unsigned char *p; long ini, n; int eof; } Janela;

// Header cache of the last visited Clusters: header width
// (id + size) and Timestamp. Blocks come in time order, so the
// Clusters repeat in sequence — a small ring solves it.
#define CL_CACHE 16
typedef struct { long pos; int hdr; unsigned long ts; int temTs; } ClCache;

typedef struct {
  char *nome;
  unsigned char *dados;
  long tam;
} FonteMkv;

static struct {
  pthread_mutex_t trava;
  pthread_cond_t  sinal;
  char     url[4096];       // same limit as Stream.url and video_url_atual
  int      faixa;
  unsigned geracao;
  int      estado;
  double   pos;
  int      vivos;          // live harvest threads (the new one waits for the old one)
  int      parar;
  long     pedidos, bytes;
  int      nPontos, nColhidos;
  PontoPublicado *publicados; // snapshot of the last body delivered to the overlay
  int      nPublicados;
  Cob      cobPublicada[MKVASS_COB];
  int      nCobPublicada, varreInteira;
  int      varredura;      // 0 pelo indice; 1 varrendo Clusters (ver MKVASS_VARRE_CH)
  double   folga;          // video buffer ahead (s); < 0 = unknown
  unsigned fontesLegG;     // subtitle generation in which the MKV's fonts entered (0 = none)
  // WHAT THE URL TAUGHT US, kept between attempts (mkvass_retomar) at the
  // SAME url and track; a new request resets it. `urlFinal`: the address after
  // redirects, resolved ONCE ("" = not resolved or the same).
  // `paralelos`: extra connections the server accepts (drops to 1 on the first
  // brake). `varreCh`: scan window (halves on each
  // deadline overrun). `ultHttp`/`ultCurl`: the last failure, for the log and the notice.
  char     urlFinal[4096];
  int      paralelos;
  long     varreCh;
  int      ultHttp, ultCurl;
  // PREFETCH (see mkvass_prebuscar). `prebusca`: this generation's thread harvests
  // WITHOUT delivering, waiting to be adopted. `prebuscaFase`: 0 nothing, 1 running,
  // 2 finished (the player releases the video). `prebuscaOrdinal`: the track the thread
  // chose in the header (-1 = not yet). `adotar`/`adotarLegG`: the track adoption
  // request from faixas.c and the subtitle generation the thread starts delivering to.
  int      prebusca, prebuscaFase, prebuscaOrdinal, adotar;
  unsigned adotarLegG;
  int      videoAberto;     // the pipeline has the url (mkvass_video_aberto)
  // Start of the file read by the prefetch, for the probe (mkvass_cabecalho).
  unsigned char *cab;
  long     cabN;
  char     cabUrl[4096];
} S = { .trava = PTHREAD_MUTEX_INITIALIZER,
        .sinal = PTHREAD_COND_INITIALIZER,
        .estado = MKVASS_OCIOSO, .folga = -1.0,
        .prebuscaOrdinal = -1 };

// Everything below is THE THREAD'S: only the harvest thread touches it, without a lock.
typedef struct {
  unsigned g;
  char     url[sizeof S.url];
  int      faixa;
  long     segIni;         // where the Segment's data starts
  unsigned long escala;    // TimestampScale (ns por unidade)
  long     posTracks, posCues, posInfo;   // absolutas; -1 = SeekHead nao disse
  long     posAttachments;
  int      seekHeadVisto;
  long     segFim;         // fim do Segment (absoluto); -1 = tamanho desconhecido
  long     primeiroCluster;// position of the first Cluster; -1 = not seen yet
  // SCAN (see MKVASS_VARRE_CH): the `pontos` stop being blocks and become
  // Clusters to scan (rel = -1). `varreEncadeia`: the list came from the
  // VIDEO's index and a Cluster may be missing between two points — the scan
  // goes from one point up to the next one's Cluster; 0 = the list came from the track itself
  // (without CueRelativePosition) and each listed Cluster is enough.
  int      varredura, varreEncadeia;
  // Mode with NO Cues at all (varreInteira): a single chunk, read by a cursor
  // inside the window; a far seek jumps by bitrate (varreDur comes from Info) and
  // resyncs at the next Cluster; `cob` keeps what was already read.
  int      varreInteira, varreSaltou;
  double   varreDur;       // Segment Duration, in seconds (0 = did not come)
  double   varreTs;        // time of the last Cluster seen by the scan (-1 = none)
  Cob      cob[MKVASS_COB];
  int      nCob;
  Janela   jan;            // janela da varredura, viva entre trechos
  Ponto   *pontos;
  int      nPontos, nColhidos;
  char    *corpo;          // ASS/Dialogue or SRT cues from S_TEXT/UTF8
  size_t   corpoTam, corpoCap;
  int      textoSimples;   // S_TEXT/UTF8: build SRT cues for the app's style
  ClCache  cl[CL_CACHE];
  int      clProx;
  char     sidecar[64];
  char     sidecarFontes[80];
  int      falhas;         // Ranges falhados seguidos
  // WHY IT FAILED (#92). `urlOrig`: the requested url (the player's); `url` may
  // be the final address after redirects. `ultSt`/`ultErro`: HTTP
  // and libcurl of the last failed Range. `definitivo`: the HTTP of a refusal that
  // does not go away by retrying (404, 410, 401, 400, 416 at byte 0, 403 with a single
  // connection) — becomes MKVASS_NOGO_HTTP. `freios`: CDN refusals (429, 503,
  // 403) seen. `reresolveu`: the final url was already swapped back to the
  // original once (expired link).
  char     urlOrig[sizeof S.url];
  int      ultSt, ultErro, definitivo, freios, reresolveu, paralelos;
  int      finalVisto;     // the final address was already read from a response
  long     varreCh;
  // Track CuePoint whose block cannot be found by position: without
  // CueRelativePosition (rel = -1 since the index) or with one that does not land in
  // a block of the track (becomes -1 in the harvest). These points are harvested by reading the
  // WHOLE Cluster (colherCluster) — only inside the media window and with
  // buffer slack, like the scan, because each one costs a Cluster.
  int      semRel, relRuins;
  int      trechoSemCluster;   // colherCluster: the index pointed at something else
  double   folgaJan;           // S.folga copiada pelo laco (ver proximoPendente)
  int      sujo;           // body changed since the last delivery to the overlay
  // SUBTITLE GENERATION this thread delivers to (legenda_geracao at the track
  // choice; the new one after the first load). A batch with a generation that is no longer
  // the subtitle's belongs to a track that left: discarded. `herdar`: new attempt
  // at the SAME track (mkvass_retomar) — continues the document on screen without
  // reloading, if it still belongs to this generation.
  unsigned legG;
  int      herdar;
  // `segurar` (mkvass_retomar_segurando): does not deliver until nColhidos exceeds
  // `colhidosIni` (what the partial sidecar brought) or the track closes.
  int      segurar, colhidosIni;
  int      entregas;       // 0 = the next one is the first (fonts + full load)
  long     t0, ultEntrega; // ms monotonicos: pedido, ultima entrega
  int      eventosEntregues, primeiraFala;
  double   posRef;         // playhead when the group was requested (measured)
  int      atrasados, perdidos, palpites, palpitesFalhos;
  long     redeMs, redeMaxMs, redeN;   // latencia dos Ranges (medida)
  struct Job *pre[MKVASS_PREBUSCA];     // prefetch: Ranges already requested from the pool
  struct Job *jobFontes;               // Attachments, lidos em segundo plano
  // 0 nothing; 1 header requested; 2 data requested; 3 done; 4 header DEFERRED;
  // 5 data DEFERRED (a single connection: see buscarFontesAdiadas)
  int      fontesPasso;
  long     fontesCabN, fontesDadosIni;
  int      fontesRepetidas;             // font requests redone after a network failure
  FonteMkv *fontes;
  int      nFontes;
  int      fontesCompletas;
  // PREFETCH: `prebusca` = not yet adopted (does not deliver); `escolher` decides
  // the ordinal by language; `fracIni` is where the player will start; `ordinal` is the
  // chosen track (-1 = none).
  int      prebusca, ordinal;
  MkvassEscolher escolher;
  double   fracIni;
  // The server refused the rest of a cut-off Range (rede_resto_recusado): this
  // attempt stops and becomes MKVASS_NOGO_RESTO, with a long backoff in faixas.c.
  int      restoRecusado;
  int      fontesFalharam; // attached fonts unavailable: libass uses the app's
} Fio;

static int minhaVez(const Fio *f) {
  int ok;
  pthread_mutex_lock(&S.trava);
  ok = (f->g == S.geracao) && !S.parar;
  pthread_mutex_unlock(&S.trava);
  return ok;
}

// The thread's publications must check the generation INSIDE the same lock as
// the track switch. Checking with minhaVez() and writing afterwards leaves a window in
// which the new request may be born and the old thread still overwrite its state.
static int definirEstadoSeAtual(Fio *f, int e) {
  int ok = 0;
  pthread_mutex_lock(&S.trava);
  if (f->g == S.geracao && !S.parar) { S.estado = e; ok = 1; }
  pthread_mutex_unlock(&S.trava);
  return ok;
}

// Video pipeline state, only for the failure log (#92).
static const char *momentoVideo(void) {
  int v;
  pthread_mutex_lock(&S.trava); v = S.videoAberto; pthread_mutex_unlock(&S.trava);
  return v ? "com video aberto" : "antes do video";
}

// --- network, with counting and cap -----------------------------------------

// Prefetch with the video still closed: no per-second cap (see range).
static int foraDoTeto(const Fio *f) {
  int v;
  if (!f->prebusca) return 0;
  pthread_mutex_lock(&S.trava); v = !S.videoAberto; pthread_mutex_unlock(&S.trava);
  return v;
}

static long agoraMs(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (long)ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

// Cap of Ranges per second: HOLDS the thread when the current second
// overflowed. Every request goes through here (range and the pool), so the cap applies
// to everything (header, Cues and blocks).
// Called by whoever IS ABOUT to request (the thread in range, the pool before each request):
// the cap applies to the instant the server receives the request.
static pthread_mutex_t vezTrava = PTHREAD_MUTEX_INITIALIZER;
static void esperarVez(void) {
  // SLIDING window: at most MKVASS_RANGES_POR_SEG starts in any
  // 1 s (+50 ms slack for the request to reach the server). The per-wall-clock-second
  // cut left 8 at the end of one second and 8 at the start of the next —
  // 16 in one second as seen from the server, with the pool's threads.
  static long inicios[MKVASS_RANGES_POR_SEG]; static int prox;
  long agora, espera;
  pthread_mutex_lock(&vezTrava);
  agora = agoraMs();
  espera = inicios[prox] ? inicios[prox] + 1050L - agora : 0;
  if (espera > 0) { usleep((useconds_t)(espera * 1000L)); agora = agoraMs(); }
  inicios[prox] = agora ? agora : 1;
  prox = (prox + 1) % MKVASS_RANGES_POR_SEG;
  pthread_mutex_unlock(&vezTrava);
}

// --- Range pool ----------------------------------------------------------
//
// Fixed threads, alive the whole session: each keeps its own libcurl handle
// (rede.c: one handle per thread), and the TLS connection stays open between requests. A
// new thread per request would pay the handshake again on every line.
typedef struct Job {
  char url[sizeof S.url];
  long ini, n;
  unsigned char *r; long tam, ms;
  int st, erro;               // HTTP and libcurl of the response (see rede_baixar_trecho_st)
  int resto;                  // rede_resto_recusado() of the pool thread, right after the request
  int semTeto;                // prefetch request: outside the per-second cap (see range)
  int estado;                 // 0 na fila, 1 baixando, 2 pronto
  unsigned g;                 // geracao de quem pediu (contabilidade)
  struct Job *prox;
} Job;
static pthread_mutex_t PT = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  PTem = PTHREAD_COND_INITIALIZER, PFeito = PTHREAD_COND_INITIALIZER;
static Job *filaIni, *filaFim;
static int poolFios;

// Deadline of a Range: 15 s as always, plus 1 s per 64 KB. The 256 KB Cues and
// the 512 KB scan window compete for the connection with the video; a
// fixed 15 s deadline for 512 KB on a TV that downloads the video at 9 Mbit/s overran without
// the network being down.
static int prazoDe(long n) {
  long s = 15 + n / (64L * 1024);
  return s > 45 ? 45 : (int)s;
}

static void *poolFio(void *u) {
  (void)u;
  for (;;) {
    Job *j; long t;
    pthread_mutex_lock(&PT);
    while (!filaIni) pthread_cond_wait(&PTem, &PT);
    j = filaIni; filaIni = j->prox; if (!filaIni) filaFim = NULL;
    j->estado = 1;
    pthread_mutex_unlock(&PT);
    if (!j->semTeto) esperarVez();
    t = agoraMs();
    j->tam = 0; j->st = j->erro = 0;
    j->r = (unsigned char *)rede_baixar_trecho_st(j->url, prazoDe(j->n), j->ini, j->ini + j->n - 1,
                                                  &j->tam, &j->st, &j->erro, NULL, 0);
    j->resto = j->r ? 0 : rede_resto_recusado();
    j->ms = agoraMs() - t;
    // Counted HERE, when the server answered, and not when the thread consumes:
    // a prefetch consumed in a burst looked like 10 requests in one second.
    pthread_mutex_lock(&S.trava);
    if (j->g == S.geracao && !S.parar) { S.pedidos++; if (j->r) S.bytes += j->tam; }
    pthread_mutex_unlock(&S.trava);
    pthread_mutex_lock(&PT);
    j->estado = 2;
    pthread_cond_broadcast(&PFeito);
    pthread_mutex_unlock(&PT);
  }
  return NULL;
}

static Job *submeter(Fio *f, long ini, long n) {
  Job *j = calloc(1, sizeof *j);
  if (!j) return NULL;
  snprintf(j->url, sizeof j->url, "%s", f->url);
  j->ini = ini; j->n = n; j->g = f->g; j->semTeto = foraDoTeto(f);
  pthread_mutex_lock(&PT);
  while (poolFios < MKVASS_PARALELOS) {
    pthread_t t;
    if (pthread_create(&t, NULL, poolFio, NULL) != 0) break;
    pthread_detach(t); poolFios++;
  }
  if (!poolFios) { pthread_mutex_unlock(&PT); free(j); return NULL; }
  if (filaFim) filaFim->prox = j; else filaIni = j;
  filaFim = j;
  pthread_cond_signal(&PTem);
  pthread_mutex_unlock(&PT);
  return j;
}

static int jobPronto(Job *j) {
  int e;
  pthread_mutex_lock(&PT); e = j->estado; pthread_mutex_unlock(&PT);
  return e == 2;
}

static void contarRede(Fio *f, long ms) {
  f->redeN++; f->redeMs += ms; if (ms > f->redeMaxMs) f->redeMaxMs = ms;
}

// A refusal that does NOT go away by retrying the same url: a file that vanished (404,
// 410), a link without permission (401), a malformed request (400) and 416 at byte 0 (the
// server serves no Range at all). A 416 further on is just "went past the end".
static int httpDefinitivo(int st, long ini) {
  return st == 400 || st == 401 || st == 404 || st == 410 || (st == 416 && ini == 0);
}
// CDN BRAKE: 429 (too many requests), 503 (busy) and 403 — which debrid CDNs
// also use for "too many connections on this link". The answer is to have ONE
// extra connection, not five requests in a row (see falhou).
static int httpFreio(int st) { return st == 403 || st == 429 || st == 503; }

static void publicarAprendido(Fio *f) {
  pthread_mutex_lock(&S.trava);
  if (f->g == S.geracao && !S.parar) {
    S.ultHttp = f->ultSt; S.ultCurl = f->ultErro;
    S.paralelos = f->paralelos; S.varreCh = f->varreCh;
    if (strcmp(f->url, f->urlOrig)) snprintf(S.urlFinal, sizeof S.urlFinal, "%s", f->url);
    else S.urlFinal[0] = 0;
  }
  pthread_mutex_unlock(&S.trava);
}

// ONE Range failed. Counts the failure and decides WHAT IT TEACHES (#92):
//   - definitive refusal: on the final url, goes back ONCE to the original (the
//     debrid link may have expired and the redirector issues another); on the original, the
//     track gives up with the code (MKVASS_NOGO_HTTP) instead of "network failure";
//   - CDN brake: drops to ONE extra connection (the video's and the other one);
//   - deadline overrun (curl 28): scan window halved, and from
//     the second in a row also a single connection.
// One log line per failure, with HTTP and libcurl: it was what was missing to read
// a "network failure" in the reporter's log. And whether the VIDEO already had
// the url open (#92, v1.4.7): the hypothesis of the CDN that refuses an extra connection
// while the pipeline plays is only confirmed or dropped with this in the log.
//   - rest refused (`resto`): the server closed a Range midway and the request
//     for the rest came back with zero bytes. Insisting 0.5-8 s later only repeats the
//     refusal (measured in the report: 77465 and 11929 bytes, every time): the attempt
//     stops and faixas.c backs off 20-60 s (MKVASS_NOGO_RESTO).
static void falhou(Fio *f, long ini, long n, int st, int erro, int resto) {
  int def;
  f->falhas++;
  f->ultSt = st; f->ultErro = erro;
  printf("[mkvass] Range %ld+%ld falhou: HTTP %d, curl %d (%d seguida(s), %d conexao(oes) extra(s), url %s, %s)\n",
         ini, n, st, erro, f->falhas, f->paralelos, strcmp(f->url, f->urlOrig) ? "final" : "original",
         momentoVideo());
  if (resto && !f->restoRecusado) {
    f->restoRecusado = 1;
    printf("[mkvass] servidor recusou o resto do Range %ld+%ld (0 bytes depois do corte, %s): "
           "esta tentativa para\n", ini, n, momentoVideo());
  }
  def = httpDefinitivo(st, ini) || (st == 403 && f->paralelos <= 1 && f->freios > 0);
  if (def) {
    if (!f->reresolveu && strcmp(f->url, f->urlOrig)) {
      f->reresolveu = 1;
      snprintf(f->url, sizeof f->url, "%s", f->urlOrig);
      f->falhas = 0;
      f->finalVisto = 0;     // the next response brings the new link
      printf("[mkvass] HTTP %d na url final: de volta a url original (o link pode ter vencido)\n", st);
    } else {
      f->definitivo = st;
      f->falhas = MKVASS_FALHAS_MAX;
      printf("[mkvass] HTTP %d: recusa definitiva, nao adianta tentar de novo\n", st);
    }
  } else {
    if (httpFreio(st)) f->freios++;
    // curl 18/56 here is a cut that NOT EVEN the rest brought (rede.c already joins
    // the pieces of a cut-off 206): the CDN dropping an extra connection on the link.
    if ((httpFreio(st) || erro == 18 || erro == 56 || (erro == 28 && f->falhas >= 2)) &&
        f->paralelos > 1) {
      f->paralelos = 1;
      printf("[mkvass] freio do servidor (HTTP %d, curl %d): 1 conexao extra daqui em diante\n", st, erro);
    }
    if (erro == 28 && f->varreCh > MKVASS_VARRE_CH_MIN) {
      f->varreCh /= 2;
      if (f->varreCh < MKVASS_VARRE_CH_MIN) f->varreCh = MKVASS_VARRE_CH_MIN;
      printf("[mkvass] prazo estourado: janela da varredura agora %ld KB\n", f->varreCh / 1024);
    }
  }
  fflush(stdout);
  publicarAprendido(f);
}

// This link's host CUTS Range (rede_corte_host: a 206 that closed midway,
// #92 with Real-Debrid): the cut was patched up by the network layer, but an extra connection
// on the same link is the suspect — from here on ONE extra connection.
static void conferirCorte(Fio *f) {
  long teto;
  if (f->paralelos <= 1) return;
  teto = rede_corte_host(f->url);
  if (teto <= 0 && strcmp(f->url, f->urlOrig)) teto = rede_corte_host(f->urlOrig);
  if (teto <= 0) return;
  f->paralelos = 1;
  printf("[mkvass] o servidor corta Range (pedidos de ate %ld KB): 1 conexao extra daqui em diante\n",
         teto / 1024);
  fflush(stdout);
  publicarAprendido(f);
}

// Backoff between consecutive failures INSIDE the thread: 0.5, 1, 2, 4, 8 s. It wakes up early
// only to stop or switch track — the playhead moving does not shorten the backoff.
static void recuar(Fio *f) {
  long ms = 500L, ate;
  int k;
  for (k = 1; k < f->falhas && ms < 8000L; k++) ms *= 2;
  if (ms > 8000L) ms = 8000L;
  ate = agoraMs() + ms;
  while (minhaVez(f)) {
    long falta = ate - agoraMs();
    struct timespec rt;
    if (falta <= 0) break;
    if (falta > 250) falta = 250;
    pthread_mutex_lock(&S.trava);
    clock_gettime(CLOCK_REALTIME, &rt);
    rt.tv_nsec += falta * 1000000L;
    while (rt.tv_nsec >= 1000000000L) { rt.tv_sec++; rt.tv_nsec -= 1000000000L; }
    if (f->g == S.geracao && !S.parar) pthread_cond_timedwait(&S.sinal, &S.trava, &rt);
    pthread_mutex_unlock(&S.trava);
  }
}

// Waits for the job, does the SAME accounting as range() and returns the body (which
// becomes the caller's). The job is released.
//
// `fontes`: the request for the ATTACHED FONTS. Its failure does NOT count as a harvest
// failure (#92, v1.4.7): in the report's log the 5.6 MB attachment was cut off
// at 11929 bytes four times in a row, and those four failures — added to the
// Cues one — hit MKVASS_FALHAS_MAX and sent the track to the TV. A font that does not
// arrive is just a font: libass draws with the app's. It also does not become a definitive
// refusal or a brake: those are decided by the subtitle's own Ranges.
static unsigned char *colherJobDe(Fio *f, Job *j, long *tam, int fontes) {
  unsigned char *r; int atual, st, erro, resto; long ini, n;
  pthread_mutex_lock(&PT);
  while (j->estado != 2) pthread_cond_wait(&PFeito, &PT);
  pthread_mutex_unlock(&PT);
  r = j->r; *tam = j->tam;
  st = j->st; erro = j->erro; ini = j->ini; n = j->n; resto = j->resto;
  contarRede(f, j->ms);
  free(j);
  pthread_mutex_lock(&S.trava);
  atual = f->g == S.geracao && !S.parar;
  pthread_mutex_unlock(&S.trava);
  if (!atual) { free(r); *tam = 0; return NULL; }
  if (!r && fontes) {
    f->ultSt = st; f->ultErro = erro;
    printf("[mkvass] Range %ld+%ld (fontes anexadas) falhou: HTTP %d, curl %d (%s%s) — nao conta "
           "como falha da legenda\n", ini, n, st, erro, momentoVideo(), resto ? ", resto recusado" : "");
    fflush(stdout);
    return NULL;
  }
  if (!r) { falhou(f, ini, n, st, erro, resto); return NULL; }
  if (!fontes) f->falhas = 0;
  conferirCorte(f);
  return r;
}
static unsigned char *colherJob(Fio *f, Job *j, long *tam) { return colherJobDe(f, j, tam, 0); }

// One Range. Counts requests and bytes and goes through the cap. If the same chunk was already
// requested from the pool (the loop's prefetch), waits for that one instead of requesting again.
static int avancarFontes(Fio *f, int esperar);

static unsigned char *range(Fio *f, long ini, long n, long *tam) {
  char *r; int atual, k, st = 0, erro = 0, pedirFinal = !f->finalVisto; long t;
  char fin[sizeof f->url];
  for (k = 0; k < MKVASS_PREBUSCA; k++)
    if (f->pre[k] && f->pre[k]->ini == ini && f->pre[k]->n == n) {
      Job *j = f->pre[k]; f->pre[k] = NULL;
      return colherJob(f, j, tam);
    }
  // Definitive refusal already seen: does not hit the server again. Rest refused:
  // this attempt is over (faixas.c backs off 20-60 s).
  if (f->definitivo || f->restoRecusado) { *tam = 0; return NULL; }
  // A single connection: the fonts request that is already in the pool finishes before
  // this one goes out — but ONLY that one (#92, v1.4.7): the next step and the requests
  // again stay deferred (avancarFontes with esperar 1). Before, Cues waited for the
  // whole 5.6 MB attachment, and its four failures counted as the subtitle's.
  if (f->paralelos <= 1 && f->jobFontes && !foraDoTeto(f)) avancarFontes(f, 1);
  // PREFETCH outside the per-second cap: the cap exists so as not to compete for the
  // connection with the VIDEO, and it has not started yet. What holds the pace there is
  // MKVASS_PARALELOS (and the CDN brake, which drops it to one connection).
  if (!foraDoTeto(f)) esperarVez();
  *tam = 0;
  t = agoraMs();
  r = rede_baixar_trecho_st(f->url, prazoDe(n), ini, ini + n - 1, tam, &st, &erro,
                            pedirFinal ? fin : NULL, sizeof fin);
  contarRede(f, agoraMs() - t);
  pthread_mutex_lock(&S.trava);
  atual = f->g == S.geracao && !S.parar;
  if (atual) {
    S.pedidos++;
    if (r) S.bytes += *tam;
  }
  pthread_mutex_unlock(&S.trava);
  if (!atual) { free(r); *tam = 0; return NULL; }
  if (!r) { falhou(f, ini, n, st, erro, rede_resto_recusado()); return NULL; }
  f->falhas = 0;
  // FINAL URL ONCE (#92), read from the FIRST response (no extra request):
  // an addon link (AIOStreams, Comet...) is a redirector, and each Range
  // paid the 307 again. In a 24/09 log (webOS, anime via
  // AIOStreams) the redirector overran the deadline (curl 28 with HTTP 307)
  // while TorBox's CDN answered the video. Kept for the following attempts;
  // if the final address refuses (expired link), falhou() goes back to the
  // original once. The sidecar still goes by the REQUESTED url's name.
  if (pedirFinal) {
    f->finalVisto = 1;
    if (fin[0] && strcmp(fin, f->url)) {
      char a[120], b[120];
      snprintf(f->url, sizeof f->url, "%s", fin);
      printf("[mkvass] url final resolvida: %s -> %s\n",
             rede_url_publica(f->urlOrig, a, sizeof a), rede_url_publica(f->url, b, sizeof b));
      fflush(stdout);
      publicarAprendido(f);
    }
  }
  conferirCorte(f);
  return (unsigned char *)r;
}

// The ONE-TIME requests (header, Tracks, Cues): before, a single failed Range there
// became NOGO_REDE immediately, and three of those — one per faixas.c attempt —
// handed the track back to the TV with "network failure" within a few seconds.
// Now each one insists with backoff, like the blocks, until MKVASS_FALHAS_MAX or
// a definitive refusal.
static unsigned char *rangeInsistir(Fio *f, long ini, long n, long *tam) {
  for (;;) {
    unsigned char *p = range(f, ini, n, tam);
    if (p) return p;
    if (f->definitivo || f->restoRecusado || f->falhas >= MKVASS_FALHAS_MAX || !minhaVez(f)) return NULL;
    recuar(f);
    if (!minhaVez(f)) return NULL;
  }
}

// Discards the leftover prefetch (counted as a request: the server received it).
static void soltarPrebusca(Fio *f) {
  int k;
  for (k = 0; k < MKVASS_PREBUSCA; k++)
    if (f->pre[k]) { long t; Job *j = f->pre[k]; f->pre[k] = NULL; free(colherJob(f, j, &t)); }
}

// --- corpo ASS ---------------------------------------------------------------

static int corpoAnexar(Fio *f, const char *s, size_t n) {
  if (f->corpoTam + n + 1 > f->corpoCap) {
    size_t nc = f->corpoCap ? f->corpoCap : 8192;
    char *nv;
    while (nc < f->corpoTam + n + 1) nc *= 2;
    if (nc > MKVASS_CORPO_MAX) return 0;
    nv = realloc(f->corpo, nc);
    if (!nv) return 0;
    f->corpo = nv; f->corpoCap = nc;
  }
  memcpy(f->corpo + f->corpoTam, s, n);
  f->corpoTam += n;
  f->corpo[f->corpoTam] = 0;
  return 1;
}

// The track's CodecPrivate is the whole ASS header ([Script Info], styles and
// the events' Format: line). It all stays up to [Events]; from there on the
// module writes its OWN Format: line, because the Dialogue: lines it
// builds follow the classic order (Layer, Start, End, Style, Name, margins,
// Effect, Text) and not the order the original file declared — the Matroska
// block already comes WITHOUT Start/End and with ReadOrder in front, so the file's
// order is of no use here.
static int montarCabecalho(Fio *f, const unsigned char *priv, long n) {
  const char *ev;
  size_t ate = (size_t)n;
  char *tmp = malloc((size_t)n + 1);
  if (!tmp) return 0;
  memcpy(tmp, priv, (size_t)n); tmp[n] = 0;
  ev = strstr(tmp, "[Events]");
  if (ev) ate = (size_t)(ev - tmp);
  f->corpoTam = 0;
  if (!corpoAnexar(f, tmp, ate)) { free(tmp); return 0; }
  free(tmp);
  if (f->corpoTam && f->corpo[f->corpoTam - 1] != '\n') corpoAnexar(f, "\n", 1);
  { static const char EV[] = "\n[Events]\nFormat: Layer, Start, End, Style, Name, "
                             "MarginL, MarginR, MarginV, Effect, Text\n";
    return corpoAnexar(f, EV, sizeof EV - 1); }
}

static int extensaoFonte(const char *nome, const char *mime) {
  const char *p = nome ? strrchr(nome, '.') : NULL;
  if (mime && (!strncasecmp(mime, "font/", 5) || !strncasecmp(mime, "application/x-font", 18))) return 1;
  if (!p) return 0;
  return !strcasecmp(p, ".ttf") || !strcasecmp(p, ".otf") ||
         !strcasecmp(p, ".ttc") || !strcasecmp(p, ".otc");
}

static void liberarFontes(Fio *f) {
  int i;
  for (i = 0; i < f->nFontes; i++) { free(f->fontes[i].nome); free(f->fontes[i].dados); }
  free(f->fontes); f->fontes = NULL; f->nFontes = 0;
}

static int lerAttachments(Fio *f, const unsigned char *p, long n) {
  Iter it = { p, n, 0 }; unsigned long id; const unsigned char *d; long t;
  while (proximo(&it, &id, &d, &t)) {
    Iter j; unsigned long fid; const unsigned char *fd; long ft;
    const unsigned char *dados = NULL; long dadosN = 0;
    char nome[256] = {0}, mime[128] = {0};
    if (id != ID_ATTACHEDFILE) continue;
    j.p = d; j.n = t; j.o = 0;
    while (proximo(&j, &fid, &fd, &ft)) {
      if (fid == ID_FILENAME) {
        size_t z = (size_t)ft < sizeof nome - 1 ? (size_t)ft : sizeof nome - 1;
        memcpy(nome, fd, z); nome[z] = 0;
      } else if (fid == ID_FILEMIMETYPE) {
        size_t z = (size_t)ft < sizeof mime - 1 ? (size_t)ft : sizeof mime - 1;
        memcpy(mime, fd, z); mime[z] = 0;
      } else if (fid == ID_FILEDATA) { dados = fd; dadosN = ft; }
    }
    if (!dados || dadosN <= 0 || !extensaoFonte(nome, mime)) continue;
    if (f->nFontes >= 32) continue;
    {
      FonteMkv *nv = realloc(f->fontes, (size_t)(f->nFontes + 1) * sizeof *nv);
      if (!nv) return 0;
      f->fontes = nv;
      f->fontes[f->nFontes].nome = strdup(nome[0] ? nome : "attachment.ttf");
      f->fontes[f->nFontes].dados = malloc((size_t)dadosN);
      if (!f->fontes[f->nFontes].nome || !f->fontes[f->nFontes].dados) {
        free(f->fontes[f->nFontes].nome); free(f->fontes[f->nFontes].dados); return 0;
      }
      memcpy(f->fontes[f->nFontes].dados, dados, (size_t)dadosN);
      f->fontes[f->nFontes].tam = dadosN;
      f->nFontes++;
    }
  }
  return 1;
}

static void tempoAss(double s, char *dst, size_t tam) {
  long cs; int h, m, sec;
  if (s < 0) s = 0;
  /* CENTISECONDS, as the ASS format dictates. Before they came out as milliseconds ("31.660"), and
   * libass ALWAYS reads the fraction as centiseconds: string2timecode does
   * ms * 10. "0:14:31.660" became 871 s + 6.60 s = 877.6 s (checked with
   * libass 0.17.5: Start 877600). Result: each line came in 0 to 9.9 s
   * late, depending on the milliseconds, and the ones left with negative duration
   * never showed up. It was the "out of sync" and part of the "missing lines".
   * legenda.c's parser reads "%lf" and accepts both formats. The rounding
   * error stays below 5 ms, less than a frame. */
  cs = (long)llround(s * 100.0);
  h = (int)(cs / 360000L); cs -= (long)h * 360000L;
  m = (int)(cs / 6000L);   cs -= (long)m * 6000L;
  sec = (int)(cs / 100L);  cs -= (long)sec * 100L;
  snprintf(dst, tam, "%d:%02d:%02d.%02ld", h, m, sec, cs);
}

static void tempoSrt(double s, char *dst, size_t tam) {
  long ms; int h, m, sec;
  if (s < 0) s = 0;
  ms = (long)llround(s * 1000.0);
  h = (int)(ms / 3600000L); ms -= (long)h * 3600000L;
  m = (int)(ms / 60000L);   ms -= (long)m * 60000L;
  sec = (int)(ms / 1000L);  ms -= (long)sec * 1000L;
  snprintf(dst, tam, "%02d:%02d:%02d,%03ld", h, m, sec, ms);
}

// Matroska's UTF8 payload is already the line's text. Building SRT lets us use
// legenda.c/player.c, with the same font, color and size as external subtitles.
static int anexarTexto(Fio *f, const unsigned char *dados, long n,
                       double ini, double fim) {
  char a[32], b[32], cab[96];
  char *linha; size_t w = 0;
  if (n <= 0 || n > MKVASS_VARRE_BLOCO) return 0;
  linha = malloc((size_t)n + 2);
  if (!linha) return 0;
  for (long i = 0; i < n; i++) {
    unsigned char c = dados[i];
    if (c == 0 || c == '\r') continue;
    linha[w++] = (char)c;
  }
  while (w && (linha[w - 1] == '\n' || linha[w - 1] == ' ')) w--;
  if (!w) { free(linha); return 0; }
  linha[w++] = '\n'; linha[w++] = '\n';
  tempoSrt(ini, a, sizeof a); tempoSrt(fim, b, sizeof b);
  int hn = snprintf(cab, sizeof cab, "%s --> %s\n", a, b);
  int ok = hn > 0 && corpoAnexar(f, cab, (size_t)hn) && corpoAnexar(f, linha, w);
  free(linha);
  return ok;
}

// Bloco "ReadOrder,Layer,Style,Name,MarginL,MarginR,MarginV,Effect,Text" ->
// "Dialogue: Layer,Start,End,Style,Name,MarginL,MarginR,MarginV,Effect,Text".
static int anexarEvento(Fio *f, const unsigned char *dados, long n,
                        double ini, double fim) {
  char a[24], b[24];
  char *linha;
  const char *p = (const char *)dados;
  long i = 0, layerIni, layerFim, k;
  size_t w, capacidade;
  // Pula ReadOrder; guarda Layer.
  while (i < n && p[i] != ',') i++;
  if (i >= n) return 0;
  layerIni = ++i;
  while (i < n && p[i] != ',') i++;
  if (i >= n) return 0;
  layerFim = i++;
  tempoAss(ini, a, sizeof a); tempoAss(fim, b, sizeof b);
  /* ASS text is a field with no practical limit (vector drawings and some
   * karaoke lines easily pass 1 KiB). The old version used a
   * linha[1024] and silently cut the event in the middle of a tag. */
  capacidade = (size_t)n + 64u;
  linha = malloc(capacidade);
  if (!linha) return 0;
  w = (size_t)snprintf(linha, capacidade, "Dialogue: %.*s,%s,%s,",
                       (int)(layerFim - layerIni), p + layerIni, a, b);
  // The rest (Style through Text) goes as is. A raw line break inside the
  // block would become an end of line in the body and split the event in two; the ASS
  // break is \N and that one passes through intact.
  for (k = i; k < n && w + 2 < capacidade; k++) {
    char c = p[k];
    if (c == '\r' || c == '\n') c = ' ';
    linha[w++] = c;
  }
  linha[w++] = '\n'; linha[w] = 0;
  k = corpoAnexar(f, linha, w);
  free(linha);
  return (int)k;
}

// --- sidecar -----------------------------------------------------------------

// 64-bit FNV-1a of the URL: the sidecar's name. It is not cryptographic and does not
// need to be — a collision here costs a wrong subtitle on a file the person
// can still switch in the sheet.
static void nomeSidecar(const char *url, int faixa, char *dst, size_t tam) {
  unsigned long long h = 1469598103934665603ULL;
  const unsigned char *p = (const unsigned char *)url;
  while (*p) { h ^= *p++; h *= 1099511628211ULL; }
  // The track goes into the name: an MKV with two ASS subtitles (normal and "signs")
  // has two sidecars, and the wrong track's one must not answer for the other.
  snprintf(dst, tam, "mkvass-%016llx-%d.ass", h, faixa);
}

// v3: times became centiseconds (see tempoAss). v2 sidecars store
// milliseconds, which libass reads wrong — they are discarded and harvested again.
#define MARCA_COMPLETO "; mkvass-estado: completo-v3\n"
#define MARCA_PARCIAL  "; mkvass-estado: parcial-v3 "
#define MARCA_FONTES   "NVASS-FONTES-1\n"

static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static size_t b64_tamanho(size_t n) { return ((n + 2u) / 3u) * 4u; }

static void b64_codificar(char *dst, const unsigned char *src, size_t n) {
  size_t i = 0, o = 0;
  while (i < n) {
    size_t resto = n - i;
    unsigned a = src[i++], b = resto > 1u ? src[i++] : 0, c = resto > 2u ? src[i++] : 0;
    dst[o++] = B64[a >> 2]; dst[o++] = B64[((a & 3u) << 4) | (b >> 4)];
    dst[o++] = resto > 1u ? B64[((b & 15u) << 2) | (c >> 6)] : '=';
    dst[o++] = resto > 2u ? B64[c & 63u] : '=';
  }
  dst[o] = 0;
}

static int b64_valor(unsigned char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}

static unsigned char *b64_decodificar(const char *src, size_t n, size_t *tam) {
  unsigned char *dst; size_t i, o = 0;
  if (!src || !tam || n % 4u || n > 24u * 1024u * 1024u) return NULL;
  dst = malloc(n / 4u * 3u + 1u);
  if (!dst) return NULL;
  for (i = 0; i < n; i += 4u) {
    int a = b64_valor((unsigned char)src[i]), b = b64_valor((unsigned char)src[i + 1]);
    int c = src[i + 2] == '=' ? 0 : b64_valor((unsigned char)src[i + 2]);
    int d = src[i + 3] == '=' ? 0 : b64_valor((unsigned char)src[i + 3]);
    if (a < 0 || b < 0 || c < 0 || d < 0 ||
        (src[i + 2] == '=' && src[i + 3] != '=') ||
        ((src[i + 2] == '=' || src[i + 3] == '=') && i + 4u != n)) {
      free(dst); return NULL;
    }
    dst[o++] = (unsigned char)((a << 2) | (b >> 4));
    if (src[i + 2] != '=') dst[o++] = (unsigned char)((b << 4) | (c >> 2));
    if (src[i + 3] != '=') dst[o++] = (unsigned char)((c << 6) | d);
  }
  *tam = o;
  return dst;
}

static const char *linhaCache(const char **p, size_t *n) {
  const char *ini = *p, *fim = strchr(ini, '\n');
  if (!fim) return NULL;
  *n = (size_t)(fim - ini); *p = fim + 1;
  return ini;
}

static int lerFontesSidecar(Fio *f) {
  char *cache = dados_ler(f->sidecarFontes);
  const char *p; size_t linhaN, cacheN; long count, i, total = 0;
  if (!cache) return 0;
  cacheN = strlen(cache);
  if (cacheN > 24u * 1024u * 1024u || strncmp(cache, MARCA_FONTES, strlen(MARCA_FONTES))) {
    free(cache); return 0;
  }
  p = cache + strlen(MARCA_FONTES);
  { const char *l = linhaCache(&p, &linhaN); char tmp[16];
    if (!l || !linhaN || linhaN >= sizeof tmp) { free(cache); return 0; }
    memcpy(tmp, l, linhaN); tmp[linhaN] = 0; count = strtol(tmp, NULL, 10);
    if (count < 0 || count > 32) { free(cache); return 0; } }
  liberarFontes(f);
  for (i = 0; i < count; i++) {
    size_t nome64N = 0, nomeN = 0;
    const char *nome64 = linhaCache(&p, &nome64N);
    unsigned char *nome = nome64 ? b64_decodificar(nome64, nome64N, &nomeN) : NULL;
    const char *dados64; size_t dados64N, dadosN = 0;
    unsigned char *dados;
    FonteMkv *nv;
    if (!nome || nomeN == 0 || nomeN >= 256 || memchr(nome, 0, nomeN)) { free(nome); goto falha; }
    dados64 = linhaCache(&p, &dados64N);
    dados = dados64 ? b64_decodificar(dados64, dados64N, &dadosN) : NULL;
    if (!dados || dadosN == 0 || dadosN > MKVASS_CORPO_MAX || total > MKVASS_CORPO_MAX - (long)dadosN) {
      free(nome); free(dados); goto falha;
    }
    nv = realloc(f->fontes, (size_t)(f->nFontes + 1) * sizeof *nv);
    if (!nv) { free(nome); free(dados); goto falha; }
    f->fontes = nv;
    f->fontes[f->nFontes].nome = malloc(nomeN + 1u);
    if (!f->fontes[f->nFontes].nome) { free(nome); free(dados); goto falha; }
    memcpy(f->fontes[f->nFontes].nome, nome, nomeN); f->fontes[f->nFontes].nome[nomeN] = 0;
    f->fontes[f->nFontes].dados = dados; f->fontes[f->nFontes].tam = (long)dadosN;
    f->nFontes++; total += (long)dadosN;
    free(nome);
  }
  if (p != cache + cacheN) goto falha;
  f->fontesCompletas = 1;
  free(cache); return 1;
falha:
  liberarFontes(f); free(cache); return 0;
}

static int gravarFontesSidecar(Fio *f) {
  size_t cap = strlen(MARCA_FONTES) + 8u, usado;
  char *cache, *p;
  int i, ok;
  if (!f->fontesCompletas || f->nFontes < 0 || f->nFontes > 32) return 0;
  for (i = 0; i < f->nFontes; i++) {
    size_t nn = strlen(f->fontes[i].nome), dn = (size_t)f->fontes[i].tam;
    if (nn > 255 || dn == 0 || dn > MKVASS_CORPO_MAX) return 0;
    cap += b64_tamanho(nn) + b64_tamanho(dn) + 2u;
  }
  if (cap > 24u * 1024u * 1024u) return 0;
  cache = malloc(cap + 1u); if (!cache) return 0;
  p = cache; usado = strlen(MARCA_FONTES); memcpy(p, MARCA_FONTES, usado); p += usado;
  p += sprintf(p, "%d\n", f->nFontes);
  for (i = 0; i < f->nFontes; i++) {
    size_t nn = strlen(f->fontes[i].nome), dn = (size_t)f->fontes[i].tam;
    b64_codificar(p, (const unsigned char *)f->fontes[i].nome, nn); p += b64_tamanho(nn); *p++ = '\n';
    b64_codificar(p, f->fontes[i].dados, dn); p += b64_tamanho(dn); *p++ = '\n';
  }
  *p = 0;
  ok = dados_gravar_leve(f->sidecarFontes, cache);
  free(cache); return ok;
}

// Writes the body with the state mark on the FIRST line (';' is a comment in
// ASS, and before any section legenda.c's parser ignores the line). In the
// partial one the mark carries one bit per CuePoint, in index order: it is what lets
// the next opening continue from where it stopped instead of starting over.
static void gravarSidecar(Fio *f, int completo, int saindo) {
  char *tudo; size_t n, i; int gravou = 0;
  if (!f->corpo || !f->corpoTam || !f->sidecar[0]) return;
  if (completo && !gravarFontesSidecar(f)) {
    fprintf(stderr, "[mkvass] cache completo adiado: fontes Matroska nao foram confirmadas\n");
    return;
  }
  n = f->corpoTam + 64 + (completo ? 0 : (size_t)f->nPontos);
  tudo = malloc(n + 1);
  if (!tudo) return;
  if (completo) strcpy(tudo, MARCA_COMPLETO);
  else {
    strcpy(tudo, MARCA_PARCIAL);
    for (i = 0; i < (size_t)f->nPontos; i++)
      strcat(tudo, f->pontos[i].colhido == 1 ? "1" : "0");
    strcat(tudo, "\n");
  }
  strcat(tudo, f->corpo);
  // Holds the generation switch during the write. The partial of the request that is
  // being stopped is valid; an old thread after a switch must not touch the
  // same sidecar and contaminate the new track.
  // EXITING (stop or track switch) may write with the generation already new: the
  // next thread only reads the sidecar after this one dies (waits S.vivos), so there is no
  // contamination — and the partial was no longer being saved right at the switch.
  pthread_mutex_lock(&S.trava);
  if (f->g == S.geracao || saindo) {
    dados_gravar_leve(f->sidecar, tudo);
    gravou = 1;
  }
  pthread_mutex_unlock(&S.trava);
  free(tudo);
  if (!gravou) return;
  printf("[mkvass] sidecar %s gravado (%s, %d/%d blocos, %zu bytes)\n",
         f->sidecar, completo ? "completo" : "parcial", f->nColhidos, f->nPontos,
         f->corpoTam);
  fflush(stdout);
}

// --- cabecalho: SeekHead, Info, Tracks ---------------------------------------

static void lerSeekHead(Fio *f, const unsigned char *p, long n) {
  Iter it = { p, n, 0 }; unsigned long id; const unsigned char *d; long t;
  while (proximo(&it, &id, &d, &t)) {
    if (id != ID_SEEK) continue;
    { Iter j = { d, t, 0 }; unsigned long sid; const unsigned char *sd; long st;
      unsigned long alvo = 0; long pos = -1;
      while (proximo(&j, &sid, &sd, &st)) {
        if (sid == ID_SEEKID)  alvo = lerUint(sd, st);
        if (sid == ID_SEEKPOS) pos  = (long)lerUint(sd, st);
      }
      if (pos < 0) continue;
      if (alvo == ID_TRACKS)      f->posTracks = f->segIni + pos;
      if (alvo == ID_CUES)        f->posCues = f->segIni + pos;
      if (alvo == ID_INFO)        f->posInfo = f->segIni + pos;
      if (alvo == ID_ATTACHMENTS) f->posAttachments = f->segIni + pos; }
  }
}

// EBML float (4 or 8 bytes, big-endian). Own 64-bit read: lerUint
// returns unsigned long, which on webOS's 32-bit ARM does not hold 8 bytes.
static double lerFloat(const unsigned char *p, long n) {
  if (n == 4) { union { unsigned int u; float f; } v; v.u = (unsigned int)lerUint(p, 4); return v.f; }
  if (n == 8) { union { unsigned long long u; double d; } v; long i; v.u = 0;
                for (i = 0; i < 8; i++) v.u = (v.u << 8) | p[i]; return v.d; }
  return 0.0;
}

#define ID_DURATION 0x4489UL

static void lerInfo(Fio *f, const unsigned char *p, long n) {
  Iter it = { p, n, 0 }; unsigned long id; const unsigned char *d; long t;
  double dur = 0.0;
  while (proximo(&it, &id, &d, &t)) {
    if (id == ID_TSSCALE) { unsigned long v = lerUint(d, t); if (v) f->escala = v; }
    else if (id == ID_DURATION) dur = lerFloat(d, t);
  }
  // Duration is in TimestampScale units; the scale may come after it
  // in the same Info, which is why the conversion is done at the end.
  if (dur > 0.0) f->varreDur = dur * (double)f->escala / 1e9;
}

#define ID_LANGUAGE    0x22B59CUL
#define ID_LANG_BCP47  0x22B59DUL

// PREFETCH: the track has not been chosen yet (f->faixa == 0). Collects the language
// of each subtitle in the file, in TrackEntry order (the ordinal the TV and
// faixas.c use), and asks the player which one to harvest. The chosen one becomes a request
// by ordinal, and lerTracks continues as if faixas.c had requested it.
// Returns 0 chose; -1 nothing to harvest (no subtitle, nothing matched).
static int escolherNoCabecalho(Fio *f, const unsigned char *p, long n) {
  Iter it = { p, n, 0 }; unsigned long id; const unsigned char *d; long t;
  char idiomas[64][16];
  const char *vetor[64];
  int nLeg = 0, ord;
  while (proximo(&it, &id, &d, &t) && nLeg < 64) {
    Iter j = { d, t, 0 }; unsigned long fid; const unsigned char *fd; long ft;
    int tipo = 0; char lang[16] = "", bcp[16] = "";
    if (id != ID_TRACKENTRY) continue;
    while (proximo(&j, &fid, &fd, &ft)) {
      if (fid == ID_TRACKTYPE) tipo = (int)lerUint(fd, ft);
      else if (fid == ID_LANGUAGE || fid == ID_LANG_BCP47) {
        char *dst = fid == ID_LANGUAGE ? lang : bcp;
        size_t z = (size_t)ft < 15 ? (size_t)ft : 15;
        memcpy(dst, fd, z); dst[z] = 0;
      }
    }
    if (tipo != 17) continue;
    // Without Language the Matroska default is "eng" — the same one mkv.c reads.
    snprintf(idiomas[nLeg], sizeof idiomas[nLeg], "%s", bcp[0] ? bcp : lang[0] ? lang : "eng");
    vetor[nLeg] = idiomas[nLeg];
    nLeg++;
  }
  ord = nLeg && f->escolher ? f->escolher(vetor, nLeg) : -1;
  if (ord < 0 || ord >= nLeg) {
    printf("[mkvass] pre-busca: %d legenda(s) no arquivo, nenhuma no idioma preferido\n", nLeg);
    fflush(stdout);
    return -1;
  }
  f->ordinal = ord;
  f->faixa = -ord - 1;
  printf("[mkvass] pre-busca: legenda de ordinal %d (%s) escolhida no cabecalho, de %d\n",
         ord, idiomas[ord], nLeg);
  fflush(stdout);
  return 0;
}

// Returns: 1 found ASS/SSA or UTF8 text; 0 not found; -1 incompatible codec.
static int lerTracks(Fio *f, const unsigned char *p, long n) {
  Iter it = { p, n, 0 }; unsigned long id; const unsigned char *d; long t;
  int ordinalLeg = 0;
  if (f->faixa == 0 && escolherNoCabecalho(f, p, n) < 0) return -1;
  while (proximo(&it, &id, &d, &t)) {
    Iter j; unsigned long fid; const unsigned char *fd; long ft;
    int numero = 0, tipo = 0, ehAss = 0, ehUtf8 = 0;
    const unsigned char *priv = NULL; long privN = 0;
    if (id != ID_TRACKENTRY) continue;
    j.p = d; j.n = t; j.o = 0;
    while (proximo(&j, &fid, &fd, &ft)) {
      if (fid == ID_TRACKNUMBER) numero = (int)lerUint(fd, ft);
      else if (fid == ID_TRACKTYPE) tipo = (int)lerUint(fd, ft);
      else if (fid == ID_CODECID) {
        ehAss = ft >= 10 && (!strncmp((const char *)fd, "S_TEXT/ASS", 10) ||
                             !strncmp((const char *)fd, "S_TEXT/SSA", 10));
        ehUtf8 = ft == 11 && !memcmp(fd, "S_TEXT/UTF8", 11);
      }
      else if (fid == ID_CODECPRIV) { priv = fd; privN = ft; }
    }
    if (f->faixa < 0) {
      if (tipo != 17 || ordinalLeg++ != -f->faixa - 1) continue;
      f->faixa = numero;
    } else if (numero != f->faixa) continue;
    if (ehUtf8) {
      f->textoSimples = 1;
      return corpoAnexar(f, "", 0) ? 1 : -1;
    }
    if (!ehAss || !priv) return -1;
    return montarCabecalho(f, priv, privN) ? 1 : -1;
  }
  return 0;
}

// Reads the header: EBML, Segment, and the level-1 elements that fit in the
// first window. What SeekHead points outside is fetched later.
// Request cap that the host already taught (rede_corte_host), 0 = none.
static long tetoHost(const Fio *f) {
  long t = rede_corte_host(f->url);
  if (t <= 0 && strcmp(f->url, f->urlOrig)) t = rede_corte_host(f->urlOrig);
  return t > 0 ? t : 0;
}

// First read: 16 KB; in the prefetch 64 KB, but never more than the host's
// cap — on a CDN that cuts, each extra piece is a round trip (1.2 s on the C9).
static long tamCabecalho(const Fio *f) {
  long n = f->prebusca ? MKVASS_CAB_PRE : MKVASS_CAB, t = tetoHost(f);
  if (t > 0 && n > t) n = t > MKVASS_CAB ? t : MKVASS_CAB;
  return n;
}

static int lerCabecalho(Fio *f) {
  long n = 0, o = 0; int ui = 0, ut = 0; unsigned long id; long tam;
  int achouTracks = 0, achouInfo = 0, achouAttachments = 0, tracksVisto = 0;
  unsigned char *p = rangeInsistir(f, 0, tamCabecalho(f), &n);
  if (!p) return MKVASS_NOGO_REDE;
  if (n < 64 || lerId(p, n, &ui) != ID_EBML) { free(p); return MKVASS_NOGO_NAO_MKV; }
  // Keeps the start of the file for video.c's probe (mkvass_cabecalho).
  if (f->prebusca) {
    unsigned char *c = malloc((size_t)n);
    if (c) {
      memcpy(c, p, (size_t)n);
      pthread_mutex_lock(&S.trava);
      if (f->g == S.geracao && !S.parar) {
        free(S.cab); S.cab = c; S.cabN = n; c = NULL;
        snprintf(S.cabUrl, sizeof S.cabUrl, "%s", f->urlOrig);
      }
      pthread_mutex_unlock(&S.trava);
      free(c);
    }
  }
  tam = lerTam(p + ui, n - ui, &ut);
  if (tam < 0) { free(p); return MKVASS_NOGO_NAO_MKV; }
  o = ui + ut + tam;
  if (lerId(p + o, n - o, &ui) != ID_SEGMENT) { free(p); return MKVASS_NOGO_NAO_MKV; }
  tam = lerTam(p + o + ui, n - o - ui, &ut);
  if (tam == -1) { free(p); return MKVASS_NOGO_NAO_MKV; }
  o += ui + ut;
  f->segIni = o;
  // The Segment's size is the end of the file for the scan: requesting beyond it
  // is a 416 that rede.c returns as a failure. -2 = unknown (streaming).
  f->segFim = tam >= 0 ? o + tam : -1;
  f->primeiroCluster = -1;
  f->escala = 1000000UL;
  f->posTracks = f->posCues = f->posInfo = f->posAttachments = -1;
  while (o < n) {
    id = lerId(p + o, n - o, &ui);
    if (!id) break;
    tam = lerTam(p + o + ui, n - o - ui, &ut);
    if (tam < 0) break;
    o += ui + ut;
    if (o + tam > n) break;        // element goes past the window: SeekHead resolves it
    if (id == ID_SEEKHEAD) { f->seekHeadVisto = 1; lerSeekHead(f, p + o, tam); }
    else if (id == ID_INFO) { lerInfo(f, p + o, tam); achouInfo = 1; }
    else if (id == ID_TRACKS) {
      tracksVisto = 1;
      achouTracks = lerTracks(f, p + o, tam);
      if (achouTracks < 0) { free(p); return MKVASS_NOGO_FAIXA; }
    }
    else if (id == ID_ATTACHMENTS) {
      achouAttachments = lerAttachments(f, p + o, tam);
      if (!achouAttachments) { free(p); return MKVASS_NOGO_REDE; }
      f->fontesCompletas = 1;
    }
    else if (id == ID_CLUSTER) { f->primeiroCluster = o - ui - ut; break; }
    o += tam;
  }
  free(p);
  // Outside the window: one extra trip, only when SeekHead knows where.
  if (!achouInfo && f->posInfo >= 0) {
    p = rangeInsistir(f, f->posInfo, 4096, &n);
    if (p) { ui = 0; if (lerId(p, n, &ui) == ID_INFO) { tam = lerTam(p + ui, n - ui, &ut);
               if (tam > 0 && ui + ut + tam <= n) lerInfo(f, p + ui + ut, tam); }
             free(p); }
  }
  /* Attachments tend to come after Tracks and outside the first window.
   * Most muxers' SeekHead points to them; we read the element's size
   * first and only then fetch the bytes, without downloading the video. */
  //
  // IN THE BACKGROUND (#92): on the C9 each Range costs ~1.2 s and the fonts came
  // before everything, in two requests — the first line waited for them. Now
  // the request goes to the pool and the loop keeps harvesting; when the fonts arrive, the
  // next delivery reloads with them (avancarFontes).
  //
  // A SINGLE CONNECTION (host that cuts Range): the fonts do not go out in parallel with
  // Cues — they stay DEFERRED (step 4) until the thread is idle, with the
  // subtitle window already harvested (buscarFontesAdiadas). Before, Cues waited for
  // the whole attachment (#92, v1.4.7: 5.6 MB cut at 11929 bytes, four times).
  // In the prefetch with the video still closed it goes out in parallel anyway: there is no
  // video to compete for the connection, and it was after it that the report's CDN cut.
  if (!achouAttachments && !f->fontesCompletas && f->posAttachments >= 0) {
    if (f->paralelos > 1 || foraDoTeto(f)) {
      f->jobFontes = submeter(f, f->posAttachments, 64);
      f->fontesPasso = f->jobFontes ? 1 : 3;
    } else f->fontesPasso = 4;
  }
  if (achouAttachments) f->fontesCompletas = 1;
  else if (f->posAttachments < 0 && f->seekHeadVisto) f->fontesCompletas = 1;
  if (!achouTracks) {
    // Whole Tracks in the window and the track is not there: nothing to fetch.
    if (tracksVisto || f->posTracks < 0) return MKVASS_NOGO_FAIXA;
    p = rangeInsistir(f, f->posTracks, 64L * 1024, &n);
    if (!p) return MKVASS_NOGO_REDE;
    ui = 0;
    if (lerId(p, n, &ui) != ID_TRACKS) { free(p); return MKVASS_NOGO_SEM_RANGE; }
    tam = lerTam(p + ui, n - ui, &ut);
    if (tam <= 0 || ui + ut + tam > n) { free(p); return MKVASS_NOGO_FAIXA; }
    achouTracks = lerTracks(f, p + ui + ut, tam);
    free(p);
    if (achouTracks <= 0) return MKVASS_NOGO_FAIXA;
  }
  return 0;
}

// Can the fonts go to the pool NOW, alongside the subtitle's Ranges? With more
// than one extra connection, or in the prefetch with the video closed.
static int fontesEmParalelo(const Fio *f) { return f->paralelos > 1 || foraDoTeto(f); }

// Advances the fonts request. `esperar`: 0 just looks; 1 waits for the request that is
// in flight (a single connection: range() does not go out with it in flight); 2 waits until the end,
// requesting whatever is missing (idle thread, or the complete sidecar, which requires the
// fonts). With a single connection and esperar < 2, the next step (the data after
// the header, or a request again) stays DEFERRED instead of going out in parallel.
// Returns 1 when the fonts have just come in.
static int avancarFontes(Fio *f, int esperar) {
  long n = 0; unsigned char *p;
  if (f->fontesPasso != 1 && f->fontesPasso != 2) return 0;
  if (!esperar && !jobPronto(f->jobFontes)) return 0;
  { long ji = f->jobFontes->ini, jn = f->jobFontes->n; int resto = 0, passo = f->fontesPasso;
    pthread_mutex_lock(&PT); while (f->jobFontes->estado != 2) pthread_cond_wait(&PFeito, &PT);
    resto = f->jobFontes->resto; pthread_mutex_unlock(&PT);
    p = colherJobDe(f, f->jobFontes, &n, 1);
    f->jobFontes = NULL;
    // Network failure on the fonts request (the 429 from a CDN that accepts one
    // connection, which this request in parallel with Cues provokes): requests again,
    // up to three times. Before, the subtitle went on without the fansub's fonts. A refused
    // rest does not repeat: it would be the same cut (#92, v1.4.7).
    if (!p && !resto && !f->definitivo && f->fontesRepetidas < 3 && minhaVez(f)) {
      f->fontesRepetidas++;
      if (esperar < 2 && !fontesEmParalelo(f)) {
        f->fontesPasso = passo == 1 ? 4 : 5;
        f->fontesDadosIni = ji; f->fontesCabN = passo == 1 ? f->fontesCabN : jn;
        printf("[mkvass] fontes anexadas: adiadas para quando a janela estiver colhida (%d/3)\n",
               f->fontesRepetidas);
        fflush(stdout);
        return 0;
      }
      f->jobFontes = submeter(f, ji, jn);
      if (f->jobFontes) {
        printf("[mkvass] fontes anexadas: pedido de novo (%d/3)\n", f->fontesRepetidas);
        fflush(stdout);
        // With esperar 1 (range() with a single connection) it waits ONLY for the request
        // that was in flight; the new one runs in parallel only if that is allowed.
        if (esperar == 2) return avancarFontes(f, 2);
        return 0;
      }
    } }
  if (f->fontesPasso == 1) {
    int ai, at = 0; long an;
    if (!p || n < 2) { free(p); f->fontesPasso = 3; goto falhou; }
    ai = larguraDe(p[0]);
    an = ai > 0 && ai < n ? lerTam(p + ai, n - ai, &at) : -1;
    if (an <= 0 || an > MKVASS_CORPO_MAX) { free(p); f->fontesPasso = 3; goto falhou; }
    if (ai + at + an <= n) {
      int ok = lerAttachments(f, p + ai + at, an);
      free(p); f->fontesPasso = 3;
      if (!ok) goto falhou;
    } else {
      free(p);
      f->fontesCabN = an;
      f->fontesDadosIni = f->posAttachments + ai + at;
      // A single connection: the data (MB, sometimes) does not go out next to Cues.
      if (esperar < 2 && !fontesEmParalelo(f)) { f->fontesPasso = 5; return 0; }
      f->jobFontes = submeter(f, f->fontesDadosIni, an);
      f->fontesPasso = f->jobFontes ? 2 : 3;
      if (!f->jobFontes) goto falhou;
      if (esperar == 2) return avancarFontes(f, 2);
      return 0;
    }
  } else {
    int ok = p && n >= f->fontesCabN && lerAttachments(f, p, f->fontesCabN);
    free(p); f->fontesPasso = 3;
    if (!ok) goto falhou;
  }
  f->fontesCompletas = 1;
  // The next delivery is "first" again: clears, passes the fonts, reloads.
  // Also on a resume (herdar): the previous thread may have dropped before the
  // fonts. Orphan (entregas < 0) stays an orphan.
  if (f->entregas >= 0) f->entregas = 0;
  // A resume only reloads if the fonts are not yet in this generation's libass.
  { int temFontes;
    pthread_mutex_lock(&S.trava); temFontes = S.fontesLegG && S.fontesLegG == f->legG; pthread_mutex_unlock(&S.trava);
    if (f->nFontes && !temFontes) f->herdar = 0; }
  f->sujo = 1;
  printf("[mkvass] fontes anexadas: %d, %ld ms desde a escolha\n", f->nFontes, agoraMs() - f->t0);
  fflush(stdout);
  return 1;
falhou:
  // The subtitle does NOT go to the TV because of this: the overlay continues, and libass draws
  // with the app's fonts (the old message, "continues with the TV's", was false —
  // nothing changed owner here; what handed the track back to the TV was the failure
  // count, which now does not include the fonts).
  f->fontesFalharam = 1;
  printf("[mkvass] fontes anexadas indisponiveis: usando as do app (HTTP %d, curl %d, %s)\n",
         f->ultSt, f->ultErro, momentoVideo());
  fflush(stdout);
  return 0;
}

// DEFERRED fonts (a single connection, see lerCabecalho): requested now, with the thread
// idle and the subtitle window already harvested, and awaited here. Returns 1 when
// they came in (the next delivery reloads with them).
static int buscarFontesAdiadas(Fio *f) {
  if ((f->fontesPasso != 4 && f->fontesPasso != 5) || f->prebusca) return 0;
  if (f->fontesPasso == 4) { f->jobFontes = submeter(f, f->posAttachments, 64); f->fontesPasso = 1; }
  else { f->jobFontes = submeter(f, f->fontesDadosIni, f->fontesCabN); f->fontesPasso = 2; }
  if (!f->jobFontes) { f->fontesPasso = 3; return 0; }
  printf("[mkvass] fontes anexadas: pedidas agora, com a janela da legenda ja colhida (uma conexao so)\n");
  fflush(stdout);
  return avancarFontes(f, 2);
}

// --- Cues ----------------------------------------------------------------------

static int cmpPonto(const void *a, const void *b) {
  const Ponto *x = a, *y = b;
  if (x->tempo < y->tempo) return -1;
  if (x->tempo > y->tempo) return 1;
  if (x->cluster != y->cluster) return x->cluster < y->cluster ? -1 : 1;
  return x->rel < y->rel ? -1 : x->rel > y->rel;
}

// --- scan: when the index does not point to the track's blocks ------------------

// A Cluster that is a scan candidate: absolute position and the index's CueTime.
typedef struct { long cluster; unsigned long tempo; } ClVarre;

static int cmpClVarre(const void *a, const void *b) {
  const ClVarre *x = a, *y = b;
  return x->cluster < y->cluster ? -1 : x->cluster > y->cluster;
}

static int anexarClVarre(ClVarre **v, int *n, int *cap, long cluster, unsigned long tempo) {
  if (*n >= MKVASS_MAX_PONTOS) return 1;
  if (*n >= *cap) {
    int nc = *cap ? *cap * 2 : 64;
    ClVarre *nv = realloc(*v, (size_t)nc * sizeof *nv);
    if (!nv) return 0;
    *v = nv; *cap = nc;
  }
  (*v)[*n].cluster = cluster; (*v)[*n].tempo = tempo; (*n)++;
  return 1;
}

// Walks the level-1 elements from the Segment up to the first Cluster:
// one 16-byte Range per element (SeekHead, Info, Tracks, Attachments,
// Tags — half a dozen trips). Only called when there are no Cues to say where
// the Clusters are and the first one did not fit in the header window (attached
// fonts of several MB before the video, the fansub case).
static int acharPrimeiroCluster(Fio *f) {
  long o = f->segIni; int passos = 0;
  while (passos++ < 32 && (f->segFim < 0 || o < f->segFim)) {
    long n = 0, tam; int ui = 0, ut = 0; unsigned long id;
    unsigned char *p = rangeInsistir(f, o, 16, &n);
    if (!p) return 0;
    id = lerId(p, n, &ui);
    tam = id ? lerTam(p + ui, n - ui, &ut) : -1;
    free(p);
    if (!id || tam == -1) return 0;
    if (id == ID_CLUSTER) { f->primeiroCluster = o; return 1; }
    if (tam == -2) return 0;
    o += ui + ut + tam;
  }
  return 0;
}

// Swaps the per-block index for the list of Clusters to scan (sorted, without
// repetition). See `varreEncadeia` in the struct.
static int armarVarredura(Fio *f, ClVarre *v, int n, int encadeia) {
  int i, k = 0;
  qsort(v, (size_t)n, sizeof *v, cmpClVarre);
  free(f->pontos);
  f->pontos = calloc((size_t)n, sizeof *f->pontos);
  if (!f->pontos) { f->nPontos = 0; return 0; }
  for (i = 0; i < n; i++) {
    if (k && f->pontos[k - 1].cluster == v[i].cluster) continue;
    f->pontos[k].cluster = v[i].cluster; f->pontos[k].rel = -1;
    f->pontos[k].tempo = v[i].tempo; f->pontos[k].colhido = 0;
    f->pontos[k].cursor = 0; f->pontos[k].cursorTs = -1.0; k++;
  }
  f->nPontos = k;
  f->varredura = 1; f->varreEncadeia = encadeia;
  return k > 0;
}

// No Cues at all: a single chunk, from the first Cluster to the end of the Segment —
// read by the cursor, inside the window, with a bitrate jump on seek.
static int armarVarreduraInteira(Fio *f) {
  ClVarre v;
  if (f->primeiroCluster < 0 && !acharPrimeiroCluster(f)) return 0;
  v.cluster = f->primeiroCluster; v.tempo = 0;
  if (!armarVarredura(f, &v, 1, 1)) return 0;
  f->varreInteira = 1; f->varreTs = -1.0;
  return 1;
}

// UNREADABLE CUES (#92, v1.4.7). Cues lives at the END of the file; in the report its
// Range was cut at 77465 bytes and the rest refused. Without it, instead of
// handing the track to the TV, it SCANS the Clusters near the playhead: the byte is
// estimated by playhead x (size / duration) — Duration from Info, size of the
// Segment — and resyncs at the next Cluster (id 1F 43 B6 75, see
// ressincronizar); from there it reads the block headers and only the subtitle track's
// payload. Requests go out in pieces of the host's cap (rede_corte_host, 32 KB
// at minimum) through rede_baixar_trecho_st itself. Only when the failure is the
// cutting HOST's (learned cut or refused rest): any other network failure
// remains NOGO_REDE, and the next attempt reads Cues, which is far cheaper than
// scanning.
static int cuesPorVarredura(Fio *f, const char *porque) {
  long teto = tetoHost(f);
  if (f->definitivo || !minhaVez(f)) return MKVASS_NOGO_REDE;
  if (!f->restoRecusado && teto <= 0) return MKVASS_NOGO_REDE;
  printf("[mkvass] Cues ilegivel (%s, %s): varrendo os Clusters perto do playhead "
         "(salto por bitrate, pedidos de ate %ld KB)\n", porque, momentoVideo(),
         (teto > 0 ? teto : MKVASS_VARRE_CH) / 1024);
  fflush(stdout);
  // The scan is another attempt: Cues' refused rest does not condemn it.
  f->restoRecusado = 0; f->falhas = 0;
  if (armarVarreduraInteira(f)) return 0;
  return MKVASS_NOGO_REDE;
}

static int lerCues(Fio *f) {
  long n = 0, tam; int ui = 0, ut = 0; unsigned char *p;
  Iter it; unsigned long id; const unsigned char *d; long t;
  int semRel = 0, cap = 256, r = 0;
  // Clusters cited by the index: the track's OWN (CuePoint without
  // CueRelativePosition) and the OTHERS' (the video). They serve the scan when
  // the per-block index does not exist.
  ClVarre *daFaixa = NULL, *doVideo = NULL;
  int nFaixa = 0, capFaixa = 0, nVideo = 0, capVideo = 0;
  // No Cues in SeekHead: there is no index at all. Scans from the first Cluster.
  if (f->posCues < 0) return armarVarreduraInteira(f) ? 0 : MKVASS_NOGO_SEM_INDICE;
  // ONE Range with slack (MKVASS_CUES_1) instead of "16 bytes to read the size
  // and then the body": on the C9 each trip costs ~1.5 s. The Cues of a 24 min
  // episode fits comfortably; larger than that, the rest comes in a second request.
  // On a host with a CAP (cuts Range) the 256 KB would go out in eight pieces, one
  // per trip: the first request is the size of the cap and only what is missing from the
  // element comes afterwards (the "Cues larger than the first read" path).
  // The Segment's end also limits: there are no Cues after it.
  { long primeiro = MKVASS_CUES_1, t = tetoHost(f);
    if (t > 0 && t < primeiro) primeiro = t;
    if (f->segFim > f->posCues && f->posCues + primeiro > f->segFim) primeiro = f->segFim - f->posCues;
    p = rangeInsistir(f, f->posCues, primeiro, &n); }
  if (!p) return cuesPorVarredura(f, f->restoRecusado ? "resto recusado" : "o host corta Range");
  id = lerId(p, n, &ui);
  if (id != ID_CUES) {
    // The start of the file where we asked for the end: the server ignored the Range.
    // Anything else there: SeekHead lies about Cues — the scan is worth it.
    if (n >= 4 && lerId(p, n, &ui) == ID_EBML) { free(p); return MKVASS_NOGO_SEM_RANGE; }
    free(p);
    return armarVarreduraInteira(f) ? 0 : MKVASS_NOGO_SEM_INDICE;
  }
  tam = lerTam(p + ui, n - ui, &ut);
  if (tam <= 0 || tam > MKVASS_CUES_MAX) {
    free(p);
    return armarVarreduraInteira(f) ? 0 : MKVASS_NOGO_SEM_INDICE;
  }
  if (ui + ut + tam <= n) {
    memmove(p, p + ui + ut, (size_t)tam);
  } else {
    long falta = ui + ut + tam - n, m = 0;
    unsigned char *q = realloc(p, (size_t)(ui + ut + tam)), *resto;
    if (!q) { free(p); return MKVASS_NOGO_REDE; }
    p = q;
    resto = rangeInsistir(f, f->posCues + n, falta, &m);
    if (!resto || m < falta) {
      free(resto); free(p);
      return cuesPorVarredura(f, f->restoRecusado ? "resto recusado" : "o host corta Range");
    }
    memcpy(p + n, resto, (size_t)falta); free(resto);
    memmove(p, p + ui + ut, (size_t)tam);
  }
  n = tam;
  f->pontos = calloc((size_t)cap, sizeof *f->pontos);
  if (!f->pontos) { free(p); return MKVASS_NOGO_REDE; }
  it.p = p; it.n = tam; it.o = 0;
  while (proximo(&it, &id, &d, &t)) {
    Iter j; unsigned long cid; const unsigned char *cd; long ct;
    unsigned long tempo = 0;
    if (id != ID_CUEPOINT) continue;
    j.p = d; j.n = t; j.o = 0;
    while (proximo(&j, &cid, &cd, &ct)) {
      if (cid == ID_CUETIME) tempo = lerUint(cd, ct);
      else if (cid == ID_CUETRACKPOS) {
        Iter k = { cd, ct, 0 }; unsigned long kid; const unsigned char *kd; long kt;
        long trk = -1, cl = -1, rel = -1;
        while (proximo(&k, &kid, &kd, &kt)) {
          if (kid == ID_CUETRACK)   trk = (long)lerUint(kd, kt);
          if (kid == ID_CUECLUSTER) cl  = (long)lerUint(kd, kt);
          if (kid == ID_CUERELPOS)  rel = (long)lerUint(kd, kt);
        }
        if (cl < 0) continue;
        if (trk != f->faixa) {
          if (!anexarClVarre(&doVideo, &nVideo, &capVideo, f->segIni + cl, tempo)) r = MKVASS_NOGO_REDE;
          continue;
        }
        if (!anexarClVarre(&daFaixa, &nFaixa, &capFaixa, f->segIni + cl, tempo)) r = MKVASS_NOGO_REDE;
        // Without CueRelativePosition the point keeps rel = -1: the Cluster is
        // known and will be read whole (colherCluster). Before, this sent the
        // WHOLE track to the scan.
        if (rel < 0) semRel++;
        if (f->nPontos >= MKVASS_MAX_PONTOS) continue;
        if (f->nPontos >= cap) {
          Ponto *nv = realloc(f->pontos, (size_t)cap * 2 * sizeof *nv);
          if (!nv) break;
          f->pontos = nv; cap *= 2;
        }
        f->pontos[f->nPontos].cluster = f->segIni + cl;
        f->pontos[f->nPontos].rel = rel;
        f->pontos[f->nPontos].tempo = tempo;
        f->pontos[f->nPontos].colhido = 0;
        f->nPontos++;
      }
    }
  }
  free(p);
  if (r) { free(daFaixa); free(doVideo); return r; }
  if (f->nPontos) {
    free(daFaixa); free(doVideo);
    qsort(f->pontos, (size_t)f->nPontos, sizeof *f->pontos, cmpPonto);
    f->semRel = semRel;
    if (semRel)
      printf("[mkvass] faixa %d: %d de %d CuePoints sem CueRelativePosition — "
             "o Cluster deles e lido inteiro, na janela do playhead\n", f->faixa, semRel, f->nPontos);
    return 0;
  }
  // The index has no CuePoint for the track. Before this was a no-go and the track
  // went back to the TV's renderer. Now it SCANS: by the track's own list
  // (only left over when the points cap cut everything), otherwise by the video's (a
  // Cluster may be missing between two points, which is why it chains), otherwise the whole
  // file.
  if (nFaixa)      r = armarVarredura(f, daFaixa, nFaixa, 0) ? 0 : MKVASS_NOGO_SEM_REL;
  else if (nVideo) r = armarVarredura(f, doVideo, nVideo, 1) ? 0 : MKVASS_NOGO_SEM_INDICE;
  else             r = armarVarreduraInteira(f) ? 0 : MKVASS_NOGO_SEM_INDICE;
  free(daFaixa); free(doVideo);
  // "No index" because of a Range that failed on the way (acharPrimeiroCluster) is a
  // NETWORK failure, transient — not the file (see mkvass_recuo_ms).
  if (r == MKVASS_NOGO_SEM_INDICE && f->falhas) r = MKVASS_NOGO_REDE;
  return r;
}

// --- blocos --------------------------------------------------------------------

static double segundosDe(const Fio *f, unsigned long unidades) {
  return (double)unidades * (double)f->escala / 1e9;
}

// Cluster header: width (id + size) and the Timestamp, which is the first
// child in everything muxers produce. A 24-byte Range per new
// Cluster; repeated ones come from the ring.
static const ClCache *cluster(Fio *f, long pos) {
  int i; long n = 0; int ui = 0, ut = 0; long tam; unsigned char *p; ClCache *c;
  for (i = 0; i < CL_CACHE; i++) if (f->cl[i].hdr && f->cl[i].pos == pos) return &f->cl[i];
  p = range(f, pos, 24, &n);
  if (!p) return NULL;
  if (lerId(p, n, &ui) != ID_CLUSTER) { free(p); return NULL; }
  tam = lerTam(p + ui, n - ui, &ut);
  if (tam == -1) { free(p); return NULL; }
  c = &f->cl[f->clProx]; f->clProx = (f->clProx + 1) % CL_CACHE;
  c->pos = pos; c->hdr = ui + ut; c->temTs = 0; c->ts = 0;
  { long o = ui + ut; int vi = 0, vt = 0;
    if (o < n && lerId(p + o, n - o, &vi) == ID_TIMESTAMP) {
      long vt2 = lerTam(p + o + vi, n - o - vi, &vt);
      if (vt2 > 0 && o + vi + vt + vt2 <= n) { c->ts = lerUint(p + o + vi + vt, vt2); c->temTs = 1; }
    } }
  free(p);
  return c;
}

/* Frame sizes of a laced Block. The payload's first byte is the
 * number of frames minus one; the Xiph, fixed and EBML formats differ only
 * in how they write the first N-1 sizes. */
static int tamanhosLace(const unsigned char *p, long n, unsigned flags,
                        long **saida, int *nFrames, long *cab) {
  long *tam = NULL, pos = 0, soma = 0;
  int i, nf;
  if (!(flags & 0x06)) {
    tam = calloc(1, sizeof *tam);
    if (!tam) return 0;
    tam[0] = n; *saida = tam; *nFrames = 1; *cab = 0; return 1;
  }
  if (n < 1) return 0;
  nf = (int)p[pos++] + 1;
  if (nf < 1 || nf > 256) return 0;
  tam = calloc((size_t)nf, sizeof *tam);
  if (!tam) return 0;
  if ((flags & 0x06) == 0x02) {             /* Xiph lacing */
    for (i = 0; i < nf - 1; i++) {
      long v = 0;
      do {
        if (pos >= n) { free(tam); return 0; }
        v += p[pos++];
      } while (p[pos - 1] == 255);
      tam[i] = v; soma += v;
    }
  } else if ((flags & 0x06) == 0x04) {      /* fixed-size lacing */
    long resto = n - pos;
    if (resto < 0 || resto % nf) { free(tam); return 0; }
    for (i = 0; i < nf - 1; i++) tam[i] = resto / nf;
    soma = tam[0] * (nf - 1);
  } else {                                  /* EBML lacing */
    int w = 0; long v;
    v = lerVint(p + pos, n - pos, &w);
    if (v < 0) { free(tam); return 0; }
    tam[0] = v; soma = v; pos += w;
    for (i = 1; i < nf - 1; i++) {
      unsigned long raw; long delta, bias;
      raw = (unsigned long)lerVint(p + pos, n - pos, &w);
      if (!w) { free(tam); return 0; }
      /* EBML signed integer: bias = 2^(7*w-1)-1. */
      if (w >= 8) bias = LONG_MAX;
      else bias = (1L << (7 * w - 1)) - 1L;
      delta = (long)raw - bias;
      tam[i] = tam[i - 1] + delta;
      if (tam[i] < 0) { free(tam); return 0; }
      soma += tam[i]; pos += w;
    }
  }
  if (pos > n || soma > n - pos) { free(tam); return 0; }
  tam[nf - 1] = n - pos - soma;
  *saida = tam; *nFrames = nf; *cab = pos;
  return 1;
}

// Interprets ONE block (BlockGroup or SimpleBlock) in p[0..n). Returns the bytes
// it occupies (to walk to the next one), 0 when it is not the track's or does not
// close, and -k when k bytes are missing for the block to fit in the window.
static long lerBloco(Fio *f, const unsigned char *p, long n, const ClCache *cl,
                     unsigned long cueTempo) {
  int ui = 0, ut = 0; unsigned long id; long tam, total;
  const unsigned char *bl = NULL; long blN = 0; unsigned long dur = 0; int temDur = 0;
  id = lerId(p, n, &ui);
  if (id != ID_BLOCKGROUP && id != ID_SIMPLEBLOCK) return 0;
  tam = lerTam(p + ui, n - ui, &ut);
  if (tam <= 0) return 0;
  total = ui + ut + tam;
  if (total > n) return -(total - n);
  if (id == ID_BLOCKGROUP) {
    Iter it = { p + ui + ut, tam, 0 }; unsigned long gid; const unsigned char *gd; long gt;
    while (proximo(&it, &gid, &gd, &gt)) {
      if (gid == ID_BLOCK) { bl = gd; blN = gt; }
      else if (gid == ID_BLOCKDUR) { dur = lerUint(gd, gt); temDur = 1; }
    }
  } else { bl = p + ui + ut; blN = tam; }
  if (!bl || blN < 4) return total;
  { int vt = 0; long trk = lerVint(bl, blN, &vt); int rel; unsigned flags;
    double ini, fim;
    if (trk != f->faixa || vt + 3 > blN) return total;
    rel = (int)(short)((bl[vt] << 8) | bl[vt + 1]);
    flags = bl[vt + 2];
    // Start = Cluster Timestamp + the block's relative. Without a Timestamp in the
    // Cluster (should not happen), CueTime is the same thing seen from the
    // index.
    ini = cl->temTs ? segundosDe(f, cl->ts) + (double)rel * (double)f->escala / 1e9
                    : segundosDe(f, cueTempo);
    fim = ini + (temDur ? segundosDe(f, dur) : MKVASS_DUR_PADRAO);
    if (fim <= ini) fim = ini + 0.5;
    {
      const unsigned char *frames = bl + vt + 3;
      long framesN = blN - vt - 3, cab, *tams = NULL, off = 0;
      int nf = 0, fi;
      if (!tamanhosLace(frames, framesN, flags, &tams, &nf, &cab)) return total;
      for (fi = 0; fi < nf; fi++) {
        if (tams[fi] > 0 && (f->textoSimples
            ? anexarTexto(f, frames + cab + off, tams[fi], ini, fim)
            : anexarEvento(f, frames + cab + off, tams[fi], ini, fim))) {
          f->sujo = 1;
          // The line arrived when it should already be on screen (or had already left).
          // Before the seek/choice it is expected; mid-movie it is the symptom.
          if (f->posRef > 0 && fim <= f->posRef) f->perdidos++;
          else if (f->posRef > 0 && ini < f->posRef) {
            f->atrasados++;
            if (f->atrasados <= 20)
              printf("[mkvass] fala %.3f-%.3f colhida TARDE: playhead %.3f (%+.0f ms)\n",
                     ini, fim, f->posRef, (f->posRef - ini) * 1000.0);
          }
        }
        off += tams[fi];
      }
      free(tams);
    }
    return total;
  }
}

static int blocoDaFaixa(const Fio *f, const unsigned char *p, long n);

// Interprets the points [i..j] from a buffer that starts at byte
// `bufIni` of the file. Same contract as colherGrupo.
static int colherDoBuffer(Fio *f, int i, int j, unsigned char *p, long n, long bufIni,
                          const ClCache *cl) {
  int k;
  for (k = i; k <= j; k++) {
    long o = f->pontos[k].cluster + cl->hdr + f->pontos[k].rel - bufIni;
    // Only a block of THIS track counts: lerBloco also "accepts" a video block
    // (returns the size to walk on), and the point would come out harvested with no line.
    long r = (o >= 0 && o < n && blocoDaFaixa(f, p + o, n - o))
           ? lerBloco(f, p + o, n - o, cl, f->pontos[k].tempo) : 0;
    if (r < 0) {
      // A line larger than the window: completes it with a Range just for it.
      long falta = -r, m = 0;
      unsigned char *q = malloc((size_t)(n - o + falta));
      unsigned char *resto = q ? range(f, bufIni + n, falta, &m) : NULL;
      if (q && resto && m >= falta) {
        memcpy(q, p + o, (size_t)(n - o)); memcpy(q + (n - o), resto, (size_t)falta);
        r = lerBloco(f, q, n - o + falta, cl, f->pontos[k].tempo);
      }
      if (q && (!resto || m < falta)) { free(q); free(resto); return -2; }
      free(q); free(resto);
    }
    if (r == 0) {
      // The index position does not land in a block of the track. Before, the point was
      // given up on and the line vanished; now it goes back to the queue for the Cluster
      // to be read whole (colherCluster).
      f->pontos[k].rel = -1; f->pontos[k].colhido = 0;
      if (++f->relRuins <= 3)
        printf("[mkvass] CueRelativePosition nao aponta um bloco da faixa (%.3f s): "
               "o Cluster sera lido inteiro\n", segundosDe(f, f->pontos[k].tempo));
      continue;
    }
    f->pontos[k].colhido = 1;
    f->nColhidos++;
  }
  return 1;
}

// 1 when p[0..n) starts with a block (BlockGroup with Block first, or
// SimpleBlock) of this track. Header only: the block may go past the window.
static int blocoDaFaixa(const Fio *f, const unsigned char *p, long n) {
  int ui = 0, ut = 0, vt = 0; unsigned long id; long tam, blN;
  const unsigned char *bl;
  id = lerId(p, n, &ui);
  if (id != ID_BLOCKGROUP && id != ID_SIMPLEBLOCK) return 0;
  tam = lerTam(p + ui, n - ui, &ut);
  if (tam < 4) return 0;
  bl = p + ui + ut; blN = n - ui - ut; if (blN > tam) blN = tam;
  if (id == ID_BLOCKGROUP) {
    int bi = 0, bt = 0; long bn;
    if (lerId(bl, blN, &bi) != ID_BLOCK) return 0;
    bn = lerTam(bl + bi, blN - bi, &bt);
    if (bn < 4 || bi + bt + bn > tam) return 0;
    bl += bi + bt; blN -= bi + bt;
  }
  return lerVint(bl, blN, &vt) == f->faixa && vt > 0;
}

// GUESS of the Cluster header: id (4 bytes) + size (1 to 8). The
// CueRelativePosition counts from the Cluster's DATA, so the block is
// at cluster + 5..12 + rel. A Range covering the eight possible places finds the
// block without the 24-byte header Range — HALF of the requests, because in
// anime subtitles almost every line falls in a different Cluster. Start comes from
// CueTime (it is the block's absolute timestamp, per the spec). Only valid with
// ONE place that matches; ambiguous or none, goes back to the header path.
// Returns: 1 harvested, 0 network, -2 short response, 2 guess did not work.
static int colherPorPalpite(Fio *f, int i, int j) {
  long cl0 = f->pontos[i].cluster;
  long base = cl0 + 5 + f->pontos[i].rel;
  long fim = cl0 + 12 + f->pontos[j].rel + MKVASS_BLOCO;
  long n = 0; unsigned char *p; int h, achou = 0, bate = 0, r;
  ClCache *c;
  p = range(f, base, fim - base, &n);
  if (!p) return 0;
  if (n < fim - base) { free(p); return -2; }
  for (h = 5; h <= 12; h++)
    if (blocoDaFaixa(f, p + (h - 5), n - (h - 5))) { achou = h; bate++; }
  if (bate != 1) { free(p); f->palpitesFalhos++; return 2; }
  c = &f->cl[f->clProx]; f->clProx = (f->clProx + 1) % CL_CACHE;
  c->pos = cl0; c->hdr = achou; c->temTs = 0; c->ts = 0;
  f->palpites++;
  r = colherDoBuffer(f, i, j, p, n, base, c);
  free(p);
  return r;
}

static const ClCache *clusterVisto(const Fio *f, long pos) {
  int k;
  for (k = 0; k < CL_CACHE; k++) if (f->cl[k].hdr && f->cl[k].pos == pos) return &f->cl[k];
  return NULL;
}

static int temPre(const Fio *f, long ini, long n) {
  int k;
  for (k = 0; k < MKVASS_PREBUSCA; k++)
    if (f->pre[k] && f->pre[k]->ini == ini && f->pre[k]->n == n) return 1;
  return 0;
}

// From the scan (defined further on): the first window of a chunk.
static long varreTam(const Fio *f, long o, long fim, long precisa);
static long varreFim(const Fio *f, int i);

// The Range that colherGrupo will request for [i..j]: from the known header,
// or the guess's.
static void rangeDoGrupo(const Fio *f, int i, int j, long *ini, long *n) {
  const ClCache *cl = clusterVisto(f, f->pontos[i].cluster);
  long cl0 = f->pontos[i].cluster;
  // Scan: the chunk's first window (the same calculation as garantir).
  if (f->varredura || f->pontos[i].rel < 0) { *ini = cl0; *n = varreTam(f, cl0, varreFim(f, i), 16); return; }
  // Guess already in flight for this group: it is the one colherGrupo will use.
  if (cl && temPre(f, cl0 + 5 + f->pontos[i].rel,
                   7 + f->pontos[j].rel - f->pontos[i].rel + MKVASS_BLOCO)) cl = NULL;
  if (cl) { *ini = cl0 + cl->hdr + f->pontos[i].rel;
            *n = f->pontos[j].rel - f->pontos[i].rel + MKVASS_BLOCO; }
  else    { *ini = cl0 + 5 + f->pontos[i].rel;
            *n = 7 + f->pontos[j].rel - f->pontos[i].rel + MKVASS_BLOCO; }
}

// --- scan: reading the Clusters when the index does not point to the blocks ---

static void entregar(Fio *f);
static void publicarCoberturaSeAtual(Fio *f);

// Scan byte window: [ini, ini+n) of the file, in a single buffer.
// `eof`: the server returned less than requested with no known end — there is no
// more file after the window.

// Size of the scan's next request from `o`, without going past `fim`
// (0 = unknown). The SAME calculation in the prefetch (rangeDoGrupo), otherwise the
// Range requested in advance does not match what the scan requests.
static long varreTam(const Fio *f, long o, long fim, long precisa) {
  long ch = f->varreCh > 0 ? f->varreCh : MKVASS_VARRE_CH;
  long len = precisa > ch ? precisa : ch;
  if (fim > 0 && o + len > fim) len = fim - o;
  return len;
}

// End of point i's chunk: the next point's Cluster, or the Segment's end
// (0 = unknown: reads until the server returns less than requested).
static long varreFim(const Fio *f, int i) {
  // By the track's index (colherCluster) the next point may be in the SAME
  // Cluster: the chunk goes to the Segment's end and stops at this Cluster's end
  // (varreEncadeia = 0).
  if (f->varredura && i + 1 < f->nPontos) return f->pontos[i + 1].cluster;
  return f->segFim > 0 ? f->segFim : 0;
}

// Guarantees `precisa` bytes from `o` in the window, requesting another Range
// when needed. *out points to byte `o`; *disp says how many there are from there
// to the window's end. Returns 1 ok; 2 chunk/file ended; 0 network
// failed; -2 short response within a known end (truncated).
static int garantir(Fio *f, Janela *w, long o, long precisa, long fim,
                    const unsigned char **out, long *disp) {
  long n = 0, len; unsigned char *p;
  if (fim > 0 && o + precisa > fim) precisa = fim - o;
  if (precisa <= 0) return 2;
  if (w->p && o >= w->ini && o + precisa <= w->ini + w->n) {
    *out = w->p + (o - w->ini); *disp = w->ini + w->n - o; return 1;
  }
  if (w->p && w->eof && o >= w->ini) {
    if (o >= w->ini + w->n) return 2;
    *out = w->p + (o - w->ini); *disp = w->ini + w->n - o; return 1;
  }
  len = varreTam(f, o, fim, precisa);
  if (len <= 0) return 2;
  p = range(f, o, len, &n);
  if (!p) return 0;
  free(w->p); w->p = p; w->ini = o; w->n = n; w->eof = n < len;
  if (n < precisa) return fim > 0 ? -2 : 2;
  *out = p; *disp = n;
  return 1;
}

// --- cobertura (modo sem Cues nenhum) ------------------------------------------

static const Cob *cobQueContem(const Fio *f, long b) {
  int k;
  for (k = 0; k < f->nCob; k++) if (b >= f->cob[k].b0 && b < f->cob[k].b1) return &f->cob[k];
  return NULL;
}

static const Cob *cobNoTempo(const Fio *f, double t) {
  int k;
  for (k = 0; k < f->nCob; k++) if (t >= f->cob[k].t0 && t <= f->cob[k].t1) return &f->cob[k];
  return NULL;
}

// Records [b0,b1) as read, merging with neighbors that touch it.
static void cobAdicionar(Fio *f, long b0, long b1, double t0, double t1) {
  int k;
  if (b1 <= b0) return;
  for (k = 0; k < f->nCob; k++) {
    Cob *c = &f->cob[k];
    if (b0 <= c->b1 && b1 >= c->b0) {
      if (b0 < c->b0) { c->b0 = b0; c->t0 = t0; }
      if (b1 > c->b1) { c->b1 = b1; c->t1 = t1; }
      // It may have touched the next one: merges once.
      { int m; for (m = 0; m < f->nCob; m++) {
          Cob *d = &f->cob[m];
          if (d == c || d->b0 > c->b1 || d->b1 < c->b0) continue;
          if (d->b0 < c->b0) { c->b0 = d->b0; c->t0 = d->t0; }
          if (d->b1 > c->b1) { c->b1 = d->b1; c->t1 = d->t1; }
          f->cob[m] = f->cob[--f->nCob]; break; } }
      return;
    }
  }
  if (f->nCob < MKVASS_COB) { Cob c = { b0, b1, t0, t1 }; f->cob[f->nCob++] = c; }
}

// 1 when a single read chunk goes from the first Cluster to the Segment's end.
static int cobCompleta(const Fio *f) {
  const Cob *c = cobQueContem(f, f->primeiroCluster);
  return c && f->segFim > 0 && c->b1 >= f->segFim;
}

// Finds the next Cluster from `byte` by searching for the id 1F 43 B6 75 and
// checking that what follows is a valid size and a Timestamp (E7). It is the
// classic Matroska resync. Returns the position and the Cluster's time
// in *ts; -1 if not found within 4 MB.
static long ressincronizar(Fio *f, long byte, double *ts) {
  int tent;
  for (tent = 0; tent < 8; tent++) {
    long n = 0, k; unsigned char *p;
    long len = f->varreCh > 0 ? f->varreCh : MKVASS_VARRE_CH;
    if (f->segFim > 0 && byte + len > f->segFim) len = f->segFim - byte;
    if (len < 16) return -1;
    p = range(f, byte, len, &n);
    if (!p) return -1;
    for (k = 0; k + 16 <= n; k++) {
      int ut = 0; long tam; unsigned long v;
      if (p[k] != 0x1F || p[k + 1] != 0x43 || p[k + 2] != 0xB6 || p[k + 3] != 0x75) continue;
      tam = lerTam(p + k + 4, n - k - 4, &ut);
      if (tam == -1 || (tam > 0 && f->segFim > 0 && byte + k + 4 + ut + tam > f->segFim + 1)) continue;
      // The Timestamp may come after CRC32 and Void. This is common in the live
      // Matroska muxer and, without accepting those children, the seek never finds a Cluster.
      { long posFilho = k + 4 + ut; int achou = 0;
        for (int extra = 0; extra < 8 && posFilho + 4 < n && posFilho - k < 256; extra++) {
          int ti = 0, tt = 0; unsigned long id;
          long tn;
          id = lerId(p + posFilho, n - posFilho, &ti);
          if (!id) break;
          tn = lerTam(p + posFilho + ti, n - posFilho - ti, &tt);
          if (tn < 0 || posFilho + ti + tt + tn > n) break;
          if (id == ID_TIMESTAMP && tn >= 1 && tn <= 8) {
            v = lerUint(p + posFilho + ti + tt, tn); achou = 1; break;
          }
          if (id != 0xBFUL && id != 0xECUL) break;
          posFilho += ti + tt + tn;
        }
        if (!achou) continue;
      }
      *ts = segundosDe(f, v);
      free(p);
      return byte + k;
    }
    free(p);
    // No Cluster in the window: continues (the window is smaller than a 4K Cluster).
    byte += n > 8 ? n - 8 : n;
    if (n < len) return -1;
  }
  return -1;
}

// Puts the no-Cues mode's cursor where the window [pos - atras, pos + janela]
// asks. Stays as is if the cursor already serves; uses what was already read when the
// playhead came back inside a covered chunk; otherwise JUMPS: estimates the
// byte by bitrate (Duration from Info) and resyncs at the next Cluster.
// Without Duration there is no jump: the scan continues sequentially (limited by the
// window, so a long seek waits for the playhead... and the network).
static void posicionarVarredura(Fio *f, double pos) {
  Ponto *p = &f->pontos[0];
  double alvo = pos - MKVASS_VARRE_ATRAS_SEG / 3.0, ts = -1.0;
  const Cob *c;
  long byte, b; int tent;
  if (f->varreTs >= 0.0 && f->varreTs >= pos - MKVASS_VARRE_ATRAS_SEG &&
      f->varreTs <= pos + MKVASS_VARRE_JANELA_SEG) return;
  // We already read the playhead's time: continues from the end of that chunk.
  c = cobNoTempo(f, pos);
  if (c) { p->cursor = c->b1; p->cursorTs = -1.0; f->varreTs = c->t1; return; }
  if (alvo <= 0.0) { p->cursor = f->primeiroCluster; p->cursorTs = -1.0; f->varreTs = 0.0; return; }
  if (f->varreDur <= 1.0 || f->segFim <= f->primeiroCluster) return;
  byte = f->primeiroCluster + (long)((double)(f->segFim - f->primeiroCluster) * (alvo / f->varreDur));
  for (tent = 0; tent < 4; tent++) {
    if (byte < f->primeiroCluster) byte = f->primeiroCluster;
    if (byte >= f->segFim) byte = f->segFim - MKVASS_VARRE_CH;
    b = ressincronizar(f, byte, &ts);
    if (b < 0) return;
    // Accepts up to 60 s before the target (it costs to scan that) and never after it.
    if (ts <= alvo + 2.0 && ts >= alvo - 60.0) break;
    byte = b + (long)((alvo - ts) * (double)(f->segFim - f->primeiroCluster) / f->varreDur);
    if (ts > alvo) byte -= MKVASS_VARRE_CH;   // overshot forward: steps back a bit more
  }
  if (b < 0) return;
  c = cobQueContem(f, b);
  if (c) { p->cursor = c->b1; f->varreTs = c->t1; }
  else   { p->cursor = b; f->varreTs = ts; }
  p->cursorTs = -1.0;
  f->varreSaltou = 1;
  printf("[mkvass] varredura saltou para %.0f s (byte %ld, alvo %.0f s, playhead %.0f s)\n",
         f->varreTs, p->cursor, alvo, pos);
  fflush(stdout);
}

// Scans point i's chunk: from its Cluster to the next point's Cluster
// (or just this Cluster, when the list came from the track itself). Reads in windows
// of MKVASS_VARRE_CH and SKIPS other tracks' blocks that go past the window:
// the next request starts at their end, without downloading the video payload. Each
// block of the track goes to the body through the same lerBloco as the indexed path.
// STOPS when a Cluster starts after `tLim` (end of the media window),
// keeping the cursor to resume from there. Returns 1 when the chunk finished,
// 3 when it stopped at the window (or a track switch interrupted it), 0 if the network
// failed, -2 on a short response.
// By the index: the block at offset `rel` of the data of Cluster `pos` already came via
// another point's CueRelativePosition. Reading the whole Cluster does not repeat it.
static int relJaColhido(const Fio *f, long pos, long rel) {
  int k;
  if (f->varredura) return 0;
  for (k = 0; k < f->nPontos; k++)
    if (f->pontos[k].cluster == pos && f->pontos[k].rel == rel && f->pontos[k].colhido == 1) return 1;
  return 0;
}

static int varrerTrecho(Fio *f, int i, double tLim) {
  // The window LIVES in the Thread: the next chunk usually starts inside it
  // (tail of the previous Range), and a local window per chunk wasted that.
  Janela *wp = &f->jan;
  long ini = f->pontos[i].cursor > 0 ? f->pontos[i].cursor : f->pontos[i].cluster;
  long o = ini, fim = varreFim(f, i), t0 = agoraMs();
  unsigned long cueTempo = f->pontos[i].tempo;
  double tsIni = -1.0, tsFim = -1.0;
  int r = 3, clusters = 0, blocos = 0, terminou = 0;
  // The cursor's Cluster is already known and is still outside the window: nothing to
  // do, and no network — each idle poll cost a 512 KB window.
  if (f->pontos[i].cursor > 0 && f->pontos[i].cursorTs >= 0.0 && tLim > 0.0 &&
      f->pontos[i].cursorTs > tLim) return 3;
  while (fim <= 0 || o < fim) {
    const unsigned char *p; long disp, tam, dados, clFim; int ui = 0, ut = 0, g;
    unsigned long id; ClCache cl;
    if (!minhaVez(f)) goto sair;
    // No-Cues mode: what was already read (before a jump) is skipped.
    if (f->varreInteira && f->nCob) {
      const Cob *c = cobQueContem(f, o);
      if (c) {
        if (tsIni >= 0.0) cobAdicionar(f, ini, o, tsIni, tsFim);
        ini = o = c->b1; tsIni = tsFim = c->t1; f->varreTs = c->t1;
        if (c->t1 > tLim) goto sair;
        continue;
      }
    }
    g = garantir(f, wp, o, 16, fim, &p, &disp);
    if (g == 2) break;
    if (g != 1) { r = g; goto sair; }
    id = lerId(p, disp, &ui);
    if (!id) break;
    tam = lerTam(p + ui, disp - ui, &ut);
    if (tam == -1) break;
    if (id != ID_CLUSTER) {
      // By the index (colherCluster) the CueClusterPosition MUST be a
      // Cluster; anything else there is a wrong index, and walking from there until one is found
      // would read the file.
      if (!f->varredura) { f->trechoSemCluster = 1; break; }
      if (tam == -2) break;             // unknown size outside a Cluster: no way to skip
      o += ui + ut + tam; continue;
    }
    dados = o + ui + ut;
    clFim = tam == -2 ? fim : dados + tam;
    if (fim > 0 && (clFim <= 0 || clFim > fim)) clFim = fim;
    cl.pos = o; cl.hdr = ui + ut; cl.ts = 0; cl.temTs = 0;
    // The Timestamp is the first child: decides HERE whether the Cluster is still in the
    // window. Outside it, the cursor stays at the start of the Cluster and the thread sleeps.
    { long ctam2, cab2; int cui2 = 0, cut2 = 0;
      g = garantir(f, wp, dados, 16, clFim > 0 ? clFim : fim, &p, &disp);
      if (g == 1 && lerId(p, disp, &cui2) == ID_TIMESTAMP) {
        ctam2 = lerTam(p + cui2, disp - cui2, &cut2); cab2 = cui2 + cut2;
        if (ctam2 > 0 && ctam2 <= 8 && garantir(f, wp, dados, cab2 + ctam2, clFim > 0 ? clFim : fim, &p, &disp) == 1) {
          double ts = segundosDe(f, lerUint(p + cab2, ctam2));
          if (tLim > 0.0 && ts > tLim) {
            f->pontos[i].cursor = cl.pos; f->pontos[i].cursorTs = ts;
            goto sair;
          }
          f->varreTs = ts;
          if (tsIni < 0.0) tsIni = ts;
          tsFim = ts;
        }
      } else if (g != 1 && g != 2) { r = g; goto sair; } }
    clusters++;
    o = dados;
    while (clFim <= 0 || o < clFim) {
      long ctam, cfim, cab; int cui = 0, cut = 0; unsigned long cid;
      long lim = clFim > 0 ? clFim : fim;
      if (!minhaVez(f)) goto sair;
      g = garantir(f, wp, o, 16, lim, &p, &disp);
      if (g == 2) { o = clFim > 0 ? clFim : o; if (clFim <= 0) fim = o; break; }
      if (g != 1) { r = g; goto sair; }
      cid = lerId(p, disp, &cui);
      if (!cid) { o = clFim > 0 ? clFim : o; if (clFim <= 0) fim = o; break; }
      ctam = lerTam(p + cui, disp - cui, &cut);
      if (ctam < 0) { o = clFim > 0 ? clFim : o; if (clFim <= 0) fim = o; break; }
      cab = cui + cut; cfim = o + cab + ctam;
      if (cid == ID_TIMESTAMP && ctam > 0 && ctam <= 8) {
        g = garantir(f, wp, o, cab + ctam, lim, &p, &disp);
        if (g == 1) {
          double ts;
          cl.ts = lerUint(p + cab, ctam); cl.temTs = 1;
          // CRC32/Void may precede Timestamp (ffmpeg -live). The first child's
          // probe does not see it; we still need to respect the window.
          ts = segundosDe(f, cl.ts);
          if (f->varreInteira && tsIni < 0.0) {
            if (tLim > 0.0 && ts > tLim) {
              f->pontos[i].cursor = cl.pos; f->pontos[i].cursorTs = ts;
              goto sair;
            }
            f->varreTs = ts;
            tsIni = tsFim = ts;
          }
        }
        else if (g != 2) { r = g; goto sair; }
      } else if ((cid == ID_SIMPLEBLOCK || cid == ID_BLOCKGROUP) && ctam > 0) {
        // Only the block header decides whether it is the track's; the video payload
        // stays where it is.
        long peek = cab + ctam; if (peek > 40) peek = 40;
        g = garantir(f, wp, o, peek, lim, &p, &disp);
        if (g == 1 && ctam <= MKVASS_VARRE_BLOCO && blocoDaFaixa(f, p, disp) &&
            !relJaColhido(f, cl.pos, o - dados)) {
          g = garantir(f, wp, o, cab + ctam, lim, &p, &disp);
          if (g == 1) {
            if (lerBloco(f, p, cab + ctam, &cl, cueTempo) > 0) blocos++;
            // The first line goes right away; the following ones at MKVASS_ENTREGA_MS's pace.
            if (f->sujo && (!f->primeiraFala || agoraMs() - f->ultEntrega >= MKVASS_ENTREGA_MS))
              entregar(f);
          } else if (g != 2) { r = g; goto sair; }
        } else if (g != 1 && g != 2) { r = g; goto sair; }
      }
      o = cfim;
    }
    // Whole Cluster read: the cursor advances (the point resumes from here if it stops).
    f->pontos[i].cursor = o; f->pontos[i].cursorTs = -1.0;
    if (f->varreInteira && tsIni >= 0.0) {
      // A file without Cues may be hours long. Publishing the coverage
      // per Cluster lets the overlay take over the already-scanned scene, without waiting
      // for the end of the file or hiding lines that are still on the network.
      cobAdicionar(f, ini, o, tsIni, tsFim);
      ini = o; tsIni = tsFim = -1.0;
      if (f->sujo) entregar(f);
      publicarCoberturaSeAtual(f);
    }
    if (!f->varreEncadeia) break;
  }
  // End of the chunk. In the no-Cues mode it only counts as finished if the coverage
  // is continuous from the first Cluster to the Segment's end (no jump gaps).
  if (f->varreInteira) {
    if (tsIni >= 0.0) cobAdicionar(f, ini, o, tsIni, tsFim);
    tsIni = -1.0;
    f->pontos[i].cursor = fim > 0 ? fim : o;
    terminou = cobCompleta(f);
  } else terminou = 1;
  r = terminou ? 1 : 3;
sair:
    if (f->varreInteira && tsIni >= 0.0) cobAdicionar(f, ini, o, tsIni, tsFim);
  if (terminou) {
    f->pontos[i].colhido = 1; f->nColhidos++;
    if (f->nColhidos <= 3 || blocos)
      printf("[mkvass] trecho %d/%d varrido: %d Cluster(s), %d bloco(s) da faixa, %ld ms\n",
             i + 1, f->nPontos, clusters, blocos, agoraMs() - t0);
  }
  return r;
}

// Next scan chunk INSIDE the window: the Cluster that contains the
// playhead always counts; then those that start up to `janela` s ahead; behind,
// only up to MKVASS_VARRE_ATRAS_SEG. Outside that: -1, and the thread sleeps. It is this that
// keeps the scan from downloading the whole file.
static int proximoVarre(const Fio *f, double pos) {
  int i, ult = -1;
  for (i = 0; i < f->nPontos; i++) {
    if (segundosDe(f, f->pontos[i].tempo) <= pos) ult = i; else break;
  }
  for (i = 0; i < f->nPontos; i++) {
    double t = segundosDe(f, f->pontos[i].tempo);
    if (f->pontos[i].colhido) continue;
    if (t > pos + MKVASS_VARRE_JANELA_SEG) break;
    if (i != ult && t < pos - MKVASS_VARRE_ATRAS_SEG) continue;
    return i;
  }
  return -1;
}

static void dormir(Fio *f, long ms) {
  pthread_mutex_lock(&S.trava);
  if (f->g == S.geracao && !S.parar) {
    struct timespec rt; clock_gettime(CLOCK_REALTIME, &rt);
    rt.tv_nsec += ms * 1000000L;
    while (rt.tv_nsec >= 1000000000L) { rt.tv_sec++; rt.tv_nsec -= 1000000000L; }
    pthread_cond_timedwait(&S.sinal, &S.trava, &rt);
  }
  pthread_mutex_unlock(&S.trava);
}

// --- pre-busca: adocao ------------------------------------------------------------

static void prebuscaFase(Fio *f, int fase) {
  pthread_mutex_lock(&S.trava);
  if (f->g == S.geracao) S.nColhidos = f->nColhidos;   // the player logs what arrived
  if (f->g == S.geracao && S.prebuscaFase) S.prebuscaFase = fase;
  pthread_mutex_unlock(&S.trava);
}

// faixas.c requested this same track (mkvass_iniciar_ordinal with the url and the
// prefetch's ordinal): the thread starts delivering the subtitle of this generation, with
// what it already harvested, without requesting anything again.
static void verAdocao(Fio *f) {
  int adotou = 0;
  if (!f->prebusca) return;
  pthread_mutex_lock(&S.trava);
  if (f->g == S.geracao && !S.parar && S.adotar) {
    f->prebusca = 0; f->legG = S.adotarLegG;
    f->herdar = 0; f->segurar = 0; f->entregas = 0;
    S.adotar = 0; S.prebusca = 0;
    if (S.prebuscaFase == 1) S.prebuscaFase = 2;
    adotou = 1;
  }
  pthread_mutex_unlock(&S.trava);
  if (!adotou) return;
  printf("[mkvass] pre-busca ADOTADA (ordinal %d): %d/%d blocos ja colhidos, %zu bytes de corpo, "
         "%ld ms desde a pre-busca\n", f->ordinal, f->nColhidos, f->nPontos, f->corpoTam, agoraMs() - f->t0);
  fflush(stdout);
  // "Since the choice" now counts from the adoption: it is what the person sees.
  f->t0 = agoraMs();
  if (f->corpo && f->corpoTam) f->sujo = 1;
}

// The prefetch reached the end of what it had to read before the video: releases the player
// (phase 2) and SLEEPS without touching the network until adopted (1) or switched/stopped (0).
static int esperarAdocao(Fio *f) {
  prebuscaFase(f, 2);
  while (minhaVez(f)) {
    verAdocao(f);
    if (!f->prebusca) return 1;
    dormir(f, 250);
  }
  return 0;
}

// The SCAN loop (separate from the indexed loop on purpose: that one harvests
// the whole track in the background because each line costs 1 KB; this one NEVER
// leaves the window because each second costs a second of video).
//   - only chunks in [pos - atras, pos + janela]; seek -> the window changes and the
//     next chunk is the new position's (in the no-Cues mode, a bitrate jump);
//   - PAUSES while the video buffer ahead < MKVASS_VARRE_FOLGA_SEG
//     (the player reports via mkvass_folga; without information it does not pause);
//   - one line per minute with the bytes scanned.
// Returns 1 when it closed COMPLETE; 0 when it left (stop, switch, network).
static int varrerLaco(Fio *f) {
  long ultLog = agoraMs(), bytesMarca, pausas = 0;
  int pausado = 0;
  pthread_mutex_lock(&S.trava); bytesMarca = S.bytes; pthread_mutex_unlock(&S.trava);
  while (minhaVez(f)) {
    double pos, folga; int i, ocioso = 0;
    verAdocao(f);
    pthread_mutex_lock(&S.trava);
    pos = S.pos; folga = S.folga; S.nColhidos = f->nColhidos;
    pthread_mutex_unlock(&S.trava);
    avancarFontes(f, 0);
    if (folga >= 0.0 && folga < MKVASS_VARRE_FOLGA_SEG) {
      if (!pausado) {
        pausado = 1; pausas++;
        printf("[mkvass] varredura PAUSADA: buffer de video %.0f s a frente (< %.0f s)\n",
               folga, MKVASS_VARRE_FOLGA_SEG);
        fflush(stdout);
      }
      ocioso = 1;
    } else {
      if (pausado) {
        pausado = 0;
        printf("[mkvass] varredura retomada: buffer de video %.0f s a frente\n", folga);
        fflush(stdout);
      }
      if (f->varreInteira) posicionarVarredura(f, pos);
      i = proximoVarre(f, pos);
      // Prefetch: the window ahead of where the video will start has already been read.
      if (f->prebusca && (i < 0 || (f->pontos[i].cursorTs >= 0.0 &&
                                    f->pontos[i].cursorTs > pos + MKVASS_PREBUSCA_SEG))) {
        entregar(f);
        printf("[mkvass] pre-busca pronta (varredura): cursor %.0f s, %ld ms\n", f->varreTs, agoraMs() - f->t0);
        fflush(stdout);
        if (!esperarAdocao(f)) return 0;
        entregar(f);
        continue;
      }
      if (i < 0) ocioso = 1;
      else if (f->pontos[i].cursor > 0 && f->pontos[i].cursorTs >= 0.0 &&
               f->pontos[i].cursorTs > pos + MKVASS_VARRE_JANELA_SEG) ocioso = 1;
      else {
        int r;
        f->posRef = pos;
        r = varrerTrecho(f, i, pos + (f->prebusca ? MKVASS_PREBUSCA_SEG : MKVASS_VARRE_JANELA_SEG));
        if (r == -2) {
          if (definirEstadoSeAtual(f, MKVASS_NOGO_REDE)) {
            printf("[mkvass] Range curto na varredura: desistindo\n"); fflush(stdout);
          }
          return 0;
        }
        if (r == 0) {
          if (f->restoRecusado) {
            if (definirEstadoSeAtual(f, MKVASS_NOGO_RESTO)) {
              printf("[mkvass] varredura: o servidor recusou o resto (HTTP %d, curl %d, %s)\n",
                     f->ultSt, f->ultErro, momentoVideo());
              fflush(stdout);
            }
            return 0;
          }
          if (f->falhas >= MKVASS_FALHAS_MAX) {
            if (definirEstadoSeAtual(f, f->definitivo ? MKVASS_NOGO_HTTP : MKVASS_NOGO_REDE)) {
              printf("[mkvass] %d Ranges falhados seguidos na varredura: parando esta tentativa "
                     "(HTTP %d, curl %d)\n", f->falhas, f->ultSt, f->ultErro);
              fflush(stdout);
            }
            return 0;
          }
          recuar(f);
        }
        if (r == 3) ocioso = 1;
      }
    }
    if (f->sujo && (!f->primeiraFala || ocioso || agoraMs() - f->ultEntrega >= MKVASS_ENTREGA_MS))
      entregar(f);
    publicarCoberturaSeAtual(f);
    if (agoraMs() - ultLog >= 60000L) {
      long bytes;
      pthread_mutex_lock(&S.trava); bytes = S.bytes; pthread_mutex_unlock(&S.trava);
      printf("[mkvass] varredura: %ld KB no ultimo minuto, cursor %.0f s, playhead %.0f s, "
             "buffer %.0f s, %d/%d trechos, pausas %ld\n",
             (bytes - bytesMarca) / 1024, f->varreTs, pos, folga, f->nColhidos, f->nPontos, pausas);
      fflush(stdout);
      bytesMarca = bytes; ultLog = agoraMs();
    }
    if (f->nColhidos >= f->nPontos) {
      if (f->prebusca && !esperarAdocao(f)) return 0;
      if (avancarFontes(f, 2)) entregar(f);
      buscarFontesAdiadas(f);
      entregar(f);
      gravarSidecar(f, 1, 0);
      pthread_mutex_lock(&S.trava);
      if (f->g == S.geracao) S.nColhidos = f->nColhidos;
      pthread_mutex_unlock(&S.trava);
      if (!definirEstadoSeAtual(f, MKVASS_COMPLETO)) return 0;
      printf("[mkvass] varredura completa: %d trecho(s), %ld Ranges, %ld ms desde a escolha (pausas %ld)\n",
             f->nPontos, S.pedidos, agoraMs() - f->t0, pausas);
      fflush(stdout);
      return 1;
    }
    if (ocioso) { if (!pausado) buscarFontesAdiadas(f); dormir(f, 250); }
  }
  return 0;
}

// A point without a useful position (rel = -1): reads the WHOLE Cluster of
// CueClusterPosition — through the same reader as the scan, which skips video payload larger
// than the window without downloading it — and pulls every block of the track out of it. One Cluster,
// not the scan's chain of Clusters. Every pending point of the same
// Cluster goes out together. Returns like colherGrupo.
static int colherCluster(Fio *f, int i) {
  int k, r;
  f->trechoSemCluster = 0;
  r = varrerTrecho(f, i, 0.0);
  if (r == 3) return 1;                 // track switch midway: the loop sees it
  if (r != 1) return r;
  if (f->trechoSemCluster) {
    // The index did not point to a Cluster: insisting does not help.
    f->pontos[i].colhido = 2; f->nColhidos--;
    return 1;
  }
  for (k = 0; k < f->nPontos; k++)
    if (k != i && f->pontos[k].cluster == f->pontos[i].cluster && f->pontos[k].colhido != 1) {
      f->pontos[k].colhido = 1; f->nColhidos++;
    }
  return 1;
}

// Harvests the group of points [i..j] (same Cluster, close together) in a single Range.
// Marks each one as harvested (1) or given up (2). Returns 1 if the network
// answered.
static int colherGrupo(Fio *f, int i, int j) {
  const ClCache *cl = NULL;
  long ini, n = 0, fim; unsigned char *p; int k, r;
  // In the scan, varrerLaco is what harvests; this path is the indexed one.
  if (f->pontos[i].rel < 0) return colherCluster(f, i);
  cl = clusterVisto(f, f->pontos[i].cluster);
  // The prefetch requested the guess before another group taught this Cluster's
  // header: uses what already came instead of requesting another Range.
  if (cl && temPre(f, f->pontos[i].cluster + 5 + f->pontos[i].rel,
                   7 + f->pontos[j].rel - f->pontos[i].rel + MKVASS_BLOCO)) cl = NULL;
  if (!cl) {
    r = colherPorPalpite(f, i, j);
    if (r != 2) return r;
    cl = cluster(f, f->pontos[i].cluster);
  }
  if (!cl) {
    // Range failed (NULL) or the cue does not point to a Cluster: in the second
    // case the index lies and insisting does not help.
    if (f->falhas) return 0;
    for (k = i; k <= j; k++) f->pontos[k].colhido = 2;
    return 1;
  }
  ini = f->pontos[i].cluster + cl->hdr + f->pontos[i].rel;
  fim = f->pontos[j].cluster + cl->hdr + f->pontos[j].rel + MKVASS_BLOCO;
  p = range(f, ini, fim - ini, &n);
  if (!p) return 0;
  // A short 206 is not an invalid block: it is a truncated response. Do not
  // turn it into "given up", since given-up ones count as complete and
  // could close a sidecar without the text. The worker converts the case into
  // NOGO_REDE after the failure policy, preserving the native fallback.
  if (n < fim - ini) { free(p); return -2; }
  r = colherDoBuffer(f, i, j, p, n, ini, cl);
  free(p);
  return r;
}

// Delivers the body to the overlay. legenda_definir_corpo REBUILDS the cue vector
// from scratch from the whole body, instead of an incremental "append" — and that is
// deliberate: the vector must stay sorted and with the greatest duration
// recomputed, and reparsing a few hundred lines costs less than a
// frame; an append would have to reimplement that inside legenda.c just for
// this caller. Delivery is per BATCH (once per loop pass), not per
// block.
//
// S's mutex stays held DURING the publication. Checking the generation, releasing the
// mutex and only then calling legenda_definir_corpo let the track switch get in
// the middle: the old thread published stale cues after the new one was already current.
// legenda_definir_corpo only takes legenda's internal lock and does not call mkvass,
// so this order does not form a cycle with the callers.
// ONLY THE FIRST delivery passes fonts and loads from scratch. The following ones are the
// same document with more events: legenda_atualizar_corpo swaps libass's track
// without erasing the frame on screen. Before, EVERY delivery (one per pass,
// every 1-2 s while harvesting) erased the subtitle, turned libass off and
// resent the fonts — the "per batch" flicker.
static int entregarCorpoSeAtual(Fio *f, const char *corpo) {
  int ok = 0;
  pthread_mutex_lock(&S.trava);
  if (f->g == S.geracao && !S.parar) {
    int i;
    if (!f->entregas && !(f->herdar && legenda_ligada_em(f->legG))) {
      // First load: only if the subtitle is still of the generation the choice
      // left. Another owner in the middle (external, another track, turned off) = this
      // body is from a track that left.
      if (legenda_geracao() == f->legG) {
        unsigned g;
        assrender_limpar_fontes();
        for (i = 0; i < f->nFontes; i++)
          assrender_adicionar_fonte(f->fontes[i].nome, f->fontes[i].dados,
                                    (size_t)f->fontes[i].tam);
        g = legenda_definir_corpo_se(corpo, f->legG);
        if (g) { f->legG = g; ok = 1; S.fontesLegG = f->nFontes ? g : 0; }
      }
    } else ok = legenda_atualizar_corpo_se(corpo, f->legG);
    if (ok) f->entregas++;
    else if (f->entregas >= 0) {
      printf("[mkvass] lote da faixa %d DESCARTADO: a legenda trocou de dono (geracao %u)\n",
             f->faixa, f->legG);
      fflush(stdout);
      f->entregas = -1000000;     // logs once; never goes back to being the first
    }
  }
  pthread_mutex_unlock(&S.trava);
  if (ok && f->nPontos > 0) {
    // Copy AFTER publishing the body: the reader must not turn the TV off for
    // blocks downloaded but not yet visible in the parser/libass.
    pthread_mutex_lock(&S.trava);
    if (f->g == S.geracao && !S.parar) {
      PontoPublicado *v = S.nPublicados == f->nPontos ? S.publicados
          : realloc(S.publicados, (size_t)f->nPontos * sizeof *v);
      if (v) {
        S.publicados = v;
        for (int i = 0; i < f->nPontos; i++) {
          v[i].tempo = segundosDe(f, f->pontos[i].tempo);
          v[i].colhido = f->pontos[i].colhido;
        }
        S.nPublicados = f->nPontos;
      }
      S.varreInteira = f->varreInteira;
      S.nCobPublicada = f->nCob;
      memcpy(S.cobPublicada, f->cob, (size_t)f->nCob * sizeof f->cob[0]);
    }
    pthread_mutex_unlock(&S.trava);
  }
  return ok;
}

// In the no-Cues file, a window may be scanned without containing any new
// line. Updates the coverage even in that case, but only after publishing the
// previous body: the TV never disappears for data that is not yet in the overlay.
static void publicarCoberturaSeAtual(Fio *f) {
  if (!f->varreInteira || f->sujo || f->entregas <= 0) return;
  pthread_mutex_lock(&S.trava);
  if (f->g == S.geracao && !S.parar) {
    S.varreInteira = 1;
    S.nCobPublicada = f->nCob;
    memcpy(S.cobPublicada, f->cob, (size_t)f->nCob * sizeof f->cob[0]);
  }
  pthread_mutex_unlock(&S.trava);
}

static int contarEventos(const Fio *f) {
  int n = 0; const char *p = f->corpo;
  if (f->textoSimples) {
    while (p && (p = strstr(p, " --> ")) != NULL) { n++; p += 5; }
    return n;
  }
  while (p && (p = strstr(p, "\nDialogue: ")) != NULL) { n++; p += 11; }
  return n;
}

static int contarDesistidos(const Fio *f);

static void entregar(Fio *f) {
  int n;
  // Unadopted prefetch: harvests, but the overlay is not yet this thread's.
  if (f->prebusca) { verAdocao(f); if (f->prebusca) return; }
  if (!f->sujo || !f->corpo) return;
  // The TV is drawing for now: only turns the overlay back on with NEW lines (see
  // mkvass_retomar_segurando). The complete track always releases.
  if (f->segurar) {
    if (f->nColhidos <= f->colhidosIni && f->nColhidos + contarDesistidos(f) < f->nPontos) return;
    f->segurar = 0;
  }
  // Orphan (the subtitle changed owner): does not even reparse. The harvest continues into the
  // sidecar, which the next choice of this track makes use of.
  if (f->entregas < 0) { f->sujo = 0; return; }
  if (!entregarCorpoSeAtual(f, f->corpo)) return;
  f->sujo = 0; f->ultEntrega = agoraMs();
  n = contarEventos(f);
  if (n > 0 && !f->primeiraFala) {
    f->primeiraFala = 1;
    printf("[mkvass] primeira entrega com fala: %d eventos, %ld ms desde a escolha (playhead %.1f s, %ld Ranges)\n",
           n, f->ultEntrega - f->t0, f->posRef, S.pedidos);
    fflush(stdout);
  }
  f->eventosEntregues = n;
}

// Restores a partial sidecar: body and bits. Returns 1 if it served.
static int restaurarParcial(Fio *f, const char *sc) {
  const char *bits = sc + strlen(MARCA_PARCIAL), *nl = strchr(bits, '\n');
  int i;
  if (!nl || (int)(nl - bits) != f->nPontos) return 0;   // indice mudou: ignora
  free(f->corpo); f->corpo = NULL; f->corpoTam = f->corpoCap = 0;
  if (!corpoAnexar(f, nl + 1, strlen(nl + 1))) return 0;
  f->nColhidos = 0;
  for (i = 0; i < f->nPontos; i++) {
    f->pontos[i].colhido = bits[i] == '1' ? 1 : 0;
    if (bits[i] == '1') f->nColhidos++;
  }
  f->sujo = 1;
  return 1;
}

// Points the module gave up on (the index pointed to something that was not a
// block of this track). They count as done for the "complete".
static int contarDesistidos(const Fio *f) {
  int i, n = 0;
  for (i = 0; i < f->nPontos; i++) if (f->pontos[i].colhido == 2) n++;
  return n;
}

// Next pending point by the loop's priority (see trabalhar). -1 when
// there is none. *noJanela says whether it is in [ini, fim].
static int proximoPendente(const Fio *f, double ini, double fim, int *noJanela) {
  int i, frente = -1, atras = -1;
  double pos = ini + MKVASS_ATRAS_SEG;
  int pausa = f->folgaJan >= 0.0 && f->folgaJan < MKVASS_VARRE_FOLGA_SEG;
  *noJanela = 0;
  for (i = 0; i < f->nPontos; i++) {
    double t;
    if (f->pontos[i].colhido) continue;
    t = segundosDe(f, f->pontos[i].tempo);
    // Whole-Cluster point (rel = -1): costs a Cluster of VIDEO in
    // bytes, so it follows the scan's rules — only in the media window and
    // with buffer slack. The rest of the track continues in the background.
    if (f->pontos[i].rel < 0 &&
        (pausa || t > pos + MKVASS_VARRE_JANELA_SEG || t < pos - MKVASS_VARRE_ATRAS_SEG)) continue;
    if (t >= ini && t <= fim) { *noJanela = 1; return i; }
    if (t > fim) { if (frente < 0) frente = i; }
    else atras = i;               // the last one before ini: the closest
  }
  return frente >= 0 ? frente : atras;
}

// End of the group that starts at i: neighbors of the same Cluster less than
// MKVASS_JUNTAR apart. The SAME calculation in the loop and in the prefetch, otherwise the Range
// requested in advance does not match what colherGrupo requests.
static int grupoFim(const Fio *f, int i) {
  int j = i;
  while (j + 1 < f->nPontos && !f->pontos[j + 1].colhido &&
         f->pontos[j + 1].cluster == f->pontos[i].cluster &&
         f->pontos[j + 1].rel >= f->pontos[i].rel &&
         f->pontos[j + 1].rel - f->pontos[i].rel < MKVASS_JUNTAR) j++;
  return j;
}

// Keeps up to MKVASS_PARALELOS Ranges in flight: the next groups by the same
// loop priority (reserved with colhido = 3 only during the choice).
static void preBuscar(Fio *f, double pos) {
  int ii[MKVASS_PARALELOS], jj[MKVASS_PARALELOS], n, k, m, noAr = 0;
  for (k = 0; k < MKVASS_PREBUSCA; k++) if (f->pre[k]) noAr++;
  for (n = 0; n < MKVASS_PARALELOS; n++) {
    int noJ, i = proximoPendente(f, pos - MKVASS_ATRAS_SEG, pos + MKVASS_JANELA_SEG, &noJ);
    if (i < 0) break;
    ii[n] = i; jj[n] = grupoFim(f, i);
    for (m = ii[n]; m <= jj[n]; m++) f->pontos[m].colhido = 3;
  }
  for (k = 0; k < n; k++) for (m = ii[k]; m <= jj[k]; m++) f->pontos[m].colhido = 0;
  // A prefetch that serves none of the next groups (the playhead jumped,
  // or the group was harvested by another path) is dropped, so as not to take up a slot.
  for (m = 0; m < MKVASS_PREBUSCA; m++) {
    int serve = 0;
    if (!f->pre[m]) continue;
    for (k = 0; k < n && !serve; k++) {
      long ini, len; rangeDoGrupo(f, ii[k], jj[k], &ini, &len);
      serve = f->pre[m]->ini == ini && f->pre[m]->n == len;
    }
    if (!serve && jobPronto(f->pre[m])) { long t; Job *j = f->pre[m]; f->pre[m] = NULL; free(colherJob(f, j, &t)); noAr--; }
  }
  // `paralelos` drops to 1 on the CDN's first brake (see falhou): with no
  // prefetch at all, the thread requests one Range at a time and the server sees ONE
  // connection besides the video's. (With a prefetch of 1, the Cluster header and
  // the guess that the thread requests on its own still went out in parallel.)
  for (k = 0; k < n && f->paralelos > 1 && noAr < f->paralelos; k++) {
    long ini, len; int slot;
    rangeDoGrupo(f, ii[k], jj[k], &ini, &len);
    if (temPre(f, ini, len)) continue;
    for (slot = 0; slot < MKVASS_PREBUSCA && f->pre[slot]; slot++) {}
    if (slot >= MKVASS_PREBUSCA) break;
    f->pre[slot] = submeter(f, ini, len);
    if (f->pre[slot]) noAr++;
  }
}

// --- o fio -----------------------------------------------------------------------

static void *trabalhar(void *arg) {
  Fio *f = arg;
  char *sc;
  int r;

  // Waits for the previous thread to die: the two would write the same sidecar and
  // deliver bodies to the overlay out of order.
  pthread_mutex_lock(&S.trava);
  while (S.vivos > 1 && f->g == S.geracao) pthread_cond_wait(&S.sinal, &S.trava);
  pthread_mutex_unlock(&S.trava);
  if (!minhaVez(f)) goto fim;

  // Prefetch: the track is only known after the header, and the sidecar's name
  // depends on it — the check comes further down.
  sc = NULL;
  if (!f->prebusca) {
    nomeSidecar(f->url, f->faixa, f->sidecar, sizeof f->sidecar);
    snprintf(f->sidecarFontes, sizeof f->sidecarFontes, "%s.fonts", f->sidecar);
    sc = dados_ler(f->sidecar);
  }
  if (sc && !strncmp(sc, MARCA_COMPLETO, strlen(MARCA_COMPLETO))) {
    // Events and attachments use separate versions/proofs. A body marker
    // without a matching fonts cache cannot become a complete cache.
    if (lerFontesSidecar(f)) {
      if (!entregarCorpoSeAtual(f, sc + strlen(MARCA_COMPLETO))) { free(sc); goto fim; }
      if (!definirEstadoSeAtual(f, MKVASS_COMPLETO)) { free(sc); goto fim; }
      printf("[mkvass] sidecar completo %s: sem rede\n", f->sidecar);
      fflush(stdout);
      free(sc);
      goto fim;
    }
  }

  // New attempt at the same url: the final address the previous one read.
  pthread_mutex_lock(&S.trava);
  if (f->g == S.geracao && S.urlFinal[0] && strcmp(S.urlFinal, f->url)) {
    snprintf(f->url, sizeof f->url, "%s", S.urlFinal);
    f->finalVisto = 1;
  }
  pthread_mutex_unlock(&S.trava);
  if (f->finalVisto) {
    char a[120], b[120];
    printf("[mkvass] url final reaproveitada: %s -> %s\n",
           rede_url_publica(f->urlOrig, a, sizeof a), rede_url_publica(f->url, b, sizeof b));
    fflush(stdout);
  }

  r = lerCabecalho(f);
  if (!r && f->prebusca) {
    // The track chosen in the header: now the sidecar has a name — the SAME one that
    // faixas.c's request by ordinal would use (the requested url is -ordinal-1).
    // Complete: nothing more to read; just wait for the adoption and deliver.
    char *c;
    nomeSidecar(f->urlOrig, -f->ordinal - 1, f->sidecar, sizeof f->sidecar);
    snprintf(f->sidecarFontes, sizeof f->sidecarFontes, "%s.fonts", f->sidecar);
    pthread_mutex_lock(&S.trava);
    if (f->g == S.geracao) S.prebuscaOrdinal = f->ordinal;
    // Where the player will start: the prefetched window starts there.
    if (f->g == S.geracao && f->fracIni > 0.0 && f->varreDur > 1.0) S.pos = f->fracIni * f->varreDur;
    pthread_mutex_unlock(&S.trava);
    c = dados_ler(f->sidecar);
    if (c && !strncmp(c, MARCA_COMPLETO, strlen(MARCA_COMPLETO)) && lerFontesSidecar(f)) {
      printf("[mkvass] pre-busca: sidecar completo %s, sem mais rede\n", f->sidecar);
      fflush(stdout);
      if (!esperarAdocao(f) || !entregarCorpoSeAtual(f, c + strlen(MARCA_COMPLETO)) ||
          !definirEstadoSeAtual(f, MKVASS_COMPLETO)) { free(c); goto fim; }
      free(c);
      goto fim;
    }
    sc = c;
  }
  if (!r) r = lerCues(f);
  // Network that failed with a definitive refusal: it is the code that goes to the sheet.
  if (r == MKVASS_NOGO_REDE && f->definitivo) r = MKVASS_NOGO_HTTP;
  if (r == MKVASS_NOGO_REDE && f->restoRecusado) r = MKVASS_NOGO_RESTO;
  // A prefetch that has nothing to harvest (no subtitle in the language, track not
  // ASS, not MKV) or that failed: it is nobody's no-go — faixas.c has not yet
  // chosen anything. Goes back to idle; the real choice starts from scratch.
  if (r && f->prebusca) {
    printf("[mkvass] pre-busca sem colheita: %s (HTTP %d, curl %d, %ld ms)\n",
           r == MKVASS_NOGO_NAO_MKV ? "nao e MKV" : r == MKVASS_NOGO_FAIXA ? "nenhuma faixa de texto compativel"
           : r == MKVASS_NOGO_RESTO ? "o servidor recusou o resto" : "rede ou indice",
           f->ultSt, f->ultErro, agoraMs() - f->t0);
    fflush(stdout);
    definirEstadoSeAtual(f, MKVASS_OCIOSO);
    free(sc);
    goto fim;
  }
  if (r) {
    if (!definirEstadoSeAtual(f, r)) { free(sc); goto fim; }
    printf("[mkvass] no-go %d (faixa %d): %s (HTTP %d, curl %d)\n", r, f->faixa,
           r == MKVASS_NOGO_NAO_MKV ? "nao e MKV" :
           r == MKVASS_NOGO_SEM_RANGE ? "servidor sem Range" :
           r == MKVASS_NOGO_FAIXA ? "codec de legenda incompatível" :
           r == MKVASS_NOGO_SEM_INDICE ? "sem CuePoint da faixa" :
           r == MKVASS_NOGO_SEM_REL ? "sem CueRelativePosition" :
           r == MKVASS_NOGO_HTTP ? "servidor recusou" :
           r == MKVASS_NOGO_RESTO ? "servidor recusou o resto" : "rede", f->ultSt, f->ultErro);
    fflush(stdout);
    free(sc);
    goto fim;
  }
  pthread_mutex_lock(&S.trava);
  if (f->g != S.geracao || S.parar) { pthread_mutex_unlock(&S.trava); free(sc); goto fim; }
  S.nPontos = f->nPontos; S.varredura = f->varredura;
  pthread_mutex_unlock(&S.trava);
  if (f->varredura) {
    // The line that separates the #92 hypotheses in the log of someone with no index:
    // the app did NOT hand the track to the TV, it is scanning.
    // No ';' inside the format: the i18n scan walks backwards to the previous
    // ';' to find the printf, and a ';' in the text left it without context.
    printf("[mkvass] faixa %d: o indice nao aponta os blocos desta faixa — VARREDURA de %d trecho(s) "
           "(lista=%s, baixa os Clusters e nao so as falas, Segment ate %ld)\n",
           f->faixa, f->nPontos, f->varreEncadeia ? "cues-do-video" : "cues-da-faixa", f->segFim);
    fflush(stdout);
  }

  if (sc && !strncmp(sc, MARCA_PARCIAL, strlen(MARCA_PARCIAL)) && restaurarParcial(f, sc))
    printf("[mkvass] sidecar parcial: %d/%d blocos ja colhidos\n", f->nColhidos, f->nPontos);
  f->colhidosIni = f->nColhidos;
  free(sc);
  printf("[mkvass] faixa %d: %d blocos indexados, escala %lu ns, cabecalho %zu bytes "
         "(%ld ms desde a escolha, %ld Ranges, medio %ld ms, max %ld; fontes=%d)\n",
         f->faixa, f->nPontos, f->escala, f->corpoTam, agoraMs() - f->t0, f->redeN,
         f->redeN ? f->redeMs / f->redeN : 0, f->redeMaxMs,
         // fonts: 1 requested from the pool (background), 3 read/no attachment, 0 nothing
         f->fontesPasso ? f->fontesPasso : f->fontesCompletas ? 3 : 0);
  fflush(stdout);
  entregar(f);
  if (!definirEstadoSeAtual(f, MKVASS_COLHENDO)) goto fim;

  // VARREDURA: laco proprio, preso a janela (ver varrerLaco).
  if (f->varredura) { if (varrerLaco(f)) goto fim; goto sair; }

  // The loop. Each choice takes the next pending point in this order: the window
  // [pos - atras, pos + janela] in time order; then the rest AHEAD; lastly
  // what was left behind, from the closest to the farthest. That way the whole
  // track arrives in the background (and the sidecar closes complete), but the next scene's
  // line is always first in the queue. Before, only the window was
  // harvested, and the thread slept when it ended.
  { int janelaCheia = 0; double janelaDe = -1;
  while (minhaVez(f)) {
    double pos, ini, fim; int i, feitos = 0, colheuAlgo = 0;
    verAdocao(f);
    pthread_mutex_lock(&S.trava);
    if (f->g != S.geracao || S.parar) { pthread_mutex_unlock(&S.trava); goto sair; }
    pos = S.pos; S.nColhidos = f->nColhidos; f->folgaJan = S.folga;
    pthread_mutex_unlock(&S.trava);
    while (feitos < MKVASS_RANGES_POR_SEG && minhaVez(f)) {
      double t; int j, noJanela;
      ini = pos - MKVASS_ATRAS_SEG;
      fim = pos + (f->prebusca ? MKVASS_PREBUSCA_SEG : MKVASS_JANELA_SEG);
      i = proximoPendente(f, ini, fim, &noJanela);
      // Prefetch: the first minutes' window is harvested. Releases the video
      // and waits for the adoption without network; the rest of the track comes later, adopted.
      if (f->prebusca && (i < 0 || !noJanela)) {
        printf("[mkvass] pre-busca pronta: janela %.0f-%.0f s, %d/%d blocos, %ld Ranges, %ld ms "
               "(fontes: %s)\n", ini, fim, f->nColhidos, f->nPontos, f->redeN, agoraMs() - f->t0,
               f->fontesCompletas ? "lidas" : f->fontesFalharam ? "indisponiveis"
               : f->fontesPasso >= 4 ? "adiadas" : "a caminho");
        fflush(stdout);
        if (!esperarAdocao(f)) goto sair;
        entregar(f);
        break;
      }
      if (i < 0) break;
      if (!noJanela && (!janelaCheia || janelaDe != pos)) {
        janelaCheia = 1; janelaDe = pos;
        printf("[mkvass] janela %.0f-%.0f s colhida: %ld ms desde a escolha, %d/%d blocos, %ld Ranges "
               "(medio %ld ms, max %ld), palpites %d (falhos %d), tarde %d, antes do playhead %d\n",
               ini, fim, agoraMs() - f->t0, f->nColhidos, f->nPontos, S.pedidos,
               f->redeN ? f->redeMs / f->redeN : 0, f->redeMaxMs,
               f->palpites, f->palpitesFalhos, f->atrasados, f->perdidos);
        fflush(stdout);
        // Window harvested: the deferred fonts (a single connection) come before the
        // rest of the track, which is truly background.
        if (buscarFontesAdiadas(f)) entregar(f);
      }
      t = segundosDe(f, f->pontos[i].tempo);
      // Merges the neighbors of the same Cluster that fit in MKVASS_JUNTAR.
      j = grupoFim(f, i);
      // The next groups already go to the pool while this one is read.
      preBuscar(f, pos);
      avancarFontes(f, 0);
      f->posRef = pos;
      { int colheu = colherGrupo(f, i, j);
      if (colheu == -2) {
        if (definirEstadoSeAtual(f, MKVASS_NOGO_REDE)) {
          printf("[mkvass] Range curto: desistindo sem completar a faixa\n");
          fflush(stdout);
        }
        goto sair;
      }
      if (!colheu) {
        if (f->restoRecusado) {
          if (definirEstadoSeAtual(f, MKVASS_NOGO_RESTO)) {
            printf("[mkvass] o servidor recusou o resto: parando esta tentativa (HTTP %d, curl %d, %s)\n",
                   f->ultSt, f->ultErro, momentoVideo());
            fflush(stdout);
          }
          goto sair;
        }
        if (f->falhas >= MKVASS_FALHAS_MAX) {
          if (definirEstadoSeAtual(f, f->definitivo ? MKVASS_NOGO_HTTP : MKVASS_NOGO_REDE)) {
            printf("[mkvass] %d Ranges falhados seguidos: parando esta tentativa (HTTP %d, curl %d)\n",
                   f->falhas, f->ultSt, f->ultErro);
            fflush(stdout);
          }
          goto sair;
        }
        recuar(f);
      } else colheuAlgo = 1;
      }
      feitos++;
      // Line from the current scene: to the overlay right away, without waiting for the pass.
      if (t < pos + MKVASS_URGENTE_SEG || agoraMs() - f->ultEntrega >= MKVASS_ENTREGA_MS)
        entregar(f);
      // The playhead may have jumped (seek) during the Range: reprioritizes.
      pthread_mutex_lock(&S.trava);
      pos = S.pos;
      pthread_mutex_unlock(&S.trava);
    }
    entregar(f);
    pthread_mutex_lock(&S.trava);
    if (f->g != S.geracao || S.parar) { pthread_mutex_unlock(&S.trava); goto sair; }
    S.nColhidos = f->nColhidos;
    pthread_mutex_unlock(&S.trava);
    if (f->nColhidos + contarDesistidos(f) >= f->nPontos) {
      soltarPrebusca(f);
      // Whole track harvested still in the prefetch (short episode, good network):
      // waits for the adoption before closing, otherwise the thread would die with everything and
      // faixas.c would start another from scratch.
      if (f->prebusca && !esperarAdocao(f)) goto sair;
      // The complete sidecar requires the fonts: waits for their request.
      if (avancarFontes(f, 2)) entregar(f);
      if (buscarFontesAdiadas(f)) entregar(f);
      // Everything the index had. Given-up ones (2) count as done: the
      // index pointed to something that was not a block of this track.
      gravarSidecar(f, 1, 0);
      if (!definirEstadoSeAtual(f, MKVASS_COMPLETO)) goto fim;
      printf("[mkvass] completo: %d/%d blocos, %ld Ranges, %ld ms desde a escolha "
             "(palpites %d, falhos %d; tarde %d, antes do playhead %d)\n",
             f->nColhidos, f->nPontos, S.pedidos, agoraMs() - f->t0,
             f->palpites, f->palpitesFalhos, f->atrasados, f->perdidos);
      fflush(stdout);
      goto fim;
    }
    if (!feitos || !colheuAlgo) {
      // Idle with the window harvested: it is time for the deferred fonts.
      if (!feitos && buscarFontesAdiadas(f)) entregar(f);
      // Nothing pending that the network would return: waits for the position to move.
      pthread_mutex_lock(&S.trava);
      if (f->g == S.geracao && !S.parar) {
        // CLOCK_MONOTONIC in the cond would require pthread_condattr_setclock, which
        // webOS 4's sysroot does not guarantee; a 250 ms timeout via REALTIME
        // is off by little and the loop tolerates it.
        struct timespec rt; clock_gettime(CLOCK_REALTIME, &rt);
        rt.tv_nsec += 250L * 1000000L;
        if (rt.tv_nsec >= 1000000000L) { rt.tv_sec++; rt.tv_nsec -= 1000000000L; }
        pthread_cond_timedwait(&S.sinal, &S.trava, &rt);
      }
      pthread_mutex_unlock(&S.trava);
    }
  } }
sair:
  // Left before the end (stop, track switch, network): saves what there is so the
  // next opening does not repeat the Ranges already paid for.
  pthread_mutex_lock(&S.trava);
  if (f->g == S.geracao) S.nColhidos = f->nColhidos;
  pthread_mutex_unlock(&S.trava);
  if (f->nColhidos > 0 && mkvass_estado() != MKVASS_COMPLETO) gravarSidecar(f, 0, 1);

fim:
  soltarPrebusca(f);
  free(f->jan.p); f->jan.p = NULL;
  // The prefetch ended either way: the player no longer waits for it.
  pthread_mutex_lock(&S.trava);
  if (f->g == S.geracao) {
    if (S.prebuscaFase == 1) S.prebuscaFase = 2;
    if (f->prebusca) S.prebusca = 0;
  }
  pthread_mutex_unlock(&S.trava);
  if (f->jobFontes) { long t; free(colherJobDe(f, f->jobFontes, &t, 1)); f->jobFontes = NULL; }
  pthread_mutex_lock(&S.trava);
  S.vivos--;
  pthread_cond_broadcast(&S.sinal);
  pthread_mutex_unlock(&S.trava);
  free(f->pontos); free(f->corpo); liberarFontes(f); free(f);
  return NULL;
}

// --- API ---------------------------------------------------------------------------

// `escolher` != NULL: PREFETCH (numeroFaixa 0; the track comes out of the header).
static int iniciarFio(const char *url, int numeroFaixa, int herdar, int segurar,
                      MkvassEscolher escolher, double fracIni) {
  Fio *f; pthread_t t;
  if (!url || !*url || (numeroFaixa == 0 && !escolher)) return 0;
  // ADOPTION: faixas.c requests by ordinal the track that this url's prefetch is
  // already harvesting. No new thread: the live one starts delivering (verAdocao).
  if (!escolher && !herdar && numeroFaixa < 0) {
    int adotou = 0, col = 0, tot = 0; long ped = 0;
    pthread_mutex_lock(&S.trava);
    if (S.prebusca && S.vivos > 0 && !S.parar && S.estado < MKVASS_NOGO &&
        S.prebuscaOrdinal == -numeroFaixa - 1 && !strcmp(S.url, url)) {
      S.adotar = 1; S.adotarLegG = legenda_geracao();
      S.faixa = numeroFaixa;
      col = S.nColhidos; tot = S.nPontos; ped = S.pedidos;
      pthread_cond_broadcast(&S.sinal);
      adotou = 1;
    }
    pthread_mutex_unlock(&S.trava);
    if (adotou) {
      printf("[mkvass] ordinal %d pedido: adota a pre-busca em curso (%d/%d blocos, %ld Ranges ja feitos)\n",
             -numeroFaixa - 1, col, tot, ped);
      fflush(stdout);
      return 1;
    }
  }
  f = calloc(1, sizeof *f);
  if (!f) return 0;
  snprintf(f->url, sizeof f->url, "%s", url);
  snprintf(f->urlOrig, sizeof f->urlOrig, "%s", url);
  f->faixa = numeroFaixa;
  f->legG = legenda_geracao();
  f->herdar = herdar;
  f->segurar = segurar;
  f->t0 = agoraMs();
  f->ordinal = -1;
  f->prebusca = escolher != NULL;
  f->escolher = escolher;
  f->fracIni = fracIni > 0.0 && fracIni < 1.0 ? fracIni : 0.0;
  assrender_preaquecer();
  pthread_mutex_lock(&S.trava);
  // New attempt at the SAME url (mkvass_retomar): inherits what it taught —
  // final url, a single connection, smaller window. New choice: starts from scratch,
  // LESS the same url's final url (the prefetch already paid for the redirect;
  // paying again is one more request to the addon and the CDN).
  if (!herdar || strcmp(S.url, url)) {
    if (strcmp(S.url, url)) S.urlFinal[0] = 0;
    S.paralelos = MKVASS_PARALELOS; S.varreCh = MKVASS_VARRE_CH;
    S.ultHttp = S.ultCurl = 0;
  }
  if (strcmp(S.cabUrl, url)) { free(S.cab); S.cab = NULL; S.cabN = 0; S.cabUrl[0] = 0; }
  f->paralelos = S.paralelos > 0 ? S.paralelos : MKVASS_PARALELOS;
  // Host that already cut Range in this session (rede_corte_host): starts with ONE.
  if (rede_corte_host(url) > 0 || (S.urlFinal[0] && rede_corte_host(S.urlFinal) > 0))
    f->paralelos = 1;
  f->varreCh = S.varreCh > 0 ? S.varreCh : MKVASS_VARRE_CH;
  S.geracao++;
  f->g = S.geracao;
  snprintf(S.url, sizeof S.url, "%s", url);
  S.faixa = numeroFaixa;
  S.estado = MKVASS_PREPARANDO;
  S.parar = 0;
  S.pedidos = S.bytes = 0;
  S.nPontos = S.nColhidos = 0; S.varredura = 0; S.folga = -1.0;
  free(S.publicados); S.publicados = NULL; S.nPublicados = 0;
  S.nCobPublicada = S.varreInteira = 0;
  S.prebusca = escolher != NULL; S.prebuscaFase = escolher ? 1 : 0;
  S.prebuscaOrdinal = -1; S.adotar = 0;
  if (escolher) S.pos = 0.0;
  S.vivos++;
  pthread_cond_broadcast(&S.sinal);   // wakes the old thread so it sees the new generation
  pthread_mutex_unlock(&S.trava);
  if (pthread_create(&t, NULL, trabalhar, f) == 0) pthread_detach(t);
  else {
    pthread_mutex_lock(&S.trava);
    S.vivos--; S.estado = escolher ? MKVASS_OCIOSO : MKVASS_NOGO_REDE;
    S.prebusca = 0; S.prebuscaFase = 0;
    pthread_mutex_unlock(&S.trava);
    free(f);
    return 0;
  }
  return 1;
}

static void iniciarFaixa(const char *url, int numeroFaixa, int herdar, int segurar) {
  iniciarFio(url, numeroFaixa, herdar, segurar, NULL, 0.0);
}

void mkvass_iniciar(const char *url, int numeroFaixa) {
  if (numeroFaixa <= 0) return;
  iniciarFaixa(url, numeroFaixa, 0, 0);
}

void mkvass_iniciar_ordinal(const char *url, int ordinalFaixa) {
  if (ordinalFaixa < 0 || ordinalFaixa >= 64) return;
  iniciarFaixa(url, -ordinalFaixa - 1, 0, 0);
}

int mkvass_prebuscar(const char *url, MkvassEscolher escolher, double fracInicio) {
  if (!url || !*url || !escolher) return 0;
  printf("[mkvass] pre-busca antes do video: cabecalho, fontes, Cues e %.0f s de legenda "
         "(teto %d ms, inicio em %.0f %%)\n", MKVASS_PREBUSCA_SEG, MKVASS_PREBUSCA_MS, fracInicio * 100.0);
  fflush(stdout);
  return iniciarFio(url, 0, 0, 0, escolher, fracInicio);
}

int mkvass_prebusca_fase(void) {
  int v;
  pthread_mutex_lock(&S.trava); v = S.prebuscaFase; pthread_mutex_unlock(&S.trava);
  return v;
}

int mkvass_cabecalho(const char *url, unsigned char **buf, long *n) {
  int ok = 0;
  if (!url) return 0;
  if (buf) *buf = NULL;
  if (n) *n = 0;
  pthread_mutex_lock(&S.trava);
  if (S.cab && S.cabN > 0 && !strcmp(S.cabUrl, url)) {
    if (!buf || !n) ok = 1;          // just the "is there one?" question
    else {
      *buf = malloc((size_t)S.cabN);
      if (*buf) { memcpy(*buf, S.cab, (size_t)S.cabN); *n = S.cabN; ok = 1; }
    }
  }
  pthread_mutex_unlock(&S.trava);
  return ok;
}

void mkvass_video_aberto(int aberto) {
  pthread_mutex_lock(&S.trava); S.videoAberto = aberto ? 1 : 0; pthread_mutex_unlock(&S.trava);
}

static void retomar(int segurar) {
  char url[sizeof S.url]; int faixa;
  pthread_mutex_lock(&S.trava);
  snprintf(url, sizeof url, "%s", S.url); faixa = S.faixa;
  pthread_mutex_unlock(&S.trava);
  iniciarFaixa(url, faixa, 1, segurar);
}

void mkvass_retomar(void) { retomar(0); }
void mkvass_retomar_segurando(void) { retomar(1); }

// TRANSIENT x DEFINITIVE. Network (timeout, 5xx, CDN brake, repeated failed
// Range) and the server that returned the whole file ONCE may pass:
// backoff of 2, 5, 15, 30 and then 60 s, without limit — the TV's network that dropped for
// a minute comes back, and the app's subtitle comes back with it. The rest is the file's
// (not MKV, track not ASS, no index) or the server's (definitive HTTP refusal,
// Range refused again) and does not change by trying.
long mkvass_recuo_ms(int estado, int falhas, int recusasRange) {
  static const long recuo[] = { 2000L, 5000L, 15000L, 30000L, 60000L };
  // Rest refused: 2 s and 5 s later the CDN refused all the same (#92, v1.4.7).
  static const long longo[] = { 20000L, 30000L, 45000L, 60000L };
  const int n = (int)(sizeof recuo / sizeof recuo[0]);
  if (falhas < 0) falhas = 0;
  if (estado == MKVASS_NOGO_RESTO) return longo[falhas < 3 ? falhas : 3];
  if (falhas >= n) falhas = n - 1;
  if (estado == MKVASS_NOGO_REDE) return recuo[falhas];
  if (estado == MKVASS_NOGO_SEM_RANGE && recusasRange == 0) return recuo[falhas];
  return 0;
}

void mkvass_ultima_falha(int *http, int *curl) {
  pthread_mutex_lock(&S.trava);
  if (http) *http = S.ultHttp;
  if (curl) *curl = S.ultCurl;
  pthread_mutex_unlock(&S.trava);
}

void mkvass_passo(double posSeg) {
  pthread_mutex_lock(&S.trava);
  // Unadopted prefetch: the window is the one from where the video WILL start; the pipeline's
  // 0 before the resume would drag it to the start of the file.
  if (S.prebusca) { pthread_mutex_unlock(&S.trava); return; }
  if (S.estado == MKVASS_COLHENDO || S.estado == MKVASS_PREPARANDO) {
    // Half a second of hysteresis: waking the thread every frame for 16 ms of
    // advance does not change the window and only costs context switches.
    if (fabs(posSeg - S.pos) >= 0.5) { S.pos = posSeg; pthread_cond_broadcast(&S.sinal); }
  }
  pthread_mutex_unlock(&S.trava);
}

int mkvass_janela_pronta(double posSeg, double adianteSeg) {
  int pronto = 0;
  double inicio = posSeg - MKVASS_ATRAS_SEG;
  double fim = posSeg + (adianteSeg > 0 ? adianteSeg : 0);
  pthread_mutex_lock(&S.trava);
  if (S.estado == MKVASS_COMPLETO) pronto = 1;
  else if (S.estado == MKVASS_COLHENDO && S.varreInteira) {
    double de = inicio > 0.0 ? inicio : 0.0;
    for (int i = 0; i < S.nCobPublicada; i++) {
      const Cob *c = &S.cobPublicada[i];
      if (c->t0 <= de && c->t1 >= fim) { pronto = 1; break; }
    }
  }
  else if (S.estado == MKVASS_COLHENDO && S.nPublicados > 0) {
    pronto = 1;
    for (int i = 0; i < S.nPublicados; i++) {
      const PontoPublicado *p = &S.publicados[i];
      if (p->tempo >= inicio && p->tempo <= fim && p->colhido != 1) {
        pronto = 0;
        break;
      }
    }
  }
  pthread_mutex_unlock(&S.trava);
  if (pronto) {
    LegendaCue cue;
    int total = 0;
    legenda_falas(posSeg, 0, &cue, 1, NULL, NULL, &total);
    pronto = total > 0;
  }
  return pronto;
}

void mkvass_folga(double segundosAFrente) {
  pthread_mutex_lock(&S.trava);
  // Wakes the thread only when it crosses the pause threshold, in both directions.
  { int antes = S.folga >= 0.0 && S.folga < MKVASS_VARRE_FOLGA_SEG;
    int depois = segundosAFrente >= 0.0 && segundosAFrente < MKVASS_VARRE_FOLGA_SEG;
    S.folga = segundosAFrente;
    if (antes != depois) pthread_cond_broadcast(&S.sinal); }
  pthread_mutex_unlock(&S.trava);
}

void mkvass_parar(void) {
  pthread_mutex_lock(&S.trava);
  if (S.vivos > 0) S.parar = 1;
  S.prebusca = 0; S.adotar = 0;
  if (S.prebuscaFase == 1) S.prebuscaFase = 2;
  if (S.estado != MKVASS_COMPLETO && S.estado < MKVASS_NOGO) S.estado = MKVASS_OCIOSO;
  S.pos = 0.0;
  free(S.publicados); S.publicados = NULL; S.nPublicados = 0;
  S.nCobPublicada = S.varreInteira = 0;
  pthread_cond_broadcast(&S.sinal);
  pthread_mutex_unlock(&S.trava);
}

int mkvass_estado(void) {
  int e;
  pthread_mutex_lock(&S.trava); e = S.estado; pthread_mutex_unlock(&S.trava);
  return e;
}

int mkvass_nogo(void) { return mkvass_estado() >= MKVASS_NOGO; }

int mkvass_varredura(void) {
  int v;
  pthread_mutex_lock(&S.trava); v = S.varredura; pthread_mutex_unlock(&S.trava);
  return v;
}

int mkvass_ocupado(void) {
  int v;
  pthread_mutex_lock(&S.trava); v = S.vivos; pthread_mutex_unlock(&S.trava);
  return v > 0;
}

void mkvass_estatisticas(long *pedidos, long *bytes, int *colhidos, int *total) {
  pthread_mutex_lock(&S.trava);
  if (pedidos)  *pedidos  = S.pedidos;
  if (bytes)    *bytes    = S.bytes;
  if (colhidos) *colhidos = S.nColhidos;
  if (total)    *total    = S.nPontos;
  pthread_mutex_unlock(&S.trava);
}
