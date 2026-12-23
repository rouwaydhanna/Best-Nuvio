// A QR code as a texture: one pixel per module, light, with its quiet zone.
#ifndef NV_QR_TEX_H
#define NV_QR_TEX_H
#include "gl_compat.h"
// Makes *tex on the first call and replaces its picture after that. 1 = done.
int qr_tex(GLuint *tex, const char *text);
#endif
