#include "video.h"
// The pipeline's last real errorCode for the current source (0 = none), for
// the player's plain-language error card (1.6.22).
static int errorCode;
int video_error_code(void) { return errorCode; }
#include "media_clock.h"
#include <time.h>
#include "lang.h"
#include "langs.h"
#include "app_id.h"
#include <SDL2/SDL.h>
#include "milestone.h"
#include "mkv.h"
#include "js.h"
#include "ls_log.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <pthread.h>
#include <time.h>
#include <ctype.h>
#include <stdint.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>

// Nomes que o uMS aceita em charColor, e os rotulos que a folha mostra.
//
// FORA do #if do aparelho: a folha de faixas desenha os rotulos tambem no Mac,
// onde o resto do modulo e stub. Deixa-los no lado da TV quebrava a ligacao da
// build de desenvolvimento — que e onde a interface e conferida.
const char *const VIDEO_SUB_COLORS[VIDEO_SUB_NCORES] = {
  "white", "yellow", "green", "blue", "red", "black"
};
const char *const VIDEO_SUB_COLORS_PT[VIDEO_SUB_NCORES] = {
  "White", "Yellow", "Green", "Blue", "Red", "Black"
};

static int extensionSubtitle(const char *ini, const char *end_pos) {
  static const char *const ext[] = { ".srt", ".vtt", ".smi", ".ass", ".ssa", ".sub" };
  size_t i;
  for (i = 0; i < sizeof ext / sizeof *ext; i++) {
    size_t n = strlen(ext[i]);
    const char *p;
    if ((size_t)(end_pos - ini) < n) continue;
    p = end_pos - n;
    { size_t k; for (k = 0; k < n; k++)
        if (tolower((unsigned char)p[k]) != ext[i][k]) break;
      if (k == n) return 1; }
  }
  return 0;
}

void video_normalize_url_subtitle(const char *url, char *dst, unsigned size) {
  const char *q;
  size_t before, suffix, fits;
  if (!dst || !size) return;
  dst[0] = 0;
  if (!url) return;
  q = strchr(url, '?');
  if (!q) q = url + strlen(url);
  if (extensionSubtitle(url, q)) { snprintf(dst, size, "%s", url); return; }
  before = (size_t)(q - url); suffix = strlen(q);
  fits = before + 4 + suffix;
  if (fits + 1 > size) { snprintf(dst, size, "%s", url); return; }
  memcpy(dst, url, before);
  memcpy(dst + before, ".srt", 4);
  memcpy(dst + before + 4, q, suffix + 1);
}

// ============================================================================
// DAQUI PARA BAIXO, NADA COMPILA NO ALVO TIZEN (Emscripten).
//
// O corpo deste arquivo e LS2 + dlopen + libAcbAPI + libglib, e o navegador da
// TV Samsung nao tem nenhuma dessas coisas. O problema e que TUDO ISSO COMPILA
// sob o emcc — o dlfcn.h do Emscripten traz cotos de dlopen/dlsym que devolvem
// NULL sem erro —, entao o alvo Tizen caia neste ramo por engano, linkava, e
// ficava sem video sem uma unica linha de log dizendo por que. O corpo do alvo
// Tizen mora em src/video_tizen.c, sobre a API AVPlay; e o mesmo padrao que
// src/net.c ja usa (la a libcurl por dlopen virou XHR).
//
// A GUARDA COMECA AQUI, e nao no topo do arquivo, de proposito: VIDEO_SUB_COLORS
// e video_normalize_url_subtitle, logo acima, sao codigo puro que os TRES alvos
// usam — a folha de faixas desenha os rotulos das cores tambem no Mac. Empurrar
// a guarda para o topo obrigaria a duplica-los no video_tizen.c, e duas copias
// de uma tabela e uma copia para divergir da outra.
// ============================================================================
#if !defined(__EMSCRIPTEN__) && !defined(__ANDROID__)

// Declarada aqui porque o loadCompleted a chama muito antes de ela ser
// definida. O clang do Mac aceita a implicita; o gcc do ARM recusa — e o ARM
// que esta certo.
static void applyStyle(void);

// Declarada aqui porque o loadCompleted a chama muito antes de ela ser
// definida. O clang do Mac aceita a implicita e o gcc do ARM recusa — e o ARM
// que esta certo.
static void applyStyle(void);
// Same reason: loadCompleted and `playing` resend the remembered volume
// (volTarget, see video_volume).
static void volumeSend(void);
static int volTarget = -1;


// Definidos adiante (junto de urlCurrent, que e o que o fio consome); declarados
// aqui porque o parse do sourceInfo, bem acima, e quem dispara o fio.
// Mesmo limite de Stream.url: o pipeline recebe a URL original, e cortar a
// copia faria somente a sonda MKV/ASS falhar (inclusive apos tentar de novo).
static char  urlCurrent[4096];
const char *video_url_current(void) { return urlCurrent; }
// Recuperacao de pipeline destruido: pedida pelo fio de resposta do luna e
// executada no fio principal (video_pump), porque recarregar de dentro do
// tratador de evento reentra no mesmo caminho que acabou de falhar.
static int    recovering;
// Reloads since the last time the clock moved. A source whose pipeline dies
// before its first frame dies again on every reload (Roro, 09/12, 1.6.18:
// The Dark Knight's 4K HEVC Apple trailer reloaded 25 times, black screen,
// then the title page). After two, the source counts as failed.
static int    recoverNoAdvance;
static double resumeEm;
// Posicao a aplicar assim que o load terminar. Seek antes do loadCompleted e
// mandado para um pipeline que ainda nao existe e some sem erro.
static double posToLoad;
// START AT A POSITION (video_play_em): the trailer's sound swap reloads the
// twin playlist and must come back at the same second. The load answer holds
// "play" back while startLoad is set; loadCompleted seeks first and plays
// after, so no frame from 0 ever shows ("sometimes it restarts", Roro 07/12).
static double startRequest, startLoad;
// Safety net: if loadCompleted does not come without a play (never seen, but
// unproven on every firmware), video_pump plays and seeks after 2.5 s.
static Uint32 startRetainedEm;
// FAIXAS a restaurar depois de uma queda de pipeline. Sem isto o video voltava
// com OUTRO audio — o pipeline novo comeca sempre na faixa 0, e o dono, que
// tinha escolhido a dele, via a escolha ser desfeita sozinha. `-1` = nao ha o
// que restaurar.
static int   audioToLoad = -1, subToLoad = -1;
// Definida bem abaixo; usada na leitura do sourceInfo para aplicar o idioma
// de audio preferido assim que as faixas aparecem.
void video_choose_audio(int i);
static char  subUrlToLoad[1024];
// URL da legenda EXTERNA em uso. O subCurrent nao a representa: quem escolhe uma
// legenda do OpenSubtitles nao mexe em faixa nenhuma do arquivo, so aponta o
// setSubtitleSource. Sem guardar a URL, a recuperacao trazia de volta a legenda
// embutida de antes, ou nenhuma.
static char  subUrlCurrent[1024];
// Avanco pendente: alvo e quando manda-lo. Ver SEEK_REST_MS.
static int    pauseRequested;   // 1 enquanto a pausa foi pedida por nos
// Sonda de MKV pedida, esperando o buffer. Ver a nota no sourceInfo.
static int    mkvPending;
// 1 quando a fonte foi anunciada como MP4. Ver video_set_mp4.
static int    sourceMp4;
static double seekTarget;
static Uint32 seekEm;
// Declarada aqui porque video_pump a chama antes da definicao. O clang do
// Mac aceita a implicita; o gcc do ARM recusa — e o ARM que esta certo. Terceira
// vez neste arquivo.
static void seekNow(double seconds);
static void *readMkv(void *arg);
static pthread_t threadMkv;
static int       threadMkvLive;
// Identidade monotonica do pipeline. Callbacks do LS2 podem sobreviver ao
// unload; sem uma geracao, a resposta antiga pode ocupar o estado da proxima
// abertura e fazer o load correto ser ignorado.
static unsigned  session;

#if defined(__APPLE__) || defined(NV_MAC_VIDEO)
#ifdef NV_MAC_VIDEO
#include "video_mac.h"
#endif
// Sem NV_MAC_VIDEO os testes de interface conservam o coto, sem precisar
// vincular FFmpeg. tools/mac.sh liga o backend real para o app interativo.
int  video_start(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_start();
#else
  return 0;
#endif
}
int video_start_auto(void) {
#ifdef NV_MAC_VIDEO
  // O trailer do detalhe usa o plano traseiro da TV; no Mac o quadro so e
  // desenhado no player, portanto nao abrir audio invisivel no detalhe.
  return 0;
#else
  return video_start();
#endif
}
int  video_log_denied(void) { return 0; }
static char headersMac[4096];
int video_play(const char *u) {
  snprintf(urlCurrent, sizeof urlCurrent, "%s", u ? u : "");
#ifdef NV_MAC_VIDEO
  mac_video_prefer_audio(lang_audio());
  return mac_video_play(u, headersMac);
#else
  return 0;
#endif
}
int video_play_em(const char *u, double s) {
  int r = video_play(u);
  if (r && s > 0.5) video_fetch(s);
  return r;
}
// No second pipeline here: the trailer falls back to its playlist swap.
int  video_bind_active(void) { return 0; }
void video_mute_tv(int m) { (void)m; }
int video_open_youtube(const char *yt) { (void)yt; return 0; }
const char *video_youtube_error(void) { return ""; }
int  video_mute_tv_failed(void) { return 1; }
void video_pump(void) {
#ifdef NV_MAC_VIDEO
  mac_video_pump();
#endif
}
void video_stop(void) {
#ifdef NV_MAC_VIDEO
  mac_video_stop();
#endif
  urlCurrent[0] = 0;
}
void video_pause(int p) {
#ifdef NV_MAC_VIDEO
  mac_video_pause(p);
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
void video_fetch(double s) {
#ifdef NV_MAC_VIDEO
  mac_video_fetch(s);
#else
  (void)s;
#endif
}
// The Mac preview player has no time-stretching, so speed stays at 1x there.
void video_speed(double rate) { (void)rate; }
double video_speed_current(void) { return 1.0; }
void video_window(int x,int y,int w,int h) {
#ifdef NV_MAC_VIDEO
  mac_video_window(x,y,w,h);
#else
  (void)x;(void)y;(void)w;(void)h;
#endif
}
// Coto que FALTAVA: a funcao existia so no ramo do aparelho, entao o build do
// Mac quebrava no link com "_video_janela_fonte, referenced from
// _aplicarAspecto". E o espelho da armadilha ja conhecida — o Mac nao compila a
// metade do pipeline, e por isso nao valida `video.c`; aqui ele cobra a
// declaracao que a outra metade nao tem. Toda funcao nova de video precisa
// aparecer NOS DOIS ramos.
void video_window_source(int sx,int sy,int sw,int sh,int dx,int dy,int dw,int dh) {
#ifdef NV_MAC_VIDEO
  mac_video_window_source(sx,sy,sw,sh,dx,dy,dw,dh);
#else
  (void)sx;(void)sy;(void)sw;(void)sh;(void)dx;(void)dy;(void)dw;(void)dh;
#endif
}
void video_crop_reapply(void) {}
double video_pos(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_pos();
#else
  return 0;
#endif
}
double video_duration(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_duration();
#else
  return 0;
#endif
}
// Sem pipeline nao ha arquivo para ler capitulos: no Mac o pos-reproducao cai
// no plano B dos ultimos minutos, que e o mesmo caminho de um MKV sem
// capitulos. Melhor um stub honesto que um numero inventado.
double video_credits(void) { return 0.0; }
double video_buffer_end(void) { return 0; }
void video_set_dv(int dv) { (void)dv; }
int video_playing(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_playing();
#else
  return 0;
#endif
}
int video_ready(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_ready();
#else
  return 0;
#endif
}
int video_active(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_active();
#else
  return 0;
#endif
}
int video_failed(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_failed();
#else
  return 0;
#endif
}
int  video_audio_not_supported(void) { return 0; }
int  video_finished(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_finished();
#else
  return 0;
#endif
}
unsigned video_buffering_ms(void) { return 0; }
int video_n_audio(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_n_audio();
#else
  return 0;
#endif
}
int  video_n_subtitle(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_n_subtitle();
#else
  return 0;
#endif
}
const VideoTrack *video_audio(int i) {
#ifdef NV_MAC_VIDEO
  return mac_video_audio(i);
#else
  (void)i;return NULL;
#endif
}
const VideoTrack *video_subtitle(int i) {
#ifdef NV_MAC_VIDEO
  return mac_video_subtitle(i);
#else
  (void)i; return 0;
#endif
}
int video_subtitle_ordinal_mkv(int i) {
#ifdef NV_MAC_VIDEO
  const VideoTrack *f=mac_video_subtitle(i);return f?f->ordinalMkv:-1;
#else
  (void)i;return -1;
#endif
}
int  video_mkv_probed(void) { return 2; }
void video_probe_mkv_now(void) {}
int video_audio_current(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_audio_current();
#else
  return -1;
#endif
}
int  video_subtitle_current(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_subtitle_current();
#else
  return -1;
#endif
}
void video_choose_audio(int i) {
#ifdef NV_MAC_VIDEO
  mac_video_choose_audio(i);
#else
  (void)i;
#endif
}
void video_choose_subtitle(int i) {
#ifdef NV_MAC_VIDEO
  mac_video_choose_subtitle(i);
#else
  (void)i;
#endif
}
int  video_subtitle_native(char *d, int t) {
#ifdef NV_MAC_VIDEO
  return mac_video_subtitle_native(d, t);
#else
  (void)t; if (d) d[0] = 0; return 0;
#endif
}
void video_subtitle_external(const char *u) { (void)u; }
void video_subtitle_style(const VideoSubtitleStyle *e) { (void)e; }
void video_set_mp4(int m) { (void)m; }
// Cabecalhos enviados pelo addon, repassados ao FFmpeg na build interativa.
void video_set_headers(const char *cabs) {
  snprintf(headersMac, sizeof headersMac, "%s", cabs ? cabs : "");
}
const char *video_headers_current(void) { return headersMac; }
int  video_has_atmos(void) { return 0; }
int  video_has_dolby_vision(void) { return 0; }
const char *video_hdr(void) { return "none"; }
int video_width(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_width();
#else
  return 0;
#endif
}
int video_height(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_height();
#else
  return 0;
#endif
}
double video_fps_current(void) { return 0; }
int  video_can_force_sdr(void) { return 0; }
// No Mac nao ha plano de video: 1 para que a tela de aspecto ofereca todos os
// modos ao desenvolver, que e o mesmo que a LG faz.
int  video_crop_source(void) { return 1; }
void video_force_sdr(void) {}
void video_end(void) { video_stop(); }
#else
#include <dlfcn.h>

// Playback speed asked for the current source (1.0 = normal), and what this
// pipeline has already been sent. See video_speed.
static double speed = 1.0, velSent = 1.0;
static void velPump(void);

typedef struct LSHandle LSHandle;
typedef struct LSMessage LSMessage;
typedef int (*Filter)(LSHandle *, LSMessage *, void *);
static void call(const char *method, const char *load, Filter cb);  // used by loadCompleted
static int soLog(LSHandle *h, LSMessage *m, void *u);
static void tvMuteRestore(void);
static int toMemory(LSHandle *h, LSMessage *m, void *u);
static volatile int tvMuteWants, tvMuteSent, tvMuteFailed;   // see video_mute_tv
static void tvMutePump(void);

// LSError, na forma do luna-service2 (include/public/luna-service2/
// lunaservice.h). Nao ha header C no SDK, entao a struct e repetida aqui — e a
// folga de 256 bytes continua, para a lib nunca escrever alem do que alocamos.
//
// O CAMPO `message` E UM PONTEIRO. Ate a 1.4.1 o log imprimia ERRO+4 como
// texto, ou seja, os BYTES DO PONTEIRO: era o `msg=<lixo>` dos registros
// 1720-1774, e o lixo mudava a cada tentativa porque era o endereco da
// mensagem nova. E como ninguem chamava LSErrorFree, cada recusa deixava essa
// mensagem alocada.
typedef struct {
  int         code;
  char       *message;
  const char *file;
  int         line;
  const char *func;
  void       *padding;
  unsigned long magic;
} NvLsError;
static union { NvLsError e; char slack[256]; } ERROR_U;
#define ERROR ((void *)&ERROR_U)

static int  (*lsErrorStart)(void *);   // LSErrorInit: poe o `magic`
static void (*lsErrorFree)(void *);   // LSErrorFree: solta a `message`

// Antes de CADA chamada que recebe o LSError: solta a mensagem da anterior e
// reinicia a struct como a lib espera (LSErrorInit), em vez do memset puro.
static void errorClear(void) {
  if (ERROR_U.e.message && lsErrorFree) lsErrorFree(ERROR);
  memset(&ERROR_U, 0, sizeof ERROR_U);
  if (lsErrorStart) lsErrorStart(ERROR);
}

static void logErrorLs(const char *where) {
  const char *name_str = ls_reg_name_code(ERROR_U.e.code);
  printf("[video] %s: lsError code=%d (%s) msg=%.200s\n", where, ERROR_U.e.code,
         name_str ? name_str : "?", ERROR_U.e.message ? ERROR_U.e.message : "(empty)");
  fflush(stdout);
}

// Contexto do processo, UMA vez, na primeira recusa. O papel LS2 do app casa
// pelo exeName (/var/palm/ls2-dev/roles/*/space.nuvio.native.legacy.json), e
// nas sessoes recusadas dos registros 1720-1774 faltava a linha
// "[HLunaServiceBridge::proc]" do inicio e o HOME era /tmp — sinal de que o app
// nao foi aberto pelo caminho de sempre. Hipotese, nao prova: esta linha e o
// que vai separar "o papel sumiu" de "o processo nao e quem o papel descreve".
static void logContextLs(void) {
  char exe[256]; ssize_t n;
  const char *home = getenv("HOME"), *app = getenv("APPID");
  n = readlink("/proc/self/exe", exe, sizeof exe - 1);
  exe[n > 0 ? n : 0] = 0;
  printf("[video] registration context: uid=%d exe=%s HOME=%s APPID=%s role=%s\n",
         (int)getuid(), exe[0] ? exe : "?", home ? home : "-", app ? app : "-",
         access("/var/palm/ls2-dev/roles/pub/" NV_APP_ID ".json", F_OK) == 0
           ? "visible" : "not visible from here");
  fflush(stdout);
}

static LsRegState regState;
static int regDenied;          // PERMISSION nesta sessao
static int regWarnedGiveup;

static int         (*lsRegister)(const char *, LSHandle **, void *);
static int         (*lsUnregister)(LSHandle *, void *);
static int         (*lsAttach)(LSHandle *, void *, void *);
static int         (*lsCall)(LSHandle *, const char *, const char *, Filter, void *, unsigned long *, void *);
static const char *(*lsPayload)(LSMessage *);
static int toMemory(LSHandle *h, LSMessage *m, void *u) {
  const char *p = lsPayload(m);
  (void)h; (void)u;
  printf("[mem] memorymanager: %.300s\n", p ? p : "(null)"); fflush(stdout);
  return 1;
}
static void *(*loopNew)(void *, int);
static void  (*loopRun)(void *);
static void  (*loopStop)(void *);

// libAcbAPI e SEMPRE por dlopen. Linkar cria um DT_NEEDED e, se a lib faltar
// (ela sumiu no webOS 5), o processo morre antes do main e antes do log —
// nao sobra nem uma linha para diagnosticar.
static long (*acbCreate)(void);
static int  (*acbStart)(long, int, const char *, void *);
static int  (*acbSink)(long, int);
static int  (*acbMedia)(long, const char *);
static int  (*acbState)(long, int, int, long *);
static int  (*acbWindow)(long, long, long, long, long, int, long *);
// Janela CUSTOMIZADA: recorte de fonte + retangulo de destino. E o caminho com
// permissao. Chamar luna://com.webos.service.tv.display/setCustomDisplayWindow
// direto e RECUSADO pelo hub — "Not permitted to send to
// com.webos.service.tv.display" —, porque o app se registra como
// com.webos.media.client.nuvio e esse papel nao alcanca o servico de display.
// A libAcbAPI alcanca: ela expoe AcbAPI_setCustomDisplayWindow e fala com o
// tv.display por dentro, que e como o proprio navegador da TV faz.
static int  (*acbWindowCustom)(long, long, long, long, long,
                               long, long, long, long, int, long *);
static void (*acbDestroy)(long);
// O navegador da TV chama isto e nos nao chamavamos: sem o connect o plano de
// video existe, decodifica e toca o audio, mas nao e ligado a saida — tela
// preta com som, exatamente o sintoma observado.
static int  (*acbConnect)(long, int, long *);
// Recebe JSON como string (confirmado: a lib chama strlen no argumento antes de
// montar um std::string). Sem esta chamada o servico do ACB nunca repassa nada
// para com.webos.service.tv.display e o plano de video nao liga — o sintoma e
// audio normal com tela preta.
static int  (*acbVideoData)(long, const char *, long *);
static int  (*acbAudioData)(long, const char *, long *);

// ONE CALLER AT A TIME INTO THE ACB. Three threads talk to the same handle: the
// draw loop (video_window*, the trailer's window and crop), the luna loop
// (window re-applied on `playing`) and the bind thread (attachPlan, ~1 s of
// steps after each load). libAcbAPI says nothing about being thread-safe, and
// the trailer reloads a pipeline on every sound swap and every grow/shrink, so
// a bind overlapping a crop became likely: the app crashed on CH+ and on Back
// from the full-screen poster trailer (Roro, 1.5.80 / 1.5.84). Recursive, so a
// callback that comes back in on the same thread cannot deadlock.
static pthread_mutex_t acbLock2;
static pthread_once_t acbLockOne = PTHREAD_ONCE_INIT;
static void acbLockStart(void) {
  pthread_mutexattr_t at;
  pthread_mutexattr_init(&at);
  pthread_mutexattr_settype(&at, PTHREAD_MUTEX_RECURSIVE);
  pthread_mutex_init(&acbLock2, &at);
  pthread_mutexattr_destroy(&at);
}
static void acbLock(void) { pthread_once(&acbLockOne, acbLockStart); pthread_mutex_lock(&acbLock2); }
static void acbRelease(void) { pthread_mutex_unlock(&acbLock2); }
static int acbMediaT(long a, const char *m) { int r; acbLock(); r = acbMedia(a, m); acbRelease(); return r; }
static int acbStateT(long a, int b, int c, long *t) { int r; acbLock(); r = acbState(a, b, c, t); acbRelease(); return r; }
static int acbWindowT(long a, long x, long y, long w, long h, int c, long *t) {
  int r; acbLock(); r = acbWindow(a, x, y, w, h, c, t); acbRelease(); return r; }
static int acbWindowCustomT(long a, long sx, long sy, long sw, long sh,
                            long dx, long dy, long dw, long dh, int c, long *t) {
  int r; acbLock(); r = acbWindowCustom(a, sx, sy, sw, sh, dx, dy, dw, dh, c, t); acbRelease(); return r; }
static int acbConnectT(long a, int k, long *t) { int r; acbLock(); r = acbConnect(a, k, t); acbRelease(); return r; }
static int acbVideoDataT(long a, const char *d, long *t) { int r; acbLock(); r = acbVideoData(a, d, t); acbRelease(); return r; }
static int acbAudioDataT(long a, const char *d, long *t) { int r; acbLock(); r = acbAudioData(a, d, t); acbRelease(); return r; }
static int acbStartT(long a, int k, const char *id, void *cb) { int r; acbLock(); r = acbStart(a, k, id, cb); acbRelease(); return r; }
static int acbSinkT(long a, int k) { int r; acbLock(); r = acbSink(a, k); acbRelease(); return r; }
static void acbDestroyT(long a) { acbLock(); acbDestroy(a); acbRelease(); }

// ---------------------------------------------------------------- webOS 5+
//
// A LG apagou a libAcbAPI na webOS 5.0. Sem ela o dlopen falhava, video_start
// devolvia 0 e NENHUMA fonte abria — o relato "streams are not playing" de quem
// testou num OLED 2020 (CX, webOS 5). O caminho de la e outro: a SDL da propria
// TV exporta uma janela para o plano de video e o uMS recebe o ID dela em
// `windowId`, no lugar do "window_id_dummy" que o caminho do ACB usa. E o mesmo
// que o Kodi e o moonlight fazem na 5+.
//
// Assinaturas TIRADAS DO HEADER DO SDK (SDL2/SDL_webOS.h do buildroot da
// openlgtv), nao de memoria:
//   const char *SDL_webOSCreateExportedWindow(int type);
//   SDL_bool    SDL_webOSSetExportedWindow(const char *id, SDL_Rect *src, SDL_Rect *dst);
//   SDL_bool    SDL_webOSExportedSetCropRegion(const char *id, SDL_Rect *org,
//                                              SDL_Rect *src, SDL_Rect *dst);
//   void        SDL_webOSDestroyExportedWindow(const char *id);
// type 0 = SDL_WEBOS_EXPORED_WINDOW_TYPE_VIDEO (a grafia truncada e do header).
//
// Por dlsym e nao por chamada direta: o binario e o MESMO nos dois mundos, e na
// webOS 4 esses simbolos nao existem. Referencia direta viraria dependencia de
// link e o app nao subiria mais na C9, trocando um aparelho quebrado por outro.
static const char *(*sdlExpCreate)(int);
static int         (*sdlExpWindow)(const char *, SDL_Rect *, SDL_Rect *);
static int         (*sdlExpCrop)(const char *, SDL_Rect *, SDL_Rect *, SDL_Rect *);
static void        (*sdlExpDestroy)(const char *);
// ID devolvido pela SDL. Vazio = estamos no caminho do ACB (webOS 4).
static char        expWin[64];

static LSHandle *bus;
static void     *loop;
static pthread_t thread;
static long      acb;
// Retangulo pedido pela UI. Guardado porque o ACB so aceita a janela depois do
// loadCompleted, que chega muito depois de quem pediu.
static int       janX, janY, janW = 1920, janH = 1080;
// Ultimo par fonte/destino aplicado pelo setDisplayWindow do uMS, para nao
// repetir a mesma chamada a cada quadro. fonX = -1 quer dizer "nada aplicado".
static int       fonX = -1, fonY, fonW, fonH, dstX = -1, dstY, dstW, dstH;
// Caracteristicas do fluxo, tiradas do evento videoInfo da assinatura do uMS.
// O ACB precisa delas para descrever o video ao pipeline de exibicao.
static int       vidW = 1920, vidH = 1080, vidRate = 30;
static int       vidRateReceived;
static long      vidBits;
static char      vidScan[24] = "progressive";
// hdrType real informado pelo uMS para a camada que chegou ao decoder. Isto
// vence o rotulo do addon: um arquivo marcado HDR-DV pode entregar apenas a
// camada HDR10 nesta TV/perfil.
static char      vidHdr[24] = "none";
static long      seiX0, seiX1, seiX2, seiY0, seiY1, seiY2;
static long      seiWhiteX, seiWhiteY, seiMinLum, seiMaxLum;
static long      seiMaxCLL, seiMaxFALL;
static int       vuiPrim = 2, vuiTrans = 2, vuiMatrix = 2;
static int       vidAtmos, vidDV;
// Estado do recuo de Dolby Vision (ver o bloco em video_play). Declarados
// AQUI e nao junto da funcao porque o parser do videoInfo, bem acima, marca
// sawVideo — e no C a ordem de declaracao manda.
static int       dvInLoad, dvIndented, sawVideo;
// A pessoa pediu SEM HDR nesta sessao (ver video_force_sdr). Fica ligado ate a
// proxima fonte: se ela pediu porque a tela estava preta, uma recuperacao
// automatica nao pode devolver o Dolby Vision e a tela preta junto.
static int       noDVForced;

// Faixas lidas do sourceInfo. Guardadas porque a tela precisa delas a cada
// quadro e reprocessar o JSON no desenho seria desperdicio.
static VideoTrack trackAudio[NV_TRACK_MAX], trackSub[NV_TRACK_MAX];
static int nAudio, nSub, audioCurrent, subCurrent = -1;

// Afirmacao de DV da fonte escolhida. Setada por video_set_dv ANTES do
// tocar, porque o video_play zera vidDV ao comecar uma sessao nova.
static int dvRequest;

// O nome legivel do idioma mora em langs.c: addons.c precisava da mesma
// tabela e mantinha uma propria, com tres idiomas.

static char      media[64];
static double    posSec, durSec;
static int       is_playing, ready, on, failed, finished;
static double mediaNow(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return t.tv_sec+t.tv_nsec/1e9; }
// errorCode 200 "Audio Codec Not Supported": o VIDEO segue tocando e so o
// audio morre. Ver o tratamento em lerEvento.
static int       audioNotSup;

// PLAYER_TYPE_MSE. O ACB usa isto para saber que a fonte e um pipeline de
// midia e nao um sintonizador.
// Os enums do ACB nao tem header publico e chutar sai caro: com playerType 10 e
// sink 1 o aparelho registrou "playerType":"mse","vsmSinkType":"sub" — ou seja,
// o video foi para o plano SECUNDARIO (PIP) e a tela ficou preta. Os numeros
// ficam ajustaveis por /tmp/nuvio-acb justamente para conferir contra o que o
// ls-monitor mostra que o ACB resolveu, em vez de adivinhar de novo.
static int kindPlayer = 0, kindSink = 0, estLoaded = 1, estPlaying = 2;
// hdrType do setMediaVideoData. O padrao e "none"; para testar Dolby Vision,
// escreva na SEGUNDA linha de /tmp/nuvio-acb: "dolby_vision" ou "hdr10".
// Afirmar DV sem o pipeline pedir e mentira — por isso NAO existe deteccao
// automatica: o sourceInfo do uMS nao distingue HEVC main-10 HDR10 de DV.
static char hdrKind[24] = "none";

static void readSettingsAcb(void) {
  FILE *f = fopen("/tmp/nuvio-acb", "r");
  if (!f) return;
  if (fscanf(f, "%d %d %d %d", &kindPlayer, &kindSink, &estLoaded, &estPlaying) > 0)
    printf("[video] acb settings: player=%d sink=%d loaded=%d playing=%d\n",
           kindPlayer, kindSink, estLoaded, estPlaying);
  { // resto da primeira linha descartado; a SEGUNDA linha, se existir, e o hdrType.
    char line[64];
    if (fgets(line, sizeof line, f) && fgets(line, sizeof line, f)) {
      char t[24] = "";
      if (sscanf(line, "%23s", t) == 1 && t[0]) {
        snprintf(hdrKind, sizeof hdrKind, "%s", t);
        if (strstr(hdrKind, "dolby")) vidDV = 1;
        printf("[video] acb settings: hdrType=%s\n", hdrKind);
      }
    }
  }
  fclose(f);
}

#define NV_ACB_FOREGROUND 1

// Procura a chave e exige que o que vem depois seja NUMERO.
//
// O evento e {"currentTime":{"currentTime":8580,...}}: a primeira ocorrencia da
// chave e o objeto externo, e atof("{...") devolve 0. A barra ficava parada em
// 0:00 com a duracao correta ao lado — o tipo de erro que parece "o player nao
// atualiza" e na verdade e leitura do campo errado.
static double numberOf(const char *p, const char *key2) {
  const char *q = p;
  size_t n = strlen(key2);
  while ((q = strstr(q, key2)) != NULL) {
    const char *v = q + n;
    while (*v == ' ') v++;
    if ((*v >= '0' && *v <= '9') || *v == '-' || *v == '.') return atof(v);
    q += n;
  }
  return -1.0;
}

static pthread_t threadBind;
static volatile int bindLive = 0;   // existe um bind em andamento?
// Se o load novo termina durante o bind lento da sessao anterior, guarda o
// trabalho. video_pump inicia o bind assim que o fio anterior liberar.
static volatile int bindPending;
// The trailer waits for this before loading its next pipeline (trailer.c).
int video_bind_active(void) { return bindLive || bindPending; }

// Latencia do pipeline: pedido de load -> loadCompleted -> primeiro quadro.
// Sao os numeros que dizem se o comeco e o buffer estao saudaveis; sem eles
// "ta lento" e impressao.
static struct timespec t0Request;
static int cronAsked, cronLoad, cronFrame;
static long msSinceRequest(void) {
  struct timespec a;
  clock_gettime(CLOCK_MONOTONIC, &a);
  return (a.tv_sec - t0Request.tv_sec) * 1000L + (a.tv_nsec - t0Request.tv_nsec) / 1000000L;
}
// Ate onde o buffer do pipeline ja cobre (segundos), do evento bufferRange.
static double bufferSec;
// Instante do bufferingStart que AINDA nao teve bufferingEnd; 0 = nao esta
// bufferizando. Escrito no fio do LS2 e lido no de desenho: um Uint32 que so
// alterna entre 0 e um carimbo, e o mesmo grau de descuido que posSec e
// bufferSec ja tem aqui — a leitura errada custa um quadro de decisao, nunca
// um estado invalido.
static Uint32 bufferingSince;

static void wait_(int ms) { struct timespec t; t.tv_sec = ms / 1000;
  t.tv_nsec = (long)(ms % 1000) * 1000000L; nanosleep(&t, NULL); }

// O JSON de video do ACB, montado por partes porque os valores de HDR mudam
// com o que se esta afirmando. VUI segue H.273/HEVC: 9=BT.2020, 16=PQ
// (SMPTE 2084) — e o par que HDR10 e DV pedem; SDR fica em 2 (unspecified),
// que e o que sempre foi mandado e toca.
// Versao maior do webOS desta TV. Importa porque o pipeline RENOMEOU campos na
// 5.0 e um campo com nome errado e ignorado em silencio — nada falha, o HDR so
// nao liga. Conferido no Kodi (MediaPipelineWebOS.cpp, SetHDR):
//   hdrData[m_webOSVersion < 5 ? "mediaSei" : "sei"] = sei;
//   hdrData[m_webOSVersion < 5 ? "mediaVui" : "vui"] = vui;
// /etc/starfish-release da a linha "Rockhopper release 4.10.2-31 (...)" — o
// numero depois de "release" e o que vale. Sem o arquivo, a ausencia da
// libAcbAPI ja e prova de 5+, porque foi nela que a LG apagou a lib.
static int webosBigger(void) {
  static int v;
  if (v) return v;
  { FILE *f = fopen("/etc/starfish-release", "r");
    if (f) {
      char line[256];
      while (fgets(line, sizeof line, f)) {
        const char *r = strstr(line, "release ");
        if (r && sscanf(r + 8, "%d", &v) == 1 && v > 0) break;
        v = 0;
      }
      fclose(f);
    } }
  if (!v) v = expWin[0] ? 5 : 4;
  return v;
}

static void buildVideoData(char *vd, size_t n, const char *ctx,
                            const char *hkind, int prim, int trans, int matrix) {
  const char *varr = strstr(vidScan, "inter") ? "VIDEO_INTERLACED"
                   : "VIDEO_PROGRESSIVE";
  const char *kSei = webosBigger() < 5 ? "mediaSei" : "sei";
  const char *kVui = webosBigger() < 5 ? "mediaVui" : "vui";
  char color[768] = "";
  if (!strcmp(hkind, "HDR10")) {
    snprintf(color, sizeof color,
      "\"%s\":{\"displayPrimariesX0\":%ld,\"displayPrimariesX1\":%ld,"
      "\"displayPrimariesX2\":%ld,\"displayPrimariesY0\":%ld,"
      "\"displayPrimariesY1\":%ld,\"displayPrimariesY2\":%ld,"
      "\"maxContentLightLevel\":%ld,\"maxDisplayMasteringLuminance\":%ld,"
      "\"maxPicAverageLightLevel\":%ld,\"minDisplayMasteringLuminance\":%ld,"
      "\"whitePointX\":%ld,\"whitePointY\":%ld},"
      "\"%s\":{\"colorPrimaries\":%d,\"matrixCoeffs\":%d,"
      "\"transferCharacteristics\":%d,\"videoFullRangeFlag\":false},",
      kSei, seiX0, seiX1, seiX2, seiY0, seiY1, seiY2, seiMaxCLL, seiMaxLum,
      seiMaxFALL, seiMinLum, seiWhiteX, seiWhiteY,
      kVui, prim, matrix, trans);
  } else if (!strcmp(hkind, "none")) {
    snprintf(color, sizeof color,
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
    //  - "context" com o mediaId TEM de vir no proprio JSON: o servico do
    //    ACB repassa o payload como veio, nao insere o campo. Sem ele o
    //    tv.display responde ERROR_06 "Invalid argument" com
    //    "context": "" — e o erro nao diz qual argumento e.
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
    "}}", ctx, vidBits, vidRate, hkind, vidH, vidW, color, varr);
}

static void *attachPlan(void *u) {
  (void)u;
  // O bind e POR SESSAO: cada loadCompleted tem de religar o plano. Foi o bug
  // da "segunda reproducao preta com som" — o ACB continuava apontando para o
  // mediaId da sessao anterior, que o unload matou. A guarda de midia cobre a
  // troca de titulo no MEIO do bind (unload+load em menos de ~1,5s de pausas):
  // continuar descreveria ao tv.display um mediaId que ja morreu.
  char my2[64];
  snprintf(my2, sizeof my2, "%s", media);
  long task = 0;
  acbMediaT(acb, my2);            wait_(200);
  if (strcmp(media, my2)) goto outside;
  acbStateT(acb, NV_ACB_FOREGROUND, estLoaded, &task); wait_(200);
  if (strcmp(media, my2)) goto outside;
  printf("[video] connect=%d\n", acbConnectT(acb, kindSink, &task)); wait_(200);
  if (strcmp(media, my2)) goto outside;
  {
    // Strings e formato copiados de controles positivos na MESMA TV:
    // Apple TV e Nuvio web usam "DolbyVision" sem SEI/VUI; HDR10 usa o SEI/VUI
    // real do videoInfo. A grafia/capitalizacao e semanticamente relevante.
    // Enquanto isso nao existia, "none" ia sempre: o C9 exibia o video
    // mapeado em SDR e o modo HDR/DV da TV nunca ligava — exatamente o
    // sintoma do teste 4K.
    char hkind[24];
    int prim = 2, trans = 2, matrix = 2;
    if (strcmp(hdrKind, "none")) { snprintf(hkind, sizeof hkind, "%s", hdrKind);
                                  prim = vuiPrim; trans = vuiTrans; matrix = vuiMatrix; }
    else if (!strcasecmp(vidHdr, "DolbyVision") || vidDV) {
                                  snprintf(hkind, sizeof hkind, "DolbyVision"); }
    else if (!strcasecmp(vidHdr, "HDR10")) {
                                  snprintf(hkind, sizeof hkind, "HDR10");
                                  prim = vuiPrim; trans = vuiTrans; matrix = vuiMatrix; }
    else                           snprintf(hkind, sizeof hkind, "none");
    char vd[2048];
    buildVideoData(vd, sizeof vd, my2, hkind, prim, trans, matrix);
    { char ad[160];
      snprintf(ad, sizeof ad,
               "{\"context\":\"%s\",\"audio\":{\"immersive\":\"none\"}}", my2);
      int rvd = acbVideoDataT(acb, vd, &task);
      printf("[video] videoData=%d (hdrType=%s)\n", rvd, hkind);
      if (!strcmp(hkind, "DolbyVision") && !strcasecmp(vidHdr, "HDR10")) {
        // O ACB aceita DolbyVision e a TV acende o badge mesmo quando o
        // demuxer do MKV so entregou a camada HDR10 — nesse caso o plano fica
        // sem imagem. O retorno sincrono nao detecta isso. Depois de negociar
        // DV, voltar para o formato REAL do decoder recupera imagem + HDR10.
        wait_(700);
        buildVideoData(vd, sizeof vd, my2, "HDR10", vuiPrim, vuiTrans, vuiMatrix);
        printf("[video] MKV DV delivered as HDR10; real fallback: %d\n",
               acbVideoDataT(acb, vd, &task));
      } else if (!strcmp(hkind, "DolbyVision") && !strcasecmp(vidHdr, "none")) {
        // Profile DV que o demuxer desta TV nao reconheceu nem como camada
        // HDR10. O badge liga, mas nao ha quadro DV; voltar a SDR garante
        // imagem. MP4 reconhecido vem como DolbyVision e nao entra aqui.
        wait_(700);
        buildVideoData(vd, sizeof vd, my2, "none", 2, 2, 2);
        printf("[video] DV not recognized by the decoder; SDR fallback: %d\n",
               acbVideoDataT(acb, vd, &task));
      } else if (rvd != 1 && strcmp(hkind, "none")) {
        buildVideoData(vd, sizeof vd, my2, "none", 2, 2, 2);
        printf("[video] videoData refused hdrType=%s, retrying without HDR: %d\n",
               hkind, acbVideoDataT(acb, vd, &task));
      }
      if (acbAudioData) {
        printf("[video] audioData=%d\n", acbAudioDataT(acb, ad, &task));
      }
      fflush(stdout);
    }
    wait_(300);
    if (strcmp(media, my2)) goto outside;
  }
  // COM RECORTE DE FONTE JA PEDIDO, prende o plano com o recorte — a janela
  // lisa aqui era o que desfazia o zoom do trailer (trailer.c pede o recorte
  // assim que o videoInfo chega, e este bind termina depois disso).
  if (fonX >= 0 && acbWindowCustom)
    acbWindowCustomT(acb, fonX, fonY, fonW, fonH, dstX, dstY, dstW, dstH,
                    (dstX == 0 && dstY == 0 && dstW == 1920 && dstH == 1080), &task);
  else
    acbWindowT(acb, janX, janY, janW, janH,
              (janX == 0 && janY == 0 && janW == 1920 && janH == 1080), &task);
  acbStateT(acb, NV_ACB_FOREGROUND, estPlaying, &task);
  printf("[video] plane stuck at %d,%d %dx%d%s\n", janX, janY, janW, janH,
         fonX >= 0 ? " (with crop)" : "");
  fflush(stdout);
outside:
  if (strcmp(media, my2)) printf("[video] bind aborted: the media changed midway\n");
  bindLive = 0;
  return NULL;
}

// Ver o comentario em lerEvento (#111). So faz algo quando JA ha um recorte
// aplicado nesta midia; o caminho e o mesmo que o video_window_source usaria.
static void cropNoFirstFrame(void) {
  if (fonX < 0 || !on || !media[0]) return;
  if (expWin[0] && sdlExpCrop) {
    SDL_Rect org, src, dst;
    int ok;
    org.x = 0; org.y = 0; org.w = vidW > 0 ? vidW : 1920; org.h = vidH > 0 ? vidH : 1080;
    src.x = fonX; src.y = fonY; src.w = fonW; src.h = fonH;
    dst.x = dstX; dst.y = dstY; dst.w = dstW; dst.h = dstH;
    ok = sdlExpCrop(expWin, &org, &src, &dst);
    printf("[video] crop reapplied on the first frame (exported window) -> %d\n", ok);
    fflush(stdout);
  } else if (acb && acbWindowCustom) {
    printf("[video] crop reapplied on the first frame (acb)\n");
    video_crop_reapply();
  }
}

static int toEvent(LSHandle *h, LSMessage *m, void *u) {
  const char *p = lsPayload(m);
  unsigned mySession = (unsigned)(uintptr_t)u;
  (void)h;
  if (mySession != session) return 1;
  if (!p) return 1;
  // O payload do uMS pode vir com '\n' no fim (medido na C9 em 23/09: 4370
  // das 4391 linhas "[video] ev" seguidas de uma linha vazia). Corta so no log.
  // OS EVENTOS DE RELOGIO SAO AMOSTRADOS NO LOG. currentTime chega a cada
  // ~200 ms e bufferRange/streamingInfo/subtitlePosition quase tanto: nos logs
  // de campo da 1.4.3 eram 84% do registro, e os 200 KB do envio automatico
  // cobriam so ~4 minutos de filme — o que aconteceu antes do problema ja
  // tinha saido. Um de cada tipo a cada 30 s basta para saber que o video
  // andava; estado, erro, sourceInfo e o resto continuam inteiros.
  { static Uint32 lastRel[4];
    static const char *const CLOCK[4] = {
      "\"currentTime\"", "\"bufferRange\"", "\"streamingInfo\"", "subtitlePosition"
    };
    size_t n = strlen(p);
    int k, login = 1;
    for (k = 0; k < 4; k++)
      if (strstr(p, CLOCK[k])) {
        Uint32 now = SDL_GetTicks();
        if (lastRel[k] && now - lastRel[k] < 30000) login = 0;
        else lastRel[k] = now;
        break;
      }
    if (strstr(p, "\"error") || strstr(p, "rror\"")) login = 1;   // erro sempre sai
    while (n && (p[n - 1] == '\n' || p[n - 1] == '\r' || p[n - 1] == ' ')) n--;
    if (login) { printf("[video] ev %.*s\n", (int)n, p); fflush(stdout); } }
  if (strstr(p, "sourceInfo")) {
    const char *q;
    nAudio = nSub = 0;
    vidAtmos = 0;
    // Percorre audioTrackInfo item a item. O sourceInfo e um objeto so, entao
    // andar pelos "{" depois da chave do vetor e o suficiente aqui.
    q = strstr(p, "\"audioTrackInfo\"");
    if (q) {
      const char *endVet = strchr(q, ']');
      const char *o = strchr(q, '{');
      while (o && nAudio < NV_TRACK_MAX && (!endVet || o < endVet)) {
        const char *fo = strchr(o, '}');
        VideoTrack *f = &trackAudio[nAudio];
        char cod[16] = "", ch[8] = "", imm[16] = "";
        memset(f, 0, sizeof *f);
        f->number = nAudio;
        { const char *l = strstr(o, "\"language\":\"");
          if (l && (!fo || l < fo)) {
            size_t k = 0; l += 12;
            while (*l && *l != '"' && k + 1 < sizeof f->lang) f->lang[k++] = *l++;
            f->lang[k] = 0;
            if (!strcmp(f->lang, "(null)")) f->lang[0] = 0;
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
        { double c3 = numberOf(o, "\"channels\":");
          if (c3 == 6) snprintf(ch, sizeof ch, "5.1");
          else if (c3 == 8) snprintf(ch, sizeof ch, "7.1");
          else if (c3 == 2) snprintf(ch, sizeof ch, "2.0"); }
        // TRADUZ A PARTE ANTES DE MONTAR: "Português  ·  5.1" nunca casa com
        // chave nenhuma da tabela (i18n-scan.py, porta 2), entao o
        // rotulo ficava em portugues mesmo com o app em ingles sempre que
        // havia canal ou Atmos ao lado do idioma. i18n() aqui, snprintf
        // depois — como as telas ja consertadas fazem.
        snprintf(f->label2, sizeof f->label2, "%s%s%s%s%s",
                 f->lang[0] ? i18n(lang_name(f->lang)) : i18n("Track"),
                 imm[0] ? "  \xc2\xb7  " : (ch[0] ? "  \xc2\xb7  " : ""),
                 imm[0] ? "Atmos" : "",
                 (imm[0] && ch[0]) ? " " : "", ch);
        nAudio++;
        o = fo ? strchr(fo, '{') : NULL;
      }
    }
    // DIAGNOSTICO: despeja o sourceInfo CRU uma vez por titulo. A TV nao
    // devolve idioma de legenda nos arquivos do dono (todas saem como
    // "Legenda N"), e sem ver o JSON de verdade qualquer conserto e chute —
    // pode ser outro nome de campo, pode ser que o pipeline nao etiquete mesmo.
    // Ler com: sshpass ... scp root@TV:/tmp/nuvio-faixas.json .
    { static int dumped;
      if (!dumped) {
        FILE *fd = fopen("/tmp/nuvio-faixas.json", "w");
        if (fd) { fputs(p, fd); fclose(fd); dumped = 1; }
      } }

    q = strstr(p, "\"subtitleTrackInfo\"");
    if (q) {
      const char *endVet = strchr(q, ']');
      const char *o = strchr(q, '{');
      while (o && nSub < NV_TRACK_MAX && (!endVet || o < endVet)) {
        const char *fo = strchr(o, '}');
        VideoTrack *f = &trackSub[nSub];
        memset(f, 0, sizeof *f);
        f->number = (int)numberOf(o, "\"trackNum\":");
        // Resolvido so quando o cabecalho do MKV chega (readMkv). O memset
        // acima deixaria 0, que e um ordinal VALIDO — a primeira legenda.
        f->ordinalMkv = -1;
        { const char *l = strstr(o, "\"language\":\"");
          if (l && (!fo || l < fo)) {
            size_t k = 0; l += 12;
            while (*l && *l != '"' && k + 1 < sizeof f->lang) f->lang[k++] = *l++;
            f->lang[k] = 0;
            if (!strcmp(f->lang, "(null)")) f->lang[0] = 0;
          } }
        // Arquivo sem etiqueta de idioma e o caso comum em MKV de release.
        // Numerar e honesto; inventar "Ingles" seria pior.
        if (f->lang[0])
          snprintf(f->label2, sizeof f->label2, "%s", i18n(lang_name(f->lang)));
        else
          snprintf(f->label2, sizeof f->label2, i18n("Subtitle %d"), f->number + 1);
        nSub++;
        o = fo ? strchr(fo, '{') : NULL;
      }
    }
    printf("[video] tracks: audio=%d subtitle=%d atmos=%d\n", nAudio, nSub, vidAtmos);
    fflush(stdout);

    // Escolhe o audio no idioma preferido, se houver um e se o arquivo o
    // tiver. Sem preferencia, ou sem faixa correspondente, NAO se mexe: a
    // escolha do pipeline (faixa 0) e melhor que uma trocada por chute — quem
    // quer outra abre a folha de faixas, que continua listando todas.
    { const char *pref = lang_audio();
      if (pref[0] && nAudio > 1) {
        int i;
        for (i = 0; i < nAudio; i++) {
          if (!trackAudio[i].lang[0] || !lang_match(trackAudio[i].lang, pref)) continue;
          printf("[video] preferred audio: %s (track %d of %d)\n",
                 lang_name(trackAudio[i].lang), i + 1, nAudio);
          fflush(stdout);
          // Direto, e nao por audioToLoad: aquele campo e da RECUPERACAO
          // (pipeline morto) e sobrescreve-lo aqui apagaria a faixa que a
          // pessoa tinha escolhido antes da queda. O sourceInfo chega com o
          // pipeline ja carregado, entao o selectTrack vale agora.
          if (audioToLoad < 0) video_choose_audio(i);
          break;
        }
      } }

    // O PIPELINE NAO DA IDIOMA DE LEGENDA. Medido nesta TV, num arquivo com 43
    // legendas: o audioTrackInfo vem com "en"/"es"/"fr"/"it" e TODA entrada do
    // subtitleTrackInfo vem com "language":"(null)". Nao ha outro campo ali —
    // a informacao nao sai do pipeline, e a lista virava "Legenda 1..43", que
    // nao ajuda ninguem a escolher.
    //
    // O jeito de saber e ler o proprio arquivo, que e o que o navegador faz de
    // graca no app web. Dispara um fio que baixa os primeiros 2 MB por Range e
    // le o elemento Tracks do Matroska; quando volta, casa pelo ordinal (mkv_match_subtitles) e
    // reescreve os rotulos. Nao bloqueia a reproducao: se falhar, ou se o
    // arquivo nao for MKV, fica o que ja estava.
    { int missing = 0, i;
      for (i = 0; i < nSub; i++) if (!trackSub[i].lang[0]) missing = 1;
      // SO ANOTA. Quem dispara e o video_pump, quando o buffer estiver
      // saudavel — a sonda concorre com a propria reproducao (mesma conexao,
      // mesmo servidor) e o sourceInfo chega justamente no pior instante, com o
      // pipeline ainda enchendo o buffer. MEDIDO na TV: buffer em falta 1,6 s
      // depois da leitura, caindo a 2,8 s e levando 9 s para se recuperar.
      //
      // O idioma da legenda nao tem pressa: so importa quando o dono abre a
      // folha de faixas.
      // MP4 nunca tem Tracks de Matroska: sondar e trafego garantidamente
      // perdido, e ele sai da MESMA conexao do video.
      // A MESMA descida traz os CAPITULOS, e e deles que sai o marcador de
      // creditos (creditsNamed -> video_credits). Prender a sonda ao idioma
      // da legenda deixava sem marcador todo MKV SEM faixa de legenda (nSub==0,
      // `faltando` fica 0): sem marcador, o cartao de proximo episodio cai na
      // regra dos 2 min finais e sobe antes dos creditos — o #34, de volta como
      // #73. O Tizen sempre sondou todo MKV (video_tizen.c: mkvPending =
      // !sourceMp4), e e por isso que la o cartao acerta.
      if (!sourceMp4) mkvPending = 1;
      else if (missing) milestone("mkv: fonte e MP4, sonda dispensada"); }
  }

  if (strstr(p, "videoInfo")) {
    sawVideo = 1;   // fecha o prazo do recuo de DV
    double v;
    v = numberOf(p, "\"width\":");      if (v > 0) vidW = (int)v;
    v = numberOf(p, "\"height\":");     if (v > 0) vidH = (int)v;
    v = numberOf(p, "\"frameRate\":");  if (v > 0) { vidRate = (int)v; vidRateReceived = 1; }
    v = numberOf(p, "\"bitRate\":");    if (v > 0) vidBits = (long)v;
    { const char *q = strstr(p, "\"scanType\":\"");
      if (q) { const char *f; q += 12; f = strchr(q, '"');
        if (f && f - q < (int)sizeof vidScan) {
          memcpy(vidScan, q, f - q); vidScan[f - q] = 0; } } }
    { const char *q = strstr(p, "\"hdrType\":\"");
      if (q) { const char *f; q += 11; f = strchr(q, '"');
        if (f && f - q < (int)sizeof vidHdr) {
          memcpy(vidHdr, q, f - q); vidHdr[f - q] = 0;
          // Junto com o que a FONTE afirmava. Sozinho, o hdrType nao responde a
          // pergunta que importa em MKV: "pedimos Dolby Vision e a TV entregou
          // Dolby Vision, ou ela rebaixou para HDR10?". Os relatos de fora
          // (Kodi, Plex, UMS) dizem que o webOS aciona DV nativo em MP4 perfis
          // 5 e 8 e cai para HDR10 em Matroska; esta linha e o que permite
          // confirmar ou desmentir isso NESTA TV, com medida em vez de fama.
          printf("[video] pipeline HDR: %s (source claimed DV=%d)\n",
                 vidHdr, dvRequest);
          // Vai tambem para os MARCOS, que sao legiveis no aparelho: o stdout
          // do app lancado pelo applicationManager nao chega a lugar nenhum, e
          // era por isso que esta medida — a unica que responde se a TV honrou
          // ou rebaixou o Dolby Vision — so existia em teoria.
          { char m[64];
            snprintf(m, sizeof m, "hdr do pipeline: %s (fonte DV=%d)",
                     vidHdr, dvRequest);
            milestone(m); } } } }
    // O Nuvio web que toca corretamente repassa estes valores sem alterar.
    // Para DolbyVision ele omite os dois blocos; buildVideoData faz o mesmo.
    { double x;
#define READ_SEI(name_str, dst) do { x = numberOf(p, "\"" name_str "\":"); if (x >= 0) dst = (long)x; } while (0)
      READ_SEI("displayPrimariesX0", seiX0); READ_SEI("displayPrimariesX1", seiX1);
      READ_SEI("displayPrimariesX2", seiX2); READ_SEI("displayPrimariesY0", seiY0);
      READ_SEI("displayPrimariesY1", seiY1); READ_SEI("displayPrimariesY2", seiY2);
      READ_SEI("whitePointX", seiWhiteX); READ_SEI("whitePointY", seiWhiteY);
      READ_SEI("minDisplayMasteringLuminance", seiMinLum);
      READ_SEI("maxDisplayMasteringLuminance", seiMaxLum);
      READ_SEI("maxContentLightLevel", seiMaxCLL);
      READ_SEI("maxPicAverageLightLevel", seiMaxFALL);
#undef READ_SEI
      x = numberOf(p, "\"colorPrimaries\":"); if (x >= 0) vuiPrim = (int)x;
      x = numberOf(p, "\"transferCharacteristics\":"); if (x >= 0) vuiTrans = (int)x;
      x = numberOf(p, "\"matrixCoeffs\":"); if (x >= 0) vuiMatrix = (int)x;
    }
  }
  if (strstr(p, "loadCompleted")) {
    milestone("video loadCompleted");
    // ORDEM: faixas primeiro, posicao depois. Trocar de faixa reinicia o
    // decode no pipeline; fazer isso DEPOIS do seek jogaria a posicao fora.
    if (audioToLoad >= 0) {
      int a2 = audioToLoad; audioToLoad = -1;
      if (a2 > 0) video_choose_audio(a2);
    }
    if (subUrlToLoad[0]) {
      char u[1024];
      snprintf(u, sizeof u, "%s", subUrlToLoad);
      subUrlToLoad[0] = 0; subToLoad = -1;
      video_subtitle_external(u);
    } else if (subToLoad >= 0) {
      int l2 = subToLoad; subToLoad = -1;
      video_choose_subtitle(l2);
    }
    if (startLoad > 0.5) {
      char bi[192];
      double target = startLoad;
      startLoad = 0.0; startRetainedEm = 0;
      posSec = target;
      media_clock_sample(target, mediaNow(), 0);
      seekNow(target);
      snprintf(bi, sizeof bi, "{\"mediaId\":\"%s\"}", media);
      call("play", bi, soLog);
    }
    if (posToLoad > 1.0) {
      double target = posToLoad;
      posToLoad = 0.0;
      video_fetch(target);
      milestone("retomado apos queda do pipeline");
    }
    // O pipeline e novo: o estilo da legenda nao sobrevive ao load anterior.
    applyStyle();
    ready = 1;
    volumeSend();
    if (cronAsked && !cronLoad) {
      cronLoad = 1;
      printf("[video] load->loadCompleted %lums\n", msSinceRequest());
    }
    // O bind do ACB vai para um fio proprio COM PAUSAS entre os passos.
    // Motivo medido: cada chamada do AcbAPI e assincrona (o servico responde
    // pelo barramento) e disparando tudo em sequencia o setMediaVideoData
    // chegava antes do register terminar — o servico respondia
    // "piplineID key Error!!", parava a sequencia e nunca mandava o stopMute.
    // Sem o stopMute o video fica mudo: tela preta com audio normal.
    // E POR SESSAO, nao uma vez por processo: sem isto a segunda reproducao
    // herda um ACB apontando para o mediaId morto da anterior.
    if (acb && media[0]) bindPending = 1;
  }
  if (strstr(p, "bufferRange")) {
    double e = numberOf(p, "\"endTime\":");
    if (e >= 0) bufferSec = e;
  }
  // PAUSA POR FALTA DE DADOS. O dono relatou "fica pausando" e os marcos nao
  // registravam NADA — porque encher e esvaziar o buffer nao gera evento neste
  // lado, e uma pausa dessas nao passa por `paused` nem por erro. Sem isto a
  // unica coisa que sobra e adivinhar.
  //
  // Carimba quanto do buffer havia no instante: e o numero que separa "a fonte
  // nao entrega" de "o decoder engasgou".
  if (strstr(p, "bufferingStart")) {
    char m[64];
    // So o PRIMEIRO de uma sequencia carimba. O uMS repete o bufferingStart
    // enquanto nao enche; reiniciar o relogio a cada repeticao daria um "faz
    // 0 ms que travou" eterno, que e exatamente o caso que se quer detectar.
    if (!bufferingSince) bufferingSince = SDL_GetTicks();
    media_clock_running(mediaNow(),0);
    snprintf(m, sizeof m, "buffering INICIO (buffer %+.1fs a frente)",
             bufferSec - posSec);
    milestone(m);
  }
  if (strstr(p, "bufferingEnd")) {
    char m[64];
    bufferingSince = 0;
    media_clock_running(mediaNow(),is_playing&&!pauseRequested);
    snprintf(m, sizeof m, "buffering FIM (buffer %+.1fs a frente)",
             bufferSec - posSec);
    milestone(m);
  }
  if (strstr(p, "playing")) {
    if (!is_playing) volumeSend();
    is_playing = 1;
    media_clock_running(mediaNow(),!bufferingSince&&!pauseRequested);
    if (acb && media[0]) {
      long task = 0;
      // COM RECORTE DE FONTE, reaplicar o recorte — e nao a janela lisa. A
      // janela lisa por cima do recorte devolvia o quadro inteiro: o trailer
      // (trailer.c) pedia o zoom antes do `playing`, esta linha desfazia, e a
      // tarja preta voltava (dono, 20/09/2026: "mas ta com a barra").
      if (fonX >= 0 && acbWindowCustom) {
        acbWindowCustomT(acb, fonX, fonY, fonW, fonH, dstX, dstY, dstW, dstH,
                        (dstX == 0 && dstY == 0 && dstW == 1920 && dstH == 1080), &task);
        printf("[video] crop reapplied with the stream already playing\n");
      } else {
        acbWindowT(acb, janX, janY, janW, janH,
                  (janX == 0 && janY == 0 && janW == 1920 && janH == 1080), &task);
        printf("[video] window reapplied with the stream already playing\n");
      }
      fflush(stdout);
    }
  }
  if (strstr(p, "paused")) {
    // So carimba quando NAO fomos nos que pausamos: pausa do dono e esperada,
    // pausa vinda do pipeline e o defeito.
    if (is_playing && !pauseRequested) milestone("pausado PELO PIPELINE");
    is_playing = 0;
    media_clock_running(mediaNow(),0);
  }
  if (strstr(p, "endOfStream")) { is_playing = 0; media_clock_running(mediaNow(),0); finished = 1; milestone("endOfStream"); }

  // ERRO DO PIPELINE. Nao havia tratamento nenhum: quando o uMS recusava um
  // seek ou perdia a fonte, o app simplesmente parava e ninguem sabia por que —
  // "eu passei e ele nao continuou mais" e exatamente o formato desse silencio.
  // Nao ha o que consertar sem saber a causa, e a causa vem no proprio evento.
  // ERRO DE VERDADE, e nao "errorCode: 0".
  //
  // A primeira versao carimbava tudo que tivesse `errorCode`, e o uMS manda
  // esse campo em resposta NORMAL — os marcos encheram de
  // `pipeline erro: errorText":"No Error"`, que e ruido escondendo o sinal.
  if (strstr(p, "errorText") && !strstr(p, "\"No Error\"")) {
    const char *q = strstr(p, "errorText");
    char m[96];
    snprintf(m, sizeof m, "pipeline erro: %.60s", q);
    { const char *ec = strstr(p, "\"errorCode\":");
      int cod = ec ? atoi(ec + 12) : 0;
      if (cod) errorCode = cod; }
    { char *n2; for (n2 = m; *n2; n2++) if (*n2 == '\n' || *n2 == '\r') *n2 = ' '; }
    milestone(m);
    // PIPELINE DESTRUIDO. Medido duas vezes na TV do dono: ~71 s depois de um
    // avanco, o uMS responde "com.webos.pipeline.<id> is not running" e o video
    // simplesmente para — o app nao fazia NADA, e era isso que ele descrevia
    // como "passei e nao continuou mais".
    //
    // Recarrega a mesma fonte e volta para onde estava. Nao e conserto da
    // CAUSA (o pipeline morre por algo entre o seek e a fonte do debrid, que
    // este lado nao enxerga), e sim de nao deixar o dono na tela parada.
    // AUDIO NAO SUPORTADO NAO E FONTE MORTA. MEDIDO no registro 1545 (webOS
    // 5, 1.4.0, MKV 2160p HDR10 com EAC3 6ch): o uMS manda errorCode 200
    // "Audio Codec Not Supported" e segue — loadCompleted, currentTime
    // andando ate 1946 s. Marcar `falhou` aqui fazia o watchdog de canal
    // pular a fonte e o trailer se dar por morto com a imagem tocando; e a
    // pessoa, sem som, nao recebia nenhuma explicacao. Agora e um aviso: o
    // player mostra que o audio desta fonte nao toca nesta TV.
    if (strstr(p, "\"errorCode\":200")) {
      audioNotSup = 1;
      milestone("audio nao suportado pela TV (errorCode 200): video segue");
    } else
    if (strstr(p, "is not running") && urlCurrent[0] && !recovering && recoverNoAdvance >= 2) {
      milestone("pipeline morreu de novo sem avancar: fonte falhou");
      failed = 1;
    } else
    if (strstr(p, "is not running") && urlCurrent[0] && !recovering) {
      recovering = 1;
      recoverNoAdvance++;
      resumeEm = posSec;
      // GUARDA AS ESCOLHAS. A posicao sozinha nao basta: o pipeline novo nasce
      // com a faixa 0 e a legenda desligada.
      audioToLoad = audioCurrent;
      subToLoad   = subCurrent;
      snprintf(subUrlToLoad, sizeof subUrlToLoad, "%s", subUrlCurrent);
      milestone("pipeline morreu: recarregando");
    } else failed = 1;
  }
  { double v = numberOf(p, "\"currentTime\":");
    if (v >= 0) {
      posSec = v / 1000.0;
      if (posSec > 0.0) recoverNoAdvance = 0;
      media_clock_sample(posSec,mediaNow(),is_playing&&!bufferingSince&&!seekEm);
      // Primeiro quadro com avanco: o numero de inicio de verdade.
      if (cronAsked && !cronFrame && posSec > 0.0) {
        cronFrame = 1;
        printf("[video] load->first frame %lums\n", msSinceRequest());
        // #111 (LG 50UA73006LA, webOS 25): "comeca com tela preta; trocar a
        // proporcao faz a imagem aparecer". Trocar a proporcao e a UNICA coisa
        // que reenvia o recorte, porque video_window_source descarta o pedido
        // igual ao anterior. COMPATIVEL COM o firmware ignorar o recorte que
        // chegou antes do primeiro quadro — NAO PROVADO, nao ha log do relator
        // nem webOS 25 aqui. Reaplicar o ultimo recorte agora e barato (uma
        // chamada) e a linha de log diz, no proximo registro, se ele foi aceito.
        cropNoFirstFrame();
        fflush(stdout);
      }
    } }
  { double v = numberOf(p, "\"duration\":");
    if (v >= 0) durSec = v / 1000.0; }
  return 1;
}

static int soLog(LSHandle *h, LSMessage *m, void *u) {
  (void)h; (void)u;
  printf("[video] %s\n", lsPayload(m)); fflush(stdout);
  return 1;
}

// LSCall com LSError PROPRIO, na pilha: assim nenhuma chamada divide o ERRO
// global com o LSRegister nem com outra chamada em outro fio. A falha agora diz
// o motivo, e a mensagem e liberada (antes ficava alocada a cada recusa).
static int lsCall2(const char *uri, const char *load, Filter cb, void *ctx,
                    const char *label2) {
  union { NvLsError e; char slack[256]; } er;
  unsigned long tok = 0;
  int ok;
  memset(&er, 0, sizeof er);
  if (lsErrorStart) lsErrorStart(&er);
  ok = lsCall(bus, uri, load, cb, ctx, &tok, &er);
  if (!ok) {
    const char *name_str = ls_reg_name_code(er.e.code);
    printf("[video] %s failed: code=%d (%s) msg=%.200s\n", label2, er.e.code,
           name_str ? name_str : "?", er.e.message ? er.e.message : "(empty)");
  }
  if (er.e.message && lsErrorFree) lsErrorFree(&er);
  return ok;
}

static void call(const char *method, const char *load, Filter cb) {
  char uri[128];
  snprintf(uri, sizeof uri, "luna://com.webos.media/%s", method);
  lsCall2(uri, load, cb, NULL, method);
}

// Variante para callbacks que precisam saber a qual sessao pertencem. O
// contexto e um inteiro convertido em ponteiro; nao ha alocacao para vazar nem
// memoria cujo tempo de vida possa acabar antes da resposta assincrona.
static void callCtx(const char *method, const char *load, Filter cb,
                      void *ctx) {
  char uri[128];
  snprintf(uri, sizeof uri, "luna://com.webos.media/%s", method);
  lsCall2(uri, load, cb, ctx, method);
}

// Chamada a OUTRO servico. O recorte de fonte NAO mora no com.webos.media: ele
// respondeu `Unknown method "setDisplayWindow" for category "/"`, e a lista do
// `ls-monitor -i com.webos.media` confirma que nao existe ali. Quem tem os
// metodos de janela e o com.webos.service.tv.display:
//
//   "setDisplayWindow":       {"provides":["tv.management","private","tv.settings","all","public"]}
//   "setCustomDisplayWindow": idem
//
// setCustomDisplayWindow e o que aceita a fonte junto do destino, que e o
// recorte de que o zoom precisa.
static void callEm(const char *service, const char *method,
                     const char *load, Filter cb) {
  char uri[160], rot[160];
  snprintf(uri, sizeof uri, "luna://%s/%s", service, method);
  snprintf(rot, sizeof rot, "%s/%s", service, method);
  lsCall2(uri, load, cb, NULL, rot);
}

static int toLoad(LSHandle *h, LSMessage *m, void *u) {
  const char *p = lsPayload(m), *q;
  char b[256];
  unsigned mySession = (unsigned)(uintptr_t)u;
  (void)h;
  printf("[video] load: %s\n", p ? p : "(null)"); fflush(stdout);
  if (mySession != session) {
    printf("[video] old load ignored (session %u, current %u)\n",
           mySession, session);
    // Um load cancelado ainda pode criar um pipeline no uMS. Liberar esse
    // recurso evita deixar o decoder ocupado quando o usuario reabre o filme.
    char old[96] = "";
    if (p) js_text(p, NULL, "mediaId", old, sizeof old);
    if (old[0] && strcmp(old, media)) {
      snprintf(b, sizeof b, "{\"mediaId\":\"%s\"}", old);
      call("unload", b, soLog);
    }
    return 1;
  }
  if (!p || media[0]) return 1;
  q = strstr(p, "\"mediaId\":\"");
  if (!q) return 1;
  q += 11;
  { const char *f = strchr(q, '"');
    if (!f || f - q >= (int)sizeof media) return 1;
    memcpy(media, q, f - q); media[f - q] = 0; }

  snprintf(b, sizeof b, "{\"connectionId\":\"%s\"}", media);
  call("notifyForeground", b, soLog);
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\"}", media);
  callCtx("subscribe", b, toEvent, (void *)(uintptr_t)mySession);
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"type\":\"video\",\"index\":0}", media);
  call("selectTrack", b, soLog);
  // With a start position, play waits for loadCompleted (seek first).
  if (startLoad > 0.5) { startRetainedEm = SDL_GetTicks() | 1u; return 1; }
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\"}", media);
  call("play", b, soLog);
  return 1;
}

int video_play_em(const char *url, double seconds) {
  startRequest = seconds > 0.5 ? seconds : 0.0;
  return video_play(url);
}

static void *runLoop(void *u) { (void)u; loopRun(loop); return NULL; }

// O ACB EXIGE um callback de verdade. Passar NULL nao e ignorado: no primeiro
// evento ele salta para o endereco 0 e o app morre com SIGSEGV em pc=0x0, longe
// do ponto onde o NULL foi escrito.
static void acbNotified(long h, long task, long event,
                         long estApp, long estPlays, int reply) {
  (void)h; (void)task;
  printf("[video] acb event=%ld app=%ld plays=%ld resp=%d\n",
         event, estApp, estPlays, reply);
  fflush(stdout);
}

#define YES(h, v, n) do { \
    *(void **)(&v) = dlsym(h, n); \
    if (!v) { printf("[video] missing %s\n", n); return 0; } \
  } while (0)

static int start(int auto_);
int video_start(void)      { return start(0); }
int video_start_auto(void) { return start(1); }
int video_log_denied(void) { return regDenied; }

static int start(int auto_) {
  void *L, *G, *A;
  if (on) return 1;
  if (!ls_reg_can_try(&regState, SDL_GetTicks(), auto_)) {
    if (ls_reg_gaveup(&regState) && !regWarnedGiveup) {
      regWarnedGiveup = 1;
      printf("[video] registration refused %d time(s) (%s): the trailer stops trying "
             "this session; play still tries\n", regState.failures,
             ls_reg_name_code(regState.lastCode)
               ? ls_reg_name_code(regState.lastCode) : "?");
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
    // webOS 5+: sem ACB, a janela exportada da SDL e quem prende o plano.
    // dlopen(NULL) devolve o handle do PROPRIO processo: a libSDL2 ja esta
    // carregada (o binario linka contra ela), entao os simbolos, quando
    // existem, estao ai. dlopen de outra copia da SDL daria dois estados dela
    // no mesmo processo. (RTLD_DEFAULT faria o mesmo, mas exige _GNU_SOURCE.)
    void *me = dlopen(NULL, RTLD_NOW);
    printf("[video] no libAcbAPI (webOS 5+): trying the SDL exported window\n");
    *(void **)(&sdlExpCreate)    = dlsym(me, "SDL_webOSCreateExportedWindow");
    *(void **)(&sdlExpWindow)   = dlsym(me, "SDL_webOSSetExportedWindow");
    *(void **)(&sdlExpCrop)  = dlsym(me, "SDL_webOSExportedSetCropRegion");
    *(void **)(&sdlExpDestroy) = dlsym(me, "SDL_webOSDestroyExportedWindow");
    // O recorte de fonte e opcional (custa o zoom, nao a imagem), do mesmo jeito
    // que AcbAPI_setCustomDisplayWindow e opcional no caminho do ACB.
    if (!sdlExpCrop) printf("[video] no SDL_webOSExportedSetCropRegion; zoom unavailable\n");
    if (!sdlExpCreate || !sdlExpWindow) {
      printf("[video] this TV has neither ACB nor an exported window; no video path\n");
      return 0;
    }
    { const char *id = sdlExpCreate(0);   /* 0 = ..._TYPE_VIDEO */
      if (!id || !*id) { printf("[video] SDL_webOSCreateExportedWindow returned no id\n"); return 0; }
      snprintf(expWin, sizeof expWin, "%s", id);
      printf("[video] exported window: %s\n", expWin); }
  }

  YES(L, lsRegister, "LSRegister");
  YES(L, lsAttach,   "LSGmainAttach");
  YES(L, lsCall,     "LSCall");
  YES(L, lsPayload,  "LSMessageGetPayload");
  // Soft: sem eles o erro so fica sem `magic` e sem liberar, como era antes.
  *(void **)(&lsErrorStart) = dlsym(L, "LSErrorInit");
  *(void **)(&lsErrorFree) = dlsym(L, "LSErrorFree");
  // Soft como acbWindowCustom: so e usado na limpeza de um registro a meio
  // caminho; faltar numa lib nao pode custar o video inteiro.
  *(void **)(&lsUnregister) = dlsym(L, "LSUnregister");
  YES(G, loopNew,   "g_main_loop_new");
  YES(G, loopRun,  "g_main_loop_run");
  YES(G, loopStop,  "g_main_loop_quit");
  if (A) {
  YES(A, acbCreate,    "AcbAPI_create");
  YES(A, acbStart,  "AcbAPI_initialize");
  YES(A, acbSink,     "AcbAPI_setSinkType");
  YES(A, acbMedia,    "AcbAPI_setMediaId");
  YES(A, acbState,   "AcbAPI_setState");
  YES(A, acbWindow,   "AcbAPI_setDisplayWindow");
  // NAO usa SIM: se a lib desta TV nao tiver o simbolo, o app segue sem zoom
  // em vez de nao iniciar. O recorte e util, mas nao vale o app inteiro.
  *(void **)(&acbWindowCustom) = dlsym(A, "AcbAPI_setCustomDisplayWindow");
  if (!acbWindowCustom) printf("[video] no AcbAPI_setCustomDisplayWindow; zoom unavailable\n");
  YES(A, acbDestroy, "AcbAPI_destroy");
  YES(A, acbConnect, "AcbAPI_connectDass");
  YES(A, acbVideoData, "AcbAPI_setMediaVideoData");
  // NAO usa SIM, pela mesma razao de AcbAPI_setCustomDisplayWindow logo acima.
  // Os dumps de firmware da webosbrew mostram AcbAPI_setMediaAudioData ausente
  // na webOS 3.4.0 (W16N, 2016) e presente na 3.9.2 e na 4.10. Com SIM o
  // simbolo faltando derrubava video_start() inteiro e a TV de 2016 ficava
  // sem NENHUM caminho de video por causa de um printf de diagnostico.
  *(void **)(&acbAudioData) = dlsym(A, "AcbAPI_setMediaAudioData");
  if (!acbAudioData) printf("[video] no AcbAPI_setMediaAudioData; going on without it\n");
  }

  // O nome PRECISA casar com o padrao do papel LS2 do app
  // (allowedNames: "com.webos.media.client.*"). Qualquer outro nome e recusado
  // pelo hub e nada depois disso acontece.
  //
  // O nome fixo e o que o uMS espera no dia a dia. Depois de um deploy que mata
  // o processo sem video_end(), o hub ainda segura esse nome por um tempo
  // e o novo arranque cai em "LSRegister recusado" para sempre no nome fixo.
  // O sufixo com o PID e o mesmo padrao permitido e libera o trailer/player sem
  // esperar o hub soltar o cadastro fantasma.
  //
  // O nome alternativo continua sendo tentado em qualquer recusa: nao se sabe
  // com que codigo o caso do deploy (o que motivou o sufixo) recusava, porque o
  // log nao lia o codigo direito. Quem limita o custo e a politica acima.
  bus = NULL;
  errorClear();
  if (!lsRegister("com.webos.media.client.nuvio", &bus, ERROR)) {
    char alt[64];
    logErrorLs("LSRegister nome fixo recusado");
    snprintf(alt, sizeof alt, "%s.%d", "com.webos.media.client.nuvio", (int)getpid());
    printf("[video] trying %s\n", alt);
    bus = NULL;
    errorClear();
    if (!lsRegister(alt, &bus, ERROR)) {
      int cod = ERROR_U.e.code;
      logErrorLs("LSRegister recusado");
      if (!regState.failures) logContextLs();
      ls_reg_failed(&regState, cod, SDL_GetTicks());
      if (cod == LSR_PERMISSION) regDenied = 1;
      errorClear();
      bus = NULL;
      return 0;
    }
  }
  if (!loop) loop = loopNew(NULL, 0);
  errorClear();
  if (!lsAttach(bus, loop, ERROR)) {
    logErrorLs("attach falhou");
    // Devolve o nome ao hub: sem isto o registro fica preso e a PROXIMA
    // tentativa de video_start cai no "LSRegister recusado" para sempre.
    errorClear();
    if (lsUnregister) lsUnregister(bus, ERROR);
    errorClear();
    bus = NULL;
    ls_reg_failed(&regState, 0, SDL_GetTicks());
    return 0;
  }
  errorClear();
  ls_reg_gave_right(&regState);
  regDenied = 0;
  // Laco proprio: o LS2 exige um GMainLoop girando, e girar isso no laco de
  // desenho custaria quadros. As respostas chegam neste fio e so mexem em
  // variaveis simples, lidas pelo desenho sem trava.
  pthread_create(&thread, NULL, runLoop, NULL);

  if (A) {
    readSettingsAcb();
    acb = acbCreate();
    acbStartT(acb, kindPlayer, NV_APP_ID, (void *)acbNotified);
    acbSinkT(acb, kindSink);
  }
  on = 1;
  tvMuteRestore();
  // The TV's memory level, logged on every change: if webOS closes the app
  // under memory pressure, the log shows the level climbing first.
  callEm("com.webos.memorymanager", "getCurrentMemState", "{\"subscribe\":true}", toMemory);
  printf("[video] ready (webOS %d, acb=%ld, window=%s)\n",
         webosBigger(), acb, expWin[0] ? expWin : "-");
  fflush(stdout);
  return 1;
}

// --- recuo automatico do Dolby Vision ---------------------------------------
//
// MEDIDO na OLED65C9, dois arquivos DV em MKV:
//   arquivo A: sem DolbyHdrInfo toca em HDR10; COM o bloco engata Dolby Vision.
//   arquivo B: sem o bloco toca normal (HDR10, com imagem); COM o bloco fica
//              SO O AUDIO, e o pipeline nunca reporta videoInfo.
// Testado 8/"single" e 7/"dual" no arquivo B: os dois quebram igual.
//
// Como nao demuxamos, nao ha como saber de antemao em qual dos dois casos a
// fonte cai — declarar as cegas ganha DV num arquivo e perde a IMAGEM no outro,
// que e troca ruim. Entao a declaracao vira uma APOSTA COM PRAZO: se o pipeline
// nao reportar videoInfo em NV_DV_DEADLINE_MS, recarrega a mesma URL sem o bloco.
// O custo e alguns segundos no arquivo que nao aceita; o ganho e nunca ficar
// sem imagem por causa de uma afirmacao nossa.
#define NV_DV_DEADLINE_MS 7000


// --- idioma das legendas lido do proprio arquivo -----------------------------
// Ver a nota no ponto de disparo, logo abaixo do parse do sourceInfo.
// INICIO DOS CREDITOS, em segundos, ou 0 quando o arquivo nao diz.
//
// Sai do capitulo final do Matroska, lido na MESMA descida de 320 KB que ja
// buscava as faixas. E o "marcador correto" que faltava: sem ele, quando os
// creditos comecam so pode ser chutado, e o chute erra em minutos — cedo demais
// rouba o desfecho, tarde demais aparece com os creditos ja rolando.
// Dois valores, e nao um: o do NOME e conclusivo assim que lido; o POSICIONAL
// depende da duracao, que quase sempre ainda e 0 quando o cabecalho termina de
// ser lido (o fio do MKV corre junto com a abertura da sessao de video). Fixar
// o posicional ali daria 0 sempre, e a regra existiria sem nunca valer.
static double creditsNamed;   // capitulo que se identifica como creditos
static double creditsLast;    // inicio do ultimo capitulo, seja qual for

double video_credits(void) {
  double dur;
  if (creditsNamed > 1.0) return creditsNamed;
  dur = video_duration();
  // O ultimo capitulo so vale como creditos se comecar no ultimo quarto: em
  // disco com um capitulo a cada cinco minutos, o ultimo e uma cena qualquer.
  if (creditsLast > 1.0 && dur > 1.0 && creditsLast > dur * 0.75)
    return creditsLast;
  return 0.0;
}

static void *readMkv(void *arg) {
  MkvTrack fx[MKV_MAX_TRACKS];
  MkvCap   caps[MKV_MAX_CAPS];
  char url[sizeof urlCurrent];
  int n, i, j, matched = 0, nCaps = 0;
  (void)arg;

  snprintf(url, sizeof url, "%s", urlCurrent);

  n = mkv_tracks_e_caps(url, fx, MKV_MAX_TRACKS, caps, MKV_MAX_CAPS, &nCaps);
  if (nCaps > 0) {
    creditsNamed = mkv_credits_named(caps, nCaps);
    creditsLast  = nCaps > 1 ? caps[nCaps - 1].start : 0.0;
    printf("[mkv] %d chapters; named credits at %.0fs, last \"%s\" at %.0fs\n",
           nCaps, creditsNamed, caps[nCaps - 1].name_str, creditsLast);
    fflush(stdout);
  }
  if (n < 1) {
    // Sem isto o unico sinal era uma linha de stdout, que na TV nao chega a
    // lugar nenhum — e a lista ficava em "Legenda 1, Legenda 2" sem ninguem
    // saber se o arquivo nao e MKV, se o Range falhou ou se o cabecalho passa
    // dos 2 MB que baixamos.
    milestone("mkv: nenhuma faixa lida (nao e MKV, ou Range falhou)");
    threadMkvLive = 0; return NULL;
  }

  // SEM MUTEX, e de proposito: este arquivo nao tem um. trackSub ja e escrito
  // pelo fio de resposta do luna e lido pelo desenho sem trava nenhuma, e
  // introduzir uma trava so aqui daria falsa seguranca — protegeria a escrita
  // e nao a leitura. O dano possivel e um rotulo lido pela metade em UM quadro;
  // por isso cada campo e preenchido de uma vez, com um snprintf so, e o
  // rotulo (que e o que aparece) e escrito por ULTIMO, depois do idioma.
  //
  // O trackNum do sourceInfo da LG e o ORDINAL entre as legendas do arquivo,
  // NAO o TrackNumber do Matroska (#92, medido: ver mkv_match_subtitles). Esta
  // nota dizia o contrario, e o casamento por TrackNumber deslocava tudo: a
  // legenda N da TV recebia o codec e o idioma da TrackEntry de numero N — a
  // primeira nao casava com nada (sem selo ASS, desenhada pela TV), a segunda
  // virava o video, a terceira o audio, e dai em diante cada uma levava o que
  // era da legenda tres posicoes antes. O mkvass colhia essa mesma faixa
  // errada: o "Italian" do relato tocava as falas em ingles.
  // Image tracks appended by an earlier read of this source (numero < 0, at
  // the end) are not the TV's: drop them before matching, they come back below.
  { int k = 0;
    while (k < nSub && trackSub[k].number >= 0) k++;
    nSub = k; }
  { int tv[NV_TRACK_MAX], idx[NV_TRACK_MAX], mode, nt = nSub;
    if (nt > NV_TRACK_MAX) nt = NV_TRACK_MAX;
    for (i = 0; i < nt; i++) tv[i] = trackSub[i].number;
    mode = mkv_match_subtitles(fx, n, tv, nt, idx);
    // DIAGNOSTICO que faltou no #92: sem as duas listas lado a lado no log, o
    // deslocamento parecia "a TV desenha mal" e ninguem via que era o app.
    { int nFile = 0;
      for (j = 0; j < n; j++) {
        if (fx[j].kind == 17) nFile++;
        printf("[mkv] track num=%d type=%d codec=%s lang=%s name=%s\n", fx[j].number,
               fx[j].kind, fx[j].codec, fx[j].lang[0] ? fx[j].lang : "-",
               fx[j].name_str[0] ? fx[j].name_str : "-");
      }
      // As CONTAGENS entram na linha: "nenhum" com tv != arquivo e a TV
      // escondendo (ou o trecho de 320 KB cortando) faixas — e nesse caso
      // NENHUMA faixa ASS vai ao overlay do app, todas ficam com a TV.
      printf("[mkv] TV subtitles vs file: mode=%s (tv=%d, file=%d, TV list %s)\n",
             mode == MKV_MATCH_ORDINAL ? "ordinal" : mode == MKV_MATCH_NUMBER ? "trackNumber" :
             mode == MKV_MATCH_NO_IMAGE ? "no image" : "none",
             nt, nFile, nSub > NV_TRACK_MAX ? "CUT at NV_FAIXA_MAX" : "whole");
      if (mode == MKV_MATCH_NOTHING && nt > 0) {
        char m[96];
        snprintf(m, sizeof m, "mkv: legendas nao casaram (tv=%d, arquivo=%d): ASS fica com a TV", nt, nFile);
        milestone(m);
      } }
    for (i = 0; i < nt; i++) {
      VideoTrack *f = &trackSub[i];
      int alreadyHasLang = f->lang[0] != 0, ordinal = -1, k;
      const MkvTrack *m;
      j = idx[i];
      printf("[mkv]   tv[%d] trackNum=%d idiomaTV=%s -> %s%d %s %s\n", i, f->number,
             f->lang[0] ? f->lang : "-", j >= 0 ? "num=" : "no pair", j >= 0 ? fx[j].number : 0,
             j >= 0 ? fx[j].codec : "", j >= 0 && fx[j].lang[0] ? fx[j].lang : "");
      if (j < 0) continue;
      m = &fx[j];
      for (k = 0; k < j; k++) if (fx[k].kind == 17) ordinal++;
      ordinal++;
      // O codec e o ordinal entram SEMPRE (a folha marca a faixa ASS pelo codec
      // e o mkvass colhe pelo ordinal); idioma e nome so quando o sourceInfo da
      // TV nao trouxe idioma.
      snprintf(f->codec, sizeof f->codec, "%s", m->codec);
      f->ordinalMkv = ordinal;
      f->numberMkv = m->number;
      if (alreadyHasLang) continue;
      if (m->lang[0] && strcmp(m->lang, "und")) {
        snprintf(f->lang, sizeof f->lang, "%s", m->lang);
        matched++;
      }
      // O NOME da faixa ("Forced", "SDH", "Full") e o que separa duas legendas
      // do MESMO idioma. Sem ele o dono ve "Portugues" tres vezes e escolhe no
      // escuro — e essa e justamente a lista que ele reclamou.
      if (m->name_str[0])
        snprintf(f->label2, sizeof f->label2, "%s%s%s",
                 f->lang[0] ? i18n(lang_name(f->lang)) : "",
                 f->lang[0] ? "  \xc2\xb7  " : "", m->name_str);
      else if (f->lang[0])
        snprintf(f->label2, sizeof f->label2, "%s", i18n(lang_name(f->lang)));
    }
    fflush(stdout); }
  // PGS (Blu-ray/remux): LG's pipeline does not list image subtitles at all.
  // The app decodes and draws them (pgs.c/imgsub via subtitle_engine.c), so
  // they join the end of the list with a negative numero (never sent to
  // selectTrack) and the file's TrackNumber for the subtitle service.
  { int ord = -1, fresh_ones = 0;
    for (j = 0; j < n && nSub < NV_TRACK_MAX; j++) {
      VideoTrack *f;
      if (fx[j].kind != 17) continue;
      ord++;
      if (strcmp(fx[j].codec, "S_HDMV/PGS")) continue;
      for (i = 0; i < nSub; i++) if (trackSub[i].numberMkv == fx[j].number) break;
      if (i < nSub) continue;
      f = &trackSub[nSub];
      memset(f, 0, sizeof *f);
      f->number = -1 - fresh_ones;
      f->ordinalMkv = ord;
      f->numberMkv = fx[j].number;
      snprintf(f->codec, sizeof f->codec, "%s", fx[j].codec);
      if (fx[j].lang[0] && strcmp(fx[j].lang, "und"))
        snprintf(f->lang, sizeof f->lang, "%s", fx[j].lang);
      if (fx[j].name_str[0])
        snprintf(f->label2, sizeof f->label2, "%s%s%s",
                 f->lang[0] ? i18n(lang_name(f->lang)) : "",
                 f->lang[0] ? "  \xc2\xb7  " : "", fx[j].name_str);
      else if (f->lang[0])
        snprintf(f->label2, sizeof f->label2, "%s", i18n(lang_name(f->lang)));
      else
        snprintf(f->label2, sizeof f->label2, i18n("Subtitle %d"), nSub + 1);
      nSub++; fresh_ones++;
      printf("[mkv] PGS num=%d lang=%s name=%s: drawn by the app\n", fx[j].number,
             f->lang[0] ? f->lang : "-", fx[j].name_str[0] ? fx[j].name_str : "-");
    }
    if (fresh_ones) { char m[64]; snprintf(m, sizeof m, "mkv: %d legendas PGS na lista", fresh_ones); milestone(m); } }
  { char m[64];
    snprintf(m, sizeof m, "mkv: %d faixas lidas, %d legendas com idioma", n, matched);
    milestone(m); }
  printf("[mkv] %d subtitles got a language\n", matched);
  fflush(stdout);
  threadMkvLive = 0;
  return NULL;
}

static long  msOfLoad = 0;

static long nowMs(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static int playInner(const char *url, int withDV);

int video_play(const char *url) {
  tvMuteWants = 0;   // a new source plays with sound unless the trailer asks again
  startLoad = startRequest; startRequest = 0.0; startRetainedEm = 0;
  vidRateReceived = 0;
  volTarget = -1;   // a new source starts at the pipeline's volume until asked
  // Each source starts at normal speed.
  speed = velSent = 1.0;
  media_clock_rate(mediaNow(), 1.0);
  dvIndented = 0;
  failed = 0; finished = 0; audioNotSup = 0; errorCode = 0;
  // FONTE NOVA, decisao nova: o "sem HDR" era sobre o arquivo anterior.
  noDVForced = 0;
  // Titulo novo: o marcador do anterior nao vale. Sem isto um filme sem
  // capitulos herdaria os creditos do filme de antes — e o painel subiria numa
  // hora sem relacao nenhuma com o que esta tocando.
  creditsNamed = creditsLast = 0.0;
  snprintf(urlCurrent, sizeof urlCurrent, "%s", url ? url : "");
  return playInner(url, 1);
}

// Chamado uma vez por quadro. So existe para o prazo acima: sem ele o recuo
// dependeria de o usuario perceber que nao ha imagem e sair da tela.
void video_pump(void) {
  tvMutePump();
  velPump();
  // O ACB demora cerca de 1,5 s para ligar uma sessao. Se o usuario sair e
  // reabrir nesse intervalo, o loadCompleted novo encontra bindLive=1. Antes
  // ele simplesmente desistia para sempre; agora o pedido fica pendente.
  if (bindPending && !bindLive && acb && media[0]) {
    bindPending = 0;
    bindLive = 1;
    if (pthread_create(&threadBind, NULL, attachPlan, NULL) == 0)
      pthread_detach(threadBind);
    else {
      bindLive = 0;
      bindPending = 1;
    }
  }
  // SONDA DE MKV so com folga de buffer. 20 s a frente e o sinal de que a
  // fonte esta entregando mais rapido do que o decoder consome, e portanto de
  // que ha banda sobrando para os 320 KB do cabecalho.
  //
  // Com o inicio do arquivo JA LIDO pela pre-busca do mkvass (#92, v1.4.7) a
  // sonda nao custa rede: dispara logo, e a legenda automatica decide no
  // sourceInfo em vez de esperar os 20 s de buffer.
  if (mkvPending && !threadMkvLive && urlCurrent[0] &&
      (bufferSec - posSec >= 20.0))
    video_probe_mkv_now();
  if (startRetainedEm && startLoad > 0.5 && media[0] &&
      SDL_GetTicks() - startRetainedEm >= 2500u) {
    char b[192];
    double target = startLoad;
    startLoad = 0.0; startRetainedEm = 0;
    milestone("play retido sem loadCompleted: toca e busca");
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\"}", media);
    call("play", b, soLog);
    video_fetch(target);
  }
  // Avanco pendente que ja repousou.
  if (seekEm && SDL_GetTicks() >= seekEm) {
    Uint32 q = seekEm; seekEm = 0; (void)q;
    seekNow(seekTarget);
  }
  // RECUPERACAO DO PIPELINE, no fio principal. Ver a nota em `recuperando`.
  if (recovering) {
    double target = resumeEm;
    recovering = 0;
    int attempts = recoverNoAdvance;   // video_stop inside zeroes it
    milestone("recarregando a fonte");
    int ok = playInner(urlCurrent, !noDVForced);
    recoverNoAdvance = attempts;
    if (ok && target > 1.0) {
      // O seek so vale depois do load; guardar o alvo e deixar o
      // loadCompleted aplica-lo evita mandar posicao para um pipeline que
      // ainda nao existe.
      posToLoad = target;
    }
  }
  // O recuo por prazo foi REMOVIDO por nao funcionar: o gatilho era "o pipeline
  // nao reportou videoInfo", e o uMS reporta videoInfo, sourceInfo e
  // loadCompleted normalmente mesmo nos arquivos que ficam sem imagem. Medido:
  // videoInfo 3840x1606 hdrType=DolbyVision e loadCompleted em 3212ms, tela
  // preta com audio correndo. Nao ha no uMS sinal de QUADRO EXIBIDO — o
  // currentTime avanca puxado pelo audio.
  //
  // A funcao fica porque a batida por quadro e util assim que existir um sinal
  // melhor (contador de quadros, ou o proprio perfil lido do MKV).
  (void)dvInLoad; (void)dvIndented; (void)sawVideo;
  (void)msOfLoad; (void)urlCurrent; (void)nowMs; (void)playInner;
}

// CABECALHOS EXIGIDOS PELO ADDON, ver video.h.
static char cabsHttp[1024];
void video_set_headers(const char *cabs) {
  snprintf(cabsHttp, sizeof cabsHttp, "%s", cabs ? cabs : "");
}
const char *video_headers_current(void) { return cabsHttp; }

// Monta o "httpHeader" do payload do load a partir das linhas "Nome: valor".
//
// DE ONDE SAI ESTA CHAVE, porque ela nao esta em documentacao publica: foi
// lida no proprio aparelho. Em /usr/lib/libcbe.so, a tabela de opcoes de
// media_option de umediaclient_impl.cc traz "httpHeader" entre
// "usePipelinePreload" e "bufferControl" — irma de "useSeekableRanges" e
// "bufferControl", que sao exatamente as que este payload ja usa e que
// funcionam. E /usr/lib/libpf-1.0.so consome PF_HTTP_HEADER_REFERRER,
// PF_HTTP_HEADER_USER_AGENT e PF_HTTP_HEADER_COOKIES, que sao os tres campos
// abaixo.
//
// METODO QUE NAO SERVIU, registrado para ninguem repetir: procurar as chaves no
// binario do umediaserver da ZERO — e da zero tambem para "bufferControl" e
// "useSeekableRanges", que comprovadamente funcionam. Quem parseia e libcbe, e
// nao o umediaserver. E `luna-send` por ssh nao imprime resposta NENHUMA nesta
// TV, nem de getSystemTime, entao tambem nao serve de sonda.
static void buildHttpHeader(char *dst, unsigned size) {
  char copy[1024], ref[320], ua[320], ck[320];
  char *l, *ctx = NULL;
  int some = 0;
  dst[0] = 0; ref[0] = 0; ua[0] = 0; ck[0] = 0;
  if (!cabsHttp[0]) return;
  snprintf(copy, sizeof copy, "%s", cabsHttp);
  for (l = strtok_r(copy, "\n", &ctx); l; l = strtok_r(NULL, "\n", &ctx)) {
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
    // Origin e qualquer outro ficam de fora: libpf so consome estes tres, e
    // inventar campo no payload e o tipo de coisa que o uMS ignora calado.
  }
  if (!ref[0] && !ua[0] && !ck[0]) return;
  // A FORMA CERTA E O ANINHAMENTO, e ela foi MEDIDA na C9 em 18/09 — nao ha
  // documentacao publica disto.
  //
  // O que funciona e  option.transmission.httpHeader.referer . Testei seis
  // formas no aparelho, todas com o mesmo canal e o mesmo Referer, e so esta
  // faz o pipeline tocar:
  //
  //   {"httpHeader":{"referer":...}}                  -> errorCode 203
  //   {"httpHeader":"Referer: ..."}                   -> errorCode 203
  //   {"httpHeader":{"Referer":...}}  (maiusculo)     -> errorCode 203
  //   {"referer":...} solto em option                 -> errorCode 203
  //   {"option":{"httpHeader":{...}}}                 -> errorCode 203
  //   {"transmission":{"httpHeader":{"referer":...}}} -> errorCode 0, TOCA
  //
  // "errorCode 203" e "AV Type Not Founded": o pipeline buscou a pagina de 403
  // em vez do video. Com a forma certa o log mostra o buffer subindo
  // (endTime 0 -> 5 -> 11 -> 17 -> 23 s) e nenhuma linha de erro depois do load.
  //
  // O nome "httpHeader" saiu da tabela de media_option de libcbe.so e os campos
  // de PF_HTTP_HEADER_REFERRER/_USER_AGENT/_COOKIES de libpf-1.0.so. O que
  // faltava era o pai: "transmission", que esta na mesma tabela.
  //
  // MEDIDO: so o "referer" foi provado tocando. "userAgent" e "cookies" vao
  // junto porque libpf os consome com o mesmo prefixo, mas nao ha aqui um caso
  // que dependa deles — se um dia um addon exigir, confira antes de assumir.
  { int u = snprintf(dst, size, "\"transmission\":{\"httpHeader\":{");
    if (ref[0]) { u += snprintf(dst + u, size - u, "%s\"referer\":\"%s\"", some++ ? "," : "", ref); }
    if (ua[0])  { u += snprintf(dst + u, size - u, "%s\"userAgent\":\"%s\"", some++ ? "," : "", ua); }
    if (ck[0])  { u += snprintf(dst + u, size - u, "%s\"cookies\":\"%s\"", some++ ? "," : "", ck); }
    snprintf(dst + u, size - u, "}},");
  }
  printf("[video] httpHeader no load: %s\n", dst); fflush(stdout);
}

static int playInner(const char *url, int withDV) {
  // 8 KB E NAO 2: a URL de fonte vai ate 4096 (Stream.url) e a do Pluto TV
  // leva ~1,7 KB de query com JWT. Com 2048 o snprintf CORTAVA o JSON no meio
  // e o uMS respondia `Method "load" for category "/" was not handled` — que
  // se le como "o servico sumiu", nao como "mandei JSON pela metade". MEDIDO
  // na C9 em 18/09 com dois canais do Pluto. A conferencia de tamanho logo
  // abaixo transforma o proximo estouro em erro com nome.
  char load[8192];
  unsigned mySession;
  if (!on && !video_start()) return 0;
  video_stop();
  mySession = ++session;
  sawVideo = 0;
  // O retangulo aplicado e da SESSAO: sem zerar, uma sessao nova que calcule o
  // mesmo rect cairia no "ja e esse" e nunca chegaria a mandar nada ao plano.
  // (noUms NAO zera: se esta TV nao entende o recorte de fonte, nao passa a
  // entender no titulo seguinte, e insistir so arrisca a imagem de novo.)
  fonX = -1; dstX = dstY = dstW = dstH = -1;
  posSec = durSec = bufferSec = 0; is_playing = ready = 0; media[0] = 0;
  media_clock_sample(0,mediaNow(),0);
  bufferingSince = 0;
  nAudio = nSub = 0; audioCurrent = 0; subCurrent = -1; vidAtmos = 0;
  subUrlCurrent[0] = 0; mkvPending = 0;
  snprintf(vidHdr, sizeof vidHdr, "none");
  seiX0 = seiX1 = seiX2 = seiY0 = seiY1 = seiY2 = 0;
  seiWhiteX = seiWhiteY = seiMinLum = seiMaxLum = seiMaxCLL = seiMaxFALL = 0;
  vuiPrim = vuiTrans = vuiMatrix = 2;
  // A afirmacao de DV da fonte escolhida sobrevive ao reset: e ela que o bind
  // descreve ao tv.display. Sem ela, toda sessao nasceria "none".
  vidDV = dvRequest;
  cronAsked = 1; cronLoad = 0; cronFrame = 0;
  clock_gettime(CLOCK_MONOTONIC, &t0Request);
  // windowId "window_id_dummy" NAO e enfeite: com string vazia o load responde
  // returnValue:true, aloca mediaId e nunca busca o arquivo. Falha muda.
  // DolbyHdrInfo: e assim que o Kodi anuncia Dolby Vision a este mesmo pipeline
  // (xbmc/cores/VideoPlayer/MediaPipelineWebOS.cpp):
  //   contents["DolbyHdrInfo"]["encryptionType"] = "clear"
  //   contents["DolbyHdrInfo"]["profileId"]      = dovi.dv_profile
  //   contents["DolbyHdrInfo"]["trackType"]      = el_present_flag ? "dual" : "single"
  //
  // DIFERENCA QUE PODE INVALIDAR TUDO ISTO, e por isso e um EXPERIMENTO: o Kodi
  // demuxa com ffmpeg e ENTREGA BUFFERS por option.externalStreamingInfo, onde
  // esse bloco vive. Nos passamos uma URI e a TV faz HTTP, demux e decode.
  // Declarar o bloco no modo URI pode ser ignorado em silencio — e a unica forma
  // de saber e medir o hdrType que volta.
  //
  // profileId 8 / "single" e o que o Kodi declara DEPOIS de converter o perfil 7,
  // nao o que o arquivo tem. Como nao demuxamos, nao sabemos o perfil real; por
  // isso os valores sao ajustaveis por variavel de ambiente para poder testar
  // 7/"dual" contra 8/"single" no mesmo arquivo sem recompilar.
  char dolby[192] = "";
  dvInLoad = 0;
  if (dvRequest && withDV) {
    // Os valores tambem saem de /tmp/nuvio-dv.conf ("<perfil> <trilha>", ex:
    // "7 dual"), porque o app e lancado pelo SAM e nao da para passar variavel
    // de ambiente por ali. Sem o arquivo, valem o ambiente e depois o padrao.
    static char pFile[16], tFile[16];
    const char *profile = getenv("NUVIO_DV_PROFILE");
    const char *track = getenv("NUVIO_DV_TRACK");
    { FILE *f = fopen("/tmp/nuvio-dv.conf", "r");
      if (f) {
        pFile[0] = tFile[0] = 0;
        if (fscanf(f, "%15s %15s", pFile, tFile) >= 1) {
          if (pFile[0]) profile = pFile;
          if (tFile[0]) track = tFile;
        }
        fclose(f);
      } }
    // DESLIGADO POR PADRAO, e a razao esta medida:
    //
    //   arquivo A: sem o bloco toca em HDR10; COM o bloco engata Dolby Vision.
    //   varios outros: sem o bloco tocam normal; COM o bloco ficam SEM IMAGEM
    //                  (um chegou a mostrar o primeiro quadro e congelar, com o
    //                  audio correndo).
    //
    // Ganhar DV num arquivo e perder a imagem em varios e troca ruim. E nao ha
    // como escolher sozinho: tentei um prazo que recarregaria sem o bloco caso
    // o pipeline nao reportasse video, e ele NAO SERVE — o uMS reporta videoInfo
    // (3840x1606, hdrType DolbyVision) e loadCompleted normalmente mesmo quando
    // nenhum quadro chega ao plano. "Reportou" nao e "exibiu", e nao existe no
    // uMS um sinal de quadro avancando: currentTime anda com o audio.
    //
    // Entao vira OPT-IN, para experimentar arquivo a arquivo:
    //   echo "8 single" > /tmp/nuvio-dv.conf   (ou "7 dual")
    //   rm /tmp/nuvio-dv.conf                  volta ao seguro
    // O caminho definitivo e saber o perfil real do arquivo antes de afirmar
    // qualquer coisa: ler o cabecalho do MKV por HTTP Range e achar o
    // BlockAdditionMapping com dvcC/dvvC, que e onde o Matroska guarda isso.
    if (!profile || !*profile || !strcmp(profile, "off")) {
      /* sem declaracao: comportamento conhecido e seguro */
    } else {
      snprintf(dolby, sizeof dolby,
               "\"externalStreamingInfo\":{\"contents\":{\"DolbyHdrInfo\":{"
               "\"encryptionType\":\"clear\",\"profileId\":%s,\"trackType\":\"%s\"}}},",
               (profile && *profile) ? profile : "8",
               (track && *track) ? track : "single");
      printf("[video] DolbyHdrInfo declared: %s\n", dolby); fflush(stdout);
      dvInLoad = 1;
    }
  }
  { char hh[768];
    buildHttpHeader(hh, sizeof hh);
  snprintf(load, sizeof load,
      "{\"payload\":{\"option\":{\"useSeekableRanges\":true,"
      "\"appId\":\"" NV_APP_ID "\","
      "%s%s"
      "\"bufferControl\":{\"userBufferCtrl\":false},"
      "\"windowId\":\"%s\"}},"
      "\"uri\":\"%s\",\"type\":\"media\"}",
      dolby, hh,
      // No caminho do ACB o id e um marcador qualquer (so nao pode ser vazio,
      // ver acima); no da webOS 5 ele e o endereco REAL do plano exportado e um
      // valor errado aqui deixa o video sem para onde ir.
      expWin[0] ? expWin : "window_id_dummy",
      url);
    if (strlen(load) >= sizeof load - 1) {
      printf("[video] load payload didn't fit in %zu bytes (URL of %zu): refusing\n",
             sizeof load, strlen(url));
      fflush(stdout);
      failed = 1;
      return 0;
    } }
  printf("[video] URL: %s\n", url); fflush(stdout);
  msOfLoad = nowMs();
  callCtx("load", load, toLoad, (void *)(uintptr_t)mySession);
  return 1;
}

void video_stop(void) {
  char b[128];
  // Invalida tambem a sessao que ainda esta esperando o retorno de load. Esse
  // era o caso abrir -> sair -> abrir que travava: nao havia mediaId para
  // descarregar, mas o callback antigo continuava vivo e contaminava o novo.
  session++;
  bindPending = 0;
  recovering = 0; recoverNoAdvance = 0; resumeEm = posToLoad = 0.0;
  audioToLoad = subToLoad = -1;
  subUrlToLoad[0] = 0;
  pauseRequested = 0; seekEm = 0; mkvPending = 0;
  if (on && media[0]) {
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\"}", media);
    call("unload", b, soLog);
  }
  media[0] = 0; is_playing = ready = 0; failed = 0; audioNotSup = 0; errorCode = 0;
  media_clock_sample(0,mediaNow(),0);
}

void video_pause(int paused) {
  char b[128];
  if (!on || !media[0]) return;
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\"}", media);
  call(paused ? "pause" : "play", b, soLog);
  media_clock_running(mediaNow(),!paused&&!bufferingSince);
  is_playing = !paused;
  pauseRequested = paused;
  // "play" can bring the pipeline back to 1x; send the chosen speed again.
  if (!paused) velSent = 1.0;
}


// Playback speed through uMS. audioOutput:true keeps the sound on at speeds
// other than 1x (the pipeline pitch-corrects; without it webOS mutes).
void video_speed(double rate) {
  if (!(rate >= 0.25 && rate <= 4.0)) rate = 1.0;
  speed = rate;
  media_clock_rate(mediaNow(), rate);
}
// Sent only once the pipeline is loaded AND playing: nothing shows that
// setPlayRate on a paused source won't resume it, and the pause is the viewer's.
static void velPump(void) {
  char b[160];
  if (!on || !media[0] || !ready || !is_playing || speed == velSent) return;
  velSent = speed;
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"playRate\":%.2f,\"audioOutput\":%s}",
           media, speed, volTarget == 0 ? "false" : "true");
  call("setPlayRate", b, soLog);
}
double video_speed_current(void) { return speed; }

// THE VOLUME IS REMEMBERED and sent again on loadCompleted and on the first
// `playing`. trailer.c asks for 0 as soon as the media id exists, which is
// before the pipeline loaded, and uMS dropped that setVolume: the muted
// trailer came out at full volume (Roro, 05/12/2026: "the trailers aren't
// muted"). -1 = nobody asked, the pipeline keeps its own volume.
//
// MUTE GOES TWO WAYS. setVolume alone still left the poster trailer audible on
// Roro's C4 (webOS 24, 06/12/2026), so a muted source also gets setPlayRate
// with audioOutput:false — the uMS switch that silences the audio output
// itself (com.webos.media docs) — once the pipeline is loaded. Unmuting sends
// audioOutput:true back. velPump follows the same flag.
static void volumeSend(void) {
  char b[160];
  if (volTarget < 0 || !on || !media[0]) return;
  // With "ease", the shape uMediaClient::setVolume itself sends (webOS
  // umediaserver); the bare form was what the C4 seemed to ignore.
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"volume\":%d,\"ease\":{\"duration\":0,\"type\":\"Linear\"}}",
           media, volTarget);
  call("setVolume", b, soLog);
  if (ready) {
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"playRate\":%.2f,\"audioOutput\":%s}",
             media, speed, volTarget > 0 ? "true" : "false");
    call("setPlayRate", b, soLog);
  }
  printf("[video] volume %d sent (%s)\n", volTarget, ready ? "volume + audio output" : "volume only, no load");
  fflush(stdout);
}
void video_volume(int pct) {
  if (pct < 0) pct = 0; else if (pct > 100) pct = 100;
  volTarget = pct;
  volumeSend();
}

// NOT USED BY THE TRAILER SINCE 1.5.96 (Roro: not the whole TV); kept so a
// TV muted by 1.5.95 is unmuted on launch (tvMuteRestore).
// THE TRAILER'S SEAMLESS MUTE = THE TV'S OWN MUTE (luna://com.webos.audio
// setMuted, LG's documented app API for muting). LG runs one media per app,
// so the sound cannot come from a second stream, and on Roro's C4 the
// stream's setVolume/audioOutput did not silence a trailer. The trailer that
// has sound keeps playing its "-play" playlist; muting it mutes the TV and
// unmuting brings the sound back, with no reload. The TV is unmuted whenever
// the trailer closes, a new source starts (the player), the app goes to the
// background or exits; a crash leaves NV_TV_MUTE_BRAND, and the next launch
// unmutes.
#define NV_TV_MUTE_BRAND "/tmp/nuvio-tv-mudo"
static int toMuteTv(LSHandle *h, LSMessage *m, void *u) {
  const char *p = lsPayload(m);
  (void)h;
  printf("[video] tv mute %d: %s\n", (int)(uintptr_t)u, p ? p : "(null)"); fflush(stdout);
  if (p && strstr(p, "\"returnValue\":false")) {
    tvMuteFailed = 1;
    if ((uintptr_t)u) { tvMuteSent = 0; remove(NV_TV_MUTE_BRAND); }
  }
  return 1;
}
static void tvMuteSend(int m) {
  char b[48];
  snprintf(b, sizeof b, "{\"muted\":%s}", m ? "true" : "false");
  callEm("com.webos.audio", "setMuted", b, toMuteTv);
  // callEm has no ctx: tell the reply which way it went through the log
  // line instead; a refusal is a refusal either way.
  tvMuteSent = m;
  if (m) { FILE *f = fopen(NV_TV_MUTE_BRAND, "w"); if (f) fclose(f); }
  else remove(NV_TV_MUTE_BRAND);
  printf("[video] tv mute -> %d\n", m); fflush(stdout);
}
static void tvMutePump(void) {
  if (!on || tvMuteFailed) return;
  if (tvMuteWants != tvMuteSent) tvMuteSend(tvMuteWants);
}
static void tvMuteRestore(void) {
  FILE *f = fopen(NV_TV_MUTE_BRAND, "r");
  if (!f) return;
  fclose(f);
  printf("[video] the previous session left the TV muted: unmuting\n");
  tvMuteSend(0);
}
void video_mute_tv(int m) {
  if (tvMuteFailed) return;
  tvMuteWants = m != 0;
  // Unmuting never waits for the next frame: nothing may leave the TV silent.
  if (!m && tvMuteSent && on) tvMuteSend(0);
}
int video_mute_tv_failed(void) { return tvMuteFailed; }

// THE LAST SOURCE FOR THE TRAILER BUTTON (Roro, 09/12: "automatic should look
// through multiple sources"). Apple and IMDb don't have every title; TMDB lists
// a YouTube trailer for nearly all of them, and the app can't play YouTube
// itself (no player for it on the LG). The TV's own YouTube app can: launched
// with contentTarget "v=<id>" it opens straight on that video, and Back
// returns here. com.webos.applicationManager/launch is a public method.
static char ytError[96], ytKey[40];
static void ytWatch(void);
// THE PUBLIC BUS (Roro's photo, 09/12: "app refused: Not permitted to send to
// com.webos.applicationManager"). The app's own LS2 handle may not call the
// app manager on this TV, but /usr/bin/luna-send-pub can reach the public
// bus from the jail: it is how the screensaver hold-off (screensaver.c) and the
// Homebrew Channel install (update.c) already talk, and Roro's log shows
// the tvpower answer coming back that way. applicationManager/launch is a
// public method there. The key was checked to be [A-Za-z0-9_-] only.
static void *launchYtPub(void *arg) {
  char cmd[400], line[300] = "", all[600] = "";
  FILE *f;
  (void)arg;
  snprintf(cmd, sizeof cmd,
           "/usr/bin/luna-send-pub -n 1 luna://com.webos.applicationManager/launch "
           "'{\"id\":\"youtube.leanback.v4\",\"params\":{\"contentTarget\":\"v=%s\"}}' 2>&1", ytKey);
  f = popen(cmd, "r");
  if (!f) { snprintf(ytError, sizeof ytError, "public bus unavailable"); return NULL; }
  while (fgets(line, sizeof line, f))
    if (strlen(all) + strlen(line) < sizeof all) strcat(all, line);
  pclose(f);
  printf("[video] youtube (public bus): %.300s\n", all); fflush(stdout);
  if (strstr(all, "\"returnValue\":true") || strstr(all, "\"returnValue\": true")) ytWatch();
  else {
    char t[80] = "";
    js_text(all, NULL, "errorText", t, sizeof t);
    snprintf(ytError, sizeof ytError, "%s", t[0] ? t : all[0] ? "launch refused" : "no answer");
  }
  return NULL;
}
// BACK TO BEST NUVIO AFTER YOUTUBE (Roro, 09/12: "clicking back did not go
// back to nuvio"). webOS has no "return to the caller" (LG on its developer
// forum, 01/2025: "Currently, no API is provided to return to the app"), and
// YouTube's Back leaves to the LG Home. So the app watches which app is in
// front (applicationManager/getForegroundAppInfo, subscribed, on the public
// bus) while YouTube plays, and the moment YouTube stops being the front app
// and something that isn't an app (the Home/launcher, or nothing) takes its
// place, it brings itself back. Another app opened from YouTube is left
// alone. Gives up after 3 hours or once Best Nuvio is in front again.
static volatile int ytWatchdogLive;
static int ehStartLg(const char *id) {
  return !id[0] || strstr(id, "com.webos.app.home") != NULL || strstr(id, "launcher") != NULL;
}
static void *watchYt(void *arg) {
  int fd[2];
  pid_t pid;
  FILE *f;
  char line[1024];
  int sawYt = 0;
  time_t until = time(NULL) + 3 * 3600;
  (void)arg;
  if (pipe(fd) != 0) { ytWatchdogLive = 0; return NULL; }
  pid = fork();
  if (pid == 0) {
    dup2(fd[1], 1); dup2(fd[1], 2); close(fd[0]); close(fd[1]);
    execl("/usr/bin/luna-send-pub", "luna-send-pub", "-i",
          "luna://com.webos.applicationManager/getForegroundAppInfo",
          "{\"subscribe\":true}", (char *)NULL);
    _exit(127);
  }
  close(fd[1]);
  if (pid < 0) { close(fd[0]); ytWatchdogLive = 0; return NULL; }
  f = fdopen(fd[0], "r");
  if (!f) { close(fd[0]); kill(pid, SIGTERM); waitpid(pid, NULL, 0); ytWatchdogLive = 0; return NULL; }
  printf("[video] youtube: watching the foreground app\n"); fflush(stdout);
  while (time(NULL) < until && fgets(line, sizeof line, f)) {
    char id[128] = "";
    if (!strstr(line, "appId")) continue;
    js_text(line, NULL, "appId", id, sizeof id);
    printf("[video] youtube: foreground = %s\n", id[0] ? id : "(none)"); fflush(stdout);
    if (!strcmp(id, NV_APP_ID)) { if (sawYt) break; else continue; }
    if (!strcmp(id, "youtube.leanback.v4")) { sawYt = 1; continue; }
    if (!sawYt) continue;
    if (ehStartLg(id)) {
      printf("[video] youtube left for %s: back to Best Nuvio\n", id[0] ? id : "(none)");
      fflush(stdout);
      system("/usr/bin/luna-send-pub -n 1 luna://com.webos.applicationManager/launch "
             "'{\"id\":\"" NV_APP_ID "\"}' >/dev/null 2>&1");
    }
    break;   // any other app: the person went somewhere on purpose
  }
  fclose(f);
  kill(pid, SIGTERM);
  waitpid(pid, NULL, 0);
  ytWatchdogLive = 0;
  return NULL;
}
static void ytWatch(void) {
  pthread_t t;
  if (ytWatchdogLive) return;
  ytWatchdogLive = 1;
  if (pthread_create(&t, NULL, watchYt, NULL) == 0) pthread_detach(t);
  else ytWatchdogLive = 0;
}
static int toLaunchYt(LSHandle *h, LSMessage *m, void *u) {
  const char *p = lsPayload(m);
  (void)h; (void)u;
  printf("[video] youtube: %.200s\n", p ? p : "(null)"); fflush(stdout);
  if (p && strstr(p, "\"returnValue\":true")) ytWatch();
  if (p && strstr(p, "\"returnValue\":false")) {
    if (strstr(p, "Not permitted")) {
      // Refused on our handle: the same launch through the public bus.
      pthread_t t;
      if (pthread_create(&t, NULL, launchYtPub, NULL) == 0) { pthread_detach(t); return 1; }
    }
    { char t[80] = "";
      js_text(p, NULL, "errorText", t, sizeof t);
      snprintf(ytError, sizeof ytError, "%s", t[0] ? t : "launch refused"); }
  }
  return 1;
}
const char *video_youtube_error(void) { return ytError; }
int video_open_youtube(const char *yt) {
  char load[256];
  int i;
  if (!on || !yt || !yt[0] || strlen(yt) > 32) return 0;
  for (i = 0; yt[i]; i++)
    if (!isalnum((unsigned char)yt[i]) && yt[i] != '-' && yt[i] != '_') return 0;
  snprintf(load, sizeof load,
           "{\"id\":\"youtube.leanback.v4\",\"params\":{\"contentTarget\":\"v=%s\"}}", yt);
  ytError[0] = 0;
  snprintf(ytKey, sizeof ytKey, "%s", yt);
  printf("[video] youtube: opening %s in the YouTube app\n", yt); fflush(stdout);
  callEm("com.webos.applicationManager", "launch", load, toLaunchYt);
  return 1;
}

// AVANCO COM REPOUSO.
//
// Medido na TV: segurar a seta produzia QUATRO seeks em 0,8 s (16 s, 26 s, 36 s,
// 46 s) — quatro pedidos de faixa seguidos a mesma fonte, e ~71 s depois o
// pipeline morria. Nao esta provado que um causa o outro, mas mandar quatro
// posicoes quando o dono quis UMA e desperdicio de qualquer forma: as tres
// primeiras sao descartadas assim que a quarta chega.
//
// A posicao MOSTRADA muda na hora (senao a barra nao responde ao toque); o que
// espera o repouso e o comando ao pipeline.
#define SEEK_REST_MS 350

void video_fetch(double seconds) {
  if (!on || !media[0]) return;
  if (seconds < 0) seconds = 0;
  posSec = seconds;
  media_clock_sample(seconds,mediaNow(),0);
  seekTarget = seconds;
  seekEm = SDL_GetTicks() + SEEK_REST_MS;
}

// Manda de fato. Chamado pelo video_pump quando o repouso vence.
static void seekNow(double seconds) {
  char b[192];
  if (!on || !media[0]) return;
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"position\":%d}",
           media, (int)(seconds * 1000.0));
  call("seek", b, soLog);
  { char m[48]; snprintf(m, sizeof m, "seek para %ds", (int)seconds); milestone(m); }
}

// O retangulo do plano de hardware. E por AQUI que os modos de zoom acontecem:
// o video nao e um elemento com `transform: scale()` como no app web — e um
// plano atras da superficie GL, e ampliar significa mandar um retangulo MAIOR
// que a tela, com x/y negativos, e deixar o excedente sair pela borda. E o
// mesmo resultado do transform do web: a barra preta embutida no quadro sai da
// area visivel em vez de ser (impossivelmente) recortada por object-fit.
//
// O retangulo NAO pode passar da tela. MEDIDO: mandar ao ACB um retangulo com
// origem negativa ou maior que o painel (que era como eu tentava ampliar) NAO
// recorta nada — o plano simplesmente APAGA, e a tela fica preta em todo modo
// com escala, com imagem so no ORIGINAL, o unico onde a escala e 1. O
// acbWindow recebe UM retangulo, o de DESTINO, e nao existe recorte de fonte
// ali; um plano de hardware nao descarta o excedente como o compositor do
// navegador faz com transform: scale(). Quem amplia e o video_window_source
// abaixo, recortando a FONTE.
void video_window(int x, int y, int w, int h) {
  long task = 0;
  int full = (x == 0 && y == 0 && w == 1920 && h == 1080);
  if (w < 1 || h < 1) return;
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > 1920) w = 1920 - x;
  if (y + h > 1080) h = 1080 - y;
  if (w < 1 || h < 1) return;
  if (x == janX && y == janY && w == janW && h == janH) return;  // sem repetir o mesmo rect a cada quadro
  janX = x; janY = y; janW = w; janH = h;
  // A janela simples muda o plano sem passar pelo par fonte/destino — o cache
  // deixaria de refletir o aplicado e engoliria a proxima chamada identica
  // (era o "Azul restaura a UI mas o video fica no tamanho do PiP": o par de
  // tela cheia era igual ao ultimo mandado, e o dedup o descartava).
  fonX = -1; dstX = -1;
  if (!on || !media[0]) return;   // sem midia presa, aplicar seria no vazio
  if (!acb && !expWin[0]) return;
  printf("[video] window %d,%d %dx%d full=%d\n", x, y, w, h, full);
  fflush(stdout);
  if (expWin[0]) {
    // THE CRASH OF THE POSTER TRAILERS (Roro's 1.6.4 log, 09/12/2026). The
    // SDK header says src NULL = the whole frame, but this TV's SDL passes the
    // NULL straight to the compositor: "error marshalling arguments for
    // set_exported_window (signature oo): null value passed for arg 0" /
    // "Error marshalling request: Invalid argument". libwayland then marks the
    // display connection dead, the next frame fails and the app quits to the
    // LG home with no signal, so no crash report. It only bit when the uMS
    // answered the load before this call (a fast load, CH+, a quick reopen):
    // otherwise `midia` was still empty and the call returned above. The
    // whole frame is now said explicitly; video_window_source crops later.
    SDL_Rect src, dst;
    src.x = 0; src.y = 0; src.w = vidW > 0 ? vidW : 1920; src.h = vidH > 0 ? vidH : 1080;
    dst.x = x; dst.y = y; dst.w = w; dst.h = h;
    printf("[video] exported window (source %dx%d) -> %d\n", src.w, src.h, sdlExpWindow(expWin, &src, &dst));
    fflush(stdout);
    return;
  }
  acbWindowT(acb, x, y, w, h, full, &task);
}

// A resposta do uMS ao setDisplayWindow, LOGADA — e AGIDA.
//
// A assinatura source/destination ainda nao foi confirmada nesta TV (o
// ls-monitor ficou para depois, a TV estava ocupada). Se ela estiver errada, o
// pedido e recusado e o plano fica com o retangulo de antes — ou seja, o
// sintoma seria de novo "tela preta no zoom", que e exatamente o erro que esta
// rodada corrigiu. Entao a recusa nao pode passar calada: ao primeiro
// returnValue:false o modulo DESISTE do caminho do uMS e volta ao acbWindow em
// tela cheia. Perde-se o zoom, que e um recurso; nao se perde a imagem, que e o
// filme. Errar para o lado de continuar mostrando video e a unica escolha
// defensavel enquanto isto nao foi medido.
static int noUms;   // 1 depois que o uMS recusou o setDisplayWindow

static int toWindow(LSHandle *h, LSMessage *m, void *u) {
  const char *p = lsPayload(m);
  (void)h; (void)u;
  printf("[video] setDisplayWindow -> %s\n", p ? p : "(null)");
  fflush(stdout);
  if (p && strstr(p, "\"returnValue\":false")) {
    long task = 0;
    noUms = 1;
    printf("[video] uMS refused the source crop; back to fullscreen via ACB\n");
    fflush(stdout);
    janX = janY = 0; janW = 1920; janH = 1080;
    if (acb) acbWindowT(acb, 0, 0, 1920, 1080, 1, &task);
  }
  return 1;
}

// ZOOM DE VERDADE: recorta a FONTE e mantem o destino dentro da tela.
//
// O uMS aceita os dois retangulos na mesma chamada — `source` em coordenadas do
// QUADRO DECODIFICADO e `destination` em coordenadas de tela. Ampliar entao nao
// e inflar o destino (que apaga o plano), e sim pedir um pedaco MENOR da fonte
// para o mesmo destino: e assim que a barra preta embutida no quadro sai da
// area visivel. E a mesma imagem que o web produz com transform: scale(), so
// que calculada do lado certo do escalonador.
//
// Mantem o acbWindow para o caso de tela cheia sem recorte, que ja funcionava.
void video_crop_reapply(void) {
  long task = 0;
  if (fonX < 0 || !on || !media[0] || !acb || !acbWindowCustom) return;
  printf("[video] repeated crop: source %d,%d %dx%d -> dest %d,%d %dx%d -> %d\n",
         fonX, fonY, fonW, fonH, dstX, dstY, dstW, dstH,
         acbWindowCustomT(acb, fonX, fonY, fonW, fonH, dstX, dstY, dstW, dstH,
                         (dstX == 0 && dstY == 0 && dstW == 1920 && dstH == 1080), &task));
  fflush(stdout);
}

void video_window_source(int sx, int sy, int sw, int sh,
                        int dx, int dy, int dw, int dh) {
  char b[420];
  int full;
  if (sw < 2 || sh < 2 || dw < 1 || dh < 1) return;
  // O uMS ja recusou uma vez nesta sessao: nao insistir. Cada tentativa nova
  // seria outra chance de deixar o plano num estado sem imagem.
  if (noUms) { video_window(dx, dy, dw, dh); return; }
  // Destino preso a tela: o mesmo limite que vale para o acbWindow.
  if (dx < 0) { dw += dx; dx = 0; }
  if (dy < 0) { dh += dy; dy = 0; }
  if (dx + dw > 1920) dw = 1920 - dx;
  if (dy + dh > 1080) dh = 1080 - dy;
  if (dw < 1 || dh < 1) return;
  full = (dx == 0 && dy == 0 && dw == 1920 && dh == 1080);
  if (sx == fonX && sy == fonY && sw == fonW && sh == fonH &&
      dx == dstX && dy == dstY && dw == dstW && dh == dstH) return;
  fonX = sx; fonY = sy; fonW = sw; fonH = sh;
  dstX = dx; dstY = dy; dstW = dw; dstH = dh;
  janX = dx; janY = dy; janW = dw; janH = dh;   // o reaplicar do bind usa estes
  if (!on || !media[0]) return;
  // Formato do com.webos.service.tv.display: `sourceInput` e o recorte no
  // quadro decodificado, `displayOutput` o retangulo na tela, `sink` MAIN
  // porque o video vai para o plano principal (o secundario e o PIP).
  snprintf(b, sizeof b,
           "{\"sink\":\"MAIN\",\"fullScreen\":%s,"
           "\"sourceInput\":{\"x\":%d,\"y\":%d,\"width\":%d,\"height\":%d},"
           "\"displayOutput\":{\"x\":%d,\"y\":%d,\"width\":%d,\"height\":%d}}",
           full ? "true" : "false", sx, sy, sw, sh, dx, dy, dw, dh);
  printf("[video] source %d,%d %dx%d -> dest %d,%d %dx%d\n",
         sx, sy, sw, sh, dx, dy, dw, dh);
  fflush(stdout);
  // webOS 5+: o recorte vive na janela exportada. `org` e o quadro inteiro,
  // `src` o pedaco pedido e `dst` o retangulo na tela — os mesmos tres papeis
  // do sourceInput/displayOutput do tv.display, so que ditos a SDL.
  if (expWin[0]) {
    SDL_Rect org, src, dst;
    org.x = 0;  org.y = 0;  org.w = vidW > 0 ? vidW : 1920; org.h = vidH > 0 ? vidH : 1080;
    src.x = sx; src.y = sy; src.w = sw; src.h = sh;
    dst.x = dx; dst.y = dy; dst.w = dw; dst.h = dh;
    if (sdlExpCrop && sdlExpCrop(expWin, &org, &src, &dst)) return;
    // Recusou (ou nem existe): cair para tela cheia sem recorte pela mesma
    // regra do ACB — perde-se o zoom, nao a imagem.
    printf("[video] exported window refused the crop; no zoom\n"); fflush(stdout);
    noUms = 1;
    video_window(dx, dy, dw, dh);
    return;
  }
  // O caminho e o ACB, nao o luna direto: o hub recusa o app no tv.display.
  if (acbWindowCustom && acb) {
    long task = 0;
    int r = acbWindowCustomT(acb, sx, sy, sw, sh, dx, dy, dw, dh, full, &task);
    printf("[video] acb custom window -> %d\n", r); fflush(stdout);
    if (r) return;
    printf("[video] acb refused the crop; back to fullscreen\n"); fflush(stdout);
  }
  noUms = 1;
  video_window(dx, dy, dw, dh);
  (void)b; (void)toWindow;
}

double video_pos(void)      { return media_clock_read(mediaNow()); }
double video_duration(void)  { return durSec; }
double video_buffer_end(void) { return bufferSec; }
int    video_playing(void)  { return is_playing; }
int    video_ready(void)   { return ready; }
// Ha midia carregada. O furo na superficie usa ISTO e nao o loadCompleted:
// abrir o buraco cedo nao custa nada (atras dele so existe o plano de video) e
// esperar o evento deixaria a tela desenhada por cima do video se o evento
// mudar de nome ou nao vier.
int    video_active(void)    { return media[0] != 0; }
// Erro real do pipeline na fonte atual ("Playing error" e afins). Zera no
// proximo video_play. O watchdog de canal usa isto para trocar de fonte —
// sem a flag, um pipeline que carrega e morre em seguida nunca dispara a
// proxima da lista.
int    video_failed(void)   { return failed; }
int    video_audio_not_supported(void) { return audioNotSup; }
int    video_finished(void) { return finished; }
unsigned video_buffering_ms(void) {
  Uint32 d = bufferingSince;
  if (!d) return 0;
  // 1 e nao 0 quando o carimbo acabou de sair: 0 e a resposta reservada para
  // "nao esta bufferizando", e devolve-lo no primeiro milissegundo diria o
  // contrario do que aconteceu.
  { Uint32 v = SDL_GetTicks() - d; return v ? (unsigned)v : 1u; }
}

int  video_n_audio(void)   { return nAudio; }
int  video_n_subtitle(void) { return nSub; }
const VideoTrack *video_audio(int i)   { return (i >= 0 && i < nAudio) ? &trackAudio[i] : NULL; }
const VideoTrack *video_subtitle(int i) { return (i >= 0 && i < nSub) ? &trackSub[i] : NULL; }
int video_subtitle_ordinal_mkv(int i) { return (i >= 0 && i < nSub) ? trackSub[i].ordinalMkv : -1; }

// Ver video.h. Derivado dos dois sinais que ja existem, sem estado novo: a
// sonda "voltou" quando nao esta pendente nem rodando. Antes do sourceInfo os
// dois sao 0 e isto diria "voltou" — mas ai nSub tambem e 0 e nao ha faixa
// para escolher, entao ninguem pergunta.
int video_mkv_probed(void) {
  if (!urlCurrent[0] || sourceMp4) return 2;
  return (mkvPending || threadMkvLive) ? 0 : 1;
}

// Dispara a sonda AGORA, fora do gatilho de buffer de video_pump. Chamado
// pela folha de legendas (#92, webOS 25): a pessoa escolheu uma faixa e o
// ordinal so existe depois da sonda — esperar 20 s de buffer que numa fonte
// lenta nunca chegam deixava a faixa ASS com a TV em silencio, sem uma linha
// de log que dissesse por que. Os 320 KB competem com o buffer (medido), mas
// a colheita do mkvass que vem a seguir pede mais que isso.
void video_probe_mkv_now(void) {
  if (!mkvPending || threadMkvLive || !urlCurrent[0]) return;
  mkvPending = 0;
  threadMkvLive = 1;
  printf("[mkv] header probe fired (buffer %.0f s ahead)\n", bufferSec - posSec);
  fflush(stdout);
  if (pthread_create(&threadMkv, NULL, readMkv, NULL) != 0) threadMkvLive = 0;
  else pthread_detach(threadMkv);
}
int  video_audio_current(void)   { return audioCurrent; }
int  video_subtitle_current(void) { return subCurrent; }
int  video_has_atmos(void)        { return vidAtmos; }
// O SELO agora sai do PIPELINE, nao da afirmacao da fonte.
//
// `vidDV` e o que o addon AFIRMOU sobre a URL, e continua sendo o que o bind
// descreve ao tv.display (buildVideoData le vidDV, nao esta funcao) — la a
// afirmacao e a unica informacao disponivel antes de haver imagem, e sem ela
// nao ha como pedir Dolby Vision. Mas para o SELO ela e a fonte errada: esta
// MEDIDO nesta TV que um MKV anunciado como DV volta com hdrType "HDR10" no
// videoInfo. Ligar o selo na afirmacao fazia a tela anunciar Dolby Vision em
// cima de um fluxo HDR10 — e selo que mente e pior que selo ausente, porque e
// nele que o dono confia para saber se pegou a versao boa.
//
// Antes do videoInfo chegar, vidHdr e "none" e a resposta e 0: nenhum selo por
// alguns segundos e honesto; um selo que aparece e depois se desmente, nao.
int  video_has_dolby_vision(void) {
  return !strcasecmp(vidHdr, "DolbyVision") || !strcasecmp(vidHdr, "dolby_vision");
}
// hdrType cru do pipeline, para a tela poder dizer "HDR10" quando for HDR10 em
// vez de calar. "none" quando o fluxo e SDR ou ainda nao se sabe.
const char *video_hdr(void)       { return vidHdr; }
int  video_width(void)          { return vidW; }
int  video_height(void)           { return vidH; }
double video_fps_current(void)     { return vidRateReceived ? vidRate : 0; }

// Ver o bloco "TELA PRETA COM AUDIO TOCANDO" em video.h. Reaproveita a
// maquinaria de `recuperando`, que ja sabe recarregar a fonte e voltar para a
// posicao — reimplementar o recarregar aqui seria um segundo caminho para a
// mesma coisa, e o load precisa acontecer no fio principal.
// O tv.display do webOS tem o par sourceInput/displayOutput: pedir um pedaco
// MENOR do quadro para o mesmo destino e recorte de verdade.
int  video_crop_source(void) { return 1; }

int  video_can_force_sdr(void) { return urlCurrent[0] != 0; }
void video_force_sdr(void) {
  if (!urlCurrent[0]) return;
  noDVForced = 1;
  if (recovering) return;            // um recarregar ja esta a caminho
  recovering = 1;
  resumeEm = posSec;
  printf("[video] manual request: reload without HDR at %.1fs "
         "(pipeline hdr=%s, source claimed DV=%d)\n",
         posSec, vidHdr, dvRequest);
  fflush(stdout);
}

void video_set_dv(int dv) { dvRequest = dv ? 1 : 0; }

void video_choose_audio(int i) {
  char b[192];
  const VideoTrack *f = video_audio(i);
  if (!on || !media[0] || !f) return;
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"type\":\"audio\",\"index\":%d}",
           media, f->number);
  call("selectTrack", b, soLog);
  audioCurrent = i;
}

void video_choose_subtitle(int i) {
  char b[192];
  if (!on || !media[0]) return;
  if (i < 0) {
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"enable\":false}", media);
    call("setSubtitleEnable", b, soLog);
    subCurrent = -1;
    return;
  }
  { const VideoTrack *f = video_subtitle(i);
    if (!f) return;
    // Image track the TV does not know (PGS): the app draws it, so the TV's
    // own subtitles go off and nothing is sent to selectTrack.
    if (f->number < 0) {
      snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"enable\":false}", media);
      call("setSubtitleEnable", b, soLog);
      subCurrent = i;
      subUrlCurrent[0] = 0;
      return;
    }
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"enable\":true}", media);
    call("setSubtitleEnable", b, soLog);
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"type\":\"text\",\"index\":%d}",
             media, f->number);
    call("selectTrack", b, soLog);
    subCurrent = i;
    subUrlCurrent[0] = 0;   // voltou para uma faixa do arquivo
    applyStyle(); }
}

// O estilo escolhido, guardado porque o PIPELINE NASCE A CADA LOAD e nao herda
// nada do video anterior. Reaplicado em loadCompleted e sempre que a legenda e
// (re)selecionada.
static VideoSubtitleStyle style = { 100, 0, 0, 5, 2, 0, 0, 0 };
static int hasStyle;

static void applyStyle(void) {
  char b[256];
  if (!on || !media[0] || !hasStyle) return;
  /* Embutida ainda pertence ao uMS: reduz o percentual aos cinco degraus. */
  /* The TV's level 1 draws well above the app's 100 % (Roro found embedded
   * subtitles too large and the size row unable to shrink them): 100 % and
   * below is now the smallest level, each 25 % above it one level more. */
  { int p=style.size2, t=p<=100?0:p<=125?1:p<=150?2:p<=175?3:4;
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"fontSize\":%d}", media, t);
    call("setSubtitleFontSize", b, soLog); }
  { int c = style.color;
    if (c < 0 || c >= VIDEO_SUB_NCORES) c = 0;
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"charColor\":\"%s\"}",
             media, VIDEO_SUB_COLORS[c]);
    call("setSubtitleCharacterColor", b, soLog); }
  // Opacidade DA LETRA, separada da do fundo. O handler existe no firmware da
  // C9 (`setSubtitleCharacterOpacity`) e recebe 0..255. Tres niveis evitam uma
  // folha interminavel no controle remoto e mantem o texto legivel sobre video.
  { int op = style.opacity == 3 ? 64 : style.opacity == 2 ? 128
           : style.opacity == 1 ? 191 : 255;
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"charOpacity\":%d}", media, op);
    call("setSubtitleCharacterOpacity", b, soLog); }
  // O fundo e a dupla cor+opacidade: sem declarar a cor, mudar so a opacidade
  // nao tem o que revelar.
  { int f = style.bg; if (f < 0) f = 0; if (f > 4) f = 4;
    int op = f == 4 ? 255 : f * 64;
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"bgColor\":\"black\"}", media);
    call("setSubtitleBackgroundColor", b, soLog);
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"bgOpacity\":%d}", media, op);
    call("setSubtitleBackgroundOpacity", b, soLog); }
  // O uMS tem oito niveis; a escala -20..50 do Enhanced e aproximada aqui.
  { int p = (style.pos2 + 25) / 10;
    if (p < 0) p = 0; if (p > 7) p = 7;
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"position\":%d}", media, p - 3);
    call("setSubtitlePosition", b, soLog); }
  // VERIFICADO NA TELA: "uniform" desenha contorno em volta das letras.
  // "none" e o sem-borda. O retorno do uMS nao serve de prova aqui — ele
  // respondeu returnValue:true ate para valores inventados.
  { const char *ed = style.border == 2 ? "dropShadow"
                   : (style.border == 1 ? "uniform" : "none");
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"charEdgeType\":\"%s\"}",
             media, ed);
    call("setSubtitleCharacterEdge", b, soLog); }
  // Enviar tambem zero: sem isto, voltar o atraso para 0 deixava no uMS o
  // ultimo valor nao nulo ate a proxima reproducao.
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"sync\":%d}", media, style.delayMs);
  call("setSubtitleSync", b, soLog);
}

void video_subtitle_style(const VideoSubtitleStyle *e) {
  if (!e) return;
  style = *e;
  hasStyle = 1;
  applyStyle();
}

void video_set_mp4(int ehMp4) { sourceMp4 = ehMp4; }

void video_subtitle_external(const char *url) {
  char b[1400], recognizable[1024];
  if (!on || !media[0] || !url || !*url) return;
  // O uMS baixa e sincroniza sozinho — o app so aponta. E o que permite usar
  // legenda do OpenSubtitles em arquivo que nao traz nenhuma embutida. Nesta
  // LG, URI /file/123 produziu errorCode 210 "Unknown Subtitle"; o MESMO
  // arquivo servido como /file/123.srt e reconhecido pelo formato.
  video_normalize_url_subtitle(url, recognizable, sizeof recognizable);
  snprintf(b, sizeof b,
           "{\"mediaId\":\"%s\",\"uri\":\"%s\",\"preferredEncodings\":[\"UTF-8\"]}",
           media, recognizable);
  call("setSubtitleSource", b, soLog);
  snprintf(subUrlCurrent, sizeof subUrlCurrent, "%s", recognizable);
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"enable\":true}", media);
  call("setSubtitleEnable", b, soLog);
  applyStyle();
  printf("[video] external subtitle: %.80s\n", recognizable);
  fflush(stdout);
}

void video_end(void) {
  if (!on) return;
  video_stop();
  if (tvMuteSent) video_mute_tv(0);
  if (acb) { acbDestroyT(acb); acb = 0; }
  if (expWin[0] && sdlExpDestroy) { sdlExpDestroy(expWin); expWin[0] = 0; }
  if (loop) loopStop(loop);
  if (bus && lsUnregister) {
    errorClear();
    lsUnregister(bus, ERROR);
    errorClear();
    bus = NULL;
  }
  on = 0;
}
// O uMS desenha a legenda embutida sozinho: nada para o app pintar.
int video_subtitle_native(char *d, int t) { (void)t; if (d) d[0] = 0; return 0; }

#endif

#endif  /* webOS ou Mac; Android tem video_android.c */
