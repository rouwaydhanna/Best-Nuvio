#ifndef NV_LEGENDA_H
#define NV_LEGENDA_H
#include <stddef.h>

// How many blocks can be on the air AT THE SAME TIME.
//
// SRT never needed this: one block at a time, and the old parser returned only
// one. A fansub ASS does — the line at the bottom and the translated sign at the top
// are two SIMULTANEOUS events, and showing only one is exactly the "half of the
// lines that disappear" of the issue #92 report.
//
// THREE and not more: each block costs up to four line rasterizations, and
// text.c only rasterizes TXT_POR_QUADRO (4) per frame. With three blocks the worst
// case already takes three frames to settle; with eight, the subtitle would appear
// visibly in pieces.
#define LEGENDA_SIMULTANEAS 3

typedef struct {
  double inicio, fim;
  char texto[768];

  // --- WHAT THE ASS FILE SAYS ABOUT THIS BLOCK -------------------------------
  //
  // Everything here is born ZEROED in the SRT/VTT path, and the drawing treats zero as
  // "the file said nothing" — and then the person's preference rules.

  // ASS anchor 1..9 (1 = bottom-left, 5 = middle-center, 9 = top-right).
  // 0 = the file did not declare; uses the position chosen in the tracks sheet.
  short an;
  short negrito, italico;
  // 0xRRGGBB, or -1 when the file brings no color of its own.
  int   cor;
  // \pos(x,y) in units of `resX`/`resY`. Negative = no \pos.
  float posX, posY;
  // PlayResX/PlayResY from the header (0 when absent). It is the rule of three that
  // turns the file's \pos into a screen pixel: a fansub made at 1280x720
  // positions at 1280x720, and drawing that at 1920 without converting throws the text
  // to the left of the screen.
  float resX, resY;
  // Reading order in the file. It survives the sort by time and serves as a
  // tie-breaker: two events at the same instant stack in the order in
  // which the fansub wrote them, which is the order in which it thought out the screen.
  int   ordem;
} LegendaCue;

/* OpenSubtitles is drawn by the UI, above the video plane. */
void legenda_carregar(const char *url);
void legenda_desligar(void);
// Turns on with a body already in memory (synchronous parser). See the note in legenda.c.
void legenda_definir_corpo(const char *corpo);
/* The same, for the next batch of the same track: without erasing the frame. */
void legenda_atualizar_corpo(const char *corpo);
/* GENERATION OF THE ACTIVE TRACK. Every change of subtitle owner (turn off, load,
 * define) increments it. Whoever delivers in the background (mkvass) keeps the
 * generation it received and delivers WITH it: if the subtitle changed owner in the middle
 * (another track, external, turned off), the batch is discarded instead of turning the
 * old track back on. definir_se returns the new generation (0 = discarded);
 * atualizar_se returns 1 when it published (same generation, subtitle on). */
unsigned legenda_geracao(void);
int      legenda_ligada_em(unsigned geracao);
unsigned legenda_definir_corpo_se(const char *corpo, unsigned geracao);
int      legenda_atualizar_corpo_se(const char *corpo, unsigned geracao);
int  legenda_texto(double posSeg, int atrasoMs, char *dst, size_t tam);

// All the blocks alive at `posSeg`, up to `max`. Returns how many it filled.
// Order: the file's (see `ordem`), which is the stacking order on screen.
int  legenda_cues(double posSeg, int atrasoMs, LegendaCue *dst, int max);
// Navigable window around the line nearest to posSeg. `deslocamento`
// runs through the whole track, without copying all the cues to the UI's memory.
// `foco` is relative to dst; `inicio` is the absolute index of the first cue.
int  legenda_falas(double posSeg, int deslocamento, LegendaCue *dst, int max,
                   int *foco, int *inicio, int *total);

/* Pure parser, also used by the regression. The caller frees *saida.
 * RECOGNIZES THE FORMAT BY ITSELF: SRT/VTT by the "-->" and ASS/SSA by the header.
 * This is where every .ass file used to die silently — the scan looked for
 * "-->" and a `Dialogue:` has none, so a perfectly valid ASS
 * returned ZERO blocks and the screen had no subtitle without saying why. */
int legenda_extrair(const char *corpo, LegendaCue **saida);

/* The two parsers, exposed so the test can cover each one without depending on the
 * detection heuristic. */
int legenda_extrair_srt(const char *corpo, LegendaCue **saida);
int legenda_extrair_ass(const char *corpo, LegendaCue **saida);
/* 1 when the body looks like ASS/SSA. */
int legenda_eh_ass(const char *corpo);

#endif
