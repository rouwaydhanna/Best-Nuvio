#include "focus.h"
#include <string.h>

void focus_iniciar(Foco *f, int nFileiras, const int *nColunas) {
  memset(f, 0, sizeof *f);
  if (nFileiras > FOCUS_MAX_FILEIRAS) nFileiras = FOCUS_MAX_FILEIRAS;
  f->nFileiras = nFileiras;
  for (int i = 0; i < nFileiras; i++) f->nColunas[i] = nColunas[i];
}

int focus_mover(Foco *f, int dx, int dy) {
  int fAntes = f->fileira, cAntes = f->coluna;

  if (dx) {
    int novo = f->coluna + dx;
    if (novo >= 0 && novo < f->nColunas[f->fileira]) f->coluna = novo;
  }
  if (dy) {
    // SKIPS an empty row. In a movie the season and episode rows have
    // zero columns, and landing on them was focus on something the screen does not even draw: the
    // D-pad seemed stuck and the scroll still aimed at the empty group. A row
    // with no item must never receive focus, so the search continues in the same direction
    // until it finds one that has — or gives up at the edge, returning 0.
    int nova = f->fileira + dy;
    while (nova >= 0 && nova < f->nFileiras && f->nColunas[nova] <= 0) nova += dy;
    if (nova >= 0 && nova < f->nFileiras) {
      // stores where it was in this row before leaving
      f->colunaLembrada[f->fileira] = f->coluna;
      f->fileira = nova;
      int alvo = f->colunaLembrada[nova];
      if (alvo >= f->nColunas[nova]) alvo = f->nColunas[nova] - 1;
      if (alvo < 0) alvo = 0;
      f->coluna = alvo;
    }
  }
  return (f->fileira != fAntes || f->coluna != cAntes);
}

int focus_mover_grade(Foco *f, int dx, int dy) {
  int fAntes = f->fileira, cAntes = f->coluna;

  if (dx) {
    int novo = f->coluna + dx;
    if (novo >= 0 && novo < f->nColunas[f->fileira]) f->coluna = novo;
  }
  if (dy) {
    // Same rule of SKIPPING an empty row as focus_mover: a row with no item
    // never receives focus.
    int nova = f->fileira + dy;
    while (nova >= 0 && nova < f->nFileiras && f->nColunas[nova] <= 0) nova += dy;
    if (nova >= 0 && nova < f->nFileiras) {
      int alvo = f->coluna;
      // The memory is still WRITTEN, in case the same structure is
      // also traversed by focus_mover (the library switches mode and
      // restarts focus); it is just not READ here.
      f->colunaLembrada[f->fileira] = f->coluna;
      if (alvo >= f->nColunas[nova]) alvo = f->nColunas[nova] - 1;
      if (alvo < 0) alvo = 0;
      f->fileira = nova;
      f->coluna = alvo;
    }
  }
  return (f->fileira != fAntes || f->coluna != cAntes);
}

int focus_indice(const Foco *f, int fileira, int coluna) {
  return (f->fileira == fileira && f->coluna == coluna);
}
