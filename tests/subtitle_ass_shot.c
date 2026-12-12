// Captures of the ASS subtitle overlay (#92, phase 2): \an8 at the top, line
// at the bottom, \pos, emphasis and the file's color even with another color chosen in the app.
// Outside the suite (needs a GL window and a human eye). The player's time
// moves in JUMPS of 10 s (SDLK_RIGHT), which is the only clock without video.
//
//   bash tests/subtitle_ass_shot.sh /tmp/nuvio-legass
#include "catalog.h"
#include "player.h"
#include "tracks.h"
#include "subtitle.h"
#include "ass_render.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "episodes.h"
#include "streams.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Hidden window and drawing into an FBO (explorar_shot pattern): nothing shows up
// on the screen of whoever runs it.
static GLuint fbo, fboTex;

static int capture(const char *name_str, SDL_Window *win) {
  int i;
  for (i = 0; i < 40; i++) {
    SDL_PumpEvents(); txt_new_frame(); tex_new_frame(); tex_pump(6);
    player_update(1.f / 60, SDL_GetTicks()); episodes_update(1.f / 60);
    stream_sheet_update(1.f / 60, SDL_GetTicks()); tracks_update(1.f / 60, SDL_GetTicks());
    glBindFramebuffer(GL_FRAMEBUFFER, fbo); glViewport(0, 0, 1920, 1080);
    glClearColor(.10f, .12f, .16f, 1); glClear(GL_COLOR_BUFFER_BIT);
    player_draw(SDL_GetTicks());
    (void)win;
    SDL_Delay(2); /* gives time to the libass bitmap worker */
  }
  { SDL_Surface *s = SDL_CreateRGBSurface(0, 1920, 1080, 24, 0xff, 0xff00, 0xff0000, 0);
    glFinish(); glBindFramebuffer(GL_FRAMEBUFFER, fbo); glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, 1920, 1080, GL_RGB, GL_UNSIGNED_BYTE, s->pixels);
    // GL reads from bottom to top.
    { int y; unsigned char *p = s->pixels, *t = malloc((size_t)s->pitch);
      for (y = 0; y < 540; y++) { memcpy(t, p + y * s->pitch, (size_t)s->pitch);
        memcpy(p + y * s->pitch, p + (1079 - y) * s->pitch, (size_t)s->pitch);
        memcpy(p + (1079 - y) * s->pitch, t, (size_t)s->pitch); } free(t); }
    // With the OSD hidden, the white line stays at the bottom. The color chosen in the
    // app does not replace the ASS colors, but the subtitle must still be drawn.
    { int live = 0, x, y;
      for (y = 760; y < 1080; y++) for (x = 0; x < 1920; x++) {
        Uint8 *px = (Uint8 *)s->pixels + y * s->pitch + x * 3;
        Uint32 pix = (Uint32)px[0] | ((Uint32)px[1] << 8) | ((Uint32)px[2] << 16);
        Uint8 r, g, b; SDL_GetRGB(pix, s->format, &r, &g, &b);
        if (r > 160 || g > 160 || b > 160) live++;
      }
      SDL_SaveBMP(s, name_str); SDL_FreeSurface(s); printf("captura: %s\n", name_str); return live; }
  }
  printf("captura: %s\n", name_str);
  return 0;
}

static void hideControls(void) {
  Uint32 base = SDL_GetTicks() + 5001u;
  int i;
  for (i = 0; i < 80; i++) player_update(1.f / 60.f, base + (Uint32)i * 16u);
  assert(!player_controls_visible());
}
// Without video the player's clock is `posSec += dt` while playing; a large dt
// is a jump. (SDLK_RIGHT with the bar standing moves the focus, not the time.)
static void advance(float sec) { player_update(sec, SDL_GetTicks()); }
static char *read_in(const char *name_str) {
  FILE *f = fopen(name_str, "rb"); long n; char *s;
  assert(f); fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
  s = malloc((size_t)n + 1); assert(fread(s, 1, (size_t)n, f) == (size_t)n); s[n] = 0; fclose(f);
  return s;
}

int main(int argc, char **argv) {
  const char *out2 = argc > 1 ? argv[1] : "/tmp/nuvio-legass";
  char name_str[600], *body_text;
  const char *en = getenv("NUVIO_SHOT_EN");
  SDL_SetHint("SDL_MAC_BACKGROUND_APP", "1");
  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  SDL_Window *w = SDL_CreateWindow("Nuvio: ASS subtitle", 0, 0, 64, 64, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN); assert(w);
  SDL_GLContext gl = SDL_GL_CreateContext(w); assert(gl); SDL_GL_SetSwapInterval(0);
  glGenTextures(1, &fboTex); glBindTexture(GL_TEXTURE_2D, fboTex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1920, 1080, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  glGenFramebuffers(1, &fbo); glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fboTex, 0);
  assert(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
  glViewport(0, 0, 1920, 1080); gfx_size_target(1920, 1080); assert(gfx_start());
  assert(txt_start("deploy/app", 1)); tex_start(64);
  gfx_icons_dir("deploy/app/art");

  { CatItem c; memset(&c, 0, sizeof c);
    snprintf(c.kind, sizeof c.kind, "movie"); snprintf(c.title_text, sizeof c.title_text, "Anime de teste");
    // NUVIO_SHOT_EN=1: extra capture for the release notes, with a package
    // art as the player background in place of the flat background.
    if (en && *en == '1') snprintf(c.backdrop, sizeof c.backdrop, "deploy/app/art/19.jpg");
    cat_set(&c, 1); }
  player_open(0, NULL);
  // "Dead source that came back": it is the only public path that makes the player
  // PLAY without video, and while playing the time moves.
  player_error_source(); player_clear_error_source();
  // Sheet factory default and color NOT touched: the file decides the color.
  *player_sub_style() = (VideoSubtitleStyle){ 100, 0, 0, 5, 2, 0, 0, 0 };
  player_sub_style_did_play(PLR_SUB_NOTHING);
  body_text = read_in("tests/fixtures/ass/posicionado.ass");
  subtitle_set_body(body_text); free(body_text);
  subtitle_pump();
#ifdef NV_ASS_LIBASS
  assert(ass_render_active());
  assert(ass_render_frame_cpu(9.999)==0);
  assert(ass_render_frame_cpu(10)>0);
  assert(ass_render_frame_cpu(14)==0);
#endif

  // t=11: "Fala embaixo" (base) + "{\an8}Placa traduzida" (topo, amarelo, negrito)
  advance(11.f);
  snprintf(name_str, sizeof name_str, "%s-an8-e-base.bmp", out2); capture(name_str, w);
  player_sub_style()->bold_on = 1;
  player_sub_style_changed();
  snprintf(name_str, sizeof name_str, "%s-medium.bmp", out2); capture(name_str, w);
  player_sub_style()->bold_on = 0;
  player_sub_style_changed();
  // t=21: enfase (\b, \i) numa fala so
  advance(10.f);
  snprintf(name_str, sizeof name_str, "%s-enfase.bmp", out2); capture(name_str, w);
  // \pos(640,100) in 1280x720 -> (960,150) on screen, red. The event lives
  // at 12..13 s: test subtitle shifted to 30..36 s.
  { body_text = read_in("tests/fixtures/ass/posicionado.ass");
    char *q = strstr(body_text, "0:00:12.00,0:00:13.00"); assert(q);
    memcpy(q, "0:00:30.00,0:00:36.00", 21);
    subtitle_set_body(body_text); free(body_text); }
  advance(10.f);
  snprintf(name_str, sizeof name_str, "%s-pos.bmp", out2); capture(name_str, w);
  // THE PERSON TOUCHED THE COLOR (green): in ASS the file's color still holds,
  // including on the yellow sign. Back to t=10.
  player_sub_style()->color = 2; player_sub_style_did_play(PLR_SUB_COLOR);
  { body_text = read_in("tests/fixtures/ass/posicionado.ass");
    char *q = strstr(body_text, "0:00:10.00,0:00:14.00"); assert(q);
    memcpy(q, "0:00:40.00,0:01:00.00", 21);
    q = strstr(q + 21, "0:00:10.00,0:00:14.00"); assert(q);
    memcpy(q, "0:00:40.00,0:01:00.00", 21);
    subtitle_set_body(body_text); free(body_text); }
  advance(10.f);
  snprintf(name_str, sizeof name_str, "%s-cor-da-pessoa.bmp", out2); capture(name_str, w);
  hideControls();
  snprintf(name_str, sizeof name_str, "%s-osd-oculto.bmp", out2);
  { int light = capture(name_str, w); assert(light > 10); printf("hidden subtitle: %d light pixels\n", light); }
  if (en && *en == '1') {
    // Same styles as the fixture, lines in English, OSD already hidden; the
    // time here goes past 40 s, hence the 30..120 s window.
    static const char *ASS_EN =
      "[Script Info]\nScriptType: v4.00+\nPlayResX: 1280\nPlayResY: 720\n\n"
      "[V4+ Styles]\nFormat: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
      "Style: Default,Arial,48,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,0,2,10,10,10,1\n"
      "Style: Letreiro,Arial,40,&H0000FFFF,&H000000FF,&H00000000,&H00000000,1,0,0,0,100,100,0,0,1,2,0,8,10,10,10,1\n\n"
      "[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
      "Dialogue: 0,0:00:30.00,0:02:00.00,Default,,0,0,0,,Something is out there in the fog. {\\i1}Don't open the door.\n"
      "Dialogue: 1,0:00:30.00,0:02:00.00,Letreiro,,0,0,0,,{\\an8}SHELTER - KEEP ALL DOORS CLOSED\n";
    char *c = strdup(ASS_EN);
    subtitle_set_body(c); free(c);
    *player_sub_style() = (VideoSubtitleStyle){ 100, 0, 0, 5, 2, 0, 0, 0 };
    player_sub_style_did_play(PLR_SUB_NOTHING);
    snprintf(name_str, sizeof name_str, "%s-en.bmp", out2); capture(name_str, w);
  }
  // SRT and the embedded text subtitle share this sheet. This image
  // lets us check body, 8vh base and shadow against Enhanced webOS.
  { static const char *SRT =
      "1\n00:00:00,000 --> 00:02:00,000\n"
      "A legenda deve parecer a do Netflix.\n"
      "Uma segunda linha confirma o espaçamento.\n\n";
    subtitle_set_body(SRT);
    *player_sub_style() = (VideoSubtitleStyle){ 100, 0, 0, 5, 2, 0, 0, 0 };
    player_sub_style_changed();
    snprintf(name_str, sizeof name_str, "%s-netflix-srt.bmp", out2); capture(name_str, w);
  }
  { static const char *SRT_LONG =
      "1\n00:00:00,000 --> 00:02:00,000\n"
      "Uma legenda longa deve quebrar entre palavras e continuar inteira na linha seguinte, "
      "respeitando a largura maxima da tela sem colocar reticencias ou cortar o fim desta frase.\n\n";
    subtitle_set_body(SRT_LONG);
    snprintf(name_str, sizeof name_str, "%s-netflix-longa.bmp", out2); capture(name_str, w);
  }
  { static const char *SRT_THREE_LINES =
      "1\n00:00:00,000 --> 00:02:00,000\n"
      "Sou o Lanterna Verde\n"
      "e sou agente do...\n"
      "Lanterna Verde.\n\n";
    subtitle_set_body(SRT_THREE_LINES);
    snprintf(name_str, sizeof name_str, "%s-netflix-refluida.bmp", out2); capture(name_str, w);
  }
  {
    const char *text="Mesmo estilo nas legendas embutidas e externas.\nSegunda linha para conferir a posição.";
    char srt[768],vtt[768],external[600],embedded[600];
    snprintf(srt,sizeof srt,"1\n00:00:00,000 --> 01:00:00,000\n%s\n\n",text);
    snprintf(vtt,sizeof vtt,"WEBVTT\n\n00:00:00.000 --> 01:00:00.000\n%s\n\n",text);
    for(int custom=0;custom<2;custom++) {
      *player_sub_style()=custom?(VideoSubtitleStyle){140,2,2,15,1,1,0,0}:
        (VideoSubtitleStyle){100,0,0,5,2,0,0,0};
      player_sub_style_changed();
      subtitle_set_body(srt);subtitle_pump();assert(!ass_render_active());
      snprintf(external,sizeof external,"%s-style-%d-external.bmp",out2,custom);
      capture(external,w);
      assert(subtitle_install_window(vtt,subtitle_gen()));subtitle_pump();assert(!ass_render_active());
      snprintf(embedded,sizeof embedded,"%s-style-%d-embedded.bmp",out2,custom);
      capture(embedded,w);
      SDL_Surface *a=SDL_LoadBMP(external),*b=SDL_LoadBMP(embedded);assert(a&&b);
      assert(a->w==b->w&&a->h==b->h&&a->pitch==b->pitch);
      assert(!memcmp(a->pixels,b->pixels,(size_t)a->pitch*a->h));
      SDL_FreeSurface(a);SDL_FreeSurface(b);
      printf("PASS: style %s identical pixel by pixel for external SRT and embedded VTT\n",custom?"personalizado":"padrao");
    }
  }
  puts("legenda_ass_shot: ok");
  return 0;
}
