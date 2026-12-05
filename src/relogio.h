#ifndef NV_RELOGIO_H
#define NV_RELOGIO_H

/* INTERPOLATED video clock (#92). The LG pipeline only reports the position in
 * the currentTime event, every ~200 ms (measured on the C9 on 23/09: 1732
 * intervals, mean 200.9 ms, 197..247). Whoever draws at 60 frames per second and
 * uses the last number received moves in steps and, on average, 100 ms behind.
 *
 * Each sample (position, monotonic instant at which it arrived) gives an
 * estimate of the offset between the monotonic clock and the video's:
 * off = pos - now. The delivery delay only ADDS to the arrival instant, so the
 * least delayed sample is the one with the LARGEST off — the clock uses the
 * maximum of the latest samples. */

#define RELOGIO_AMOSTRAS 12

typedef struct {
  double off[RELOGIO_AMOSTRAS];
  int    n, prox;
  double ultPos, ultAgora;   // ultima amostra
  double saida;              // last value returned (so as not to go backward)
  int    tocando, temAmostra;
} Relogio;

void   relogio_zerar(Relogio *r);
/* Call on every frame: posSeg is the pipeline's number (may repeat), agora
 * is in monotonic seconds. A new sample is detected by the change in posSeg. */
void   relogio_amostra(Relogio *r, double posSeg, double agora, int tocando);
double relogio_ler(Relogio *r, double agora);

#endif
