#include "seekr.h"
#include "seekr_pale.h"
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
static int seasonCurrent, episodeCurrent, queryDone, answered, prefetchDone, limitAccountCurrent;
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
// The film's colors, one entry per cue: 0 = not looked at yet, 1 = known, 2 = no luck.
#define SLICES 12        // of a thumbnail, side by side
typedef unsigned char Tint[SLICES][9];
static Tint *tint;
static unsigned char *tinted;
static unsigned tintVersion=1;
// Or all of it, read back from an earlier evening: SEEKR_MOMENTS over the whole film.
static unsigned char kept[SEEKR_MOMENTS][9];
static int keptReady;
// Its pictures came without color (seekr_pale.h), and are given it before they are shown.
static int pale, paleNew;      // paleNew: found out just now, the ones already open are to go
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

// --- the film's colors ----------------------------------------------------------

static unsigned filmHash(const char *id, int t, int e) {
  unsigned h=2166136261u; char k[96];
  snprintf(k,sizeof k,"%s:%d:%d:%d",id,t,e,SEEKR_MOMENTS);    // colors of another size are another file
  for (const char *p=k;*p;p++) { h^=(unsigned char)*p; h*=16777619u; }
  return h ? h : 1u;
}
// Sixteen films or episodes, each in the slot of its number; a newer one takes it over.
static void filmFile(char *dst, size_t size, unsigned h) { snprintf(dst,size,"film-colors-%u.txt",h%16u); }
// The letter behind the colors says how the pictures came, p for pale: a file without one is
// from before that was looked at.
static int filmRead(unsigned h, unsigned char out[][9], int *wasPale) {
  char name_str[48],*v; unsigned was=0; int skip=0,ok=0;
  filmFile(name_str,sizeof name_str,h);
  v=data_read(name_str);
  if (v && sscanf(v,"%u %n",&was,&skip)==1 && was==h && strlen(v+skip)>=SEEKR_MOMENTS*18u) {
    const char *p=v+skip; ok=1;
    for (int i=0;i<SEEKR_MOMENTS*9 && ok;i++) {
      int byte=0;
      for (int k=0;k<2;k++,p++) {
        int d=*p>='0'&&*p<='9' ? *p-'0' : *p>='a'&&*p<='f' ? *p-'a'+10 : -1;
        if (d<0) ok=0;
        byte=byte*16+d;
      }
      if (ok) out[i/9][i%9]=(unsigned char)byte;
    }
    if (*p!='p' && *p!='n') ok=0;
    *wasPale=ok && *p=='p';
  }
  free(v); return ok;
}
static void filmWrite(unsigned h, unsigned char rgb[][9], int isPale) {
  static const char HEX[]="0123456789abcdef";
  char name_str[48],*v=malloc(SEEKR_MOMENTS*18+17),*p;
  if (!v) return;
  p=v+snprintf(v,16,"%u ",h);
  for (int i=0;i<SEEKR_MOMENTS*9;i++) { int c=rgb[i/9][i%9]; *p++=HEX[c>>4]; *p++=HEX[c&15]; }
  *p++=isPale?'p':'n'; *p=0;
  filmFile(name_str,sizeof name_str,h);
  data_write(name_str,v); free(v);
}
// Three bands of one thumbnail, without the black bars a wide film has, in slices a
// sixth of it wide. What is colorful counts for more: a plain average is mud.
static void tintOf(const SDL_Surface *s, const SeekrCue *c, Tint out) {
  for (int k=0;k<SLICES;k++) for (int b=0;b<3;b++) {
    int y0=c->y+c->h*(14+b*24)/100, y1=c->y+c->h*(14+(b+1)*24)/100;
    int mid=c->w*(k*2+1)/(2*SLICES), half=c->w/12+1, x0=mid-half, x1=mid+half;
    unsigned long long sum[3]={0,0,0}, all=0;
    if (x0<0) x0=0;
    if (x1>c->w) x1=c->w;
    for (int y=y0;y<y1;y+=2) {
      const unsigned char *p=(const unsigned char *)s->pixels+y*s->pitch+(c->x+x0)*4;
      for (int x=x0;x<x1;x+=2,p+=8) {
        int hi=p[0]>p[1]?p[0]:p[1], lo=p[0]<p[1]?p[0]:p[1];
        unsigned w;
        if (p[2]>hi) hi=p[2];
        if (p[2]<lo) lo=p[2];
        w=(unsigned)(hi-lo+16); w*=w;
        for (int i=0;i<3;i++) sum[i]+=w*p[i];
        all+=w;
      }
    }
    for (int i=0;i<3;i++) out[k][b*3+i]=(unsigned char)(all?sum[i]/all:0);
  }
}
unsigned seekr_colors_version(void) { unsigned v; pthread_mutex_lock(&lock); v=tintVersion; pthread_mutex_unlock(&lock); return v; }
// Which cue a line belongs to is what seekr_choose_cue says for its second. Every other
// thumbnail is read from right to left: two of the same shot then meet at the same edge.
static int colorsNoLock(double dur, int n, unsigned char (*rgb)[9], unsigned char *known) {
  int got=0, c=0;
  for (int i=0;i<n;i++) {
    double t=(i+.5)/n*dur/scale, from, to, at;
    known[i]=0;
    if (keptReady) { memcpy(rgb[i],kept[(i*2+1)*SEEKR_MOMENTS/(2*n)],9); known[i]=1; got++; continue; }
    if (!tint || nCues<1) continue;
    while (c+1<nCues && fabs(cues[c+1].start-t)<=fabs(cues[c].start-t)) c++;
    if (tinted[c]!=1) continue;
    from=c>0 ? (cues[c-1].start+cues[c].start)*.5 : cues[c].start;
    to=c+1<nCues ? (cues[c].start+cues[c+1].start)*.5 : cues[c].end_pos;
    at=to>from ? (t-from)/(to-from) : .5;
    if (c&1) at=1-at;
    memcpy(rgb[i],tint[c][at<=0 ? 0 : at>=1 ? SLICES-1 : (int)(at*SLICES)],9);
    known[i]=1; got++;
  }
  return got;
}
int seekr_colors(double dur, int n, unsigned char (*rgb)[9], unsigned char *known) {
  int got; pthread_mutex_lock(&lock); got=colorsNoLock(dur,n,rgb,known); pthread_mutex_unlock(&lock); return got;
}
// Waits without outliving its film: 1 = go on.
static int stillThis(unsigned g, int ms) {
  for (;;) {
    int same; pthread_mutex_lock(&lock); same=g==gen; pthread_mutex_unlock(&lock);
    if (!same || ms<=0) return same;
    SDL_Delay(ms>200?200:(Uint32)ms); ms-=200;
  }
}
// One sheet at a time, in the order of the film, with a rest between them: the film
// itself is coming down the same line.
static void walkFilm(unsigned g, double dur, unsigned h) {
  int sheets=0, good=0, isPale;
  PaleCount look={0};
  if (!stillThis(g,2500)) return;
  for (;;) {
    char url[768]; SeekrCue *mine; int total, first=-1; long n=0; char *jpeg=NULL;
    pthread_mutex_lock(&lock);
    if (g!=gen || !cues || !tint) { pthread_mutex_unlock(&lock); return; }
    total=nCues;
    for (int i=0;i<total && first<0;i++) if (!tinted[i]) first=i;
    if (first<0) { pthread_mutex_unlock(&lock); break; }
    snprintf(url,sizeof url,"%s",cues[first].url);
    mine=malloc((size_t)total*sizeof *mine);
    if (mine) memcpy(mine,cues,(size_t)total*sizeof *mine);
    if (sheetCache && !strcmp(sheetUrl,url) && (jpeg=malloc((size_t)sheetBytes))) { n=sheetBytes; memcpy(jpeg,sheetCache,(size_t)n); }
    pthread_mutex_unlock(&lock);
    if (!mine) { free(jpeg); return; }
    if (!jpeg) {
      NetControl cap={.max_bytes=6500000}; NetMeasure med={0};
      jpeg=net_download_bin_measured_control(url,15,NULL,&cap,&n,&med);
      if (jpeg && (med.status!=200 || n<=0 || n>6500000)) { free(jpeg); jpeg=NULL; }
    }
    SDL_Surface *s=NULL;
    if (jpeg) {
      SDL_RWops *rw=SDL_RWFromConstMem(jpeg,(int)n);
      SDL_Surface *raw=rw?IMG_Load_RW(rw,1):NULL;
      if (raw) { s=SDL_ConvertSurfaceFormat(raw,SDL_PIXELFORMAT_ABGR8888,0); SDL_FreeSurface(raw); }
      free(jpeg);
    }
    if (s) pale_count(&look,s->pixels,s->w,s->h,s->pitch);
    Tint *got=calloc((size_t)total,sizeof *got);
    for (int i=0;s && got && i<total;i++)
      if (!strcmp(mine[i].url,url) && mine[i].x>=0 && mine[i].y>=0 && mine[i].x+mine[i].w<=s->w && mine[i].y+mine[i].h<=s->h)
        tintOf(s,&mine[i],got[i]);
    pthread_mutex_lock(&lock);
    if (g==gen && tint && nCues==total) {
      for (int i=0;i<total;i++) if (!strcmp(mine[i].url,url)) {
        tinted[i]=s && got ? 1 : 2;
        if (tinted[i]==1) memcpy(tint[i],got[i],sizeof got[i]);
      }
      tintVersion++;
    }
    pthread_mutex_unlock(&lock);
    sheets++; good+=s!=NULL;
    if (s) SDL_FreeSurface(s);
    free(got); free(mine);
    if (!stillThis(g,700)) return;
  }
  printf("[seekr] film colors: %d of %d sheets\n",good,sheets);
  isPale=good*2>sheets && pale_is(&look);
  printf("[seekr] the pictures %s: %.4f%% near white, color %.2f\n",isPale?"are pale, as HDR without its colors: they get them":"are as they should be",
         look.lit?100.0*look.white/look.lit:0,look.lit?look.color/look.lit:0); fflush(stdout);
  if (isPale) {
    pthread_mutex_lock(&lock);
    if (g==gen && tint) {
      for (int i=0;i<nCues;i++) for (int k=0;k<SLICES*3;k++) pale_fix_color(&tint[i][0][0]+k*3);
      pale=paleNew=1; tintVersion++;
    }
    pthread_mutex_unlock(&lock);
  }
  if (sheets>0 && good==sheets) {
    unsigned char (*all)[9]=calloc(SEEKR_MOMENTS,9), *known=calloc(SEEKR_MOMENTS,1); int got=0;
    if (all && known) {
      pthread_mutex_lock(&lock);
      if (g==gen) got=colorsNoLock(dur,SEEKR_MOMENTS,all,known);
      pthread_mutex_unlock(&lock);
      if (got==SEEKR_MOMENTS) filmWrite(h,all,isPale);
    }
    free(all); free(known);
  }
}

// One question to Seekr: the thumbnails of a film or an episode, malloc'd into *out.
// Returns how many there are, and what the server said in *status.
static int askSprites(const char *url, const char *key, SeekrCue **out, double *sc, int *status) {
  NetControl ctl={.max_bytes=32768}; NetMeasure med={0};
  char hdr[100]; snprintf(hdr,sizeof hdr,"X-API-Key: %s",key);
  const char *cab[]={hdr,NULL};
  char *json=net_download_measured_control(url,9,cab,&ctl,&med);
  char vttUrl[768]=""; int n=0;
  *out=NULL; *sc=1.0; *status=med.status;
  if (json && med.status==200) {
    js_text(json,NULL,"vtt_url",vttUrl,sizeof vttUrl);
    *sc=js_num(json,NULL,"scale",1.0);
  }
  free(json); memset(hdr,0,sizeof hdr);
  if (!strncmp(vttUrl,"https://sprites.seekr.tv/",25) && isfinite(*sc) && *sc>0.01 && *sc<100) {
    NetControl cap={.max_bytes=400000}; NetMeasure vm={0};
    char *vtt=net_download_measured_control(vttUrl,9,NULL,&cap,&vm);
    if (vtt && vm.status==200 && (*out=calloc(SEEKR_MAX_CUES,sizeof **out)))
      n=seekr_read_vtt(vtt,*out,SEEKR_MAX_CUES);
    free(vtt);
  }
  return n;
}
// Where that question goes. `ids` of an episode are the show's.
static void spritesUrl(char *dst, size_t size, const char *imdb, long tmdb, int season, int episode2, double dur) {
  int n;
  if (imdbValid(imdb))
    n=snprintf(dst,size,"https://api.seekr.tv/sprites?%s=%.*s",season>0?"show_imdb_id":"imdb_id",(int)strcspn(imdb,":"),imdb);
  else
    n=snprintf(dst,size,"https://api.seekr.tv/sprites?%s=%ld",season>0?"show_tmdb_id":"tmdb_id",tmdb);
  n+=snprintf(dst+n,size-(size_t)n,"&duration_ms=%d",(int)round(dur*1000.0));
  if (season>0 && episode2>0) snprintf(dst+n,size-(size_t)n,"&season=%d&episode=%d",season,episode2);
}

typedef struct { unsigned gen, film; double dur; char key[80], url[320]; } Query;
static void *run_query(void *arg) {
  Query *q=arg; double sc; int status, n;
  SeekrCue *new_ones=NULL;
  n=askSprites(q->url,q->key,&new_ones,&sc,&status);
  memset(q->key,0,sizeof q->key);
  {
    int est = status==401||status==403 ? SEEKR_EST_REFUSED
            : status==429 ? SEEKR_EST_LIMIT
            : status==200 && n>0 ? SEEKR_EST_OK
            : status==200||status==404 ? SEEKR_EST_NO_PREVIEW
            : SEEKR_EST_NET;
    printf("[seekr] sprites: HTTP %d, %d thumbnails of %dx%d\n", status, n, n?new_ones[0].w:0, n?new_ones[0].h:0); fflush(stdout);
    pthread_mutex_lock(&lock);
    stateLast=est;
  }
  int walk=0;
  if (q->gen==gen) {
    answered=1;
    free(cues); cues=new_ones; new_ones=NULL; nCues=n; scale=sc;
    free(tint); free(tinted); tint=NULL; tinted=NULL;
    if (n>0 && !keptReady) {
      tint=calloc((size_t)n,sizeof *tint); tinted=calloc((size_t)n,1);
      if (!tint || !tinted) { free(tint); free(tinted); tint=NULL; tinted=NULL; }
      walk=tint!=NULL;
    }
  }
  pthread_mutex_unlock(&lock);
  free(new_ones);
  if (walk) walkFilm(q->gen,q->dur,q->film);
  free(q); return NULL;
}
static void forgetFrames(void) {
  for(int i=0;i<SEEKR_CACHE;i++) {
    if(framesCache[i].tex) {gfx_tex_forget(framesCache[i].tex);glDeleteTextures(1,&framesCache[i].tex);}
    framesCache[i]=(FrameCache){.cue=-1};
  }
}
void seekr_prepare(const char *imdb, long tmdb, int t, int e) {
  pthread_mutex_lock(&lock);
  gen++; free(cues); cues=NULL; nCues=0; queryDone=answered=prefetchDone=0;
  cueReady=cueEmProgress=-1; scale=1.0;
  free(tint); free(tinted); tint=NULL; tinted=NULL; keptReady=0; tintVersion++;
  pale=paleNew=0;
  for (int i=0;i<SEEKR_PREVIEWS;i++)window[i]=-1;
  if (surfaceReady) { SDL_FreeSurface(surfaceReady); surfaceReady=NULL; }
  free(sheetCache); sheetCache=NULL; sheetBytes=0; sheetUrl[0]=0;
  snprintf(imdbCurrent,sizeof imdbCurrent,"%s",imdb?imdb:"");
  tmdbCurrent=tmdb; seasonCurrent=t; episodeCurrent=e;
  memset(keyCurrent,0,sizeof keyCurrent);
  readKeyPersonal(keyCurrent,sizeof keyCurrent);
  if (imdb && *imdb) keptReady=filmRead(filmHash(imdb,t,e),kept,&pale);
  limitAccountCurrent=0;
  pthread_mutex_unlock(&lock);
  forgetFrames();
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
  if (q) { q->gen=gen; q->dur=seconds; q->film=filmHash(imdbCurrent,seasonCurrent,episodeCurrent); snprintf(q->key,sizeof q->key,"%s",keyCurrent); }
  pthread_mutex_unlock(&lock);
  if (!q) return;
  if (limit && useCurrent(0)>=SEEKR_LIMIT) { free(q); return; }
  spritesUrl(q->url,sizeof q->url,imdbCurrent,tmdbCurrent,seasonCurrent,episodeCurrent,seconds);
  if (limit && useCurrent(1)>SEEKR_LIMIT) { free(q); return; }
  pthread_t thread;
  if (pthread_create(&thread,NULL,run_query,q)==0) pthread_detach(thread);
  else free(q);
}

typedef struct { unsigned gen; int idx_; SeekrCue cue; } Tile;
// The sheet of one cue as it came down, from the one kept or from the line; free() it.
static char *sheetOf(unsigned g, const char *url, long *n) {
  NetControl cap={.max_bytes=6500000}; NetMeasure med={0}; char *jpeg=NULL;
  *n=0;
  pthread_mutex_lock(&lock);
  if (g==gen && sheetCache && !strcmp(sheetUrl,url) && (jpeg=malloc((size_t)sheetBytes))) {
    *n=sheetBytes; memcpy(jpeg,sheetCache,(size_t)*n);
  }
  pthread_mutex_unlock(&lock);
  if (jpeg) return jpeg;
  jpeg=net_download_bin_measured_control(url,10,NULL,&cap,n,&med);
  if (!jpeg || *n<=0 || *n>6500000 || med.status!=200) { free(jpeg); return NULL; }
  pthread_mutex_lock(&lock);
  if (g==gen && strcmp(sheetUrl,url)) {
    char *copy=malloc((size_t)*n);
    if (copy) {
      memcpy(copy,jpeg,(size_t)*n);
      free(sheetCache); sheetCache=copy; sheetBytes=*n;
      snprintf(sheetUrl,sizeof sheetUrl,"%s",url);
    }
  }
  pthread_mutex_unlock(&lock);
  return jpeg;
}
static SDL_Surface *cutOf(SDL_Surface *sheet, const SeekrCue *c) {
  SDL_Rect src={c->x,c->y,c->w,c->h};
  SDL_Surface *cut;
  if (!sheet || c->x+c->w>sheet->w || c->y+c->h>sheet->h) return NULL;
  cut=SDL_CreateRGBSurfaceWithFormat(0,c->w,c->h,32,SDL_PIXELFORMAT_ABGR8888);
  if (cut && SDL_BlitSurface(sheet,&src,cut,NULL)<0) { SDL_FreeSurface(cut); cut=NULL; }
  return cut;
}
static SDL_Surface *openSheet(const char *jpeg, long n) {
  SDL_RWops *rw=jpeg?SDL_RWFromConstMem(jpeg,(int)n):NULL;
  return rw?IMG_Load_RW(rw,1):NULL;
}
int seekr_may_have_pictures(void) {
  int may;
  pthread_mutex_lock(&lock);
  may=nCues>0 || (!answered && keyCurrent[0] && (imdbValid(imdbCurrent) || tmdbCurrent>0) && !(seasonCurrent>0 && episodeCurrent<=0));
  pthread_mutex_unlock(&lock);
  return may;
}
int seekr_has_pictures(void) { int n; pthread_mutex_lock(&lock); n=nCues; pthread_mutex_unlock(&lock); return n>0; }

// `gen` 0: of another episode than the one that plays, whose sheets seekr.c does not keep.
struct SeekrReel { unsigned gen, title; int n; double scale; SeekrCue *cue; SDL_Surface *sheet; char url[768]; };
unsigned seekr_title(const char *imdb, int season, int episode2) {
  char id[64];
  snprintf(id,sizeof id,"%.*s",imdb?(int)strcspn(imdb,":"):0,imdb?imdb:"");
  return filmHash(id,season,episode2);
}
SeekrReel *seekr_reel(void) {
  SeekrReel *r=calloc(1,sizeof *r);
  if (!r) return NULL;
  pthread_mutex_lock(&lock);
  if (nCues>0 && (r->cue=malloc((size_t)nCues*sizeof *r->cue))) {
    memcpy(r->cue,cues,(size_t)nCues*sizeof *r->cue);
    r->n=nCues; r->scale=scale; r->gen=gen; r->title=seekr_title(imdbCurrent,seasonCurrent,episodeCurrent);
  }
  pthread_mutex_unlock(&lock);
  if (!r->n) { free(r); return NULL; }
  return r;
}
void seekr_reel_rest(SeekrReel *r) { if (r && r->sheet) { SDL_FreeSurface(r->sheet); r->sheet=NULL; } if (r) r->url[0]=0; }
void seekr_reel_close(SeekrReel *r) { if (!r) return; seekr_reel_rest(r); free(r->cue); free(r); }
int seekr_reel_current(const SeekrReel *r) { int same; pthread_mutex_lock(&lock); same=r->gen==gen; pthread_mutex_unlock(&lock); return same; }
unsigned seekr_reel_film(const SeekrReel *r) {
  unsigned h=2166136261u+(unsigned)r->n;
  for (int i=0;i<r->n;i+=r->n>1?r->n-1:1) for (const char *p=r->cue[i].url;*p && *p!='?';p++) { h^=(unsigned char)*p; h*=16777619u; }
  return h ? h : 1u;
}
unsigned seekr_reel_title(const SeekrReel *r) { return r->title; }
int seekr_reel_count(const SeekrReel *r) { return r->n; }
double seekr_reel_second(const SeekrReel *r, int i) { return r->cue[i].start*r->scale; }
int seekr_reel_at(const SeekrReel *r, double seconds) { return seekr_choose_cue(r->cue,r->n,seconds/r->scale); }
int seekr_reel_open(const SeekrReel *r, int i) { return r->sheet && !strcmp(r->url,r->cue[i].url); }
int seekr_reel_together(const SeekrReel *r, int i, int j) { return !strcmp(r->cue[i].url,r->cue[j].url); }
SDL_Surface *seekr_reel_picture(SeekrReel *r, int i) {
  if (!seekr_reel_open(r,i)) {
    long n=0; char *jpeg;
    seekr_reel_rest(r);
    jpeg=sheetOf(r->gen,r->cue[i].url,&n);
    r->sheet=openSheet(jpeg,n); free(jpeg);
    snprintf(r->url,sizeof r->url,"%s",r->cue[i].url);
  }
  SDL_Surface *cut=cutOf(r->sheet,&r->cue[i]);
  if (cut) {
    pthread_mutex_lock(&lock); int fix=pale && r->gen==gen; pthread_mutex_unlock(&lock);
    if (fix) pale_fix(cut->pixels,cut->w,cut->h,cut->pitch);
  }
  return cut;
}

// --- pictures of another episode ------------------------------------------------

struct SeekrAsk { char key[80], url[320]; double dur; unsigned title; };
SeekrAsk *seekr_ask(const char *imdb, long tmdb, int season, int episode2, double dur) {
  SeekrAsk *a;
  if (!isfinite(dur) || dur<60 || dur>86400 || season<1 || episode2<1 || (!imdbValid(imdb) && tmdb<=0)) return NULL;
  if (!(a=calloc(1,sizeof *a))) return NULL;
  readKeyPersonal(a->key,sizeof a->key);
  if (!a->key[0]) { free(a); return NULL; }
  a->dur=dur; a->title=seekr_title(imdb,season,episode2);
  spritesUrl(a->url,sizeof a->url,imdb,tmdb,season,episode2,dur);
  return a;
}
void seekr_ask_drop(SeekrAsk *a) { if (a) { memset(a->key,0,sizeof a->key); free(a); } }
SeekrReel *seekr_reel_ask(SeekrAsk *a) {
  SeekrReel *r=a?calloc(1,sizeof *r):NULL; int status=0;
  if (r) {
    r->n=askSprites(a->url,a->key,&r->cue,&r->scale,&status); r->title=a->title;
    printf("[seekr] the next episode: HTTP %d, %d thumbnails\n",status,r->n); fflush(stdout);
    if (r->n<1) { seekr_reel_close(r); r=NULL; }
  }
  seekr_ask_drop(a);
  return r;
}
// How much there is to see in one thumbnail: how far its light spreads, and less for a
// dark one. A black frame, a title on black and a white fade all come out low.
static double detailOf(const SDL_Surface *s) {
  double sum=0, sq=0, mean; int n=0;
  for (int y=0;y<s->h;y+=4) {
    const unsigned char *p=(const unsigned char *)s->pixels+y*s->pitch;
    for (int x=0;x<s->w;x+=4,p+=16) { double l=.30*p[0]+.59*p[1]+.11*p[2]; sum+=l; sq+=l*l; n++; }
  }
  if (!n) return 0;
  mean=sum/n;
  return sqrt(fmax(0,sq/n-mean*mean))*fmin(1,mean/70);
}
int seekr_ask_pictures(SeekrAsk *a, const double *at, int n,
                       void (*got)(int i, SDL_Surface *picture, void *ctx), void *ctx) {
  SeekrCue *all=NULL; double sc=1; int status=0, total, found=0;
  SDL_Surface *sheet=NULL; char url[768]="";
  if (!a) return 0;
  total=askSprites(a->url,a->key,&all,&sc,&status);
  for (int i=0;i<n && total>0;i++) {
    int here=seekr_choose_cue(all,total,at[i]*a->dur/sc);
    SDL_Surface *best=NULL; double most=-1;
    if (here<0) continue;
    if (strcmp(url,all[here].url)) {
      NetControl cap={.max_bytes=6500000}; NetMeasure med={0}; long bytes=0;
      char *jpeg=net_download_bin_measured_control(all[here].url,10,NULL,&cap,&bytes,&med);
      if (sheet) SDL_FreeSurface(sheet);
      sheet=jpeg && med.status==200 && bytes>0 ? openSheet(jpeg,bytes) : NULL;
      free(jpeg);
      snprintf(url,sizeof url,"%s",all[here].url);
    }
    // Of the neighbours in the same sheet the one with the most to see.
    for (int k=here-2;k<=here+2;k++) {
      SDL_Surface *cut; double d;
      if (k<0 || k>=total || strcmp(all[k].url,url) || !(cut=cutOf(sheet,&all[k]))) continue;
      d=detailOf(cut);
      if (d>most) { if (best) SDL_FreeSurface(best); best=cut; most=d; }
      else SDL_FreeSurface(cut);
    }
    if (best && most<6) { SDL_FreeSurface(best); best=NULL; }
    if (best) { got(i,best,ctx); found++; }
  }
  if (sheet) SDL_FreeSurface(sheet);
  printf("[seekr] another episode: HTTP %d, %d of %d pictures\n",status,found,n); fflush(stdout);
  free(all); seekr_ask_drop(a);
  return found;
}

static void *downloadTile(void *arg) {
  Tile *q=arg; long n=0;
  char *jpeg=sheetOf(q->gen,q->cue.url,&n);
  SDL_Surface *sheet=openSheet(jpeg,n), *cut=cutOf(sheet,&q->cue);
  if (sheet) SDL_FreeSurface(sheet);
  free(jpeg);
  pthread_mutex_lock(&lock); int fixed=pale; pthread_mutex_unlock(&lock);
  if (cut && fixed) pale_fix(cut->pixels,cut->w,cut->h,cut->pitch);
  pthread_mutex_lock(&lock);
  if (q->gen==gen && pale==fixed) {      // else it is asked for again
    if (surfaceReady) SDL_FreeSurface(surfaceReady);
    surfaceReady=cut; cut=NULL; cueReady=q->idx_;
  }
  if (q->gen==gen && cueEmProgress==q->idx_) cueEmProgress=-1;
  pthread_mutex_unlock(&lock);
  if (cut) SDL_FreeSurface(cut);
  free(q); return NULL;
}
void seekr_pump(void) {
  SDL_Surface *s=NULL; int i=-1, again;
  pthread_mutex_lock(&lock);
  again=paleNew; paleNew=0;
  if (again && surfaceReady) { SDL_FreeSurface(surfaceReady); surfaceReady=NULL; }
  if (again) cueReady=-1;
  if (cueReady>=0) { s=surfaceReady; surfaceReady=NULL; i=cueReady; cueReady=-1; }
  pthread_mutex_unlock(&lock);
  if (again) forgetFrames();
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
