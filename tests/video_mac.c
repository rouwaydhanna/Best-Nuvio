#include "video_mac.h"
#include "gfx.h"
#include <SDL2/SDL.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

// The test exercises the decoder without a GL window; the real app supplies
// the frame drawing with gfx_rect on the main thread.
void gfx_rect(GfxRect r, GLuint t, GfxMode m, float f, float px, float py,
              float ra, float cr, float cg, float cb, float ca) {
  (void)r; (void)t; (void)m; (void)f; (void)px; (void)py;
  (void)ra; (void)cr; (void)cg; (void)cb; (void)ca;
}
void gfx_tex_forget(GLuint tex) { (void)tex; }

int main(int argc, char **argv) {
  assert(argc == 2);
  assert(SDL_Init(SDL_INIT_TIMER) == 0);
  assert(mac_video_play(argv[1], ""));
  Uint64 until = SDL_GetTicks64() + 3000;
  while (!mac_video_ready() && !mac_video_failed() && SDL_GetTicks64() < until)
    SDL_Delay(10);
  assert(mac_video_ready() && !mac_video_failed());
  assert(mac_video_width() == 320 && mac_video_height() == 180);
  assert(mac_video_duration() > 4.8 && mac_video_duration() < 5.2);
  assert(mac_video_n_subtitle() == 1);
  assert(mac_video_subtitle(0));
  mac_video_choose_subtitle(0);
  assert(mac_video_subtitle_current() == 0);

  SDL_Delay(150);
  double before = mac_video_pos();
  mac_video_pause(1);
  SDL_Delay(150);
  assert(mac_video_pos() - before < 0.05);
  mac_video_fetch(2.0);
  SDL_Delay(100);
  assert(mac_video_pos() > 1.95 && mac_video_pos() < 2.10);
  mac_video_pause(0);
  SDL_Delay(500);
  assert(mac_video_pos() > 2.15);
  { char text[768] = "";
    assert(mac_video_subtitle_native(text, sizeof text));
    assert(strstr(text, "Teste embutido"));
    mac_video_choose_subtitle(-1);
    assert(!mac_video_subtitle_native(text, sizeof text)); }

  mac_video_stop();
  assert(!mac_video_active());
  SDL_Quit();
  puts("PASS: Mac video opens, decodes, shows embedded subtitle, pauses, seeks and closes");
  return 0;
}
