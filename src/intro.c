#include "intro.h"
#include "net.h"
#include "js.h"
#include <pthread.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static IntroSpan spans[8];static int nSpans;static unsigned gen;

// THE THREE KEYS THE API RETURNS, and the type of each one. "preview" exists in
// the service and is left out on purpose: it is the NEXT episode's excerpt,
// which this app neither skips nor announces.
static const struct { const char *key2; int kind; } KEYS[] = {
  { "intro",   INTRO_INTRO },
  { "recap",   INTRO_SUMMARY   },
  { "credits", INTRO_CREDITS },
};

int intro_extract(const char *j,IntroSpan *out,int max){
  size_t k;int n=0;
  if(!j||!out||max<1)return 0;
  for(k=0;k<sizeof KEYS/sizeof KEYS[0];k++){
    // ARRAY and not object: TheIntroDB returns a LIST per key, because an episode
    // may have more than one segment of the same type. The previous service
    // sent a single object, and that is why the old reader used strstr + js_end.
    const char *p=js_array(j,NULL,KEYS[k].key2);
    for(;p&&n<max;p=js_next(js_end(p))){
      const char *f=js_end(p);
      // MILLISECONDS, not seconds — the other format difference. Swapping the
      // units would give a number a thousand times wrong without looking wrong.
      double a=js_num(p,f,"start_ms",-1),b=js_num(p,f,"end_ms",-1);
      // `start_ms: null` means ZERO (the segment starts with the media) and
      // `end_ms: null` means UNTIL THE END. js_num returns the default in both
      // cases, so -1 here is "came null", not "came wrong".
      if(a<0)a=0;
      if(b<0)b=-1000.0;             // "no end" marker, handled below
      if(b>=0&&b<=a)continue;       // inverted or empty span: discard
      out[n].start=a/1000.0;
      out[n].end_pos=(b<0)?0.0:b/1000.0;
      out[n].kind=KEYS[k].kind;
      n++;
    }
  }
  return n;
}

typedef struct{char url[256];unsigned g;}Request;

static void *download(void *u){
  Request*p=u;char*j=net_download(p->url,12);IntroSpan v[8];
  int n=j?intro_extract(j,v,8):0;
  free(j);
  pthread_mutex_lock(&lock);
  if(p->g==gen){memcpy(spans,v,(size_t)n*sizeof *v);nSpans=n;}
  pthread_mutex_unlock(&lock);
  printf("[intro] %d markers\n",n);fflush(stdout);
  free(p);return NULL;
}

void intro_request(const char *imdb,int t,int e){
  Request*p;pthread_t thread;int nId;
  // MOVIE PASSES. The old guard required season and episode, because the old
  // service required them — it was what left every movie without a marker.
  if(!imdb||strncmp(imdb,"tt",2)){intro_disable();return;}
  p=calloc(1,sizeof*p);if(!p)return;
  pthread_mutex_lock(&lock);nSpans=0;p->g=++gen;pthread_mutex_unlock(&lock);
  // The catalog id may come as "tt123:1:2" (series with the episode embedded);
  // the API wants only the imdb part.
  nId=(int)strcspn(imdb,":");
  if(t>0&&e>0)
    snprintf(p->url,sizeof p->url,
             "https://api.theintrodb.org/v3/media?imdb_id=%.*s&season=%d&episode=%d",
             nId,imdb,t,e);
  else
    snprintf(p->url,sizeof p->url,
             "https://api.theintrodb.org/v3/media?imdb_id=%.*s",nId,imdb);
  if(pthread_create(&thread,NULL,download,p)==0)pthread_detach(thread);else free(p);
}

void intro_disable(void){pthread_mutex_lock(&lock);gen++;nSpans=0;pthread_mutex_unlock(&lock);}

int intro_active(double pos,double*end_pos,int*kind){
  int ok=0;pthread_mutex_lock(&lock);
  for(int i=0;i<nSpans;i++){
    // end ZERO = until the end of the media: it is enough to have passed the start.
    int inside=spans[i].end_pos>0.0
               ? (pos>=spans[i].start&&pos<spans[i].end_pos)
               : (pos>=spans[i].start);
    if(inside){if(end_pos)*end_pos=spans[i].end_pos;if(kind)*kind=spans[i].kind;ok=1;break;}
  }
  pthread_mutex_unlock(&lock);return ok;
}

int intro_spans(IntroSpan *out,int max){
  int n;pthread_mutex_lock(&lock);
  n=nSpans<max?nSpans:max;memcpy(out,spans,(size_t)n*sizeof *out);
  pthread_mutex_unlock(&lock);return n;
}
// The credits segment that starts LAST, and not the first in the list (#115):
// the API returns a list per type, and a movie with opening and end credits
// marked put the related panel at the beginning.
double intro_credits_sec(void){
  double s=0.0;pthread_mutex_lock(&lock);
  for(int i=0;i<nSpans;i++)
    if(spans[i].kind==INTRO_CREDITS&&spans[i].start>s)s=spans[i].start;
  pthread_mutex_unlock(&lock);return s;
}
double intro_credits_end(void){
  double s=0.0,end=0.0;pthread_mutex_lock(&lock);
  for(int i=0;i<nSpans;i++)
    if(spans[i].kind==INTRO_CREDITS&&spans[i].start>s){s=spans[i].start;end=spans[i].end_pos;}
  pthread_mutex_unlock(&lock);return end;
}
