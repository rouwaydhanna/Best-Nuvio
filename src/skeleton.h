// 1.6 LOADING SKELETONS: shimmering shapes of what is coming (a row title and
// its cards, text lines) instead of a "Loading…" sentence. Same surface and
// light sweep as gfx_skeleton everywhere, so loading looks one way app-wide.
#ifndef SKELETON_H
#define SKELETON_H

// One rounded text bar.
void left_bar(float x, float y, float w, float h, float a);
// A row: title bar, then `n` cards of cw x ch spaced by `gap`.
void left_row(float x, float y, float cw, float ch, float gap, int n,
                 float radiusPx, float a);
// `n` text lines of width w (the last one shorter), line height `ld`.
void left_lines(float x, float y, float w, int n, float ld, float a);

#endif
