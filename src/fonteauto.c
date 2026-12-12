#include "fonteauto.h"
#include <stddef.h>

static int naFila(const int *fila, int n, int i) {
  int j;
  for (j = 0; j < n; j++) if (fila[j] == i) return 1;
  return 0;
}

int fonteauto_fila(int modo, int total, int preferida, const long *pontos,
                   const unsigned char *acimaTeto, const unsigned char *excluida,
                   int max, int *fila) {
  int n = 0;
  if (!fila || max < 1 || total < 1) return 0;

  // THE PREFERRED ONE GOES FIRST in both modes: it is the source the person chose
  // by hand for this title (issues #56 and #57). It is still ONE candidate — in
  // FIRST mode it is the only one checked, and no other is touched.
  if (preferida >= 0 && preferida < total && !(excluida && excluida[preferida]))
    fila[n++] = preferida;

  if (modo == FONTEAUTO_PRIMEIRA) {
    // Addon order, with those within the ceiling before those outside. The ceiling is
    // a preference, not a filter (see cabeNoTeto in streams.c): a list of only
    // 4K with a 1080p ceiling still plays.
    int passo, i;
    for (passo = 0; passo < 2 && n < max; passo++)
      for (i = 0; i < total && n < max; i++) {
        int acima = acimaTeto && acimaTeto[i];
        if ((passo == 0) == acima) continue;
        if ((excluida && excluida[i]) || naFila(fila, n, i)) continue;
        fila[n++] = i;
      }
    return n;
  }

  // BEST: those with the highest score, in order — the same order the earlier serial
  // loop went through. `>` and not `>=`: on a tie the first of the list stays.
  while (n < max) {
    int melhor = -1, i;
    long maior = 0;
    for (i = 0; i < total; i++) {
      long p;
      if ((excluida && excluida[i]) || naFila(fila, n, i)) continue;
      p = pontos ? pontos[i] : 0;
      if (melhor < 0 || p > maior) { melhor = i; maior = p; }
    }
    if (melhor < 0) break;
    fila[n++] = melhor;
  }
  return n;
}

int fonteauto_tentativas(int modo, int pedidas) {
  if (modo == FONTEAUTO_PRIMEIRA) return 1;
  return pedidas < 1 ? 1 : pedidas;
}

int fonteauto_primeira(const int *fila, int n, FonteVerificar verificar,
                       FonteFalhou falhou, void *u, int *tocadas) {
  int q, conta = 0, escolhida = -1;
  if (fila && verificar)
    for (q = 0; q < n; q++) {
      conta++;
      if (verificar(fila[q], u)) { escolhida = fila[q]; break; }
      if (falhou) falhou(fila[q], u);
    }
  if (tocadas) *tocadas = conta;
  return escolhida;
}

int fonteauto_bem_semeada(int seeders, int topo) {
  if ((long)seeders * 2 >= topo) return 1;
  return seeders >= FONTEAUTO_SEMENTES_FARTAS && (long)seeders * 4 >= topo;
}

void fonteauto_sementes(int total, const int *grupo, const int *seeders, long *pontos) {
  int i, j;
  if (!grupo || !seeders || !pontos) return;
  for (i = 0; i < total; i++) {
    int topo = 0, achou = 0;
    long piso = 0;
    if (grupo[i] < 0) continue;
    for (j = 0; j < total; j++)
      if (grupo[j] == grupo[i] && seeders[j] > topo) topo = seeders[j];
    if (fonteauto_bem_semeada(seeders[i], topo)) continue;
    // The ORIGINAL scores decide the floor, so the order of this loop does not
    // matter: a source never lowered is the only kind that sets it.
    for (j = 0; j < total; j++)
      if (grupo[j] == grupo[i] && fonteauto_bem_semeada(seeders[j], topo) &&
          (!achou || pontos[j] < piso)) { piso = pontos[j]; achou = 1; }
    if (achou && pontos[i] >= piso) pontos[i] = piso - 1;
  }
}
