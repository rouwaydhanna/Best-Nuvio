// ISSUE #130: HOW MANY URLS THE AUTOMATIC CHOICE TOUCHES BEFORE PLAYING THE VIDEO.
//
// The reporter saw 6 files of the same series in TorBox's panel after ONE
// playback. Each "touch" here is what costs a file on the debrid account: the
// GET with Range on the AIOStreams link or debrid.c's createtorrent. The test
// has no network — it counts the verificar() calls streams.c would make.
//
//   bash tests/fonteauto.sh
#include "fonteauto.h"
#include <stdio.h>
#include <string.h>

static int falhas;
#define CONFERE(c, ...) do { if (!(c)) { falhas++; printf("FALHOU %s:%d: ", __FILE__, __LINE__); \
  printf(__VA_ARGS__); printf("\n"); } } while (0)

#define N 12
typedef struct {
  int boa[N];            // 1 = a verificacao aprova
  int tocou[N];          // how many times this source's URL was touched
  unsigned char excl[N]; // the exclusion from the list (stream_automatico_excluir)
  int total;             // toques somados
} Cena;

static int verificar(int i, void *u) {
  Cena *c = u;
  c->tocou[i]++;
  c->total++;
  return c->boa[i];
}
static void falhou(int i, void *u) { ((Cena *)u)->excl[i] = 1; }

static void cena(Cena *c, int boas) {
  int i;
  memset(c, 0, sizeof *c);
  for (i = 0; i < N; i++) c->boa[i] = boas;
}

// Uma escolha, como stream_primeira_boa: fila + verificacao em serie.
static int escolher(Cena *c, int modo, int pedidas, int preferida,
                    const long *pontos, const unsigned char *acima, int *tocadas) {
  int fila[16], nf;
  nf = fonteauto_fila(modo, N, preferida, pontos, acima, c->excl,
                      fonteauto_tentativas(modo, pedidas), fila);
  return fonteauto_primeira(fila, nf, verificar, falhou, c, tocadas);
}

// THE WHOLE PLAYBACK, as app.c conducts it: picks, hands to the player, and if
// the player fails (or, in "Primeira da lista", if the check fails) tries the
// next while it fits in 1 + repor. `tocaNoPlayer[i]` = 1 if the player opens
// that source. Returns the index that played or -1.
static int reproduzir(Cena *c, int modo, int repor, const int *tocaNoPlayer,
                      const long *pontos) {
  int tentativas = 0, maximo = 1 + repor;
  for (;;) {
    int e = escolher(c, modo, 8, -1, pontos, NULL, NULL);
    if (e < 0) {
      // app.c: only "Primeira da lista" resends after an empty check.
      if (modo == FONTEAUTO_PRIMEIRA && ++tentativas < maximo) continue;
      return -1;
    }
    tentativas++;
    if (tocaNoPlayer[e]) return e;
    c->excl[e] = 1;                       // tentarProximaFonteVOD
    if (tentativas >= maximo) return -1;
  }
}

int main(void) {
  Cena c;
  int e, tocadas, i;
  long pts[N];
  unsigned char acima[N];
  int player[N];

  for (i = 0; i < N; i++) pts[i] = 1000 + i;   // the BEST is the last

  // 1) The report's case: everything cached, everything works. "Primeira da lista"
  //    touches ONE URL — index 0's, in the addon's order.
  cena(&c, 1);
  e = escolher(&c, FONTEAUTO_PRIMEIRA, 8, -1, pts, NULL, &tocadas);
  CONFERE(e == 0, "primeira da lista escolheu %d", e);
  CONFERE(tocadas == 1 && c.total == 1, "primeira da lista tocou %d URLs", c.total);

  // 2) "Melhor fonte" with everything working: also ONE URL, the highest-scoring
  //    one. The parallel batch from before touched at least 4 here (4 threads
  //    leaving together).
  cena(&c, 1);
  e = escolher(&c, FONTEAUTO_MELHOR, 8, -1, pts, NULL, &tocadas);
  CONFERE(e == N - 1, "melhor fonte escolheu %d", e);
  CONFERE(c.total == 1, "melhor fonte tocou %d URLs com a primeira servindo", c.total);

  // 3) The preferred one (fontepref) goes in front in both modes, and remains ONE
  //    candidate in "Primeira da lista" mode.
  cena(&c, 1);
  e = escolher(&c, FONTEAUTO_PRIMEIRA, 8, 5, pts, NULL, &tocadas);
  CONFERE(e == 5 && c.total == 1, "preferida: escolheu %d, tocou %d", e, c.total);

  // 4) "Primeira da lista" never checks a second one, even when the first doesn't
  //    work: whoever decides whether to try another is app.c's budget.
  cena(&c, 1); c.boa[0] = 0;
  e = escolher(&c, FONTEAUTO_PRIMEIRA, 8, -1, pts, NULL, &tocadas);
  CONFERE(e == -1 && c.total == 1, "primeira que falha: escolheu %d, tocou %d", e, c.total);
  CONFERE(c.excl[0] == 1, "a que falhou nao saiu da fila");
  //    ...and the next call goes to 1, without touching 0 again.
  e = escolher(&c, FONTEAUTO_PRIMEIRA, 8, -1, pts, NULL, &tocadas);
  CONFERE(e == 1 && c.tocou[0] == 1 && c.total == 2, "reenvio: %d, 0 tocada %dx", e, c.tocou[0]);

  // 5) Quality ceiling: the one over the ceiling goes to the end, without leaving.
  cena(&c, 1);
  memset(acima, 0, sizeof acima); acima[0] = acima[1] = 1;
  e = escolher(&c, FONTEAUTO_PRIMEIRA, 8, -1, pts, acima, &tocadas);
  CONFERE(e == 2 && c.total == 1, "teto: escolheu %d", e);
  memset(acima, 1, sizeof acima);
  cena(&c, 1);
  e = escolher(&c, FONTEAUTO_PRIMEIRA, 8, -1, pts, acima, &tocadas);
  CONFERE(e == 0, "tudo acima do teto: escolheu %d (tem de tocar mesmo assim)", e);

  // 6) "Melhor fonte" with the two best failing: in series, stops at the third —
  //    3 URLs, never the fourth.
  cena(&c, 1); c.boa[N - 1] = c.boa[N - 2] = 0;
  e = escolher(&c, FONTEAUTO_MELHOR, 8, -1, pts, NULL, &tocadas);
  CONFERE(e == N - 3 && c.total == 3, "melhor com 2 falhas: %d, tocou %d", e, c.total);
  CONFERE(c.tocou[N - 4] == 0, "tocou uma candidata depois da que serviu");

  // 7) The `tentativas` limit holds: nothing works, 8 requested, 8 touched.
  cena(&c, 0);
  e = escolher(&c, FONTEAUTO_MELHOR, 8, -1, pts, NULL, &tocadas);
  CONFERE(e == -1 && c.total == 8, "nada serve: tocou %d", c.total);

  // 8) THE WHOLE PLAYBACK in "Primeira da lista" with the default (repor = 2):
  //    0 fails the check, 1 hangs in the player, 2 plays.
  //    3 URLs, each ONE time.
  cena(&c, 1); c.boa[0] = 0;
  for (i = 0; i < N; i++) player[i] = 1;
  player[1] = 0;
  e = reproduzir(&c, FONTEAUTO_PRIMEIRA, 2, player, pts);
  CONFERE(e == 2 && c.total == 3, "fluxo repor=2: tocou %d, total %d", e, c.total);
  for (i = 0; i < N; i++) CONFERE(c.tocou[i] <= 1, "URL %d tocada %dx", i, c.tocou[i]);

  // 9) "Outra fonte se falhar" turned off: one URL and done.
  cena(&c, 1);
  for (i = 0; i < N; i++) player[i] = 0;
  e = reproduzir(&c, FONTEAUTO_PRIMEIRA, 0, player, pts);
  CONFERE(e == -1 && c.total == 1, "repor=0: tocou %d URLs", c.total);

  // 10) Pior caso limitado: nada toca no player, repor = 3 -> 4 URLs.
  cena(&c, 1);
  e = reproduzir(&c, FONTEAUTO_PRIMEIRA, 3, player, pts);
  CONFERE(e == -1 && c.total == 4, "repor=3, nada toca: %d URLs", c.total);

  // 11) "Melhor fonte" in the whole flow with everything working: ONE URL.
  cena(&c, 1);
  for (i = 0; i < N; i++) player[i] = 1;
  e = reproduzir(&c, FONTEAUTO_MELHOR, 2, player, pts);
  CONFERE(e == N - 1 && c.total == 1, "melhor, fluxo: %d URLs", c.total);

  CONFERE(fonteauto_tentativas(FONTEAUTO_PRIMEIRA, 8) == 1, "primeira pede mais de 1");
  CONFERE(fonteauto_tentativas(FONTEAUTO_MELHOR, 8) == 8, "melhor mudou de 8");

  if (falhas) { printf("fonteauto: %d falha(s)\n", falhas); return 1; }
  printf("fonteauto: tudo ok\n");
  return 0;
}
