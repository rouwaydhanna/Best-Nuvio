#include "opening.h"
#include "opening_art.h"
#include "data.h"
#include "gfx.h"
#include "layout.h"
#include "milestone.h"
#include "settings.h"
#include "video.h"
#include <SDL_image.h>
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef NV_VERSION
#define NV_VERSION "dev"
#endif

// Seconds, the same as BEAT, OUT and END in looks.js.
#define B1 0.50f
#define B2 0.95f
#define OUT 2.45f
#define END 3.10f
#define SKIP_S     0.18f   // fade when a key skips it
#define SOUND_S    4.30f   // length of sound.wav
#define FADE_S     0.12f   // the sound's fade when a key is pressed
// The clock starts once the TV is drawing smoothly and the audio device
// answered, or after this long whatever happens.
#define WAIT_MS    900u
// Holds the app's version while the audio device is being opened. If it is still
// there at the next start, that call took the app down: this version stays silent.
#define OP_MARK "abertura-som.txt"

enum { P_SPRITE, P_EYE, P_DISC, P_N };
enum { S_OFF, S_WAIT, S_RUN, S_SKIP };
static struct { GLuint id; GLint rect, uv, color, hole, a, b; } prog[P_N];
static GLuint letters;
static int state = S_OFF, frames;
static Uint32 waitSince, lastFrame;
static Uint64 clock0;
static float skipAt, skipT;
static float worstMs;

/* ---------- sound ---------- */
enum { A_NONE, A_OPENING, A_READY, A_FAILED };
static atomic_int audio;           // A_*
static SDL_AudioDeviceID dev;
static Uint8 *wav;
static Uint32 wavLen;
static SDL_AudioSpec wavSpec;
static atomic_uint playPos;        // bytes played
static atomic_int fading;          // 1 = a key was pressed: fade out
static float fadeGain = 1.0f;      // audio thread only

// Runs on SDL's audio thread. The end of the file and the end of the fade both
// become silence; opening_draw closes the device.
static void feed(void *u, Uint8 *out, int len) {
  unsigned pos = atomic_load(&playPos), n = pos < wavLen ? wavLen - pos : 0;
  (void)u;
  if (n > (unsigned)len) n = (unsigned)len;
  memcpy(out, wav + pos, n);
  memset(out + n, 0, (size_t)len - n);
  if (atomic_load(&fading)) {
    Sint16 *s = (Sint16 *)(void *)out;
    int i, k = len / 2, ch = wavSpec.channels ? wavSpec.channels : 2;
    float step = 1.0f / (FADE_S * (float)wavSpec.freq);
    for (i = 0; i < k; i++) {
      s[i] = (Sint16)((float)s[i] * fadeGain);
      if (i % ch == ch - 1) { fadeGain -= step; if (fadeGain < 0.0f) fadeGain = 0.0f; }
    }
  }
  atomic_store(&playPos, pos + n);
}

static void markPath(char *dst, size_t n) { snprintf(dst, n, "%s/" OP_MARK, data_dir()); }

static int SDLCALL openAudio(void *path_str) {
  char mark[600]; FILE *f; SDL_AudioSpec want;
  static char path[600];
  snprintf(path, sizeof path, "%s", (const char *)path_str);
  SDL_free(path_str);
  markPath(mark, sizeof mark);
  if (!data_dir()[0]) { atomic_store(&audio, A_FAILED); return 0; }
  if ((f = fopen(mark, "r"))) {
    char ver[32] = ""; int same = fgets(ver, sizeof ver, f) && !strcmp(ver, NV_VERSION);
    fclose(f);
    if (same) {
      printf("[opening] silent: this version died while opening the audio device\n"); fflush(stdout);
      atomic_store(&audio, A_FAILED); return 0;
    }
  }
  if (!SDL_LoadWAV(path, &wavSpec, &wav, &wavLen) || wavSpec.format != AUDIO_S16LSB) {
    printf("[opening] sound not loaded: %s\n", SDL_GetError()); fflush(stdout);
    atomic_store(&audio, A_FAILED); return 0;
  }
  if ((f = fopen(mark, "w"))) { fputs(NV_VERSION, f); fclose(f); }
  want = wavSpec; want.samples = 1024; want.callback = feed; want.userdata = NULL;
  if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0 ||
      !(dev = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0))) {
    printf("[opening] no audio device: %s\n", SDL_GetError());
    atomic_store(&audio, A_FAILED);
  } else {
    printf("[opening] audio device open, driver %s\n",
           SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "?");
    atomic_store(&audio, A_READY);
  }
  fflush(stdout);
  remove(mark);
  return 0;
}

// The device must be gone before a film or a trailer asks for the TV's media.
static void closeAudio(void) {
  int st = atomic_load(&audio);
  if (st == A_NONE || st == A_OPENING) return;   // the thread still owns it
  if (dev) { SDL_CloseAudioDevice(dev); dev = 0; printf("[opening] audio device closed\n"); fflush(stdout); }
  if (SDL_WasInit(SDL_INIT_AUDIO)) SDL_QuitSubSystem(SDL_INIT_AUDIO);
  if (wav) { SDL_FreeWAV(wav); wav = NULL; }
  atomic_store(&audio, A_NONE);
}

/* ---------- drawing ---------- */
static const char *VS =
  "#ifdef GL_ES\nprecision highp float;\n#endif\n"
  "attribute vec2 aPos;uniform vec4 uRect;uniform vec4 uUv;varying vec2 vP;varying vec2 vUv;\n"
  "void main(){vP=uRect.xy+aPos*uRect.zw;vUv=uUv.xy+aPos*uUv.zw;\n"
  "gl_Position=vec4(vP.x/960.0-1.0,1.0-vP.y/540.0,0.0,1.0);}\n";
// Everything is cut by uHole (x, y, radius): the pupil the camera dives through.
#define FS_TOP \
  "#ifdef GL_ES\n#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n#endif\n" \
  "varying vec2 vP;varying vec2 vUv;uniform vec4 uCor;uniform vec3 uHole;uniform vec4 uA;uniform vec4 uB;uniform sampler2D uTex;\n" \
  "float edge(float d){return clamp(0.5-d,0.0,1.0);}\n" \
  "float hole(){return uHole.z<=0.0?1.0:1.0-edge(length(vP-uHole.xy)-uHole.z);}\n"
static const char *FS[P_N] = {
  FS_TOP "void main(){gl_FragColor=vec4(uCor.rgb,uCor.a*texture2D(uTex,vUv).a*hole());}\n",
  // uA = centre, radius, how open (1 = round). uB = look x, look y, pupil
  // (fraction of the radius), strength of the little play sign in the pupil.
  FS_TOP
  "float tri(vec2 p,float r){vec2 q=vec2(p.x,abs(p.y));\n"      // play triangle, round corners
  "return max(-q.x,q.x*0.5+q.y*0.8660254)-r*0.38-r*0.21;}\n"
  "void main(){vec2 p=vP-uA.xy;float o=max(uA.w,0.02),r=uA.z;\n"
  "p.x/=1.0+(1.0-min(o,1.0))*0.12;p.y/=o;float k=min(o,1.0);\n"
  "float a=edge((length(p)-r)*k);\n"
  "vec2 c=uB.xy;float pr=r*uB.z;vec3 col=mix(uCor.rgb," OP_PUPIL_GL ",edge((length(p-c)-pr)*k));\n"
  "col=mix(col," OP_SIGN_GL ",edge(tri(p-c-vec2(pr*0.3,-pr*0.34),pr*0.27)*k)*uB.w);\n"
  "gl_FragColor=vec4(col,a*uCor.a*hole());}\n",
  // uA = centre, radius.
  FS_TOP "void main(){gl_FragColor=vec4(uCor.rgb,uCor.a*edge(length(vP-uA.xy)-uA.z)*hole());}\n",
};

static GLuint shader(GLenum kind, const char *src) {
  GLuint s = glCreateShader(kind); GLint ok = 0; char log[400];
  glShaderSource(s, 1, &src, NULL); glCompileShader(s);
  glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if (!ok) { glGetShaderInfoLog(s, sizeof log, NULL, log); printf("[opening] shader: %s\n", log); glDeleteShader(s); return 0; }
  return s;
}
static int startGl(const char *dirArt) {
  GLuint vs = shader(GL_VERTEX_SHADER, VS); int i; char path[600]; SDL_Surface *img, *rgba;
  if (!vs) return 0;
  for (i = 0; i < P_N; i++) {
    GLuint fs = shader(GL_FRAGMENT_SHADER, FS[i]), p; GLint ok = 0;
    if (!fs) return 0;
    p = glCreateProgram(); glAttachShader(p, vs); glAttachShader(p, fs);
    glBindAttribLocation(p, 0, "aPos"); glLinkProgram(p); glGetProgramiv(p, GL_LINK_STATUS, &ok);
    glDeleteShader(fs);
    if (!ok) { printf("[opening] program %d did not link\n", i); return 0; }
    prog[i].id = p;
    prog[i].rect = glGetUniformLocation(p, "uRect"); prog[i].uv = glGetUniformLocation(p, "uUv");
    prog[i].color = glGetUniformLocation(p, "uCor"); prog[i].hole = glGetUniformLocation(p, "uHole");
    prog[i].a = glGetUniformLocation(p, "uA"); prog[i].b = glGetUniformLocation(p, "uB");
  }
  glDeleteShader(vs);
  snprintf(path, sizeof path, "%s/opening/letters.png", dirArt);
  img = IMG_Load(path);
  if (!img) { printf("[opening] %s: %s\n", path, IMG_GetError()); return 0; }
  rgba = SDL_ConvertSurfaceFormat(img, SDL_PIXELFORMAT_ABGR8888, 0); SDL_FreeSurface(img);
  if (!rgba) return 0;
  glGenTextures(1, &letters); glBindTexture(GL_TEXTURE_2D, letters);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, rgba->w, rgba->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba->pixels);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  SDL_FreeSurface(rgba);
  return 1;
}
static void endGl(void) {
  int i;
  for (i = 0; i < P_N; i++) if (prog[i].id) { glDeleteProgram(prog[i].id); prog[i].id = 0; }
  if (letters) { glDeleteTextures(1, &letters); letters = 0; }
}

static float hole[3], fade;        // the pupil, and 1 - the skip's fade
static void quad(int p, float x, float y, float w, float h, float r, float g, float b, float a) {
  glUseProgram(prog[p].id);
  glUniform4f(prog[p].rect, x, y, w, h);
  glUniform4f(prog[p].color, r, g, b, a * fade);
  glUniform3f(prog[p].hole, hole[0], hole[1], hole[2]);
}
static const float GROUND[3] = OP_GROUND, PUPIL[3] = OP_PUPIL, EYES[2][3] = OP_EYES, BLACK[3];
static void discAt(float x, float y, float rad, const float *c, float a) {
  if (rad <= 0.0f || a <= 0.0f) return;
  quad(P_DISC, 0, 0, NV_SCREEN_W, NV_SCREEN_H, c[0], c[1], c[2], a);
  glUniform4f(prog[P_DISC].a, x, y, rad, 0);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}
static void sprite(float x, float y, float w, float h, float u, float uw, const float *c, float a) {
  quad(P_SPRITE, x, y, w, h, c[0], c[1], c[2], a);
  glUniform4f(prog[P_SPRITE].uv, u, 0, uw, 1);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}
static void eye(const float *c, float x, float y, float r, float open, float lx, float ly, float pupil, float sign) {
  float m = r * 1.35f + 3.0f, reach = (r - r * pupil) * 0.86f;
  if (open <= 0.02f) return;
  quad(P_EYE, x - m, y - m, 2 * m, 2 * m, c[0], c[1], c[2], 1);
  glUniform4f(prog[P_EYE].a, x, y, r, open);
  glUniform4f(prog[P_EYE].b, lx * reach, ly * reach, pupil, sign);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

/* ---------- the timeline: Eyes.frame in looks.js, line by line ---------- */
static float seg(float t, float a, float b) { float k = (t - a) / (b - a); return k < 0 ? 0 : k > 1 ? 1 : k; }
static float mix(float a, float b, float k) { return a + (b - a) * k; }
static float ease(float x) { return x * x * (3 - 2 * x); }
static float soft(float x) { x = 1 - x; return 1 - x * x * x; }
static float pop(float x) { if (x <= 0) return 0; if (x >= 1) return 1; x -= 1; return 1 + 2.9f * x * x * x + 1.9f * x * x; }

static void scene(float t) {
  static const float LOOK[][3] = {   // time, look x, look y
    { 0, 0, 0 }, { .5f, .1f, 0 }, { .62f, .1f, 0 }, { .74f, .75f, 0 }, { .95f, .75f, 0 }, { 1.12f, 0, .05f },
    { 1.36f, 0, -.1f }, { 1.62f, .1f, -.1f }, { 1.74f, .95f, -.3f }, { 2.05f, .95f, -.3f }, { 2.16f, 0, 0 }, { 99, 0, 0 } };
  const float px = OP_EYE_X1, py = OP_EYE_Y, big = 190.0f;
  float dive = seg(t, OUT, END), z = powf(46.0f, powf(dive, 1.7f));
  float wide = mix(.52f, .985f, ease(seg(dive, 0, .62f)));
  float k = ease(seg(t, 1.3f, 1.62f)), hop = sinf(k * (float)M_PI) * -46.0f;
  float wipe = soft(seg(t, 1.36f, 1.85f));
  float cross = t > .95f && t < 1.3f ? ease(seg(t, .97f, 1.06f)) * (1 - ease(seg(t, 1.16f, 1.28f))) : 0;
  float wink = t > 2.18f && t < 2.46f ? 1 - sinf(seg(t, 2.18f, 2.46f) * (float)M_PI) * .93f : 1;
  float q, lx, ly; int n = 0, i;
  while (LOOK[n + 1][0] < t) n++;
  q = ease(seg(t, LOOK[n][0], LOOK[n + 1][0]));
  lx = mix(LOOK[n][1], LOOK[n + 1][1], q); ly = mix(LOOK[n][2], LOOK[n + 1][2], q);

  // Inside the pupil the app shows through, coming out of the pupil's black.
  hole[2] = 0;
  if (dive > 0) {
    float in = 1 - ease(seg(dive, .12f, .6f)), r = OP_EYE_R * wide * z;
    discAt(px, py, r + 1, PUPIL, in);
    hole[0] = px; hole[1] = py; hole[2] = r;
  }
#define X(v) (px + ((v) - px) * z)
#define Y(v) (py + ((v) - py) * z)
  discAt(960, 540, 4000, BLACK, 1);
  discAt(960, 540, wipe * 1120, GROUND, 1);
  glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, letters);
  for (i = 0; i < OP_LETTERS_N && z < 24; i++) {
    float s = pop(seg(t, 1.45f + OP_LETTERS[i].order * .028f, 1.76f + OP_LETTERS[i].order * .028f)) * z;
    if (s <= 0) continue;
    sprite(X(OP_LETTERS[i].x) + OP_LETTERS[i].left * s, Y(OP_BASE_Y) + OP_CELL_UP * s,
           OP_LETTERS[i].w * s, OP_CELL_H * s, OP_LETTERS[i].u, OP_LETTERS[i].uw, OP_LETTERS[i].rgb, 1);
  }
  for (i = 0; i < 2; i++) {
    float open = pop(seg(t, (i ? B2 : B1) - .04f, (i ? B2 : B1) + .24f));
    float x = mix(i ? 1172.0f : 748.0f, i ? OP_EYE_X1 : OP_EYE_X0, k), y = mix(540, OP_EYE_Y, k) + hop;
    float asleep = .6f * (1 - seg(open, .05f, .35f));
    if (asleep > 0) sprite((i ? 1172.0f : 748.0f) - OP_LID_W / 2, 540 - OP_CELL_H / 2, OP_LID_W, OP_CELL_H, OP_LID_U, OP_LID_UW, EYES[i], asleep);
    eye(EYES[i], X(x), Y(y), mix(big, OP_EYE_R, k) * z, open * (i ? 1 : wink),
        mix(lx, i ? -.8f : .8f, cross), ly, i ? wide : .52f, i ? 1 - seg(dive, .05f, .3f) : 1);
  }
#undef X
#undef Y
}

/* ---------- the module ---------- */
int opening_active(void) { return state != S_OFF; }

void opening_start(const char *dirArt) {
  char *path; size_t n;
  SDL_Thread *th;
  if (settings_opening() == OPENING_OFF || settings_animations_reduced()) return;
  if (!startGl(dirArt)) { endGl(); return; }
  state = S_WAIT; frames = 0; waitSince = lastFrame = SDL_GetTicks();
  if (settings_opening() != OPENING_SOUND) return;
  video_before_load = closeAudio;
  n = strlen(dirArt) + 32; path = SDL_malloc(n);
  if (!path) return;
  snprintf(path, n, "%s/opening/sound.wav", dirArt);
  atomic_store(&audio, A_OPENING);
  th = SDL_CreateThread(openAudio, "opening-sound", path);
  if (th) SDL_DetachThread(th);
  else { SDL_free(path); atomic_store(&audio, A_NONE); }
}

int opening_event(const SDL_Event *e) {
  int press = e->type == SDL_KEYDOWN || e->type == SDL_MOUSEBUTTONDOWN;
  if (press) atomic_store(&fading, 1);          // also cuts the tail over Home
  if (state == S_OFF) return 0;
  if (press && state != S_SKIP) {
    skipT = state == S_RUN ? (float)((double)(SDL_GetPerformanceCounter() - clock0) / (double)SDL_GetPerformanceFrequency()) : 0;
    skipAt = (float)SDL_GetTicks() / 1000.0f; state = S_SKIP;
  }
  return press || e->type == SDL_KEYUP || e->type == SDL_MOUSEBUTTONUP;
}

void opening_draw(void) {
  Uint32 now = SDL_GetTicks();
  float t = 0;
  if (state == S_OFF) {                         // only the end of the sound is left
    static Uint32 fadeSince;
    unsigned pos;
    if (atomic_load(&audio) == A_NONE || atomic_load(&audio) == A_OPENING) return;
    pos = atomic_load(&playPos);
    if (atomic_load(&fading) && !fadeSince) fadeSince = now;
    if (!dev || pos >= wavLen || (fadeSince && now - fadeSince > (Uint32)(FADE_S * 1000) + 60u)) closeAudio();
    return;
  }
  frames++;
  if (state == S_WAIT) {
    int a = atomic_load(&audio), smooth = frames > 3 && now - lastFrame < 40u;
    if ((smooth && a != A_OPENING) || now - waitSince > WAIT_MS) {
      state = S_RUN; clock0 = SDL_GetPerformanceCounter(); worstMs = 0; frames = 0;
      if (a == A_READY) SDL_PauseAudioDevice(dev, 0);
      else atomic_store(&fading, 1);            // came too late: never unpaused, just closed
      milestone("opening: start");
    }
  } else if (now - lastFrame > worstMs) worstMs = (float)(now - lastFrame);
  lastFrame = now;
  fade = 1;
  if (state == S_RUN) t = (float)((double)(SDL_GetPerformanceCounter() - clock0) / (double)SDL_GetPerformanceFrequency());
  { const char *at = getenv("NV_OPENING_AT");  // preview: hold one moment, in seconds
    if (at && state == S_RUN) t = (float)atof(at); }
  if (state == S_SKIP) { t = skipT; fade = 1 - seg((float)now / 1000.0f - skipAt, 0, SKIP_S); }
  if (t >= END || fade <= 0) {
    printf("[opening] %s, %d frames, worst %.0f ms\n", state == S_SKIP ? "skipped" : "done", frames, worstMs); fflush(stdout);
    state = S_OFF; endGl(); gfx_program_lost();
    milestone("opening: end");
    return;
  }
  gfx_no_crop();
  scene(t);
  gfx_program_lost();                           // gfx.c caches which program is current
}
