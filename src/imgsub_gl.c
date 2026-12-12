// Drawing of decoded image subtitles (PGS): a frame becomes one texture per
// object, replaced only when the frame changes. Ported from Nuvio Native
// Legacy (iqui27/nuvio-native-legacy, src/imgsub_gl.c, GPL-3.0).
#include "imgsub.h"
#include "gfx.h"
#include <string.h>

static unsigned id;
static GLuint tex[PGS_MAX_OBJ];

void imgsub_gl_clear(void) {
  if (!id) return;
  glDeleteTextures(PGS_MAX_OBJ, tex);
  memset(tex, 0, sizeof tex);
  id = 0;
  gfx_tex_forget(0);
}

int imgsub_draw(unsigned owner, double t, float x, float y, float w, float h, float alpha) {
  ImgsubFrame *f;
  int i, ok = 0;
  if (!owner || owner != imgsub_owner_current()) f = NULL;
  else f = imgsub_take(t);
  if (!f || f->n < 1) {
    imgsub_release(f);
    imgsub_gl_clear();
    return 0;
  }
  if (f->id != id) {
    glDeleteTextures(PGS_MAX_OBJ, tex);
    memset(tex, 0, sizeof tex);
    for (i = 0; i < f->n; i++) {
      glGenTextures(1, &tex[i]);
      glBindTexture(GL_TEXTURE_2D, tex[i]);
      glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, f->obj[i].w, f->obj[i].h, 0,
                   GL_RGBA, GL_UNSIGNED_BYTE, f->obj[i].rgba);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    gfx_tex_forget(0);
    id = f->id;
  }
  // The PGS canvas (usually 1920x1080) maps onto the picture as it is shown,
  // so the subtitle follows aspect modes and the shrunken player.
  for (i = 0; i < f->n && f->screen_w > 0 && f->screen_h > 0; i++) {
    GfxRect r = {x + w * f->obj[i].x / f->screen_w, y + h * f->obj[i].y / f->screen_h,
                 w * f->obj[i].w / f->screen_w, h * f->obj[i].h / f->screen_h};
    gfx_rect(r, tex[i], GFX_TEXT, 0, 0, 0, 0, 1, 1, 1, alpha);
    ok = 1;
  }
  imgsub_release(f);
  return ok;
}
