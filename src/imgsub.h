// Decoded image subtitles (PGS), indexed by time. The subtitle engine's fetch
// thread writes (windows ahead of the playhead, possibly overlapping); the
// draw thread reads. Each frame is immutable and reference counted: drawing
// holds the frame on screen without blocking the writer.
// Ported from Nuvio Native Legacy (iqui27/nuvio-native-legacy, GPL-3.0).
#ifndef NV_IMGSUB_H
#define NV_IMGSUB_H
#include "pgs.h"

typedef struct ImgsubFrame {
  double ini, end_pos;           // fim < 0: unknown, lasts until the next frame
  int screen_w, screen_h, n;     // n == 0: "clear the screen" mark
  PgsObject obj[PGS_MAX_OBJ];
  int refs;
  unsigned id;               // unique per frame: key of the draw texture cache
} ImgsubFrame;

// Stores the decoded frame (takes the bitmaps: q->obj[i].rgba becomes NULL).
void imgsub_by(unsigned owner, double ini, double end_pos, PgsFrame *q);
void imgsub_clear(void);
// Records that `dono`'s fetched windows cover the file up to `ate` seconds, so
// the last frame inside them stays on screen until there (PGS has no end time:
// the next display set ends a frame).
void imgsub_cover(unsigned owner, double until);
// Owner (subtitle selection) the stored frames belong to. imgsub_clear zeroes it.
unsigned imgsub_owner_current(void);
// Frame that should be on screen at `t`, or NULL. Give it back with soltar.
ImgsubFrame *imgsub_take(double t);
void imgsub_release(ImgsubFrame *);
// How long the last frame stays without another one replacing it.
#define IMGSUB_DUR_DEFAULT 5.0
// Draws the frame for `t` into the video rectangle (x,y,w,h); 1 if it drew.
// Only frames of owner `dono` are shown. In imgsub_gl.c: needs GL.
int imgsub_draw(unsigned owner, double t, float x, float y, float w, float h, float alpha);
// Frees the texture cache on the draw thread, with the GL context current.
void imgsub_gl_clear(void);
#endif
