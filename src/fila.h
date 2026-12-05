#ifndef NV_FILA_H
#define NV_FILA_H
// WATCH QUEUE (Better Nuvio 1.6 "Fila"): titles lined up to watch next, per
// profile, on this TV only (fila-p<N>.txt). When a movie ends, the next queued
// title opens; with binge mode on it starts playing by itself.
#define FILA_MAX 50
typedef struct { char imdb[32]; char tipo[16]; char titulo[128]; } FilaItem;

void fila_carregar(int perfil);           // startup and every profile switch
int  fila_n(void);
const FilaItem *fila_item(int i);
int  fila_tem(const char *imdb);
// Adds at the end, or removes when already there. Returns 1 when it is now queued.
int  fila_alternar(const char *imdb, const char *tipo, const char *titulo);
void fila_remover(const char *imdb);
void fila_limpar(void);
// The next queued title that is not `atual` (may be NULL). NULL when empty.
const FilaItem *fila_proximo(const char *atual);
// Binge mode: the next queued title starts playing without a click.
int  fila_maratona(void);
void fila_definir_maratona(int ligado);
#endif
