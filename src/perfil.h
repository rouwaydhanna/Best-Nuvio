// Trakt profile and statistics screen.
//
// The module is deliberately "dumb" about the network: it receives a ready snapshot of
// data, keeps a copy and draws. This lets the app fetch Trakt in
// a worker without ever blocking the TV's SDL/GLES frame.
#ifndef NV_PERFIL_H
#define NV_PERFIL_H

#include <SDL2/SDL.h>
#include <stdint.h>

// FOUR, and not eight and six. The screen no longer scrolls: four highlight
// cards and four genre pills fit, and fetching more than is drawn only
// produces dead fields in the snapshot.
#define PERFIL_MAX_GENEROS    4
#define PERFIL_MAX_DESTAQUES  4
#define PERFIL_MAX_DIAS       42

typedef struct {
  char nome[40];
  int  quantidade;
  uint32_t cor;              // 0xRRGGBB; zero uses the screen's palette
} PerfilGenero;

typedef struct {
  char id[64];               // imdb/trakt/slug, devolvido sem interpretacao
  char titulo[128];
  char detalhe[96];          // ex.: "T2E3 · Solo" ou "Filme"
  char poster[768];
  char backdrop[768];
  int  plays;
  int  minutos;
} PerfilDestaque;

typedef struct {
  char nome[96];
  char usuario[64];
  char avatar[768];
  char periodo[48];          // ex.: "SETEMBRO 2026"

  int minutos;
  int plays;
  int filmes;
  int episodios;

  int streakAtual;
  // streakAnterior WAS REMOVED: it was declared, zeroed by memset and never read
  // or written by anyone — neither the producer (trakt.c) nor the screen.
  int diasAtivosMes;
  int diasAtivosAno;
  int primeiroDiaSemana;     // 0=domingo..6=sabado
  int nDias;
  unsigned short atividade[PERFIL_MAX_DIAS];

  int nGeneros;
  PerfilGenero generos[PERFIL_MAX_GENEROS];
  int nDestaques;
  PerfilDestaque destaques[PERFIL_MAX_DESTAQUES];
  // Zero is the safe default for old producers. The monthly snapshot doesn't
  // prove yearly coverage or a streak that crosses the month boundary.
  int parcial;
  int anoCompleto;
  int streakCompleto;
  char aviso[160];
} PerfilDados;

typedef enum {
  PERFIL_ESTADO_CARREGANDO = 0,
  PERFIL_ESTADO_ATUALIZANDO,
  PERFIL_ESTADO_PRONTO,
  PERFIL_ESTADO_STALE,
  PERFIL_ESTADO_ERRO,
  PERFIL_ESTADO_SEM_ATIVIDADE,
  PERFIL_ESTADO_PRIVADO,
  PERFIL_ESTADO_DESCONECTADO,
  PERFIL_ESTADO_INDISPONIVEL
} PerfilEstado;

// Opaque identifier of a selected work. The router resolves the item in the
// current catalog before opening the detail, without inventing metadata.
typedef struct {
  char id[64];
  char titulo[128];
} PerfilItemSelecionado;

int  perfil_iniciar(void);
void perfil_encerrar(void);

void perfil_abrir(void);
// perfil_abrir_lateral / perfil_lateral / perfil_pediu_completo WERE REMOVED.
//
// They were the "Sua atividade" panel: a 776px card on the right, with "Fechar",
// "Atualizar" and "Ver perfil completo", opened by the BLUE key and by the
// "Perfil e Stats" menu item. Both paths now go straight to what they
// promised — BLUE opens the Salvos panel (salvospainel.h) and the menu item
// opens this full screen. With no caller, the side mode was dead code
// drawing a third state nobody reached anymore.
void perfil_fechar(void);
int  perfil_aberto(void);
int  perfil_quer_sair(void);       // consumes the back request

// While loading, the screen preserves the structure with skeletons. A
// NULL snapshot/no activity produces the empty state, never invented numbers.
void perfil_definir_carregando(int carregando);
void perfil_definir_dados(const PerfilDados *dados);
// Preserves the last snapshot when an update fails. Without a snapshot, OK
// asks for a retry. The caller does the network and consumes the flag below.
void perfil_definir_erro(const char *mensagem);
void perfil_definir_estado(PerfilEstado estado, const char *mensagem);
PerfilEstado perfil_estado(void);
int  perfil_pediu_atualizar(void);

void perfil_evento(const SDL_Event *e);
void perfil_atualizar(float dt, Uint32 agora);
void perfil_desenhar(Uint32 agora);

// Returns 1 once after OK on a highlight. `saida`, if not NULL, receives a stable
// copy of the item so the app can open details without depending on internal storage.
int perfil_item_selecionado(PerfilDestaque *saida);

#endif
