// Screenshots of the player with a real local video, for checking the layout
// against the reference without a TV.
//   bash tests/player_shot.sh /tmp/plr "R R D O W"
// Keys: U D L R (arrows), O (OK), B (Back), W (just wait). One capture per key.
#include "dados.h"
#include "text.h"
#include "tex_cache.h"
#include "player.h"
#include "catalogo.h"
#include "gfx.h"
#include "video.h"
#include "faixas.h"
#include "fila.h"
#include "subtitle_engine.h"
#include "convidados.h"
#include "pessoa.h"
#include <stdlib.h>
#include <SDL2/SDL_image.h>
#include <GLES2/gl2.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void quadros(int n) {
  for (int i = 0; i < n; i++) {
    txt_novo_quadro(); gfx_novo_quadro(); tex_novo_quadro(); tex_bombear(3);
    glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);
    video_bombear();
    player_atualizar(1.f / 60.f, SDL_GetTicks());
    player_desenhar(SDL_GetTicks());
    faixas_atualizar(1.f / 60.f, SDL_GetTicks());
    if (faixas_aberta()) faixas_desenhar(SDL_GetTicks());
    faixas_tempo_desenhar(SDL_GetTicks());
    SDL_Delay(16);
  }
}
static void captura(const char *prefixo, int n) {
  char arq[1024];
  SDL_Surface *out = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32, SDL_PIXELFORMAT_RGBA32);
  unsigned char *raw = malloc(1920 * 1080 * 4);
  glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, raw);
  for (int y = 0; y < 1080; y++)
    memcpy((char *)out->pixels + y * out->pitch, raw + (1079 - y) * 1920 * 4, 1920 * 4);
  snprintf(arq, sizeof arq, "%s-%02d.bmp", prefixo, n);
  SDL_SaveBMP(out, arq); SDL_FreeSurface(out); free(raw);
  printf("captura: %s\n", arq);
}
static void tecla(SDL_Keycode k) {
  SDL_Event e = { 0 };
  e.type = SDL_KEYDOWN; e.key.keysym.sym = k;
  if (faixas_tempo_evento(&e)) return;
  if (faixas_aberta()) faixas_evento(&e); else player_evento(&e);
  e.type = SDL_KEYUP; if (!faixas_aberta()) player_evento(&e);
}
int main(int argc, char **argv) {
  assert(argc >= 4);
  SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER);
  IMG_Init(IMG_INIT_JPG | IMG_INIT_PNG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_Window *w = SDL_CreateWindow("player", 0, 0, 1920, 1080, SDL_WINDOW_OPENGL);
  SDL_GLContext gl = SDL_GL_CreateContext(w); assert(gl);
  glViewport(0, 0, 1920, 1080); gfx_tamanho_alvo(1920, 1080); assert(gfx_iniciar());
  dados_iniciar("deploy/app/art"); assert(txt_iniciar("deploy/app", 1)); tex_iniciar(64);
  { static char abs[1024]; if (realpath("deploy/app/art", abs)) gfx_icones_dir(abs); }
  player_dir("deploy/app/art");
  CatItem item = { 0 };
  snprintf(item.tipo, sizeof item.tipo, "series");
  snprintf(item.imdb, sizeof item.imdb, "tt0000001");
  snprintf(item.titulo, sizeof item.titulo, "Modern Family");
  snprintf(item.meta, sizeof item.meta, "2009 · 11 seasons");
  item.nota = 85;
  item.nElenco = 3;
  snprintf(item.elenco[0].nome, 64, "Ed O'Neill"); snprintf(item.elenco[0].papel, 64, "Jay Pritchett");
  snprintf(item.elenco[1].nome, 64, "Sofía Vergara"); snprintf(item.elenco[1].papel, 64, "Gloria");
  snprintf(item.elenco[2].nome, 64, "Julie Bowen"); snprintf(item.elenco[2].papel, 64, "Claire");
  item.elenco[2].tmdb = 55;   // PLR_PESSOA: her filmography
  // PLR_FILME=1: a movie with two other titles queued, for the Up next panel.
  if (getenv("PLR_FILME")) {
    static CatItem itens[3];
    char abs[1024];
    itens[0] = item;
    snprintf(itens[0].tipo, sizeof itens[0].tipo, "movie");
    snprintf(itens[0].titulo, sizeof itens[0].titulo, "Ghost in the Shell");
    snprintf(itens[1].tipo, sizeof itens[1].tipo, "movie");
    snprintf(itens[1].imdb, sizeof itens[1].imdb, "tt0000002");
    snprintf(itens[1].titulo, sizeof itens[1].titulo, "Akira");
    snprintf(itens[2].tipo, sizeof itens[2].tipo, "series");
    snprintf(itens[2].imdb, sizeof itens[2].imdb, "tt0000003");
    snprintf(itens[2].titulo, sizeof itens[2].titulo, "Cowboy Bebop");
    if (realpath("deploy/app/art/03.jpg", abs)) snprintf(itens[1].poster, sizeof itens[1].poster, "%s", abs);
    if (realpath("deploy/app/art/07.jpg", abs)) snprintf(itens[2].poster, sizeof itens[2].poster, "%s", abs);
    cat_definir(itens, 3);
    fila_carregar(0);
    fila_alternar("tt0000002", "movie", "Akira");
    fila_alternar("tt0000003", "series", "Cowboy Bebop");
  } else
  cat_definir(&item, 1);
  { CatEp eps[3] = { 0 };
    for (int i = 0; i < 3; i++) { eps[i].temporada = 5; eps[i].episodio = 18 + i;
      snprintf(eps[i].nome, sizeof eps[i].nome, "Episode %d", 18 + i); }
    snprintf(eps[1].nome, sizeof eps[1].nome, "A Hard Jay's Night");
    // Up Next card material: still, runtime, air date and synopsis.
    { char abs[1024];
      if (realpath("deploy/app/art/14.jpg", abs)) snprintf(eps[2].thumb, sizeof eps[2].thumb, "%s", abs); }
    snprintf(eps[2].nome, sizeof eps[2].nome, "The Last Thanksgiving");
    snprintf(eps[2].duracao, sizeof eps[2].duracao, "22 min");
    snprintf(eps[2].data, sizeof eps[2].data, "Apr 8, 2020");
    snprintf(eps[2].sinopse, sizeof eps[2].sinopse, "%s",
             "The family gathers one more time, and Jay tries to keep everyone at the table long enough to say what this year meant.");
    cat_definir_episodios(0, eps, 3); }
  // PLR_CONVIDADOS=1: guest stars of S5E19 for the Cast panel (TMDB is not
  // reachable offline). Installed before the episode is set, so no request.
  if (getenv("PLR_CONVIDADOS")) {
    Convidado g[3] = { 0 };
    char abs[1024];
    snprintf(g[0].nome, 64, "Nathan Fillion"); snprintf(g[0].papel, 64, "Rainer Shine");
    snprintf(g[1].nome, 64, "Fred Willard"); snprintf(g[1].papel, 64, "Frank Dunphy");
    snprintf(g[2].nome, 64, "Shelley Long"); snprintf(g[2].papel, 64, "DeDe Pritchett");
    if (realpath("deploy/app/art/05.jpg", abs)) snprintf(g[1].foto, 512, "%s", abs);
    convidados_definir("tt0000001", 5, 19, g, 3);
  }
  // PLR_PESSOA=1: Julie Bowen's filmography for OK on her in Cast (TMDB is
  // not reachable offline; same reply shape as /person + combined_credits).
  if (getenv("PLR_PESSOA")) {
    pessoa_definir_json(55, "Julie Bowen",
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
  player_abrir(0, argv[1]);
  if (!getenv("PLR_FILME")) player_definir_episodio(5, 19);
  quadros(240);
  // PLR_LEGENDA=i: picks embedded subtitle i as the Audio and subtitles sheet
  // would (tests/pgs_shot.sh uses it for the PGS track), then waits for it.
  if (getenv("PLR_LEGENDA")) {
    subtitle_engine_select(atoi(getenv("PLR_LEGENDA")), NULL);
    for (int i = 0; i < 40; i++) {
      quadros(15);
      if (i > 4 && !subtitle_engine_loading()) break;
    }
  }
  int n = 0;
  captura(argv[2], n++);
  for (int a = 3; a < argc; a++) {
    SDL_Keycode k = 0;
    switch (argv[a][0]) {
      case 'U': k = SDLK_UP; break; case 'D': k = SDLK_DOWN; break;
      case 'L': k = SDLK_LEFT; break; case 'R': k = SDLK_RIGHT; break;
      case 'O': k = SDLK_RETURN; break; case 'B': k = SDLK_ESCAPE; break;
      case 'P': k = SDLK_PAGEUP; break; case 'N': k = SDLK_PAGEDOWN; break;
      case 'Z': k = SDLK_0; break;     // aspect shortcut (cycles, shows the toast)
      case 'T': player_toast("Subtitle delay adjusted", 4500); break;
      case 'W': quadros(420); break;   // wait ~7 s (pause screen comes after 5 s)
      default: break;
    }
    if (k) tecla(k);
    { int q = player_pediu_faixas(); if (q) faixas_abrir_em(q == 2 ? 1 : 0); }
    quadros(40);
    captura(argv[2], n++);
  }
  return 0;
}
