// 1.6 LOADING SKELETONS: shimmering shapes of what is coming (a row title and
// its cards, text lines) instead of a "Loading…" sentence. Same surface and
// light sweep as gfx_esqueleto everywhere, so loading looks one way app-wide.
#ifndef ESQUELETO_H
#define ESQUELETO_H

// One rounded text bar.
void esq_barra(float x, float y, float w, float h, float a);
// A row: title bar, then `n` cards of cw x ch spaced by `gap`.
void esq_fileira(float x, float y, float cw, float ch, float gap, int n,
                 float raioPx, float a);
// `n` text lines of width w (the last one shorter), line height `ld`.
void esq_linhas(float x, float y, float w, int n, float ld, float a);

#endif
