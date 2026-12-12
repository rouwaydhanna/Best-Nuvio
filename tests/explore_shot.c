// Captures the Explorar screen (the sky of stories) WITHOUT a visible window:
// the GL window is born hidden, the drawing goes to an FBO and the frame comes
// out through glReadPixels. Two moments:
//   1. "local": only the synthetic catalog, as it opens without TMDB;
//   2. "cruzado": a ready crossing published by map_publish_test, with titles
//      and posters from the package (deploy/app/art) — the LINKS are example
//      data written here, not a TMDB response.
// Also prints the cost of each captured frame (draws, program switches, area
// filled in full screens, CPU ms in drawing).
#include "explore.h"
#include "map.h"
#include "catalog.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "settings.h"
#include "rail_shot.h"
#include "data.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static GLuint fbo, fboTex;
static const char *out2 = "/tmp/nuvio-explorar";

static void keycode(SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  explore_event(&e);
}

static void frames(int n, const char *name_str) {
  int i;
  rail_shot_apply();
  for (i = 0; i < n; i++) {
    Uint64 t0;
    double ms;
    SDL_PumpEvents();
    txt_new_frame();
    tex_new_frame();
    tex_pump(10);
    gfx_new_frame();
    explore_update(1.0f / 60.0f, SDL_GetTicks());
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, 1920, 1080);
    glClearColor(0.051f, 0.051f, 0.051f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    t0 = SDL_GetPerformanceCounter();
    explore_draw(SDL_GetTicks());
    rail_shot_draw(MENU_EXPLORE);
    glFinish();
    ms = (double)(SDL_GetPerformanceCounter() - t0) * 1000.0 / (double)SDL_GetPerformanceFrequency();
    if (name_str && i == n - 1) {
      unsigned char *pix = malloc(1920 * 1080 * 4);
      SDL_Surface *s;
      char cam[700];
      int y;
      assert(pix);
      glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, pix);
      s = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32, SDL_PIXELFORMAT_RGBA32);
      assert(s);
      for (y = 0; y < 1080; y++)
        memcpy((char *)s->pixels + y * s->pitch, pix + (1079 - y) * 1920 * 4, 1920 * 4);
      snprintf(cam, sizeof cam, "%s-%s.bmp", out2, name_str);
      assert(SDL_SaveBMP(s, cam) == 0);
      SDL_FreeSurface(s);
      free(pix);
      printf("%-14s desenhos=%3d programas=%2d preenchido=%.2f telas cheias=%d cpu=%.2f ms\n",
             name_str, gfx_n_rect, gfx_n_prog, gfx_fill, gfx_n_full, ms);
    }
    SDL_Delay(2);
  }
}

// --- synthetic catalog: package titles and posters ------------------------------

typedef struct { const char *title_text, *genre_name, *meta, *poster, *kind; int rating; } Line;
static const Line CAT[] = {
  { "The Prestige", "Filme  ·  Drama  ·  Mistério", "2006  ·  130 min", "02", "movie", 85 },
  { "Frequency", "Filme  ·  Crime  ·  Drama", "2000  ·  118 min", "05", "movie", 72 },
  { "Prisoners", "Filme  ·  Crime  ·  Drama", "2013  ·  153 min", "09", "movie", 81 },
  { "The Martian", "Filme  ·  Aventura  ·  Drama", "2015  ·  141 min", "12", "movie", 80 },
  { "3 Body Problem", "Série  ·  Ficção científica  ·  Mistério", "2024", "15", "series", 76 },
  { "Lost", "Série  ·  Mistério  ·  Aventura", "2004", "21", "series", 83 },
  { "The Mist", "Série  ·  Ficção científica  ·  Mistério", "2017", "19", "series", 64 },
  { "Maniac", "Série  ·  Comédia  ·  Drama", "2018", "39", "series", 77 },
  { "Project Hail Mary", "Filme  ·  Aventura  ·  Comédia", "2026  ·  157 min", "13", "movie", 84 },
  { "From", "Série  ·  Drama  ·  Terror", "2022", "04", "series", 77 },
  { "Space/Time", "Filme  ·  Ficção científica  ·  Ação", "2025  ·  90 min", "14", "movie", 61 },
  { "Mr. K", "Filme  ·  Drama  ·  Mistério", "2025  ·  96 min", "38", "movie", 66 },
  { "Locke & Key", "Série  ·  Ficção científica  ·  Drama", "2020", "27", "series", 73 },
  { "WandaVision", "Série  ·  Ficção científica  ·  Mistério", "2021", "31", "series", 79 },
  { "Fallout", "Série  ·  Ação  ·  Aventura", "2024", "00", "series", 82 },
  { "Extrapolations", "Série  ·  Drama  ·  Ficção científica", "2023", "17", "series", 60 },
  { "The Umbrella Academy", "Série  ·  Ação  ·  Ficção científica", "2019", "35", "series", 76 },
  { "IT: Welcome to Derry", "Série  ·  Drama  ·  Mistério", "2025", "29", "series", 78 },
};
#define NCAT (int)(sizeof CAT / sizeof CAT[0])

static void poster(char *dst, size_t n, const char *id) {
  snprintf(dst, n, "deploy/app/art/poster/%s.jpg", id);
}

// With NUVIO_SHOT_EN=1 the capture goes into the release notes in English: one
// short phrase per title (our text, not TMDB's) in place of the Portuguese
// measurement text. Without the variable, the measurement text stays.
static const char *SYNOPSIS_EN[] = {
  "Two rival stage magicians push their obsession to a dangerous limit.",
  "A son talks to his late father through an old radio across thirty years.",
  "A father takes the law into his own hands after two girls go missing.",
  "Stranded on Mars, an astronaut has to science his way back home.",
  "A choice made decades ago reaches across space and time to the present.",
  "Survivors of a plane crash find the island is far from deserted.",
  "A strange fog rolls into a small town, and something moves inside it.",
  "Two strangers join a drug trial that promises to fix the mind.",
  "A lone astronaut wakes up far from Earth with no memory of why.",
  "A town no one can leave, and whatever comes out after dark.",
  "A physicist bends time and has to live with the loops he creates.",
  "A photographer checks into a hotel that refuses to let him go.",
  "Three siblings find keys in their family home that unlock magic.",
  "A perfect sitcom suburb starts to crack at the edges.",
  "Two centuries after the bombs, a vault dweller steps outside.",
  "Linked stories of families living through a warming world.",
  "Estranged adopted siblings reunite to stop the end of the world.",
  "A small town in Maine learns what lives beneath its streets.",
};
static const char *synopsisEn(int i) {
  const char *en = getenv("NUVIO_SHOT_EN");
  if (!en || *en != '1') return NULL;
  return i >= 0 && i < (int)(sizeof SYNOPSIS_EN / sizeof SYNOPSIS_EN[0]) ? SYNOPSIS_EN[i] : NULL;
}

static void seedCatalog(void) {
  static CatItem items[NCAT];
  int i;
  memset(items, 0, sizeof items);
  for (i = 0; i < NCAT; i++) {
    CatItem *c = &items[i];
    snprintf(c->imdb, sizeof c->imdb, "tt-exp-%02d", i);
    snprintf(c->kind, sizeof c->kind, "%s", CAT[i].kind);
    snprintf(c->title_text, sizeof c->title_text, "%s", CAT[i].title_text);
    snprintf(c->genre_name, sizeof c->genre_name, "%s", CAT[i].genre_name);
    snprintf(c->meta, sizeof c->meta, "%s", CAT[i].meta);
    poster(c->poster, sizeof c->poster, CAT[i].poster);
    snprintf(c->synopsis, sizeof c->synopsis, "%s",
             "Uma historia de exemplo para medir o corte da sinopse no painel lateral, "
             "com o comprimento de uma sinopse real do TMDB.");
    if (synopsisEn(i)) snprintf(c->synopsis, sizeof c->synopsis, "%s", synopsisEn(i));
    c->rating = CAT[i].rating;
    // The first eight are the "history": watched or in-progress.
    if (i < 8) c->progress = (i % 3 == 0) ? 45 : 96;
  }
  cat_set_all(items, NCAT, NULL, 0);
}

// --- cruzamento de exemplo ------------------------------------------------------

static MapWork work(int i, long tmdb) {
  MapWork o;
  memset(&o, 0, sizeof o);
  o.tmdb = tmdb;
  o.catIndex = i;
  snprintf(o.imdb, sizeof o.imdb, "tt-exp-%02d", i);
  snprintf(o.kind, sizeof o.kind, "%s", CAT[i].kind);
  snprintf(o.title_text, sizeof o.title_text, "%s", CAT[i].title_text);
  poster(o.poster, sizeof o.poster, CAT[i].poster);
  snprintf(o.synopsis, sizeof o.synopsis, "%s",
           "Sinopse de exemplo com o tamanho de uma real, para conferir quantas linhas "
           "cabem no painel e onde o texto corta sem invadir a acao.");
  if (synopsisEn(i)) snprintf(o.synopsis, sizeof o.synopsis, "%s", synopsisEn(i));
  o.year = atoi(CAT[i].meta);
  o.rating = CAT[i].rating;
  o.votes = 5000 + i * 700;
  return o;
}

static void kw(MapSeed *s, long id, const char *name_str) {
  s->kw[s->nKw].id = id;
  snprintf(s->kw[s->nKw].name_str, sizeof s->kw[0].name_str, "%s", name_str);
  s->nKw++;
}
static void gen(MapSeed *s, long id, const char *name_str) {
  s->gen[s->nGen].id = id;
  snprintf(s->gen[s->nGen].name_str, sizeof s->gen[0].name_str, "%s", name_str);
  s->nGen++;
}
static void people(MapSeed *s, long id, const char *name_str, int dir) {
  s->people[s->nPeople].id = id;
  snprintf(s->people[s->nPeople].name_str, sizeof s->people[0].name_str, "%s", name_str);
  s->people[s->nPeople].direction = dir;
  s->nPeople++;
}
static void rec(MapSeed *s, int i) {
  s->rec[s->nRec].o = work(i, 9000 + i);
  s->rec[s->nRec].genres[0] = 18;
  s->rec[s->nRec].genres[1] = 9648;
  s->rec[s->nRec].nGen = 2;
  s->nRec++;
}

static void publishCrossed(void) {
  static MapSeed s[8];
  static MapCredits c[1];
  int i;
  memset(s, 0, sizeof s);
  for (i = 0; i < 8; i++) {
    s[i].work = work(i, 100 + i);
    s[i].when = 1;
    s[i].origin = (i % 3 == 0) ? MAP_ORIGIN_PROGRESS : MAP_ORIGIN_WATCHED;
    gen(&s[i], 18, "Drama");
  }
  gen(&s[0], 9648, "Mystery"); kw(&s[0], 11800, "twist ending"); kw(&s[0], 1, "memory");
  people(&s[0], 6968, "Hugh Jackman", 0); people(&s[0], 525, "Christopher Nolan", 1);
  kw(&s[1], 4379, "time travel"); gen(&s[1], 80, "Crime");
  gen(&s[2], 80, "Crime"); kw(&s[2], 11800, "twist ending"); kw(&s[2], 6149, "small town");
  people(&s[2], 6968, "Hugh Jackman", 0); people(&s[2], 137427, "Denis Villeneuve", 1);
  kw(&s[3], 9882, "space"); gen(&s[3], 12, "Adventure");
  kw(&s[4], 9882, "space"); kw(&s[4], 4379, "time travel"); gen(&s[4], 878, "Science Fiction");
  kw(&s[5], 4379, "time travel"); gen(&s[5], 9648, "Mystery");
  kw(&s[6], 6149, "small town"); gen(&s[6], 878, "Science Fiction");
  kw(&s[7], 1, "memory");
  rec(&s[3], 8); rec(&s[4], 8);            // Project Hail Mary: of the two about space
  rec(&s[6], 9); rec(&s[2], 9);            // From: cidade pequena
  rec(&s[1], 10); rec(&s[5], 10);          // Space/Time: viagem no tempo
  rec(&s[0], 11); rec(&s[2], 11);          // Mr. K
  rec(&s[7], 12); rec(&s[0], 12);          // Locke & Key: memoria
  rec(&s[4], 13); rec(&s[6], 14); rec(&s[5], 15); rec(&s[1], 16); rec(&s[3], 17);
  memset(c, 0, sizeof c);
  c[0].person = 6968;
  c[0].n = 1;
  c[0].works[0] = work(17, 263115);
  snprintf(c[0].works[0].title_text, sizeof c[0].works[0].title_text, "%s", "Logan");
  c[0].works[0].poster[0] = 0;            // no poster in the package: the panel shows the empty state
  c[0].works[0].year = 2017;
  c[0].works[0].rating = 78;
  map_publish_test(s, 8, c, 1);
}

int main(int argc, char **argv) {
  SDL_Window *win;
  SDL_GLContext gl;
  if (argc > 1) out2 = argv[1];
  // Language, accent and animations through the real path (ajustes.txt in the
  // temporary data folder), as in social_shot: NUVIO_SHOT_EN=1 for English,
  // NUVIO_SHOT_THEME=<n> for the accent, NUVIO_SHOT_REDUZ=1 for reduced
  // animations.
  settings_start();
  data_start("deploy/app/art");
  { char path_str[700]; FILE *f;
    const char *en = getenv("NUVIO_SHOT_EN"), *theme = getenv("NUVIO_SHOT_THEME");
    const char *reduces = getenv("NUVIO_SHOT_REDUZ");
    snprintf(path_str, sizeof path_str, "%s/ajustes.txt", data_dir());
    f = fopen(path_str, "w");
    assert(f);
    fprintf(f, "idioma %d\nselected_theme %d\nanimacoes %d\n",
            en && *en == '1', theme && *theme ? atoi(theme) : 2, reduces && *reduces == '1');
    fclose(f);
    settings_dir(data_dir()); }
  // Nothing on the Mac's screen: no Dock icon and hidden window.
  SDL_SetHint("SDL_MAC_BACKGROUND_APP", "1");
  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  win = SDL_CreateWindow("explorar-shot", 0, 0, 64, 64, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
  assert(win);
  gl = SDL_GL_CreateContext(win);
  assert(gl);
  glGenTextures(1, &fboTex);
  glBindTexture(GL_TEXTURE_2D, fboTex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1920, 1080, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  glGenFramebuffers(1, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fboTex, 0);
  assert(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
  glViewport(0, 0, 1920, 1080);
  gfx_size_target(1920, 1080);
  assert(gfx_start());
  assert(txt_start("deploy/app", 1));
  tex_start(64);
  gfx_tex_forget(0);
  seedCatalog();

  explore_start();
  frames(40, "entrada");
  frames(140, "local");

  publishCrossed();
  frames(150, "cruzado");
  keycode(SDLK_LEFT);  frames(50, "foco-esq");
  keycode(SDLK_UP);    frames(50, "foco-cima");
  keycode(SDLK_UP);    frames(50, "foco-cima2");
  keycode(SDLK_RIGHT); frames(50, "foco-dir");
  keycode(SDLK_RIGHT); frames(50, "foco-dir2");
  keycode(SDLK_DOWN);  frames(50, "foco-baixo");
  // The data lives in the bottom right corner: right to the end, then down.
  { int i; for (i = 0; i < 6; i++) keycode(SDLK_RIGHT); keycode(SDLK_DOWN); keycode(SDLK_DOWN); }
  frames(50, "dado");
  keycode(SDLK_RETURN); frames(40, "giro");
  frames(120, "sorteado");

  puts("explorar_shot: capturas gravadas");
  explore_end();
  tex_end();
  txt_end();
  gfx_end();
  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(win);
  IMG_Quit();
  SDL_Quit();
  return 0;
}
