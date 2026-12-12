#ifndef NV_QUEUE_H
#define NV_QUEUE_H
// WATCH QUEUE (Better Nuvio 1.6 "Fila"): titles lined up to watch next, per
// profile, on this TV only (fila-p<N>.txt). When a movie ends, the next queued
// title opens; with binge mode on it starts playing by itself.
#define QUEUE_MAX 50
typedef struct { char imdb[32]; char kind[16]; char title_text[128]; } QueueItem;

void queue_load(int profile);           // startup and every profile switch
int  queue_n(void);
const QueueItem *queue_item(int i);
int  queue_has(const char *imdb);
// Adds at the end, or removes when already there. Returns 1 when it is now queued.
int  queue_toggle(const char *imdb, const char *kind, const char *title_text);
void queue_remove(const char *imdb);
void queue_clear(void);
// The next queued title that is not `atual` (may be NULL). NULL when empty.
const QueueItem *queue_next(const char *current);
// Binge mode: the next queued title starts playing without a click.
int  queue_binge(void);
void queue_set_binge(int on);
#endif
