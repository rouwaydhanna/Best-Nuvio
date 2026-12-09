#ifndef NV_HOME_H
#define NV_HOME_H
#include <SDL2/SDL.h>
#include "gfx.h"
#include "catalogo.h"

// Row types present in the modern home of Nuvio 1.0.1 legacy.
typedef enum {
  FILEIRA_CONTINUE,   // 16:9 card with progress bar
  FILEIRA_NORMAL,      // poster retrato 2:3
  FILEIRA_DESTAQUE,    // editorial selection: panoramic 16:9 landscape art
  FILEIRA_DESTAQUE_QUADRADO, // editorial selection: larger art at 4:3
  FILEIRA_TOP10,       // ranking usa poster retrato no legacy
  FILEIRA_COLECAO,     // awards / collections: intermediate landscape
  FILEIRA_SERVICO,     // catalog by service: compact landscape
  FILEIRA_SOCIAL,      // friends' activity: wide editorial with authorship
  FILEIRA_RETORNO,     // recently interrupted session: compact resume strip
  FILEIRA_CATALOGOS    // shortcuts to existing catalogs, not titles
} TipoFileira;

// The item under focus, with the rectangle it occupies on screen in THIS
// frame. The transition to the detail starts from there: the card doesn't
// "open a new screen", it flies until it becomes the hero — and without the
// real origin rect the animation would have to guess where it came from, which
// is exactly what makes a transition look cheap.
typedef struct {
  // Index IN THE CATALOG of the focused card. It was missing, and that is why the
  // detail always opened item 0: the destination screen had no way of knowing
  // what had been opened.
  int indice;
  GfxRect rect;
  const char *arte;
  const char *titulo;
  const char *genero;
  const char *meta;
} HomeItem;

int  home_iniciar(const char *dirArte);
int  home_item_focado(HomeItem *out);      // 0 if the focus hasn't been drawn yet
int  home_pode_opcoes_titulo(void);
// Poster trailer grown to full screen (CH+ on a playing poster): the overlay
// is drawn last, over the top bar (app.c), and the Home's keys go to it.
int  home_trailer_cheia(void);
void home_desenhar_recado(Uint32 agora);       // YELLOW: poster trailers on/off pill
void home_desenhar_sobre(Uint32 agora);        // foco em titulo que aceita OK longo
int  home_n_artes(void);                   // collection of backdrops, used by the detail
// Is there an assembled row? Lets the app know that the catalog ARRIVED after
// startup, and not just that it existed at the time of opening.
int  home_tem_fileiras(void);
const char *home_arte(int i);
const char *home_arte_hero(void);
int home_hero_retomada(void);  // spotlight's resume title index, -1 = none   // last landscape art the hero drew, "" if none
const char *home_backdrop(int i);   // art of catalog title i
void home_evento(const SDL_Event *e);
void home_atualizar(float dt, Uint32 agora);
// The profile selection covers the Home; discards a long OK and requests from the previous session.
void home_cancelar_interacao(void);
// Trailer on the highlight: `topo` (top) = 1 when the home is what is in front
// (no detail, player, panel, menu or card on top). app.c calls it per frame.
void home_trailer_passo(int topo, float dt, Uint32 agora);
void home_desenhar(Uint32 agora);

// Where the hero's ART was drawn in the last frame. The detail screen uses
// this to be born with the backdrop in the same place — the detail's background
// IS the art of the focused title, and it must not reappear, it must continue.
void home_hero_rect(float *x, float *y, float *w, float *h);
void home_encerrar(void);
// Records the interrupted title for the "Retomar agora" (Resume now) contextual
// strip. The strip only exists while the progress makes sense (neither start
// nor end).
void home_registrar_retorno(int indice, double posSeg, double durSeg);
int  home_quer_sair(void);
// Drops the "Resume now" row (poster menu); Continue watching is untouched.
void home_dispensar_retorno(void);
int  home_pediu_abrir(void);   // OK pressionado: consome o pedido
int  home_pediu_tocar(void);   // OK on a resume card with "OK on the card" = Resume
int  home_pediu_menu(void);    // LEFT on the first column: calls the menu
int home_pediu_social(void);
int home_pediu_pessoa_social(CatItem *saida);
// OK on a channel row ("Ver tudo" of it, or on a channel card — which then
// receives the id so the guide already opens focused on it). `id` may be NULL.
int  home_pediu_guia(char *id, int tam);
// OK on the Schedule row's "See all" card: open the Schedule tab.
int  home_pediu_agenda(void);

#endif
