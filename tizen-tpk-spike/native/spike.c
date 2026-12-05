// libnvspike.so — phase 0 spike: 3 probes called via DllImport from the .NET app.
// nv_ping: proves the .so loaded and the ABI (calling convention, ints) matches.
// nv_thread_test: proves pthread inside the .so works (the TV's glibc/musl,
//   not the .NET host's).
// nv_draw: same path as src/gfx.c (VBO with quad, GL_TRIANGLE_STRIP) —
//   if NUI's GLView accepts the .so drawing into it, porting Nuvio's
//   renderer is viable.
#include <GLES2/gl2.h>
#include <pthread.h>

// Headers from the Tizen 10 rootstrap, but LINK against Tizen 9 (glibc 2.30):
// on glibc >= 2.34 pthread_create moved to libc with version GLIBC_2.34 and a
// TV with an older glibc would refuse the whole .so (see tools/tizen-tpk-spike.sh).
#include <stdio.h>
#include <string.h>

int nv_ping(void) { return 42; }

static void *thread_fn(void *arg) {
  int *ok = (int *)arg;
  *ok = 1;
  return NULL;
}

int nv_thread_test(void) {
  pthread_t t;
  int ok = 0;
  if (pthread_create(&t, NULL, thread_fn, &ok) != 0) return 0;
  pthread_join(t, NULL);
  return ok;
}

// One program/VBO set per GL context (0 = GLView, 1 = GLWindow):
// GL ids aren't valid across contexts, and both tests run at the same time.
#define NV_CTX 2
static GLuint progs[NV_CTX], vbos[NV_CTX];
static GLint uCores[NV_CTX];
static int quadros[NV_CTX];

static const char *VS =
  "attribute vec2 aPos;\n"
  "void main(){ gl_Position = vec4(aPos-0.5, 0.0, 1.0); }\n";
static const char *FS =
  "precision mediump float;\n"
  "uniform vec4 uCor;\n"
  "void main(){ gl_FragColor = uCor; }\n";

static GLuint compila(GLenum tipo, const char *src) {
  GLuint s = glCreateShader(tipo);
  glShaderSource(s, 1, &src, NULL);
  glCompileShader(s);
  return s;
}

static int nv_draw_init(int c) {
  GLuint vs = compila(GL_VERTEX_SHADER, VS);
  GLuint fs = compila(GL_FRAGMENT_SHADER, FS);
  GLuint p = glCreateProgram();
  glAttachShader(p, vs);
  glAttachShader(p, fs);
  glBindAttribLocation(p, 0, "aPos");
  glLinkProgram(p);
  GLint ok = 0;
  glGetProgramiv(p, GL_LINK_STATUS, &ok);
  if (!ok) return 0;
  progs[c] = p;
  uCores[c] = glGetUniformLocation(p, "uCor");

  static const GLfloat quad[] = { 0, 0, 1, 0, 0, 1, 1, 1 };
  glGenBuffers(1, &vbos[c]);
  glBindBuffer(GL_ARRAY_BUFFER, vbos[c]);
  glBufferData(GL_ARRAY_BUFFER, sizeof quad, quad, GL_STATIC_DRAW);
  return 1;
}

// c: context (0/1). w,h: viewport. t: seconds, animates the color. Returns
// the frame's glGetError(), or -1 if the shader didn't link.
int nv_draw(int c, int w, int h, float t) {
  if (c < 0 || c >= NV_CTX) return -2;
  if (progs[c] == 0 && !nv_draw_init(c)) return -1;

  glViewport(0, 0, w, h);
  // triangle wave instead of sin(): sin would pull in libm (without -lm the .so
  // doesn't even load) and one more symbol version to match against the TV.
  float f = t * 0.5f;
  f -= (float)(int)f;
  float r = f < 0.5f ? 2.0f * f : 2.0f - 2.0f * f;
  glClearColor(r, 0.2f, 0.6f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);

  glUseProgram(progs[c]);
  glBindBuffer(GL_ARRAY_BUFFER, vbos[c]);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, (const void *)0);
  glUniform4f(uCores[c], 1.0f, 1.0f, 1.0f, 1.0f);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
  glDisableVertexAttribArray(0);
  quadros[c]++;
  return (int)glGetError();
}

int nv_quadros(int c) { return (c >= 0 && c < NV_CTX) ? quadros[c] : -1; }
