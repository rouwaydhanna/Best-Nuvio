#include "progress.h"
#include "sync_progress.h"
#include "resume_engine.h"
#include "subtitle.h"
#include "media_clock.h"
#include "net.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
#include <math.h>
static char *store,*legacy,*rpcReply;static int profile=1,status=200,writeDuringPush;static long long now=1800000000000LL;
int profiles_active(void){return profile;}
long long testClock(void){return now;}
char *data_read(const char *name){char *s=!strcmp(name,"progresso.txt")?legacy:store;return s?strdup(s):NULL;}
int data_write(const char *name,const char *body){assert(!strcmp(name,"watch-progress-v3.json"));free(store);store=strdup(body);return 1;}
int data_erase(const char *name){if(!strcmp(name,"progresso.txt")){free(legacy);legacy=NULL;}else{free(store);store=NULL;}return 1;}
const char *data_client_id(void){return "new-engine-test";}
void cat_reapply_progress(void){}
static char *lastPush;
char *session_rpc(const char *method,const char *body,int *code){
  *code=status;free(lastPush);lastPush=strdup(body);
  if(!strcmp(method,"sync_push_watch_progress")&&writeDuringPush){writeDuringPush=0;now++;prog_write_local("tmdb:299939",1,1,1500,0);}
  return strdup(rpcReply?rpcReply:"{}");
}
static void reset(void){prog_forget_all();sync_progress_forget();profile=1;status=200;free(rpcReply);rpcReply=NULL;}
static ProgLog row(const char *id,int season,int episode,double pos,double duration,long long time){ProgLog r={0};r.profile=profile;r.percent=-1;snprintf(r.contentId,sizeof r.contentId,"%s",id);snprintf(r.kind,sizeof r.kind,"%s",episode?"series":"movie");r.season=season;r.episode2=episode;r.posSec=pos;r.durSec=duration;r.lastWatchedMs=time;prog_key(r.key2,sizeof r.key2,id,season,episode);return r;}
static void watchTests(void){
  reset();legacy=strdup("#nvprog2\n1\ttmdb:299939_s1e1\ttmdb:299939\tseries\t1\t1\t1482\t0\t1800000000000\t0\tlizzie.jpg\tlizzie-bg.jpg\n");
  prog_invalidate();ProgLog imported;assert(prog_by_key("tmdb:299939_s1e1",&imported)&&imported.posSec==1482&&!strcmp(imported.poster,"lizzie.jpg"));
  reset();ProgLog r=row("tmdb:299939",1,1,1482,0,now);r.percent=0;
  snprintf(r.title_text,sizeof r.title_text,"Monstro: A História de Lizzie Borden");snprintf(r.poster,sizeof r.poster,"lizzie.jpg");
  assert(prog_write_log_local(&r));assert(prog_by_key(r.key2,&r));assert(r.posSec==1482&&r.durSec==0&&prog_progress(&r));
  prog_invalidate();assert(prog_by_key("tmdb:299939_s1e1",&r));assert(!strcmp(r.poster,"lizzie.jpg"));
  ProgLog sent=r;now++;assert(prog_write_local(r.contentId,1,1,1500,0));prog_confirm(&sent,1);assert(prog_pending(&r,1)==1&&r.posSec==1500);
  ProgLog stale=row(r.contentId,1,1,100,3400,now-1000);assert(!prog_apply_remote(&stale));assert(prog_by_key(stale.key2,&r)&&r.posSec==1500);
  ProgLog fresh=row(r.contentId,1,1,2000,3400,now+1000);assert(prog_apply_remote(&fresh));assert(prog_by_key(fresh.key2,&r)&&r.posSec==2000&&!r.pending);
  profile=2;assert(!prog_by_key(r.key2,&r));profile=1;
  now+=2000;prog_mark_removed("tmdb:299939");prog_invalidate();assert(!prog_by_key("tmdb:299939_s1e1",&r));assert(prog_removed_wins("tmdb:299939",fresh.lastWatchedMs));assert(!prog_apply_remote(&fresh));
  status=503;assert(sync_progress_push()==-1);ProgLog deletes[4];assert(prog_pending_profile(1,deletes,4,1)==1);
  status=200;assert(sync_progress_push()==0);assert(prog_pending_profile(1,deletes,4,1)==0);
  now++;assert(prog_write_local("tmdb:299939",1,1,30,3400));assert(!prog_removed_wins("tmdb:299939",fresh.lastWatchedMs));
  prog_mark_removed("tt9999999");prog_invalidate();assert(prog_removed_wins("tt9999999",1));
  puts("ok progress: unknown duration, artwork, persistence, revisions, profiles, stale remote, durable deletion");
  reset();r=row("tt1",1,1,100,2000,now);assert(prog_apply_snapshot(1,&r,1)==1);assert(prog_apply_snapshot(1,NULL,0)==0);assert(prog_by_key(r.key2,&r));
  fresh=row("tt2",1,1,100,2000,now);prog_apply_snapshot(1,&fresh,1);assert(!prog_by_key("tt1_s1e1",&r));assert(prog_by_key("tt2_s1e1",&r));
  puts("ok snapshots: empty recovery and removal of absent synchronized entries");
}
static void syncTests(void){
  reset();rpcReply=strdup("[{\"content_id\":\"tmdb:299939\",\"content_type\":\"series\",\"video_id\":\"tt13207736:4:1\",\"season\":1,\"episode\":1,\"position_ms\":1482000,\"duration_ms\":0,\"last_watched\":1800000000000,\"title\":\"Lizzie\",\"poster\":\"lizzie.jpg\"},{\"content_id\":\"ttDexter\",\"position\":19480,\"duration\":3154000,\"last_watched\":1800000000000}]");
  assert(sync_progress_pull()==2);profile=2;sync_progress_apply(NULL);ProgLog r;assert(!prog_by_key("tmdb:299939_s1e1",&r));profile=1;assert(prog_by_key("tmdb:299939_s1e1",&r)&&r.posSec==1482&&r.season==1);assert(!strcmp(r.poster,"lizzie.jpg"));assert(prog_by_key("ttDexter",&r)&&fabs(r.posSec-19.48)<.001);
  now+=2000;prog_write_local("tmdb:299939",1,1,1490,0);writeDuringPush=1;assert(sync_progress_push()==1);assert(prog_pending(&r,1)==1&&r.posSec==1500);assert(strstr(lastPush,"\"p_profile_id\":1"));assert(strstr(lastPush,"\"duration\":0"));
  sync_progress_pull();sync_progress_forget();assert(sync_progress_apply(NULL)==0);
  /* Startup reconciles the remote winner before uploading old pending data,
   * even when the UI has not yet consumed the pull notification. */
  reset();now=1800000000000LL;assert(prog_write_local("ttRace",1,1,50,3000));
  rpcReply=strdup("[{\"content_id\":\"ttRace\",\"content_type\":\"series\",\"season\":1,\"episode\":1,\"position_ms\":2000000,\"duration_ms\":3000000,\"last_watched\":1800000005000}]");
  assert(sync_progress_pull()==1);assert(sync_progress_push()==0);
  assert(prog_by_key("ttRace_s1e1",&r)&&r.posSec==2000&&!r.pending);
  puts("ok RPC: canonical content identity, legacy pair units, captured profile, save during acknowledgement, logout invalidation");
}
static void continueTests(void){
  CwState v[6]={0};v[0].progress=row("tmdb:299939",1,1,1482,0,10);v[1].progress=row("tmdb:299939",1,2,3000,3100,20);v[2].progress=row("tmdb:225634",1,1,500,3200,15);
  v[3].progress=row("ttMovie",0,0,100,1000,30);v[3].source2=CW_TRAKT;v[4].progress=row("ttMovie",0,0,200,1000,30);v[5].progress=row("ttEnded",0,0,999,1000,40);
  int selected[6],n=cw_select(v,6,selected,6);assert(n==3&&selected[0]==4&&selected[1]==1&&selected[2]==2);assert(!cw_state_visible(&v[1]));assert(cw_state_visible(&v[0]));
  v[0].source2=CW_SIMKL;v[0].progress.durSec=1800;assert(!cw_state_visible(&v[0]));
  puts("ok continuing: newest episode suppresses stale paused rows; independent anthology IDs; account wins ties; Simkl completion");
}
static pthread_mutex_t downloadMu=PTHREAD_MUTEX_INITIALIZER;static pthread_cond_t downloadCond=PTHREAD_COND_INITIALIZER;static int entered,released,finished;
char *net_download_bin_measured_control(const char *url,int timeout,const char *const *headers,const NetControl *control,long *n,NetMeasure *measure){
  (void)timeout;(void)headers;(void)measure;assert(control->max_bytes>0);assert(!strcmp(url,"old"));
  pthread_mutex_lock(&downloadMu);entered=1;pthread_cond_broadcast(&downloadCond);while(!released)pthread_cond_wait(&downloadCond,&downloadMu);pthread_mutex_unlock(&downloadMu);
  char *b=strdup("1\n00:00:01,000 --> 00:00:04,000\nOLD\n");*n=(long)strlen(b);
  pthread_mutex_lock(&downloadMu);finished=1;pthread_cond_broadcast(&downloadCond);pthread_mutex_unlock(&downloadMu);return b;
}
static void subtitleTests(void){
  SubtitleCue *v=NULL;int n=subtitle_extract("WEBVTT\r\n\r\nNOTE ignore\r\nx\r\n\r\nsecond\r\n00:00:03.000 --> 00:00:04.000 align:center\r\n<b>Olá &amp; mundo</b>\r\n\r\nfirst\r\n00:01.5 --> 00:02.25\r\nPrimeira\r\n",&v);
  assert(n==2&&v[0].start==1.5&&v[0].end_pos==2.25&&!strcmp(v[1].text,"Olá & mundo"));free(v);
  subtitle_set_body("1\n00:00:03,000 --> 00:00:04,000\nsecond\n\n2\n00:00:01,000 --> 00:00:03,000\nfirst\n");char text[768];
  assert(!subtitle_text(.999,0,text,sizeof text));assert(subtitle_text(1,0,text,sizeof text)&&!strcmp(text,"first"));assert(subtitle_text(3,0,text,sizeof text)&&!strcmp(text,"second"));assert(!subtitle_text(4,0,text,sizeof text));assert(subtitle_text(1.5,500,text,sizeof text)&&!strcmp(text,"first"));assert(!subtitle_text(1,500,text,sizeof text));
  assert(subtitle_text(3.5,0,text,sizeof text));assert(subtitle_text(1.5,0,text,sizeof text)&&!strcmp(text,"first"));
  unsigned stale=subtitle_gen();subtitle_disable();assert(!subtitle_update_body_if("",stale));
  const unsigned char utf16[]={0xff,0xfe,'O',0,0xe1,0,'!',0};char *decoded=subtitle_decode(utf16,sizeof utf16);assert(decoded&&!strcmp(decoded,"Oá!"));free(decoded);
  const unsigned char cp1252[]={'N',0xe3,'o'};decoded=subtitle_decode(cp1252,sizeof cp1252);assert(decoded&&!strcmp(decoded,"Não"));free(decoded);
  subtitle_load("old");pthread_mutex_lock(&downloadMu);while(!entered)pthread_cond_wait(&downloadCond,&downloadMu);pthread_mutex_unlock(&downloadMu);
  subtitle_set_body("1\n00:00:01,000 --> 00:00:04,000\nNEW\n");pthread_mutex_lock(&downloadMu);released=1;pthread_cond_broadcast(&downloadCond);while(!finished)pthread_cond_wait(&downloadCond,&downloadMu);pthread_mutex_unlock(&downloadMu);
  for(int i=0;i<50;i++){assert(subtitle_text(2,0,text,sizeof text)&&!strcmp(text,"NEW"));usleep(1000);}
  puts("ok subtitles: SRT/VTT ordering, boundaries, positive delay, backwards seek, encoding, obsolete download discarded");
}
static void clockTests(void){media_clock_sample(10,100,1);assert(fabs(media_clock_read(100.1)-10.1)<.0001);media_clock_running(100.1,0);assert(fabs(media_clock_read(110)-10.1)<.0001);media_clock_sample(500,200,0);assert(media_clock_read(200.2)==500);media_clock_sample(500,201,1);assert(media_clock_read(202)==500.25);media_clock_sample(1,203,1);assert(media_clock_read(203)==1);puts("ok media clock: pause, seek discontinuity, bounded stall, backwards jump without drift");}
int main(void){prog_set_clock(testClock);watchTests();syncTests();continueTests();subtitleTests();clockTests();free(store);free(legacy);free(rpcReply);free(lastPush);puts("ALL REBUILT ENGINE TESTS PASSED");return 0;}
