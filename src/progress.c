#include "progress.h"
#include "data.h"
#include "profiles.h"
#include "js.h"
#include "jsw.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <sys/time.h>

/* New repository: durable revisions and deletion outbox, profile-scoped.
 * Reference: NuvioTVSmart/watchProgressSyncService + NuvioTV/WatchProgress.
 * The former TSV is read only by the one-time data importer below. */
#define STORE "watch-progress-v3.json"
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static ProgLog rows[PROG_MAX];
static int count, loaded;
static unsigned version;
static uint64_t sequence;
static long long (*testClock)(void);

long long prog_now_ms(void) {
  struct timeval t;
  if (testClock) return testClock();
  gettimeofday(&t, NULL);
  return (long long)t.tv_sec * 1000 + t.tv_usec / 1000;
}
void prog_set_clock(long long (*fn)(void)) { testClock = fn; }

void prog_key(char *dst, unsigned cap, const char *id, int season, int episode) {
  char parent[64];
  prog_content_id(parent, sizeof parent, id, NULL, NULL);
  if (episode > 0 && season >= 0) snprintf(dst, cap, "%s_s%de%d", parent, season, episode);
  else snprintf(dst, cap, "%s", parent);
}
static int normalize(ProgLog *r) {
  char parent[64]; int s = 0, e = 0;
  if (!r || !r->contentId[0] || r->profile < 1 || !isfinite(r->posSec) || !isfinite(r->durSec)) return 0;
  prog_content_id(parent, sizeof parent, r->contentId, &s, &e);
  snprintf(r->contentId, sizeof r->contentId, "%s", parent);
  if (r->episode2 <= 0 && e > 0) { r->season = s; r->episode2 = e; }
  if (r->episode2 <= 0) r->season = r->episode2 = 0;
  if (r->season < 0) r->season = 0;
  if (r->posSec < 0) r->posSec = 0;
  if (r->durSec < 0) r->durSec = 0;
  if (!isfinite(r->percent) || r->percent < 0 || r->percent > 100) r->percent = -1;
  if (!r->kind[0]) snprintf(r->kind, sizeof r->kind, "%s", r->episode2 > 0 ? "series" : "movie");
  prog_key(r->key2, sizeof r->key2, r->contentId, r->season, r->episode2);
  return r->contentId[0] != 0;
}
double prog_fraction(const ProgLog *r) {
  if (!r) return 0;
  double f = r->durSec > 0 ? r->posSec / r->durSec : r->percent > 0 ? r->percent / 100.0 : r->posSec >= 1 ? .05 : 0;
  return f < 0 ? 0 : f > 1 ? 1 : f;
}
int prog_done(const ProgLog *r) { return r && !r->removed_one && prog_fraction(r) >= .90; }
int prog_progress(const ProgLog *r) {
  return r && !r->removed_one && (r->durSec <= 0 || r->durSec >= 60) && prog_fraction(r) >= .02 && !prog_done(r);
}
static int find(int profile, const char *key) {
  for (int i = 0; i < count; i++) if (rows[i].profile == profile && !strcmp(rows[i].key2, key)) return i;
  return -1;
}
static int slot(void) {
  if (count < PROG_MAX) { rows[count] = (ProgLog){0}; return count++; }   // nothing left of a forgotten one
  int oldest = -1;
  for (int i = 0; i < count; i++) if (!rows[i].pending && (oldest < 0 || rows[i].lastWatchedMs < rows[oldest].lastWatchedMs)) oldest = i;
  return oldest;
}
#define STR(dst, src, key) js_text(src, js_end(src), key, dst, sizeof dst)
static void readRow(const char *p, ProgLog *r) {
  const char *f = js_end(p);
  memset(r, 0, sizeof *r); r->percent = -1;
  r->profile = (int)js_num(p,f,"profile",1);
  STR(r->contentId,p,"contentId"); STR(r->kind,p,"type"); STR(r->videoId,p,"videoId");
  STR(r->title_text,p,"title"); STR(r->nameEpisode,p,"episodeTitle");
  STR(r->poster,p,"poster"); STR(r->backdrop,p,"backdrop"); STR(r->logo,p,"logo");
  r->season=(int)js_num(p,f,"season",0); r->episode2=(int)js_num(p,f,"episode",0);
  r->posSec=js_num(p,f,"positionMs",0)/1000; r->durSec=js_num(p,f,"durationMs",0)/1000;
  r->lastWatchedMs=(long long)js_num(p,f,"updatedAt",0);
  r->percent=js_num(p,f,"progressPercent",-1);
  r->pending=(int)js_num(p,f,"pending",0); r->removed_one=(int)js_num(p,f,"deleted",0);
  r->revision=(uint64_t)js_num(p,f,"revision",0); r->remoteMs=(long long)js_num(p,f,"remoteAt",0);
  r->again=(int)js_num(p,f,"again",0); 
  /* Older versions did not write it, and nearly every removal was from Continue Watching. */
  r->taken=(int)js_num(p,f,"taken",r->removed_one);
}
static int persist(void) {
  Jsw w; jsw_start(&w); jsw_arr_ini(&w);
  for (int i=0;i<count;i++) {
    const ProgLog *r=&rows[i]; jsw_obj_ini(&w);
    jsw_ci(&w,"profile",r->profile); jsw_cs(&w,"contentId",r->contentId); jsw_cs(&w,"type",r->kind);
    jsw_cs(&w,"videoId",r->videoId); jsw_ci(&w,"season",r->season); jsw_ci(&w,"episode",r->episode2);
    jsw_ci(&w,"positionMs",(long long)llround(r->posSec*1000)); jsw_ci(&w,"durationMs",(long long)llround(r->durSec*1000));
    jsw_ci(&w,"updatedAt",r->lastWatchedMs); jsw_ci(&w,"progressPercent",(long long)r->percent);
    jsw_ci(&w,"pending",r->pending); jsw_ci(&w,"deleted",r->removed_one); jsw_ci(&w,"revision",r->revision);
    jsw_ci(&w,"remoteAt",r->remoteMs); jsw_cs(&w,"title",r->title_text); jsw_cs(&w,"episodeTitle",r->nameEpisode);
    jsw_cs(&w,"poster",r->poster); jsw_cs(&w,"backdrop",r->backdrop); jsw_cs(&w,"logo",r->logo);
    if(r->again)jsw_ci(&w,"again",1);
    if(r->removed_one)jsw_ci(&w,"taken",r->taken);
    jsw_obj_end(&w);
  }
  jsw_arr_end(&w); int ok=!w.error && data_write(STORE,jsw_text_final(&w)); jsw_free(&w); return ok;
}
static void importLegacy(void) {
  char *body=data_read("progresso.txt"), *save=NULL;
  if (!body) return;
  int v2=!strncmp(body,"#nvprog2",8);
  for (char *line=strtok_r(body,"\n",&save);line;line=strtok_r(NULL,"\n",&save)) {
    if (*line=='#') continue;
    ProgLog r; memset(&r,0,sizeof r); r.percent=-1;
    int got;
    if (v2) {
      char *fields[12], *p=line; int n=0;
      fields[n++]=p; while (*p && n<12) { if (*p=='\t') { *p=0; fields[n++]=p+1; } p++; }
      if (n<10) continue;
      r.profile=atoi(fields[0]); snprintf(r.contentId,sizeof r.contentId,"%s",fields[2]);
      snprintf(r.kind,sizeof r.kind,"%s",fields[3]); r.season=atoi(fields[4]); r.episode2=atoi(fields[5]);
      r.posSec=strtod(fields[6],NULL);r.durSec=strtod(fields[7],NULL);r.lastWatchedMs=strtoll(fields[8],NULL,10);r.pending=atoi(fields[9]);
      if(n>10 && strcmp(fields[10],"-")) snprintf(r.poster,sizeof r.poster,"%s",fields[10]);
      if(n>11 && strcmp(fields[11],"-")) snprintf(r.backdrop,sizeof r.backdrop,"%s",fields[11]);
    } else {
      r.profile=profiles_active(); r.pending=1;
      got=sscanf(line,"%63s %lf %lf %d %d",r.contentId,&r.posSec,&r.durSec,&r.season,&r.episode2);
      if(got<3) continue;
    }
    if(!normalize(&r)) continue;
    int i=find(r.profile,r.key2); if(i>=0 && rows[i].lastWatchedMs>r.lastWatchedMs) continue;
    if(i<0)i=slot(); if(i<0)break;
    r.revision=++sequence; r.remoteMs=r.pending?0:r.lastWatchedMs;rows[i]=r;
  }
  free(body);
}
static void load(void) {
  if(loaded)return; loaded=1;count=0;
  char *body=data_read(STORE);
  if(body) {
    const char *p=js_root_array(body);
    for(;p && count<PROG_MAX;p=js_next(js_end(p))) {
      ProgLog r;readRow(p,&r);if(!normalize(&r))continue;
      int i=find(r.profile,r.key2);if(i<0)i=slot();if(i<0)break;
      if(r.revision>sequence)sequence=r.revision;rows[i]=r;
    }
    free(body);
  } else { importLegacy();persist(); }
}
static int newest(const void *a,const void *b) {
  const ProgLog *x=a,*y=b;
  if(x->lastWatchedMs!=y->lastWatchedMs)return x->lastWatchedMs<y->lastWatchedMs?1:-1;
  return strcmp(x->key2,y->key2);
}
int prog_read_profile(int profile,ProgLog *out,int max) {
  int n=0;pthread_mutex_lock(&mu);load();
  for(int i=0;i<count && n<max;i++)if(rows[i].profile==profile && !rows[i].removed_one){if(out)out[n]=rows[i];n++;}
  pthread_mutex_unlock(&mu);if(out)qsort(out,n,sizeof *out,newest);return n;
}
int prog_read(ProgLog *out,int max) { return prog_read_profile(profiles_active(),out,max); }
int prog_by_key(const char *key,ProgLog *out) {
  if(!key||!*key)return 0;pthread_mutex_lock(&mu);load();int i=find(profiles_active(),key);
  int ok=i>=0 && !rows[i].removed_one;if(ok && out)*out=rows[i];pthread_mutex_unlock(&mu);return ok;
}
static void preserveMetadata(ProgLog *dst,const ProgLog *old) {
#define KEEP(field) if(!dst->field[0])snprintf(dst->field,sizeof dst->field,"%s",old->field)
  KEEP(title_text);KEEP(nameEpisode);KEEP(poster);KEEP(backdrop);KEEP(logo);KEEP(videoId);
#undef KEEP
}
/* A start of a few seconds, the same floor cw_state_visible has. */
static int onlySeconds(const ProgLog *r) { return r->posSec<60 && prog_fraction(r)<.02; }
int prog_write_log_local(const ProgLog *input) {
  if(!input)return 0;ProgLog r=*input;if(r.profile<1)r.profile=profiles_active();r.removed_one=r.taken=0;
  if(!normalize(&r)||r.posSec<1 || (r.durSec>0 && r.durSec<60))return 0;
  pthread_mutex_lock(&mu);load();int i=find(r.profile,r.key2);if(i<0)i=slot();
  if(i<0){pthread_mutex_unlock(&mu);return 0;}
  if(rows[i].profile==r.profile && !strcmp(rows[i].key2,r.key2)) {
    /* AN EPISODE FINISHED OR HALF WAY, PLAYED AGAIN FROM THE START AND LEFT IN
     * SECONDS, KEEPS WHAT IT HAD: those seconds over it were too little to
     * show, and the show left Continue Watching (Roro, 2026-12-23). */
    if(!rows[i].removed_one && !onlySeconds(&rows[i]) && onlySeconds(&r)){pthread_mutex_unlock(&mu);return 0;}
    preserveMetadata(&r,&rows[i]);r.remoteMs=rows[i].remoteMs;
    if(r.durSec<=0)r.durSec=rows[i].durSec;
    /* Finished here before and started over: this is the second time. */
    if(rows[i].again || (!rows[i].removed_one && prog_done(&rows[i]) && prog_fraction(&r)<.5))r.again=1;
  }
  r.lastWatchedMs=prog_now_ms();r.revision=++sequence;r.pending=1;rows[i]=r;version++;
  int ok=persist();pthread_mutex_unlock(&mu);return ok;
}
int prog_write_local(const char *id,int s,int e,double pos,double dur) {
  ProgLog r={0};r.percent=-1;snprintf(r.contentId,sizeof r.contentId,"%s",id?id:"");
  r.season=s;r.episode2=e;r.posSec=pos;r.durSec=dur;return prog_write_log_local(&r);
}
void prog_enrich(const ProgLog *metadata) {
  if(!metadata)return;pthread_mutex_lock(&mu);load();int i=find(metadata->profile>0?metadata->profile:profiles_active(),metadata->key2);
  if(i>=0 && !rows[i].removed_one) {
    ProgLog r=*metadata;preserveMetadata(&r,&rows[i]);
    snprintf(rows[i].title_text,sizeof rows[i].title_text,"%s",r.title_text);snprintf(rows[i].nameEpisode,sizeof rows[i].nameEpisode,"%s",r.nameEpisode);
    snprintf(rows[i].poster,sizeof rows[i].poster,"%s",r.poster);snprintf(rows[i].backdrop,sizeof rows[i].backdrop,"%s",r.backdrop);snprintf(rows[i].logo,sizeof rows[i].logo,"%s",r.logo);persist();
  }pthread_mutex_unlock(&mu);
}
static int mergeRemote(ProgLog r,int profile) {
  r.profile=profile;r.pending=0;r.removed_one=r.taken=0;if(!normalize(&r))return 0;
  int i=find(profile,r.key2);
  if(i>=0) {
    if(rows[i].removed_one && rows[i].lastWatchedMs>=r.lastWatchedMs)return 0;
    if(rows[i].pending && rows[i].lastWatchedMs>=r.lastWatchedMs)return 0;
    if(!rows[i].removed_one && rows[i].lastWatchedMs>r.lastWatchedMs)return 0;
    preserveMetadata(&r,&rows[i]);r.again|=rows[i].again;
    if(rows[i].lastWatchedMs==r.lastWatchedMs && rows[i].posSec==r.posSec && rows[i].durSec==r.durSec && !rows[i].removed_one) { rows[i].remoteMs=r.lastWatchedMs;return 0; }
  } else { i=slot();if(i<0)return 0; }
  r.remoteMs=r.lastWatchedMs;r.revision=++sequence;rows[i]=r;version++;return 1;
}
int prog_apply_remote(const ProgLog *input) {
  if(!input)return 0;pthread_mutex_lock(&mu);load();int n=mergeRemote(*input,profiles_active());if(n)persist();pthread_mutex_unlock(&mu);return n;
}
int prog_apply_snapshot(int profile,const ProgLog *remote,int n) {
  if(n<=0)return 0; /* Official recovery policy: empty remote is not a deletion. */
  pthread_mutex_lock(&mu);load();int changed=0;
  for(int i=count-1;i>=0;i--)if(rows[i].profile==profile && !rows[i].pending && !rows[i].removed_one && rows[i].remoteMs>0) {
    int present=0;for(int j=0;j<n;j++)if(!strcmp(rows[i].key2,remote[j].key2)){present=1;break;}
    if(!present){rows[i]=rows[--count];changed++;version++;}
  }
  for(int j=0;j<n;j++)changed+=mergeRemote(remote[j],profile);
  persist();pthread_mutex_unlock(&mu);return changed;
}
int prog_pending_profile(int profile,ProgLog *out,int max,int deleted) {
  int n=0;pthread_mutex_lock(&mu);load();for(int i=0;i<count && n<max;i++)
    if(rows[i].profile==profile && rows[i].pending && rows[i].removed_one==deleted)out[n++]=rows[i];
  pthread_mutex_unlock(&mu);return n;
}
int prog_pending(ProgLog *out,int max) {return prog_pending_profile(profiles_active(),out,max,0);}
void prog_confirm(const ProgLog *sent,int n) {
  pthread_mutex_lock(&mu);load();int changed=0;
  for(int j=0;j<n;j++) {int i=find(sent[j].profile,sent[j].key2);
    if(i>=0 && rows[i].revision==sent[j].revision && rows[i].removed_one==sent[j].removed_one) {
      rows[i].pending=0;rows[i].remoteMs=rows[i].lastWatchedMs;changed++;
    }
  }if(changed)persist();pthread_mutex_unlock(&mu);
}
void prog_remove(const char *key) {
  if(!key||!*key)return;pthread_mutex_lock(&mu);load();int i=find(profiles_active(),key);
  if(i>=0){rows[i].removed_one=1;rows[i].pending=1;rows[i].lastWatchedMs=prog_now_ms();rows[i].revision=++sequence;version++;persist();}
  pthread_mutex_unlock(&mu);
}
void prog_mark_removed(const char *id) {
  char parent[64];prog_content_id(parent,sizeof parent,id,NULL,NULL);int profile=profiles_active();
  pthread_mutex_lock(&mu);load();int changed=0;
  for(int i=0;i<count;i++)if(rows[i].profile==profile && !strcmp(rows[i].contentId,parent)) {
    rows[i].removed_one=1;rows[i].taken=0;rows[i].pending=1;rows[i].lastWatchedMs=prog_now_ms();rows[i].revision=++sequence;changed++;
  }
  if(!changed && parent[0]) {
    int i=slot();if(i>=0){ProgLog r={0};r.profile=profile;r.percent=-1;
      snprintf(r.contentId,sizeof r.contentId,"%s",parent);normalize(&r);r.removed_one=1;r.pending=1;
      r.lastWatchedMs=prog_now_ms();r.revision=++sequence;rows[i]=r;changed=1;}
  }
  if(changed){version++;persist();}pthread_mutex_unlock(&mu);
}
static ProgLog *undoRows;static int undoN,undoProfile;static char undoId[64];
void prog_undo_take(const char *id) {
  char parent[64];prog_content_id(parent,sizeof parent,id,NULL,NULL);
  pthread_mutex_lock(&mu);load();free(undoRows);undoRows=NULL;undoN=0;undoProfile=profiles_active();
  snprintf(undoId,sizeof undoId,"%s",parent);
  int n=0;for(int i=0;i<count;i++)if(rows[i].profile==undoProfile && !strcmp(rows[i].contentId,parent))n++;
  if(n && (undoRows=malloc((size_t)n*sizeof *undoRows)))
    for(int i=0;i<count;i++)if(rows[i].profile==undoProfile && !strcmp(rows[i].contentId,parent))undoRows[undoN++]=rows[i];
  pthread_mutex_unlock(&mu);
}
int prog_undo_restore(const char *id) {
  char parent[64];prog_content_id(parent,sizeof parent,id,NULL,NULL);int ok=0;
  pthread_mutex_lock(&mu);load();
  if(parent[0] && !strcmp(parent,undoId) && undoProfile==profiles_active()) {
    for(int i=count-1;i>=0;i--)if(rows[i].profile==undoProfile && !strcmp(rows[i].contentId,parent) && rows[i].removed_one)rows[i]=rows[--count];
    for(int k=0;k<undoN;k++) {
      if(undoRows[k].removed_one || find(undoProfile,undoRows[k].key2)>=0)continue;
      int i=slot();if(i<0)break;
      rows[i]=undoRows[k];
      /* pending: the account may already have received the deletion. */
      rows[i].pending=1;rows[i].revision=++sequence;
    }
    version++;persist();ok=1;
  }
  free(undoRows);undoRows=NULL;undoN=0;undoId[0]=0;pthread_mutex_unlock(&mu);return ok;
}
/* When the title was removed, 0 = it was not or something newer was watched. `taken`: only
 * the removals from Continue Watching count. */
static long long removedAt(const char *id,int taken) {
  char parent[64];prog_content_id(parent,sizeof parent,id,NULL,NULL);int profile=profiles_active();
  if(!parent[0])return 0;
  pthread_mutex_lock(&mu);load();
  long long deleted=0,newestLocal=0;
  for(int i=0;i<count;i++)if(rows[i].profile==profile && !strcmp(rows[i].contentId,parent)) {
    if(rows[i].removed_one && (!taken || rows[i].taken) && rows[i].lastWatchedMs>deleted)deleted=rows[i].lastWatchedMs;
    if(!rows[i].removed_one && rows[i].lastWatchedMs>newestLocal)newestLocal=rows[i].lastWatchedMs;
  }
  pthread_mutex_unlock(&mu);return deleted>newestLocal?deleted:0;
}
long long prog_removed_ms(const char *id) { return removedAt(id,0); }
long long prog_taken_ms(const char *id) { return removedAt(id,1); }
int prog_removed_wins(const char *id,long long time) {
  long long at=removedAt(id,0);return at>0 && at>=time;
}
void prog_take_out(const char *id) {
  char parent[64];prog_content_id(parent,sizeof parent,id,NULL,NULL);int profile=profiles_active(),changed=0;
  pthread_mutex_lock(&mu);load();
  for(int i=0;i<count;i++)if(rows[i].profile==profile && rows[i].removed_one && !strcmp(rows[i].contentId,parent))rows[i].taken=changed=1;
  if(changed){version++;persist();}pthread_mutex_unlock(&mu);
}
int prog_taken_n(void) {
  int n=0,profile=profiles_active();pthread_mutex_lock(&mu);load();
  for(int i=0;i<count;i++)n+=rows[i].profile==profile && rows[i].removed_one && rows[i].taken;
  pthread_mutex_unlock(&mu);return n;
}
void prog_invalidate(void){pthread_mutex_lock(&mu);loaded=0;count=0;version++;pthread_mutex_unlock(&mu);}
void prog_forget_all(void){pthread_mutex_lock(&mu);count=0;loaded=1;sequence=0;version++;data_erase(STORE);data_erase("progresso.txt");pthread_mutex_unlock(&mu);}
unsigned prog_revision(void){pthread_mutex_lock(&mu);unsigned v=version;pthread_mutex_unlock(&mu);return v;}
