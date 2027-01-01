#include "watch_service.h"
#include "trakt_map.h"
#include "resume_engine.h"
#include "progress.h"
#include "dropped.h"
#include "addons.h"
#include "profiles.h"
#include "settings.h"
#include "trakt.h"
#include "simkl.h"
#include "cw_order.h"
#include "series_alias.h"
#include "watched_ep.h"
#include "rewatch.h"
#include "net.h"
#include "js.h"
#include "air_date.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

static pthread_mutex_t snapshotMu=PTHREAD_MUTEX_INITIALIZER;
static CatItem *snapshot;
static int snapshotCount,snapshotProfile,snapshotSource,running,readyProfile,readySource;
static unsigned requested,revision,applied,readyAddons,lastRepo,lastAddons;
static int lastProfile,lastSource;
static unsigned builtWatched,checkedWatched,checkedRow;
static unsigned lastCatalog,lastDropped;
static int cw_cached_identity(int profile,const char *id,CatItem *out) {
  int found=0;pthread_mutex_lock(&snapshotMu);
  if(snapshotProfile==profile)for(int i=0;i<snapshotCount;i++)
    if(!strcmp(snapshot[i].imdb,id)){*out=snapshot[i];found=1;break;}
  pthread_mutex_unlock(&snapshotMu);return found;
}
static void cw_stage(const CatItem *cards,int n,int profile,int source) {
  if(profile!=profiles_active() || source!=settings_cw_source())return;
  CatItem *copy=n>0?malloc((size_t)n*sizeof *copy):NULL;
  if(n>0 && !copy)return;
  if(n>0)memcpy(copy,cards,(size_t)n*sizeof *copy);
  pthread_mutex_lock(&snapshotMu);
  free(snapshot);snapshot=copy;snapshotCount=n;snapshotProfile=profile;snapshotSource=source;revision++;
  pthread_mutex_unlock(&snapshotMu);
}
/* Metadata has no authority over progress, episode coordinates or identity. */
static int cw_metadata(const char *m,const char *type,CatItem *item) {
  const char *end=js_end(m);memset(item,0,sizeof *item);
  if(!js_text_root_em(m,end,"name",item->title_text,sizeof item->title_text))return 0;
  js_text_root_em(m,end,"id",item->imdb,sizeof item->imdb);
  snprintf(item->kind,sizeof item->kind,"%s",type);
  js_text_root_em(m,end,"poster",item->poster,sizeof item->poster);
  js_text_root_em(m,end,"background",item->backdrop,sizeof item->backdrop);
  js_text_root_em(m,end,"logo",item->logo,sizeof item->logo);
  js_text_root_em(m,end,"description",item->synopsis,sizeof item->synopsis);
  js_text_root_em(m,end,"releaseInfo",item->meta,sizeof item->meta);
  item->rating=(int)(js_num(m,end,"imdbRating",0)*10+.5);
  item->tmdb=(long)js_num(m,end,"moviedb_id",0);
  if(!strncmp(item->imdb,"tmdb:",5))item->tmdb=strtol(item->imdb+5,NULL,10);
  if(!strcmp(item->logo,item->poster))item->logo[0]=0;
  snprintf(item->backdropCatalog,sizeof item->backdropCatalog,"%s",item->backdrop);
  series_alias_apply(item);return 1;
}
#define CW_CANDIDATES 64

static int cw_capacity(int profile,int source) {
  int n=(source==AJ_CWF_ACCOUNT || source==AJ_CWF_BOTH)?prog_read_profile(profile,NULL,PROG_MAX):0;
  if(source==AJ_CWF_TRAKT || source==AJ_CWF_BOTH)n+=CW_CANDIDATES;
  if(source==AJ_CWF_SIMKL || source==AJ_CWF_BOTH)n+=CW_CANDIDATES;
  return n>0?n:1;
}

typedef struct { CwState state; CatItem item; int ready, profile, cachedFollowing; } CwCard;

static void cw_project(CwCard *card) {
  const ProgLog *r=&card->state.progress;CatItem *it=&card->item;
  memset(it,0,sizeof *it);
  snprintf(it->imdb,sizeof it->imdb,"%s",r->contentId);snprintf(it->kind,sizeof it->kind,"%s",r->kind);
  snprintf(it->title_text,sizeof it->title_text,"%s",r->title_text[0]?r->title_text:r->contentId);
  snprintf(it->nameEpisode,sizeof it->nameEpisode,"%s",r->nameEpisode);
  snprintf(it->poster,sizeof it->poster,"%s",r->poster);snprintf(it->backdrop,sizeof it->backdrop,"%s",r->backdrop);snprintf(it->logo,sizeof it->logo,"%s",r->logo);
  it->season=r->season;it->episode2=r->episode2;it->posSec=r->posSec;it->durationSec=r->durSec;
  {double fr=prog_fraction(r);it->progress=fr<=0?0:fr<.01?1:(int)(fr*100);}it->resumedMs=r->lastWatchedMs;
  it->resumeFollowing=card->state.following;
  it->resumeManaged=1;
  it->remainingMin=r->durSec>r->posSec?(int)((r->durSec-r->posSec)/60+.5):0;
}
static void cw_apply_metadata(CatItem *item,const CatItem *meta,int preserve) {
  CatItem old=*item;*item=*meta;
  snprintf(item->imdb,sizeof item->imdb,"%s",old.imdb);snprintf(item->kind,sizeof item->kind,"%s",old.kind);
  item->season=old.season;item->episode2=old.episode2;item->progress=old.progress;
  item->resumedMs=old.resumedMs;item->posSec=old.posSec;item->durationSec=old.durationSec;item->remainingMin=old.remainingMin;item->resumeFollowing=old.resumeFollowing;
  item->resumeManaged=1;
  if((preserve&&old.poster[0])||!item->poster[0])snprintf(item->poster,sizeof item->poster,"%s",old.poster);
  if((preserve&&old.backdrop[0])||!item->backdrop[0])snprintf(item->backdrop,sizeof item->backdrop,"%s",old.backdrop);
  if((preserve&&old.logo[0])||!item->logo[0])snprintf(item->logo,sizeof item->logo,"%s",old.logo);
  if(preserve&&old.title_text[0]&&strcmp(old.title_text,old.imdb))snprintf(item->title_text,sizeof item->title_text,"%s",old.title_text);
  snprintf(item->nameEpisode,sizeof item->nameEpisode,"%s",old.nameEpisode);
}
static void cw_cached(CwCard *card) {
  CatItem cached;
  if(cw_cached_identity(card->profile,card->state.progress.contentId,&cached)) {
    cw_apply_metadata(&card->item,&cached,card->state.source2==CW_ACCOUNT);
    const ProgLog *r=&card->state.progress;
    if(card->state.source2==CW_ACCOUNT && !card->state.following && prog_done(r) &&
       cached.resumeFollowing && cached.resumedMs==r->lastWatchedMs) {
      card->item=cached;card->cachedFollowing=1;
    }
  }
}
static int cw_next_episode(CwCard *card,const char *meta) {
  CatItem *item=&card->item;int seed=prog_done(&card->state.progress) && !card->state.following;
  /* A provider "up next" (Trakt history, Simkl next_to_watch) arrives as
   * last-watched + 1, which can name an episode that does not exist: past the
   * end of a season (S2E11 of a 10-episode season) or of the whole show. Like
   * a seed, it is resolved against the real episode list: the first regular
   * episode at or after the suggested one, or no card at all. */
  /* Trakt's next_episode is already Trakt's own answer (and in Trakt's numbering,
   * which the addon's episode list does not share for anime): only Simkl's
   * last+1 suggestion is resolved here. */
  int provided=card->state.following && card->state.source2==CW_SIMKL && card->state.progress.episode2>0;
  int fromS=card->state.progress.season,fromE=card->state.progress.episode2;
  if(provided){seed=1;fromE--;}
  /* Trakt numbers many anime as one long season (Apothecary Diaries S1E49);
   * the addon splits it like TMDB (S3E1). Move the card to the addon's
   * numbering so the label is right and the sources resolve. */
  if(!seed && card->state.source2==CW_TRAKT && item->season>0 && item->episode2>0) {
    int ms,me;
    if(trakt_map_to_addon(item->imdb,item->season,item->episode2,meta,&ms,&me)) {
      item->season=ms;item->episode2=me;item->nameEpisode[0]=0;
    }
  }
  /* WATCHED AGAIN: with everything after it seen too, or only an episode that has not aired
   * left, the next one in order, as the title page has it. While something aired is still
   * unseen, that one, as Trakt has it. */
  long long now=prog_now_ms();int american=air_american(meta);
  int again=seed && !provided && card->state.progress.again && fromS>0 && now-card->state.progress.lastWatchedMs<=REWATCH_MS;
  int nextS=9999,nextE=99999;char nextName[120]="",nextReleased[64]="";
  int bestS=9999,bestE=99999;char bestName[120]="",bestReleased[64]="";
  /* Trakt's answer for these very shows. The map of everything watched (watched_ep) comes
   * later, and before it an older record of the account put the last episode of a show
   * seen in full back as the next one (Blue Planet III S1E6; Roro, 2026-12-25). */
  int source=settings_cw_source(),asked=source==AJ_CWF_BOTH || source==AJ_CWF_TRAKT;
  char fromReleased[64]="";
  const char *p=js_array(meta,js_end(meta),"videos");
  for(;p;p=js_next(js_end(p))) {
    const char *f=js_end(p);int s=(int)js_num(p,f,"season",-1),e=(int)js_num(p,f,"episode",-1);
    if(s<0||e<1)continue;
    if(!seed) {
      if(s==item->season && e==item->episode2) {
        js_text(p,f,"title",item->nameEpisode,sizeof item->nameEpisode);
        if(!item->nameEpisode[0])js_text(p,f,"name",item->nameEpisode,sizeof item->nameEpisode);
        char released[64]="";js_text(p,f,"released",released,sizeof released);
        /* Trakt's up next already carries Trakt's air date (and Trakt's numbering, which the addon may not share). */
        if(released[0] && !(card->state.following && card->state.source2==CW_TRAKT))cwo_mark_premiere(item->imdb,air_ms(released,american));
      }continue;
    }
    if(s==fromS && e==fromE)js_text(p,f,"released",fromReleased,sizeof fromReleased);
    if(s<fromS || (s==fromS && e<=fromE) || s==0)continue;
    if(again && (s<nextS || (s==nextS && e<nextE))) {
      nextS=s;nextE=e;nextName[0]=nextReleased[0]=0;js_text(p,f,"title",nextName,sizeof nextName);if(!nextName[0])js_text(p,f,"name",nextName,sizeof nextName);
      js_text(p,f,"released",nextReleased,sizeof nextReleased);
    }
    if(watched_ep_state(item->imdb,s,e)==1 || (asked && trakt_resume_seen(item->imdb,s,e)))continue;
    if(s<bestS || (s==bestS && e<bestE)) {
      bestS=s;bestE=e;js_text(p,f,"title",bestName,sizeof bestName);if(!bestName[0])js_text(p,f,"name",bestName,sizeof bestName);
      js_text(p,f,"released",bestReleased,sizeof bestReleased);
    }
  }
  if(!seed)return 1;
  if(again && nextS!=9999 && (bestS==9999 || air_ms(bestReleased,american)>now)) {
    bestS=nextS;bestE=nextE;snprintf(bestName,sizeof bestName,"%s",nextName);snprintf(bestReleased,sizeof bestReleased,"%s",nextReleased);
    if(!bestReleased[0])cwo_mark_premiere(item->imdb,CWO_NO_DATA);
  }
  if(bestS==9999)return 0;
  item->season=bestS;item->episode2=bestE;item->posSec=0;item->durationSec=0;item->remainingMin=0;item->progress=0;item->resumeFollowing=1;
  snprintf(item->nameEpisode,sizeof item->nameEpisode,"%s",bestName);
  if(bestReleased[0]) {
    long long airs=air_ms(bestReleased,american);
    /* Out together with the one just watched, whatever the hour says. */
    if(airs>now && fromReleased[0] && cwo_same_release(air_ms(fromReleased,american),airs))airs=item->resumedMs;
    cwo_mark_premiere(item->imdb,airs);
  }
  return 1;
}
static void cw_enrich(CwCard *card) {
  if(!card->ready)return;
  cw_cached(card);
  char encoded[256],url[1024];size_t used=0;
  for(const unsigned char *p=(const unsigned char*)card->state.progress.contentId;*p && used+4<sizeof encoded;p++) {
    if(isalnum(*p)||*p=='-'||*p=='_'||*p=='.')encoded[used++]=(char)*p;
    else {snprintf(encoded+used,4,"%%%02X",*p);used+=3;}
  }encoded[used]=0;
  int found=0;
  for(int i=0;i<addons_n() && !found;i++) {
    if(profiles_active()!=card->profile || addons_profile_da_list()!=card->profile)return;
    if(!addons_meta_takes(i,card->item.kind,card->state.progress.contentId))continue;
    snprintf(url,sizeof url,"%s/meta/%s/%s.json",addons_base(i),card->item.kind,encoded);
    char *body=net_download(url,4);if(!body)continue;
    const char *key=strstr(body,"\"meta\"");
    const char *m=key?strchr(key,'{'):NULL;
    if(m) {
      char identity[128]="";js_text_root_em(m,js_end(m),"id",identity,sizeof identity);
      if(!identity[0] || !strcmp(identity,card->state.progress.contentId)) {
        CatItem *metadata=malloc(sizeof *metadata);
        if(metadata && cw_metadata(m,card->item.kind,metadata)) {cw_apply_metadata(&card->item,metadata,card->state.source2==CW_ACCOUNT&&!identity[0]);found=1;card->ready=cw_next_episode(card,m);}
        free(metadata);
      }
    }
    free(body);
  }
  if(!found && prog_done(&card->state.progress) && !card->state.following && !card->cachedFollowing)card->ready=0;
  /* An unconfirmed provider "up next" stays out, as the old Trakt decoration did. */
  if(!found && card->state.following && card->state.source2==CW_SIMKL)card->ready=0;
  if(card->ready && card->state.source2==CW_ACCOUNT && card->profile==profiles_active()) {
    ProgLog metadata=card->state.progress;
    snprintf(metadata.title_text,sizeof metadata.title_text,"%s",card->item.title_text);snprintf(metadata.poster,sizeof metadata.poster,"%s",card->item.poster);
    snprintf(metadata.backdrop,sizeof metadata.backdrop,"%s",card->item.backdrop);snprintf(metadata.logo,sizeof metadata.logo,"%s",card->item.logo);
    if(!card->item.resumeFollowing)snprintf(metadata.nameEpisode,sizeof metadata.nameEpisode,"%s",card->item.nameEpisode);
    prog_enrich(&metadata);
  }
}
typedef struct { CwCard *cards; int n,next; pthread_mutex_t mu; } CwEnrichment;
/* Given up on (dropped.h), whatever source still has it. */
static int cw_given_up(const CatItem *it) { return !strcmp(it->kind,"series") && dropped_has(it->imdb); }
static void *cw_enrichment_worker(void *arg) {
  CwEnrichment *job=arg;
  for(;;) {pthread_mutex_lock(&job->mu);int i=job->next++;pthread_mutex_unlock(&job->mu);if(i>=job->n)break;cw_enrich(&job->cards[i]);}
  return NULL;
}
/* The show went on elsewhere after this TV played that episode: what Trakt says of it is
 * newer, and with no next episode there it is finished. */
static int cw_moved_on(const ProgLog *r) { return trakt_resume_last_ms(r->contentId)>r->lastWatchedMs+2*60*1000; }
int cw_service_build(CatItem *out,int max,unsigned char *localized) {
  if(!out || max<1)return 0;
  int profile=profiles_active(),source=settings_cw_source();unsigned revision=prog_revision();
  ProgLog *records=calloc(PROG_MAX,sizeof *records);CwState *states=calloc(PROG_MAX+128,sizeof *states);
  CatItem *provider=calloc(CW_CANDIDATES,sizeof *provider);
  if(!records||!states||!provider){free(records);free(states);free(provider);return 0;}
  int n=0;
  if(source==AJ_CWF_BOTH || source==AJ_CWF_ACCOUNT) {
    int nr=prog_read_profile(profile,records,PROG_MAX);
    for(int i=0;i<nr;i++) {states[n].progress=records[i];states[n++].source2=CW_ACCOUNT;}
  }
  for(int which=1;which<=2;which++) {
    if(which==1 && source!=AJ_CWF_BOTH && source!=AJ_CWF_TRAKT)continue;
    if(which==2 && source!=AJ_CWF_BOTH && source!=AJ_CWF_SIMKL)continue;
    int nr=which==1?trakt_resume(provider,CW_CANDIDATES):simkl_resume(provider,CW_CANDIDATES);
    for(int i=0;i<nr;i++) {
      CatItem *it=&provider[i];CwState *state=&states[n++];ProgLog *r=&state->progress;r->profile=profile;r->percent=it->progress;
      int s=it->season,e=it->episode2;prog_content_id(r->contentId,sizeof r->contentId,it->imdb,&s,&e);
      r->season=s;r->episode2=e;r->posSec=it->posSec;r->durSec=it->durationSec;r->lastWatchedMs=it->resumedMs;
      snprintf(r->kind,sizeof r->kind,"%s",it->kind);snprintf(r->title_text,sizeof r->title_text,"%s",it->title_text);
      snprintf(r->poster,sizeof r->poster,"%s",it->poster);snprintf(r->backdrop,sizeof r->backdrop,"%s",it->backdrop);snprintf(r->logo,sizeof r->logo,"%s",it->logo);
      snprintf(r->nameEpisode,sizeof r->nameEpisode,"%s",it->nameEpisode);prog_key(r->key2,sizeof r->key2,r->contentId,s,e);
      state->source2=which;state->following=which==1?trakt_e_a_follow(it->imdb):simkl_e_a_follow(it->imdb);
      if(state->following)cwo_mark_premiere(r->contentId,cwo_premiere(it->imdb));
    }
  }
  /* WHAT THIS TV JUST PLAYED, over the provider's snapshot. The player saves
   * local progress at once, while the Trakt pause/stop goes out on its own
   * thread and Trakt can take a moment to list it; the official app applies
   * local progress optimistically for the same reason. Only for titles the
   * provider already has in the row, and only when the local record is newer,
   * so old progress from the Nuvio account never mixes in. A finished local
   * episode becomes a seed and moves the card on to the next episode. A show
   * watched AGAIN enters by itself: seen in full, Trakt may not list it. */
  if(source==AJ_CWF_TRAKT || source==AJ_CWF_SIMKL) {
    int np=n,nr=prog_read_profile(profile,records,PROG_MAX);
    for(int i=0;i<nr && n<PROG_MAX+128;i++) {
      const ProgLog *r=&records[i];int newer=0,listed=0;
      for(int j=0;j<np;j++) {
        const ProgLog *q=&states[j].progress;
        if(!strcmp(q->contentId,r->contentId) && !strcmp(q->kind,r->kind)){listed=1;newer=r->lastWatchedMs>q->lastWatchedMs;if(!newer)break;}
      }
      if(!listed && r->again && prog_done(r) && !cw_moved_on(r)) {
        /* The newest of the title only (they come newest first). */
        newer=1;for(int j=0;j<i;j++)if(!strcmp(records[j].contentId,r->contentId)){newer=0;break;}
      }
      /* Unfinished, it counts as the provider's own record (in progress at any
       * position, like Trakt lists a few-second start): with the 2% account
       * floor, a few seconds watched here hid the episode Trakt shows first.
       * Finished, it stays a local seed that moves the card to the next episode. */
      if(newer){states[n].progress=*r;states[n++].source2=prog_done(r)?CW_ACCOUNT:source==AJ_CWF_TRAKT?CW_TRAKT:CW_SIMKL;}
    }
    if(n>np)printf("[watch service] %d local record(s) newer than the provider\n",n-np);
  }
  for(int i=0;i<n;i++)if(states[i].source2==CW_ACCOUNT && states[i].progress.again && cw_moved_on(&states[i].progress))states[i].progress.again=0;
  int *selected=calloc(n?n:1,sizeof *selected);
  if(!selected){free(records);free(states);free(provider);return 0;}
  int nc=cw_select(states,n,selected,n),k=0;
  CwCard *cards=calloc(nc?nc:1,sizeof *cards);
  if(!cards){free(selected);free(records);free(states);free(provider);return 0;}
  for(int i=0;i<nc;i++) {
    cards[i].state=states[selected[i]];cards[i].profile=profile;cards[i].ready=1;cw_project(&cards[i]);cw_cached(&cards[i]);
    if(cw_given_up(&cards[i].item)){cards[i].ready=0;continue;}
    int unverified=cards[i].state.following && cards[i].state.source2==CW_SIMKL;
    if(!localized && k<max && !unverified && (cw_state_visible(&cards[i].state) || cards[i].cachedFollowing) && !prog_removed_wins(cards[i].item.imdb,cards[i].item.resumedMs))out[k++]=cards[i].item;
  }
  if(!localized && profile==profiles_active() && revision==prog_revision() && source==settings_cw_source())cw_stage(out,k,profile,source);
  free(selected);free(records);free(states);free(provider);
  CwEnrichment job={.cards=cards,.n=nc,.mu=PTHREAD_MUTEX_INITIALIZER};pthread_t threads[3];int nt=0;
  for(int i=0;i<3 && i<nc;i++)if(!pthread_create(&threads[nt],NULL,cw_enrichment_worker,&job))nt++;
  cw_enrichment_worker(&job);for(int i=0;i<nt;i++)pthread_join(threads[i],NULL);pthread_mutex_destroy(&job.mu);
  CwoItem *ordering=calloc(nc?nc:1,sizeof *ordering);
  int *permutation=calloc(nc?nc:1,sizeof *permutation);
  const char **future=calloc(nc?nc:1,sizeof *future);int nf=0,valid=0;
  if(!ordering||!permutation||!future){free(ordering);free(permutation);free(future);free(cards);return 0;}
  long long now=prog_now_ms();
  for(int i=0;i<nc;i++) {
    if(!cards[i].ready || cw_given_up(&cards[i].item) || prog_removed_wins(cards[i].item.imdb,cards[i].item.resumedMs))continue;
    CwoItem order={cards[i].item.resumeFollowing,cwo_premiere(cards[i].item.imdb)};
    if(!settings_cw_show_not_shown() && cwo_future(&order,now))continue;
    if(valid!=i)cards[valid]=cards[i];ordering[valid++]=order;
  }
  int main_=cwo_sort(ordering,valid,settings_cw_order(),now,permutation),mp,mf;
  cwo_cut(main_,valid-main_,max,&mp,&mf);k=0;
  for(int i=0;i<mp+mf;i++) {
    int at=i<mp?permutation[i]:permutation[main_+i-mp];out[k]=cards[at].item;if(localized)localized[k]=1;
    if(cwo_future(&ordering[at],now))future[nf++]=out[k].imdb;k++;
  }
  cwo_publish_future(future,nf);
  free(ordering);free(permutation);free(future);free(cards);
  if(profile!=profiles_active() || revision!=prog_revision() || source!=settings_cw_source())return -1;
  printf("[watch service] profile %d: %d states, %d identities, %d cards%s\n",profile,n,nc,k,
         (source==AJ_CWF_BOTH||source==AJ_CWF_TRAKT) && !trakt_active()?" (Trakt not linked on this TV)":"");
  return k;
}

static void *refreshWorker(void *unused) {
  (void)unused;
  for(;;) {
    pthread_mutex_lock(&snapshotMu);unsigned captured=requested;pthread_mutex_unlock(&snapshotMu);
    int profile=profiles_active(),source=settings_cw_source();unsigned addonsVersion=addons_version(),repoVersion=prog_revision(),watched=watched_ep_revision();
    int capacity=cw_capacity(profile,source);
    CatItem *cards=calloc((size_t)capacity,sizeof *cards);
    if(!cards){pthread_mutex_lock(&snapshotMu);running=0;pthread_mutex_unlock(&snapshotMu);return NULL;}
    int n=cw_service_build(cards,capacity,NULL);
    pthread_mutex_lock(&snapshotMu);
    int current=captured==requested && repoVersion==prog_revision() && profile==profiles_active() && addonsVersion==addons_version() && source==settings_cw_source();
    if(n>=0 && current) {
      free(snapshot);snapshot=cards;cards=NULL;snapshotCount=n;snapshotProfile=profile;snapshotSource=source;
      readyProfile=profile;readySource=source;readyAddons=addonsVersion;builtWatched=watched;revision++;
    }
    free(cards);
    if(!current || n<0){pthread_mutex_unlock(&snapshotMu);continue;}
    running=0;pthread_mutex_unlock(&snapshotMu);break;
  }
  return NULL;
}
void cw_service_refresh(void) {
  pthread_mutex_lock(&snapshotMu);requested++;
  if(!running){pthread_t thread;running=1;if(pthread_create(&thread,NULL,refreshWorker,NULL))running=0;else pthread_detach(thread);}
  pthread_mutex_unlock(&snapshotMu);
}
int cw_service_ready(int profile,unsigned version) {
  pthread_mutex_lock(&snapshotMu);int ready=readyProfile==profile && readySource==settings_cw_source() && readyAddons==version;pthread_mutex_unlock(&snapshotMu);return ready;
}
int cw_service_snapshot(CatItem *out,int max) {
  pthread_mutex_lock(&snapshotMu);int n=snapshotProfile==profiles_active() && snapshotSource==settings_cw_source()?snapshotCount:0;
  if(out){if(n>max)n=max;if(n>0)memcpy(out,snapshot,(size_t)n*sizeof *out);}pthread_mutex_unlock(&snapshotMu);return n;
}
/* Does the row have a next episode that turned out to have been watched since the row was
 * built? What was watched elsewhere arrives on its own, often after the row. Once per
 * change: a show being watched again keeps such a card on purpose. */
static int nextWasWatched(void) {
  int found=0;unsigned watched=watched_ep_revision();
  pthread_mutex_lock(&snapshotMu);
  if(!running && builtWatched!=watched && (checkedWatched!=watched || checkedRow!=revision)) {
    checkedWatched=watched;checkedRow=revision;
    for(int i=0;i<snapshotCount && !found;i++)
      found=snapshot[i].resumeFollowing && watched_ep_state(snapshot[i].imdb,snapshot[i].season,snapshot[i].episode2)==1;
  }
  pthread_mutex_unlock(&snapshotMu);return found;
}
void cw_service_pump(int canPublish) {
  int profile=profiles_active(),source=settings_cw_source();unsigned repo=prog_revision(),addonsVersion=addons_version(),given=dropped_revision();
  if(profile!=lastProfile || source!=lastSource || repo!=lastRepo || addonsVersion!=lastAddons || given!=lastDropped) {
    lastDropped=given;lastProfile=profile;lastSource=source;lastRepo=repo;lastAddons=addonsVersion;cw_service_refresh();
  }
  if(nextWasWatched())cw_service_refresh();
  if(!canPublish || profiles_needs_choose())return;
  pthread_mutex_lock(&snapshotMu);
  unsigned see=revision;int current=snapshotProfile==profile && snapshotSource==source;
  int needs=current && (applied!=see || lastCatalog!=cat_revision());
  CatItem *cards=needs?calloc(snapshotCount?snapshotCount:1,sizeof *cards):NULL;
  int n=snapshotCount;if(cards && n>0)memcpy(cards,snapshot,(size_t)n*sizeof *cards);
  pthread_mutex_unlock(&snapshotMu);
  if(cards) {cat_swap_resume(cards,n);applied=see;lastCatalog=cat_revision();free(cards);}
}
static CatItem undoCard;static int undoAt=-1,undoProfile;
/* The card leaves at once, and comes back to its place. */
static int cardOut(const char *id) {
  undoAt=-1;
  pthread_mutex_lock(&snapshotMu);
  for(int i=0;i<snapshotCount;) {
    if(!strcmp(snapshot[i].imdb,id)){if(undoAt<0){undoCard=snapshot[i];undoAt=i;undoProfile=snapshotProfile;}memmove(snapshot+i,snapshot+i+1,(size_t)(--snapshotCount-i)*sizeof *snapshot);revision++;}
    else i++;
  }
  pthread_mutex_unlock(&snapshotMu);int removed=cat_remove_resume(id);lastCatalog=cat_revision();cw_service_refresh();return removed;
}
static void cardBack(const char *id) {
  pthread_mutex_lock(&snapshotMu);
  if(undoAt>=0 && !strcmp(undoCard.imdb,id) && undoProfile==snapshotProfile) {
    CatItem *grown=realloc(snapshot,(size_t)(snapshotCount+1)*sizeof *snapshot);
    if(grown) {
      snapshot=grown;int at=undoAt<snapshotCount?undoAt:snapshotCount,there=0;
      for(int i=0;i<snapshotCount;i++)if(!strcmp(snapshot[i].imdb,id))there=1;
      if(!there) {
        memmove(snapshot+at+1,snapshot+at,(size_t)(snapshotCount-at)*sizeof *snapshot);
        snapshot[at]=undoCard;snapshotCount++;revision++;
      }
    }
  }
  undoAt=-1;pthread_mutex_unlock(&snapshotMu);cw_service_refresh();
}
int cw_service_restore(const char *id) {
  if(!prog_undo_restore(id))return 0;
  cardBack(id);return 1;
}
int cw_service_remove(const char *id,int season,int episode) {
  prog_undo_take(id);
  char key[96];prog_key(key,sizeof key,id,season,episode);prog_remove(key);prog_mark_removed(id);prog_take_out(id);
  return cardOut(id);
}
int cw_service_drop(const char *id) { dropped_add(id);return cardOut(id); }
void cw_service_undrop(const char *id) { dropped_back(id);cardBack(id); }
void cw_service_reset(void) {
  pthread_mutex_lock(&snapshotMu);requested++;free(snapshot);snapshot=NULL;snapshotCount=0;snapshotProfile=0;readyProfile=0;revision++;pthread_mutex_unlock(&snapshotMu);
  lastProfile=lastRepo=lastAddons=lastCatalog=0;
}
