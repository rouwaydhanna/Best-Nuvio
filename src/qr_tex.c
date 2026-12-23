#include "qr_tex.h"
#include "qr.h"
#include "gfx.h"
#include <stdlib.h>
#include <string.h>

#define QUIET 4   // modules of silence on each side; a camera needs them

int qr_tex(GLuint *tex, const char *text) {
  Qr q; int side; unsigned char *px;
  if (!text || !text[0] || !qr_generate(&q, text)) return 0;
  side = q.side + 2 * QUIET;
  px = malloc((size_t)side * side * 3);
  if (!px) return 0;
  memset(px, 255, (size_t)side * side * 3);
  for (int y = 0; y < q.side; y++)
    for (int x = 0; x < q.side; x++)
      if (qr_module(&q, x, y)) memset(px + ((size_t)(y + QUIET) * side + x + QUIET) * 3, 0, 3);
  if (!*tex) glGenTextures(1, tex);
  glBindTexture(GL_TEXTURE_2D, *tex);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, side, side, 0, GL_RGB, GL_UNSIGNED_BYTE, px);
  // NEAREST: a module blurred into its neighbour is what a camera cannot read.
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  gfx_tex_forget(0);   // bound outside gfx_rect
  free(px);
  return 1;
}
