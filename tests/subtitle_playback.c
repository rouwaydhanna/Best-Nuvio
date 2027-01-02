#include "video_mac.h"
#include "subtitle_engine.h"
#include "subtitle.h"
#include "ass_render.h"
#include "gfx.h"
#include <SDL2/SDL.h>
#include <assert.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
// All of Roroflix through NordVPN is off here: every address goes as it is.
int live_relay_way(const char *url, const char *headers, char *dst, unsigned size) { (void)headers; snprintf(dst, size, "%s", url); return 1; }
static const char *source;
float gfx_tex_aspect_current;
void gfx_rect(GfxRect r,GLuint t,GfxMode m,float f,float x,float y,float rad,float cr,float cg,float cb,float ca){(void)r;(void)t;(void)m;(void)f;(void)x;(void)y;(void)rad;(void)cr;(void)cg;(void)cb;(void)ca;}
void gfx_tex_forget(GLuint t){(void)t;}
const char *video_url_current(void){return source;}
void video_choose_subtitle(int i){mac_video_choose_subtitle(i);}
const VideoTrack *video_subtitle(int i){return mac_video_subtitle(i);}
int video_subtitle_ordinal_mkv(int i){const VideoTrack *f=mac_video_subtitle(i);return f?f->ordinalMkv:-1;}
int video_mkv_probed(void){return 2;}
void video_probe_mkv_now(void){}
static int own;                        // the film player of our own, where the TV draws nothing
int video_own(void){return own;}
static void tick(void){subtitle_engine_tick(mac_video_pos(),0);SDL_Delay(5);}
int main(int argc,char **argv){
  assert(argc==3);source=argv[1];assert(SDL_Init(SDL_INIT_TIMER)==0);assert(mac_video_play(source,""));
  Uint64 deadline=SDL_GetTicks64()+5000;
  while(!mac_video_ready()&&SDL_GetTicks64()<deadline)SDL_Delay(5);
  assert(mac_video_ready());
  own=!strcmp(argv[2],"alone");
  int many=!strcmp(argv[2],"many"),embeddedIndex=many?42:0;
  if(many)assert(mac_video_n_subtitle()==43);
  subtitle_engine_select(embeddedIndex,NULL);
  Uint64 asked=SDL_GetTicks64();deadline=asked+8000;
  if(own) {
    /* Refused for good, and no TV to fall back on: that is said, once. */
    int told=0;
    deadline=asked+20000;
    while(!told&&SDL_GetTicks64()<deadline){tick();told=subtitle_engine_take_error();assert(!subtitle_engine_native()&&mac_video_subtitle_current()<0);}
    assert(told&&SDL_GetTicks64()-asked>=4000);
    for(int i=0;i<100;i++){tick();assert(!subtitle_engine_take_error()&&!subtitle_engine_native());}
    mac_video_stop();SDL_Quit();puts("PASS alone: a track nobody can draw is told");return 0;
  }
  if(!strcmp(argv[2],"refused")) {
    /* The app cannot have it: the TV draws, but only after the app's chance. */
    while(!subtitle_engine_native()&&SDL_GetTicks64()<deadline)tick();
    Uint64 waited=SDL_GetTicks64()-asked;
    assert(subtitle_engine_native()&&mac_video_subtitle_current()==embeddedIndex);
    assert(waited>=5000&&!strcmp(subtitle_engine_reason(),"RANGE_UNAVAILABLE 403"));
    mac_video_stop();SDL_Quit();printf("PASS refused: the TV draws after %.1fs\n",waited/1000.0);return 0;
  }
  /* The TV would print {\an8} as text: it must never draw while the app loads. */
  while(subtitle_state()!=SUB_READY&&SDL_GetTicks64()<deadline){tick();assert(!subtitle_engine_native()&&mac_video_subtitle_current()<0);}
  assert(!subtitle_engine_native()&&subtitle_state()==SUB_READY);
  if(!strcmp(argv[2],"busy")) {
    printf("PASS busy: the app has it after %.1fs\n",(SDL_GetTicks64()-asked)/1000.0);
    mac_video_stop();SDL_Quit();return 0;
  }
  if(!strcmp(argv[2],"caps")) {
    char line[768];
    assert(subtitle_text(3,0,line,sizeof line)&&!strcmp(line,"What are you doing, Phil?"));
    assert(subtitle_text(7,0,line,sizeof line)&&!strcmp(line,"I don't know. This is not for you."));
    puts("PASS caps: a built-in track in capital letters is shown in normal ones");
    mac_video_stop();SDL_Quit();return 0;
  }
  int ass=!strcmp(argv[2],"ass");
  assert(ass_render_active()==ass);
  char text[768];double first=-1;
  while(mac_video_pos()<3.0){
    tick();double pos=mac_video_pos();
    if(subtitle_text(pos,0,text,sizeof text)&&strstr(text,"FIRST")){first=pos;break;}
  }
  assert(first>=2.1&&first<2.15);
  printf("PASS %s: first subtitle at media %.3fs; expected 2.100s; error %.1fms\n",argv[2],first,(first-2.1)*1000);
  SubtitleCue at[2];assert(subtitle_cues(first,0,at,2)==1&&!strcmp(at[0].text,"FIRST")&&at[0].an==8);
  mac_video_pause(1);double paused=mac_video_pos();for(int i=0;i<20;i++)tick();
  assert(fabs(mac_video_pos()-paused)<.02);assert(subtitle_text(mac_video_pos(),0,text,sizeof text));
  if(ass){assert(ass_render_frame_cpu(paused)>0);assert(ass_render_frame_cpu(1)==0);}
  else {
    /* Embedded SubRip and an external copy share text, timing and renderer. */
    assert(!ass_render_active());
    char embedded[768];snprintf(embedded,sizeof embedded,"%s",text);
    const char *external="1\n00:00:02,100 --> 00:00:04,700\n{\\an8}FIRST\n\n2\n00:00:06,000 --> 00:00:08,000\n{/an8}SECOND\n\n";
    subtitle_set_body(external);subtitle_pump();
    assert(!ass_render_active());
    assert(subtitle_text(paused,0,text,sizeof text)&&!strcmp(text,embedded));
    subtitle_engine_select(embeddedIndex,NULL);deadline=SDL_GetTicks64()+8000;
    while(subtitle_state()!=SUB_READY&&SDL_GetTicks64()<deadline)tick();
    assert(!subtitle_engine_native()&&subtitle_state()==SUB_READY&&!ass_render_active());
    puts("PASS: embedded/external SubRip use the same text overlay");
  }
  mac_video_fetch(1);for(int i=0;i<20;i++)tick();assert(!subtitle_text(mac_video_pos(),0,text,sizeof text));
  mac_video_fetch(6.5);for(int i=0;i<20;i++)tick();assert(subtitle_text(mac_video_pos(),0,text,sizeof text)&&!strcmp(text,"SECOND"));
  assert(!subtitle_text(6.2,500,text,sizeof text));assert(subtitle_text(6.6,500,text,sizeof text));
  subtitle_engine_select(-1,NULL);assert(subtitle_state()==SUB_OFF);assert(!subtitle_text(6.5,0,text,sizeof text));
  subtitle_engine_select(embeddedIndex,NULL);subtitle_engine_reset();for(int i=0;i<20;i++)tick();assert(subtitle_state()==SUB_OFF);
  mac_video_stop();SDL_Quit();puts("PASS: real media clock, pause, backwards/forwards seek, libass, delay and selection ownership");return 0;
}
