#include "intro.h"
#include "rede.h"
#include "js.h"
#include <pthread.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

static pthread_mutex_t trava=PTHREAD_MUTEX_INITIALIZER;
static IntroTrecho trechos[8];static int nTrechos;static unsigned geracao;

// THE THREE KEYS THE API RETURNS, and the type of each one. "preview" exists in
// the service and is left out on purpose: it is the NEXT episode's excerpt,
// which this app neither skips nor announces.
static const struct { const char *chave; int tipo; } CHAVES[] = {
  { "intro",   INTRO_ABERTURA },
  { "recap",   INTRO_RESUMO   },
  { "credits", INTRO_CREDITOS },
};

int intro_extrair(const char *j,IntroTrecho *out,int max){
  size_t k;int n=0;
  if(!j||!out||max<1)return 0;
  for(k=0;k<sizeof CHAVES/sizeof CHAVES[0];k++){
    // ARRAY and not object: TheIntroDB returns a LIST per key, because an episode
    // may have more than one segment of the same type. The previous service
    // sent a single object, and that is why the old reader used strstr + js_fim.
    const char *p=js_array(j,NULL,CHAVES[k].chave);
    for(;p&&n<max;p=js_prox(js_fim(p))){
      const char *f=js_fim(p);
      // MILLISECONDS, not seconds — the other format difference. Swapping the
      // units would give a number a thousand times wrong without looking wrong.
      double a=js_num(p,f,"start_ms",-1),b=js_num(p,f,"end_ms",-1);
      // `start_ms: null` means ZERO (the segment starts with the media) and
      // `end_ms: null` means UNTIL THE END. js_num returns the default in both
      // cases, so -1 here is "came null", not "came wrong".
      if(a<0)a=0;
      if(b<0)b=-1000.0;             // "no end" marker, handled below
      if(b>=0&&b<=a)continue;       // trecho invertido ou vazio: descarta
      out[n].inicio=a/1000.0;
      out[n].fim=(b<0)?0.0:b/1000.0;
      out[n].tipo=CHAVES[k].tipo;
      n++;
    }
  }
  return n;
}

typedef struct{char url[256];unsigned g;}Pedido;

static void *baixar(void *u){
  Pedido*p=u;char*j=rede_baixar(p->url,12);IntroTrecho v[8];
  int n=j?intro_extrair(j,v,8):0;
  free(j);
  pthread_mutex_lock(&trava);
  if(p->g==geracao){memcpy(trechos,v,(size_t)n*sizeof *v);nTrechos=n;}
  pthread_mutex_unlock(&trava);
  printf("[intro] %d marcadores\n",n);fflush(stdout);
  free(p);return NULL;
}

void intro_pedir(const char *imdb,int t,int e){
  Pedido*p;pthread_t fio;int nId;
  // MOVIE PASSES. The old guard required season and episode, because the old
  // service required them — it was what left every movie without a marker.
  if(!imdb||strncmp(imdb,"tt",2)){intro_desligar();return;}
  p=calloc(1,sizeof*p);if(!p)return;
  pthread_mutex_lock(&trava);nTrechos=0;p->g=++geracao;pthread_mutex_unlock(&trava);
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
  if(pthread_create(&fio,NULL,baixar,p)==0)pthread_detach(fio);else free(p);
}

void intro_desligar(void){pthread_mutex_lock(&trava);geracao++;nTrechos=0;pthread_mutex_unlock(&trava);}

int intro_ativo(double pos,double*fim,int*tipo){
  int ok=0;pthread_mutex_lock(&trava);
  for(int i=0;i<nTrechos;i++){
    // end ZERO = until the end of the media: it is enough to have passed the start.
    int dentro=trechos[i].fim>0.0
               ? (pos>=trechos[i].inicio&&pos<trechos[i].fim)
               : (pos>=trechos[i].inicio);
    if(dentro){if(fim)*fim=trechos[i].fim;if(tipo)*tipo=trechos[i].tipo;ok=1;break;}
  }
  pthread_mutex_unlock(&trava);return ok;
}

// The credits segment that starts LAST, and not the first in the list (#115):
// the API returns a list per type, and a movie with opening and end credits
// marked put the related panel at the beginning.
double intro_creditos_seg(void){
  double s=0.0;pthread_mutex_lock(&trava);
  for(int i=0;i<nTrechos;i++)
    if(trechos[i].tipo==INTRO_CREDITOS&&trechos[i].inicio>s)s=trechos[i].inicio;
  pthread_mutex_unlock(&trava);return s;
}
