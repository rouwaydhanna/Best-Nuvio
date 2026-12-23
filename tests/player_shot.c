// Screenshots of the player with a real local video, for checking the layout
// against the reference without a TV.
//   bash tests/player_shot.sh /tmp/plr "R R D O W"
// Keys: U D L R (arrows), O (OK), B (Back), W (just wait). One capture per key.
#include "data.h"
#include "text.h"
#include "tex_cache.h"
#include "player.h"
#include "catalog.h"
#include "gfx.h"
#include "video.h"
#include "tracks.h"
#include "queue.h"
#include "subtitle_engine.h"
#include "guests.h"
#include "person.h"
#include <stdlib.h>
#include <SDL2/SDL_image.h>
#include <GLES2/gl2.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void frames(int n) {
  for (int i = 0; i < n; i++) {
    txt_new_frame(); gfx_new_frame(); tex_new_frame(); tex_pump(3);
    glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);
    video_pump();
    player_update(1.f / 60.f, SDL_GetTicks());
    player_draw(SDL_GetTicks());
    tracks_update(1.f / 60.f, SDL_GetTicks());
    if (tracks_is_open()) tracks_draw(SDL_GetTicks());
    tracks_time_draw(SDL_GetTicks());
    SDL_Delay(16);
  }
}
static void capture(const char *prefix, int n) {
  char fpath[1024];
  SDL_Surface *out = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32, SDL_PIXELFORMAT_RGBA32);
  unsigned char *raw = malloc(1920 * 1080 * 4);
  glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, raw);
  for (int y = 0; y < 1080; y++)
    memcpy((char *)out->pixels + y * out->pitch, raw + (1079 - y) * 1920 * 4, 1920 * 4);
  snprintf(fpath, sizeof fpath, "%s-%02d.bmp", prefix, n);
  SDL_SaveBMP(out, fpath); SDL_FreeSurface(out); free(raw);
  printf("captura: %s\n", fpath);
}
static void keycode(SDL_Keycode k) {
  SDL_Event e = { 0 };
  e.type = SDL_KEYDOWN; e.key.keysym.sym = k;
  if (tracks_time_event(&e)) return;
  if (tracks_is_open()) tracks_event(&e); else player_event(&e);
  e.type = SDL_KEYUP; if (!tracks_is_open()) player_event(&e);
}
int main(int argc, char **argv) {
  assert(argc >= 4);
  SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER);
  IMG_Init(IMG_INIT_JPG | IMG_INIT_PNG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_Window *w = SDL_CreateWindow("player", 0, 0, 1920, 1080, SDL_WINDOW_OPENGL);
  SDL_GLContext gl = SDL_GL_CreateContext(w); assert(gl);
  glViewport(0, 0, 1920, 1080); gfx_size_target(1920, 1080); assert(gfx_start());
  data_start("deploy/app/art"); assert(txt_start("deploy/app", 1)); tex_start(64);
  { static char abs[1024]; if (realpath("deploy/app/art", abs)) gfx_icons_dir(abs); }
  player_dir("deploy/app/art");
  CatItem item = { 0 };
  snprintf(item.kind, sizeof item.kind, "series");
  snprintf(item.imdb, sizeof item.imdb, "tt0000001");
  snprintf(item.title_text, sizeof item.title_text, "Modern Family");
  snprintf(item.meta, sizeof item.meta, "2009 · 11 seasons");
  item.rating = 85;
  item.nCast = 7;
  snprintf(item.cast[0].name_str, 64, "Ed O'Neill"); snprintf(item.cast[0].role, 64, "Jay Pritchett");
  snprintf(item.cast[1].name_str, 64, "Sofía Vergara"); snprintf(item.cast[1].role, 64, "Gloria Delgado-Pritchett");
  snprintf(item.cast[2].name_str, 64, "Julie Bowen"); snprintf(item.cast[2].role, 64, "Claire");
  snprintf(item.cast[3].name_str, 64, "Ty Burrell"); snprintf(item.cast[3].role, 64, "Phil Dunphy");
  snprintf(item.cast[4].name_str, 64, "Jesse Tyler Ferguson"); snprintf(item.cast[4].role, 64, "Mitchell Pritchett");
  snprintf(item.cast[5].name_str, 64, "Eric Stonestreet"); snprintf(item.cast[5].role, 64, "Cameron Tucker");
  snprintf(item.cast[6].name_str, 64, "Sarah Hyland"); snprintf(item.cast[6].role, 64, "Haley Dunphy");
  item.cast[2].tmdb = 55;   // PLR_PESSOA: her filmography
  // PLR_FILME=1: a movie with two other titles queued, for the Up next panel.
  if (getenv("PLR_FILME")) {
    static CatItem items[3];
    char abs[1024];
    items[0] = item;
    snprintf(items[0].kind, sizeof items[0].kind, "movie");
    snprintf(items[0].title_text, sizeof items[0].title_text, "Ghost in the Shell");
    snprintf(items[1].kind, sizeof items[1].kind, "movie");
    snprintf(items[1].imdb, sizeof items[1].imdb, "tt0000002");
    snprintf(items[1].title_text, sizeof items[1].title_text, "Akira");
    snprintf(items[2].kind, sizeof items[2].kind, "series");
    snprintf(items[2].imdb, sizeof items[2].imdb, "tt0000003");
    snprintf(items[2].title_text, sizeof items[2].title_text, "Cowboy Bebop");
    if (realpath("deploy/app/art/03.jpg", abs)) snprintf(items[1].poster, sizeof items[1].poster, "%s", abs);
    if (realpath("deploy/app/art/07.jpg", abs)) snprintf(items[2].poster, sizeof items[2].poster, "%s", abs);
    cat_set(items, 3);
    queue_load(0);
    queue_toggle("tt0000002", "movie", "Akira");
    queue_toggle("tt0000003", "series", "Cowboy Bebop");
  } else
  cat_set(&item, 1);
  { CatEp eps[3] = { 0 };
    for (int i = 0; i < 3; i++) { eps[i].season = 5; eps[i].episode2 = 18 + i;
      snprintf(eps[i].name_str, sizeof eps[i].name_str, "Episode %d", 18 + i); }
    snprintf(eps[1].name_str, sizeof eps[1].name_str, "A Hard Jay's Night");
    // Up Next card material: still, runtime, air date and synopsis.
    { char abs[1024];
      if (realpath("deploy/app/art/14.jpg", abs)) snprintf(eps[2].thumb, sizeof eps[2].thumb, "%s", abs); }
    snprintf(eps[2].name_str, sizeof eps[2].name_str, "The Last Thanksgiving");
    snprintf(eps[2].duration, sizeof eps[2].duration, "22 min");
    snprintf(eps[2].data, sizeof eps[2].data, "Apr 8, 2020");
    snprintf(eps[2].synopsis, sizeof eps[2].synopsis, "%s",
             "The family gathers one more time, and Jay tries to keep everyone at the table long enough to say what this year meant.");
    cat_set_episodes(0, eps, 3); }
  // PLR_CONVIDADOS=1: guest stars of S5E19 for the Cast panel (TMDB is not
  // reachable offline). Installed before the episode is set, so no request.
  if (getenv("PLR_CONVIDADOS")) {
    Guest g[3] = { 0 };
    char abs[1024];
    snprintf(g[0].name_str, 64, "Nathan Fillion"); snprintf(g[0].role, 64, "Rainer Shine");
    snprintf(g[1].name_str, 64, "Fred Willard"); snprintf(g[1].role, 64, "Frank Dunphy");
    snprintf(g[2].name_str, 64, "Shelley Long"); snprintf(g[2].role, 64, "DeDe Pritchett");
    if (realpath("deploy/app/art/05.jpg", abs)) snprintf(g[1].photo, 512, "%s", abs);
    guests_set("tt0000001", 5, 19, g, 3);
  }
  // PLR_PESSOA=1: Julie Bowen's filmography for OK on her in Cast (TMDB is
  // not reachable offline; same reply shape as /person + combined_credits).
  if (getenv("PLR_PESSOA")) {
    person_set_json(55, "Julie Bowen",
      "{\"name\":\"Julie Bowen\",\"known_for_department\":\"Acting\",\"combined_credits\":{\"cast\":["
      "{\"id\":9500,\"media_type\":\"movie\",\"title\":\"Happy Gilmore\",\"character\":\"Virginia Venit\",\"release_date\":\"1996-02-16\",\"vote_count\":3100},"
      "{\"id\":3,\"media_type\":\"tv\",\"name\":\"Ed\",\"character\":\"Carol Vessey\",\"first_air_date\":\"2000-10-08\",\"vote_count\":120},"
      "{\"id\":4607,\"media_type\":\"tv\",\"name\":\"Lost\",\"character\":\"Sarah Shephard\",\"first_air_date\":\"2004-09-22\",\"vote_count\":4300},"
      "{\"id\":5,\"media_type\":\"tv\",\"name\":\"Boston Legal\",\"character\":\"Denise Bauer\",\"first_air_date\":\"2004-10-03\",\"vote_count\":700},"
      "{\"id\":6,\"media_type\":\"tv\",\"name\":\"Weeds\",\"character\":\"Dr. Audra Kitson\",\"first_air_date\":\"2005-08-07\",\"vote_count\":1100},"
      "{\"id\":22980,\"media_type\":\"tv\",\"name\":\"Watch What Happens Live\",\"character\":\"Self\",\"genre_ids\":[10767],\"vote_count\":9000},"
      "{\"id\":1421,\"media_type\":\"tv\",\"name\":\"Modern Family\",\"character\":\"Claire Dunphy\",\"first_air_date\":\"2009-09-23\",\"vote_count\":5200},"
      "{\"id\":51540,\"media_type\":\"movie\",\"title\":\"Horrible Bosses\",\"character\":\"Rhonda Harken\",\"release_date\":\"2011-07-08\",\"vote_count\":8800},"
      "{\"id\":7,\"media_type\":\"movie\",\"title\":\"Hubie Halloween\",\"character\":\"Violet Valentine\",\"release_date\":\"2020-10-07\",\"vote_count\":1500}"
      "]}}");
  }
  player_open(0, argv[1]);
  if (!getenv("PLR_FILME")) player_set_episode(5, 19);
  frames(240);
  // PLR_LEGENDA=i: picks embedded subtitle i as the Audio and subtitles sheet
  // would (tests/pgs_shot.sh uses it for the PGS track), then waits for it.
  if (getenv("PLR_LEGENDA")) {
    subtitle_engine_select(atoi(getenv("PLR_LEGENDA")), NULL);
    for (int i = 0; i < 40; i++) {
      frames(15);
      if (i > 4 && !subtitle_engine_loading()) break;
    }
  }
  int n = 0;
  capture(argv[2], n++);
  for (int a = 3; a < argc; a++) {
    SDL_Keycode k = 0;
    switch (argv[a][0]) {
      case 'U': k = SDLK_UP; break; case 'D': k = SDLK_DOWN; break;
      case 'L': k = SDLK_LEFT; break; case 'R': k = SDLK_RIGHT; break;
      case 'O': k = SDLK_RETURN; break; case 'B': k = SDLK_ESCAPE; break;
      case 'P': k = SDLK_PAGEUP; break; case 'N': k = SDLK_PAGEDOWN; break;
      case 'Z': k = SDLK_0; break;     // aspect shortcut (cycles, shows the toast)
      case 'T': player_toast("Subtitle delay adjusted", 4500); break;
      case 'W': frames(420); break;   // wait ~7 s (pause screen comes after 5 s)
      default: break;
    }
    if (k) keycode(k);
    { int q = player_asked_tracks(); if (q) tracks_open_em(q == 2 ? 1 : 0); }
    frames(40);
    capture(argv[2], n++);
  }
  return 0;
}
