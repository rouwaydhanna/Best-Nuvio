#include "subtitle_engine.h"
#include "app_id.h"
#include "subtitle.h"
#include "ass_render.h"
#include "video.h"
#include "net.h"
#include "js.h"
#include "jsw.h"
#include "pgs.h"
#include "imgsub.h"
#include "live_relay.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <SDL2/SDL.h>

#define WINDOW_SECONDS 120.0
#define PREFETCH_SECONDS 30.0
#define BODY_LIMIT (4 * 1024 * 1024)
/* How long the TV stays quiet while the app fetches the track, and how many
 * refusals of the file's host in a row before the app gives up on it. */
#define TV_WAIT_MS 6000u
#define REFUSALS_MAX 4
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
  int failed, permanent, refused;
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
/* The TV draws a track worse than the app: its own letters, and codes such as
 * {\an8} shown as text. So it only gets the track when the app cannot draw it, or
 * is late. waitingSince = the app is being waited for (0 = no wait). */
static Uint32 waitingSince;
static int refusals;
static unsigned documentOwner;
static double windowStart, windowEnd, loadingStart;
static Uint32 failedAt;
// Never 0 (= no failure) and never ahead of the clock: with "|1u" an even tick
// gave the next one, "now - failedAt" wrapped around and the wait of 5 s was over
// before it began.
static Uint32 stamp(void) { Uint32 t = SDL_GetTicks(); return t ? t : 1u; }
static char sourceUrl[4096];
/* Why the app could not draw the embedded track itself (shown in the sheet). */
static char reason[48];
static void giveToTv(const char *why) {
  waitingSince=0;
  if(nativeOwner || imageTrack)return;
  if(!reason[0])snprintf(reason,sizeof reason,"%s",why);
  /* The film player of our own (film_out.h) hands the TV a picture and no letters, so
   * nobody else can draw them: a late track goes on being asked for, and one that never
   * comes is told instead of silently missing. */
  if(video_own()) {
    if(!strcmp(why,"NOT_MKV") || !strcmp(why,"NO_MATCH"))extracting=0;
    if(!extracting) { errorNotice=1;printf("[subtitles] nobody can draw track %d: %s\n",selected,reason); }
    return;
  }
  nativeOwner=1;video_choose_subtitle(selected);
  printf("[subtitles] the TV draws track %d: %s\n",selected,reason);
}

/* The source's request headers (addon proxyHeaders), as a JSON object, so the
 * extractor fetches the file the way the TV does. */
void subtitle_engine_json_headers(Jsw *w,const char *lines) {
  char copy[1024],*saves=NULL,*l;
  jsw_key(w,"headers");jsw_obj_ini(w);
  snprintf(copy,sizeof copy,"%s",lines?lines:"");
  for(l=strtok_r(copy,"\n",&saves);l;l=strtok_r(NULL,"\n",&saves)) {
    char *two=strchr(l,':');
    if(!two||two==l)continue;
    *two=0;two++;while(*two==' '||*two=='\t')two++;
    { size_t n=strlen(two);while(n&&(two[n-1]=='\r'||two[n-1]==' '))two[--n]=0; }
    jsw_cs(w,l,two);
  }
  jsw_obj_end(w);
}
static void freeResult(WindowResult *r) { if (r) { free(r->body); free(r); } }

/* Owner of the PGS frames in imgsub: the selection that asked for them. */
static unsigned imageOwner;
unsigned subtitle_engine_image_owner(void) {
  unsigned g;
  pthread_mutex_lock(&mu); g = imageOwner; pthread_mutex_unlock(&mu);
  return g;
}

typedef struct { unsigned owner; int frames; } PgsDest;
static void storeFrame(double start, PgsFrame *frame, void *u) {
  PgsDest *d = u;
  imgsub_by(d->owner, start, -1.0, frame);
  pgs_frame_free(frame);
  d->frames++;
}
/* The window's .sup, decoded on this fetch thread into imgsub. Each window
 * starts at an epoch start (the service looks back for it), so a fresh decoder
 * per window is right. Returns the decoded frame count, -1 when it was not PGS. */
static int installImageWindow(const char *response, unsigned owner) {
  size_t n;
  unsigned char *sup = js_bytes(response, NULL, "supBase64", &n);
  PgsDest d = { owner, 0 };
  Pgs *dec;
  if (!sup) return strstr(response, "\"supBase64\":\"\"") ? 0 : -1;
  dec = pgs_new();
  if (dec) { pgs_decode_sup(dec, sup, n, storeFrame, &d); pgs_free(dec); }
  free(sup);
  return d.frames;
}
static void ensureService(void) {
#ifdef __arm__
  char *health = net_download("http://127.0.0.1:2742/health", 1);
  if (!health) (void)system("/usr/bin/luna-send-pub -n 1 -f luna://" NV_APP_ID ".plugin/ping '{}' >/dev/null 2>&1");
  free(health);
#endif
}
static void *loadWindow(void *arg) {
  WindowRequest *q = arg;
  WindowResult *r = calloc(1, sizeof *r);
  if (!r) { free(q); return NULL; }
  r->selection=q->selection; r->request=q->request; r->failed=1;
  Jsw w; jsw_start(&w); jsw_obj_ini(&w);
  /* trackNumber first: the service counts trackOrdinal among TEXT tracks
   * only, while the TV's ordinal also counts image tracks before them. */
  { char way[4400]; jsw_cs(&w,"url",live_relay_way(q->url,q->headers,way,sizeof way)?way:""); }
  jsw_ci(&w,"trackOrdinal",q->ordinal);
  if(q->trackNumber>0)jsw_ci(&w,"trackNumber",q->trackNumber);
  jsw_ci(&w,"startSeconds",(long long)q->start);
  jsw_ci(&w,"endSeconds",(long long)(q->start+WINDOW_SECONDS));
  jsw_key(&w,"includeAssBody"); jsw_bool(&w,q->ass);
  subtitle_engine_json_headers(&w,q->headers); jsw_obj_end(&w);
  ensureService();
  int status=0;
  const char *endpoint=getenv(q->pgs?"NUVIO_SUBTITLE_BITMAP_URL":"NUVIO_SUBTITLE_SERVICE_URL");
  if(!endpoint||!*endpoint)endpoint=q->pgs?"http://127.0.0.1:2742/subtitles/bitmap-window":"http://127.0.0.1:2742/subtitles/window";
  char *response=net_post_st(endpoint,60,NULL,jsw_text_final(&w),&status);
  jsw_free(&w);
  if(response && status==200 && q->pgs) {
    /* Frames go straight to imgsub, owned by this selection; a reply that
     * arrives after the track changed is dropped by imgsub (older owner). */
    int frames;
    pthread_mutex_lock(&mu);
    int current=q->selection==selection;
    pthread_mutex_unlock(&mu);
    frames=current?installImageWindow(response,q->selection):0;
    r->start=js_num(response,js_end(response),"windowStartSeconds",q->start);
    r->end=js_num(response,js_end(response),"windowEndSeconds",q->start+WINDOW_SECONDS);
    if(current && frames>=0)imgsub_cover(q->selection,r->end);
    r->body=strdup("pgs");
    r->failed=!r->body || r->end<=r->start || frames<0;
    if(frames<0)snprintf(r->code,sizeof r->code,"BAD_PGS_WINDOW");
    printf("[subtitles] PGS window %.0f..%.0f: %d frames\n",r->start,r->end,frames);
  } else if(response && status==200) {
    const char *end=js_end(response);
    r->body=calloc(1,BODY_LIMIT+1);
    if(r->body) {
      /* Text tracks use the same overlay as external SRT/VTT. Generating an
       * ASS document for every SRT track changed its font metrics and style. */
      if(q->ass)js_text_lines(response,end,"assBody",r->body,BODY_LIMIT+1);
      if(!r->body[0]) js_text_lines(response,end,"body",r->body,BODY_LIMIT+1);
      r->start=js_num(response,end,"windowStartSeconds",q->start);
      r->end=js_num(response,end,"windowEndSeconds",q->start+WINDOW_SECONDS);
      r->failed=r->end<=r->start || !r->body[0];
    }
  } else if(response) {
    char code[64]="";js_text(response,js_end(response),"errorCode",code,sizeof code);
    { int http=(int)js_num(response,js_end(response),"statusCode",0);
      if(http>0)snprintf(r->code,sizeof r->code,"%s %d",code[0]?code:"HTTP_ERROR",http);
      else snprintf(r->code,sizeof r->code,"%s",code[0]?code:"HTTP_ERROR"); }
    /* A host that ignores Range (200) never will; one that refuses may be busy. */
    r->refused=!strcmp(code,"RANGE_UNAVAILABLE");
    r->permanent=(r->refused && js_num(response,js_end(response),"statusCode",0)<300) || !strcmp(code,"TRACK_NOT_FOUND") || !strcmp(code,"INVALID_TRACK");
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
  selected=-1;nativeOwner=loading=extracting=started=errorNotice=imageTrack=refusals=0;
  waitingSince=0;
  pthread_mutex_lock(&mu);imageOwner=0;pthread_mutex_unlock(&mu);
  imgsub_clear();
  windowStart=windowEnd=0;failedAt=0;sourceUrl[0]=0;reason[0]=0;
  subtitle_disable();documentOwner=subtitle_gen();
}
void subtitle_engine_select(int embedded,const char *externalUrl) {subtitle_engine_select_headers(embedded,externalUrl,NULL);}
void subtitle_engine_select_headers(int embedded,const char *externalUrl,const char *headers) {
  subtitle_engine_reset();selected=embedded;ass_render_prewarm();
  if(externalUrl && *externalUrl) { selected=-2;video_choose_subtitle(-1);subtitle_load_headers(externalUrl,headers);return; }
  { const VideoTrack *track=embedded>=0?video_subtitle(embedded):NULL;
    /* PGS: the TV does not list it, so it never draws it either. */
    if(track && !strcmp(track->codec,"S_HDMV/PGS")) {
      imageTrack=1;
      pthread_mutex_lock(&mu);imageOwner=selection;pthread_mutex_unlock(&mu);
    } }
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
  if(embedded>=0) { snprintf(sourceUrl,sizeof sourceUrl,"%s",video_url_current()); extracting=1; }
  if(extracting && !imageTrack) { waitingSince=stamp();video_choose_subtitle(-1);return; }
#endif
  nativeOwner=embedded>=0 && !imageTrack;
  video_choose_subtitle(embedded);
}
static void requestWindow(double time,int ordinal) {
  WindowRequest *q=calloc(1,sizeof *q);if(!q)return;
  pthread_mutex_lock(&mu);q->selection=selection;q->request=++request;pthread_mutex_unlock(&mu);
  q->ordinal=ordinal;q->start=floor(fmax(0,time)/90.0)*90.0;loadingStart=q->start;
  const VideoTrack *track=video_subtitle(selected);
  q->ass=track && (!strcmp(track->codec,"S_TEXT/ASS") || !strcmp(track->codec,"S_TEXT/SSA"));
  q->pgs=track && !strcmp(track->codec,"S_HDMV/PGS");
  q->trackNumber=track?track->numberMkv:0;
  snprintf(q->url,sizeof q->url,"%s",sourceUrl);
  snprintf(q->headers,sizeof q->headers,"%s",video_headers_current());
  pthread_t thread;
  if(pthread_create(&thread,NULL,loadWindow,q)){free(q);failedAt=stamp();return;}
  pthread_detach(thread);loading=1;started=1;
}
void subtitle_engine_tick(double media,int delay) {
  if(selected==-2) {
    if(subtitle_state()==SUB_ERROR && !failedAt){failedAt=stamp();errorNotice=1;}
    subtitle_pump();return;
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
        windowStart=r->start;windowEnd=r->end;failedAt=0;reason[0]=0;refusals=0;
      } else if(subtitle_install_window(r->body,documentOwner)) {
        windowStart=r->start;windowEnd=r->end;failedAt=0;reason[0]=0;refusals=0;waitingSince=0;
        subtitle_pump();
        if(nativeOwner){video_choose_subtitle(-1);nativeOwner=0;}
        printf("[subtitles] official window %.0f..%.0f, media %.3f, selection %u\n",windowStart,windowEnd,media,selection);
      }
    } else {
      /* No notice for an embedded track: when the app is late, and after a
       * permanent failure, the TV's own renderer shows it, so "could
       * not load" would be false (Roro saw it on tracks that played fine). */
      failedAt=stamp();
      if(r->refused && ++refusals>=REFUSALS_MAX)r->permanent=1;
      snprintf(reason,sizeof reason,"%s",r->code);
      printf("[subtitles] embedded window failed: %s%s\n",r->code,r->permanent?" (TV renders it)":"");
      /* An image track has no TV fallback: it stays off and the sheet says why. */
      if(r->permanent && imageTrack)extracting=0;
      else if(r->permanent){extracting=0;subtitle_disable();giveToTv(r->code);}
      /* The film moved past what was fetched and the next part did not come:
       * the TV fills in, and hands back when a window installs. */
      else if(!waitingSince && (time<windowStart || time>=windowEnd))giveToTv(r->code);
    }
    freeResult(r);
  }
  if(waitingSince && SDL_GetTicks()-waitingSince>=TV_WAIT_MS)giveToTv("SLOW");
  int probed=video_mkv_probed(),ordinal=video_subtitle_ordinal_mkv(selected);
  if(ordinal<0) {
    /* Not a Matroska, or not in the file's own list: only the TV knows it. */
    if(probed)giveToTv(probed==2?"NOT_MKV":"NO_MATCH");
    else if(!started)video_probe_mkv_now();
    return;
  }
  const VideoTrack *track=video_subtitle(selected);
  if(!track || (strcmp(track->codec,"S_TEXT/ASS") && strcmp(track->codec,"S_TEXT/SSA") && strcmp(track->codec,"S_TEXT/UTF8") && strcmp(track->codec,"S_TEXT/ASCII") && strcmp(track->codec,"S_TEXT/WEBVTT") && strcmp(track->codec,"S_HDMV/PGS"))) { extracting=0;snprintf(reason,sizeof reason,"%s",track && !strncmp(track->codec,"S_HDMV",6)?"BITMAP":"CODEC");giveToTv(reason);return; }
  if(strncmp(sourceUrl,"http://",7) && strncmp(sourceUrl,"https://",8)){extracting=0;snprintf(reason,sizeof reason,"NOT_HTTP");giveToTv(reason);return;}
  if(loading && (time<loadingStart || time>=loadingStart+WINDOW_SECONDS)) {
    pthread_mutex_lock(&mu);request++;freeResult(result);result=NULL;pthread_mutex_unlock(&mu);
    loading=0;failedAt=0;
  }
  int outside=time<windowStart || time>=windowEnd;
  int approaching=windowEnd>0 && time>=windowEnd-PREFETCH_SECONDS;
  if(!loading && (!started||outside||approaching) && (!failedAt||SDL_GetTicks()-failedAt>=(waitingSince?1500u:5000u)))requestWindow(time,ordinal);
  subtitle_pump();
}
int subtitle_engine_selected(void){return selected;}
int subtitle_engine_native(void){return nativeOwner;}
int subtitle_engine_image(void){return imageTrack;}
int subtitle_engine_loading(void){return loading;}
int subtitle_engine_take_error(void){int e=errorNotice;errorNotice=0;return e;}
const char *subtitle_engine_reason(void){return reason;}
