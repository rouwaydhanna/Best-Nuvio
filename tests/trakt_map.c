// Trakt <-> addon episode numbering (src/trakt_map.c): Apothecary Diaries
// style one-season Trakt list against a 3-season addon list. Network and
// credentials are stubbed here. Run: bash tests/trakt_map.sh
#include "trakt_map.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int trakt_headers(const char **c,char*a,size_t n,char*k,size_t m){(void)a;(void)n;(void)k;(void)m;c[0]=NULL;return 1;}
int trakt_headers_public(const char **c,char*k,size_t m){(void)c;(void)k;(void)m;return 0;}
char *net_download_with(const char *u,int s,const char*const*c){(void)u;(void)s;(void)c;
  char *b=malloc(20000);int n=sprintf(b,"[{\"number\":1,\"episodes\":[");
  for(int k=1;k<=60;k++)n+=sprintf(b+n,"%s{\"season\":1,\"number\":%d,\"title\":\"T%d\",\"ids\":{\"trakt\":%d}}",k>1?",":"",k,k,k);
  sprintf(b+n,"]}]");return b;}
int main(){
  char meta[20000];int n=sprintf(meta,"{\"videos\":[");
  for(int s=1;s<=3;s++)for(int e=1;e<=24;e++)n+=sprintf(meta+n,"%s{\"season\":%d,\"episode\":%d,\"title\":\"X%d\"}",(s+e>2)?",":"",s,e,s*100+e);
  sprintf(meta+n,"]}");
  int s,e,ok=1;
  ok&=trakt_map_to_addon("tt1",1,49,meta,&s,&e)&&s==3&&e==1;
  ok&=!trakt_map_to_addon("tt1",1,5,meta,&s,&e);
  ok&=trakt_map_to_trakt("tt1:3:2",3,2,&s,&e)&&s==1&&e==50;
  ok&=!trakt_map_to_trakt("tt1",1,7,&s,&e);
  ok&=!trakt_map_to_trakt("tt2",3,2,&s,&e);
  printf(ok?"PASS\n":"FAIL\n");return !ok;}
