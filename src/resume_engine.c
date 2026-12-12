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
  if(e->source2!=CW_ACCOUNT)return f>0 && f<end;
  return (f>=.02 || e->progress.posSec>=60) && f<end;
}
int cw_select(const CwState *v,int n,int *out,int max) {
  int *latest=calloc(n?n:1,sizeof *latest),count=0,k=0;
  if(!latest)return 0;
  for(int i=0;i<n;i++) {
    const ProgLog *r=&v[i].progress;
    if(!r->contentId[0])continue;
    int j;for(j=0;j<count;j++)if(!strcmp(v[latest[j]].progress.contentId,r->contentId) && !strcmp(v[latest[j]].progress.kind,r->kind))break;
    if(j==count)latest[count++]=i;
    else {
      const CwState *old=&v[latest[j]];
      if(r->lastWatchedMs>old->progress.lastWatchedMs || (r->lastWatchedMs==old->progress.lastWatchedMs && v[i].source2<old->source2))latest[j]=i;
    }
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
