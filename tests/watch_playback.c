/* Real backend → player resume → pause/exit → portable repository.
 * The stream uses the anthology's S4 coordinate; cloud identity stays S1. */
#include "player.h"
#include "video.h"
#include "catalog.h"
#include "progress.h"
#include "profiles.h"
#include "data.h"
#include "series_alias.h"
#include "settings.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <math.h>
// Resuming starts a few seconds before the saved point (PLR_RESUME_BACK_SEC).
#define BACK 7.0
static void tick(void){SDL_PumpEvents();player_update(.005f,SDL_GetTicks());SDL_Delay(5);}
int main(int argc,char **argv){
 assert(argc==2);SDL_SetHint("SDL_MAC_BACKGROUND_APP","1");
 assert(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_TIMER)==0);IMG_Init(IMG_INIT_PNG|IMG_INIT_JPG);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
 SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,SDL_GL_CONTEXT_PROFILE_ES);SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,2);SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,0);
#endif
 SDL_Window *w=SDL_CreateWindow("watch playback test",0,0,64,64,SDL_WINDOW_OPENGL|SDL_WINDOW_HIDDEN);assert(w);
 SDL_GLContext gl=SDL_GL_CreateContext(w);assert(gl);gfx_size_target(1920,1080);assert(gfx_start());
 assert(txt_start("deploy/app",1));tex_start(64);data_start(NULL);settings_dir(data_dir());player_dir(data_dir());profiles_set_active(1);
 ProgLog remote={.profile=1,.season=1,.episode2=1,.posSec=30,.durSec=0,.percent=0,.lastWatchedMs=1700000000000};
 snprintf(remote.contentId,sizeof remote.contentId,"tmdb:299939");strcpy(remote.kind,"series");strcpy(remote.title_text,"Monstro: A História de Lizzie Borden");strcpy(remote.poster,"lizzie.jpg");
 assert(prog_apply_remote(&remote));
 CatItem *item=calloc(1,sizeof *item);assert(item);strcpy(item->imdb,remote.contentId);strcpy(item->kind,remote.kind);strcpy(item->title_text,remote.title_text);strcpy(item->poster,remote.poster);
 item->season=item->episode2=1;item->posSec=30;item->resumeManaged=1;series_alias_apply(item);cat_set(item,1);free(item);
 player_open(0,argv[1]);player_set_episode(4,1);
 Uint64 deadline=SDL_GetTicks64()+7000;
 while(SDL_GetTicks64()<deadline && (!video_ready() || video_pos()<30-BACK))tick();
 assert(video_ready() && video_pos()>=30-BACK && video_pos()<32-BACK);
 int t=0,e=0;player_episode_current(&t,&e);assert(t==4&&e==1);
 video_fetch(45);for(int i=0;i<80;i++)tick();video_pause(1);for(int i=0;i<50;i++)tick();
 ProgLog saved;assert(prog_by_key("tmdb:299939_s1e1",&saved));
 assert(saved.season==1&&saved.episode2==1&&saved.posSec>=45&&saved.posSec<47&&saved.durSec>119);
 assert(!strcmp(saved.contentId,"tmdb:299939")&&!strcmp(saved.poster,"lizzie.jpg")&&saved.pending);
 double position=saved.posSec;player_end();prog_invalidate();assert(prog_by_key("tmdb:299939_s1e1",&saved));assert(fabs(saved.posSec-position)<.1);
 player_open(0,argv[1]);player_set_episode(4,1);deadline=SDL_GetTicks64()+7000;
 while(SDL_GetTicks64()<deadline && (!video_ready() || video_pos()<position-BACK-.1))tick();
 assert(video_ready()&&fabs(video_pos()-(position-BACK))<1);
 video_pause(1);player_end();
 puts("PASS: actual player resumes unknown-duration remote state, saves pause/exit, reloads exact position and preserves Lizzie identity/art + S1 cloud coordinates");
 fflush(stdout);_exit(0);   // detached threads are still working
}
