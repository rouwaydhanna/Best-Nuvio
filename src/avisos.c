#include "avisos.h"
#include "dados.h"
#include "rede.h"
#include "js.h"
#include "gfx.h"
#include "botoes.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "idioma.h"
#include "ajustes.h"
#include "recomenda.h"
#include "atualizacao.h"
#include "salvosintro.h"
#include "registro.h"
#include <math.h>
#include "agenda.h"
#include "chegada.h"
#include "sessao.h"
#include "trakt.h"
#include "marco.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <strings.h>
#include <time.h>

#ifndef NV_VERSAO
#define NV_VERSAO "dev"
#endif
#ifndef NV_REC_URL
#define NV_REC_URL ""
#endif

// The owner's channel: a file in the repository itself. No new server and no
// secret: anyone can read it, and that is the intent of a notice.
// -DAV_CANAL_HOST=<host>:<port> at compile time points to another channel
// (http://<host>/avisos.json): this is how a notice is previewed before
// publishing it to everyone — preview on the Mac or on the owner's TV. Host and
// not URL because the whole URL does not cross the docker of tools/arm.sh (the
// quotes do not arrive) and a "//" in a -D becomes a comment for the
// preprocessor.
#define NV_STR2(x) #x
#define NV_STR(x) NV_STR2(x)
#ifdef AV_CANAL_HOST
#define AV_CANAL_URL "http://" NV_STR(AV_CANAL_HOST) "/avisos.json"
#else
#define AV_CANAL_URL "https://raw.githubusercontent.com/rouwaydhanna/Best-Nuvio/main/avisos.json"
#endif
#define AV_CANAL_INTERVALO_MS (30u * 60u * 1000u)
#define AV_MAX        40
#define AV_VISTOS_ARQ "avisos-vistos.txt"
#define AV_MARCA_ARQ  "sessao-viva.txt"
#define AV_LOG_ANTERIOR "/tmp/nuvio-anterior.log"
#define AV_REGISTRO_MAX (200 * 1024)
// 20 s, not 6 (owner, 20/09/2026: "it should stay longer"). Someone looking at a
// card on the other side of the screen takes a while to notice the corner.
#define AV_TOAST_MS   20000.0f

enum { AV_REC, AV_AGENDA, AV_UPDATE, AV_CANAL, AV_CRASH, AV_STREAM };
typedef struct {
  char id[72];
  int  tipo;
  char titulo[160];
  char texto[420];
  char alvo[24];        // imdb (agenda) ou versao (update)
  int  visto;
} Aviso;

static Aviso itens[AV_MAX];
static int   n;
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;

// Ids already seen, one per line in avisos-vistos.txt. An id that has been seen
// does not trigger a toast again — this is what keeps the owner's notice from
// appearing at every startup during the two weeks it is live.
static char vistos[120][72];
static int  nVistos, vistosLidos;

// Painel e toast.
static int   aberto, foco;
static float entrada, rol;
static float toastAte;          // SDL_GetTicks at which the toast disappears; 0 = no toast
static int   toastN;
static float toastA;
static int   vistosSujos;

// Acoes entregues a app.c.
static char pediuAbrir[24];
static int  pediuCodigo;

// Crash from the previous session and sending the log.
static int   crashDetectado;
int avisos_crash_detectado(void) { return crashDetectado; }
static char  crashQuando[40];
#ifdef __EMSCRIPTEN__
// THE PREVIOUS SESSION'S LOG ON TIZEN. There is no file: tools/tizen-shell.html
// stores the Module.print lines in localStorage (nv-log) and, on the next
// startup, rotates it to nv-log-anterior. It is read HERE, on the main thread
// (the only one with localStorage), in avisos_iniciar; enviarRegistro runs in a
// pthread and can only use what is already in memory. Up to 1.3.3 the Samsung
// crash arrived with 0 bytes of text — the 5 from #72 said nothing.
static char *logAnterior;
#include <emscripten.h>
static void lerLogAnterior(void) {
  char *js = (char *)EM_ASM_PTR({
    try {
      var t = localStorage.getItem('nv-log-anterior') || '';
      if (t.length > $0) t = t.slice(t.length - $0);
      // TextEncoder and not stringToUTF8: the runtime helpers are not
      // exported in this build (only PThread), and with ASSERTIONS calling one
      // of them aborts.
      var b = new TextEncoder().encode(t);
      var p = _malloc(b.length + 1);
      if (!p) return 0;
      HEAPU8.set(b, p);
      HEAPU8[p + b.length] = 0;
      return p;
    } catch (e) { return 0; }
  }, AV_REGISTRO_MAX);
  logAnterior = js;
  if (logAnterior && !logAnterior[0]) { free(logAnterior); logAnterior = NULL; }
  printf("[avisos] log da sessao anterior: %u bytes\n",
         logAnterior ? (unsigned)strlen(logAnterior) : 0u);
}
#endif
static int   envioEstado;       // 0 nada, 1 enviando, 2 ok, 3 falhou
static pthread_t fioEnvio;

// THE CRASH CARD, on reopening: one question, two buttons. Opens once
// per crash (the mark is the item id, saved in vistos on close) when the
// home is up and no other card is in front, like agendaviso.c.
static int   cartao;            // 1 = aberto
static int   cartaoFoco;        // 0 = Enviar, 1 = Agora nao
static float cartaoA;
static int   cartaoPendente;    // ha crash nao perguntado nesta sessao
static char  cartaoId[72];

// Canal do dono.
static pthread_t fioCanal;
static int   canalVivo;
static Uint32 canalProximo;
static char  canalEtag[80];

// --- vistos ---------------------------------------------------------------------
static void vistosLer(void) {
  char *t, *p;
  if (vistosLidos) return;
  vistosLidos = 1;
  t = dados_ler(AV_VISTOS_ARQ);
  if (!t) return;
  p = t;
  while (*p && nVistos < 120) {
    char *fim = strchr(p, '\n');
    size_t len = fim ? (size_t)(fim - p) : strlen(p);
    if (len > 0 && len < sizeof vistos[0]) { memcpy(vistos[nVistos], p, len); vistos[nVistos][len] = 0; nVistos++; }
    if (!fim) break;
    p = fim + 1;
  }
  free(t);
}
static int foiVisto(const char *id) {
  int i;
  for (i = 0; i < nVistos; i++) if (!strcmp(vistos[i], id)) return 1;
  return 0;
}
static void marcarVisto(const char *id) {
  if (foiVisto(id)) return;
  if (nVistos >= 120) { memmove(vistos[0], vistos[1], sizeof vistos[0] * 119); nVistos = 119; }
  snprintf(vistos[nVistos++], sizeof vistos[0], "%s", id);
  vistosSujos = 1;
}
static void vistosGravar(void) {
  char buf[120 * 72 + 8];
  size_t u = 0;
  int i;
  if (!vistosSujos) return;
  vistosSujos = 0;
  buf[0] = 0;
  for (i = 0; i < nVistos && u + 74 < sizeof buf; i++)
    u += (size_t)snprintf(buf + u, sizeof buf - u, "%s\n", vistos[i]);
  dados_gravar(AV_VISTOS_ARQ, buf);
}

// --- items ------------------------------------------------------------------------
// Keeps one item per id, updating title/text when it already exists. Returns 1
// if it is NEW (for the toast).
static int por(const char *id, int tipo, const char *titulo, const char *texto, const char *alvo) {
  int i;
  for (i = 0; i < n; i++) if (!strcmp(itens[i].id, id)) {
    snprintf(itens[i].titulo, sizeof itens[i].titulo, "%s", titulo);
    snprintf(itens[i].texto, sizeof itens[i].texto, "%s", texto);
    return 0;
  }
  if (n >= AV_MAX) { memmove(&itens[0], &itens[1], sizeof itens[0] * (AV_MAX - 1)); n = AV_MAX - 1; }
  memset(&itens[n], 0, sizeof itens[n]);
  snprintf(itens[n].id, sizeof itens[n].id, "%s", id);
  itens[n].tipo = tipo;
  snprintf(itens[n].titulo, sizeof itens[n].titulo, "%s", titulo);
  snprintf(itens[n].texto, sizeof itens[n].texto, "%s", texto);
  if (alvo) snprintf(itens[n].alvo, sizeof itens[n].alvo, "%s", alvo);
  itens[n].visto = foiVisto(id);
  n++;
  return !itens[n - 1].visto;
}
static void tirar(const char *id) {
  int i;
  for (i = 0; i < n; i++) if (!strcmp(itens[i].id, id)) {
    memmove(&itens[i], &itens[i + 1], sizeof itens[0] * (size_t)(n - i - 1));
    n--; return;
  }
}
// THE TOAST CLOCK STARTS AT THE FIRST FRAME IN WHICH IT CAN BE SEEN, not
// when the notice arrives: the crash one is born at startup, with the profile
// screen in front, and with the clock running from there it had already expired
// by the time the home appeared (measured in the Mac preview: 32 s startup,
// 6 s toast).
static int toastPendente;
static int demoAviso(const char *id, int tipo, const char *t, const char *x, const char *alvo) { return por(id, tipo, t, x, alvo); }
static void toast(int novos) {
  if (novos <= 0) return;
  toastN += novos;
  toastPendente = 1;
}

int avisos_n_novos(void) {
  int i, k = 0;
  for (i = 0; i < n; i++) if (!itens[i].visto) k++;
  return k;
}

// --- crash and log ---------------------------------------------------------
// THE MARK HAS TWO LINES. The first ("1.4.1 2026-09-22 18:40") is the usual
// one: existing at the next opening means the session did not go through
// avisos_encerrar. The second is the LAST SIGN OF LIFE — window event,
// session seconds and rss — and exists because "did not say goodbye" alone
// separated nothing: 17 logs from 6 people on 1.4.0 and not a single line saying
// whether the TV killed the app in the background (last=hidden), whether it
// crashed in the middle of use (last=alive with high rss) or whether the TV was
// turned off. Report 22b asked for exactly this.
static char marcaCab[64];
static char marcaSinal[96];
static void marcaEscrever(int leve) {
  char buf[180];
  snprintf(buf, sizeof buf, "%s\n%s\n", marcaCab, marcaSinal);
  if (leve) dados_gravar_leve(AV_MARCA_ARQ, buf);
  else      dados_gravar(AV_MARCA_ARQ, buf);
}
static void marcaGravar(void) {
  time_t t = time(NULL);
  struct tm tmv;
  localtime_r(&t, &tmv);
  snprintf(marcaCab, sizeof marcaCab, "%s %04d-%02d-%02d %02d:%02d", NV_VERSAO,
           tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday, tmv.tm_hour, tmv.tm_min);
  snprintf(marcaSinal, sizeof marcaSinal, "ultimo=arranque t=0s");
  marcaEscrever(0);
}
// `evento` NULL = periodic beat: only rewrites every 60 s and through the
// LIGHT write (on Tizen, the IDBFS 15 s clock instead of the 700 ms one). A
// window event writes immediately and through the normal write: it is the signal
// that matters most and the one with the least time to reach the disk before the
// TV kills the process.
void avisos_sinal(const char *evento, float rssMb) {
  static Uint32 ultBatida;
  Uint32 agora = SDL_GetTicks();
  if (!marcaCab[0]) return;                    // before avisos_iniciar
  if (!evento) {
    if (ultBatida && agora - ultBatida < 60000) return;
    ultBatida = agora;
  }
  snprintf(marcaSinal, sizeof marcaSinal, "ultimo=%s t=%us rss=%.0fMB",
           evento ? evento : "vivo", (unsigned)(agora / 1000), rssMb);
  marcaEscrever(evento == NULL);
}

static int idHead(const char **cab, char *aut, size_t nAut, char *via, size_t nVia, char *chave, size_t nChave) {
  const char *tcab[4];
  if (trakt_ativo() && trakt_cabecalhos(tcab, aut, nAut, chave, nChave)) {
    snprintf(via, nVia, "X-Nuvio-Auth: trakt");
  } else if (sessao_token()[0]) {
    snprintf(aut, nAut, "Authorization: Bearer %s", sessao_token());
    snprintf(via, nVia, "X-Nuvio-Auth: nuvio");
  } else return 0;
  cab[0] = aut; cab[1] = via; cab[2] = "Content-Type: application/json"; cab[3] = NULL;
  return 1;
}

static void jsonEsc(char *dst, size_t tam, const char *s) {
  size_t u = 0;
  for (; *s && u + 7 < tam; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '"' || c == '\\') { dst[u++] = '\\'; dst[u++] = (char)c; }
    else if (c == '\n') { dst[u++] = '\\'; dst[u++] = 'n'; }
    else if (c == '\r') continue;
    else if (c < 0x20) { u += (size_t)snprintf(dst + u, tam - u, "\\u%04x", c); }
    else dst[u++] = (char)c;
  }
  dst[u] = 0;
}

static int extrairRegistroId(const char *json, char *dst, unsigned tam) {
  const char *p, *q;
  size_t n;
  if (!dst || tam < 2) return 0;
  dst[0] = 0;
  if (!json) return 0;
  p = strstr(json, "registro_id");
  if (!p) p = strstr(json, "registroId");
  if (!p) p = strstr(json, "\\\"id\\\"");
  if (!p) return 0;
  p = strchr(p, ':');
  if (!p) return 0;
  p++;
  while (*p == ' ' || *p == '\t' || *p == '"') p++;
  q = p;
  while (*q && *q != '"' && *q != ',' && *q != '}' &&
         (unsigned char)*q > 0x20) q++;
  n = (size_t)(q - p);
  if (!n || n >= tam) return 0;
  // `"registro_id": null` is NOT a receipt: it is the Worker saying it did not
  // save. Without this the "null" was copied as the id and the diagnostics showed
  // "sent".
  if (n == 4 && !strncmp(p, "null", 4)) return 0;
  memcpy(dst, p, n);
  dst[n] = 0;
  return 1;
}

int avisos_enviar_diagnostico(const char *execucao_id, const char *relatorio,
                              char *registro_id, unsigned tam_registro_id) {
  char aut[2200], via[40], chave[160], *esc = NULL, *corpo = NULL, *resp = NULL;
  const char *cab[5];
  char url[300];
  int status = 0, ok = 0;
  size_t n;
  if (registro_id && tam_registro_id) registro_id[0] = 0;
  if (!execucao_id || !*execucao_id || !relatorio || !NV_REC_URL[0]) return 0;
  if (!idHead(cab, aut, sizeof aut, via, sizeof via, chave, sizeof chave)) return 0;
  n = strlen(relatorio);
  esc = malloc(n * 2 + 8);
  corpo = malloc(n * 2 + 640);
  if (!esc || !corpo) goto fim;
  jsonEsc(esc, n * 2 + 8, relatorio);
  snprintf(corpo, n * 2 + 640,
           "{\"versao\":\"%s\",\"plataforma\":\"%s\",\"execucao_id\":\"%s\",\"texto\":\"%s\"}",
           NV_VERSAO,
#ifdef __EMSCRIPTEN__
           "tizen",
#elif defined(__ANDROID__)
           "androidtv",
#elif defined(__APPLE__)
           "mac",
#else
           "webos",
#endif
           execucao_id, esc);
  snprintf(url, sizeof url, "%s/v1/registro", NV_REC_URL);
  resp = rede_postar_st(url, 30, cab, corpo, &status);
  if (status >= 200 && status < 300 && resp &&
      extrairRegistroId(resp, registro_id, tam_registro_id)) ok = 1;
  printf("[diagnostico] envio %s: HTTP %d%s\n", ok ? "confirmado" : "falhou", status,
         ok ? "" : " (sem recibo desta execucao)");
  fflush(stdout);
fim:
  free(resp);
  free(corpo);
  free(esc);
  return ok;
}

// MANUAL SEND, from Settings (owner, 20/09/2026): the same path as the crash,
// with THIS session's log. `u` == &ATUAL chooses the source. On Tizen the
// current log is read from localStorage on the main thread before the send
// thread is born (avisos_enviar_registro_atual); on LG the file is the usual one.
static const int ATUAL = 1;
// AUTOMATIC SEND (setting "Enviar registros sozinho", 20/09/2026): the same
// two sends, without a button. They do not touch envioEstado when they finish, so
// the "Enviar registro" line in Settings does not say "sent" for something the
// person did not press.
static const int AUTO_ATUAL = 2, AUTO_ANTERIOR = 3;
static const char *agoraTexto(void) {
  static char buf[40];
  time_t t = time(NULL);
  struct tm tmv;
  localtime_r(&t, &tmv);
  snprintf(buf, sizeof buf, "%04d-%02d-%02d %02d:%02d (manual)", tmv.tm_year + 1900, tmv.tm_mon + 1,
           tmv.tm_mday, tmv.tm_hour, tmv.tm_min);
  return buf;
}
static const char *agoraTextoAuto(const char *marca) {
  static char buf[48];
  time_t t = time(NULL);
  struct tm tmv;
#ifdef _WIN32
  localtime_s(&tmv, &t);
#else
  localtime_r(&t, &tmv);
#endif
  snprintf(buf, sizeof buf, "%04d-%02d-%02d %02d:%02d (%s)", tmv.tm_year + 1900,
           tmv.tm_mon + 1, tmv.tm_mday, tmv.tm_hour, tmv.tm_min, marca);
  return buf;
}
#ifdef __EMSCRIPTEN__
static char *logAtual;
#endif
// --- SEND LOG WITHOUT A SERVER (this fork has no NV_REC_URL) ---------------
// Roro chose (09/12/2026): the logs go to an unlisted dpaste.com page that
// expires after one day, and the TV shows its link. What goes: the previous
// session's log and this one's (100 KB tail of each), with secrets removed
// first: JWTs, any token-like run of 28+ letters/digits, key=/token=/password=
// values and e-mail addresses.
static char envioLink[96];
const char *avisos_envio_link(void) { return envioLink; }
#ifndef __EMSCRIPTEN__
static int ehTok(int c) { return isalnum(c) || c == '_' || c == '-'; }
static size_t limpar(const char *in, char *out, size_t cap) {
  size_t o = 0;
  const char *p = in;
  static const char *const CHAVES[] = { "key=", "token=", "apikey=", "api_key=", "password=",
                                        "senha=", "secret=", "auth=", "code=", "refresh=" };
  while (*p && o + 16 < cap) {
    size_t k, run;
    // key=value
    for (k = 0; k < sizeof CHAVES / sizeof *CHAVES; k++) {
      size_t l = strlen(CHAVES[k]);
      if (!strncasecmp(p, CHAVES[k], l)) {
        memcpy(out + o, p, l); o += l; p += l;
        while (*p && !strchr("&\" \n\t,;}", *p)) p++;
        memcpy(out + o, "[x]", 3); o += 3;
        break;
      }
    }
    if (k < sizeof CHAVES / sizeof *CHAVES) continue;
    // e-mail
    if (*p == '@' && o > 0 && ehTok((unsigned char)out[o - 1])) {
      const char *q = p + 1;
      while (ehTok((unsigned char)*q) || *q == '.') q++;
      if (q > p + 3 && memchr(p, '.', (size_t)(q - p))) {
        while (o > 0 && (ehTok((unsigned char)out[o - 1]) || out[o - 1] == '.')) o--;
        memcpy(out + o, "[email]", 7); o += 7; p = q; continue;
      }
    }
    // long token-like runs (JWT parts, API keys, debrid tokens)
    if (ehTok((unsigned char)*p) && (p == in || !ehTok((unsigned char)p[-1]))) {
      for (run = 0; ehTok((unsigned char)p[run]) || (p[run] == '.' && ehTok((unsigned char)p[run + 1])); run++) ;
      if (run >= 28 || !strncmp(p, "eyJ", 3)) {
        if (run >= 16 || !strncmp(p, "eyJ", 3)) { memcpy(out + o, "[redacted]", 10); o += 10; p += run; continue; }
      }
      memcpy(out + o, p, run); o += run; p += run; continue;
    }
    out[o++] = *p++;
  }
  out[o] = 0;
  return o;
}
static char *lerCauda(const char *arq, long max, size_t *n) {
  FILE *f = arq ? fopen(arq, "rb") : NULL;
  char *t;
  long tam;
  *n = 0;
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); tam = ftell(f);
  if (tam > max) fseek(f, tam - max, SEEK_SET); else rewind(f);
  t = malloc((size_t)max + 1);
  if (t) { *n = fread(t, 1, (size_t)max, f); t[*n] = 0; }
  fclose(f);
  return t;
}
static void *enviarPaste(void) {
  size_t n1 = 0, n2 = 0, nb, i, o = 0;
  char *ant = lerCauda(AV_LOG_ANTERIOR, 100 * 1024, &n1);
  char *atu = lerCauda(registro_arquivo(), 100 * 1024, &n2);
  char *bruto = malloc(n1 + n2 + 512), *limpo, *corpo, *resp;
  int status = 0;
  static const char *const cab[] = { "Content-Type: application/x-www-form-urlencoded",
                                     "User-Agent: BestNuvio-log/1.0", NULL };
  if (!bruto) { free(ant); free(atu); envioEstado = 3; return NULL; }
  nb = (size_t)snprintf(bruto, 512, "Best Nuvio %s log\n\n===== PREVIOUS SESSION =====\n", NV_VERSAO);
  if (ant) { memcpy(bruto + nb, ant, n1); nb += n1; }
  nb += (size_t)sprintf(bruto + nb, "\n\n===== THIS SESSION =====\n");
  if (atu) { memcpy(bruto + nb, atu, n2); nb += n2; }
  bruto[nb] = 0;
  free(ant); free(atu);
  limpo = malloc(nb * 2 + 64);
  corpo = limpo ? malloc(nb * 6 + 128) : NULL;
  if (!corpo) { free(bruto); free(limpo); envioEstado = 3; return NULL; }
  nb = limpar(bruto, limpo, nb * 2 + 64);
  free(bruto);
  o = (size_t)sprintf(corpo, "expiry_days=1&syntax=text&content=");
  for (i = 0; i < nb; i++) {
    unsigned char c = (unsigned char)limpo[i];
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') corpo[o++] = (char)c;
    else { sprintf(corpo + o, "%%%02X", c); o += 3; }
  }
  corpo[o] = 0;
  free(limpo);
  resp = rede_postar_st("https://dpaste.com/api/v2/", 40, cab, corpo, &status);
  free(corpo);
  envioLink[0] = 0;
  if (resp && status >= 200 && status < 300) {
    const char *h = strstr(resp, "https://");
    if (h) {
      size_t l = strcspn(h, " \r\n\"");
      if (l >= sizeof envioLink) l = sizeof envioLink - 1;
      memcpy(envioLink, h + 8, l > 8 ? l - 8 : 0); envioLink[l > 8 ? l - 8 : 0] = 0;   // without https://
    }
  }
  printf("[avisos] log no dpaste: HTTP %d %s\n", status, envioLink[0] ? envioLink : "(sem link)");
  fflush(stdout);
  free(resp);
  envioEstado = envioLink[0] ? 2 : 3;
  return NULL;
}
#endif

static void *enviarRegistro(void *u) {
  static char aut[2200], via[40], chave[160];
  const char *cab[5];
  char *texto = NULL, *corpo, *resp;
  size_t nTexto = 0;
  int status = 0;
  int manual = (u == &ATUAL || u == &AUTO_ATUAL);
  int automatico = (u == &AUTO_ATUAL || u == &AUTO_ANTERIOR);
#ifndef __EMSCRIPTEN__
  if (!NV_REC_URL[0]) return automatico ? (envioEstado = 0, NULL) : enviarPaste();
#endif
#ifdef __EMSCRIPTEN__
  { const char *fonte = manual ? logAtual : logAnterior;
    if (fonte) { texto = strdup(fonte); if (texto) nTexto = strlen(texto); } }
#else
  { const char *arq = manual ? registro_arquivo() : AV_LOG_ANTERIOR;
    FILE *f = arq ? fopen(arq, "rb") : NULL;
    if (f) {
      long tam;
      fseek(f, 0, SEEK_END); tam = ftell(f);
      if (tam > AV_REGISTRO_MAX) fseek(f, tam - AV_REGISTRO_MAX, SEEK_SET); else rewind(f);
      texto = malloc(AV_REGISTRO_MAX + 1);
      if (texto) { nTexto = fread(texto, 1, AV_REGISTRO_MAX, f); texto[nTexto] = 0; }
      fclose(f);
    } }
#endif
  if (!idHead(cab, aut, sizeof aut, via, sizeof via, chave, sizeof chave)) {
    free(texto); envioEstado = 3; return NULL;
  }
  corpo = malloc(nTexto * 2 + 512);
  if (!corpo) { free(texto); envioEstado = 3; return NULL; }
  { char *esc = malloc(nTexto * 2 + 8);
    if (!esc) { free(corpo); free(texto); envioEstado = 3; return NULL; }
    jsonEsc(esc, nTexto * 2 + 8, texto ? texto : "");
    snprintf(corpo, nTexto * 2 + 512,
             "{\"versao\":\"%s\",\"plataforma\":\"%s\",\"quando\":\"%s\",\"texto\":\"%s\"}",
             NV_VERSAO,
#ifdef __EMSCRIPTEN__
             "tizen",
#elif defined(__ANDROID__)
             "androidtv",
#elif defined(__APPLE__)
             "mac",
#else
             "webos",
#endif
             u == &AUTO_ATUAL ? agoraTextoAuto("auto") :
             u == &AUTO_ANTERIOR ? agoraTextoAuto("anterior") :
             manual ? agoraTexto() : crashQuando, esc);
    free(esc); }
  free(texto);
  { char url[300];
    snprintf(url, sizeof url, "%s/v1/registro", NV_REC_URL);
    resp = rede_postar_st(url, 30, cab, corpo, &status); }
  free(corpo);
  free(resp);
  envioEstado = automatico ? 0 : (status >= 200 && status < 300) ? 2 : 3;
  printf("[avisos] registro enviado%s: HTTP %d\n", automatico ? " (sozinho)" : "", status);
  fflush(stdout);
  return NULL;
}

// --- canal do dono ------------------------------------------------------------
static int versaoMaior(const char *a, const char *b) {   // a > b ?
  int ma = 0, na = 0, pa = 0, mb = 0, nb = 0, pb = 0;
  sscanf(a, "%d.%d.%d", &ma, &na, &pa);
  sscanf(b, "%d.%d.%d", &mb, &nb, &pb);
  if (ma != mb) return ma > mb;
  if (na != nb) return na > nb;
  return pa > pb;
}
static void hojeIso(char *dst, size_t tam) {
  time_t t = time(NULL);
  struct tm tmv;
  localtime_r(&t, &tmv);
  snprintf(dst, tam, "%04d-%02d-%02d", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday);
}
static void *fioCanalFn(void *u) {
  const char *cab[3];
  char cabEtag[100];
  char *corpo;
  (void)u;
  cab[0] = NULL;
  if (canalEtag[0]) { snprintf(cabEtag, sizeof cabEtag, "If-None-Match: %s", canalEtag); cab[0] = cabEtag; cab[1] = NULL; }
  corpo = rede_baixar_com(AV_CANAL_URL, 15, cab);
  if (corpo && strchr(corpo, '[')) {
    const char *p = js_raiz_array(corpo);
    char hoje[12];
    int novos = 0;
    hojeIso(hoje, sizeof hoje);
    pthread_mutex_lock(&trava);
    while (p) {
      const char *f = js_fim(p);
      char id[72] = "", desde[12] = "", ate[12] = "", plat[12] = "", ateV[16] = "";
      char tit[160] = "", titEn[160] = "", txt[420] = "", txtEn[420] = "";
      int ingles = ajustes_idioma_ingles(), ok = 1;
      js_texto(p, f, "id", id, sizeof id);
      js_texto(p, f, "desde", desde, sizeof desde);
      js_texto(p, f, "ate", ate, sizeof ate);
      js_texto(p, f, "plataforma", plat, sizeof plat);
      js_texto(p, f, "ate_versao", ateV, sizeof ateV);
      js_texto(p, f, "titulo", tit, sizeof tit);
      js_texto(p, f, "titulo_en", titEn, sizeof titEn);
      js_texto(p, f, "texto", txt, sizeof txt);
      js_texto(p, f, "texto_en", txtEn, sizeof txtEn);
      if (!id[0] || !tit[0]) ok = 0;
      if (desde[0] && strcmp(hoje, desde) < 0) ok = 0;
      if (ate[0] && strcmp(hoje, ate) > 0) ok = 0;
      if (ateV[0] && versaoMaior(NV_VERSAO, ateV)) ok = 0;
#ifdef __EMSCRIPTEN__
      if (plat[0] && strcmp(plat, "todas") && strcmp(plat, "tizen")) ok = 0;
#else
      if (plat[0] && strcmp(plat, "todas") && strcmp(plat, "lg")) ok = 0;
#endif
      { char cid[72];
        snprintf(cid, sizeof cid, "canal:%s", id);
        if (ok) novos += por(cid, AV_CANAL, ingles && titEn[0] ? titEn : tit,
                             ingles && txtEn[0] ? txtEn : txt, NULL);
        else tirar(cid); }
      p = js_prox(f);
    }
    pthread_mutex_unlock(&trava);
    toast(novos);
    printf("[avisos] canal lido: %d aviso(s) novo(s)\n", novos);
    fflush(stdout);
  }
  free(corpo);
  canalVivo = 0;
  return NULL;
}

// --- ciclo ---------------------------------------------------------------------------
void avisos_iniciar(void) {
  char *m;
  vistosLer();
  m = dados_ler(AV_MARCA_ARQ);
  // A PRESENT MARK IS NOT A CRASH when the previous session said goodbye outside
  // the IDBFS (issue #120; see dados_despedida_ler). On Tizen the removal of the
  // mark may not reach IndexedDB before the process dies; and the TV closing the
  // hidden app (Home, Exit, power off) is not the app crashing.
  { int desp = dados_despedida_ler();
    if (m && desp) {
      printf("[avisos] marca da sessao anterior presente, mas ela se despediu (%s): nao e crash\n",
             desp == 1 ? "saida pelo app" : "pagina escondida, a TV fechou em segundo plano");
      fflush(stdout);
      free(m); m = NULL;
    } }
  if (m) {
    char v[24] = "", sinal[96] = "";
    const char *nl;
    // "1.3.1 2026-09-19 18:40" and, since 1.4.1, a second line with the
    // last sign of life (see marcaGravar). An old mark has no second line.
    sscanf(m, "%23s %39[^\n]", v, crashQuando);
    nl = strchr(m, '\n');
    if (nl && nl[1]) sscanf(nl + 1, "%95[^\n]", sinal);
    crashDetectado = 1;
    free(m);
    printf("[avisos] a sessao anterior (%s, %s) nao se despediu: marca presente; %s\n",
           v, crashQuando, sinal[0] ? sinal : "no last signal (old mark)");
    fflush(stdout);
#ifdef __EMSCRIPTEN__
    lerLogAnterior();
#endif
    { char id[72], tit[160], txt[420];
      snprintf(id, sizeof id, "crash:%s", crashQuando);
      snprintf(tit, sizeof tit, "%s", i18n("O app fechou sozinho"));
      snprintf(txt, sizeof txt, i18n("Em %s o Nuvio parou sem avisar. Se quiser, envie o registro daquela sessão para ajudar a encontrar a causa."), crashQuando);
      // NO CARD AND NO TOAST AT STARTUP (owner, 23/09/2026: "remove the
      // message about sending the log when entering the app, we already have the
      // logs"). The crash stays only in the Avisos list, silently; whoever turned
      // on automatic sending keeps sending the previous log (avisos_envio_auto_passo).
      pthread_mutex_lock(&trava);
      (void)por(id, AV_CRASH, tit, txt, NULL);
      pthread_mutex_unlock(&trava); }
  }
  marcaGravar();
  canalProximo = SDL_GetTicks() + 8000;   // after the home, not together with it
  // DEMO: NUVIO_AVISOS_DEMO=1 puts one item of each type in the list, to
  // look at the panel without waiting for a real friend, premiere, new version or
  // crash. Preview only; the TV has no environment.
  { const char *demo = getenv("NUVIO_AVISOS_DEMO");
    if (demo && demo[0] == '1') {
      int novos = 0;
      pthread_mutex_lock(&trava);
      // FAKE DATA, not a label: the texts below imitate what the network
      // would bring (friend name, title, owner notice), so they go through
      // demoAviso and not i18n — the i18n sweep knows this.
      novos += demoAviso("demo:rec", AV_REC, i18n("Recomendação de amigo"),
                   "Gustavo recomendou \"The Gentlemen\": \"vale cada minuto\". Abra Salvos para ver.", NULL);
      novos += demoAviso("demo:agenda", AV_AGENDA, i18n("Episódio novo"),
                   "Outlander — T7E9 · Unfinished Business", "tt3006802");
      novos += demoAviso("demo:streaming", AV_STREAM, i18n("Chegou ao streaming"),
                   "Dune: Part Two · now on Max", "tt15239678");
      novos += demoAviso("demo:update", AV_UPDATE, i18n("Atualização disponível"),
                   "Versão 1.3.2 disponível. Você está na 1.3.1.", "1.3.2");
      novos += demoAviso("demo:canal", AV_CANAL, "Guia de TV demorando",
                   "Na 1.3.1 o guia espera a rede a cada abertura. A 1.3.2 corrige. — Henrique", NULL);
      novos += demoAviso("demo:crash", AV_CRASH, i18n("O app fechou sozinho"),
                   "Em 2026-09-19 18:57 o Nuvio parou sem avisar. Se quiser, envie o registro daquela sessão para ajudar a encontrar a causa.", NULL);
      pthread_mutex_unlock(&trava);
      toast(novos);
      cartaoPendente = 1; snprintf(cartaoId, sizeof cartaoId, "demo:crash");
      if (!crashQuando[0]) snprintf(crashQuando, sizeof crashQuando, "2026-09-19 18:57");
    } }
}

void avisos_mostrar_se_houver(void) {
  if (!cartaoPendente || cartao || aberto) return;
  cartaoPendente = 0;
  cartao = 1; cartaoFoco = 0;
}
int avisos_cartao_aberto(void) { return cartao; }

static void cartaoFechar(void) {
  cartao = 0;
  pthread_mutex_lock(&trava);
  marcarVisto(cartaoId);
  { int i; for (i = 0; i < n; i++) if (!strcmp(itens[i].id, cartaoId)) itens[i].visto = 1; }
  pthread_mutex_unlock(&trava);
  vistosSujos = 1;
}

static void enviarAgora(void) {
  if (envioEstado == 1) return;
  envioEstado = 1;
  if (pthread_create(&fioEnvio, NULL, enviarRegistro, NULL) == 0) pthread_detach(fioEnvio);
  else envioEstado = 3;
}

static int cartaoEvento(const SDL_Event *e) {
  SDL_Keycode k = e->key.keysym.sym;
  int sc = e->key.keysym.scancode;
  if (e->type != SDL_KEYDOWN) return 1;
  if (e->key.repeat) return 1;
  if (k == SDLK_LEFT)  { cartaoFoco = 0; return 1; }
  if (k == SDLK_RIGHT) { cartaoFoco = 1; return 1; }
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE || sc == NV_SCANCODE_BACK) { cartaoFechar(); return 1; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    if (envioEstado == 2 || envioEstado == 3) { cartaoFechar(); return 1; }   // "Fechar" after sending
    if (cartaoFoco == 0) enviarAgora();
    else cartaoFechar();
    return 1;
  }
  return 1;
}

// Card button: the TABLE PILL (botoes.h). "Enviar registro" is the
// primary (72 px, filled surface), "Agora nao" the secondary (56 px, outline
// only) — the hierarchy is scale and weight, not a second color. Both
// align by the BASE. `ar/ag/ab` are left over from the old signature; the table
// reads the highlight by itself.
static float botao(float x, float y, const char *rot, int foco, float a, float ar, float ag, float ab, int primario) {
  float h = primario ? BOTAO_H_PRIMARIO : BOTAO_H_SECUNDARIO;
  GfxRect r = { x, y + (BOTAO_H_PRIMARIO - h), botao_largura(rot, NULL, primario), h };
  (void)ar; (void)ag; (void)ab;
  botao_pilula(r, rot, NULL, foco ? 1.0f : 0.0f, primario, 0, a);
  return r.w;
}

static void cartaoDesenhar(void) {
  const float W = 980.0f, H = 336.0f;
  float a = cartaoA, x = (NV_TELA_W - W) * 0.5f, y = (NV_TELA_H - H) * 0.5f + (1.0f - a) * 30.0f;
  float ar, ag, ab, bx;
  char txt[300];
  if (a < 0.01f) return;
  ajustes_acento(&ar, &ag, &ab);
  gfx_cor((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, 0.0f, 0, 0, 0, 0.70f * a);
  // Keeps the card's ambient light to give depth without making the action's
  // focus state a saturated block.
  gfx_cor((GfxRect){ x, y, W, H }, 28.0f / H, 0.055f, 0.058f, 0.068f, 0.94f * a);
  gfx_luz_canto((GfxRect){ x, y, W, H }, 28.0f / H, W * 0.05f, -W * 0.15f, W * 0.5f, ar, ag, ab, 0.22f * a);
  gfx_cor((GfxRect){ x + 56.0f, y + 56.0f, 56.0f, 56.0f }, 0.5f, 0.16f, 0.17f, 0.20f, a);
  gfx_icone((GfxRect){ x + 69.0f, y + 69.0f, 30.0f, 30.0f }, "fluxo", 0.62f, 0.80f, 0.96f, a);
  { TxtLinha t = txt_linha(TXT_TITULO3, i18n("O app fechou sozinho"), 246, 247, 252, 255);
    txt_desenhar_alpha(t, x + 136.0f, y + 52.0f, a); }
  snprintf(txt, sizeof txt, i18n("Em %s o Nuvio parou sem avisar. O registro daquela sessão (os últimos 200 KB do log, sem senhas nem chaves) ajuda a achar a causa. Quer enviar?"), crashQuando);
  txt_bloco(TXT_BODY, txt, 200, 203, 210, x + 56.0f, y + 132.0f, W - 112.0f, 34.0f, a, 3);
  bx = x + 56.0f;
  if (envioEstado == 1) {
    TxtLinha t = txt_linha(TXT_BODY, i18n("Enviando…"), 200, 203, 210, 255);
    txt_desenhar_alpha(t, bx, y + H - 56.0f - BOTAO_H_PRIMARIO + 22.0f, a);
  } else if (envioEstado == 2 || envioEstado == 3) {
    static char lk[140];
    if (envioEstado == 2 && envioLink[0]) snprintf(lk, sizeof lk, i18n("enviado: %s"), envioLink);
    TxtLinha t = txt_linha(TXT_BODY, envioEstado == 2 ? (envioLink[0] ? lk : i18n("Registro enviado. Obrigado.")) : i18n("Não foi possível enviar agora."),
                           envioEstado == 2 ? 120 : 237, envioEstado == 2 ? 200 : 77, envioEstado == 2 ? 140 : 77, 255);
    txt_desenhar_alpha(t, bx, y + H - 56.0f - BOTAO_H_PRIMARIO + 22.0f, a);
    botao(x + W - 56.0f - botao_largura(i18n("Fechar"), NULL, 1), y + H - 56.0f - BOTAO_H_PRIMARIO, i18n("Fechar"), 1, a, ar, ag, ab, 1);
  } else {
    bx += botao(bx, y + H - 56.0f - BOTAO_H_PRIMARIO, i18n("Enviar registro"), cartaoFoco == 0, a, ar, ag, ab, 1) + BOTAO_GAP;
    botao(bx, y + H - 56.0f - BOTAO_H_PRIMARIO, i18n("Agora não"), cartaoFoco == 1, a, ar, ag, ab, 0);
  }
}

void avisos_encerrar(void) {
  dados_despedida_fim();   // on Tizen: synchronous, valid even if the erase below does not reach the disk
  dados_apagar(AV_MARCA_ARQ);
  vistosGravar();
}

// Sources the app already has: one item per state, updated every loop.
static void colherLocais(void) {
  int novos = 0;
  pthread_mutex_lock(&trava);
  // Recomendacoes
  { int k = recomenda_ativo() ? recomenda_n_novas() : 0;
    if (k > 0) {
      char txt[200];
      snprintf(txt, sizeof txt, k == 1 ? i18n("%d recomendação nova de um amigo. Abra Salvos para ver.")
                                       : i18n("%d recomendações novas de amigos. Abra Salvos para ver."), k);
      novos += por("rec", AV_REC, i18n("Recomendação de amigo"), txt, NULL);
    } else tirar("rec"); }
  // Atualizacao
  { const char *v = atualizacao_nova();
    if (v && v[0]) {
      char id[72], txt[200];
      snprintf(id, sizeof id, "update:%s", v);
      snprintf(txt, sizeof txt, i18n("Versão %s disponível. Você está na %s."), v, NV_VERSAO);
      novos += por(id, AV_UPDATE, i18n("Atualização disponível"), txt, v);
    } }
  // Schedule: overdue reminders (agendaviso.c keeps opening its card;
  // here the trace stays in the list for whoever closed the card without reading).
  { const AgItem *dev[8];
    int q = agenda_devidos(dev, 8), i;
    for (i = 0; i < q; i++) {
      char id[72], txt[300];
      snprintf(id, sizeof id, "agenda:%s:%s", dev[i]->imdb, dev[i]->dataProx);
      if (dev[i]->temporada > 0 && dev[i]->episodio > 0)
        snprintf(txt, sizeof txt, i18n("%s — T%dE%d%s%s"), dev[i]->titulo, dev[i]->temporada, dev[i]->episodio,
                 dev[i]->nomeEp[0] ? " · " : "", dev[i]->nomeEp);
      else snprintf(txt, sizeof txt, "%s", dev[i]->titulo);
      novos += por(id, AV_AGENDA, i18n("Episódio novo"), txt, dev[i]->imdb);
    } }
  // Every followed series (watchlist, library, in progress), not just the
  // ones with "Remind me": an episode that aired in the last week. The date
  // is in the id, so each episode notifies once.
  { const AgItem *est[12];
    const char *qd[12];
    int q = agenda_estreias(est, qd, 12, 7), i;
    for (i = 0; i < q; i++) {
      char id[72], txt[300], dia[48];
      snprintf(id, sizeof id, "estreia:%s:%s", est[i]->imdb, qd[i]);
      agenda_quando(qd[i], dia, sizeof dia);
      if (qd[i] == est[i]->dataProx && est[i]->temporada > 0 && est[i]->episodio > 0)
        snprintf(txt, sizeof txt, i18n("%s — T%dE%d%s%s"), est[i]->titulo, est[i]->temporada, est[i]->episodio,
                 est[i]->nomeEp[0] ? " · " : "", est[i]->nomeEp);
      else snprintf(txt, sizeof txt, i18n("%s · saiu %s"), est[i]->titulo, dia);
      novos += por(id, AV_AGENDA, i18n("Episódio novo"), txt, est[i]->imdb);
    } }
  // Followed movies that became available to stream (chegada.c): the digital
  // release, or a later check finding them on a subscription/free service.
  // The date is in the id, so each arrival notifies once.
  { ChEvento ev[12];
    int q = chegada_eventos(ev, 12), i;
    for (i = 0; i < q; i++) {
      char id[72], txt[300], dia[48];
      snprintf(id, sizeof id, "%s:%s:%s", ev[i].digital ? "digital" : "streaming", ev[i].imdb, ev[i].data);
      agenda_quando(ev[i].data, dia, sizeof dia);
      if (ev[i].digital && ev[i].prov[0])
        snprintf(txt, sizeof txt, i18n("%s · lançamento digital %s, no %s"), ev[i].titulo, dia, ev[i].prov);
      else if (ev[i].digital)
        snprintf(txt, sizeof txt, i18n("%s · lançamento digital %s"), ev[i].titulo, dia);
      else
        snprintf(txt, sizeof txt, i18n("%s · agora no %s"), ev[i].titulo, ev[i].prov);
      novos += por(id, AV_STREAM, i18n("Chegou ao streaming"), txt, ev[i].imdb);
    } }
  pthread_mutex_unlock(&trava);
  toast(novos);
}

void avisos_atualizar(float dt, Uint32 agora) {
  static Uint32 ultColheita;
  entrada = anim_mola(entrada, aberto ? 1.0f : 0.0f, dt, NV_MOLA_TELA);
  cartaoA = anim_mola(cartaoA, cartao ? 1.0f : 0.0f, dt, NV_MOLA_TELA);
  if (agora - ultColheita > 2000) { ultColheita = agora; colherLocais(); }
#ifdef NV_LEVE
  canalProximo = agora + AV_CANAL_INTERVALO_MS;   // diagnostic build: no channel
#endif
  if (agora >= canalProximo && !canalVivo) {
    canalVivo = 1;
    canalProximo = agora + AV_CANAL_INTERVALO_MS;
    if (pthread_create(&fioCanal, NULL, fioCanalFn, NULL) == 0) pthread_detach(fioCanal);
    else canalVivo = 0;
  }
  { float alvo = (toastAte > 0.0f && (float)agora < toastAte && !aberto) ? 1.0f : 0.0f;
    toastA = ajustes_animacoes_reduzidas() ? alvo : anim_mola(toastA, alvo, dt, NV_MOLA_TELA);
    if (alvo == 0.0f && toastA < 0.01f && toastAte > 0.0f && (float)agora >= toastAte) { toastAte = 0.0f; toastN = 0; } }
  if (vistosSujos && !aberto) vistosGravar();
  avisos_envio_auto_passo(agora);
}

int  avisos_aberto(void) { return aberto; }
void avisos_abrir(void)  { aberto = 1; foco = 0; rol = 0.0f; toastAte = 0.0f; toastN = 0; }
const char *avisos_pediu_abrir(void) {
  static char saida[24];
  if (!pediuAbrir[0]) return NULL;
  snprintf(saida, sizeof saida, "%s", pediuAbrir);
  pediuAbrir[0] = 0;
  return saida;
}
int avisos_pediu(void) { int c = pediuCodigo; pediuCodigo = 0; return c; }

static void fechar(void) {
  avisos_marcar_lidos();
  aberto = 0;
}

int avisos_evento(const SDL_Event *e) {
  SDL_Keycode k;
  int sc;
  if (cartao) return cartaoEvento(e);
  if (e->type != SDL_KEYDOWN) return aberto;
  k = e->key.keysym.sym; sc = e->key.keysym.scancode;
  if (!aberto) {
    // THE TOAST ON SCREEN is the only time BLUE/CH+ comes here: outside it
    // the two keys stay what they always were (Saved, guide section).
    if (toastA > 0.5f && !e->key.repeat &&
        (k == SDLK_s || sc == NV_SCANCODE_BLUE || sc == NV_SCANCODE_CH_UP || k == SDLK_PAGEUP)) {
      avisos_abrir();
      return 1;
    }
    return 0;
  }
  if (e->key.repeat && k != SDLK_UP && k != SDLK_DOWN) return 1;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE || sc == NV_SCANCODE_BACK ||
      k == SDLK_s || sc == NV_SCANCODE_BLUE) { fechar(); return 1; }
  if (k == SDLK_UP)   { if (foco > 0) foco--; return 1; }
  if (k == SDLK_DOWN) { if (foco + 1 < n) foco++; return 1; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    if (avisos_lista_ok(foco)) fechar();
    return 1;
  }
  return 1;
}

// --- desenho -----------------------------------------------------------------------
#define AVP_W    760.0f
#define AVP_X    (NV_TELA_W - AVP_W)
#define AVP_MARG  48.0f
#define AVP_TOPO 176.0f

static const char *icone(int tipo) {
  switch (tipo) {
    case AV_REC:    return "recomendar";
    case AV_AGENDA: return "lembrete";
    case AV_STREAM: return "aj_circle-play";
    case AV_UPDATE: return "avancar";
    case AV_CRASH:  return "fluxo";
    default:        return "menu_settings";
  }
}

static void desenharToast(Uint32 agora) {
  // NOTICE WITH HIERARCHY: icon + context + count + action. The one-line version
  // was functional, but looked like a small caption lost in the corner of the
  // TV. The block now reads in two beats: "Central de avisos" as
  // context, then the count in larger body text, and finally the drawn key.
  // The key is still the blue disc of the LG or the CH+ rocker of the Samsung, not
  // text — "BLUE" is a color to hunt for among four.
  //
  // PULSES in the accent color (owner: "sort of blink with the color to get
  // attention"): the diffuse light and the dot breathe at ~1 Hz. No real blinking
  // — switching on/off in a TV corner reads as a defect; breathing reads as
  // "there is something here".
  // Compacted 2026-12-06 (Roro: toasts too big): 84 px tall instead of 104.
  char txt[120];
  TxtLinha cab, t1, t2;
  float w, h = 84.0f, x, y, ar, ag, ab, pulso, lado = 34.0f;
  float tinta;
  GfxRect bloco;
  if (toastA < 0.01f) return;
  tinta = ajustes_acento_tinta(&ar, &ag, &ab);
  pulso = ajustes_animacoes_reduzidas() ? 0.5f :
          0.5f + 0.5f * sinf((float)agora * (2.0f * 3.14159265f / 1100.0f));
  snprintf(txt, sizeof txt, toastN == 1 ? i18n("%d aviso novo") : i18n("%d avisos novos"), toastN);
  cab = txt_linha(TXT_CAPTION2, i18n("Central de avisos"), 156, 160, 172, 255);
  t1 = txt_linha(TXT_BODY, txt, (int)(tinta * 255.0f + 0.5f),
                 (int)(tinta * 255.0f + 0.5f), (int)(tinta * 255.0f + 0.5f), 255);
  t2 = txt_linha(TXT_CAPTION2, i18n("abre"), 178, 181, 190, 255);
  w = 20.0f + 44.0f + 14.0f + (cab.w > t1.w ? cab.w : t1.w) +
      26.0f + lado + 10.0f + t2.w + 20.0f;
  // TOP RIGHT CORNER: the notice stays out of the scene and does not compete with
  // the content rows. The entrance comes from above, with enough distance to be
  // read as a component and not as text that flashed in the corner.
  x = NV_TELA_W - 64.0f - w;
  y = 40.0f - (1.0f - toastA) * 32.0f;
  bloco = (GfxRect){ x, y, w, h };
  // Diffuse accent light breathing BEHIND the pill, in place of the 2 px
  // ring: the app's new language has no rings (owner, 21/09/2026), and a
  // stain that grows and fades calls attention as much as the ring without
  // drawing a border.
  gfx_rect((GfxRect){ x - h * 0.7f, y - h * 0.7f, w + h * 1.4f, h * 2.4f }, 0, GFX_SOMBRA,
           1.0f, 0, 0, 0.5f, ar, ag, ab, (0.07f + 0.13f * pulso) * toastA);
  gfx_cor(bloco, 24.0f / h, 0.055f, 0.058f, 0.068f, 0.98f * toastA);
  // Notification icon: ONLY THE BELL, no disc (owner, 23/09/2026: "leave just
  // the little bell with no background"). The bell takes the highlight color and
  // grows to take the disc's place; the pulsing dot follows in the same color.
  { GfxRect ic = { x + 20.0f, y + 20.0f, 44.0f, 44.0f };
    float d = 5.0f + 3.0f * pulso;
    // (23/09) FILLED bell from Phosphor (bell-fill, MIT) in art/icones/
    // sino.png, in place of the thin-outline GFX_SINO — the owner asked to "remove
    // the bell outline and use a nicer bell".
    gfx_icone((GfxRect){ ic.x + 5.0f, ic.y + 5.0f, 34.0f, 34.0f }, "sino",
              ar, ag, ab, toastA);
    gfx_cor((GfxRect){ ic.x + ic.w - d - 1.0f, ic.y - d * 0.5f, d, d },
            0.5f, ar, ag, ab, 0.90f * toastA); }
  txt_desenhar_alpha(cab, x + 78.0f, y + 14.0f, toastA);
  txt_desenhar_alpha(t1, x + 78.0f, y + 40.0f, toastA);
  { float ax = x + w - 20.0f - lado - 10.0f - t2.w;
    sintro_tecla_atalho(ax, y + (h - lado) * 0.5f, lado, toastA);
    txt_desenhar_alpha(t2, ax + lado + 10.0f, y + (h - t2.h) * 0.5f, toastA); }
}

// THE LIST, drawn inside any box: the own panel uses it, and the AVISOS tab
// of the Saved panel too (owner's request: open whenever wanted, without
// depending on the toast). `foco` belongs to the caller; -1 = no row in focus.
#define AVL_ROW 164.0f
// THE FOCUSED ROW OF A CHANNEL NOTICE GROWS to the full text (20/09/2026,
// seen in the preview of the 1.3.4-rc1 notice: two lines cut off precisely the
// "where to download"). The others stay at AVL_ROW. The expanded height is measured
// in the drawing (txt_bloco returns what it occupied) and applies from the next
// frame — the host's spring swallows the difference frame.
#define AVL_LINHAS_CANAL 8
static float alturaCanalFoco = AVL_ROW + 4.0f * 27.0f;
static int ehCanalExpansivel(int i) { return i >= 0 && i < n && itens[i].tipo == AV_CANAL; }
float avisos_lista_altura_linha(int linha, int focoLinha) {
  float h = AVL_ROW;
  pthread_mutex_lock(&trava);
  if (linha == focoLinha && ehCanalExpansivel(linha)) h = alturaCanalFoco;
  pthread_mutex_unlock(&trava);
  return h;
}
float avisos_lista_y(int linha, int focoLinha) {
  float y = 0.0f;
  int i;
  for (i = 0; i < linha; i++) y += avisos_lista_altura_linha(i, focoLinha);
  return y;
}
float avisos_lista_altura(void) {
  pthread_mutex_lock(&trava);
  { float h = n > 0 ? (float)n * AVL_ROW : 60.0f; pthread_mutex_unlock(&trava); return h; }
}
int avisos_lista_n(void) { int k; pthread_mutex_lock(&trava); k = n; pthread_mutex_unlock(&trava); return k; }

void avisos_lista_desenhar(float x, float y0, float w, float a, int focoLinha) {
  float ar, ag, ab;
  int i;
  // Ink over the highlight: white, unless the highlight is white
  // (ajustes_acento_tinta). `tf` is the main text, `ts` the secondary.
  ajustes_acento(&ar, &ag, &ab);
  int tf = ajustes_tinta_foco(), ts = ajustes_tinta_foco2();
  pthread_mutex_lock(&trava);
  if (n == 0) {
    TxtLinha t = txt_linha(TXT_CAPTION, i18n("Nada por enquanto."), 150, 153, 162, 255);
    txt_desenhar_alpha(t, x, y0, a);
  }
  { float y = y0;
  for (i = 0; i < n; i++) {
    const Aviso *av = &itens[i];
    int f = (i == focoLinha);
    int expande = f && av->tipo == AV_CANAL;
    float rowH = expande ? alturaCanalFoco : AVL_ROW;
    GfxRect row = { x, y, w, rowH - 10.0f };
    const char *acao = NULL;
    // The selected card uses an opaque accent fill; the reduced halo stays behind
    // it and does not leak onto neighboring notices.
    if (f) {
      botao_luz(row, .4f, a);
      gfx_cor(row, 14.0f / row.h, ar, ag, ab, a);
    } else {
      gfx_cor(row, 14.0f / row.h, .062f, .066f, .079f, .92f * a);
    }
    gfx_cor((GfxRect){ x + 20.0f, y + 22.0f, 52.0f, 52.0f }, 0.5f,
            0.12f, 0.13f, 0.15f, a);
    gfx_icone((GfxRect){ x + 32.0f, y + 34.0f, 28.0f, 28.0f }, icone(av->tipo),
              f ? tf / 255.0f : 0.62f, f ? tf / 255.0f : 0.80f,
              f ? tf / 255.0f : 0.96f, a);
    // NEW = a dot in the accent color stuck to the icon, not a pill with a
    // word: the word competed with the title and the dot is the vocabulary
    // the Social tab already uses for "which of them is new".
    if (!av->visto && !f) gfx_cor((GfxRect){ x + 62.0f, y + 18.0f, 14.0f, 14.0f }, 0.5f, ar, ag, ab, a);
    { TxtLinha t = txt_linha_corta(TXT_BODY, av->titulo, f ? tf : 240, f ? tf : 241, f ? tf : 245, 255, w - 116.0f);
      txt_desenhar_alpha(t, x + 92.0f, y + 16.0f, a); }
    if (expande) {
      float h = txt_bloco(TXT_CAPTION, av->texto, 60, 62, 70, x + 92.0f, y + 50.0f, w - 116.0f, 27.0f, a, AVL_LINHAS_CANAL);
      float nova = 50.0f + h + 34.0f;
      if (nova < AVL_ROW) nova = AVL_ROW;
      alturaCanalFoco = nova;
    }
    else if (f) txt_bloco(TXT_CAPTION, av->texto, ts, ts, ts, x + 92.0f, y + 50.0f, w - 116.0f, 27.0f, a, 2);
    else        txt_bloco(TXT_CAPTION, av->texto, 150, 153, 162, x + 92.0f, y + 50.0f, w - 116.0f, 27.0f, a, 2);
    switch (av->tipo) {
      case AV_REC:    acao = i18n("OK abre Salvos"); break;
      case AV_AGENDA:
      case AV_STREAM: acao = i18n("OK abre o título"); break;
      case AV_UPDATE: acao = i18n("OK abre a atualização"); break;
      case AV_CRASH:  acao = envioEstado == 1 ? i18n("Enviando…") : envioEstado == 2 ? i18n("Registro enviado. Obrigado.")
                           : envioEstado == 3 ? i18n("Não foi possível enviar. OK tenta de novo.") : i18n("OK envia o registro"); break;
      default: break;
    }
    if (acao) {
      TxtLinha t = txt_linha(TXT_CAPTION2, acao, f ? ts : 168,
                             f ? ts : 172, f ? ts : 182, 255);
      txt_desenhar_alpha(t, x + 92.0f, y + row.h - 34.0f, a * 0.95f);
    }
    y += rowH;
  } }
  pthread_mutex_unlock(&trava);
}

// OK on a row, for whoever hosts the list (the own panel or the Saved
// tab). Returns 1 when the row asked the host to CLOSE (the action
// opens something else); 0 when the list continues (channel, log sending).
int avisos_lista_ok(int linha) {
  Aviso a;
  int ha = 0;
  pthread_mutex_lock(&trava);
  if (linha >= 0 && linha < n) { a = itens[linha]; ha = 1; }
  pthread_mutex_unlock(&trava);
  if (!ha) return 0;
  switch (a.tipo) {
    case AV_REC:    pediuCodigo = AVISOS_ABRIR_SALVOS; return 1;
    case AV_UPDATE: pediuCodigo = AVISOS_ABRIR_ATUALIZACAO; return 1;
    case AV_AGENDA:
    case AV_STREAM: snprintf(pediuAbrir, sizeof pediuAbrir, "%s", a.alvo); return 1;
    case AV_CRASH:
      if (envioEstado == 0 || envioEstado == 3) {
        envioEstado = 1;
        if (pthread_create(&fioEnvio, NULL, enviarRegistro, NULL) == 0) pthread_detach(fioEnvio);
        else envioEstado = 3;
      }
      return 0;
    default: return 0;
  }
}

// All read: the host calls on close (the own panel and the tab).
void avisos_marcar_lidos(void) {
  int i;
  pthread_mutex_lock(&trava);
  for (i = 0; i < n; i++) { itens[i].visto = 1; marcarVisto(itens[i].id); }
  pthread_mutex_unlock(&trava);
}

void avisos_desenhar(Uint32 agora) {
  float a = anim_clamp(entrada, 0.0f, 1.0f), dx;
  if (toastPendente && !aberto && !cartao) { toastPendente = 0; toastAte = (float)agora + AV_TOAST_MS; }
  if (!cartao) desenharToast(agora);
  if (a < 0.01f) { cartaoDesenhar(); return; }
  dx = (1.0f - a) * 80.0f;
  gfx_cor((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, 0.0f, 0, 0, 0, 0.45f * a);
  // The panel keeps a soft ambient light; the cards and controls adopt
  // the new tonal surface without removing the layer's approved depth.
  { float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
    GfxRect p = { AVP_X + dx, 24.0f, AVP_W, NV_TELA_H - 48.0f };
    gfx_cor(p, 28.0f / AVP_W, 0.055f, 0.058f, 0.068f, 0.94f * a);
    gfx_luz_canto(p, 28.0f / AVP_W, AVP_W * 0.9f, -AVP_W * 0.1f, AVP_W * 0.65f, ar, ag, ab, 0.22f * a); }
  { TxtLinha t = txt_linha(TXT_HEADLINE, i18n("Avisos"), 240, 242, 248, 255);
    txt_desenhar_alpha(t, AVP_X + dx + AVP_MARG, 64.0f, a); }
  txt_bloco(TXT_CAPTION, i18n("Recomendações, estreias, versões novas, avisos de quem faz o app e o que aconteceu com ele."),
            150, 153, 162, AVP_X + dx + AVP_MARG, 118.0f, AVP_W - 2 * AVP_MARG, 28.0f, a, 2);
  gfx_recorte(AVP_X + dx, AVP_TOPO - 8.0f, AVP_W, NV_TELA_H - 80.0f - AVP_TOPO + 8.0f);
  { float areaH = NV_TELA_H - 80.0f - AVP_TOPO;
    float fim = avisos_lista_y(foco, foco) + avisos_lista_altura_linha(foco, foco);
    float alvo = fim > areaH ? fim - areaH : 0.0f;
    rol += (alvo - rol) * 0.25f; }
  avisos_lista_desenhar(AVP_X + dx + AVP_MARG, AVP_TOPO - rol, AVP_W - 2 * AVP_MARG, a, foco);
  gfx_sem_recorte();
  { TxtLinha t = txt_linha_corta(TXT_CAPTION2, i18n("↑ ↓ escolher · OK agir · Voltar fecha e marca tudo como lido"),
                                 140, 144, 154, 255, AVP_W - 2 * AVP_MARG);
    txt_desenhar_alpha(t, AVP_X + dx + AVP_MARG, NV_TELA_H - 62.0f, a * 0.85f); }
  cartaoDesenhar();
}

// --- envio manual (Ajustes) ---------------------------------------------------
int avisos_envio_estado(void) { return envioEstado; }
// Reads nv-log from localStorage into logAtual (main thread; Tizen only).
static void lerLogAtual(void) {
#ifdef __EMSCRIPTEN__
  free(logAtual);
  logAtual = (char *)EM_ASM_PTR({
    try {
      var t = localStorage.getItem('nv-log') || '';
      if (t.length > $0) t = t.slice(t.length - $0);
      var b = new TextEncoder().encode(t);
      var p = _malloc(b.length + 1);
      if (!p) return 0;
      HEAPU8.set(b, p);
      HEAPU8[p + b.length] = 0;
      return p;
    } catch (e) { return 0; }
  }, AV_REGISTRO_MAX);
#endif
}

// AUTOMATIC SEND STEP, from the main loop. With the setting on: once,
// the log of the PREVIOUS session (and that of the session that crashed, when it
// crashed); then this session's every minute. Never two sends at the same time,
// and never on top of a manual send in progress.
void avisos_envio_auto_passo(Uint32 agora) {
  static int anteriorFeito;
  static Uint32 proximo;
  if (!ajustes_envio_auto() || !NV_REC_URL[0] || envioEstado == 1) return;
  if (!anteriorFeito) {
    anteriorFeito = 1;
    proximo = agora + 60000;
    { int tem;
#ifdef __EMSCRIPTEN__
      if (!logAnterior) lerLogAnterior();
      tem = logAnterior && logAnterior[0];
#else
      { FILE *f = fopen(AV_LOG_ANTERIOR, "rb"); tem = f != NULL; if (f) fclose(f); }
#endif
    if (tem) {
      envioEstado = 1;
      if (pthread_create(&fioEnvio, NULL, enviarRegistro, (void *)&AUTO_ANTERIOR) == 0) pthread_detach(fioEnvio);
      else envioEstado = 0;
    } }
    return;
  }
  if (agora < proximo) return;
  // 1 min on Tizen (that is where data is missing); 5 min on LG — the LG log with
  // the player open fills the 200 KB in under a minute (haylereader,
  // 20/09: 200 KB per minute of [video] events).
#ifdef __EMSCRIPTEN__
  // After the first 5 minutes, every 5 also on Tizen: every minute the
  // whole log (up to 200 KB) went up again — 18 sends in 16 minutes from
  // one TV in the 24/09 logs alone, almost all repeating what had already gone.
  proximo = agora + (agora < 300000 ? 60000 : 300000);
#else
  proximo = agora + 300000;
#endif
  lerLogAtual();
  fflush(stdout);
  envioEstado = 1;
  if (pthread_create(&fioEnvio, NULL, enviarRegistro, (void *)&AUTO_ATUAL) == 0) pthread_detach(fioEnvio);
  else envioEstado = 0;
}

void avisos_enviar_registro_atual(void) {
  if (envioEstado == 1) return;
#ifdef __EMSCRIPTEN__
  // Main thread: it is the only one with localStorage. The shell writes nv-log every
  // 10 s, so what goes is the log up to the last write.
  free(logAtual);
  logAtual = (char *)EM_ASM_PTR({
    try {
      var t = localStorage.getItem('nv-log') || '';
      if (t.length > $0) t = t.slice(t.length - $0);
      var b = new TextEncoder().encode(t);
      var p = _malloc(b.length + 1);
      if (!p) return 0;
      HEAPU8.set(b, p);
      HEAPU8[p + b.length] = 0;
      return p;
    } catch (e) { return 0; }
  }, AV_REGISTRO_MAX);
#endif
  fflush(stdout);   // what this thread has already printed goes into the file before reading
  envioEstado = 1;
  if (pthread_create(&fioEnvio, NULL, enviarRegistro, (void *)&ATUAL) == 0) pthread_detach(fioEnvio);
  else envioEstado = 3;
}
