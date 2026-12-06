#ifndef NV_SEEKR_H
#define NV_SEEKR_H
#include "gl_compat.h"

// The key and the counter belong to the account logged in on this TV.
int seekr_chave_configurada(void);
int seekr_chave_pessoal_configurada(void);
int seekr_chave_integrada(void);
int seekr_definir_chave(const char *chave); // string vazia remove; nunca expor em UI/log
int seekr_usadas_hoje(void);
// What Seekr answered for the last title this session (shown in Settings so a
// rejected key or a title without thumbnails is not a silent nothing).
enum { SEEKR_EST_NADA, SEEKR_EST_OK, SEEKR_EST_SEM_PREVIA, SEEKR_EST_RECUSADA,
       SEEKR_EST_LIMITE, SEEKR_EST_REDE };
int seekr_estado(void);

void seekr_preparar(const char *imdb, long tmdb, int temporada, int episodio);
void seekr_duracao(double segundos); // call only with a real pipeline duration
void seekr_prefetch(double segundos); // a thumbnail close to the start position
void seekr_bombear(void);            // GL upload, only on the draw thread
int seekr_previa(double segundos, GLuint *tex, double *cueSegundos);
#define SEEKR_PREVIAS 5
typedef struct {
  GLuint tex;
  double segundos;
  float aspecto;
  int valido;
} SeekrPrevia;
// O centro e o cue escolhido; os vizinhos seguem a ordem do VTT. Extremos
// ficam invalidos, sem repetir o primeiro/ultimo quadro para preencher a fila.
int seekr_faixa(double segundos, SeekrPrevia quadros[SEEKR_PREVIAS]);
void seekr_fechar(void);

// Pure WebVTT reader, used by the test and by the worker. Returns the number of cues.
typedef struct {
  double inicio, fim;
  char url[768];
  int x, y, w, h;
} SeekrCue;
int seekr_ler_vtt(const char *vtt, SeekrCue *saida, int max);
int seekr_escolher_cue(const SeekrCue *cues, int n, double segundoFonte);
#endif
