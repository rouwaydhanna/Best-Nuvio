#include "plugins.h"
#include "catalog.h"
#include "discovery.h"
#include "data.h"
#include "jsw.h"
#include "net.h"
#include "live_relay.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#ifndef NV_TMDB_API_KEY
#define NV_TMDB_API_KEY ""
#endif

static PluginRepo repos[PLUGIN_REPO_MAX], remote[PLUGIN_REPO_MAX], local[PLUGIN_REPO_MAX];
static int nRemote,nLocal;
static char fileLocal[150];
static char fileOptions[150];
static int globalActive=1, groupRepos;
static int amount;
static unsigned version;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static int repo_binary(const char *url, const char *kind) {
  const char *p=url;
  if(kind && (!strcasecmp(kind,"EXTERNAL_DEX") || !strcasecmp(kind,"DEX") ||
              !strcasecmp(kind,"CLOUDSTREAM"))) return 1;
  while(p && (p=strchr(p,'.'))!=NULL) {
    if(!strncasecmp(p,".cs3",4) && (!p[4] || p[4]=='?' || p[4]=='#')) return 1;
    p++;
  }
  return 0;
}

static void recombine(void) {
  PluginRepo new_one[PLUGIN_REPO_MAX];
  int n=0,i,j;
  // Those added on this TV have priority even when the account already has
  // 32 lines; an unknown/disabled line doesn't expel them from the list.
  for(i=0;i<nLocal && n<PLUGIN_REPO_MAX;i++) new_one[n++]=local[i];
  for(i=0;i<nRemote;i++) {
    for(j=0;j<n;j++) if(!strcmp(new_one[j].url,remote[i].url)) break;
    if(j<n) {
      if(remote[i].name_str[0]) snprintf(new_one[j].name_str,sizeof new_one[j].name_str,
                                      "%s",remote[i].name_str);
    } else if(n<PLUGIN_REPO_MAX) new_one[n++]=remote[i];
  }
  if(n!=amount || memcmp(repos,new_one,(size_t)n*sizeof *repos)) {
    memcpy(repos,new_one,(size_t)n*sizeof *repos);
    amount=n;
    ++version;
  }
}

void plugins_set_list(const PluginRepo *list, int n) {
  int k = 0, i;
  if (n < 0) n = 0;
  pthread_mutex_lock(&lock);
  for (i = 0; list && i < n && k < PLUGIN_REPO_MAX; ++i) {
    if (strncmp(list[i].url, "https://", 8)) continue;
    remote[k++] = list[i];
  }
  nRemote=k;
  recombine();
  pthread_mutex_unlock(&lock);
}

void plugins_local_profile(const char *owner, int profile) {
  char newFile[sizeof fileLocal], *content, *line, *end_pos;
  char newOptions[sizeof fileOptions];
  int i=0;
  if (!owner || !*owner || profile<1) return;
  // The account identifier is a UUID; any unexpected character becomes an
  // underscore so it doesn't escape the writable folder.
  snprintf(newFile,sizeof newFile,"plugins-local-%.72s-p%d.txt",owner,profile);
  for (i=0;newFile[i];i++)
    if (!(newFile[i]>='a'&&newFile[i]<='z') &&
        !(newFile[i]>='A'&&newFile[i]<='Z') &&
        !(newFile[i]>='0'&&newFile[i]<='9') &&
        newFile[i]!='-' && newFile[i]!='.') newFile[i]='_';
  snprintf(newOptions,sizeof newOptions,"plugins-opcoes-%.72s-p%d.txt",owner,profile);
  for (i=0;newOptions[i];i++)
    if (!(newOptions[i]>='a'&&newOptions[i]<='z') &&
        !(newOptions[i]>='A'&&newOptions[i]<='Z') &&
        !(newOptions[i]>='0'&&newOptions[i]<='9') &&
        newOptions[i]!='-' && newOptions[i]!='.') newOptions[i]='_';
  pthread_mutex_lock(&lock);
  if(!strcmp(fileLocal,newFile)) {pthread_mutex_unlock(&lock);return;}
  snprintf(fileLocal,sizeof fileLocal,"%s",newFile);
  snprintf(fileOptions,sizeof fileOptions,"%s",newOptions);
  nLocal=0;
  globalActive=1; groupRepos=0;
  recombine();
  pthread_mutex_unlock(&lock);
  content=data_read(newOptions);
  if(content) {
    pthread_mutex_lock(&lock);
    if(!strcmp(fileOptions,newOptions)) {
      globalActive=content[0]!='0';
      groupRepos=content[1]=='1';
      ++version;
    }
    pthread_mutex_unlock(&lock);
    free(content);
  }
  content=data_read(newFile);
  if(!content) return;
  for(line=content;*line;line=end_pos+1) {
    PluginRepo item={0};
    end_pos=strchr(line,'\n');
    if(!end_pos) end_pos=line+strlen(line);
    if((size_t)(end_pos-line)<sizeof item.url) {
      memcpy(item.url,line,(size_t)(end_pos-line));
      item.url[end_pos-line]=0;
      if(!strncmp(item.url,"https://",8) && !repo_binary(item.url,NULL)) {
        snprintf(item.name_str,sizeof item.name_str,"Local repository");
        snprintf(item.kind,sizeof item.kind,"NUVIO_JS");
        item.active=1;
        pthread_mutex_lock(&lock);
        if(!strcmp(fileLocal,newFile) && nLocal<PLUGIN_REPO_MAX)
          local[nLocal++]=item;
        pthread_mutex_unlock(&lock);
      }
    }
    if(!*end_pos) break;
  }
  free(content);
  pthread_mutex_lock(&lock);
  recombine();
  pthread_mutex_unlock(&lock);
}

int plugins_add_local(const char *url) {
  char text[PLUGIN_REPO_MAX*768],file[sizeof fileLocal];
  PluginRepo item={0};
  int i,n;
  size_t size2;
  if(!url || strncmp(url,"https://",8) || (size2=strlen(url))>=sizeof item.url ||
     strchr(url,'\n') || strchr(url,'\r') || strchr(url,'\t') ||
     repo_binary(url,NULL)) return 0;
  pthread_mutex_lock(&lock);
  for(i=0;i<nRemote;i++)
    if(!strcmp(remote[i].url,url) && repo_binary(url,remote[i].kind)) {
      pthread_mutex_unlock(&lock); return 0;
    }
  if(!fileLocal[0]) {pthread_mutex_unlock(&lock);return 0;}
  for(i=0;i<nLocal;i++) if(!strcmp(local[i].url,url)) {pthread_mutex_unlock(&lock);return 1;}
  if(nLocal>=PLUGIN_REPO_MAX) {pthread_mutex_unlock(&lock);return 0;}
  snprintf(item.url,sizeof item.url,"%s",url);
  snprintf(item.name_str,sizeof item.name_str,"Local repository");
  snprintf(item.kind,sizeof item.kind,"NUVIO_JS"); item.active=1;
  snprintf(file,sizeof file,"%s",fileLocal);
  n=0;
  for(i=0;i<nLocal;i++) {
    int k=snprintf(text+n,sizeof text-(size_t)n,"%s\n",local[i].url);
    if(k<0 || (size_t)k>=sizeof text-(size_t)n) {
      pthread_mutex_unlock(&lock);return 0;
    }
    n+=k;
  }
  if((size_t)n+size2+2>=sizeof text) {pthread_mutex_unlock(&lock);return 0;}
  memcpy(text+n,url,size2); n+=(int)size2;
  text[n++]='\n'; text[n]=0;
  pthread_mutex_unlock(&lock);
  if(!data_write(file,text)) return 0;
  pthread_mutex_lock(&lock);
  if(strcmp(fileLocal,file)) {pthread_mutex_unlock(&lock);return 0;}
  local[nLocal++]=item;
  recombine();
  pthread_mutex_unlock(&lock);
  return 1;
}

int plugins_eh_local(const char *url) {
  int i,found=0;
  if(!url) return 0;
  pthread_mutex_lock(&lock);
  for(i=0;i<nLocal;i++) if(!strcmp(local[i].url,url)) {found=1;break;}
  pthread_mutex_unlock(&lock);
  return found;
}

int plugins_remove_local(const char *url) {
  char text[PLUGIN_REPO_MAX*768],file[sizeof fileLocal];
  int i,n=0,found=0;
  if(!url) return 0;
  pthread_mutex_lock(&lock);
  if(!fileLocal[0]) {pthread_mutex_unlock(&lock);return 0;}
  snprintf(file,sizeof file,"%s",fileLocal);
  for(i=0;i<nLocal;i++) {
    int k;
    if(!strcmp(local[i].url,url)) {found=1;continue;}
    k=snprintf(text+n,sizeof text-(size_t)n,"%s\n",local[i].url);
    if(k<0 || (size_t)k>=sizeof text-(size_t)n) {
      pthread_mutex_unlock(&lock);return 0;
    }
    n+=k;
  }
  text[n]=0;
  pthread_mutex_unlock(&lock);
  if(!found || !data_write(file,text)) return 0;
  pthread_mutex_lock(&lock);
  if(strcmp(fileLocal,file)) {pthread_mutex_unlock(&lock);return 0;}
  for(i=0;i<nLocal;i++) if(!strcmp(local[i].url,url)) {
    memmove(&local[i],&local[i+1],(size_t)(nLocal-i-1)*sizeof local[0]);
    --nLocal; break;
  }
  recombine();
  pthread_mutex_unlock(&lock);
  return 1;
}

void plugins_forget(void) {
  pthread_mutex_lock(&lock);
  nRemote=nLocal=0; fileLocal[0]=fileOptions[0]=0;
  globalActive=1; groupRepos=0; recombine();
  pthread_mutex_unlock(&lock);
#ifndef __EMSCRIPTEN__
  { char *r=net_post("http://127.0.0.1:2742/clear",1,NULL,"{}"); free(r); }
#endif
}
int plugins_n(void) { int n; pthread_mutex_lock(&lock); n=amount; pthread_mutex_unlock(&lock); return n; }
int plugins_active(void) {
  int i,n=0;
  pthread_mutex_lock(&lock);
  if(globalActive)
    for(i=0;i<amount;i++) if(repos[i].active && !strcmp(repos[i].kind,"NUVIO_JS")) n++;
  pthread_mutex_unlock(&lock);
  return n;
}
int plugins_global_active(void) {
  int v; pthread_mutex_lock(&lock); v=globalActive; pthread_mutex_unlock(&lock); return v;
}
int plugins_grouped(void) {
  int v; pthread_mutex_lock(&lock); v=groupRepos; pthread_mutex_unlock(&lock); return v;
}
static void set_options(int global, int group_up) {
  char file[sizeof fileOptions], text[4];
  pthread_mutex_lock(&lock);
  if(!fileOptions[0] || (globalActive==global && groupRepos==group_up)) {
    pthread_mutex_unlock(&lock); return;
  }
  snprintf(file,sizeof file,"%s",fileOptions);
  snprintf(text,sizeof text,"%d%d\n",global,group_up);
  pthread_mutex_unlock(&lock);
  if(!data_write(file,text)) return;
  pthread_mutex_lock(&lock);
  if(!strcmp(fileOptions,file)) {
    globalActive=global; groupRepos=group_up; ++version;
  }
  pthread_mutex_unlock(&lock);
}
void plugins_set_global(int active) { set_options(!!active,plugins_grouped()); }
void plugins_set_grouping(int grouped) { set_options(plugins_global_active(),!!grouped); }
unsigned plugins_version(void) { unsigned v; pthread_mutex_lock(&lock); v=version; pthread_mutex_unlock(&lock); return v; }
int plugins_copy_list(PluginRepo *dest, int capacity) {
  int n;
  if (!dest || capacity <= 0) return 0;
  pthread_mutex_lock(&lock);
  n=amount < capacity ? amount : capacity;
  memcpy(dest,repos,(size_t)n*sizeof *dest);
  pthread_mutex_unlock(&lock);
  return n;
}

int plugins_query(const char *imdb, const char *kind, Stream **out2) {
#ifdef __EMSCRIPTEN__
  (void)imdb; (void)kind; *out2=NULL; return 0;
#else
  PluginRepo copy[PLUGIN_REPO_MAX];
  int n,i,season=0,episode2=0,idx,series2,group_up;
  long tmdb=0;
  char *reply;
  Stream *found=NULL;
  Jsw w;
  static int started;
  static time_t lastFailure;
  *out2=NULL;
  if (!imdb || strncmp(imdb,"tt",2)) return 0;
  pthread_mutex_lock(&lock);
  n=amount;
  group_up=groupRepos;
  if(!globalActive) n=0;
  memcpy(copy,repos,(size_t)n*sizeof *copy);
  pthread_mutex_unlock(&lock);
  if (!n) return 0;
  if (!started && lastFailure && time(NULL) - lastFailure < 60) return 0;
  series2=kind && !strcmp(kind,"series");
  if (!series2 && (!kind || strcmp(kind,"movie"))) return 0;
  if (strchr(imdb,':')) sscanf(strchr(imdb,':')+1,"%d:%d",&season,&episode2);
  idx=cat_index_by_imdb(imdb);
  if (idx>=0) { const CatItem *item=cat_item(idx); if(item) tmdb=item->tmdb; }
  // The origin search already runs on a thread; the ping only wakes the local
  // service.
  if (!started) {
    char *health=net_download("http://127.0.0.1:2742/health",1);
    started=health && !strcmp(health,"ok"); free(health);
    if (!started) {
      // The packaged app runs without root. On the TV, /usr/bin/luna-send is
      // executable only by root; the public bus uses luna-send-pub. The private
      // command failed silently and the executor never started.
      int attempt, ping=system("/usr/bin/luna-send-pub -n 1 -f luna://com.bestnuvio.app.plugin/ping '{}' >/dev/null 2>&1");
      for(attempt=0;attempt<3 && !started;attempt++) {
        health=net_download("http://127.0.0.1:2742/health",2);
        started=health && !strcmp(health,"ok"); free(health);
      }
      if (!started) {
        printf("[plugins] executor indisponivel (ping=%d)\n",ping);
        fflush(stdout);
        lastFailure = time(NULL);
        return 0;
      }
    }
  }
  jsw_start(&w);
  jsw_obj_ini(&w);
  jsw_cs(&w,"imdb",imdb);
  jsw_ci(&w,"tmdbId",tmdb);
  // The key may come from the account after login; the published package
  // doesn't need to embed it. Without it, titles whose catalog only has IMDb
  // gave zero plugins. The IMDb -> TMDB mapping is necessary for the plugin even
  // when the TMDB enrichment integration is turned off in the settings.
  jsw_cs(&w,"tmdbKey",desc_key_tmdb_fallback());
  jsw_cs(&w,"mediaType",series2?"tv":"movie");
  jsw_cb(&w,"groupByRepository",group_up);
  jsw_ci(&w,"season",season?season:1);
  jsw_ci(&w,"episode",episode2?episode2:1);
  { char ask[120];                     // where its requests go out, when everything goes through Nord
    live_relay_ask(ask,sizeof ask); jsw_cs(&w,"through",ask); }
  jsw_key(&w,"repositories"); jsw_arr_ini(&w);
  for(i=0;i<n;i++) {
    jsw_obj_ini(&w);
    jsw_cs(&w,"url",copy[i].url);
    jsw_cs(&w,"name",copy[i].name_str);
    jsw_cs(&w,"repo_type",copy[i].kind);
    jsw_cb(&w,"enabled",copy[i].active);
    jsw_obj_end(&w);
  }
  jsw_arr_end(&w); jsw_obj_end(&w);
  reply=jsw_text_final(&w) ?
    net_post("http://127.0.0.1:2742/streams",70,
      (const char *const[]){"Content-Type: application/json",NULL},jsw_text_final(&w)) : NULL;
  jsw_free(&w);
  if (!reply) { printf("[plugins] query without reply from the runner\n"); fflush(stdout); started=0; lastFailure=time(NULL); return 0; }
  n=stream_extract(reply,"Plugin",&found);
  free(reply);
  if(n<0) {printf("[plugins] invalid reply from the runner\n"); fflush(stdout);free(found);return 0;}
  printf("[plugins] %d source(s) from %d repo(s)\n",n,plugins_active());
  fflush(stdout);
  *out2=found;
  return n;
#endif
}
