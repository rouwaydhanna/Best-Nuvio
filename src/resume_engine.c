#include "resume_engine.h"
#include <string.h>
#include <stdlib.h>
int cw_state_visible(const CwState *e) {
  if(!e || !e->progress.contentId[0] || e->progress.removed_one)return 0;
  if(e->following)return e->progress.episode2>0;
  double f=prog_fraction(&e->progress),end=e->source2==CW_SIMKL?.80:.90;
  if(e->progress.durSec>0 && e->progress.durSec<60)return 0;
  /* A provider's paused record is in progress as soon as it has any progress
   * (the official app's isInProgress: position > 0 or percent > 0); Trakt
   * keeps records under 2% and they hide the show's "up next". Local progress
   * keeps the 2% floor against accidental starts, unless a minute was watched. */
  if(e->source2!=CW_ACCOUNT || e->opened)return f>0 && f<end;
  return (f>=.02 || e->progress.posSec>=60) && f<end;
}
/* Started, but not enough to be shown: neither in progress nor finished. */
static int barelyStarted(const CwState *e) {
  return !e->following && !cw_state_visible(e) && prog_fraction(&e->progress)<(e->source2==CW_SIMKL?.80:.90);
}
static int sameTitle(const CwState *v,const int *latest,int count,const ProgLog *r) {
  int j;for(j=0;j<count;j++)if(!strcmp(v[latest[j]].progress.contentId,r->contentId) && !strcmp(v[latest[j]].progress.kind,r->kind))break;
  return j;
}
static int isNewer(const CwState *a,const CwState *b) {
  long long x=a->progress.lastWatchedMs,y=b->progress.lastWatchedMs;
  return x>y || (x==y && a->source2<b->source2);
}
int cw_select(CwState *v,int n,int *out,int max) {
  int *latest=calloc(n?n:1,sizeof *latest),count=0,k=0;
  if(!latest)return 0;
  for(int i=0;i<n;i++) {
    v[i].opened=0;
    if(!v[i].progress.contentId[0] || barelyStarted(&v[i]))continue;
    int j=sameTitle(v,latest,count,&v[i].progress);
    if(j==count)latest[count++]=i;
    else if(isNewer(&v[i],&v[latest[j]]))latest[j]=i;
  }
  /* AN EPISODE OPENED FOR A FEW SECONDS (Roro, 2026-12-23: 4 s of Modern Family
   * S6E13 and the show was gone). It was the newest thing known about the show
   * and too short to be shown, so the show left the row. Now the title stays:
   * on what was just opened if it was in the row to resume or up next, as
   * Trakt itself has it, and otherwise on what was known before. */
  for(int i=0;i<n;i++) {
    if(!v[i].progress.contentId[0] || !barelyStarted(&v[i]))continue;
    int j=sameTitle(v,latest,count,&v[i].progress);
    if(j==count || !cw_state_visible(&v[latest[j]]) || !isNewer(&v[i],&v[latest[j]]))continue;
    v[i].opened=1;
    if(cw_state_visible(&v[i]))latest[j]=i;else v[i].opened=0;
  }
  for(int i=1;i<count;i++) {
    int x=latest[i],j=i;
    while(j>0 && v[x].progress.lastWatchedMs>v[latest[j-1]].progress.lastWatchedMs){latest[j]=latest[j-1];j--;}
    latest[j]=x;
  }
  for(int i=0;i<count && k<max;i++) {
    const CwState *e=&v[latest[i]];
    int seed=e->source2==CW_ACCOUNT && e->progress.episode2>0 && prog_done(&e->progress);
    if(cw_state_visible(e)||seed)out[k++]=latest[i];
  }
  free(latest);return k;
}
