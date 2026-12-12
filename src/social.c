#include "social.h"
#include "lang.h"
#include "trakt.h"
#include "net.h"
#include "js.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "layout.h"
#include "settings.h"
#include <pthread.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define SOCIAL_LOADING SOCIAL_STATE_LOADING
#define SOCIAL_UPDATING SOCIAL_STATE_UPDATING
#define SOCIAL_READY SOCIAL_STATE_READY
#define SOCIAL_STALE SOCIAL_STATE_STALE
#define SOCIAL_NO_ACTIVITY SOCIAL_STATE_NO_ACTIVITY
#define SOCIAL_PRIVATE SOCIAL_STATE_PRIVATE
#define SOCIAL_DISCONNECTED SOCIAL_STATE_DISCONNECTED
#define SOCIAL_UNAVAILABLE SOCIAL_STATE_UNAVAILABLE
typedef struct {
  char person[96], action[64], title_text[160], detail[160], schedule[32];
  char imdb[16], poster[512];
} Activity;
typedef struct {
  unsigned gen; CatItem person; char bio[640], local[160];
  SocialState state; int n; Activity activities[20];
} SocialData;
typedef struct { unsigned gen; CatItem person; } SocialTask;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static SocialData data, ready;
static unsigned gen;
static int hasReady, quit, selected, chosen = -1;

static int slugValid(const char *s) {
  return s && s[0] && strspn(s, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") == strlen(s);
}
static int fieldInside(const char *ini, const char *end_pos, const char *key2,
                       char *dst, size_t size) {
  char search[48];
  const char *p;
  snprintf(search, sizeof search, "\"%s\"", key2);
  p = strstr(ini, search);
  return p && p < end_pos && js_text(p, end_pos, key2, dst, size);
}
static time_t isoToTime(const char *iso) {
  int y, m, d, h, mi, s; struct tm t;
  if (!iso || sscanf(iso, "%d-%d-%dT%d:%d:%d", &y, &m, &d, &h, &mi, &s) != 6) return (time_t)-1;
  memset(&t, 0, sizeof t); t.tm_year=y-1900; t.tm_mon=m-1; t.tm_mday=d;
  t.tm_hour=h; t.tm_min=mi; t.tm_sec=s; return timegm(&t);
}
static void scheduleLocal(const char *iso, char *dst, size_t size) {
  time_t stamp=isoToTime(iso); struct tm local;
  if (stamp==(time_t)-1 || !localtime_r(&stamp,&local)) { dst[0]=0; return; }
  strftime(dst,size,"%d/%m/%Y · %H:%M",&local);
}
// THE ACTIVITY VERB GOES THROUGH i18n HERE, and not in whoever draws it.
//
// The result is copied into `a->acao` with snprintf and only much later becomes
// text on screen — the i18n sweep does not cover function return values, and
// that is why these five phrases slipped through the table unnoticed. It showed
// up in the screenshot: "Kevin · assistiu" in the middle of an all-English home.
//
// Translation happens on READ and not on draw because the feed is built on a
// network thread and the line is already stored ready-made; translating on draw
// would force storing the key and translating on every frame.
static const char *labelAction(const char *action, const char *timestamp) {
  if (!strcmp(action,"watching")) {
    time_t stamp=isoToTime(timestamp);
    if (stamp!=(time_t)-1 && difftime(time(NULL),stamp)<=10.0*60.0) return i18n("watching now");
    return i18n("assistiu");
  }
  if (!strcmp(action,"watch")||!strcmp(action,"watched")||!strcmp(action,"scrobble")) return i18n("assistiu");
  if (!strcmp(action,"rating")||!strcmp(action,"rated")) return i18n("avaliou");
  if (!strcmp(action,"checkin")||!strcmp(action,"check-in")) return i18n("checked in");
  return i18n("recent activity");
}
static int extractActivities(const char *body_text, SocialData *d, const char *actionDefault) {
  const char *p=strchr(body_text?body_text:"",'['); int n=0; p=p?p+1:NULL;
  while (p&&*p&&n<20) {
    const char *f,*obj,*ep; Activity *a; char action[32]="",timestamp[40]="",imdb[24]="";
    while(*p&&(unsigned char)*p<=' ')p++; if(*p!='{')break; f=js_end(p);
    a=&d->activities[n]; memset(a,0,sizeof *a);
    snprintf(a->person,sizeof a->person,"%s",d->person.socialName[0]?d->person.socialName:d->person.socialSlug);
    if(!fieldInside(p,f,"action",action,sizeof action)||!action[0])snprintf(action,sizeof action,"%s",actionDefault?actionDefault:"watch");
    if(!fieldInside(p,f,"timestamp",timestamp,sizeof timestamp))fieldInside(p,f,"watched_at",timestamp,sizeof timestamp);
    snprintf(a->action,sizeof a->action,"%s",labelAction(action,timestamp)); scheduleLocal(timestamp,a->schedule,sizeof a->schedule);
    obj=strstr(p,"\"show\""); if(!obj||obj>=f)obj=strstr(p,"\"movie\"");
    if(!obj||obj>=f){p=js_next(f);continue;} obj=strchr(obj,'{'); if(!obj||obj>=f){p=js_next(f);continue;}
    {const char *fo=js_end(obj);js_text(obj,fo,"title",a->title_text,sizeof a->title_text);js_text(obj,fo,"imdb",imdb,sizeof imdb);}
    ep=strstr(p,"\"episode\"");
    if(ep&&ep<f){const char *eo=strchr(ep,'{'),*ef=eo?js_end(eo):NULL;int t=eo?(int)js_num(eo,ef,"season",0):0,e=eo?(int)js_num(eo,ef,"number",0):0;char name_str[100]="";
      if(eo&&ef)js_text(eo,ef,"title",name_str,sizeof name_str);snprintf(a->detail,sizeof a->detail,i18n("S%dE%d%s%s"),t,e,name_str[0]?" · ":"",name_str);
    } else snprintf(a->detail,sizeof a->detail,"Filme");   /* chave inteira: text.c traduz no desenho */
    if(!imdb[0]){p=js_next(f);continue;} snprintf(a->imdb,sizeof a->imdb,"%s",imdb);
    snprintf(a->poster,sizeof a->poster,"https://images.metahub.space/poster/medium/%s/img",imdb); n++; p=js_next(f);
  }
  return n;
}
static void *load(void *arg) {
  SocialTask *t=arg; SocialData *d=calloc(1,sizeof *d); const char *cab[4]; char aut[200],key2[140],url[512],*body;
  if(!d){free(t);return NULL;} d->gen=t->gen;d->person=t->person;d->state=SOCIAL_UNAVAILABLE;
  if(!slugValid(d->person.socialSlug)||!trakt_headers(cab,aut,sizeof aut,key2,sizeof key2))d->state=!trakt_active()?SOCIAL_DISCONNECTED:SOCIAL_UNAVAILABLE;
  else {
    snprintf(url,sizeof url,"https://api.trakt.tv/users/%s?extended=full",d->person.socialSlug); body=net_download_with(url,10,cab);
    if(!body)d->state=SOCIAL_UNAVAILABLE;
    else {js_text(body,NULL,"name",d->person.socialName,sizeof d->person.socialName);js_text(body,NULL,"about",d->bio,sizeof d->bio);js_text(body,NULL,"location",d->local,sizeof d->local);
      {const char *av=strstr(body,"\"avatar\"");if(av)js_text(av,NULL,"full",d->person.socialAvatar,sizeof d->person.socialAvatar);}free(body);
      snprintf(url,sizeof url,"https://api.trakt.tv/users/%s/activities?limit=20&extended=full",d->person.socialSlug);body=net_download_with(url,12,cab);
      if(body&&strchr(body,'[')){d->n=extractActivities(body,d,"watch");d->state=d->n?SOCIAL_READY:SOCIAL_NO_ACTIVITY;free(body);}
      else {free(body);snprintf(url,sizeof url,"https://api.trakt.tv/users/%s/history?limit=20&extended=full",d->person.socialSlug);body=net_download_with(url,12,cab);
        if(body&&strchr(body,'[')){d->n=extractActivities(body,d,"watch");d->state=d->n?SOCIAL_READY:SOCIAL_NO_ACTIVITY;}else d->state=SOCIAL_PRIVATE;free(body);}
    }
  }
  pthread_mutex_lock(&lock);if(d->gen==gen){ready=*d;hasReady=1;}pthread_mutex_unlock(&lock);free(d);free(t);return NULL;
}
static void openInner(const CatItem *person, int preserve) {
  SocialTask *t; pthread_t thread; CatItem copy; memset(&copy,0,sizeof copy);if(person)copy=*person;
  SocialData prev=data;
  pthread_mutex_lock(&lock);gen++;hasReady=0;
  if(preserve)data=prev;else data=(SocialData){0};
  data.gen=gen;data.person=copy;data.state=preserve?SOCIAL_UPDATING:SOCIAL_LOADING;pthread_mutex_unlock(&lock);
  quit=0;selected=0;chosen=-1;t=malloc(sizeof *t);if(!t){data.state=SOCIAL_UNAVAILABLE;return;}t->gen=gen;t->person=copy;
  if(pthread_create(&thread,NULL,load,t)==0)pthread_detach(thread);else{free(t);data.state=SOCIAL_UNAVAILABLE;}
}
void social_open(const CatItem *person) { openInner(person,0); }
int social_wants_quit(void){int v=quit;quit=0;return v;}
SocialState social_state(void){return data.state;}
void social_event(const SDL_Event *e){SDL_Keycode k;if(!e||e->type!=SDL_KEYDOWN)return;k=e->key.keysym.sym;
  if(k==SDLK_ESCAPE||k==SDLK_AC_BACK||k==SDLK_BACKSPACE||k==SDLK_LEFT){quit=1;return;}if(k==SDLK_UP&&selected>0)selected--;if(k==SDLK_DOWN&&selected+1<data.n)selected++;
  if(k==SDLK_r && data.state!=SOCIAL_LOADING && data.state!=SOCIAL_UPDATING){openInner(&data.person,1);return;}
  if(k==SDLK_RETURN||k==SDLK_KP_ENTER){if(data.state==SOCIAL_PRIVATE||data.state==SOCIAL_UNAVAILABLE||data.state==SOCIAL_DISCONNECTED||data.state==SOCIAL_STALE){openInner(&data.person,1);return;}if((data.state==SOCIAL_READY||data.state==SOCIAL_UPDATING)&&selected>=0&&selected<data.n&&data.activities[selected].imdb[0])chosen=selected;}
}
int social_item_selected(SocialItemSelected *out2){if(chosen<0||chosen>=data.n)return 0;if(out2){snprintf(out2->imdb,sizeof out2->imdb,"%s",data.activities[chosen].imdb);snprintf(out2->title_text,sizeof out2->title_text,"%s",data.activities[chosen].title_text);}chosen=-1;return 1;}
void social_update(float dt,Uint32 now){(void)dt;(void)now;pthread_mutex_lock(&lock);if(hasReady){SocialData new_one=ready;if((new_one.state==SOCIAL_PRIVATE||new_one.state==SOCIAL_UNAVAILABLE||new_one.state==SOCIAL_DISCONNECTED)&&data.n>0){new_one.n=data.n;memcpy(new_one.activities,data.activities,sizeof new_one.activities);new_one.state=SOCIAL_STALE;}data=new_one;hasReady=0;if(selected>=data.n)selected=data.n?data.n-1:0;}pthread_mutex_unlock(&lock);}
static void text(TxtStyle style,const char *s,float x,float y,float w,int color){txt_draw(txt_line_cut(style,s?s:"",color,color,color,255,w),x,y);}
static const char *stateText(SocialState state){switch(state){case SOCIAL_LOADING:return "Loading activity…";case SOCIAL_UPDATING:return "Refreshing · previous activity kept";case SOCIAL_STALE:return "Refresh unavailable · showing previous activity";case SOCIAL_NO_ACTIVITY:return "No public activity yet";case SOCIAL_PRIVATE:return "Private or unshared activity";case SOCIAL_DISCONNECTED:return "Trakt disconnected";case SOCIAL_UNAVAILABLE:return "Service unavailable";default:return "Recent activity";}}
// THE FIXED RAIL PUSHES THE SCREEN (26/09). The two columns were measured for
// the full screen (profile at 96, activity from 656 to 1800); with the rail
// pinned, the profile column was born underneath it. Everything moves `R` to the
// right and the activity column SHRINKS from the left: the right edge stays at
// 1800, and the title + detail (the third column) narrows in the same proportion.
void social_draw(Uint32 now){(void)now;float R=settings_rail_width_pinned(),lx=96+R,rx=656+R,rw=1120-R,k=(1008-R)/1008,tx=rx+116+438*k,tw=500*k,cw=430*k;
  gfx_color((GfxRect){0,0,NV_SCREEN_W,NV_SCREEN_H},0,NV_COLOR_BG_R,NV_COLOR_BG_G,NV_COLOR_BG_B,1);text(TXT_CAPTION,"AMONG FRIENDS",lx,56,550,179);
  {GfxRect av={lx,132,176,176};GLuint tex=data.person.socialAvatar[0]?tex_get_larg(data.person.socialAvatar,220):0;gfx_color(av,.5f,.15f,.16f,.18f,1);if(tex){gfx_tex_aspect_current=tex_aspect(data.person.socialAvatar);gfx_rect(av,tex,GFX_AVATAR,0,0,0,0,1,1,1,1);gfx_tex_aspect_current=0;}else gfx_icon((GfxRect){lx+52,184,72,72},"menu_profile",.8f,.81f,.83f,1);}
  if(data.person.socialName[0])text(TXT_TITLE2,data.person.socialName,lx,346,480,245);else if(data.state==SOCIAL_UNAVAILABLE||data.state==SOCIAL_DISCONNECTED)text(TXT_TITLE2,"Profile unavailable",lx,346,480,245);if(data.person.socialSlug[0]){char u[160];snprintf(u,sizeof u,"@%s",data.person.socialSlug);text(TXT_CALLOUT,u,lx,416,480,179);}if(data.local[0])text(TXT_CAPTION,data.local,lx,470,480,179);if(data.bio[0])txt_block(TXT_CAPTION,data.bio,210,210,210,lx,524,480,32,1,8);
  text(TXT_CAPTION,"Trakt · public profile",lx,900,480,179);text(TXT_CAPTION,"← Back",lx,970,480,235);text(TXT_TITLE3,"Recent activity",rx,64,rw+30,245);text(TXT_CAPTION,"Person · action · title · time",rx,122,rw+30,179);
  if(data.state==SOCIAL_LOADING){for(int i=0;i<4;i++)gfx_color((GfxRect){rx,210+i*170,rw,134},.06f,.12f,.125f,.14f,1);text(TXT_CAPTION,stateText(data.state),rx+24,248,rw-70,210);return;}
  if(data.state!=SOCIAL_READY&&data.state!=SOCIAL_UPDATING&&data.state!=SOCIAL_STALE){text(TXT_TITLE3,stateText(data.state),rx,236,rw,235);if(data.state==SOCIAL_PRIVATE||data.state==SOCIAL_UNAVAILABLE||data.state==SOCIAL_DISCONNECTED)text(TXT_CALLOUT,"OK or R · try again",rx,310,rw,235);return;}
  { int start = selected > 3 ? selected - 3 : 0;
    for (int i = start; i < data.n && i < start + 5; i++) {
      Activity *a=&data.activities[i]; float y=196+(i-start)*154;
      if(i==selected)gfx_color((GfxRect){rx-16,y-12,rw+40,144},.07f,.18f,.185f,.20f,1);
      if(a->poster[0]){GLuint p=tex_get_larg(a->poster,96);if(p){gfx_tex_aspect_current=tex_aspect(a->poster);gfx_rect((GfxRect){rx,y,96,134},p,GFX_CARD,0,0,0,.055f,0,0,0,1);gfx_tex_aspect_current=0;}}
      text(TXT_MINI,a->person,rx+116,y+4,cw,179);text(TXT_CALLOUT,a->action,rx+116,y+36,cw,235);text(TXT_CAPTION,a->title_text,tx,y+4,tw,245);text(TXT_CAPTION,a->detail,tx,y+42,tw,179);if(a->schedule[0])text(TXT_MINI,a->schedule,tx,y+82,tw,179);
    }
  }
  text(TXT_MINI,data.state==SOCIAL_STALE?"Update unavailable · showing previous activity · OK: try again":"OK · open title   ·   Back · close",rx,1000,rw,190);
}
