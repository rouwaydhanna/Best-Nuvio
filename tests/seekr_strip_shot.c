#include "data.h"
#include "seekr_view.h"
#include "text.h"
#include "tex_cache.h"
#include "player.h"
#include "catalog.h"
#include <assert.h>
// Exercise the real sprite crop/cache with an offline transport. Production
// has no fixture hooks, and this cannot spend the user's Seekr API quota.
#define net_download_bin_measured_control seekr_fixture_download
#include "../src/seekr.c"
#undef net_download_bin_measured_control
static const char *sheetFile;
static SDL_atomic_t downloads;
static int playerShot;
char *seekr_fixture_download(const char *url,int seconds,const char *const *headers,
                          const NetControl *ctl,long *size,NetMeasure *med) {
  (void)url;(void)seconds;(void)headers;(void)ctl;
  SDL_AtomicAdd(&downloads,1);SDL_Delay(60);
  FILE *f=fopen(sheetFile,"rb");assert(f);fseek(f,0,SEEK_END);*size=ftell(f);rewind(f);
  char *bytes=malloc(*size);assert(bytes);assert(fread(bytes,1,*size,f)==(size_t)*size);fclose(f);
  med->status=200;return bytes;
}
static void metadata(void) {
  seekr_prepare(NULL,0,0,0);
  cues=calloc(10,sizeof *cues);assert(cues);nCues=10;scale=2;
  for(int i=0;i<10;i++) {
    cues[i]=(SeekrCue){.start=i*30,.end_pos=(i+1)*30,.x=i*320,.w=320,.h=180};
    snprintf(cues[i].url,sizeof cues[i].url,"https://sprites.seekr.tv/fixture/sheet.jpg");
  }
}
static int wait_(double pos,SeekrPreview q[SEEKR_PREVIEWS]) {
  Uint32 deadline=SDL_GetTicks()+4000;int ready=0;
  do {
    seekr_pump();assert(seekr_track(pos,q));ready=1;
    for(int i=0;i<SEEKR_PREVIEWS;i++)if(q[i].valid && !q[i].tex)ready=0;
    SDL_Delay(5);
  }while(!ready && (Sint32)(deadline-SDL_GetTicks())>0);
  assert(ready);return ready;
}
static void capture(const char *prefix,const char *suffix,const SeekrPreview q[SEEKR_PREVIEWS],double pos) {
  char file[1024];snprintf(file,sizeof file,"%s-%s.bmp",prefix,suffix);
  for(int frame=0;frame<(playerShot?80:8);frame++) {
    txt_new_frame();gfx_new_frame();glClearColor(.015f,.023f,.038f,1);glClear(GL_COLOR_BUFFER_BIT);
    if(playerShot){player_update(1.f/60.f,SDL_GetTicks());player_draw(SDL_GetTicks());}
    else seekr_view_draw(q,pos,9077,903,1,.86f,.065f,.12f,1);
  }
  SDL_Surface *out=SDL_CreateRGBSurfaceWithFormat(0,1920,1080,32,SDL_PIXELFORMAT_RGBA32);
  unsigned char *raw=malloc(1920*1080*4);assert(out && raw);
  glReadPixels(0,0,1920,1080,GL_RGBA,GL_UNSIGNED_BYTE,raw);
  for(int y=0;y<1080;y++)memcpy((char *)out->pixels+y*out->pitch,raw+(1079-y)*1920*4,1920*4);
  assert(SDL_SaveBMP(out,file)==0);SDL_FreeSurface(out);free(raw);assert(glGetError()==GL_NO_ERROR);
  printf("capture: %s\n",file);
}
int main(int argc,char **argv) {
  assert(argc==3);sheetFile=argv[1];
  SDL_SetHint("SDL_MAC_BACKGROUND_APP","1");assert(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_TIMER)==0);
  IMG_Init(IMG_INIT_JPG|IMG_INIT_PNG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,2);SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  SDL_Window *w=SDL_CreateWindow("Seekr",0,0,64,64,SDL_WINDOW_OPENGL|SDL_WINDOW_HIDDEN);assert(w);
  SDL_GLContext gl=SDL_GL_CreateContext(w);assert(gl);
  GLuint target,fbo;glGenTextures(1,&target);glBindTexture(GL_TEXTURE_2D,target);
  glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,1920,1080,0,GL_RGBA,GL_UNSIGNED_BYTE,NULL);
  glGenFramebuffers(1,&fbo);glBindFramebuffer(GL_FRAMEBUFFER,fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,target,0);
  assert(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);
  glViewport(0,0,1920,1080);gfx_size_target(1920,1080);assert(gfx_start());
  data_start("deploy/app/art");assert(txt_start("deploy/app",1));tex_start(32);
  SeekrPreview q[SEEKR_PREVIEWS];metadata();
  seekr_track(220,q);SDL_Delay(90);seekr_pump();seekr_track(220,q);
  assert(q[2].tex && !q[0].tex && !q[4].tex); // center gets the first download
  wait_(220,q);assert(q[2].seconds==240);GLuint central=q[2].tex;
  assert(SDL_AtomicGet(&downloads)==1);capture(argv[2],"middle",q,220);
  wait_(420,q);wait_(220,q);assert(q[2].tex==central);assert(SDL_AtomicGet(&downloads)==1);
  wait_(0,q);assert(!q[0].valid && !q[1].valid && q[2].seconds==0);capture(argv[2],"start",q,0);
  wait_(540,q);assert(!q[3].valid && !q[4].valid && q[2].seconds==540);capture(argv[2],"end",q,540);
  int count=0;for(int i=0;i<SEEKR_CACHE;i++)if(framesCache[i].tex)count++;
  assert(count<=SEEKR_CACHE);seekr_close();assert(!glIsTexture(central));
  // A slow response from a closed title must not populate the next title.
  metadata();seekr_track(220,q);seekr_close();SDL_Delay(100);seekr_pump();
  for(int i=0;i<SEEKR_CACHE;i++)assert(!framesCache[i].tex);
  puts("PASS: center priority, five distinct neighboring cues, scale, bounded cache, sprite reuse, endpoints and stale response");
  CatItem item={0};snprintf(item.kind,sizeof item.kind,"movie");
  snprintf(item.title_text,sizeof item.title_text,"Fixture Seekr");snprintf(item.meta,sizeof item.meta,"151 min");
  cat_set(&item,1);player_open(0,NULL);player_error_source();player_clear_error_source();
  player_update(210,SDL_GetTicks());
  SDL_Event event={0};event.type=SDL_KEYDOWN;event.key.keysym.sym=SDLK_DOWN;player_event(&event);
  event.key.keysym.sym=SDLK_RIGHT;player_event(&event);
  assert(player_so_bar() && player_focus_in_bar());metadata();wait_(player_pos_sec(),q);
  playerShot=1;capture(argv[2],"player",q,player_pos_sec());
  event.key.keysym.sym=SDLK_DOWN;player_event(&event);assert(!player_focus_in_bar() && !player_so_bar());
  player_end();puts("PASS: integrated player seek layout and return to transport controls");
  tex_end();txt_end();gfx_end();glDeleteFramebuffers(1,&fbo);glDeleteTextures(1,&target);
  SDL_GL_DeleteContext(gl);SDL_DestroyWindow(w);SDL_Quit();return 0;
}
