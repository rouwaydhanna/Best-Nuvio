// Blu-ray image subtitles (PGS, S_HDMV/PGS in Matroska) decoded in software.
// LG's media pipeline does not list image subtitle tracks at all, so the app
// decodes and draws them itself. Plain C, no SDL, no network.
// Ported from Nuvio Native Legacy (iqui27/nuvio-native-legacy, GPL-3.0).
//
// Input: ONE display set as a sequence of segments WITHOUT the .sup "PG" +
// PTS/DTS header (type 1 byte, size 2 bytes BE, data): PCS, WDS, PDS, ODS...,
// END. The decoder keeps the epoch's palettes and objects, so display sets
// that only swap the palette or reuse an object work when fed in order. A set
// that references a missing object is dropped, never mistaken for "clear".
#ifndef NV_PGS_H
#define NV_PGS_H
#include <stddef.h>
#include <stdint.h>

#define PGS_MAX_OBJ 2

typedef struct {
  int x, y, w, h;      // position and size on the subtitle canvas (tela_w x tela_h)
  int forcado;         // the composition's "forced" flag
  uint8_t *rgba;       // w*h*4, straight (not premultiplied) RGBA; owned by the frame
} PgsObjeto;

typedef struct {
  int tela_w, tela_h;
  int n;               // 0 = empty composition: clears the screen
  PgsObjeto obj[PGS_MAX_OBJ];
} PgsQuadro;

typedef struct Pgs Pgs;
Pgs *pgs_novo(void);
void pgs_liberar(Pgs *);
// 1 = `q` is valid (n may be 0); free it with pgs_quadro_liberar. 0 = no usable
// composition (truncated, garbage, object that never arrived).
int pgs_decodificar(Pgs *, const uint8_t *buf, size_t n, PgsQuadro *q);
void pgs_quadro_liberar(PgsQuadro *);

// A .sup stream ("PG" + PTS + DTS + segment, repeated), as the subtitle service
// returns it, cut into display sets and decoded in order. Calls `entrega` once
// per decoded set with its start in seconds (PTS / 90 kHz); the callback takes
// ownership of the bitmaps in `q` (or frees them). Returns how many sets were
// delivered. A frame's end is unknown here: the next set (often an empty
// composition) ends it.
typedef void (*PgsEntrega)(double inicio, PgsQuadro *q, void *u);
int pgs_decodificar_sup(Pgs *, const uint8_t *sup, size_t n, PgsEntrega entrega, void *u);
#endif
