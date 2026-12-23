#include "seekr.h"
#include "data.h"
#include "session.h"
#include "net.h"
#include "js.h"
#include "gfx.h"
#include <SDL.h>
#include <SDL_image.h>
#include <pthread.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <time.h>
#include <math.h>

#define SEEKR_MAX_CUES 2200
#define SEEKR_LIMIT 40
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static unsigned gen;
static char imdbCurrent[64], keyCurrent[80], accountFile[48];
static long tmdbCurrent;
static int seasonCurrent, episodeCurrent, queryDone, prefetchDone, limitAccountCurrent;
static SeekrCue *cues;
static int nCues, cueReady = -1, cueEmProgress = -1, window[SEEKR_PREVIEWS];
static double scale = 1.0;
static SDL_Surface *surfaceReady;
#define SEEKR_CACHE 9
typedef struct { int cue, failed; GLuint tex; unsigned use; Uint32 failedEm; } FrameCache;
static FrameCache framesCache[SEEKR_CACHE];
static unsigned useCacheFrames;
static char *sheetCache;
static long sheetBytes;
static char sheetUrl[768];
static char keyAccountCache[48], useAccountCache[48];
static int keyConfiguredCache=-1, keyPersonalCache, useCache;
static long useDayCache=-1;
static int stateLast=SEEKR_EST_NOTHING;   // what the last sprite request said
int seekr_state(void) { int e; pthread_mutex_lock(&lock); e=stateLast; pthread_mutex_unlock(&lock); return e; }

static void nameAccount(void) {
  const unsigned char *p = (const unsigned char *)session_user();
  unsigned long long h = 1469598103934665603ULL;
  if (!p || !*p) { accountFile[0] = 0; return; }
  for (; *p; p++) { h ^= *p; h *= 1099511628211ULL; }
  snprintf(accountFile, sizeof accountFile, "seekr-%016llx", h);
}
static void nameGiven(char *dst, size_t size, const char *suffix) {
  nameAccount();
  if (accountFile[0]) snprintf(dst, size, "%s-%s.txt", accountFile, suffix);
  else dst[0] = 0;
}
static int keyValid(const char *k) {
  if (!k || strlen(k) != 72 || strncmp(k, "sk_live_", 8)) return 0;
  for (int i=8; i<72; i++) if (!isxdigit((unsigned char)k[i])) return 0;
  return 1;
}
static int imdbValid(const char *id) {
  if (!id || id[0]!='t' || id[1]!='t' || !isdigit((unsigned char)id[2])) return 0;
  for (id+=2; *id && *id!=':'; id++) if (!isdigit((unsigned char)*id)) return 0;
  return 1;
}
static void readKeyPersonal(char *dst, size_t size) {
  char name_str[64], *v;
  dst[0] = 0; nameGiven(name_str, sizeof name_str, "key");
  if (!name_str[0]) return;
  v = data_read(name_str);
  if (v && keyValid(v)) snprintf(dst, size, "%s", v);
  free(v);
}
int seekr_key_integrated(void) { return 0; }
static void updateKeyCache(void) {
  nameAccount();
  if (keyConfiguredCache<0 || strcmp(keyAccountCache,accountFile)) {
    char k[80]; readKeyPersonal(k,sizeof k);
    keyPersonalCache=!!k[0];
    keyConfiguredCache=keyPersonalCache;
    snprintf(keyAccountCache,sizeof keyAccountCache,"%s",accountFile);
    memset(k,0,sizeof k);
  }
}
int seekr_key_configured(void) {
  updateKeyCache();
  return keyConfiguredCache;
}
int seekr_key_personal_configured(void) {
  updateKeyCache();
  return keyPersonalCache;
}
int seekr_set_key(const char *entry) {
  // Typed on a TV keyboard or pasted on a phone: drop spaces and line breaks,
  // lowercase the hex, accept the 64 characters without the sk_live_ in front,
  // and find the key inside what was copied along with it ("Key: sk_live_...").
  char key2[96]; size_t n = 0;
  const char *from = entry ? entry : "";
  for (const char *p = from; *p; p++)
    if (!strncasecmp(p, "sk_live_", 8)) { from = p; break; }
  for (const char *p = from; *p && n + 1 < sizeof key2; p++) {
    if (isspace((unsigned char)*p)) continue;
    if (n >= 72 && !isalnum((unsigned char)*p)) break;   // a quote or a full stop after it
    key2[n++] = *p;
  }
  key2[n] = 0;
  if (n == 64) { memmove(key2 + 8, key2, 65); memcpy(key2, "sk_live_", 8); n = 72; }
  if (n == 72 && !strncasecmp(key2, "sk_live_", 8)) {
    memcpy(key2, "sk_live_", 8);
    for (size_t i = 8; i < n; i++) key2[i] = (char)tolower((unsigned char)key2[i]);
  }
  char name_str[64]; nameGiven(name_str, sizeof name_str, "key");
  if (!name_str[0] || !entry || (*key2 && !keyValid(key2))) return 0;
  int ok;
  if (!*key2) {
    char *prev=data_read(name_str);
    ok=prev ? data_erase(name_str) : 1;
    free(prev);
  } else ok=data_write(name_str,key2);
  if (ok) {
    pthread_mutex_lock(&lock); stateLast=SEEKR_EST_NOTHING; pthread_mutex_unlock(&lock);
    keyPersonalCache=!!*key2;
    memset(key2,0,sizeof key2);
    keyConfiguredCache=keyPersonalCache;
    snprintf(keyAccountCache,sizeof keyAccountCache,"%s",accountFile);
  }
  return ok;
}
static long dayUtc(void) { return (long)(time(NULL) / 86400); }
static int useCurrent(int add) {
  char name_str[64], text[80], *was_read;
  long day = 0, today=dayUtc(); int n = 0;
  nameGiven(name_str, sizeof name_str, "usage");
  if (!name_str[0]) return SEEKR_LIMIT;
  if (!strcmp(useAccountCache,accountFile) && useDayCache==today) n=useCache;
  else {
    was_read = data_read(name_str);
    if (was_read) { sscanf(was_read, "%ld %d", &day, &n); free(was_read); }
    if (day != today || n < 0 || n > SEEKR_LIMIT) n = 0;
    snprintf(useAccountCache,sizeof useAccountCache,"%s",accountFile);
    useDayCache=today; useCache=n;
  }
  if (add) {
    if (n >= SEEKR_LIMIT) return n;
    snprintf(text, sizeof text, "%ld %d\n", today, n+1);
    if (!data_write(name_str, text)) return SEEKR_LIMIT;
    n++; useCache=n;
  }
  return n;
}
int seekr_used_today(void) { return useCurrent(0); }

typedef struct { unsigned gen; char key[80], url[320]; } Query;
static void *run_query(void *arg) {
  Query *q=arg; NetControl ctl={.max_bytes=32768}; NetMeasure med={0};
  char hdr[100]; snprintf(hdr,sizeof hdr,"X-API-Key: %s",q->key);
  const char *cab[]={hdr,NULL};
  char *json=net_download_measured_control(q->url,9,cab,&ctl,&med);
  char vttUrl[768]=""; double sc=1.0;
  if (json && med.status==200) {
    js_text(json,NULL,"vtt_url",vttUrl,sizeof vttUrl);
    sc=js_num(json,NULL,"scale",1.0);
  }
  int status=med.status;
  free(json); memset(hdr,0,sizeof hdr); memset(q->key,0,sizeof q->key);
  SeekrCue *new_ones=NULL; int n=0;
  if (!strncmp(vttUrl,"https://sprites.seekr.tv/",25) && isfinite(sc) && sc>0.01 && sc<100) {
    NetControl cap={.max_bytes=400000}; NetMeasure vm={0};
    char *vtt=net_download_measured_control(vttUrl,9,NULL,&cap,&vm);
    if (vtt && vm.status==200) {
      new_ones=calloc(SEEKR_MAX_CUES,sizeof *new_ones);
      if (new_ones) n=seekr_read_vtt(vtt,new_ones,SEEKR_MAX_CUES);
    }
    free(vtt);
  }
  {
    int est = status==401||status==403 ? SEEKR_EST_REFUSED
            : status==429 ? SEEKR_EST_LIMIT
            : status==200 && n>0 ? SEEKR_EST_OK
            : status==200||status==404 ? SEEKR_EST_NO_PREVIEW
            : SEEKR_EST_NET;
    printf("[seekr] sprites: HTTP %d, %d thumbnails\n", status, n); fflush(stdout);
    pthread_mutex_lock(&lock);
    stateLast=est;
  }
  if (q->gen==gen) {
    free(cues); cues=new_ones; new_ones=NULL; nCues=n; scale=sc;
  }
  pthread_mutex_unlock(&lock);
  free(new_ones); free(q); return NULL;
}
void seekr_prepare(const char *imdb, long tmdb, int t, int e) {
  pthread_mutex_lock(&lock);
  gen++; free(cues); cues=NULL; nCues=0; queryDone=prefetchDone=0;
  cueReady=cueEmProgress=-1; scale=1.0;
  for (int i=0;i<SEEKR_PREVIEWS;i++)window[i]=-1;
  if (surfaceReady) { SDL_FreeSurface(surfaceReady); surfaceReady=NULL; }
  free(sheetCache); sheetCache=NULL; sheetBytes=0; sheetUrl[0]=0;
  snprintf(imdbCurrent,sizeof imdbCurrent,"%s",imdb?imdb:"");
  tmdbCurrent=tmdb; seasonCurrent=t; episodeCurrent=e;
  memset(keyCurrent,0,sizeof keyCurrent);
  readKeyPersonal(keyCurrent,sizeof keyCurrent);
  limitAccountCurrent=0;
  pthread_mutex_unlock(&lock);
  for(int i=0;i<SEEKR_CACHE;i++) {
    if(framesCache[i].tex) {gfx_tex_forget(framesCache[i].tex);glDeleteTextures(1,&framesCache[i].tex);}
    framesCache[i]=(FrameCache){.cue=-1};
  }
  useCacheFrames=0;
}
void seekr_close(void) { seekr_prepare(NULL,0,0,0); }
void seekr_duration(double seconds) {
  if (!isfinite(seconds) || seconds<60 || seconds>86400) return;
  pthread_mutex_lock(&lock);
  if (queryDone || !keyCurrent[0] ||
      (!imdbValid(imdbCurrent) && tmdbCurrent<=0) ||
      (seasonCurrent>0 && episodeCurrent<=0)) {
    pthread_mutex_unlock(&lock); return;
  }
  queryDone=1;
  int limit=limitAccountCurrent;
  Query *q=calloc(1,sizeof *q);
  if (q) { q->gen=gen; snprintf(q->key,sizeof q->key,"%s",keyCurrent); }
  pthread_mutex_unlock(&lock);
  if (!q) return;
  if (limit && useCurrent(0)>=SEEKR_LIMIT) { free(q); return; }
  int ms=(int)round(seconds*1000.0);
  char ids[120];
  if (imdbValid(imdbCurrent)) {
    snprintf(ids,sizeof ids,"%s=%.*s",seasonCurrent>0?"show_imdb_id":"imdb_id",
             (int)strcspn(imdbCurrent,":"),imdbCurrent);
  } else {
    snprintf(ids,sizeof ids,"%s=%ld",seasonCurrent>0?"show_tmdb_id":"tmdb_id",tmdbCurrent);
  }
  snprintf(q->url,sizeof q->url,"https://api.seekr.tv/sprites?%s&duration_ms=%d",ids,ms);
  if (seasonCurrent>0 && episodeCurrent>0) {
    size_t len=strlen(q->url);
    snprintf(q->url+len,sizeof q->url-len,"&season=%d&episode=%d",seasonCurrent,episodeCurrent);
  }
  if (limit && useCurrent(1)>SEEKR_LIMIT) { free(q); return; }
  pthread_t thread;
  if (pthread_create(&thread,NULL,run_query,q)==0) pthread_detach(thread);
  else free(q);
}

typedef struct { unsigned gen; int idx_; SeekrCue cue; } Tile;
static void *downloadTile(void *arg) {
  Tile *q=arg; NetControl cap={.max_bytes=6500000}; NetMeasure med={0}; long n=0;
  char *jpeg=NULL;
  pthread_mutex_lock(&lock);
  if (q->gen==gen && sheetCache && !strcmp(sheetUrl,q->cue.url)) {
    n=sheetBytes; jpeg=malloc((size_t)n);
    if (jpeg) memcpy(jpeg,sheetCache,(size_t)n);
    med.status=jpeg?200:0;
  }
  pthread_mutex_unlock(&lock);
  if (!jpeg) jpeg=net_download_bin_measured_control(q->cue.url,10,NULL,&cap,&n,&med);
  SDL_Surface *cut=NULL;
  if (jpeg && n>0 && n<=6500000 && med.status==200) {
    pthread_mutex_lock(&lock);
    if (q->gen==gen && strcmp(sheetUrl,q->cue.url)) {
      char *copy=malloc((size_t)n);
      if (copy) {
        memcpy(copy,jpeg,(size_t)n);
        free(sheetCache); sheetCache=copy; sheetBytes=n;
        snprintf(sheetUrl,sizeof sheetUrl,"%s",q->cue.url);
      }
    }
    pthread_mutex_unlock(&lock);
    SDL_RWops *rw=SDL_RWFromConstMem(jpeg,(int)n);
    SDL_Surface *sheet=rw?IMG_Load_RW(rw,1):NULL;
    if (sheet && q->cue.x+q->cue.w<=sheet->w && q->cue.y+q->cue.h<=sheet->h) {
      cut=SDL_CreateRGBSurfaceWithFormat(0,q->cue.w,q->cue.h,32,SDL_PIXELFORMAT_ABGR8888);
      if (cut) {
        SDL_Rect src={q->cue.x,q->cue.y,q->cue.w,q->cue.h};
        if (SDL_BlitSurface(sheet,&src,cut,NULL)<0) { SDL_FreeSurface(cut); cut=NULL; }
      }
    }
    if (sheet) SDL_FreeSurface(sheet);
  }
  free(jpeg);
  pthread_mutex_lock(&lock);
  if (q->gen==gen) {
    if (surfaceReady) SDL_FreeSurface(surfaceReady);
    surfaceReady=cut; cut=NULL; cueReady=q->idx_;
  }
  if (q->gen==gen && cueEmProgress==q->idx_) cueEmProgress=-1;
  pthread_mutex_unlock(&lock);
  if (cut) SDL_FreeSurface(cut);
  free(q); return NULL;
}
void seekr_pump(void) {
  SDL_Surface *s=NULL; int i=-1;
  pthread_mutex_lock(&lock);
  if (cueReady>=0) { s=surfaceReady; surfaceReady=NULL; i=cueReady; cueReady=-1; }
  pthread_mutex_unlock(&lock);
  if(i<0)return;
  // Only this thread uses the textures. A worker delivers at most one cut, and
  // the cache keeps the current window before replacing the old frames.
  int slot=-1;
  for(int j=0;j<SEEKR_CACHE;j++)if(framesCache[j].cue==i || framesCache[j].cue<0){slot=j;break;}
  if(slot<0)for(int j=0;j<SEEKR_CACHE;j++) {
    int protected=0;for(int k=0;k<SEEKR_PREVIEWS;k++)if(framesCache[j].cue==window[k])protected=1;
    if(!protected && (slot<0 || framesCache[j].use<framesCache[slot].use))slot=j;
  }
  if(slot<0){if(s)SDL_FreeSurface(s);return;}
  FrameCache *c=&framesCache[slot];
  if(c->tex){gfx_tex_forget(c->tex);glDeleteTextures(1,&c->tex);}
  *c=(FrameCache){.cue=i,.failed=!s,.failedEm=SDL_GetTicks(),.use=++useCacheFrames};
  if(s) {
    glGenTextures(1,&c->tex);glBindTexture(GL_TEXTURE_2D,c->tex);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,s->w,s->h,0,GL_RGBA,GL_UNSIGNED_BYTE,s->pixels);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    gfx_tex_forget(0);SDL_FreeSurface(s);
  }
}
int seekr_track(double seconds,SeekrPreview out2[SEEKR_PREVIEWS]) {
  Tile *q=NULL;int i;
  if(out2)memset(out2,0,sizeof(SeekrPreview)*SEEKR_PREVIEWS);
  pthread_mutex_lock(&lock);
  i=seekr_choose_cue(cues,nCues,seconds/scale);
  for(int k=0;k<SEEKR_PREVIEWS;k++) {
    int idx_=i>=0?i+k-SEEKR_PREVIEWS/2:-1;
    window[k]=idx_>=0 && idx_<nCues?idx_:-1;
    if(window[k]<0 || !out2)continue;
    out2[k]=(SeekrPreview){.valid=1,.seconds=cues[idx_].start*scale,
                           .aspect=(float)cues[idx_].w/cues[idx_].h};
    for(int j=0;j<SEEKR_CACHE;j++)if(framesCache[j].cue==idx_) {
      out2[k].tex=framesCache[j].tex;framesCache[j].use=++useCacheFrames;break;
    }
  }
  if(i>=0 && cueEmProgress<0 && cueReady<0) {
    static const int priority[SEEKR_PREVIEWS]={2,1,3,0,4};
    for(int k=0;k<SEEKR_PREVIEWS;k++) {
      int idx_=window[priority[k]],ready=0;
      if(idx_<0)continue;
      for(int j=0;j<SEEKR_CACHE;j++)if(framesCache[j].cue==idx_) {
        ready=framesCache[j].tex || (framesCache[j].failed && SDL_GetTicks()-framesCache[j].failedEm<15000u);break;
      }
      if(ready)continue;
      q=calloc(1,sizeof *q);
      if(q){q->gen=gen;q->idx_=idx_;q->cue=cues[idx_];cueEmProgress=idx_;}
      break;
    }
  }
  pthread_mutex_unlock(&lock);
  if (q) { pthread_t thread;
    if (pthread_create(&thread,NULL,downloadTile,q)==0) pthread_detach(thread);
    else { pthread_mutex_lock(&lock); if (q->gen==gen) cueEmProgress=-1; pthread_mutex_unlock(&lock); free(q); }
  }
  return i>=0;
}
int seekr_preview(double seconds,GLuint *tex,double *cueSeconds) {
  SeekrPreview track[SEEKR_PREVIEWS];seekr_track(seconds,track);
  SeekrPreview *center=&track[SEEKR_PREVIEWS/2];
  if(!center->tex)return 0;
  if(tex)*tex=center->tex;if(cueSeconds)*cueSeconds=center->seconds;
  return 1;
}
void seekr_prefetch(double seconds) {
  int do_=0;
  pthread_mutex_lock(&lock);
  if (!prefetchDone && nCues>0) { prefetchDone=1; do_=1; }
  pthread_mutex_unlock(&lock);
  if (do_) seekr_preview(seconds,NULL,NULL);
}
