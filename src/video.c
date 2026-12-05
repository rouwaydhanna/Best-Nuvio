#include "video.h"
#include "idioma.h"
#include "linguas.h"
#include "app_id.h"
#include <SDL2/SDL.h>
#include "marco.h"
#include "mkv.h"
#include "mkvass.h"
#include "js.h"
#include "lsregistro.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <pthread.h>
#include <time.h>
#include <ctype.h>
#include <stdint.h>
#include <unistd.h>

// Names that uMS accepts in charColor, and the labels the sheet shows.
//
// OUTSIDE the device's #if: the tracks sheet draws the labels on the Mac too,
// where the rest of the module is a stub. Leaving them on the TV side broke the link of the
// development build — which is where the interface is checked.
const char *const VIDEO_LEG_CORES[VIDEO_LEG_NCORES] = {
  "white", "yellow", "green", "blue", "red", "black"
};
const char *const VIDEO_LEG_CORES_PT[VIDEO_LEG_NCORES] = {
  "Branco", "Amarelo", "Verde", "Azul", "Vermelho", "Preto"
};

static int extensaoLegenda(const char *ini, const char *fim) {
  static const char *const ext[] = { ".srt", ".vtt", ".smi", ".ass", ".ssa", ".sub" };
  size_t i;
  for (i = 0; i < sizeof ext / sizeof *ext; i++) {
    size_t n = strlen(ext[i]);
    const char *p;
    if ((size_t)(fim - ini) < n) continue;
    p = fim - n;
    { size_t k; for (k = 0; k < n; k++)
        if (tolower((unsigned char)p[k]) != ext[i][k]) break;
      if (k == n) return 1; }
  }
  return 0;
}

void video_normalizar_url_legenda(const char *url, char *dst, unsigned tam) {
  const char *q;
  size_t antes, sufixo, cabe;
  if (!dst || !tam) return;
  dst[0] = 0;
  if (!url) return;
  q = strchr(url, '?');
  if (!q) q = url + strlen(url);
  if (extensaoLegenda(url, q)) { snprintf(dst, tam, "%s", url); return; }
  antes = (size_t)(q - url); sufixo = strlen(q);
  cabe = antes + 4 + sufixo;
  if (cabe + 1 > tam) { snprintf(dst, tam, "%s", url); return; }
  memcpy(dst, url, antes);
  memcpy(dst + antes, ".srt", 4);
  memcpy(dst + antes + 4, q, sufixo + 1);
}

// ============================================================================
// FROM HERE DOWN, NOTHING COMPILES ON THE TIZEN TARGET (Emscripten).
//
// The body of this file is LS2 + dlopen + libAcbAPI + libglib, and the Samsung
// TV browser has none of those things. The problem is that ALL OF IT COMPILES
// under emcc — Emscripten's dlfcn.h brings dlopen/dlsym stubs that return
// NULL without error —, so the Tizen target fell into this branch by mistake, linked, and
// ended up with no video and not a single log line saying why. The Tizen target's body
// lives in src/video_tizen.c, on top of the AVPlay API; it is the same pattern
// src/rede.c already uses (there libcurl via dlopen became XHR).
//
// THE GUARD STARTS HERE, and not at the top of the file, on purpose: VIDEO_LEG_CORES
// and video_normalizar_url_legenda, just above, are pure code that all THREE
// targets use — the tracks sheet draws the color labels on the Mac too. Pushing
// the guard to the top would force duplicating them in video_tizen.c, and two copies
// of a table is one copy to diverge from the other.
// ============================================================================
#if !defined(__EMSCRIPTEN__) && !defined(__ANDROID__)

// Declared here because loadCompleted calls it long before it is
// defined. The Mac's clang accepts the implicit one; the ARM gcc refuses — and it is the ARM
// that is right.
static void aplicarEstilo(void);

// Declared here because loadCompleted calls it long before it is
// defined. The Mac's clang accepts the implicit one and the ARM gcc refuses — and it is the ARM
// that is right.
static void aplicarEstilo(void);


// Defined further down (next to urlAtual, which is what the thread consumes); declared
// here because the sourceInfo parse, well above, is what fires the thread.
// Same limit as Stream.url: the pipeline receives the original URL, and cutting the
// copy would make only the MKV/ASS probe fail (even after retrying).
static char  urlAtual[4096];
const char *video_url_atual(void) { return urlAtual; }
// Recovery of a destroyed pipeline: requested by luna's response thread and
// executed on the main thread (video_bombear), because reloading from inside the
// event handler re-enters the same path that just failed.
static int    recuperando;
static double retomarEm;
// Position to apply as soon as the load finishes. A seek before loadCompleted is
// sent to a pipeline that doesn't exist yet and vanishes without error.
static double posAoCarregar;
// TRACKS to restore after a pipeline drop. Without this the video came back
// with ANOTHER audio — the new pipeline always starts on track 0, and the owner, who
// had chosen his own, saw the choice undone by itself. `-1` = nothing
// to restore.
static int   audioAoCarregar = -1, legAoCarregar = -1;
// Defined well below; used in reading the sourceInfo to apply the preferred audio
// language as soon as the tracks appear.
void video_escolher_audio(int i);
static char  legUrlAoCarregar[1024];
// URL of the EXTERNAL subtitle in use. legAtual doesn't represent it: whoever chooses a
// subtitle from OpenSubtitles touches no track of the file, only points
// setSubtitleSource. Without keeping the URL, recovery brought back the earlier
// embedded subtitle, or none.
static char  legUrlAtual[1024];
// Pending advance: target and when to send it. See SEEK_REPOUSO_MS.
static int    pausaPedida;   // 1 while the pause was requested by us
// MKV probe requested, waiting for the buffer. See the note in sourceInfo.
static int    mkvPendente;
// 1 when the source was announced as MP4. See video_definir_mp4.
static int    fonteMp4;
static double seekAlvo;
static Uint32 seekEm;
// Declared here because video_bombear calls it before the definition. The Mac's
// clang accepts the implicit one; the ARM gcc refuses — and it is the ARM that is right. Third
// time in this file.
static void seekAgora(double segundos);
static void *lerMkv(void *arg);
static pthread_t fioMkv;
static int       fioMkvVivo;
// Monotonic pipeline identity. LS2 callbacks may outlive the
// unload; without a generation, the old response may occupy the next opening's
// state and cause the correct load to be ignored.
static unsigned  sessao;

#ifdef __APPLE__
#ifdef NV_MAC_VIDEO
#include "video_mac.h"
#endif
// Without NV_MAC_VIDEO the interface tests keep the stub, with no need to
// link FFmpeg. tools/mac.sh turns on the real backend for the interactive app.
int  video_iniciar(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_iniciar();
#else
  return 0;
#endif
}
int video_iniciar_auto(void) {
#ifdef NV_MAC_VIDEO
  // The detail trailer uses the TV's back plane; on the Mac the frame is only
  // drawn in the player, so don't open invisible audio in the detail.
  return 0;
#else
  return video_iniciar();
#endif
}
int  video_registro_negado(void) { return 0; }
static char cabecalhosMac[4096];
int video_tocar(const char *u) {
  snprintf(urlAtual, sizeof urlAtual, "%s", u ? u : "");
#ifdef NV_MAC_VIDEO
  return mac_video_tocar(u, cabecalhosMac);
#else
  return 0;
#endif
}
void video_bombear(void) {
#ifdef NV_MAC_VIDEO
  mac_video_bombear();
#endif
}
void video_parar(void) {
#ifdef NV_MAC_VIDEO
  mac_video_parar();
#endif
  urlAtual[0] = 0;
}
void video_pausar(int p) {
#ifdef NV_MAC_VIDEO
  mac_video_pausar(p);
#else
  (void)p;
#endif
}
void video_volume(int pct) {
#ifdef NV_MAC_VIDEO
  mac_video_volume(pct);
#else
  (void)pct;
#endif
}
void video_buscar(double s) {
#ifdef NV_MAC_VIDEO
  mac_video_buscar(s);
#else
  (void)s;
#endif
}
void video_janela(int x,int y,int w,int h) {
#ifdef NV_MAC_VIDEO
  mac_video_janela(x,y,w,h);
#else
  (void)x;(void)y;(void)w;(void)h;
#endif
}
// Stub that was MISSING: the function existed only in the device branch, so the Mac build
// broke at link with "_video_janela_fonte, referenced from
// _aplicarAspecto". It is the mirror of the already-known trap — the Mac doesn't compile
// half the pipeline, and so doesn't validate `video.c`; here it demands the
// declaration the other half doesn't have. Every new video function needs to
// appear IN BOTH branches.
void video_janela_fonte(int sx,int sy,int sw,int sh,int dx,int dy,int dw,int dh) {
#ifdef NV_MAC_VIDEO
  mac_video_janela_fonte(sx,sy,sw,sh,dx,dy,dw,dh);
#else
  (void)sx;(void)sy;(void)sw;(void)sh;(void)dx;(void)dy;(void)dw;(void)dh;
#endif
}
void video_recorte_reaplicar(void) {}
double video_pos(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_pos();
#else
  return 0;
#endif
}
double video_duracao(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_duracao();
#else
  return 0;
#endif
}
// Without a pipeline there is no file to read chapters from: on the Mac the post-playback falls back
// to plan B of the last minutes, which is the same path as an MKV without
// chapters. Better an honest stub than an invented number.
double video_creditos(void) { return 0.0; }
double video_buffer_fim(void) { return 0; }
void video_definir_dv(int dv) { (void)dv; }
int video_tocando(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_tocando();
#else
  return 0;
#endif
}
int video_pronto(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_pronto();
#else
  return 0;
#endif
}
int video_ativo(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_ativo();
#else
  return 0;
#endif
}
int video_falhou(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_falhou();
#else
  return 0;
#endif
}
int  video_audio_nao_suportado(void) { return 0; }
int  video_terminou(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_terminou();
#else
  return 0;
#endif
}
unsigned video_bufferando_ms(void) { return 0; }
int  video_n_audio(void) { return 0; }
int  video_n_legenda(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_n_legenda();
#else
  return 0;
#endif
}
const VideoFaixa *video_audio(int i) { (void)i; return 0; }
const VideoFaixa *video_legenda(int i) {
#ifdef NV_MAC_VIDEO
  return mac_video_legenda(i);
#else
  (void)i; return 0;
#endif
}
int video_legenda_ordinal_mkv(int i) { (void)i; return -1; }
int  video_mkv_sondado(void) { return 2; }
void video_sondar_mkv_agora(void) {}
int  video_audio_atual(void) { return 0; }
int  video_legenda_atual(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_legenda_atual();
#else
  return -1;
#endif
}
void video_escolher_audio(int i) { (void)i; }
void video_escolher_legenda(int i) {
#ifdef NV_MAC_VIDEO
  mac_video_escolher_legenda(i);
#else
  (void)i;
#endif
}
int  video_legenda_nativa(char *d, int t) {
#ifdef NV_MAC_VIDEO
  return mac_video_legenda_nativa(d, t);
#else
  (void)t; if (d) d[0] = 0; return 0;
#endif
}
void video_legenda_externa(const char *u) { (void)u; }
void video_legenda_estilo(const VideoLegendaEstilo *e) { (void)e; }
void video_definir_mp4(int m) { (void)m; }
// Headers sent by the addon, passed on to FFmpeg in the interactive build.
void video_definir_cabecalhos(const char *cabs) {
  snprintf(cabecalhosMac, sizeof cabecalhosMac, "%s", cabs ? cabs : "");
}
int  video_tem_atmos(void) { return 0; }
int  video_tem_dolby_vision(void) { return 0; }
const char *video_hdr(void) { return "none"; }
int video_largura(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_largura();
#else
  return 0;
#endif
}
int video_altura(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_altura();
#else
  return 0;
#endif
}
int  video_pode_forcar_sdr(void) { return 0; }
// On the Mac there is no video plane: 1 so the aspect screen offers all the
// modes during development, which is the same as the LG does.
int  video_recorte_fonte(void) { return 1; }
void video_forcar_sdr(void) {}
void video_encerrar(void) { video_parar(); }
#else
#include <dlfcn.h>

typedef struct LSHandle LSHandle;
typedef struct LSMessage LSMessage;
typedef int (*Filtro)(LSHandle *, LSMessage *, void *);

// LSError, in luna-service2's form (include/public/luna-service2/
// lunaservice.h). There is no C header in the SDK, so the struct is repeated here — and the
// 256-byte slack remains, so the lib never writes beyond what we allocated.
//
// THE `message` FIELD IS A POINTER. Up to 1.4.1 the log printed ERRO+4 as
// text, that is, the POINTER'S BYTES: it was the `msg=<garbage>` of records
// 1720-1774, and the garbage changed on each attempt because it was the address of the
// new message. And since nobody called LSErrorFree, each refusal left that
// message allocated.
typedef struct {
  int         code;
  char       *message;
  const char *file;
  int         line;
  const char *func;
  void       *padding;
  unsigned long magic;
} NvLsErro;
static union { NvLsErro e; char folga[256]; } ERRO_U;
#define ERRO ((void *)&ERRO_U)

static int  (*lsErroIniciar)(void *);   // LSErrorInit: poe o `magic`
static void (*lsErroLiberar)(void *);   // LSErrorFree: solta a `message`

// Before EACH call that receives the LSError: releases the previous one's message and
// resets the struct as the lib expects (LSErrorInit), instead of a bare memset.
static void erroLimpar(void) {
  if (ERRO_U.e.message && lsErroLiberar) lsErroLiberar(ERRO);
  memset(&ERRO_U, 0, sizeof ERRO_U);
  if (lsErroIniciar) lsErroIniciar(ERRO);
}

static void logErroLs(const char *onde) {
  const char *nome = lsreg_nome_codigo(ERRO_U.e.code);
  printf("[video] %s: lsError code=%d (%s) msg=%.200s\n", onde, ERRO_U.e.code,
         nome ? nome : "?", ERRO_U.e.message ? ERRO_U.e.message : "(vazio)");
  fflush(stdout);
}

// Process context, ONCE, on the first refusal. The app's LS2 role matches
// by exeName (/var/palm/ls2-dev/roles/*/space.nuvio.native.legacy.json), and
// in the refused sessions of records 1720-1774 the line
// "[HLunaServiceBridge::proc]" from the start was missing and HOME was /tmp — a sign the app
// wasn't opened by the usual path. A hypothesis, not proof: this line is what
// will separate "the role vanished" from "the process isn't who the role describes".
static void logContextoLs(void) {
  char exe[256]; ssize_t n;
  const char *home = getenv("HOME"), *app = getenv("APPID");
  n = readlink("/proc/self/exe", exe, sizeof exe - 1);
  exe[n > 0 ? n : 0] = 0;
  printf("[video] contexto do registro: uid=%d exe=%s HOME=%s APPID=%s papel=%s\n",
         (int)getuid(), exe[0] ? exe : "?", home ? home : "-", app ? app : "-",
         access("/var/palm/ls2-dev/roles/pub/" NV_APP_ID ".json", F_OK) == 0
           ? "visivel" : "nao visivel daqui");
  fflush(stdout);
}

static LsRegEstado regEstado;
static int regNegado;          // PERMISSION nesta sessao
static int regAvisouDesistir;

static int         (*lsRegister)(const char *, LSHandle **, void *);
static int         (*lsUnregister)(LSHandle *, void *);
static int         (*lsAttach)(LSHandle *, void *, void *);
static int         (*lsCall)(LSHandle *, const char *, const char *, Filtro, void *, unsigned long *, void *);
static const char *(*lsPayload)(LSMessage *);
static void *(*loopNovo)(void *, int);
static void  (*loopRodar)(void *);
static void  (*loopParar)(void *);

// libAcbAPI is ALWAYS by dlopen. Linking creates a DT_NEEDED and, if the lib is missing
// (it vanished in webOS 5), the process dies before main and before the log —
// not even a line is left to diagnose.
static long (*acbCriar)(void);
static int  (*acbIniciar)(long, int, const char *, void *);
static int  (*acbSink)(long, int);
static int  (*acbMidia)(long, const char *);
static int  (*acbEstado)(long, int, int, long *);
static int  (*acbJanela)(long, long, long, long, long, int, long *);
// CUSTOM window: source crop + destination rectangle. It is the path with
// permission. Calling luna://com.webos.service.tv.display/setCustomDisplayWindow
// directly is REFUSED by the hub — "Not permitted to send to
// com.webos.service.tv.display" —, because the app registers as
// com.webos.media.client.nuvio and that role doesn't reach the display service.
// libAcbAPI does: it exposes AcbAPI_setCustomDisplayWindow and talks to
// tv.display internally, which is how the TV's own browser does it.
static int  (*acbJanelaCustom)(long, long, long, long, long,
                               long, long, long, long, int, long *);
static void (*acbDestruir)(long);
// The TV's browser calls this and we weren't calling it: without the connect the video
// plane exists, decodes and plays the audio, but isn't wired to the output —
// black screen with sound, exactly the observed symptom.
static int  (*acbConectar)(long, int, long *);
// Receives JSON as a string (confirmed: the lib calls strlen on the argument before
// building a std::string). Without this call the ACB service never forwards anything
// to com.webos.service.tv.display and the video plane doesn't turn on — the symptom is
// normal audio with a black screen.
static int  (*acbVideoData)(long, const char *, long *);
static int  (*acbAudioData)(long, const char *, long *);

// ---------------------------------------------------------------- webOS 5+
//
// LG deleted libAcbAPI in webOS 5.0. Without it the dlopen failed, video_iniciar
// returned 0 and NO source opened — the "streams are not playing" report from someone who
// tested on a 2020 OLED (CX, webOS 5). The path there is different: the TV's own SDL
// exports a window for the video plane and uMS receives its ID in
// `windowId`, in place of the "window_id_dummy" the ACB path uses. It is the same
// as Kodi and moonlight do on 5+.
//
// Signatures TAKEN FROM THE SDK HEADER (SDL2/SDL_webOS.h from openlgtv's
// buildroot), not from memory:
//   const char *SDL_webOSCreateExportedWindow(int type);
//   SDL_bool    SDL_webOSSetExportedWindow(const char *id, SDL_Rect *src, SDL_Rect *dst);
//   SDL_bool    SDL_webOSExportedSetCropRegion(const char *id, SDL_Rect *org,
//                                              SDL_Rect *src, SDL_Rect *dst);
//   void        SDL_webOSDestroyExportedWindow(const char *id);
// type 0 = SDL_WEBOS_EXPORED_WINDOW_TYPE_VIDEO (the truncated spelling is the header's).
//
// By dlsym and not a direct call: the binary is the SAME in both worlds, and on
// webOS 4 these symbols don't exist. A direct reference would become a link dependency
// and the app would no longer come up on the C9, trading one broken device for another.
static const char *(*sdlExpCriar)(int);
static int         (*sdlExpJanela)(const char *, SDL_Rect *, SDL_Rect *);
static int         (*sdlExpRecorte)(const char *, SDL_Rect *, SDL_Rect *, SDL_Rect *);
static void        (*sdlExpDestruir)(const char *);
// ID returned by SDL. Empty = we are on the ACB path (webOS 4).
static char        expWin[64];

static LSHandle *bus;
static void     *laco;
static pthread_t fio;
static long      acb;
// Rectangle requested by the UI. Kept because the ACB only accepts the window after
// loadCompleted, which arrives long after whoever requested it.
static int       janX, janY, janW = 1920, janH = 1080;
// Last source/destination pair applied by uMS's setDisplayWindow, so as not to
// repeat the same call every frame. fonX = -1 means "nothing applied".
static int       fonX = -1, fonY, fonW, fonH, dstX = -1, dstY, dstW, dstH;
// Stream characteristics, taken from the videoInfo event of the uMS subscription.
// The ACB needs them to describe the video to the display pipeline.
static int       vidW = 1920, vidH = 1080, vidTaxa = 30;
static long      vidBits;
static char      vidVarredura[24] = "progressive";
// Real hdrType reported by uMS for the layer that reached the decoder. This
// wins over the addon's label: a file marked HDR-DV may deliver only the HDR10
// layer on this TV/profile.
static char      vidHdr[24] = "none";
static long      seiX0, seiX1, seiX2, seiY0, seiY1, seiY2;
static long      seiBrancoX, seiBrancoY, seiMinLum, seiMaxLum;
static long      seiMaxCLL, seiMaxFALL;
static int       vuiPrim = 2, vuiTrans = 2, vuiMatriz = 2;
static int       vidAtmos, vidDV;
// State of the Dolby Vision fallback (see the block in video_tocar). Declared
// HERE and not next to the function because the videoInfo parser, well above, sets
// viuVideo — and in C the declaration order rules.
static int       dvNaCarga, dvRecuado, viuVideo;
// The person asked for NO HDR in this session (see video_forcar_sdr). Stays on until the
// next source: if they asked because the screen was black, an automatic
// recovery can't bring back Dolby Vision and the black screen along with it.
static int       semDVForcado;

// Tracks read from sourceInfo. Kept because the screen needs them on every
// frame and reprocessing the JSON in the drawing would be wasteful.
static VideoFaixa faixaAudio[NV_FAIXA_MAX], faixaLeg[NV_FAIXA_MAX];
static int nAudio, nLeg, audioAtual, legAtual = -1;

// DV claim of the chosen source. Set by video_definir_dv BEFORE
// tocar, because video_tocar zeroes vidDV when starting a new session.
static int dvPedido;

// The language's readable name lives in linguas.c: addons.c needed the same
// table and kept its own, with three languages.

static char      midia[64];
static double    posSeg, durSeg;
static int       tocando, pronto, ligado, falhou, terminou;
// errorCode 200 "Audio Codec Not Supported": the VIDEO keeps playing and only the
// audio dies. See the handling in lerEvento.
static int       audioNaoSup;

// PLAYER_TYPE_MSE. The ACB uses this to know the source is a media
// pipeline and not a tuner.
// The ACB enums have no public header and guessing is expensive: with playerType 10 and
// sink 1 the device registered "playerType":"mse","vsmSinkType":"sub" — that is,
// the video went to the SECONDARY plane (PIP) and the screen went black. The numbers
// are adjustable via /tmp/nuvio-acb precisely to check against what
// ls-monitor shows the ACB resolved, instead of guessing again.
static int tipoJogador = 0, tipoSink = 0, estCarregado = 1, estTocando = 2;
// hdrType of setMediaVideoData. The default is "none"; to test Dolby Vision,
// write on the SECOND line of /tmp/nuvio-acb: "dolby_vision" or "hdr10".
// Claiming DV without the pipeline asking for it is a lie — that is why there is NO automatic
// detection: uMS's sourceInfo doesn't tell HEVC main-10 HDR10 from DV.
static char hdrTipo[24] = "none";

static void lerAjustesAcb(void) {
  FILE *f = fopen("/tmp/nuvio-acb", "r");
  if (!f) return;
  if (fscanf(f, "%d %d %d %d", &tipoJogador, &tipoSink, &estCarregado, &estTocando) > 0)
    printf("[video] acb ajustes: jogador=%d sink=%d carregado=%d tocando=%d\n",
           tipoJogador, tipoSink, estCarregado, estTocando);
  { // rest of the first line discarded; the SECOND line, if present, is the hdrType.
    char linha[64];
    if (fgets(linha, sizeof linha, f) && fgets(linha, sizeof linha, f)) {
      char t[24] = "";
      if (sscanf(linha, "%23s", t) == 1 && t[0]) {
        snprintf(hdrTipo, sizeof hdrTipo, "%s", t);
        if (strstr(hdrTipo, "dolby")) vidDV = 1;
        printf("[video] acb ajustes: hdrType=%s\n", hdrTipo);
      }
    }
  }
  fclose(f);
}

#define NV_ACB_FOREGROUND 1

// Looks for the key and requires that what follows be a NUMBER.
//
// The event is {"currentTime":{"currentTime":8580,...}}: the first occurrence of the
// key is the outer object, and atof("{...") returns 0. The bar sat at
// 0:00 with the correct duration beside it — the kind of error that looks like "the player doesn't
// update" and is actually reading the wrong field.
static double numeroDe(const char *p, const char *chave) {
  const char *q = p;
  size_t n = strlen(chave);
  while ((q = strstr(q, chave)) != NULL) {
    const char *v = q + n;
    while (*v == ' ') v++;
    if ((*v >= '0' && *v <= '9') || *v == '-' || *v == '.') return atof(v);
    q += n;
  }
  return -1.0;
}

static pthread_t fioBind;
static volatile int bindVivo = 0;   // existe um bind em andamento?
// If the new load finishes during the previous session's slow bind, it keeps the
// work. video_bombear starts the bind as soon as the previous thread releases.
static volatile int bindPendente;

// Pipeline latency: load request -> loadCompleted -> first frame.
// These are the numbers that say whether the start and the buffer are healthy; without them
// "it's slow" is an impression.
static struct timespec t0Pedido;
static int cronPediu, cronLoad, cronQuadro;
static long msDesdePedido(void) {
  struct timespec a;
  clock_gettime(CLOCK_MONOTONIC, &a);
  return (a.tv_sec - t0Pedido.tv_sec) * 1000L + (a.tv_nsec - t0Pedido.tv_nsec) / 1000000L;
}
// How far the pipeline's buffer already covers (seconds), from the bufferRange event.
static double bufferSeg;
// Instant of the bufferingStart that has NOT yet had a bufferingEnd; 0 = not
// buffering. Written on the LS2 thread and read on the drawing one: a Uint32 that only
// alternates between 0 and a timestamp, and it is the same degree of carelessness that posSeg and
// bufferSeg already have here — a wrong read costs one frame of decision, never
// an invalid state.
static Uint32 bufferandoDesde;

static void esperar(int ms) { struct timespec t; t.tv_sec = ms / 1000;
  t.tv_nsec = (long)(ms % 1000) * 1000000L; nanosleep(&t, NULL); }

// The ACB video JSON, assembled in parts because the HDR values change
// with what is being claimed. VUI follows H.273/HEVC: 9=BT.2020, 16=PQ
// (SMPTE 2084) — and it is the pair that HDR10 and DV ask for; SDR stays at 2 (unspecified),
// which is what was always sent and plays.
// Major version of this TV's webOS. It matters because the pipeline RENAMED fields in
// 5.0 and a wrongly named field is silently ignored — nothing fails, HDR just
// doesn't turn on. Checked in Kodi (MediaPipelineWebOS.cpp, SetHDR):
//   hdrData[m_webOSVersion < 5 ? "mediaSei" : "sei"] = sei;
//   hdrData[m_webOSVersion < 5 ? "mediaVui" : "vui"] = vui;
// /etc/starfish-release gives the line "Rockhopper release 4.10.2-31 (...)" — the
// number after "release" is what counts. Without the file, the absence of
// libAcbAPI is already proof of 5+, because that is where LG deleted the lib.
static int webosMaior(void) {
  static int v;
  if (v) return v;
  { FILE *f = fopen("/etc/starfish-release", "r");
    if (f) {
      char linha[256];
      while (fgets(linha, sizeof linha, f)) {
        const char *r = strstr(linha, "release ");
        if (r && sscanf(r + 8, "%d", &v) == 1 && v > 0) break;
        v = 0;
      }
      fclose(f);
    } }
  if (!v) v = expWin[0] ? 5 : 4;
  return v;
}

static void montarVideoData(char *vd, size_t n, const char *ctx,
                            const char *htipo, int prim, int trans, int matriz) {
  const char *varr = strstr(vidVarredura, "inter") ? "VIDEO_INTERLACED"
                   : "VIDEO_PROGRESSIVE";
  const char *kSei = webosMaior() < 5 ? "mediaSei" : "sei";
  const char *kVui = webosMaior() < 5 ? "mediaVui" : "vui";
  char cor[768] = "";
  if (!strcmp(htipo, "HDR10")) {
    snprintf(cor, sizeof cor,
      "\"%s\":{\"displayPrimariesX0\":%ld,\"displayPrimariesX1\":%ld,"
      "\"displayPrimariesX2\":%ld,\"displayPrimariesY0\":%ld,"
      "\"displayPrimariesY1\":%ld,\"displayPrimariesY2\":%ld,"
      "\"maxContentLightLevel\":%ld,\"maxDisplayMasteringLuminance\":%ld,"
      "\"maxPicAverageLightLevel\":%ld,\"minDisplayMasteringLuminance\":%ld,"
      "\"whitePointX\":%ld,\"whitePointY\":%ld},"
      "\"%s\":{\"colorPrimaries\":%d,\"matrixCoeffs\":%d,"
      "\"transferCharacteristics\":%d,\"videoFullRangeFlag\":false},",
      kSei, seiX0, seiX1, seiX2, seiY0, seiY1, seiY2, seiMaxCLL, seiMaxLum,
      seiMaxFALL, seiMinLum, seiBrancoX, seiBrancoY,
      kVui, prim, matriz, trans);
  } else if (!strcmp(htipo, "none")) {
    snprintf(cor, sizeof cor,
      "\"%s\":{\"displayPrimariesX0\":0,\"displayPrimariesX1\":0,"
      "\"displayPrimariesX2\":0,\"displayPrimariesY0\":0,"
      "\"displayPrimariesY1\":0,\"displayPrimariesY2\":0,"
      "\"maxContentLightLevel\":0,\"maxDisplayMasteringLuminance\":0,"
      "\"maxPicAverageLightLevel\":0,\"minDisplayMasteringLuminance\":0,"
      "\"whitePointX\":0,\"whitePointY\":0},"
      "\"%s\":{\"colorPrimaries\":2,\"matrixCoeffs\":2,"
      "\"transferCharacteristics\":2,\"videoFullRangeFlag\":false},",
      kSei, kVui);
  }
  snprintf(vd, n,
    //  - "context" with the mediaId MUST come in the JSON itself: the ACB
    //    service passes the payload on as it came, it doesn't insert the field. Without it
    //    tv.display responds ERROR_06 "Invalid argument" with
    //    "context": "" — and the error doesn't say which argument.
    "{\"content\":\"movie\",\"context\":\"%s\",\"video\":{"
    "\"adaptive\":false,\"bitRate\":%ld,"
    "\"data3D\":{\"currentPattern\":\"2d\",\"originalPattern\":\"2d\","
            "\"typeLR\":\"LR\"},"
    "\"frameRate\":%d.0,\"hdrType\":\"%s\","
    "\"height\":%d,\"width\":%d,"
    "%s"
    "\"hfr\":false,"
    "\"path\":\"network\","
    "\"pixelAspectRatio\":{\"height\":1,\"width\":1},"
    "\"rotation\":\"0\",\"scanType\":\"%s\",\"specificRendering\":\"none\""
    "}}", ctx, vidBits, vidTaxa, htipo, vidH, vidW, cor, varr);
}

static void *prenderPlano(void *u) {
  (void)u;
  // The bind is PER SESSION: each loadCompleted must rebind the plane. That was the bug
  // of the "second playback black with sound" — the ACB kept pointing at the
  // previous session's mediaId, which the unload killed. The media guard covers
  // a title switch in the MIDDLE of the bind (unload+load within ~1.5s of pauses):
  // continuing would describe to tv.display a mediaId that has already died.
  char minha[64];
  snprintf(minha, sizeof minha, "%s", midia);
  long tarefa = 0;
  acbMidia(acb, minha);            esperar(200);
  if (strcmp(midia, minha)) goto fora;
  acbEstado(acb, NV_ACB_FOREGROUND, estCarregado, &tarefa); esperar(200);
  if (strcmp(midia, minha)) goto fora;
  printf("[video] connect=%d\n", acbConectar(acb, tipoSink, &tarefa)); esperar(200);
  if (strcmp(midia, minha)) goto fora;
  {
    // Strings and format copied from positive controls on the SAME TV:
    // Apple TV and Nuvio web use "DolbyVision" without SEI/VUI; HDR10 uses the
    // real SEI/VUI from videoInfo. The spelling/capitalization is semantically relevant.
    // While this didn't exist, "none" always went out: the C9 displayed the video
    // mapped to SDR and the TV's HDR/DV mode never turned on — exactly the
    // symptom of the 4K test.
    char htipo[24];
    int prim = 2, trans = 2, matriz = 2;
    if (strcmp(hdrTipo, "none")) { snprintf(htipo, sizeof htipo, "%s", hdrTipo);
                                  prim = vuiPrim; trans = vuiTrans; matriz = vuiMatriz; }
    else if (!strcasecmp(vidHdr, "DolbyVision") || vidDV) {
                                  snprintf(htipo, sizeof htipo, "DolbyVision"); }
    else if (!strcasecmp(vidHdr, "HDR10")) {
                                  snprintf(htipo, sizeof htipo, "HDR10");
                                  prim = vuiPrim; trans = vuiTrans; matriz = vuiMatriz; }
    else                           snprintf(htipo, sizeof htipo, "none");
    char vd[2048];
    montarVideoData(vd, sizeof vd, minha, htipo, prim, trans, matriz);
    { char ad[160];
      snprintf(ad, sizeof ad,
               "{\"context\":\"%s\",\"audio\":{\"immersive\":\"none\"}}", minha);
      int rvd = acbVideoData(acb, vd, &tarefa);
      printf("[video] videoData=%d (hdrType=%s)\n", rvd, htipo);
      if (!strcmp(htipo, "DolbyVision") && !strcasecmp(vidHdr, "HDR10")) {
        // The ACB accepts DolbyVision and the TV lights the badge even when the
        // MKV demuxer only delivered the HDR10 layer — in that case the plane is left
        // without an image. The synchronous return doesn't detect this. After negotiating
        // DV, going back to the decoder's REAL format recovers image + HDR10.
        esperar(700);
        montarVideoData(vd, sizeof vd, minha, "HDR10", vuiPrim, vuiTrans, vuiMatriz);
        printf("[video] MKV DV entregue como HDR10; fallback real: %d\n",
               acbVideoData(acb, vd, &tarefa));
      } else if (!strcmp(htipo, "DolbyVision") && !strcasecmp(vidHdr, "none")) {
        // DV profile that this TV's demuxer recognized not even as an HDR10
        // layer. The badge turns on, but there is no DV frame; going back to SDR guarantees
        // an image. A recognized MP4 comes as DolbyVision and doesn't enter here.
        esperar(700);
        montarVideoData(vd, sizeof vd, minha, "none", 2, 2, 2);
        printf("[video] DV nao reconhecido pelo decoder; fallback SDR: %d\n",
               acbVideoData(acb, vd, &tarefa));
      } else if (rvd != 1 && strcmp(htipo, "none")) {
        montarVideoData(vd, sizeof vd, minha, "none", 2, 2, 2);
        printf("[video] videoData recusou hdrType=%s, repetindo sem HDR: %d\n",
               htipo, acbVideoData(acb, vd, &tarefa));
      }
      if (acbAudioData) {
        printf("[video] audioData=%d\n", acbAudioData(acb, ad, &tarefa));
      }
      fflush(stdout);
    }
    esperar(300);
    if (strcmp(midia, minha)) goto fora;
  }
  // WITH A SOURCE CROP ALREADY REQUESTED, pin the plane with the crop — the
  // plain window here was what undid the trailer's zoom (trailer.c requests the crop
  // as soon as videoInfo arrives, and this bind ends after that).
  if (fonX >= 0 && acbJanelaCustom)
    acbJanelaCustom(acb, fonX, fonY, fonW, fonH, dstX, dstY, dstW, dstH,
                    (dstX == 0 && dstY == 0 && dstW == 1920 && dstH == 1080), &tarefa);
  else
    acbJanela(acb, janX, janY, janW, janH,
              (janX == 0 && janY == 0 && janW == 1920 && janH == 1080), &tarefa);
  acbEstado(acb, NV_ACB_FOREGROUND, estTocando, &tarefa);
  printf("[video] plano preso em %d,%d %dx%d%s\n", janX, janY, janW, janH,
         fonX >= 0 ? " (com recorte)" : "");
  fflush(stdout);
fora:
  if (strcmp(midia, minha)) printf("[video] bind abortado: a midia trocou no meio\n");
  bindVivo = 0;
  return NULL;
}

// See the comment in lerEvento (#111). Only does anything when there is ALREADY a crop
// applied on this media; the path is the same one video_janela_fonte would use.
static void recorteNoPrimeiroQuadro(void) {
  if (fonX < 0 || !ligado || !midia[0]) return;
  if (expWin[0] && sdlExpRecorte) {
    SDL_Rect org, src, dst;
    int ok;
    org.x = 0; org.y = 0; org.w = vidW > 0 ? vidW : 1920; org.h = vidH > 0 ? vidH : 1080;
    src.x = fonX; src.y = fonY; src.w = fonW; src.h = fonH;
    dst.x = dstX; dst.y = dstY; dst.w = dstW; dst.h = dstH;
    ok = sdlExpRecorte(expWin, &org, &src, &dst);
    printf("[video] recorte reaplicado no primeiro quadro (janela exportada) -> %d\n", ok);
    fflush(stdout);
  } else if (acb && acbJanelaCustom) {
    printf("[video] recorte reaplicado no primeiro quadro (acb)\n");
    video_recorte_reaplicar();
  }
}

static int aoEvento(LSHandle *h, LSMessage *m, void *u) {
  const char *p = lsPayload(m);
  unsigned minhaSessao = (unsigned)(uintptr_t)u;
  (void)h;
  if (minhaSessao != sessao) return 1;
  if (!p) return 1;
  // The uMS payload may come with a trailing '\n' (measured on the C9 on 09/23: 4370
  // of the 4391 "[video] ev" lines followed by an empty line). Trim only in the log.
  // THE CLOCK EVENTS ARE SAMPLED IN THE LOG. currentTime arrives every
  // ~200 ms and bufferRange/streamingInfo/subtitlePosition almost as often: in the
  // 1.4.3 field logs they were 84% of the record, and the 200 KB of the automatic
  // upload covered only ~4 minutes of movie — what happened before the problem had
  // already scrolled out. One of each type every 30 s is enough to know the video
  // was moving; state, error, sourceInfo and the rest remain whole.
  { static Uint32 ultimoRel[4];
    static const char *const RELOGIO[4] = {
      "\"currentTime\"", "\"bufferRange\"", "\"streamingInfo\"", "subtitlePosition"
    };
    size_t n = strlen(p);
    int k, logar = 1;
    for (k = 0; k < 4; k++)
      if (strstr(p, RELOGIO[k])) {
        Uint32 agora = SDL_GetTicks();
        if (ultimoRel[k] && agora - ultimoRel[k] < 30000) logar = 0;
        else ultimoRel[k] = agora;
        break;
      }
    if (strstr(p, "\"error") || strstr(p, "rror\"")) logar = 1;   // erro sempre sai
    while (n && (p[n - 1] == '\n' || p[n - 1] == '\r' || p[n - 1] == ' ')) n--;
    if (logar) { printf("[video] ev %.*s\n", (int)n, p); fflush(stdout); } }
  if (strstr(p, "sourceInfo")) {
    const char *q;
    nAudio = nLeg = 0;
    vidAtmos = 0;
    // Walks audioTrackInfo item by item. The sourceInfo is a single object, so
    // walking the "{" after the vector's key is enough here.
    q = strstr(p, "\"audioTrackInfo\"");
    if (q) {
      const char *fimVet = strchr(q, ']');
      const char *o = strchr(q, '{');
      while (o && nAudio < NV_FAIXA_MAX && (!fimVet || o < fimVet)) {
        const char *fo = strchr(o, '}');
        VideoFaixa *f = &faixaAudio[nAudio];
        char cod[16] = "", ch[8] = "", imm[16] = "";
        memset(f, 0, sizeof *f);
        f->numero = nAudio;
        { const char *l = strstr(o, "\"language\":\"");
          if (l && (!fo || l < fo)) {
            size_t k = 0; l += 12;
            while (*l && *l != '"' && k + 1 < sizeof f->idioma) f->idioma[k++] = *l++;
            f->idioma[k] = 0;
            if (!strcmp(f->idioma, "(null)")) f->idioma[0] = 0;
          } }
        { const char *c2 = strstr(o, "\"codec\":\"");
          if (c2 && (!fo || c2 < fo)) {
            size_t k = 0; c2 += 9;
            while (*c2 && *c2 != '"' && k + 1 < sizeof cod) cod[k++] = *c2++;
            cod[k] = 0;
          } }
        { const char *m = strstr(o, "\"immersive\":\"");
          if (m && (!fo || m < fo)) {
            size_t k = 0; m += 13;
            while (*m && *m != '"' && k + 1 < sizeof imm) imm[k++] = *m++;
            imm[k] = 0;
            if (!strcasecmp(imm, "ATMOS")) vidAtmos = 1;
          } }
        { double c3 = numeroDe(o, "\"channels\":");
          if (c3 == 6) snprintf(ch, sizeof ch, "5.1");
          else if (c3 == 8) snprintf(ch, sizeof ch, "7.1");
          else if (c3 == 2) snprintf(ch, sizeof ch, "2.0"); }
        // TRANSLATE THE PART BEFORE ASSEMBLING: "Português  ·  5.1" never matches
        // any key in the table (varredura-i18n.py, gate 2), so the
        // label stayed in Portuguese even with the app in English whenever there
        // was a channel count or Atmos next to the language. i18n() here, snprintf
        // after — as the already-fixed screens do.
        snprintf(f->rotulo, sizeof f->rotulo, "%s%s%s%s%s",
                 f->idioma[0] ? i18n(ling_nome(f->idioma)) : i18n("Faixa"),
                 imm[0] ? "  \xc2\xb7  " : (ch[0] ? "  \xc2\xb7  " : ""),
                 imm[0] ? "Atmos" : "",
                 (imm[0] && ch[0]) ? " " : "", ch);
        nAudio++;
        o = fo ? strchr(fo, '{') : NULL;
      }
    }
    // DIAGNOSTIC: dumps the RAW sourceInfo once per title. The TV doesn't
    // return subtitle language in the owner's files (they all come out as
    // "Legenda N"), and without seeing the real JSON any fix is a guess —
    // it could be another field name, it could be that the pipeline really doesn't label.
    // Read with: sshpass ... scp root@TV:/tmp/nuvio-faixas.json .
    { static int despejou;
      if (!despejou) {
        FILE *fd = fopen("/tmp/nuvio-faixas.json", "w");
        if (fd) { fputs(p, fd); fclose(fd); despejou = 1; }
      } }

    q = strstr(p, "\"subtitleTrackInfo\"");
    if (q) {
      const char *fimVet = strchr(q, ']');
      const char *o = strchr(q, '{');
      while (o && nLeg < NV_FAIXA_MAX && (!fimVet || o < fimVet)) {
        const char *fo = strchr(o, '}');
        VideoFaixa *f = &faixaLeg[nLeg];
        memset(f, 0, sizeof *f);
        f->numero = (int)numeroDe(o, "\"trackNum\":");
        // Resolved only when the MKV header arrives (lerMkv). The memset
        // above would leave 0, which is a VALID ordinal — the first subtitle.
        f->ordinalMkv = -1;
        { const char *l = strstr(o, "\"language\":\"");
          if (l && (!fo || l < fo)) {
            size_t k = 0; l += 12;
            while (*l && *l != '"' && k + 1 < sizeof f->idioma) f->idioma[k++] = *l++;
            f->idioma[k] = 0;
            if (!strcmp(f->idioma, "(null)")) f->idioma[0] = 0;
          } }
        // A file without a language label is the common case in release MKVs.
        // Numbering is honest; inventing "Ingles" would be worse.
        if (f->idioma[0])
          snprintf(f->rotulo, sizeof f->rotulo, "%s", i18n(ling_nome(f->idioma)));
        else
          snprintf(f->rotulo, sizeof f->rotulo, i18n("Legenda %d"), f->numero + 1);
        nLeg++;
        o = fo ? strchr(fo, '{') : NULL;
      }
    }
    printf("[video] faixas: audio=%d legenda=%d atmos=%d\n", nAudio, nLeg, vidAtmos);
    fflush(stdout);

    // Chooses the audio in the preferred language, if there is one and if the file
    // has it. Without a preference, or without a matching track, we DON'T touch anything: the
    // pipeline's choice (track 0) is better than one switched by guess — whoever
    // wants another opens the tracks sheet, which still lists them all.
    { const char *pref = ling_audio();
      if (pref[0] && nAudio > 1) {
        int i;
        for (i = 0; i < nAudio; i++) {
          if (!faixaAudio[i].idioma[0] || !ling_casa(faixaAudio[i].idioma, pref)) continue;
          printf("[video] audio preferido: %s (faixa %d de %d)\n",
                 ling_nome(faixaAudio[i].idioma), i + 1, nAudio);
          fflush(stdout);
          // Directly, and not via audioAoCarregar: that field is for RECOVERY
          // (dead pipeline) and overwriting it here would erase the track the
          // person had chosen before the drop. The sourceInfo arrives with the
          // pipeline already loaded, so the selectTrack applies now.
          if (audioAoCarregar < 0) video_escolher_audio(i);
          break;
        }
      } }

    // THE PIPELINE DOES NOT GIVE SUBTITLE LANGUAGE. Measured on this TV, on a file with 43
    // subtitles: the audioTrackInfo comes with "en"/"es"/"fr"/"it" and EVERY entry of
    // subtitleTrackInfo comes with "language":"(null)". There is no other field there —
    // the information doesn't leave the pipeline, and the list became "Legenda 1..43", which
    // helps nobody choose.
    //
    // The way to find out is to read the file itself, which is what the browser does for
    // free in the web app. It fires a thread that downloads the first 2 MB by Range and
    // reads the Matroska Tracks element; when it returns, it matches by ordinal (mkv_casar_legendas) and
    // rewrites the labels. It doesn't block playback: if it fails, or if the
    // file isn't MKV, what was there stays.
    { int faltando = 0, i;
      for (i = 0; i < nLeg; i++) if (!faixaLeg[i].idioma[0]) faltando = 1;
      // ONLY NOTES IT. What fires it is video_bombear, once the buffer is
      // healthy — the probe competes with playback itself (same connection,
      // same server) and the sourceInfo arrives precisely at the worst moment, with the
      // pipeline still filling the buffer. MEASURED on the TV: buffer short 1.6 s
      // after the read, falling to 2.8 s and taking 9 s to recover.
      //
      // The subtitle language is in no hurry: it only matters when the owner opens the
      // tracks sheet.
      // MP4 never has Matroska Tracks: probing is guaranteed wasted traffic,
      // and it goes out over the SAME connection as the video.
      // THE SAME download brings the CHAPTERS, and it is from them that the credits
      // marker comes (creditosNamed -> video_creditos). Tying the probe to the subtitle
      // language left without a marker every MKV WITHOUT a subtitle track (nLeg==0,
      // `faltando` stays 0): without a marker, the next-episode card falls back to
      // the final-2-min rule and rises before the credits — #34, back as
      // #73. Tizen always probed every MKV (video_tizen.c: mkvPendente =
      // !fonteMp4), and that is why the card gets it right there.
      if (!fonteMp4) mkvPendente = 1;
      else if (faltando) marco("mkv: fonte e MP4, sonda dispensada"); }
  }

  if (strstr(p, "videoInfo")) {
    viuVideo = 1;   // closes the DV fallback deadline
    double v;
    v = numeroDe(p, "\"width\":");      if (v > 0) vidW = (int)v;
    v = numeroDe(p, "\"height\":");     if (v > 0) vidH = (int)v;
    v = numeroDe(p, "\"frameRate\":");  if (v > 0) vidTaxa = (int)v;
    v = numeroDe(p, "\"bitRate\":");    if (v > 0) vidBits = (long)v;
    { const char *q = strstr(p, "\"scanType\":\"");
      if (q) { const char *f; q += 12; f = strchr(q, '"');
        if (f && f - q < (int)sizeof vidVarredura) {
          memcpy(vidVarredura, q, f - q); vidVarredura[f - q] = 0; } } }
    { const char *q = strstr(p, "\"hdrType\":\"");
      if (q) { const char *f; q += 11; f = strchr(q, '"');
        if (f && f - q < (int)sizeof vidHdr) {
          memcpy(vidHdr, q, f - q); vidHdr[f - q] = 0;
          // Together with what the SOURCE claimed. Alone, hdrType doesn't answer the
          // question that matters on MKV: "we asked for Dolby Vision and the TV delivered
          // Dolby Vision, or did it downgrade to HDR10?". Outside reports
          // (Kodi, Plex, UMS) say webOS triggers native DV on MP4 profiles
          // 5 and 8 and falls back to HDR10 on Matroska; this line is what allows
          // confirming or refuting that on THIS TV, with measurement instead of reputation.
          printf("[video] HDR do pipeline: %s (fonte afirmava DV=%d)\n",
                 vidHdr, dvPedido);
          // Goes also to the MILESTONES, which are readable on the device: the stdout
          // of the app launched by the applicationManager goes nowhere, and
          // that is why this measurement — the only one that answers whether the TV honored
          // or downgraded Dolby Vision — only existed in theory.
          { char m[64];
            snprintf(m, sizeof m, "hdr do pipeline: %s (fonte DV=%d)",
                     vidHdr, dvPedido);
            marco(m); } } } }
    // The Nuvio web that plays correctly passes these values along unchanged.
    // For DolbyVision it omits both blocks; montarVideoData does the same.
    { double x;
#define LER_SEI(nome, dst) do { x = numeroDe(p, "\"" nome "\":"); if (x >= 0) dst = (long)x; } while (0)
      LER_SEI("displayPrimariesX0", seiX0); LER_SEI("displayPrimariesX1", seiX1);
      LER_SEI("displayPrimariesX2", seiX2); LER_SEI("displayPrimariesY0", seiY0);
      LER_SEI("displayPrimariesY1", seiY1); LER_SEI("displayPrimariesY2", seiY2);
      LER_SEI("whitePointX", seiBrancoX); LER_SEI("whitePointY", seiBrancoY);
      LER_SEI("minDisplayMasteringLuminance", seiMinLum);
      LER_SEI("maxDisplayMasteringLuminance", seiMaxLum);
      LER_SEI("maxContentLightLevel", seiMaxCLL);
      LER_SEI("maxPicAverageLightLevel", seiMaxFALL);
#undef LER_SEI
      x = numeroDe(p, "\"colorPrimaries\":"); if (x >= 0) vuiPrim = (int)x;
      x = numeroDe(p, "\"transferCharacteristics\":"); if (x >= 0) vuiTrans = (int)x;
      x = numeroDe(p, "\"matrixCoeffs\":"); if (x >= 0) vuiMatriz = (int)x;
    }
  }
  if (strstr(p, "loadCompleted")) {
    marco("video loadCompleted");
    // ORDER: tracks first, position after. Switching tracks restarts the
    // decode in the pipeline; doing that AFTER the seek would throw the position away.
    if (audioAoCarregar >= 0) {
      int a2 = audioAoCarregar; audioAoCarregar = -1;
      if (a2 > 0) video_escolher_audio(a2);
    }
    if (legUrlAoCarregar[0]) {
      char u[1024];
      snprintf(u, sizeof u, "%s", legUrlAoCarregar);
      legUrlAoCarregar[0] = 0; legAoCarregar = -1;
      video_legenda_externa(u);
    } else if (legAoCarregar >= 0) {
      int l2 = legAoCarregar; legAoCarregar = -1;
      video_escolher_legenda(l2);
    }
    if (posAoCarregar > 1.0) {
      double alvo = posAoCarregar;
      posAoCarregar = 0.0;
      video_buscar(alvo);
      marco("retomado apos queda do pipeline");
    }
    // The pipeline is new: the subtitle style doesn't survive the previous load.
    aplicarEstilo();
    pronto = 1;
    if (cronPediu && !cronLoad) {
      cronLoad = 1;
      printf("[video] load->loadCompleted %lums\n", msDesdePedido());
    }
    // The ACB bind goes on its own thread WITH PAUSES between the steps.
    // Measured reason: each AcbAPI call is asynchronous (the service responds
    // over the bus) and firing everything in sequence made setMediaVideoData
    // arrive before the register finished — the service responded
    // "piplineID key Error!!", stopped the sequence and never sent the stopMute.
    // Without the stopMute the video is muted: black screen with normal audio.
    // AND IT IS PER SESSION, not once per process: without this the second playback
    // inherits an ACB pointing at the previous one's dead mediaId.
    if (acb && midia[0]) bindPendente = 1;
  }
  if (strstr(p, "bufferRange")) {
    double e = numeroDe(p, "\"endTime\":");
    if (e >= 0) bufferSeg = e;
  }
  // PAUSE FROM LACK OF DATA. The owner reported "it keeps pausing" and the milestones
  // recorded NOTHING — because filling and emptying the buffer generates no event on this
  // side, and such a pause goes through neither `paused` nor an error. Without this the
  // only thing left is guessing.
  //
  // Stamps how much buffer there was at that instant: it is the number that separates "the source
  // doesn't deliver" from "the decoder choked".
  if (strstr(p, "bufferingStart")) {
    char m[64];
    // Only the FIRST of a sequence stamps. uMS repeats the bufferingStart
    // while it doesn't fill; restarting the clock on each repeat would give an eternal "it
    // froze 0 ms ago", which is exactly the case we want to detect.
    if (!bufferandoDesde) bufferandoDesde = SDL_GetTicks();
    snprintf(m, sizeof m, "buffering INICIO (buffer %+.1fs a frente)",
             bufferSeg - posSeg);
    marco(m);
  }
  if (strstr(p, "bufferingEnd")) {
    char m[64];
    bufferandoDesde = 0;
    snprintf(m, sizeof m, "buffering FIM (buffer %+.1fs a frente)",
             bufferSeg - posSeg);
    marco(m);
  }
  if (strstr(p, "playing")) {
    tocando = 1;
    if (acb && midia[0]) {
      long tarefa = 0;
      // WITH A SOURCE CROP, reapply the crop — and not the plain window. The
      // plain window over the crop gave back the whole frame: the trailer
      // (trailer.c) asked for the zoom before `playing`, this line undid it, and the
      // black bar came back (owner, 09/20/2026: "but it still has the bar").
      if (fonX >= 0 && acbJanelaCustom) {
        acbJanelaCustom(acb, fonX, fonY, fonW, fonH, dstX, dstY, dstW, dstH,
                        (dstX == 0 && dstY == 0 && dstW == 1920 && dstH == 1080), &tarefa);
        printf("[video] recorte reaplicado com o fluxo ja tocando\n");
      } else {
        acbJanela(acb, janX, janY, janW, janH,
                  (janX == 0 && janY == 0 && janW == 1920 && janH == 1080), &tarefa);
        printf("[video] janela reaplicada com o fluxo ja tocando\n");
      }
      fflush(stdout);
    }
  }
  if (strstr(p, "paused")) {
    // Only stamps when it was NOT us who paused: the owner's pause is expected,
    // a pause coming from the pipeline is the defect.
    if (tocando && !pausaPedida) marco("pausado PELO PIPELINE");
    tocando = 0;
  }
  if (strstr(p, "endOfStream")) { tocando = 0; terminou = 1; marco("endOfStream"); }

  // PIPELINE ERROR. There was no handling at all: when uMS refused a
  // seek or lost the source, the app simply stopped and nobody knew why —
  // "I skipped ahead and it didn't continue anymore" is exactly the shape of that silence.
  // There is nothing to fix without knowing the cause, and the cause comes in the event itself.
  // A REAL ERROR, and not "errorCode: 0".
  //
  // The first version stamped everything that had `errorCode`, and uMS sends
  // that field in a NORMAL response — the milestones filled up with
  // `pipeline erro: errorText":"No Error"`, which is noise hiding the signal.
  if (strstr(p, "errorText") && !strstr(p, "\"No Error\"")) {
    const char *q = strstr(p, "errorText");
    char m[96];
    snprintf(m, sizeof m, "pipeline erro: %.60s", q);
    { char *n2; for (n2 = m; *n2; n2++) if (*n2 == '\n' || *n2 == '\r') *n2 = ' '; }
    marco(m);
    // DESTROYED PIPELINE. Measured twice on the owner's TV: ~71 s after a
    // skip ahead, uMS responds "com.webos.pipeline.<id> is not running" and the video
    // simply stops — the app did NOTHING, and that is what he described
    // as "I skipped and it didn't continue anymore".
    //
    // Reloads the same source and goes back to where it was. It is not a fix for the
    // CAUSE (the pipeline dies from something between the seek and the debrid source, which
    // this side doesn't see), but rather a way to not leave the owner on a frozen screen.
    // UNSUPPORTED AUDIO IS NOT A DEAD SOURCE. MEASURED in record 1545 (webOS
    // 5, 1.4.0, MKV 2160p HDR10 with EAC3 6ch): uMS sends errorCode 200
    // "Audio Codec Not Supported" and carries on — loadCompleted, currentTime
    // advancing up to 1946 s. Marking `falhou` here made the channel watchdog
    // skip the source and the trailer consider itself dead with the picture playing; and
    // the person, without sound, got no explanation. Now it is a warning: the
    // player shows that this source's audio doesn't play on this TV.
    if (strstr(p, "\"errorCode\":200")) {
      audioNaoSup = 1;
      marco("audio nao suportado pela TV (errorCode 200): video segue");
    } else
    if (strstr(p, "is not running") && urlAtual[0] && !recuperando) {
      recuperando = 1;
      retomarEm = posSeg;
      // SAVES THE CHOICES. The position alone isn't enough: the new pipeline is born
      // with track 0 and the subtitle off.
      audioAoCarregar = audioAtual;
      legAoCarregar   = legAtual;
      snprintf(legUrlAoCarregar, sizeof legUrlAoCarregar, "%s", legUrlAtual);
      marco("pipeline morreu: recarregando");
    } else falhou = 1;
  }
  { double v = numeroDe(p, "\"currentTime\":");
    if (v >= 0) {
      posSeg = v / 1000.0;
      // First frame with advance: the real start number.
      if (cronPediu && !cronQuadro && posSeg > 0.0) {
        cronQuadro = 1;
        printf("[video] load->primeiro quadro %lums\n", msDesdePedido());
        // #111 (LG 50UA73006LA, webOS 25): "starts with a black screen; changing the
        // aspect ratio makes the image appear". Changing the aspect ratio is the ONLY thing
        // that resends the crop, because video_janela_fonte discards a request
        // equal to the previous one. CONSISTENT WITH the firmware ignoring the crop that
        // arrived before the first frame — NOT PROVEN, there is no log from the reporter
        // nor webOS 25 here. Reapplying the last crop now is cheap (one
        // call) and the log line says, in the next record, whether it was accepted.
        recorteNoPrimeiroQuadro();
        fflush(stdout);
      }
    } }
  { double v = numeroDe(p, "\"duration\":");
    if (v >= 0) durSeg = v / 1000.0; }
  return 1;
}

static int soLog(LSHandle *h, LSMessage *m, void *u) {
  (void)h; (void)u;
  printf("[video] %s\n", lsPayload(m)); fflush(stdout);
  return 1;
}

// LSCall with its OWN LSError, on the stack: so no call shares the global
// ERROR with LSRegister nor with another call on another thread. The failure now says
// the reason, and the message is released (before, it stayed allocated on each refusal).
static int lsChamar(const char *uri, const char *carga, Filtro cb, void *ctx,
                    const char *rotulo) {
  union { NvLsErro e; char folga[256]; } er;
  unsigned long tok = 0;
  int ok;
  memset(&er, 0, sizeof er);
  if (lsErroIniciar) lsErroIniciar(&er);
  ok = lsCall(bus, uri, carga, cb, ctx, &tok, &er);
  if (!ok) {
    const char *nome = lsreg_nome_codigo(er.e.code);
    printf("[video] %s falhou: code=%d (%s) msg=%.200s\n", rotulo, er.e.code,
           nome ? nome : "?", er.e.message ? er.e.message : "(vazio)");
  }
  if (er.e.message && lsErroLiberar) lsErroLiberar(&er);
  return ok;
}

static void chamar(const char *metodo, const char *carga, Filtro cb) {
  char uri[128];
  snprintf(uri, sizeof uri, "luna://com.webos.media/%s", metodo);
  lsChamar(uri, carga, cb, NULL, metodo);
}

// Variant for callbacks that need to know which session they belong to. The
// context is an integer cast to a pointer; there is no allocation to leak nor
// memory whose lifetime could end before the asynchronous response.
static void chamarCtx(const char *metodo, const char *carga, Filtro cb,
                      void *ctx) {
  char uri[128];
  snprintf(uri, sizeof uri, "luna://com.webos.media/%s", metodo);
  lsChamar(uri, carga, cb, ctx, metodo);
}

// Call to ANOTHER service. The source crop does NOT live in com.webos.media: it
// responded `Unknown method "setDisplayWindow" for category "/"`, and the list from
// `ls-monitor -i com.webos.media` confirms it doesn't exist there. The one that has the
// window methods is com.webos.service.tv.display:
//
//   "setDisplayWindow":       {"provides":["tv.management","private","tv.settings","all","public"]}
//   "setCustomDisplayWindow": same
//
// setCustomDisplayWindow is the one that accepts the source together with the destination, which is
// the crop the zoom needs.
static void chamarEm(const char *servico, const char *metodo,
                     const char *carga, Filtro cb) {
  char uri[160], rot[160];
  snprintf(uri, sizeof uri, "luna://%s/%s", servico, metodo);
  snprintf(rot, sizeof rot, "%s/%s", servico, metodo);
  lsChamar(uri, carga, cb, NULL, rot);
}

static int aoCarregar(LSHandle *h, LSMessage *m, void *u) {
  const char *p = lsPayload(m), *q;
  char b[256];
  unsigned minhaSessao = (unsigned)(uintptr_t)u;
  (void)h;
  printf("[video] load: %s\n", p ? p : "(nulo)"); fflush(stdout);
  if (minhaSessao != sessao) {
    printf("[video] load antigo ignorado (sessao %u, atual %u)\n",
           minhaSessao, sessao);
    // A canceled load may still create a pipeline in uMS. Releasing that
    // resource avoids leaving the decoder busy when the user reopens the movie.
    char antigo[96] = "";
    if (p) js_texto(p, NULL, "mediaId", antigo, sizeof antigo);
    if (antigo[0] && strcmp(antigo, midia)) {
      snprintf(b, sizeof b, "{\"mediaId\":\"%s\"}", antigo);
      chamar("unload", b, soLog);
    }
    return 1;
  }
  if (!p || midia[0]) return 1;
  q = strstr(p, "\"mediaId\":\"");
  if (!q) return 1;
  q += 11;
  { const char *f = strchr(q, '"');
    if (!f || f - q >= (int)sizeof midia) return 1;
    memcpy(midia, q, f - q); midia[f - q] = 0; }

  snprintf(b, sizeof b, "{\"connectionId\":\"%s\"}", midia);
  chamar("notifyForeground", b, soLog);
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\"}", midia);
  chamarCtx("subscribe", b, aoEvento, (void *)(uintptr_t)minhaSessao);
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"type\":\"video\",\"index\":0}", midia);
  chamar("selectTrack", b, soLog);
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\"}", midia);
  chamar("play", b, soLog);
  return 1;
}

static void *rodarLaco(void *u) { (void)u; loopRodar(laco); return NULL; }

// The ACB REQUIRES a real callback. Passing NULL is not ignored: on the first
// event it jumps to address 0 and the app dies with SIGSEGV at pc=0x0, far
// from the point where the NULL was written.
static void acbNotificou(long h, long tarefa, long evento,
                         long estApp, long estToca, int resposta) {
  (void)h; (void)tarefa;
  printf("[video] acb evento=%ld app=%ld toca=%ld resp=%d\n",
         evento, estApp, estToca, resposta);
  fflush(stdout);
}

#define SIM(h, v, n) do { \
    *(void **)(&v) = dlsym(h, n); \
    if (!v) { printf("[video] falta %s\n", n); return 0; } \
  } while (0)

static int iniciar(int automatico);
int video_iniciar(void)      { return iniciar(0); }
int video_iniciar_auto(void) { return iniciar(1); }
int video_registro_negado(void) { return regNegado; }

static int iniciar(int automatico) {
  void *L, *G, *A;
  if (ligado) return 1;
  if (!lsreg_pode_tentar(&regEstado, SDL_GetTicks(), automatico)) {
    if (lsreg_desistiu(&regEstado) && !regAvisouDesistir) {
      regAvisouDesistir = 1;
      printf("[video] registro recusado %d vez(es) (%s): o trailer para de tentar "
             "nesta sessao; play ainda tenta\n", regEstado.falhas,
             lsreg_nome_codigo(regEstado.ultimoCodigo)
               ? lsreg_nome_codigo(regEstado.ultimoCodigo) : "?");
      fflush(stdout);
    }
    return 0;
  }
  L = dlopen("libluna-service2.so.3", RTLD_NOW);
  if (!L) L = dlopen("libluna-service2.so", RTLD_NOW);
  G = dlopen("libglib-2.0.so.0", RTLD_NOW);
  A = dlopen("libAcbAPI.so.1", RTLD_NOW);
  if (!L || !G) { printf("[video] libs: %s\n", dlerror()); return 0; }
  if (!A) {
    // webOS 5+: without ACB, SDL's exported window is what pins the plane.
    // dlopen(NULL) returns the handle of the process ITSELF: libSDL2 is already
    // loaded (the binary links against it), so the symbols, when
    // they exist, are there. dlopen of another copy of SDL would give two states of it
    // in the same process. (RTLD_DEFAULT would do the same, but requires _GNU_SOURCE.)
    void *eu = dlopen(NULL, RTLD_NOW);
    printf("[video] sem libAcbAPI (webOS 5+): tentando janela exportada da SDL\n");
    *(void **)(&sdlExpCriar)    = dlsym(eu, "SDL_webOSCreateExportedWindow");
    *(void **)(&sdlExpJanela)   = dlsym(eu, "SDL_webOSSetExportedWindow");
    *(void **)(&sdlExpRecorte)  = dlsym(eu, "SDL_webOSExportedSetCropRegion");
    *(void **)(&sdlExpDestruir) = dlsym(eu, "SDL_webOSDestroyExportedWindow");
    // The source crop is optional (it costs the zoom, not the image), the same way
    // AcbAPI_setCustomDisplayWindow is optional on the ACB path.
    if (!sdlExpRecorte) printf("[video] sem SDL_webOSExportedSetCropRegion; zoom fica indisponivel\n");
    if (!sdlExpCriar || !sdlExpJanela) {
      printf("[video] esta TV nao tem ACB nem janela exportada; sem caminho de video\n");
      return 0;
    }
    { const char *id = sdlExpCriar(0);   /* 0 = ..._TYPE_VIDEO */
      if (!id || !*id) { printf("[video] SDL_webOSCreateExportedWindow nao devolveu id\n"); return 0; }
      snprintf(expWin, sizeof expWin, "%s", id);
      printf("[video] janela exportada: %s\n", expWin); }
  }

  SIM(L, lsRegister, "LSRegister");
  SIM(L, lsAttach,   "LSGmainAttach");
  SIM(L, lsCall,     "LSCall");
  SIM(L, lsPayload,  "LSMessageGetPayload");
  // Soft: without them the error just stays without `magic` and without being freed, as it was before.
  *(void **)(&lsErroIniciar) = dlsym(L, "LSErrorInit");
  *(void **)(&lsErroLiberar) = dlsym(L, "LSErrorFree");
  // Soft like acbJanelaCustom: it is only used in cleaning up a half-way
  // registration; missing in a lib can't cost the whole video.
  *(void **)(&lsUnregister) = dlsym(L, "LSUnregister");
  SIM(G, loopNovo,   "g_main_loop_new");
  SIM(G, loopRodar,  "g_main_loop_run");
  SIM(G, loopParar,  "g_main_loop_quit");
  if (A) {
  SIM(A, acbCriar,    "AcbAPI_create");
  SIM(A, acbIniciar,  "AcbAPI_initialize");
  SIM(A, acbSink,     "AcbAPI_setSinkType");
  SIM(A, acbMidia,    "AcbAPI_setMediaId");
  SIM(A, acbEstado,   "AcbAPI_setState");
  SIM(A, acbJanela,   "AcbAPI_setDisplayWindow");
  // Does NOT use SIM: if this TV's lib doesn't have the symbol, the app goes on without zoom
  // instead of not starting. The crop is useful, but isn't worth the whole app.
  *(void **)(&acbJanelaCustom) = dlsym(A, "AcbAPI_setCustomDisplayWindow");
  if (!acbJanelaCustom) printf("[video] sem AcbAPI_setCustomDisplayWindow; zoom fica indisponivel\n");
  SIM(A, acbDestruir, "AcbAPI_destroy");
  SIM(A, acbConectar, "AcbAPI_connectDass");
  SIM(A, acbVideoData, "AcbAPI_setMediaVideoData");
  // Does NOT use SIM, for the same reason as AcbAPI_setCustomDisplayWindow just above.
  // webosbrew's firmware dumps show AcbAPI_setMediaAudioData missing
  // on webOS 3.4.0 (W16N, 2016) and present on 3.9.2 and 4.10. With SIM the
  // missing symbol took down all of video_iniciar() and the 2016 TV was left
  // with NO video path at all because of a diagnostic printf.
  *(void **)(&acbAudioData) = dlsym(A, "AcbAPI_setMediaAudioData");
  if (!acbAudioData) printf("[video] sem AcbAPI_setMediaAudioData; seguindo sem ele\n");
  }

  // The name MUST match the pattern of the app's LS2 role
  // (allowedNames: "com.webos.media.client.*"). Any other name is refused
  // by the hub and nothing after that happens.
  //
  // The fixed name is what uMS expects day to day. After a deploy that kills
  // the process without video_encerrar(), the hub still holds that name for a while
  // and the new startup falls into "LSRegister recusado" forever on the fixed name.
  // The suffix with the PID is the same allowed pattern and frees the trailer/player without
  // waiting for the hub to release the phantom registration.
  //
  // The alternative name continues to be tried on any refusal: we don't know
  // with what code the deploy case (the one that motivated the suffix) refused, because the
  // log didn't read the code properly. What limits the cost is the policy above.
  bus = NULL;
  erroLimpar();
  if (!lsRegister("com.webos.media.client.nuvio", &bus, ERRO)) {
    char alt[64];
    logErroLs("LSRegister nome fixo recusado");
    snprintf(alt, sizeof alt, "%s.%d", "com.webos.media.client.nuvio", (int)getpid());
    printf("[video] tentando %s\n", alt);
    bus = NULL;
    erroLimpar();
    if (!lsRegister(alt, &bus, ERRO)) {
      int cod = ERRO_U.e.code;
      logErroLs("LSRegister recusado");
      if (!regEstado.falhas) logContextoLs();
      lsreg_falhou(&regEstado, cod, SDL_GetTicks());
      if (cod == LSR_PERMISSION) regNegado = 1;
      erroLimpar();
      bus = NULL;
      return 0;
    }
  }
  if (!laco) laco = loopNovo(NULL, 0);
  erroLimpar();
  if (!lsAttach(bus, laco, ERRO)) {
    logErroLs("attach falhou");
    // Gives the name back to the hub: without this the registration stays stuck and the NEXT
    // attempt at video_iniciar falls into "LSRegister recusado" forever.
    erroLimpar();
    if (lsUnregister) lsUnregister(bus, ERRO);
    erroLimpar();
    bus = NULL;
    lsreg_falhou(&regEstado, 0, SDL_GetTicks());
    return 0;
  }
  erroLimpar();
  lsreg_deu_certo(&regEstado);
  regNegado = 0;
  // Own loop: LS2 requires a spinning GMainLoop, and spinning that in the drawing
  // loop would cost frames. The responses arrive on this thread and only touch
  // simple variables, read by the drawing without a lock.
  pthread_create(&fio, NULL, rodarLaco, NULL);

  if (A) {
    lerAjustesAcb();
    acb = acbCriar();
    acbIniciar(acb, tipoJogador, NV_APP_ID, (void *)acbNotificou);
    acbSink(acb, tipoSink);
  }
  ligado = 1;
  printf("[video] pronto (webOS %d, acb=%ld, janela=%s)\n",
         webosMaior(), acb, expWin[0] ? expWin : "-");
  fflush(stdout);
  return 1;
}

// --- automatic Dolby Vision fallback ---------------------------------------
//
// MEASURED on the OLED65C9, two DV files in MKV:
//   file A: without DolbyHdrInfo plays in HDR10; WITH the block it engages Dolby Vision.
//   file B: without the block plays normally (HDR10, with image); WITH the block it is
//              AUDIO ONLY, and the pipeline never reports videoInfo.
// Tested 8/"single" and 7/"dual" on file B: both break the same.
//
// Since we don't demux, there is no way to know in advance which of the two cases the
// source falls into — declaring blindly wins DV on one file and loses the PICTURE on the other,
// which is a bad trade. So the declaration becomes a BET WITH A DEADLINE: if the pipeline
// doesn't report videoInfo within NV_DV_PRAZO_MS, it reloads the same URL without the block.
// The cost is a few seconds on the file that doesn't accept it; the gain is never being left
// without an image because of a claim of ours.
#define NV_DV_PRAZO_MS 7000


// --- subtitle language read from the file itself -----------------------------
// See the note at the trigger point, right below the sourceInfo parse.
// START OF THE CREDITS, in seconds, or 0 when the file doesn't say.
//
// It comes from the Matroska final chapter, read in the SAME 320 KB descent that already
// fetched the tracks. It is the "correct marker" that was missing: without it, when the
// credits start can only be guessed, and the guess is off by minutes — too early
// steals the ending, too late it appears with the credits already rolling.
// Two values, not one: the NAME one is conclusive as soon as it is read; the POSITIONAL one
// depends on the duration, which is almost always still 0 when the header finishes
// being read (the MKV thread runs alongside the opening of the video session). Fixing
// the positional one there would give 0 always, and the rule would exist without ever applying.
static double creditosNomeado;   // chapter that identifies itself as credits
static double creditosUltimo;    // inicio do ultimo capitulo, seja qual for

double video_creditos(void) {
  double dur;
  if (creditosNomeado > 1.0) return creditosNomeado;
  dur = video_duracao();
  // The last chapter only counts as credits if it starts in the last quarter: on a
  // disc with a chapter every five minutes, the last one is just any scene.
  if (creditosUltimo > 1.0 && dur > 1.0 && creditosUltimo > dur * 0.75)
    return creditosUltimo;
  return 0.0;
}

static void *lerMkv(void *arg) {
  MkvFaixa fx[MKV_MAX_FAIXAS];
  MkvCap   caps[MKV_MAX_CAPS];
  char url[sizeof urlAtual];
  int n, i, j, casou = 0, nCaps = 0;
  (void)arg;

  snprintf(url, sizeof url, "%s", urlAtual);

  // PREFETCH (#92, v1.4.7): the start of the file was already read BEFORE the video
  // by mkvass. It serves here without an extra network request — with the video
  // playing and on the same CDN, which is precisely when the reporter's one refused.
  n = 0;
  { unsigned char *cab = NULL; long cabN = 0;
    if (mkvass_cabecalho(url, &cab, &cabN)) {
      n = mkv_faixas_do_trecho(cab, cabN, fx, MKV_MAX_FAIXAS, caps, MKV_MAX_CAPS, &nCaps);
      printf("[mkv] sonda pelo trecho da pre-busca (%ld bytes, sem rede): %d faixa(s)%s\n", cabN, n,
             n > 0 ? "" : " — Tracks nao coube, vai a rede");
      fflush(stdout);
      free(cab);
    } }
  if (n < 1) n = mkv_faixas_e_caps(url, fx, MKV_MAX_FAIXAS, caps, MKV_MAX_CAPS, &nCaps);
  if (nCaps > 0) {
    creditosNomeado = mkv_creditos_nomeados(caps, nCaps);
    creditosUltimo  = nCaps > 1 ? caps[nCaps - 1].inicio : 0.0;
    printf("[mkv] %d capitulos; creditos nomeados em %.0fs, ultimo \"%s\" em %.0fs\n",
           nCaps, creditosNomeado, caps[nCaps - 1].nome, creditosUltimo);
    fflush(stdout);
  }
  if (n < 1) {
    // Without this the only signal was a stdout line, which on the TV goes
    // nowhere — and the list stayed at "Legenda 1, Legenda 2" with nobody
    // knowing whether the file isn't MKV, whether the Range failed or whether the header goes
    // past the 2 MB we download.
    marco("mkv: nenhuma faixa lida (nao e MKV, ou Range falhou)");
    fioMkvVivo = 0; return NULL;
  }

  // NO MUTEX, and on purpose: this file doesn't have one. faixaLeg is already written
  // by the luna response thread and read by the drawing with no lock at all, and
  // introducing a lock only here would give false security — it would protect the write
  // and not the read. The possible damage is a label read halfway in ONE frame;
  // that is why each field is filled in one go, with a single snprintf, and the
  // label (which is what shows up) is written LAST, after the language.
  //
  // The trackNum in LG's sourceInfo is the ORDINAL among the file's subtitles,
  // NOT Matroska's TrackNumber (#92, measured: see mkv_casar_legendas). This
  // note said the opposite, and matching by TrackNumber shifted everything: the
  // TV's subtitle N received the codec and language of the TrackEntry numbered N — the
  // first matched nothing (no ASS badge, drawn by the TV), the second
  // became the video, the third the audio, and from there on each took what
  // belonged to the subtitle three positions before. mkvass harvested that same
  // wrong track: the reporter's "Italian" played the English lines.
  { int tv[NV_FAIXA_MAX], idx[NV_FAIXA_MAX], modo, nt = nLeg;
    if (nt > NV_FAIXA_MAX) nt = NV_FAIXA_MAX;
    for (i = 0; i < nt; i++) tv[i] = faixaLeg[i].numero;
    modo = mkv_casar_legendas(fx, n, tv, nt, idx);
    // DIAGNOSTIC that was missing in #92: without the two lists side by side in the log, the
    // shift looked like "the TV draws badly" and nobody saw it was the app.
    { int nArq = 0;
      for (j = 0; j < n; j++) {
        if (fx[j].tipo == 17) nArq++;
        printf("[mkv] faixa num=%d tipo=%d codec=%s idioma=%s nome=%s\n", fx[j].numero,
               fx[j].tipo, fx[j].codec, fx[j].idioma[0] ? fx[j].idioma : "-",
               fx[j].nome[0] ? fx[j].nome : "-");
      }
      // The COUNTS go in the line: "nenhum" with tv != file means the TV is
      // hiding (or the 320 KB chunk cutting off) tracks — and in that case
      // NO ASS track goes to the app's overlay, all stay with the TV.
      printf("[mkv] legendas da TV x arquivo: modo=%s (tv=%d, arquivo=%d, lista da TV %s)\n",
             modo == MKV_CASA_ORDINAL ? "ordinal" : modo == MKV_CASA_NUMERO ? "trackNumber" : "nenhum",
             nt, nArq, nLeg > NV_FAIXA_MAX ? "CORTADA em NV_FAIXA_MAX" : "inteira");
      if (modo == MKV_CASA_NADA && nt > 0) {
        char m[96];
        snprintf(m, sizeof m, "mkv: legendas nao casaram (tv=%d, arquivo=%d): ASS fica com a TV", nt, nArq);
        marco(m);
      } }
    for (i = 0; i < nt; i++) {
      VideoFaixa *f = &faixaLeg[i];
      int jaTemIdioma = f->idioma[0] != 0, ordinal = -1, k;
      const MkvFaixa *m;
      j = idx[i];
      printf("[mkv]   tv[%d] trackNum=%d idiomaTV=%s -> %s%d %s %s\n", i, f->numero,
             f->idioma[0] ? f->idioma : "-", j >= 0 ? "num=" : "sem par", j >= 0 ? fx[j].numero : 0,
             j >= 0 ? fx[j].codec : "", j >= 0 && fx[j].idioma[0] ? fx[j].idioma : "");
      if (j < 0) continue;
      m = &fx[j];
      for (k = 0; k < j; k++) if (fx[k].tipo == 17) ordinal++;
      ordinal++;
      // The codec and the ordinal ALWAYS go in (the sheet marks the ASS track by the codec
      // and mkvass harvests by the ordinal); language and name only when the TV's
      // sourceInfo didn't bring a language.
      snprintf(f->codec, sizeof f->codec, "%s", m->codec);
      f->ordinalMkv = ordinal;
      if (jaTemIdioma) continue;
      if (m->idioma[0] && strcmp(m->idioma, "und")) {
        snprintf(f->idioma, sizeof f->idioma, "%s", m->idioma);
        casou++;
      }
      // The track NAME ("Forced", "SDH", "Full") is what separates two subtitles
      // of the SAME language. Without it the owner sees "Portugues" three times and chooses in
      // the dark — and that is precisely the list he complained about.
      if (m->nome[0])
        snprintf(f->rotulo, sizeof f->rotulo, "%s%s%s",
                 f->idioma[0] ? i18n(ling_nome(f->idioma)) : "",
                 f->idioma[0] ? "  \xc2\xb7  " : "", m->nome);
      else if (f->idioma[0])
        snprintf(f->rotulo, sizeof f->rotulo, "%s", i18n(ling_nome(f->idioma)));
    }
    fflush(stdout); }
  { char m[64];
    snprintf(m, sizeof m, "mkv: %d faixas lidas, %d legendas com idioma", n, casou);
    marco(m); }
  printf("[mkv] %d legendas ganharam idioma\n", casou);
  fflush(stdout);
  fioMkvVivo = 0;
  return NULL;
}

static long  msDoLoad = 0;

static long agoraMs(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static int tocarInterno(const char *url, int comDV);

int video_tocar(const char *url) {
  dvRecuado = 0;
  falhou = 0; terminou = 0; audioNaoSup = 0;
  // NEW SOURCE, new decision: the "no HDR" was about the previous file.
  semDVForcado = 0;
  // New title: the previous one's marker doesn't apply. Without this a movie without
  // chapters would inherit the credits of the movie before — and the panel would rise at a
  // time with no relation to what is playing.
  creditosNomeado = creditosUltimo = 0.0;
  snprintf(urlAtual, sizeof urlAtual, "%s", url ? url : "");
  return tocarInterno(url, 1);
}

// Called once per frame. It exists only for the deadline above: without it the fallback
// would depend on the user noticing there is no image and leaving the screen.
void video_bombear(void) {
  // The ACB takes about 1.5 s to bind a session. If the user leaves and
  // reopens within that interval, the new loadCompleted finds bindVivo=1. Before,
  // it simply gave up forever; now the request stays pending.
  if (bindPendente && !bindVivo && acb && midia[0]) {
    bindPendente = 0;
    bindVivo = 1;
    if (pthread_create(&fioBind, NULL, prenderPlano, NULL) == 0)
      pthread_detach(fioBind);
    else {
      bindVivo = 0;
      bindPendente = 1;
    }
  }
  // MKV probe only with buffer headroom. 20 s ahead is the signal that the
  // source is delivering faster than the decoder consumes, and therefore that
  // there is spare bandwidth for the header's 320 KB.
  //
  // With the start of the file ALREADY READ by mkvass's prefetch (#92, v1.4.7) the
  // probe costs no network: it fires right away, and the automatic subtitle decides in the
  // sourceInfo instead of waiting for the 20 s of buffer.
  if (mkvPendente && !fioMkvVivo && urlAtual[0] &&
      (bufferSeg - posSeg >= 20.0 || mkvass_cabecalho(urlAtual, NULL, NULL)))
    video_sondar_mkv_agora();
  // Pending advance that has already rested.
  if (seekEm && SDL_GetTicks() >= seekEm) {
    Uint32 q = seekEm; seekEm = 0; (void)q;
    seekAgora(seekAlvo);
  }
  // PIPELINE RECOVERY, on the main thread. See the note in `recuperando`.
  if (recuperando) {
    double alvo = retomarEm;
    recuperando = 0;
    marco("recarregando a fonte");
    if (tocarInterno(urlAtual, !semDVForcado) && alvo > 1.0) {
      // The seek only applies after the load; keeping the target and letting
      // loadCompleted apply it avoids sending a position to a pipeline that
      // doesn't exist yet.
      posAoCarregar = alvo;
    }
  }
  // The deadline fallback was REMOVED because it didn't work: the trigger was "the pipeline
  // didn't report videoInfo", and uMS reports videoInfo, sourceInfo and
  // loadCompleted normally even on files that end up without an image. Measured:
  // videoInfo 3840x1606 hdrType=DolbyVision and loadCompleted at 3212ms, black
  // screen with audio running. There is no DISPLAYED FRAME signal in uMS — the
  // currentTime advances driven by the audio.
  //
  // The function stays because the per-frame beat is useful as soon as a
  // better signal exists (frame counter, or the profile read from the MKV itself).
  (void)dvNaCarga; (void)dvRecuado; (void)viuVideo;
  (void)msDoLoad; (void)urlAtual; (void)agoraMs; (void)tocarInterno;
}

// CABECALHOS EXIGIDOS PELO ADDON, ver video.h.
static char cabsHttp[1024];
void video_definir_cabecalhos(const char *cabs) {
  snprintf(cabsHttp, sizeof cabsHttp, "%s", cabs ? cabs : "");
}

// Builds the "httpHeader" of the load payload from the "Name: value" lines.
//
// WHERE THIS KEY COMES FROM, because it isn't in public documentation: it was
// read on the device itself. In /usr/lib/libcbe.so, the media_option table of
// umediaclient_impl.cc has "httpHeader" between
// "usePipelinePreload" and "bufferControl" — sibling of "useSeekableRanges" and
// "bufferControl", which are exactly the ones this payload already uses and that
// work. And /usr/lib/libpf-1.0.so consumes PF_HTTP_HEADER_REFERRER,
// PF_HTTP_HEADER_USER_AGENT and PF_HTTP_HEADER_COOKIES, which are the three fields
// below.
//
// METHOD THAT DIDN'T WORK, recorded so nobody repeats it: searching for the keys in the
// umediaserver binary gives ZERO — and gives zero also for "bufferControl" and
// "useSeekableRanges", which demonstrably work. The one that parses is libcbe, and
// not umediaserver. And `luna-send` over ssh prints NO response at all on this
// TV, not even from getSystemTime, so it doesn't work as a probe either.
static void montarHttpHeader(char *dst, unsigned tam) {
  char copia[1024], ref[320], ua[320], ck[320];
  char *l, *ctx = NULL;
  int algum = 0;
  dst[0] = 0; ref[0] = 0; ua[0] = 0; ck[0] = 0;
  if (!cabsHttp[0]) return;
  snprintf(copia, sizeof copia, "%s", cabsHttp);
  for (l = strtok_r(copia, "\n", &ctx); l; l = strtok_r(NULL, "\n", &ctx)) {
    char *d = strchr(l, ':');
    char *v;
    if (!d) continue;
    *d = 0;
    v = d + 1;
    while (*v == ' ') v++;
    if (!strcasecmp(l, "referer") || !strcasecmp(l, "referrer"))
      snprintf(ref, sizeof ref, "%s", v);
    else if (!strcasecmp(l, "user-agent"))
      snprintf(ua, sizeof ua, "%s", v);
    else if (!strcasecmp(l, "cookie") || !strcasecmp(l, "cookies"))
      snprintf(ck, sizeof ck, "%s", v);
    // Origin and any other stay out: libpf only consumes these three, and
    // inventing a field in the payload is the kind of thing uMS ignores silently.
  }
  if (!ref[0] && !ua[0] && !ck[0]) return;
  // THE RIGHT FORM IS THE NESTING, and it was MEASURED on the C9 on 09/18 — there is no public
  // documentation for this.
  //
  // What works is  option.transmission.httpHeader.referer . I tested six
  // forms on the device, all with the same channel and the same Referer, and only this one
  // makes the pipeline play:
  //
  //   {"httpHeader":{"referer":...}}                  -> errorCode 203
  //   {"httpHeader":"Referer: ..."}                   -> errorCode 203
  //   {"httpHeader":{"Referer":...}}  (uppercase)     -> errorCode 203
  //   {"referer":...} loose in option                 -> errorCode 203
  //   {"option":{"httpHeader":{...}}}                 -> errorCode 203
  //   {"transmission":{"httpHeader":{"referer":...}}} -> errorCode 0, PLAYS
  //
  // "errorCode 203" is "AV Type Not Founded": the pipeline fetched the 403 page
  // instead of the video. With the right form the log shows the buffer rising
  // (endTime 0 -> 5 -> 11 -> 17 -> 23 s) and no error line after the load.
  //
  // The name "httpHeader" came from libcbe.so's media_option table and the fields
  // of PF_HTTP_HEADER_REFERRER/_USER_AGENT/_COOKIES from libpf-1.0.so. What
  // was missing was the parent: "transmission", which is in the same table.
  //
  // MEASURED: only "referer" was proven playing. "userAgent" and "cookies" go
  // along because libpf consumes them with the same prefix, but there is no case here
  // that depends on them — if one day an addon requires it, check before assuming.
  { int u = snprintf(dst, tam, "\"transmission\":{\"httpHeader\":{");
    if (ref[0]) { u += snprintf(dst + u, tam - u, "%s\"referer\":\"%s\"", algum++ ? "," : "", ref); }
    if (ua[0])  { u += snprintf(dst + u, tam - u, "%s\"userAgent\":\"%s\"", algum++ ? "," : "", ua); }
    if (ck[0])  { u += snprintf(dst + u, tam - u, "%s\"cookies\":\"%s\"", algum++ ? "," : "", ck); }
    snprintf(dst + u, tam - u, "}},");
  }
  printf("[video] httpHeader no load: %s\n", dst); fflush(stdout);
}

static int tocarInterno(const char *url, int comDV) {
  // 8 KB AND NOT 2: the source URL goes up to 4096 (Stream.url) and Pluto TV's
  // carries ~1.7 KB of query with JWT. With 2048 the snprintf CUT the JSON in the middle
  // and uMS responded `Method "load" for category "/" was not handled` — which
  // reads as "the service vanished", not as "I sent half a JSON". MEASURED
  // on the C9 on 09/18 with two Pluto channels. The size check right
  // below turns the next overflow into a named error.
  char carga[8192];
  unsigned minhaSessao;
  if (!ligado && !video_iniciar()) return 0;
  video_parar();
  minhaSessao = ++sessao;
  viuVideo = 0;
  // The applied rectangle belongs to the SESSION: without zeroing it, a new session that computes the
  // same rect would fall into "it's already this one" and never get to send anything to the plane.
  // (semUms does NOT zero: if this TV doesn't understand the source crop, it doesn't start
  // understanding it on the next title, and insisting only risks the image again.)
  fonX = -1; dstX = dstY = dstW = dstH = -1;
  posSeg = durSeg = bufferSeg = 0; tocando = pronto = 0; midia[0] = 0;
  bufferandoDesde = 0;
  nAudio = nLeg = 0; audioAtual = 0; legAtual = -1; vidAtmos = 0;
  legUrlAtual[0] = 0; mkvPendente = 0;
  snprintf(vidHdr, sizeof vidHdr, "none");
  seiX0 = seiX1 = seiX2 = seiY0 = seiY1 = seiY2 = 0;
  seiBrancoX = seiBrancoY = seiMinLum = seiMaxLum = seiMaxCLL = seiMaxFALL = 0;
  vuiPrim = vuiTrans = vuiMatriz = 2;
  // The DV claim of the chosen source survives the reset: it is what the bind
  // describes to tv.display. Without it, every session would be born "none".
  vidDV = dvPedido;
  cronPediu = 1; cronLoad = 0; cronQuadro = 0;
  clock_gettime(CLOCK_MONOTONIC, &t0Pedido);
  // windowId "window_id_dummy" is NOT decoration: with an empty string the load responds
  // returnValue:true, allocates mediaId and never fetches the file. A mute failure.
  // DolbyHdrInfo: this is how Kodi announces Dolby Vision to this same pipeline
  // (xbmc/cores/VideoPlayer/MediaPipelineWebOS.cpp):
  //   contents["DolbyHdrInfo"]["encryptionType"] = "clear"
  //   contents["DolbyHdrInfo"]["profileId"]      = dovi.dv_profile
  //   contents["DolbyHdrInfo"]["trackType"]      = el_present_flag ? "dual" : "single"
  //
  // A DIFFERENCE THAT MAY INVALIDATE ALL OF THIS, and that is why it is an EXPERIMENT: Kodi
  // demuxes with ffmpeg and DELIVERS BUFFERS via option.externalStreamingInfo, where
  // that block lives. We pass a URI and the TV does HTTP, demux and decode.
  // Declaring the block in URI mode may be silently ignored — and the only way
  // to know is to measure the hdrType that comes back.
  //
  // profileId 8 / "single" is what Kodi declares AFTER converting profile 7,
  // not what the file has. Since we don't demux, we don't know the real profile; that is
  // why the values are adjustable by environment variable so we can test
  // 7/"dual" against 8/"single" on the same file without recompiling.
  char dolby[192] = "";
  dvNaCarga = 0;
  if (dvPedido && comDV) {
    // The values also come from /tmp/nuvio-dv.conf ("<profile> <track>", e.g.
    // "7 dual"), because the app is launched by SAM and there is no way to pass an environment
    // variable through there. Without the file, the environment applies and then the default.
    static char pArq[16], tArq[16];
    const char *perfil = getenv("NUVIO_DV_PROFILE");
    const char *trilha = getenv("NUVIO_DV_TRACK");
    { FILE *f = fopen("/tmp/nuvio-dv.conf", "r");
      if (f) {
        pArq[0] = tArq[0] = 0;
        if (fscanf(f, "%15s %15s", pArq, tArq) >= 1) {
          if (pArq[0]) perfil = pArq;
          if (tArq[0]) trilha = tArq;
        }
        fclose(f);
      } }
    // OFF BY DEFAULT, and the reason is measured:
    //
    //   file A: without the block plays in HDR10; WITH the block it engages Dolby Vision.
    //   several others: without the block they play normally; WITH the block they have NO IMAGE
    //                  (one even showed the first frame and froze, with the
    //                  audio running).
    //
    // Gaining DV on one file and losing the image on several is a bad trade. And there is no
    // way to choose automatically: I tried a deadline that would reload without the block if
    // the pipeline didn't report video, and it DOESN'T WORK — uMS reports videoInfo
    // (3840x1606, hdrType DolbyVision) and loadCompleted normally even when
    // no frame reaches the plane. "Reported" is not "displayed", and there is no
    // frame-advancing signal in uMS: currentTime moves with the audio.
    //
    // So it becomes OPT-IN, to experiment file by file:
    //   echo "8 single" > /tmp/nuvio-dv.conf   (or "7 dual")
    //   rm /tmp/nuvio-dv.conf                  goes back to safe
    // The definitive path is to know the file's real profile before claiming
    // anything: read the MKV header via HTTP Range and find the
    // BlockAdditionMapping with dvcC/dvvC, which is where Matroska keeps this.
    if (!perfil || !*perfil || !strcmp(perfil, "off")) {
      /* no declaration: known and safe behavior */
    } else {
      snprintf(dolby, sizeof dolby,
               "\"externalStreamingInfo\":{\"contents\":{\"DolbyHdrInfo\":{"
               "\"encryptionType\":\"clear\",\"profileId\":%s,\"trackType\":\"%s\"}}},",
               (perfil && *perfil) ? perfil : "8",
               (trilha && *trilha) ? trilha : "single");
      printf("[video] DolbyHdrInfo declarado: %s\n", dolby); fflush(stdout);
      dvNaCarga = 1;
    }
  }
  { char hh[768];
    montarHttpHeader(hh, sizeof hh);
  snprintf(carga, sizeof carga,
      "{\"payload\":{\"option\":{\"useSeekableRanges\":true,"
      "\"appId\":\"" NV_APP_ID "\","
      "%s%s"
      "\"bufferControl\":{\"userBufferCtrl\":false},"
      "\"windowId\":\"%s\"}},"
      "\"uri\":\"%s\",\"type\":\"media\"}",
      dolby, hh,
      // On the ACB path the id is any marker (it just can't be empty,
      // see above); on webOS 5 it is the REAL address of the exported plane and a
      // wrong value here leaves the video with nowhere to go.
      expWin[0] ? expWin : "window_id_dummy",
      url);
    if (strlen(carga) >= sizeof carga - 1) {
      printf("[video] carga do load nao coube em %zu bytes (URL de %zu): recusando\n",
             sizeof carga, strlen(url));
      fflush(stdout);
      falhou = 1;
      return 0;
    } }
  printf("[video] URL: %s\n", url); fflush(stdout);
  msDoLoad = agoraMs();
  chamarCtx("load", carga, aoCarregar, (void *)(uintptr_t)minhaSessao);
  return 1;
}

void video_parar(void) {
  char b[128];
  // Also invalidates the session still waiting for the load's return. That
  // was the open -> leave -> open case that hung: there was no mediaId to
  // unload, but the old callback was still alive and contaminated the new one.
  sessao++;
  bindPendente = 0;
  recuperando = 0; retomarEm = posAoCarregar = 0.0;
  audioAoCarregar = legAoCarregar = -1;
  legUrlAoCarregar[0] = 0;
  pausaPedida = 0; seekEm = 0; mkvPendente = 0;
  if (ligado && midia[0]) {
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\"}", midia);
    chamar("unload", b, soLog);
  }
  midia[0] = 0; tocando = pronto = 0; falhou = 0; audioNaoSup = 0;
}

void video_pausar(int pausado) {
  char b[128];
  if (!ligado || !midia[0]) return;
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\"}", midia);
  chamar(pausado ? "pause" : "play", b, soLog);
  tocando = !pausado;
  pausaPedida = pausado;
}

void video_volume(int pct) {
  char b[128];
  if (!ligado || !midia[0]) return;
  if (pct < 0) pct = 0; else if (pct > 100) pct = 100;
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"volume\":%d}", midia, pct);
  chamar("setVolume", b, soLog);
}

// ADVANCE WITH REST.
//
// Measured on the TV: holding the arrow produced FOUR seeks in 0.8 s (16 s, 26 s, 36 s,
// 46 s) — four range requests in a row to the same source, and ~71 s later the
// pipeline died. It isn't proven that one causes the other, but sending four
// positions when the owner wanted ONE is wasteful anyway: the first three
// are discarded as soon as the fourth arrives.
//
// The DISPLAYED position changes at once (otherwise the bar doesn't respond to the press); what
// waits for the rest is the command to the pipeline.
#define SEEK_REPOUSO_MS 350

void video_buscar(double segundos) {
  if (!ligado || !midia[0]) return;
  if (segundos < 0) segundos = 0;
  posSeg = segundos;
  seekAlvo = segundos;
  seekEm = SDL_GetTicks() + SEEK_REPOUSO_MS;
}

// Actually sends. Called by video_bombear when the rest expires.
static void seekAgora(double segundos) {
  char b[192];
  if (!ligado || !midia[0]) return;
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"position\":%d}",
           midia, (int)(segundos * 1000.0));
  chamar("seek", b, soLog);
  { char m[48]; snprintf(m, sizeof m, "seek para %ds", (int)segundos); marco(m); }
}

// The hardware plane's rectangle. It is HERE that the zoom modes happen:
// the video is not an element with `transform: scale()` as in the web app — it is a
// plane behind the GL surface, and enlarging means sending a rectangle BIGGER
// than the screen, with negative x/y, and letting the excess go off the edge. It is the
// same result as the web's transform: the black bar embedded in the frame leaves the
// visible area instead of being (impossibly) cropped by object-fit.
//
// The rectangle CANNOT exceed the screen. MEASURED: sending the ACB a rectangle with
// a negative origin or larger than the panel (which was how I tried to enlarge) does NOT
// crop anything — the plane simply GOES BLANK, and the screen is black in every mode
// with scaling, with an image only in ORIGINAL, the only one where the scale is 1. The
// acbJanela receives ONE rectangle, the DESTINATION one, and there is no source crop
// there; a hardware plane doesn't discard the excess the way the
// browser's compositor does with transform: scale(). What enlarges is video_janela_fonte
// below, cropping the SOURCE.
void video_janela(int x, int y, int w, int h) {
  long tarefa = 0;
  int cheia = (x == 0 && y == 0 && w == 1920 && h == 1080);
  if (w < 1 || h < 1) return;
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > 1920) w = 1920 - x;
  if (y + h > 1080) h = 1080 - y;
  if (w < 1 || h < 1) return;
  if (x == janX && y == janY && w == janW && h == janH) return;  // without repeating the same rect every frame
  janX = x; janY = y; janW = w; janH = h;
  // The simple window changes the plane without going through the source/destination pair — the cache
  // would stop reflecting what is applied and would swallow the next identical call
  // (that was the "Blue restores the UI but the video stays at the PiP size": the
  // full-screen pair was equal to the last one sent, and the dedup discarded it).
  fonX = -1; dstX = -1;
  if (!ligado || !midia[0]) return;   // without pinned media, applying would be in a void
  if (!acb && !expWin[0]) return;
  printf("[video] janela %d,%d %dx%d cheia=%d\n", x, y, w, h, cheia);
  fflush(stdout);
  if (expWin[0]) {
    // src NULL = the whole frame. What crops the source is video_janela_fonte.
    SDL_Rect dst; dst.x = x; dst.y = y; dst.w = w; dst.h = h;
    printf("[video] janela exportada -> %d\n", sdlExpJanela(expWin, NULL, &dst));
    fflush(stdout);
    return;
  }
  acbJanela(acb, x, y, w, h, cheia, &tarefa);
}

// uMS's response to setDisplayWindow, LOGGED — and ACTED ON.
//
// The source/destination signature hasn't been confirmed on this TV yet (the
// ls-monitor was left for later, the TV was busy). If it is wrong, the
// request is refused and the plane stays with the previous rectangle — that is, the
// symptom would again be "black screen on zoom", which is exactly the error this
// round fixed. So the refusal can't pass in silence: at the first
// returnValue:false the module GIVES UP on the uMS path and goes back to acbJanela at
// full screen. The zoom is lost, which is a feature; the image is not lost,
// which is the movie. Erring on the side of continuing to show video is the only
// defensible choice while this hasn't been measured.
static int semUms;   // 1 after uMS refused setDisplayWindow

static int aoJanela(LSHandle *h, LSMessage *m, void *u) {
  const char *p = lsPayload(m);
  (void)h; (void)u;
  printf("[video] setDisplayWindow -> %s\n", p ? p : "(nulo)");
  fflush(stdout);
  if (p && strstr(p, "\"returnValue\":false")) {
    long tarefa = 0;
    semUms = 1;
    printf("[video] uMS recusou o recorte de fonte; voltando a tela cheia pelo ACB\n");
    fflush(stdout);
    janX = janY = 0; janW = 1920; janH = 1080;
    if (acb) acbJanela(acb, 0, 0, 1920, 1080, 1, &tarefa);
  }
  return 1;
}

// A REAL ZOOM: crops the SOURCE and keeps the destination inside the screen.
//
// uMS accepts both rectangles in the same call — `source` in DECODED FRAME
// coordinates and `destination` in screen coordinates. Enlarging then
// is not inflating the destination (which blanks the plane), but asking for a SMALLER piece of
// the source for the same destination: that is how the black bar embedded in the frame leaves the
// visible area. It is the same image the web produces with transform: scale(), only
// calculated on the right side of the scaler.
//
// Keeps acbJanela for the full-screen case without a crop, which already worked.
void video_recorte_reaplicar(void) {
  long tarefa = 0;
  if (fonX < 0 || !ligado || !midia[0] || !acb || !acbJanelaCustom) return;
  printf("[video] recorte repetido: fonte %d,%d %dx%d -> destino %d,%d %dx%d -> %d\n",
         fonX, fonY, fonW, fonH, dstX, dstY, dstW, dstH,
         acbJanelaCustom(acb, fonX, fonY, fonW, fonH, dstX, dstY, dstW, dstH,
                         (dstX == 0 && dstY == 0 && dstW == 1920 && dstH == 1080), &tarefa));
  fflush(stdout);
}

void video_janela_fonte(int sx, int sy, int sw, int sh,
                        int dx, int dy, int dw, int dh) {
  char b[420];
  int cheia;
  if (sw < 2 || sh < 2 || dw < 1 || dh < 1) return;
  // uMS has already refused once in this session: don't insist. Each new attempt
  // would be another chance of leaving the plane in a state with no image.
  if (semUms) { video_janela(dx, dy, dw, dh); return; }
  // Destination pinned to the screen: the same limit that applies to acbJanela.
  if (dx < 0) { dw += dx; dx = 0; }
  if (dy < 0) { dh += dy; dy = 0; }
  if (dx + dw > 1920) dw = 1920 - dx;
  if (dy + dh > 1080) dh = 1080 - dy;
  if (dw < 1 || dh < 1) return;
  cheia = (dx == 0 && dy == 0 && dw == 1920 && dh == 1080);
  if (sx == fonX && sy == fonY && sw == fonW && sh == fonH &&
      dx == dstX && dy == dstY && dw == dstW && dh == dstH) return;
  fonX = sx; fonY = sy; fonW = sw; fonH = sh;
  dstX = dx; dstY = dy; dstW = dw; dstH = dh;
  janX = dx; janY = dy; janW = dw; janH = dh;   // the bind's reapply uses these
  if (!ligado || !midia[0]) return;
  // Format of com.webos.service.tv.display: `sourceInput` is the crop in the
  // decoded frame, `displayOutput` the rectangle on screen, `sink` MAIN
  // because the video goes to the main plane (the secondary one is the PIP).
  snprintf(b, sizeof b,
           "{\"sink\":\"MAIN\",\"fullScreen\":%s,"
           "\"sourceInput\":{\"x\":%d,\"y\":%d,\"width\":%d,\"height\":%d},"
           "\"displayOutput\":{\"x\":%d,\"y\":%d,\"width\":%d,\"height\":%d}}",
           cheia ? "true" : "false", sx, sy, sw, sh, dx, dy, dw, dh);
  printf("[video] fonte %d,%d %dx%d -> destino %d,%d %dx%d\n",
         sx, sy, sw, sh, dx, dy, dw, dh);
  fflush(stdout);
  // webOS 5+: the crop lives in the exported window. `org` is the whole frame,
  // `src` the requested piece and `dst` the rectangle on screen — the same three roles
  // as tv.display's sourceInput/displayOutput, only said to SDL.
  if (expWin[0]) {
    SDL_Rect org, src, dst;
    org.x = 0;  org.y = 0;  org.w = vidW > 0 ? vidW : 1920; org.h = vidH > 0 ? vidH : 1080;
    src.x = sx; src.y = sy; src.w = sw; src.h = sh;
    dst.x = dx; dst.y = dy; dst.w = dw; dst.h = dh;
    if (sdlExpRecorte && sdlExpRecorte(expWin, &org, &src, &dst)) return;
    // Refused (or doesn't even exist): fall back to full screen without a crop by the same
    // rule as the ACB — the zoom is lost, not the image.
    printf("[video] janela exportada recusou o recorte; sem zoom\n"); fflush(stdout);
    semUms = 1;
    video_janela(dx, dy, dw, dh);
    return;
  }
  // The path is the ACB, not luna directly: the hub refuses the app on tv.display.
  if (acbJanelaCustom && acb) {
    long tarefa = 0;
    int r = acbJanelaCustom(acb, sx, sy, sw, sh, dx, dy, dw, dh, cheia, &tarefa);
    printf("[video] acb janela custom -> %d\n", r); fflush(stdout);
    if (r) return;
    printf("[video] acb recusou o recorte; voltando a tela cheia\n"); fflush(stdout);
  }
  semUms = 1;
  video_janela(dx, dy, dw, dh);
  (void)b; (void)aoJanela;
}

double video_pos(void)      { return posSeg; }
double video_duracao(void)  { return durSeg; }
double video_buffer_fim(void) { return bufferSeg; }
int    video_tocando(void)  { return tocando; }
int    video_pronto(void)   { return pronto; }
// There is loaded media. The hole in the surface uses THIS and not loadCompleted:
// opening the hole early costs nothing (behind it only the video plane exists) and
// waiting for the event would leave the screen drawn over the video if the event
// changes name or doesn't come.
int    video_ativo(void)    { return midia[0] != 0; }
// Real pipeline error on the current source ("Playing error" and the like). Zeroed on the
// next video_tocar. The channel watchdog uses this to switch source —
// without the flag, a pipeline that loads and then dies would never trigger the
// next one on the list.
int    video_falhou(void)   { return falhou; }
int    video_audio_nao_suportado(void) { return audioNaoSup; }
int    video_terminou(void) { return terminou; }
unsigned video_bufferando_ms(void) {
  Uint32 d = bufferandoDesde;
  if (!d) return 0;
  // 1 and not 0 when the stamp just went out: 0 is the reserved answer for
  // "not buffering", and returning it in the first millisecond would say the
  // opposite of what happened.
  { Uint32 v = SDL_GetTicks() - d; return v ? (unsigned)v : 1u; }
}

int  video_n_audio(void)   { return nAudio; }
int  video_n_legenda(void) { return nLeg; }
const VideoFaixa *video_audio(int i)   { return (i >= 0 && i < nAudio) ? &faixaAudio[i] : NULL; }
const VideoFaixa *video_legenda(int i) { return (i >= 0 && i < nLeg) ? &faixaLeg[i] : NULL; }
int video_legenda_ordinal_mkv(int i) { return (i >= 0 && i < nLeg) ? faixaLeg[i].ordinalMkv : -1; }

// See video.h. Derived from the two signals that already exist, with no new state: the
// probe "came back" when it is neither pending nor running. Before the sourceInfo the
// two are 0 and this would say "came back" — but then nLeg is also 0 and there is no track
// to choose, so nobody asks.
int video_mkv_sondado(void) {
  if (!urlAtual[0] || fonteMp4) return 2;
  return (mkvPendente || fioMkvVivo) ? 0 : 1;
}

// Fires the probe NOW, outside video_bombear's buffer trigger. Called
// by the subtitles sheet (#92, webOS 25): the person chose a track and the
// ordinal only exists after the probe — waiting for 20 s of buffer that on a
// slow source never arrive left the ASS track with the TV in silence, without a line
// of log saying why. The 320 KB compete with the buffer (measured), but
// mkvass's harvest that follows asks for more than that.
void video_sondar_mkv_agora(void) {
  if (!mkvPendente || fioMkvVivo || !urlAtual[0]) return;
  mkvPendente = 0;
  fioMkvVivo = 1;
  printf("[mkv] sonda do cabecalho disparada (buffer %.0f s a frente)\n", bufferSeg - posSeg);
  fflush(stdout);
  if (pthread_create(&fioMkv, NULL, lerMkv, NULL) != 0) fioMkvVivo = 0;
  else pthread_detach(fioMkv);
}
int  video_audio_atual(void)   { return audioAtual; }
int  video_legenda_atual(void) { return legAtual; }
int  video_tem_atmos(void)        { return vidAtmos; }
// The BADGE now comes from the PIPELINE, not from the source's claim.
//
// `vidDV` is what the addon CLAIMED about the URL, and it remains what the bind
// describes to tv.display (montarVideoData reads vidDV, not this function) — there the
// claim is the only information available before there is an image, and without it
// there is no way to ask for Dolby Vision. But for the BADGE it is the wrong source: it is
// MEASURED on this TV that an MKV announced as DV comes back with hdrType "HDR10" in
// videoInfo. Tying the badge to the claim made the screen announce Dolby Vision on
// top of an HDR10 stream — and a badge that lies is worse than no badge, because it is
// what the owner trusts to know whether he got the good version.
//
// Before videoInfo arrives, vidHdr is "none" and the answer is 0: no badge for
// a few seconds is honest; a badge that appears and then contradicts itself is not.
int  video_tem_dolby_vision(void) {
  return !strcasecmp(vidHdr, "DolbyVision") || !strcasecmp(vidHdr, "dolby_vision");
}
// Raw hdrType from the pipeline, so the screen can say "HDR10" when it is HDR10
// instead of staying silent. "none" when the stream is SDR or not yet known.
const char *video_hdr(void)       { return vidHdr; }
int  video_largura(void)          { return vidW; }
int  video_altura(void)           { return vidH; }

// See the "BLACK SCREEN WITH AUDIO PLAYING" block in video.h. Reuses the
// machinery of `recuperando`, which already knows how to reload the source and go back to the
// position — reimplementing the reload here would be a second path for the
// same thing, and the load must happen on the main thread.
// webOS's tv.display has the sourceInput/displayOutput pair: asking for a
// SMALLER piece of the frame for the same destination is a real crop.
int  video_recorte_fonte(void) { return 1; }

int  video_pode_forcar_sdr(void) { return urlAtual[0] != 0; }
void video_forcar_sdr(void) {
  if (!urlAtual[0]) return;
  semDVForcado = 1;
  if (recuperando) return;            // a reload is already on its way
  recuperando = 1;
  retomarEm = posSeg;
  printf("[video] pedido manual: recarregar sem HDR em %.1fs "
         "(hdr do pipeline=%s, fonte afirmava DV=%d)\n",
         posSeg, vidHdr, dvPedido);
  fflush(stdout);
}

void video_definir_dv(int dv) { dvPedido = dv ? 1 : 0; }

void video_escolher_audio(int i) {
  char b[192];
  const VideoFaixa *f = video_audio(i);
  if (!ligado || !midia[0] || !f) return;
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"type\":\"audio\",\"index\":%d}",
           midia, f->numero);
  chamar("selectTrack", b, soLog);
  audioAtual = i;
}

void video_escolher_legenda(int i) {
  char b[192];
  if (!ligado || !midia[0]) return;
  if (i < 0) {
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"enable\":false}", midia);
    chamar("setSubtitleEnable", b, soLog);
    legAtual = -1;
    return;
  }
  { const VideoFaixa *f = video_legenda(i);
    if (!f) return;
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"enable\":true}", midia);
    chamar("setSubtitleEnable", b, soLog);
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"type\":\"text\",\"index\":%d}",
             midia, f->numero);
    chamar("selectTrack", b, soLog);
    legAtual = i;
    legUrlAtual[0] = 0;   // went back to a track of the file
    aplicarEstilo(); }
}

// The chosen style, kept because the PIPELINE IS BORN ON EVERY LOAD and inherits
// nothing from the previous video. Reapplied in loadCompleted and whenever the subtitle is
// (re)selected.
static VideoLegendaEstilo estilo = { 100, 0, 0, 5, 2, 0, 0, 0 };
static int temEstilo;

static void aplicarEstilo(void) {
  char b[256];
  if (!ligado || !midia[0] || !temEstilo) return;
  /* Embedded still belongs to uMS: reduces the percentage to the five steps. */
  { int p=estilo.tamanho, t=p<=70?0:p<=100?1:p<=130?2:p<=165?3:4;
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"fontSize\":%d}", midia, t);
    chamar("setSubtitleFontSize", b, soLog); }
  { int c = estilo.cor;
    if (c < 0 || c >= VIDEO_LEG_NCORES) c = 0;
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"charColor\":\"%s\"}",
             midia, VIDEO_LEG_CORES[c]);
    chamar("setSubtitleCharacterColor", b, soLog); }
  // Opacity OF THE LETTER, separate from the background's. The handler exists in the C9's
  // firmware (`setSubtitleCharacterOpacity`) and takes 0..255. Three levels avoid an
  // endless sheet on the remote control and keep the text legible over video.
  { int op = estilo.opacidade == 3 ? 64 : estilo.opacidade == 2 ? 128
           : estilo.opacidade == 1 ? 191 : 255;
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"charOpacity\":%d}", midia, op);
    chamar("setSubtitleCharacterOpacity", b, soLog); }
  // The background is the color+opacity pair: without declaring the color, changing only the opacity
  // has nothing to reveal.
  { int f = estilo.fundo; if (f < 0) f = 0; if (f > 4) f = 4;
    int op = f == 4 ? 255 : f * 64;
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"bgColor\":\"black\"}", midia);
    chamar("setSubtitleBackgroundColor", b, soLog);
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"bgOpacity\":%d}", midia, op);
    chamar("setSubtitleBackgroundOpacity", b, soLog); }
  // uMS has eight levels; Enhanced's -20..50 scale is approximated here.
  { int p = (estilo.posicao + 25) / 10;
    if (p < 0) p = 0; if (p > 7) p = 7;
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"position\":%d}", midia, p - 3);
    chamar("setSubtitlePosition", b, soLog); }
  // VERIFIED ON SCREEN: "uniform" draws an outline around the letters.
  // "none" is the no-border one. uMS's return doesn't serve as proof here — it
  // responded returnValue:true even for made-up values.
  { const char *ed = estilo.borda == 2 ? "dropShadow"
                   : (estilo.borda == 1 ? "uniform" : "none");
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"charEdgeType\":\"%s\"}",
             midia, ed);
    chamar("setSubtitleCharacterEdge", b, soLog); }
  // Also send zero: without this, setting the delay back to 0 left the last
  // non-zero value in uMS until the next playback.
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"sync\":%d}", midia, estilo.atrasoMs);
  chamar("setSubtitleSync", b, soLog);
}

void video_legenda_estilo(const VideoLegendaEstilo *e) {
  if (!e) return;
  estilo = *e;
  temEstilo = 1;
  aplicarEstilo();
}

void video_definir_mp4(int ehMp4) { fonteMp4 = ehMp4; }

void video_legenda_externa(const char *url) {
  char b[1400], reconhecivel[1024];
  if (!ligado || !midia[0] || !url || !*url) return;
  // uMS downloads and syncs by itself — the app just points. It is what allows using
  // an OpenSubtitles subtitle on a file that carries no embedded one. On this
  // LG, URI /file/123 produced errorCode 210 "Unknown Subtitle"; the SAME
  // file served as /file/123.srt is recognized by its format.
  video_normalizar_url_legenda(url, reconhecivel, sizeof reconhecivel);
  snprintf(b, sizeof b,
           "{\"mediaId\":\"%s\",\"uri\":\"%s\",\"preferredEncodings\":[\"UTF-8\"]}",
           midia, reconhecivel);
  chamar("setSubtitleSource", b, soLog);
  snprintf(legUrlAtual, sizeof legUrlAtual, "%s", reconhecivel);
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"enable\":true}", midia);
  chamar("setSubtitleEnable", b, soLog);
  aplicarEstilo();
  printf("[video] legenda externa: %.80s\n", reconhecivel);
  fflush(stdout);
}

void video_encerrar(void) {
  if (!ligado) return;
  video_parar();
  if (acb) { acbDestruir(acb); acb = 0; }
  if (expWin[0] && sdlExpDestruir) { sdlExpDestruir(expWin); expWin[0] = 0; }
  if (laco) loopParar(laco);
  if (bus && lsUnregister) {
    erroLimpar();
    lsUnregister(bus, ERRO);
    erroLimpar();
    bus = NULL;
  }
  ligado = 0;
}
// uMS draws the embedded subtitle by itself: nothing for the app to paint.
int video_legenda_nativa(char *d, int t) { (void)t; if (d) d[0] = 0; return 0; }

#endif

#endif  /* webOS ou Mac; Android tem video_android.c */
