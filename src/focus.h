// Spatial focus manager with COLUMN MEMORY per row.
//
// Column memory is the detail that separates good navigation from an annoying one:
// when going down from row 1 (column 5) to row 2 and coming back, focus must
// return to column 5, not column 0. tvOS does this; without it the user
// loses their place every time they switch rows.
#ifndef NV_FOCUS_H
#define NV_FOCUS_H

// WAS 32, and the Library grid is one focus row PER ROW of posters:
// 30 rows x 6 = 180 navigable titles, and in list view (1 column) only
// 30. Whatever went past that existed in the counter and never showed up on screen — the
// other half of Owlphibia29's issue. 700 rows cover the whole Library
// grid (CAT_MAX + SALVOS_MAX = 4000 titles / 6). The home has its own ceiling
// (MAX_FIL, 32) and so does search (BU_MAX_FILEIRAS), so this only costs memory:
// ~5.6 KB per Foco, and there are five in the app.
#define FOCUS_MAX_FILEIRAS 700

typedef struct {
  int fileira;
  int coluna;
  int colunaLembrada[FOCUS_MAX_FILEIRAS];
  int nFileiras;
  int nColunas[FOCUS_MAX_FILEIRAS];
} Foco;

void focus_iniciar(Foco *f, int nFileiras, const int *nColunas);
int  focus_mover(Foco *f, int dx, int dy);   // 1 se moveu

// GRID: up and down KEEPING the column, with no per-row memory.
//
// The column memory above is right for content ROWS, where each one
// has its own length and the person "keeps their place" in each. In a GRID
// it is a visible defect: the search keyboard has 6 columns per row, and
// going down from the letter "f" (column 5) landed on column 0 of the next row, because
// that is where the cursor had last been IN THAT row — on the "g" instead of the
// "l". From the couch this reads exactly like the report in issue #4: "if I move
// down or up, it jumps to a random letter". The library's poster grid
// has the same defect, for the same reason.
//
// Here the column is PRESERVED and merely clamped to the end of the destination row
// when it is shorter (the keyboard's last row has 3 keys, not 6).
int  focus_mover_grade(Foco *f, int dx, int dy);

int  focus_indice(const Foco *f, int fileira, int coluna);

#endif
