/* Fake GL for tests/ass_pisca.c: included BEFORE everything (-include), the
 * macros rename the prototypes of the OpenGL headers and the calls from
 * src/ass_render.c to test functions, which only count. No GL context and no
 * window. */
#define glGenTextures    test_glGenTextures
#define glDeleteTextures test_glDeleteTextures
#define glBindTexture    test_glBindTexture
#define glTexImage2D     test_glTexImage2D
#define glTexParameteri  test_glTexParameteri
