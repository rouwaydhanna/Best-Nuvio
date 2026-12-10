// CAPTURE OF THE TITLE PAGE WITH THE TWO NEW SECTIONS — audience (serieaud) and
// quotes + production sheet (seriefrases) —, with no network at all.
//
// WHY THIS CAPTURE EXISTS, and tests/serieaud_shot.c and
// tests/seriefrases_shot.c aren't enough: those draw the panels ALONE, in a
// hand-picked rectangle. What this one answers is something else, and it's what
// decides whether the wiring is any good:
//
//   does the section appear in the right place INSIDE the scrollable document?
//   does it push what comes after (comments, studios) instead of falling on
//     top, as the Trakt section once fell over the cast avatars?
//   does what you see BEFORE someone enters it not lie?
//   does the highlight move with the D-pad?
//   does the EMPTY case — which is the common one for series, see the coverage
//     measured in seriefrases.h — read as information or as a defect?
//
// NO NETWORK AND NO CREDENTIAL, on purpose, and through two paths:
//
//   extras.h is INTERCEPTED by #define before the include of detail.c (the same
//     recipe as tests/serieaud.c). What answers for seasons and per-episode
//     ratings is this file's table. That way the capture doesn't depend on Trakt
//     being up, on the owner's token being alive, nor does it bring into the
//     frame the third-party content the comments section would show.
//
//   serieaud and seriefrases read the DISK CACHE, and this file writes the cache
//     before opening the page. It's the real path of both modules
//     (aplicarCache), with zero requests — the same as a second visit does.
//
// THE QUOTE TEXTS ARE FILLER AND THAT IS DELIBERATE. They aren't here to be
// read, but to EXERCISE THE PANEL'S LIMITS: a quote that breaks into three
// lines, one of a single line, one WITHOUT an author (half of Wikiquote's quotes
// don't say who spoke) and one that overflows the SF_LINHAS ceiling and has to
// end in an ellipsis. The audience numbers, those yes, are the ones measured on
// the api on 16/09/2026 and copied from tests/serieaud_shot.c — an invented
// curve is always pretty.
//
//   bash tests/detail_secoes_shot.sh /tmp/nuvio-detsec
//
// NUVIO_DADOS POINTS TO A TEMPORARY FOLDER and the file itself refuses to run if
// dados_dir() isn't it: it WRITES cache, and without the guard it would write
// into the ~/.nuvio of whoever runs it.
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// --- INTERCEPTION OF extras.h -----------------------------------------------
// Only what detail.c queries in the sections of interest here. The rest of the
// module stays on as normal; these names are swapped BEFORE the include, so the
// swap applies to detail.c and nothing else.
#define extras_pedir            fx_pedir
#define extras_carregando       fx_carregando
#define extras_n_temporadas     fx_n_temporadas
#define extras_temporada_numero fx_temporada_numero
#define extras_n_eps            fx_n_eps
#define extras_ep_numero        fx_ep_numero
#define extras_ep_nota          fx_ep_nota
#define extras_n_comentarios    fx_n_comentarios
#define extras_n_comentarios_ep fx_n_comentarios_ep
#define extras_comentario_usuario  fx_com_usuario
#define extras_comentario_texto    fx_com_texto
#define extras_comentario_curtidas fx_com_curtidas
#define extras_comentario_nota     fx_com_nota
#define extras_n_relacionados   fx_n_relacionados
#define extras_relacionado_titulo fx_relacionado_titulo
#define extras_relacionado_ano    fx_relacionado_ano
#define extras_relacionado_poster fx_relacionado_poster
#define extras_n_colecao        fx_n_colecao
#define extras_n_estudios       fx_n_estudios
#define extras_estudio_nome     fx_estudio_nome
#define extras_estudio_logo     fx_estudio_logo
#define extras_n_trailers       fx_n_trailers
#define extras_nota_trakt       fx_nota_trakt

#include "../src/detail.c"

#include "dados.h"

// --- THE TEST SERIES ---------------------------------------------------------
// 13 episodes in a season 2, with the ratings Trakt publishes. The ratings come
// in through the table below (extras_ep_nota), and the watchers/plays through
// the disk cache — which is exactly the real module's split: the rating comes
// free from `seasons?extended=episodes,full`, the audience comes from /stats.
typedef struct { int ep, nota; long w, p; int com, vot; } Fix;

static const Fix SERIE_T2[] = {
  {  1, 81, 364060, 423111, 10, 3445 },
  {  2, 84, 361321, 418989, 13, 3467 },
  {  3, 79, 360700, 417529,  8, 3278 },
  {  4, 78, 358789, 416703, 20, 3236 },
  {  5, 79, 358206, 415361, 14, 3224 },
  {  6, 81, 356977, 413054, 23, 3232 },
  {  7, 80, 357109, 413444, 15, 3203 },
  {  8, 84, 355875, 412309, 22, 3254 },
  {  9, 83, 354997, 411444, 21, 3201 },
  { 10, 80, 354231, 409979, 22, 3110 },
  { 11, 83, 353772, 408180, 13, 3131 },
  { 12, 85, 353026, 406882, 28, 3147 },
  { 13, 85, 353462, 407430, 20, 3171 }
};
#define N_T2 ((int)(sizeof SERIE_T2 / sizeof SERIE_T2[0]))

#define IMDB_SERIE "tt0903747"
#define IMDB_FILME "tt0133093"
#define IMDB_VAZIO "tt0000009"

// --- DUBLE DE extras ---------------------------------------------------------
void fx_pedir(const char *imdb, int serie, long tmdbId) {
  (void)imdb; (void)serie; (void)tmdbId;
}
int fx_carregando(void)       { return 0; }
// TEST COMMENTS, on the movie only: capture 12 is the comment card at the new
// size (600x340, 19/09/2026), with a text that overflows the six lines and a
// short one — the footer has to stay in the same place in both.
static int comentariosLigados;
static const char *const COM_USU[] = { "robertaajr", "demarisp", "kfilms" };
static const char *const COM_TXT[] = {
  "And the award for worst lighting in a movie goes to ... 'Do Not Enter'. This might not "
  "have been so awful if you could actually see anything that's happening. No, you know "
  "what, this still would've sucked either way. It starts off so darn slow and stupid. The "
  "movie essentially has no point and it's completely boring. We hardly get to know anyone.",
  "this movie should have been so good- the story line just wasn't there. Acting and camera "
  "work are amazing but there is no substance in the movie.",
  "Fine for a rainy afternoon." };
static const int COM_NOTA[] = { 2, 5, 7 }, COM_CUR[] = { 6, 3, 1 };
int fx_n_comentarios(void)    { return comentariosLigados ? 3 : 0; }
int fx_n_comentarios_ep(void) { return 0; }
const char *fx_com_usuario(int i)  { return COM_USU[i]; }
const char *fx_com_texto(int i)    { return COM_TXT[i]; }
int fx_com_curtidas(int i)         { return COM_CUR[i]; }
int fx_com_nota(int i)             { return COM_NOTA[i]; }
static int extrasCardsLigados;
static const char *const REL_TIT[] = { "The Second Chapter", "Night Archive", "The Glass Shore" };
static const char *const REL_ANO[] = { "2024", "2025", "2026" };
static const char *const REL_PO[] = {
  "deploy/app/art/poster/00.jpg", "deploy/app/art/poster/07.jpg",
  "deploy/app/art/poster/19.jpg" };
static const char *const EST_NOME[] = { "Northlight Pictures", "A24 Television", "Nuvio Studios" };
int fx_n_relacionados(void)   { return extrasCardsLigados ? 3 : 0; }
const char *fx_relacionado_titulo(int i) { return REL_TIT[i]; }
const char *fx_relacionado_ano(int i) { return REL_ANO[i]; }
const char *fx_relacionado_poster(int i) { return REL_PO[i]; }
int fx_n_colecao(void)        { return 0; }
int fx_n_estudios(void)       { return extrasCardsLigados ? 3 : 0; }
const char *fx_estudio_nome(int i) { return EST_NOME[i]; }
const char *fx_estudio_logo(int i) { (void)i; return ""; }
int fx_n_trailers(void)       { return 0; }
int fx_nota_trakt(void)       { return 82; }

// ONLY the test series has seasons. The movie returns zero, which is a movie's
// real state — and it's what makes the audience section not exist on it.
static int ehSerieDeEnsaio(void) {
  const CatItem *ci = cat_item(idx);
  return ci && !strcmp(ci->imdb, IMDB_SERIE);
}
int fx_n_temporadas(void) { return ehSerieDeEnsaio() ? 2 : 0; }
// Seasons 1 and 2; the page opens on 2, which is where the cache is.
int fx_temporada_numero(int t) { return t + 1; }
int fx_n_eps(int t) { return ehSerieDeEnsaio() ? (t == 1 ? N_T2 : 8) : 0; }
int fx_ep_numero(int t, int i) { (void)t; return i + 1; }
int fx_ep_nota(int t, int i) {
  if (t != 1 || i < 0 || i >= N_T2) return 70 + (i % 9);
  return SERIE_T2[i].nota;
}

// --- CACHE SEEDING -----------------------------------------------------------
// The format is what serieaud.c/seriefrases.c write and read. Writing through
// here (and not calling the module) is what keeps the capture network-free:
// aplicarCache is the first step of both modules' thread, and with full coverage
// it ends right there.

static void cacheAudiencia(const char *imdb, int temp, int ate) {
  char nome[80], buf[4096];
  size_t k = 0;
  int i;
  snprintf(nome, sizeof nome, "serieaud-%s-t%d.txt", imdb, temp);
  k += (size_t)snprintf(buf + k, sizeof buf - k, "# nuvio serieaud v1\n");
  k += (size_t)snprintf(buf + k, sizeof buf - k, "%s\t%d\t%lld\t%ld\t%ld\n",
                        imdb, temp, (long long)time(NULL), 24126034L, 404730L);
  for (i = 0; i < N_T2 && i < ate; i++)
    k += (size_t)snprintf(buf + k, sizeof buf - k, "%d\t%ld\t%ld\t%d\t%d\n",
                          SERIE_T2[i].ep, SERIE_T2[i].w, SERIE_T2[i].p,
                          SERIE_T2[i].com, SERIE_T2[i].vot);
  assert(dados_gravar_leve(nome, buf));
}

// ONE quote per line: "Q<TAB>who<TAB>text". The four cases the panel has to
// withstand, in this order, and none of them is a real quote — see the note at
// the top.
static void cacheFrases(const char *imdb, int comConteudo) {
  char nome[80];
  char buf[4096];
  size_t k = 0;
  snprintf(nome, sizeof nome, "frases-%s.txt", imdb);
  k += (size_t)snprintf(buf + k, sizeof buf - k, "# nuvio seriefrases v1\n");
  k += (size_t)snprintf(buf + k, sizeof buf - k, "%lld\t%s\t0\n",
                        (long long)time(NULL),
                        comConteudo ? "Pagina de exemplo" : "");
  if (!comConteudo) { assert(dados_gravar_leve(nome, buf)); return; }
  // SHEET: a short value, one that breaks into two lines and a long label.
  k += (size_t)snprintf(buf + k, sizeof buf - k,
      "F\tOrçamento\t63 milhões de dólares\n");
  k += (size_t)snprintf(buf + k, sizeof buf - k,
      "F\tBilheteria\t467 milhões de dólares\n");
  k += (size_t)snprintf(buf + k, sizeof buf - k,
      "F\tLocal de filmagem\tPrimeira cidade, segunda cidade, terceira cidade, "
      "quarta cidade e uma quinta que obriga o valor a quebrar em mais de uma "
      "linha dentro da coluna estreita da direita\n");
  k += (size_t)snprintf(buf + k, sizeof buf - k,
      "F\tPrêmio recebido\tQuatro prêmios técnicos\n");
  // QUOTE 1 — three full lines, with a short-named author.
  k += (size_t)snprintf(buf + k, sizeof buf - k,
      "Q\tPersonagem Um\tEsta linha de enchimento existe para ocupar tres "
      "linhas inteiras da coluna larga da esquerda e mostrar como fica a "
      "superficie de foco quando a fala e das compridas.\n");
  // QUOTE 2 — a single line.
  k += (size_t)snprintf(buf + k, sizeof buf - k,
      "Q\tPersonagem Dois\tUma linha curta, e nada mais.\n");
  // QUOTE 3 — NO author: it can't leave a hole where the attribution would be.
  k += (size_t)snprintf(buf + k, sizeof buf - k,
      "Q\t\tFala de enchimento sem nenhum autor, que e o caso de metade das "
      "falas que a fonte publica.\n");
  // QUOTE 4 — overflows the line ceiling and has to end in an ellipsis.
  k += (size_t)snprintf(buf + k, sizeof buf - k,
      "Q\tPersonagem de Nome Bem Mais Comprido\tTexto de enchimento escrito de "
      "proposito para passar bem do teto de tres linhas que o painel desenha, "
      "de modo que a ultima linha visivel precise terminar em reticencias em "
      "vez de ser cortada no seco no meio de uma palavra qualquer, e para isso "
      "ele segue por mais uma frase inteira alem do que caberia.\n");
  assert(dados_gravar_leve(nome, buf));
}

// --- CATALOGO DE ENSAIO ------------------------------------------------------

static CatItem itens[2];
static CatEp   episodios[21];

static void montarCatalogo(void) {
  CatFileira fil;
  int i, n = 0;
  (void)n;
  memset(itens, 0, sizeof itens);
  memset(&fil, 0, sizeof fil);

  snprintf(itens[0].titulo, sizeof itens[0].titulo, "Série de Ensaio");
  snprintf(itens[0].imdb, sizeof itens[0].imdb, IMDB_SERIE);
  snprintf(itens[0].tipo, sizeof itens[0].tipo, "series");
  snprintf(itens[0].genero, sizeof itens[0].genero,
           "Programa de TV · Drama · Suspense");
  snprintf(itens[0].meta, sizeof itens[0].meta, "2008 · 2 temporadas");
  snprintf(itens[0].sinopse, sizeof itens[0].sinopse,
           "Sinopse de enchimento, comprida o bastante para ocupar as linhas "
           "que o heroi reserva para ela e empurrar a pilha de meta para a "
           "base da tela, como acontece num titulo de verdade.");
  snprintf(itens[0].classificacao, sizeof itens[0].classificacao, "16");
  snprintf(itens[0].pais, sizeof itens[0].pais, "Brasil");
  // THIS PAGE'S REAL FLOOR, and not a flat black.
  //
  // Without `backdrop` arteDe() returns NULL, desenhaArteDetalhe paints flat
  // #0D0D0D and the capture validates the cards against a background the TV
  // NEVER shows: there they fall over the WORK'S ART faded to 15%
  // (detail_desenhar, the `1 - 0.85 * pg`). The difference isn't subtle — over
  // art, a weak veil lets a face and lettering through right where the card's
  // text sits, and a translucent badge that looked opaque on black becomes a
  // window onto the image.
  //
  // This is the same fix tests/serieaud_shot.c already made on its own (its
  // chaoDaPagina); here it comes cheaper and more faithful: instead of painting
  // the art from outside, GIVE the art to the item and let detail.c follow the
  // real path — same GFX_DETALHE, same vignette, same 0.15.
  snprintf(itens[0].backdrop, sizeof itens[0].backdrop,
           "deploy/app/art/03.jpg");
  itens[0].nota = 89;
  itens[0].temporadas[0] = 1; itens[0].temporadas[1] = 2;
  itens[0].nTemporadas = 2;
  // FILLER CAST, and it isn't decoration: without it the tab strip is empty and
  // the capture doesn't prove the thing that matters most here — that the
  // audience band starts BELOW the active tab's content, instead of falling on
  // top of it as the Trakt section once fell over the avatars.
  for (i = 0; i < 6; i++) {
    snprintf(itens[0].elenco[i].nome, sizeof itens[0].elenco[i].nome,
             "Elenco de Ensaio %d", i + 1);
    snprintf(itens[0].elenco[i].papel, sizeof itens[0].elenco[i].papel,
             "Papel %d", i + 1);
  }
  itens[0].nElenco = 6;

  snprintf(itens[1].titulo, sizeof itens[1].titulo, "Filme de Ensaio");
  snprintf(itens[1].imdb, sizeof itens[1].imdb, IMDB_FILME);
  snprintf(itens[1].tipo, sizeof itens[1].tipo, "movie");
  snprintf(itens[1].genero, sizeof itens[1].genero, "Filme · Ficção científica");
  snprintf(itens[1].meta, sizeof itens[1].meta, "1999 · 2 h 16 min");
  snprintf(itens[1].sinopse, sizeof itens[1].sinopse,
           "Sinopse de enchimento do filme, tambem comprida o bastante para o "
           "bloco de texto do heroi ficar com a altura que tem num titulo de "
           "verdade.");
  snprintf(itens[1].classificacao, sizeof itens[1].classificacao, "14");
  snprintf(itens[1].pais, sizeof itens[1].pais, "Estados Unidos");
  // DIFFERENT art from the series, on purpose: if both were the same, a swapped
  // capture would go unnoticed.
  snprintf(itens[1].backdrop, sizeof itens[1].backdrop,
           "deploy/app/art/07.jpg");
  itens[1].nota = 87;
  for (i = 0; i < 6; i++) {
    snprintf(itens[1].elenco[i].nome, sizeof itens[1].elenco[i].nome,
             "Elenco de Ensaio %d", i + 1);
    snprintf(itens[1].elenco[i].papel, sizeof itens[1].elenco[i].papel,
             "Papel %d", i + 1);
  }
  itens[1].nElenco = 6;

  fil.ini = 0; fil.n = 2;
  snprintf(fil.titulo, sizeof fil.titulo, "Ensaio");
  snprintf(fil.tipo, sizeof fil.tipo, "series");
  cat_definir_tudo(itens, 2, &fil, 1);

  // 8 episodes in T1 and 13 in T2 — the same count the extras double says.
  for (i = 0; i < 8; i++) {
    episodios[n].temporada = 1; episodios[n].episodio = i + 1;
    snprintf(episodios[n].nome, sizeof episodios[n].nome,
             "Episódio de ensaio %d", i + 1);
    snprintf(episodios[n].duracao, sizeof episodios[n].duracao, "47 min");
    n++;
  }
  for (i = 0; i < N_T2; i++) {
    episodios[n].temporada = 2; episodios[n].episodio = i + 1;
    snprintf(episodios[n].nome, sizeof episodios[n].nome,
             "Episódio de ensaio %d", i + 1);
    snprintf(episodios[n].duracao, sizeof episodios[n].duracao, "47 min");
    n++;
  }
  cat_definir_episodios(0, episodios, n);
}

// --- CAPTURA -----------------------------------------------------------------

static SDL_Window *janela;

static void gravar(const char *nome) {
  unsigned char *pix = (unsigned char *)malloc(1920 * 1080 * 4);
  SDL_Surface *s;
  int y;
  assert(pix);
  glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, pix);
  s = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32, SDL_PIXELFORMAT_RGBA32);
  assert(s);
  for (y = 0; y < 1080; y++)
    memcpy((char *)s->pixels + y * s->pitch, pix + (1079 - y) * 1920 * 4,
           1920 * 4);
  assert(IMG_SavePNG(s, nome) == 0);
  SDL_FreeSurface(s);
  free(pix);
  printf("captura: %s  (%d desenhos gfx no quadro)\n", nome, gfx_n_rect);
}

// One frame isn't enough: text.c rasterizes at most TXT_POR_QUADRO lines per
// frame, so the first pass comes out with almost all the text missing. Repeating
// is what the device does in the section's first frames.
//
// `parado` turns off detail_atualizar: it serves the captures that push scrollY
// by hand to look at a part of the document the focus doesn't reach. With the
// update on, the spring would pull the scroll back in the next frame.
static int parado;
static void quadros(int n) {
  int i;
  for (i = 0; i < n; i++) {
    SDL_PumpEvents();
    // PUMP BEFORE ANYTHING ELSE, as main.c does. Without this nothing decodes: the
    // texture queue only advances inside tex_bombear, and the capture would come
    // out with the backdrop art and the episode thumbnails in gray — back to the
    // flat floor this file exists to avoid.
    tex_bombear(3);
    if (!parado) detail_atualizar(1.0f / 60.0f, SDL_GetTicks());
    txt_novo_quadro();
    tex_novo_quadro();
    gfx_novo_quadro();
    glClearColor(NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    detail_desenhar(SDL_GetTicks());
    if (i < n - 1) SDL_GL_SwapWindow(janela);
  }
}

// Opens the page for item `i`, puts the focus on the requested section and lets
// the springs settle. `col` is the column inside the section.
static void abrir(int i, int secao, int col) {
  HomeItem hi;
  memset(&hi, 0, sizeof hi);
  hi.indice = i;
  hi.rect.x = 0; hi.rect.y = 0; hi.rect.w = NV_TELA_W; hi.rect.h = NV_TELA_H;
  hi.titulo = itens[i].titulo;
  hi.genero = itens[i].genero;
  hi.meta = itens[i].meta;
  parado = 0;
  detail_abrir(&hi);
  nivel = 1;
  // T2 IS THE ONE WITH CACHE, and choosing the season here is NOT pinning
  // `temporada`: detail_atualizar rewrites that variable from the seasons row's
  // COLUMN every frame (the selector switches on focus movement). Pinning it and
  // leaving the focus at SEC_TEMPORADAS column 0 put the page back on T1 in the
  // first frame — and the capture came out with the wrong season, which is
  // precisely the defect this file exists to catch.
  if (!strcmp(itens[i].imdb, IMDB_SERIE)) {
    foco.fileira = SEC_TEMPORADAS;
    foco.coluna = 1;
    quadros(3);
  } else {
    quadros(1);
  }
  foco.fileira = secao;
  foco.coluna = col;
  quadros(150);
}

// THE CHOSEN TAB. `abaInfo` only changes inside the OK handling, and the capture
// sends no key — without this the page always stays on the cast tab and the
// per-episode ratings grid, which is audience's upstairs neighbor, never shows
// up in the photo.
static void escolherAba(int visivel) { abaInfo = visivel; quadros(60); }

int main(int argc, char **argv) {
  const char *saida = argc > 1 ? argv[1] : "/tmp/nuvio-detsec";
  char nome[600];
  SDL_GLContext gl;
  const char *dd;

  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  janela = SDL_CreateWindow("Nuvio: secoes novas da pagina de titulo",
                            SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                            1920, 1080, SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN);
  assert(janela);
  gl = SDL_GL_CreateContext(janela);
  assert(gl);
  SDL_GL_SetSwapInterval(0);
  glViewport(0, 0, 1920, 1080);
  gfx_tamanho_alvo(1920, 1080);
  assert(gfx_iniciar());
  assert(txt_iniciar("deploy/app", 1));
  tex_iniciar(16);
  ajustes_iniciar();

  // THE GUARD. This file WRITES cache; without it, it would write into the
  // ~/.nuvio of whoever runs it. Same guard as tests/serieaud.sh, for the same
  // reason.
  dados_iniciar("deploy/app/art");
  dd = dados_dir();
  if (!dd || !strstr(dd, "nuvio-detsec-dados")) {
    fprintf(stderr, "recuse: NUVIO_DADOS tem de apontar para a pasta temporaria "
                    "do teste (dados_dir = \"%s\")\n", dd ? dd : "");
    return 1;
  }

  montarCatalogo();

  // --- 1. SERIES, focus on the TABS: the audience band appears right below and
  //        shows the CALL, because nobody has entered it yet.
  cacheAudiencia(IMDB_SERIE, 2, N_T2);
  cacheFrases(IMDB_SERIE, 0);           // series WITHOUT a quotes page: the common case
  abrir(0, SEC_ABAS_INFO, 1);           // "Avaliações" tab
  escolherAba(1);
  snprintf(nome, sizeof nome, "%s-1-serie-chamada.png", saida);
  gravar(nome);

  // --- 2. SERIES, focus on the first band: the quality arc.
  abrir(0, SEC_AUD_ARCO, 0);
  snprintf(nome, sizeof nome, "%s-2-serie-arco.png", saida);
  gravar(nome);

  // --- 3. One step down: the radar comes in at the same 33% of the screen.
  foco.fileira = SEC_AUD_RADAR; foco.coluna = 0;
  quadros(90);
  snprintf(nome, sizeof nome, "%s-3-serie-radar.png", saida);
  gravar(nome);

  // --- 4. Another step down: the fingerprint, with the first episode chosen.
  foco.fileira = SEC_AUD_DIGITAL; foco.coluna = 0;
  quadros(90);
  snprintf(nome, sizeof nome, "%s-4-serie-digital-e1.png", saida);
  gravar(nome);

  // --- 5. D-pad walked to episode 8: the highlight and the raw-numbers footer
  //        have to follow.
  foco.coluna = 7;
  quadros(60);
  snprintf(nome, sizeof nome, "%s-5-serie-digital-e8.png", saida);
  gravar(nome);

  // --- 6. SERIES, focus on the QUOTES, EMPTY case — what happens in 10 of 12
  //        series. Both columns say what the source doesn't have.
  abrir(0, SEC_FRASES, 0);
  snprintf(nome, sizeof nome, "%s-6-serie-frases-vazio.png", saida);
  gravar(nome);

  // --- 7. SERIES with PARTIAL cache (3 of 13): holes in the curve, the state of
  //        an interrupted visit. Goes through T1 first so the module drops the
  //        season it already has in memory — repeating the SAME one redoes
  //        nothing, and that's how it should behave.
  cacheAudiencia(IMDB_SERIE, 2, 3);
  abrir(0, SEC_TEMPORADAS, 0);          // T1: sem cache, fica vazia
  foco.fileira = SEC_AUD_ARCO; foco.coluna = 0;
  quadros(30);
  foco.fileira = SEC_TEMPORADAS; foco.coluna = 1;   // back to T2
  quadros(30);
  foco.fileira = SEC_AUD_ARCO; foco.coluna = 0;
  quadros(120);
  snprintf(nome, sizeof nome, "%s-7-serie-arco-parcial.png", saida);
  gravar(nome);

  // --- 11. NO AUDIENCE DATA: T1 has no cache and this capture has no Trakt key, so
  //         the bands say there's nothing to show. It's the state of someone
  //         opening the section on an install without credentials, and it's also
  //         what proves the HEIGHT FLOOR: the radar's header has to stay below
  //         the arc even with the arc empty. Without the floor, the previous
  //         capture showed "Drop-off radar" written over the curve.
  foco.fileira = SEC_TEMPORADAS; foco.coluna = 0;   // T1: sem cache
  quadros(3);
  foco.fileira = SEC_AUD_ARCO; foco.coluna = 0;
  quadros(120);
  snprintf(nome, sizeof nome, "%s-11-serie-aud-sem-dados.png", saida);
  gravar(nome);

  // THE "Carregando…" STATE HAS NO CAPTURE OF ITS OWN HERE, and it's worth saying
  // why instead of leaving the hole unexplained.
  //
  // It's drawn by the SAME branch that capture 11 shows — serieaud.c's
  // `vazio()`, which chooses between "Carregando…" and "Sem dados desta
  // temporada" depending on serieaud_carregando(). What the wiring needs to
  // prove is that this line falls INSIDE the band and inside the reserved
  // height, and that's what 11 proves; the word itself belongs to the module and
  // is already in tests/serieaud_shot.sh.
  //
  // Fabricating the state here would require holding the thread, and holding the
  // thread requires network: with no cache and no key it is born and dies in the
  // same millisecond. We tried with the credential in art/trakt.txt and it did
  // NOT WORK — trakt_cabecalhos() wins over trakt_cabecalhos_publicos() when a
  // token exists, and that file's token is expired: the calls come back 401
  // quickly and the state that shows up is "no data", not loading. A test that
  // depends on a live token to capture a half-second state doesn't pay for what
  // it costs.

  // --- 8. MOVIE, focus on the QUOTES, populated — the high coverage is on the
  //        movie (11 of 14). No audience band: a movie has no season.
  cacheFrases(IMDB_FILME, 1);
  abrir(1, SEC_FRASES, 0);
  snprintf(nome, sizeof nome, "%s-8-filme-frases.png", saida);
  gravar(nome);

  // --- 9. MOVIE, the SAME section with the last quote chosen: the light surface
  //        moves, the hairline around it disappears on both sides and the row
  //        PANS so the chosen quote doesn't end up below the fold.
  seriefrases_selecionar(3);
  quadros(90);
  snprintf(nome, sizeof nome, "%s-9-filme-frases-fim.png", saida);
  gravar(nome);

  // --- 10. MOVIE, focus on the CAST and the page pushed by hand to the quotes
  //         section: it's what you see BEFORE going down to it — the call.
  abrir(1, SEC_ELENCO, 0);
  parado = 1;
  scrollY = conteudoSec[SEC_FRASES] - 260.0f;
  quadros(40);
  snprintf(nome, sizeof nome, "%s-10-filme-chamada.png", saida);
  gravar(nome);

  // --- 12. MOVIE, focus on the COMMENTS: the card at the new size, the second one
  //         in focus (light surface), long text cut before the footer.
  comentariosLigados = 1;
  abrir(1, SEC_COMENTARIOS, 1);
  snprintf(nome, sizeof nome, "%s-12-filme-comentarios.png", saida);
  gravar(nome);

  // --- 13. MOVIE, Related in focus: glass card with dynamic accent.
  // Uses OCEANO instead of the default white to compare with the Studios row.
  { char caminho[600]; FILE *f;
    snprintf(caminho, sizeof caminho, "%s/ajustes.txt", dd);
    f = fopen(caminho, "w"); assert(f);
    fputs("selected_theme 2\n", f); fclose(f);
    ajustes_dir(dd); }
  extrasCardsLigados = 1;
  abrir(1, SEC_RELACIONADOS, 1);
  snprintf(nome, sizeof nome, "%s-13-filme-relacionados-accent.png", saida);
  gravar(nome);

  // --- 14. SERIES, Studios in focus: glass surface in the active accent.
  abrir(0, SEC_ESTUDIOS, 1);
  snprintf(nome, sizeof nome, "%s-14-serie-studios-accent.png", saida);
  gravar(nome);

  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(janela);
  SDL_Quit();
  return 0;
}
