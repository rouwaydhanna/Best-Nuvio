#include "focus.h"
#include <string.h>

void focus_start(Focus *f, int nRows, const int *nColumns) {
  memset(f, 0, sizeof *f);
  if (nRows > FOCUS_MAX_ROWS) nRows = FOCUS_MAX_ROWS;
  f->nRows = nRows;
  for (int i = 0; i < nRows; i++) f->nColumns[i] = nColumns[i];
}

int focus_move(Focus *f, int dx, int dy) {
  int fBefore = f->row, cBefore = f->column;

  if (dx) {
    int new_one = f->column + dx;
    if (new_one >= 0 && new_one < f->nColumns[f->row]) f->column = new_one;
  }
  if (dy) {
    // SKIPS an empty row. In a movie the season and episode rows have
    // zero columns, and landing on them was focus on something the screen does not even draw: the
    // D-pad seemed stuck and the scroll still aimed at the empty group. A row
    // with no item must never receive focus, so the search continues in the same direction
    // until it finds one that has — or gives up at the edge, returning 0.
    int new2 = f->row + dy;
    while (new2 >= 0 && new2 < f->nRows && f->nColumns[new2] <= 0) new2 += dy;
    if (new2 >= 0 && new2 < f->nRows) {
      // stores where it was in this row before leaving
      f->columnRemembered[f->row] = f->column;
      f->row = new2;
      int target = f->columnRemembered[new2];
      if (target >= f->nColumns[new2]) target = f->nColumns[new2] - 1;
      if (target < 0) target = 0;
      f->column = target;
    }
  }
  return (f->row != fBefore || f->column != cBefore);
}

int focus_move_grade(Focus *f, int dx, int dy) {
  int fBefore = f->row, cBefore = f->column;

  if (dx) {
    int new_one = f->column + dx;
    if (new_one >= 0 && new_one < f->nColumns[f->row]) f->column = new_one;
  }
  if (dy) {
    // Same rule of SKIPPING an empty row as focus_move: a row with no item
    // never receives focus.
    int new2 = f->row + dy;
    while (new2 >= 0 && new2 < f->nRows && f->nColumns[new2] <= 0) new2 += dy;
    if (new2 >= 0 && new2 < f->nRows) {
      int target = f->column;
      // The memory is still WRITTEN, in case the same structure is
      // also traversed by focus_move (the library switches mode and
      // restarts focus); it is just not READ here.
      f->columnRemembered[f->row] = f->column;
      if (target >= f->nColumns[new2]) target = f->nColumns[new2] - 1;
      if (target < 0) target = 0;
      f->row = new2;
      f->column = target;
    }
  }
  return (f->row != fBefore || f->column != cBefore);
}

int focus_index(const Focus *f, int row, int column) {
  return (f->row == row && f->column == column);
}
