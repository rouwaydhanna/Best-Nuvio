/* Fake GL for tests/ass_pisca.c: included BEFORE everything (-include), the
 * macros rename the prototypes of the OpenGL headers and the calls from
 * src/assrender.c to test functions, which only count. No GL context and no
 * window. */
#define glGenTextures    teste_glGenTextures
#define glDeleteTextures teste_glDeleteTextures
#define glBindTexture    teste_glBindTexture
#define glTexImage2D     teste_glTexImage2D
#define glTexParameteri  teste_glTexParameteri
