#include "subtitle_engine.h"
#include "app_id.h"
#include "legenda.h"
#include "assrender.h"
#include "video.h"
#include "rede.h"
#include "js.h"
#include "jsw.h"
#include "pgs.h"
#include "imgsub.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <SDL2/SDL.h>

#define WINDOW_SECONDS 120.0
#define PREFETCH_SECONDS 30.0
#define BODY_LIMIT (4 * 1024 * 1024)
typedef struct {
  unsigned selection, request;
  int ordinal, ass, pgs, trackNumber;
  double start;
  char url[4096], headers[1024];
} WindowRequest;
typedef struct {
  unsigned selection, request;
  char *body;
  double start, end;
  int failed, permanent;
  char code[48];
} WindowResult;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static unsigned selection, request;
static WindowResult *result;
/* The following state belongs exclusively to the app thread. */
static int selected = -1, nativeOwner, loading, extracting, started, errorNotice;
/* The selected embedded track is an image track (PGS): windows go to imgsub,
 * not to the text renderer, and the TV never draws it (it does not list it). */
static int imageTrack;
static unsigned documentOwner;
static double windowStart, windowEnd, loadingStart;
static Uint32 failedAt;
static char sourceUrl[4096];
/* Why the app could not draw the embedded track itself (shown in the sheet). */
static char motivo[48];

/* The source's request headers (addon proxyHeaders), as a JSON object, so the
 * extractor fetches the file the way the TV does. */
void subtitle_engine_json_headers(Jsw *w,const char *linhas) {
  char copia[1024],*salva=NULL,*l;
  jsw_chave(w,"headers");jsw_obj_ini(w);
  snprintf(copia,sizeof copia,"%s",linhas?linhas:"");
  for(l=strtok_r(copia,"\n",&salva);l;l=strtok_r(NULL,"\n",&salva)) {
    char *dois=strchr(l,':');
    if(!dois||dois==l)continue;
    *dois=0;dois++;while(*dois==' '||*dois=='\t')dois++;
    { size_t n=strlen(dois);while(n&&(dois[n-1]=='\r'||dois[n-1]==' '))dois[--n]=0; }
    jsw_cs(w,l,dois);
  }
  jsw_obj_fim(w);
}
static void freeResult(WindowResult *r) { if (r) { free(r->body); free(r); } }

/* Owner of the PGS frames in imgsub: the selection that asked for them. */
static unsigned imageOwner;
unsigned subtitle_engine_imagem_dono(void) {
  unsigned g;
  pthread_mutex_lock(&mu); g = imageOwner; pthread_mutex_unlock(&mu);
  return g;
}

static int b64(int c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}
/* Decodes the base64 string value of `"chave":"..."` in `json`, in place of a
 * copy: a PGS window is up to 3 MB of .sup (4 MB of base64). */
static unsigned char *base64Campo(const char *json, const char *chave, size_t *n) {
  char pad[48];
  const char *p, *f;
  unsigned char *out;
  size_t k = 0;
  unsigned acc = 0;
  int bits = 0;
  *n = 0;
  snprintf(pad, sizeof pad, "\"%s\":\"", chave);
  p = strstr(json, pad);
  if (!p) return NULL;
  p += strlen(pad);
  f = strchr(p, '"');
  if (!f) return NULL;
  out = malloc((size_t)(f - p) / 4 * 3 + 4);
  if (!out) return NULL;
  for (; p < f; p++) {
    int v = *p == '\\' ? -2 : b64((unsigned char)*p);
    if (v < 0) continue;   /* '=' padding, escapes: skipped */
    acc = acc << 6 | (unsigned)v; bits += 6;
    if (bits >= 8) { bits -= 8; out[k++] = (unsigned char)(acc >> bits); }
  }
  *n = k;
  return out;
}

typedef struct { unsigned owner; int frames; } PgsDestino;
static void storeFrame(double start, PgsQuadro *frame, void *u) {
  PgsDestino *d = u;
  imgsub_por(d->owner, start, -1.0, frame);
  pgs_quadro_liberar(frame);
  d->frames++;
}
/* The window's .sup, decoded on this fetch thread into imgsub. Each window
 * starts at an epoch start (the service looks back for it), so a fresh decoder
 * per window is right. Returns the decoded frame count, -1 when it was not PGS. */
static int installImageWindow(const char *response, unsigned owner) {
  size_t n;
  unsigned char *sup = base64Campo(response, "supBase64", &n);
  PgsDestino d = { owner, 0 };
  Pgs *dec;
  if (!sup) return strstr(response, "\"supBase64\":\"\"") ? 0 : -1;
  dec = pgs_novo();
  if (dec) { pgs_decodificar_sup(dec, sup, n, storeFrame, &d); pgs_liberar(dec); }
  free(sup);
  return d.frames;
}
static void ensureService(void) {
#ifdef __arm__
  char *health = rede_baixar("http://127.0.0.1:2742/health", 1);
  if (!health) (void)system("/usr/bin/luna-send-pub -n 1 -f luna://" NV_APP_ID ".plugin/ping '{}' >/dev/null 2>&1");
  free(health);
#endif
}
static void *loadWindow(void *arg) {
  WindowRequest *q = arg;
  WindowResult *r = calloc(1, sizeof *r);
  if (!r) { free(q); return NULL; }
  r->selection=q->selection; r->request=q->request; r->failed=1;
  Jsw w; jsw_iniciar(&w); jsw_obj_ini(&w);
  /* trackNumber first: the service counts trackOrdinal among TEXT tracks
   * only, while the TV's ordinal also counts image tracks before them. */
  jsw_cs(&w,"url",q->url); jsw_ci(&w,"trackOrdinal",q->ordinal);
  if(q->trackNumber>0)jsw_ci(&w,"trackNumber",q->trackNumber);
  jsw_ci(&w,"startSeconds",(long long)q->start);
  jsw_ci(&w,"endSeconds",(long long)(q->start+WINDOW_SECONDS));
  jsw_chave(&w,"includeAssBody"); jsw_bool(&w,q->ass);
  subtitle_engine_json_headers(&w,q->headers); jsw_obj_fim(&w);
  ensureService();
  int status=0;
  const char *endpoint=getenv(q->pgs?"NUVIO_SUBTITLE_BITMAP_URL":"NUVIO_SUBTITLE_SERVICE_URL");
  if(!endpoint||!*endpoint)endpoint=q->pgs?"http://127.0.0.1:2742/subtitles/bitmap-window":"http://127.0.0.1:2742/subtitles/window";
  char *response=rede_postar_st(endpoint,60,NULL,jsw_texto_final(&w),&status);
  jsw_livre(&w);
  if(response && status==200 && q->pgs) {
    /* Frames go straight to imgsub, owned by this selection; a reply that
     * arrives after the track changed is dropped by imgsub (older owner). */
    int frames;
    pthread_mutex_lock(&mu);
    int current=q->selection==selection;
    pthread_mutex_unlock(&mu);
    frames=current?installImageWindow(response,q->selection):0;
    r->start=js_num(response,js_fim(response),"windowStartSeconds",q->start);
    r->end=js_num(response,js_fim(response),"windowEndSeconds",q->start+WINDOW_SECONDS);
    if(current && frames>=0)imgsub_cobrir(q->selection,r->end);
    r->body=strdup("pgs");
    r->failed=!r->body || r->end<=r->start || frames<0;
    if(frames<0)snprintf(r->code,sizeof r->code,"BAD_PGS_WINDOW");
    printf("[subtitles] PGS window %.0f..%.0f: %d frames\n",r->start,r->end,frames);
  } else if(response && status==200) {
    const char *end=js_fim(response);
    r->body=calloc(1,BODY_LIMIT+1);
    if(r->body) {
      /* Text tracks use the same overlay as external SRT/VTT. Generating an
       * ASS document for every SRT track changed its font metrics and style. */
      if(q->ass)js_texto_linhas(response,end,"assBody",r->body,BODY_LIMIT+1);
      if(!r->body[0]) js_texto_linhas(response,end,"body",r->body,BODY_LIMIT+1);
      r->start=js_num(response,end,"windowStartSeconds",q->start);
      r->end=js_num(response,end,"windowEndSeconds",q->start+WINDOW_SECONDS);
      r->failed=r->end<=r->start || !r->body[0];
    }
  } else if(response) {
    char code[64]="";js_texto(response,js_fim(response),"errorCode",code,sizeof code);
    { int http=(int)js_num(response,js_fim(response),"statusCode",0);
      if(http>0)snprintf(r->code,sizeof r->code,"%s %d",code[0]?code:"HTTP_ERROR",http);
      else snprintf(r->code,sizeof r->code,"%s",code[0]?code:"HTTP_ERROR"); }
    r->permanent=!strcmp(code,"RANGE_UNAVAILABLE") || !strcmp(code,"TRACK_NOT_FOUND") || !strcmp(code,"INVALID_TRACK");
    fprintf(stderr,"[subtitles] official extractor: %s\n",code);
  }
  if(!response)snprintf(r->code,sizeof r->code,"SERVICE_UNREACHABLE");
  else if(status==200 && r->failed && !r->code[0])snprintf(r->code,sizeof r->code,"EMPTY_WINDOW");
  free(response);
  pthread_mutex_lock(&mu);
  if(q->selection==selection && q->request==request) {
    freeResult(result);result=r;r=NULL;
  }
  pthread_mutex_unlock(&mu);
  freeResult(r);free(q);return NULL;
}
void subtitle_engine_reset(void) {
  pthread_mutex_lock(&mu);selection++;request++;freeResult(result);result=NULL;pthread_mutex_unlock(&mu);
  selected=-1;nativeOwner=loading=extracting=started=errorNotice=imageTrack=0;
  pthread_mutex_lock(&mu);imageOwner=0;pthread_mutex_unlock(&mu);
  imgsub_limpar();
  windowStart=windowEnd=0;failedAt=0;sourceUrl[0]=0;motivo[0]=0;
  legenda_desligar();documentOwner=legenda_geracao();
}
void subtitle_engine_select(int embedded,const char *externalUrl) {subtitle_engine_select_headers(embedded,externalUrl,NULL);}
void subtitle_engine_select_headers(int embedded,const char *externalUrl,const char *headers) {
  subtitle_engine_reset();selected=embedded;assrender_preaquecer();
  video_escolher_legenda(embedded);
  if(externalUrl && *externalUrl) { selected=-2;video_escolher_legenda(-1);legenda_carregar_headers(externalUrl,headers);return; }
  nativeOwner=embedded>=0;
  { const VideoFaixa *track=embedded>=0?video_legenda(embedded):NULL;
    /* PGS: the TV does not list it, so it never draws it either. */
    if(track && !strcmp(track->codec,"S_HDMV/PGS")) {
      imageTrack=1;nativeOwner=0;
      pthread_mutex_lock(&mu);imageOwner=selection;pthread_mutex_unlock(&mu);
    } }
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
  if(embedded>=0) { snprintf(sourceUrl,sizeof sourceUrl,"%s",video_url_atual()); extracting=1; }
#endif
}
static void requestWindow(double time,int ordinal) {
  WindowRequest *q=calloc(1,sizeof *q);if(!q)return;
  pthread_mutex_lock(&mu);q->selection=selection;q->request=++request;pthread_mutex_unlock(&mu);
  q->ordinal=ordinal;q->start=floor(fmax(0,time)/90.0)*90.0;loadingStart=q->start;
  const VideoFaixa *track=video_legenda(selected);
  q->ass=track && (!strcmp(track->codec,"S_TEXT/ASS") || !strcmp(track->codec,"S_TEXT/SSA"));
  q->pgs=track && !strcmp(track->codec,"S_HDMV/PGS");
  q->trackNumber=track?track->numeroMkv:0;
  snprintf(q->url,sizeof q->url,"%s",sourceUrl);
  snprintf(q->headers,sizeof q->headers,"%s",video_cabecalhos_atual());
  pthread_t thread;
  if(pthread_create(&thread,NULL,loadWindow,q)){free(q);failedAt=SDL_GetTicks()|1u;return;}
  pthread_detach(thread);loading=1;started=1;
}
void subtitle_engine_tick(double media,int delay) {
  if(selected==-2) {
    if(legenda_estado()==LEG_ERROR && !failedAt){failedAt=SDL_GetTicks()|1u;errorNotice=1;}
    legenda_bombear();return;
  }
  if(!extracting)return;
  double time=fmax(0,media-delay/1000.0);
  pthread_mutex_lock(&mu);WindowResult *r=result;result=NULL;pthread_mutex_unlock(&mu);
  if(r) {
    loading=0;
    if(!r->failed) {
      /* Installation precedes hiding the platform track. Empty windows remain
       * successful windows: silence never causes renderer toggling. */
      if(imageTrack) {
        windowStart=r->start;windowEnd=r->end;failedAt=0;motivo[0]=0;
      } else if(legenda_instalar_janela(r->body,documentOwner)) {
        windowStart=r->start;windowEnd=r->end;failedAt=0;motivo[0]=0;
        legenda_bombear();
        if(nativeOwner){video_escolher_legenda(-1);nativeOwner=0;}
        printf("[subtitles] official window %.0f..%.0f, media %.3f, selection %u\n",windowStart,windowEnd,media,selection);
      }
    } else {
      /* No notice for an embedded track: until a window installs, and after a
       * permanent failure, the TV's own renderer keeps showing it, so "could
       * not load" would be false (Roro saw it on tracks that played fine). */
      failedAt=SDL_GetTicks()|1u;
      snprintf(motivo,sizeof motivo,"%s",r->code);
      printf("[subtitles] embedded window failed: %s%s\n",r->code,r->permanent?" (TV renders it)":"");
      /* An image track has no TV fallback: it stays off and the sheet says why. */
      if(r->permanent && imageTrack)extracting=0;
      else if(r->permanent){extracting=0;legenda_desligar();video_escolher_legenda(selected);nativeOwner=1;}
    }
    freeResult(r);
  }
  int ordinal=video_legenda_ordinal_mkv(selected);
  if(ordinal<0) { if(!started && video_mkv_sondado()==0)video_sondar_mkv_agora();return; }
  const VideoFaixa *track=video_legenda(selected);
  if(!track || (strcmp(track->codec,"S_TEXT/ASS") && strcmp(track->codec,"S_TEXT/SSA") && strcmp(track->codec,"S_TEXT/UTF8") && strcmp(track->codec,"S_HDMV/PGS"))) { extracting=0;snprintf(motivo,sizeof motivo,"%s",track && !strncmp(track->codec,"S_HDMV",6)?"BITMAP":"CODEC");return; }
  if(strncmp(sourceUrl,"http://",7) && strncmp(sourceUrl,"https://",8)){extracting=0;snprintf(motivo,sizeof motivo,"NOT_HTTP");return;}
  if(loading && (time<loadingStart || time>=loadingStart+WINDOW_SECONDS)) {
    pthread_mutex_lock(&mu);request++;freeResult(result);result=NULL;pthread_mutex_unlock(&mu);
    loading=0;failedAt=0;
  }
  int outside=time<windowStart || time>=windowEnd;
  int approaching=windowEnd>0 && time>=windowEnd-PREFETCH_SECONDS;
  if(!loading && (!started||outside||approaching) && (!failedAt||SDL_GetTicks()-failedAt>=5000u))requestWindow(time,ordinal);
  legenda_bombear();
}
int subtitle_engine_selected(void){return selected;}
int subtitle_engine_native(void){return nativeOwner;}
int subtitle_engine_image(void){return imageTrack;}
int subtitle_engine_loading(void){return loading;}
int subtitle_engine_take_error(void){int e=errorNotice;errorNotice=0;return e;}
const char *subtitle_engine_motivo(void){return motivo;}
