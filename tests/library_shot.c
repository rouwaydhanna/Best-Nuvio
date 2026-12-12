// CAPTURE OF THE RENEWED LIBRARY, with no interaction and no network.
//
// It exists for the reason tests/player_regression.c already records: a TV interface
// judged by code alone comes out unreadable at 3 m. Two traps of this app were
// caught ONLY by looking — gfx_color's radius is a FRACTION OF THE HEIGHT, not pixels, and
// light text on a light surface disappears. Both only show up in BMP.
//
// WHAT IT CAPTURES: the two displays (poster and list) of the two new grids,
// the open list with the actions bar, the public search keyboard on top, and the
// degradation of the Simkl source without a link.
//
// IT WRITES TO NUVIO_DADOS, and refuses to run if data_dir() is not that folder:
// pinning a list WRITES, and a test in this repository has already overwritten the owner's
// real data.
#include "library.h"
#include "lists.h"
#include "settings.h"
#include "rail_shot.h"
#include "extras.h"
#include "catalog.h"
#include "data.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static SDL_Window *win;

static void keycode(SDL_Keycode k) {
  SDL_Event e = { 0 };
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  library_event(&e);
}

static void frames(int n) {
  int i;
  for (i = 0; i < n; i++) {
    SDL_PumpEvents();
    txt_new_frame();
    tex_new_frame();
    tex_pump(6);
    library_update(1.0f / 60.0f, SDL_GetTicks());
    glClearColor(0.025f, 0.025f, 0.03f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    library_draw(SDL_GetTicks());
    rail_shot_draw(MENU_LIBRARY);
    SDL_GL_SwapWindow(win);
  }
}

// HOW MUCH ART THIS SCREEN IS OCCUPYING RIGHT NOW. `bytesHot` is the set
// drawn in this frame or in the previous one — exactly what the chosen display
// forces the cache to keep alive. It is the number that separates "the list is lighter" from
// an assumption.
static void measure(const char *label2) {
  int items = 0, pend = 0, hot = 0;
  long bytes = 0, bytesHot = 0;
  tex_stats(&items, &pend, &bytes, &hot, &bytesHot);
  // THE NUMBER THAT MATTERS IS KB PER ITEM, not the total: how many decodes
  // finished within the capture's 50 frames varies between runs (the decode
  // is asynchronous), but the cost of EACH art is stable and it is what the display
  // chooses.
  printf("  [arte] %-18s %d itens, %ld KB (%ld KB por arte) | quentes=%d, %ld KB\n",
         label2, items, bytes / 1024, items ? bytes / 1024 / items : 0,
         hot, bytesHot / 1024);
  fflush(stdout);
}

static void capture(const char *name_str) {
  unsigned char *pix;
  SDL_Surface *s;
  int y;
  rail_shot_apply();
  frames(50);
  SDL_PumpEvents();
  txt_new_frame();
  tex_new_frame();
  tex_pump(6);
  library_update(1.0f / 60.0f, SDL_GetTicks());
  glClearColor(0.025f, 0.025f, 0.03f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  library_draw(SDL_GetTicks());
  rail_shot_draw(MENU_LIBRARY);
  pix = malloc(1920 * 1080 * 4);
  assert(pix);
  glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, pix);
  s = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32, SDL_PIXELFORMAT_RGBA32);
  assert(s);
  for (y = 0; y < 1080; y++)
    memcpy((char *)s->pixels + y * s->pitch, pix + (1079 - y) * 1920 * 4, 1920 * 4);
  assert(SDL_SaveBMP(s, name_str) == 0);
  SDL_FreeSurface(s);
  free(pix);
  SDL_GL_SwapWindow(win);
  printf("captura: %s\n", name_str);
}

// FAKE TITLES, chosen to cover THE ROW'S CASES, and not to
// fill the grid. Each exists for a reason:
//
//   0  complete metadata + rating + progress  -> the full row, with both
//                                               right-hand cells occupied
//   1  VERY LONG TITLE                       -> proves the ellipsis cut
//                                               without invading the rating column
//   2  NO meta and NO genres, only "Filme"   -> the case of the item that came from the
//                                               Trakt watchlist and was never
//                                               enriched (see lineMeta)
//   3  complete metadata, NO RATING          -> the dash in the column
//   4  series with seasons                   -> "Série" derived, not from the field
//   rest   normal variation
static const struct {
  const char *title_text, *meta, *genre_name, *synopsis;
  int series2, rating, progress, remaining;
} SAMPLE[] = {
  { "CODA", "2021 · 1 season", "TV Show · Drama · Music",
    "Uma familia encontra musica, coragem e um novo caminho.", 1, 84, 42, 61 },
  { "Killers of the Flower Moon and the Rest of a Name Far Too Long to Fit on One Single Line No Matter What",
    "2023 · 3 h 26 min", "Movie · Crime · Drama · History · Western",
    "Uma investigacao sobre poder, dinheiro e os crimes de uma cidade inteira.",
    0, 79, 0, 0 },
  { "Dune: Part Two", "", "Movie", "", 0, 0, 0, 0 },
  { "Aftersun", "2022", "Movie · Drama", "Memorias de uma viagem que muda de sentido com o tempo.",
    0, 0, 68, 24 },
  { "Everything Everywhere All at Once", "2022 · 3 seasons",
    "TV Show · Science Fiction · Adventure", "", 1, 79, 0, 0 },
  { "The Brutalist", "2024", "Movie · Drama", "", 0, 82, 0, 0 },
  { "Poor Things", "2023", "Movie · Comedy · Romance", "", 0, 78, 12, 0 },
  { "The Substance", "2024", "Movie · Horror", "", 0, 71, 0, 0 },
  { "Anatomy of a Fall", "2023", "Movie · Crime · Drama", "", 0, 79, 0, 0 },
  { "Isle of Dogs", "2018", "Movie · Animation", "", 0, 78, 0, 0 },
  { "Civil War", "2024", "Movie · Action · Drama", "", 0, 71, 0, 0 },
  { "Bacurau", "2019", "Movie · Mystery · Thriller", "", 0, 74, 0, 0 },
  { "Cidade de Deus", "2002", "Movie · Crime · Drama", "", 0, 86, 0, 0 },
  { "O Agente Secreto", "", "TV Show", "", 1, 0, 0, 0 },
};

static void populate(void) {
  CatItem v[sizeof SAMPLE / sizeof SAMPLE[0]];
  size_t i;
  for (i = 0; i < sizeof SAMPLE / sizeof SAMPLE[0]; i++) {
    CatItem it;
    memset(&it, 0, sizeof it);
    snprintf(it.title_text, sizeof it.title_text, "%s", SAMPLE[i].title_text);
    snprintf(it.imdb, sizeof it.imdb, "tt900%02d", (int)i);
    snprintf(it.kind, sizeof it.kind, "%s", SAMPLE[i].series2 ? "series" : "movie");
    snprintf(it.meta, sizeof it.meta, "%s", SAMPLE[i].meta);
    snprintf(it.genre_name, sizeof it.genre_name, "%s", SAMPLE[i].genre_name);
    snprintf(it.synopsis, sizeof it.synopsis, "%s", SAMPLE[i].synopsis);
    snprintf(it.poster, sizeof it.poster, "deploy/app/art/%02d.jpg", (int)i);
    it.rating = SAMPLE[i].rating;
    it.progress = SAMPLE[i].progress;
    it.remainingMin = SAMPLE[i].remaining;
    if (SAMPLE[i].series2) it.nSeasons = 1;
    it.inList = 1;
    it.inCollection = (i % 2) == 0;
    v[i] = it;
  }
  // cat_set and not cat_append in a loop: that one REFUSES when the catalog
  // is empty (`n < 1`), which is precisely the state of a test without a network.
  cat_set(v, (int)(sizeof SAMPLE / sizeof SAMPLE[0]));
}

static char *readFile(const char *path_str) {
  FILE *f = fopen(path_str, "rb");
  long n;
  char *b;
  if (!f) { printf("nao abri %s\n", path_str); exit(2); }
  fseek(f, 0, SEEK_END); n = ftell(f); rewind(f);
  b = malloc((size_t)n + 1);
  assert(b && fread(b, 1, (size_t)n, f) == (size_t)n);
  b[n] = 0;
  fclose(f);
  return b;
}

// The lists come in BY FIXTURE, in place of what the network would bring. It has to be
// AFTER the source request finishes: lst_request fires a thread that, without a network,
// comes back zeroing the table — injecting before would be erased by it.
// A FULL GRID, generated. The search fixture has two lists — enough to
// check the CARD, and insufficient to judge DENSITY, which was the owner's
// request ("podia mostrar mais listas"). Here eighteen come out, with names of real
// lengths: short ones, one that takes two lines and one that does not fit even in two.
static void injectManyLists(void) {
  static const char *NAMES[] = {
    // NAMES IN ENGLISH because this is DATA, and not interface: in a public
    // Trakt list the name comes from whoever created it. In English the same capture serves
    // the check here and the post's album, without the mix of languages that only
    // looks like a defect to whoever reads the album. What matters for the layout is the
    // length, and it was preserved: a short one, one that takes two lines and
    // one that does not fit even in two.
    "Everything A24", "80s sci-fi",
    "Harry Potter and the Prisoner of Azkaban and All the Others",
    "Cult", "Oscars 2025", "Japanese horror", "Noir",
    "Documentaries worth a whole evening", "Kurosawa",
    "British comedy", "Adult animation", "Westerns",
    "Last year's best releases according to the critics",
    "Studio Ghibli", "Neo-noir", "Slow cinema", "Musicals", "Giallo",
  };
  char json[8000];
  size_t k = 0, i;
  k += (size_t)snprintf(json + k, sizeof json - k, "[");
  for (i = 0; i < sizeof NAMES / sizeof NAMES[0]; i++)
    k += (size_t)snprintf(json + k, sizeof json - k,
        "%s{\"type\":\"list\",\"list\":{\"name\":\"%s\",\"item_count\":%d,"
        "\"likes\":%d,\"ids\":{\"trakt\":%d},"
        "\"user\":{\"username\":\"curator%d\",\"ids\":{\"slug\":\"c%d\"}}}}",
        i ? "," : "", NAMES[i], 12 + (int)i * 7, (int)i, 900000 + (int)i,
        (int)i, (int)i);
  snprintf(json + k, sizeof json - k, "]");
  frames(40);
  lst_read_trakt(json, 1);
  frames(4);
}

static void injectLists(void) {
  char *j = readFile("tests/fixtures/trakt_busca_listas.json");
  frames(40);
  lst_read_trakt(j, 1);
  free(j);
  j = readFile("tests/fixtures/trakt_minhas_listas.json");
  /* The two sources together give four cards, enough for the grid's
     second row to appear. lst_read_trakt replaces the table, so the second
     reading alone is no good — the search one stays and this one only checks the path. */
  free(j);
  frames(4);
}

int main(int argc, char **argv) {
  const char *out2 = argc > 1 ? argv[1] : "/tmp/nuvio-biblioteca";
  // "lista" as the second argument STARTS in list display, without having drawn
  // a frame before. It is the only way to measure the art of the two displays with the
  // cache COLD in both: tex_cache is indexed by PATH, not by the requested
  // width, so a texture already decoded at 268 remains valid for the
  // 64 thumbnail — switching display with a hot cache shrinks nothing
  // (what shrinks is the LRU, when the large one cools). Key events do not
  // draw, so the switch here warms nothing.
  int startsList = argc > 2 && !strcmp(argv[2], "lista");
  const char *want = getenv("NUVIO_DADOS");
  char name_str[600];
  SDL_GLContext gl;

  if (!want || !*want) {
    printf("RECUSADO: rode por tests/library_shot.sh — NUVIO_DADOS nao definido.\n");
    return 2;
  }

  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  win = SDL_CreateWindow("Nuvio: revisao da Biblioteca", SDL_WINDOWPOS_CENTERED,
                         SDL_WINDOWPOS_CENTERED, 1920, 1080,
                         SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN);
  assert(win);
  gl = SDL_GL_CreateContext(win);
  assert(gl);
  SDL_GL_SetSwapInterval(0);
  glViewport(0, 0, 1920, 1080);
  gfx_size_target(1920, 1080);
  assert(gfx_start());
  assert(txt_start("deploy/app", 1));
  tex_start(64);
  gfx_icons_dir("deploy/app/art");
  // The Trakt wordmark lives in art/marcas/, and whoever knows that path is
  // extras.c. Without this the badge falls back to text and the capture proves nothing about the
  // brand.
  extras_load("deploy/app/art");

  data_start(want);
  if (strcmp(data_dir(), want)) {
    printf("RECUSADO: dados_dir()=\"%s\" nao e a pasta do teste \"%s\".\n",
           data_dir(), want);
    return 2;
  }
  printf("gravando em %s\n", data_dir());

  // The interface in PORTUGUESE, which is the language these screens are written and
  // reviewed in. Without settings_start, `valor[AJ_LANG]` stays at the static default
  // and the capture comes out in English with the new keys raw in the middle.
  settings_start();
  populate();
  library_start();
  if (startsList) {
    int k;
    keycode(SDLK_DOWN);
    for (k = 0; k < 3; k++) keycode(SDLK_LEFT);
    for (k = 0; k < 2; k++) keycode(SDLK_RIGHT);
    keycode(SDLK_RETURN);
  }

  // GOING UP TO THE MODES BAR with a fixed number of UPs would be guesswork: the
  // grid's height changes with the display. Eight is more than the screen has
  // visible rows, and going up past the top does nothing.
  #define TO_TOP() do { int _k; for (_k = 0; _k < 8; _k++) keycode(SDLK_UP); } while (0)
  // Walks to the strip's selector `n`, coming from the modes bar.
  #define SELECTOR(n) do { int _k; keycode(SDLK_DOWN); \
    for (_k = 0; _k < 3; _k++) keycode(SDLK_LEFT); \
    for (_k = 0; _k < (n); _k++) keycode(SDLK_RIGHT); } while (0)
  // Chooses the bar's mode `n` (0 = Salvos, 1 = Coleção, 2 = Listas).
  #define MODE(n) do { int _k; TO_TOP(); \
    for (_k = 0; _k < 3; _k++) keycode(SDLK_LEFT); \
    for (_k = 0; _k < (n); _k++) keycode(SDLK_RIGHT); } while (0)

  // 1. Salvos as posters, with focus ON THE GRID: it is where the chosen pill is seen
  // staying marked with focus away from it, and the poster's outline.
  keycode(SDLK_DOWN); keycode(SDLK_DOWN); keycode(SDLK_RIGHT);
  snprintf(name_str, sizeof name_str, "%s-salvos-cartaz.bmp", out2);
  capture(name_str);
  measure(startsList ? "lista (frio)" : "cartazes (frio)");

  // 2. THE MODES BAR WITH FOCUS ON IT: chosen + focused, full highlight.
  TO_TOP();
  snprintf(name_str, sizeof name_str, "%s-modos-foco.bmp", out2);
  capture(name_str);

  // 3. The strip of THREE selectors, with "Exibição" (the new one) in focus. Here the
  // top bar's chosen pill appears in the OTHER state: chosen, without
  // focus — highlight at 60%, and no outline at all.
  SELECTOR(2);
  snprintf(name_str, sizeof name_str, "%s-seletores.bmp", out2);
  capture(name_str);

  // 3. A mesma biblioteca em lista.
  keycode(SDLK_RETURN);
  keycode(SDLK_DOWN); keycode(SDLK_DOWN);
  snprintf(name_str, sizeof name_str, "%s-salvos-lista.bmp", out2);
  capture(name_str);
  measure(startsList ? "cartazes (quente)" : "lista (quente)");

  // 4. Modo LISTAS, em lista.
  MODE(2);
  injectLists();
  keycode(SDLK_DOWN); keycode(SDLK_DOWN);
  snprintf(name_str, sizeof name_str, "%s-listas-lista.bmp", out2);
  capture(name_str);

  // 5. The same grid as list CARDS.
  TO_TOP();
  SELECTOR(1);
  keycode(SDLK_RETURN);
  keycode(SDLK_DOWN); keycode(SDLK_DOWN);
  snprintf(name_str, sizeof name_str, "%s-listas-cartao.bmp", out2);
  capture(name_str);

  // The SAME grid with eighteen lists: this is where density is judged.
  injectManyLists();
  snprintf(name_str, sizeof name_str, "%s-listas-densidade.bmp", out2);
  capture(name_str);

  // 6, 7 and 8. An OPEN list: breadcrumb and actions bar. Without a network there are no
  // items, and the empty state is the right one. Then, pinned and on the Home.
  keycode(SDLK_RETURN);
  snprintf(name_str, sizeof name_str, "%s-lista-aberta.bmp", out2);
  capture(name_str);
  keycode(SDLK_RETURN);      // acao 0: fixar
  snprintf(name_str, sizeof name_str, "%s-lista-fixada.bmp", out2);
  capture(name_str);
  // THE THREE STATES IN A SINGLE FRAME. On the MODES bar they do not fit together: there
  // moving focus SWITCHES the mode, so "not chosen + focused" does not exist by
  // construction. On the actions bar it exists — "Fixada" stays chosen with focus
  // on the neighbor.
  keycode(SDLK_RIGHT);
  snprintf(name_str, sizeof name_str, "%s-acoes-tres-estados.bmp", out2);
  capture(name_str);
  keycode(SDLK_RETURN);      // acao 1: adicionar a Home
  snprintf(name_str, sizeof name_str, "%s-lista-home.bmp", out2);
  capture(name_str);
  keycode(SDLK_ESCAPE);      // goes back to the list of lists

  // 9. The SIMKL source without a link: the screen says what is missing, and does not show an empty
  // tab. The source selector cycles Trakt -> Simkl.
  TO_TOP();
  SELECTOR(0);
  keycode(SDLK_RETURN);
  snprintf(name_str, sizeof name_str, "%s-simkl-sem-vinculo.bmp", out2);
  capture(name_str);

  // The PINNED tab is the only MIXED grid: it is in it, and only in it, that the source's
  // mark comes back to the card. Two more turns on the selector: Simkl -> Nuvio ->
  // Pinned.
  keycode(SDLK_RETURN); keycode(SDLK_RETURN);
  keycode(SDLK_DOWN); keycode(SDLK_DOWN);
  snprintf(name_str, sizeof name_str, "%s-fixadas-grade-mista.bmp", out2);
  capture(name_str);
  TO_TOP();

  // 10. The public search keyboard, on top of the screen.
  SELECTOR(2);
  keycode(SDLK_RETURN);
  snprintf(name_str, sizeof name_str, "%s-busca-teclado.bmp", out2);
  capture(name_str);

  printf("pronto\n");
  return 0;
}
