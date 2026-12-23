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
#define FADE_S     0.12f   // the sound's fade when a key is pressed
// The clock starts once the TV is drawing smoothly and the audio device
// answered, or after this long whatever happens.
#define WAIT_MS    900u
#define STUCK_MS   3000u   // no sound asked for in this long: the device is given up
// Holds the app's version while the audio device is being opened. If it is still
// there at the next start, that call took the app down: this version stays silent.
#define OP_MARK "abertura-som.txt"

enum { P_SPRITE, P_EYE, P_DISC, P_HALO, P_N };
enum { S_OFF, S_WAIT, S_RUN, S_SKIP };
static struct { GLuint id; GLint rect, uv, color, hole, a, b, c; } prog[P_N];
static GLuint letters, eyes;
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
  if (dev) {
    unsigned pos = atomic_load(&playPos), rate = (unsigned)wavSpec.freq * wavSpec.channels * 2u;
    SDL_CloseAudioDevice(dev); dev = 0;
    printf("[opening] sound %s, %.2f of %.2f s\n", pos >= wavLen ? "played to its end" :
           atomic_load(&fading) ? "stopped by a key" : "cut off", (double)pos / rate, (double)wavLen / rate);
    fflush(stdout);
  }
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
  "varying vec2 vP;varying vec2 vUv;uniform vec4 uCor;uniform vec3 uHole;uniform vec4 uA;uniform vec4 uB;uniform vec4 uC;uniform sampler2D uTex;\n" \
  "float edge(float d){return clamp(0.5-d,0.0,1.0);}\n" \
  "float hole(){return uHole.z<=0.0?1.0:1.0-edge(length(vP-uHole.xy)-uHole.z);}\n" \
  "float noise(){return fract(52.9829189*fract(dot(gl_FragCoord.xy,vec2(0.06711056,0.00583715))))-0.5;}\n"   /* hides the steps of dark gradients on the OLED */ \
  "vec4 pic(vec2 uv){vec4 t=texture2D(uTex,uv);return vec4(t.rgb/max(t.a,0.004),t.a);}\n"   /* uploaded premultiplied */
static const char *FS[P_N] = {
  FS_TOP "void main(){vec4 t=pic(vUv);gl_FragColor=vec4(t.rgb*uCor.rgb,t.a*uCor.a*hole());}\n",
  // uA = centre, radius, how open (1 = round). uB = pupil's centre, its radius,
  // strength of the little play sign in it. uC = iris radius, the sign's scale,
  // which cell of eyes.png the ball is in. Pixels.
  FS_TOP
  "float tri(vec2 p,float r){vec2 q=vec2(p.x,abs(p.y));\n"      // play triangle, round corners
  "return max(-q.x,q.x*0.5+q.y*0.8660254)-r*0.38-r*0.21;}\n"
  "void main(){vec2 p=vP-uA.xy;float o=max(uA.w,0.02),r=uA.z;\n"
  "p.x/=1.0+(1.0-min(o,1.0))*0.12;p.y/=o;float k=min(o,1.0);\n"
  "float a=edge((length(p)-r)*k);\n"
  "vec2 c=p-uB.xy;float s=uC.y;vec2 q=clamp(p/r,-1.0,1.0);\n"
  "vec3 col=pic(vec2((uC.z*512.0+256.0+q.x*254.0)/1024.0,(256.0+q.y*254.0)/784.0)).rgb;\n"
  "if(uC.x>0.0){q=clamp(c/uC.x,-1.0,1.0);\n"
  "col=mix(col,pic(vec2((768.0+q.x*254.0)/1024.0,(256.0+q.y*254.0)/784.0)).rgb,edge((length(c)-uC.x)*k));}\n"
  "if(uB.z>0.0)col=mix(col," OP_PUPIL_GL ",edge((length(c)-uB.z)*k));\n"
  "col=mix(col," OP_SIGN_GL ",edge(tri(c-vec2(s*0.3,-s*0.34),s*0.27)*k)*uB.w);\n"
  "gl_FragColor=vec4(col,a*uCor.a*hole());}\n",
  // uA = centre, radius, 1 = painted with the ground's picture (dithered: it is a
  // slow, dark gradient) instead of the flat color.
  FS_TOP
  "void main(){vec3 col=uCor.rgb;\n"
  "if(uA.w>0.0)col=pic(vec2(vP.x/1920.0*478.0+1.0,vP.y/1080.0*268.0+515.0)/vec2(1024.0,784.0)).rgb\n"
  "+noise()/255.0;\n"
  "gl_FragColor=vec4(col,uCor.a*edge(length(vP-uA.xy)-uA.z)*hole());}\n",
  // uA = like the eye's. Added to what is there, not laid over it.
  FS_TOP
  "void main(){vec2 p=vP-uA.xy;p.x/=1.0+(1.0-min(uA.w,1.0))*0.12;p.y/=max(uA.w,0.02);\n"
  "float k=clamp((length(p)/uA.z-0.9)/0.85,0.0,1.0);vec4 h=" OP_HALO_GL ";\n"
  "gl_FragColor=vec4(h.rgb,(h.a>0.0?max(h.a+noise()/200.0,0.0):0.0)*uCor.a*hole());}\n",
};

static GLuint shader(GLenum kind, const char *src) {
  GLuint s = glCreateShader(kind); GLint ok = 0; char log[400];
  glShaderSource(s, 1, &src, NULL); glCompileShader(s);
  glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if (!ok) { glGetShaderInfoLog(s, sizeof log, NULL, log); printf("[opening] shader: %s\n", log); glDeleteShader(s); return 0; }
  return s;
}
static GLuint picture(const char *dirArt, const char *file) {
  char path[600]; SDL_Surface *img, *rgba; GLuint id = 0; int x, y;
  snprintf(path, sizeof path, "%s/opening/%s", dirArt, file);
  img = IMG_Load(path);
  if (!img) { printf("[opening] %s: %s\n", path, IMG_GetError()); return 0; }
  rgba = SDL_ConvertSurfaceFormat(img, SDL_PIXELFORMAT_ABGR8888, 0); SDL_FreeSurface(img);
  if (!rgba) return 0;
  for (y = 0; y < rgba->h; y++) {               // premultiplied, so edges scale without a dark line
    Uint8 *p = (Uint8 *)rgba->pixels + y * rgba->pitch;
    for (x = 0; x < rgba->w; x++, p += 4)
      if (p[3] < 255) { p[0] = p[0] * p[3] / 255; p[1] = p[1] * p[3] / 255; p[2] = p[2] * p[3] / 255; }
  }
  glGenTextures(1, &id); glBindTexture(GL_TEXTURE_2D, id);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, rgba->w, rgba->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba->pixels);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  SDL_FreeSurface(rgba);
  return id;
}
static int startGl(const char *dirArt) {
  GLuint vs = shader(GL_VERTEX_SHADER, VS); int i;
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
    prog[i].c = glGetUniformLocation(p, "uC");
  }
  glDeleteShader(vs);
  letters = picture(dirArt, "letters.png"); eyes = picture(dirArt, "eyes.png");
  return letters && eyes;
}
static void endGl(void) {
  int i;
  for (i = 0; i < P_N; i++) if (prog[i].id) { glDeleteProgram(prog[i].id); prog[i].id = 0; }
  if (letters) { glDeleteTextures(1, &letters); letters = 0; }
  if (eyes) { glDeleteTextures(1, &eyes); eyes = 0; }
}

static float hole[3], fade;        // the pupil, and 1 - the skip's fade
static void quad(int p, float x, float y, float w, float h, float r, float g, float b, float a) {
  glUseProgram(prog[p].id);
  glUniform4f(prog[p].rect, x, y, w, h);
  glUniform4f(prog[p].color, r, g, b, a * fade);
  glUniform3f(prog[p].hole, hole[0], hole[1], hole[2]);
}
static const float GROUND[3] = OP_GROUND, PUPIL[3] = OP_PUPIL, LIDS[2][3] = OP_LIDS, WHITE[3] = { 1, 1, 1 }, BLACK[3];
static void discAt(float x, float y, float rad, const float *c, float a, int back) {
  if (rad <= 0.0f || a <= 0.0f) return;
  quad(P_DISC, 0, 0, NV_SCREEN_W, NV_SCREEN_H, c[0], c[1], c[2], a);
  glUniform4f(prog[P_DISC].a, x, y, rad, (float)back);
  glBindTexture(GL_TEXTURE_2D, eyes);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}
static void sprite(float x, float y, float w, float h, float u, float uw, const float *c, float a) {
  quad(P_SPRITE, x, y, w, h, c[0], c[1], c[2], a);
  glUniform4f(prog[P_SPRITE].uv, u, 0, uw, 1);
  glBindTexture(GL_TEXTURE_2D, letters);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}
// lx, ly: where it looks, -1..1. pupil: fraction of the radius.
static void eye(int which, float x, float y, float r, float open, float lx, float ly, float pupil, float sign) {
  float m = r * 1.35f + 3.0f, reach = r * (1 - (pupil > OP_IRIS_R ? pupil : OP_IRIS_R)) * OP_REACH;
  if (open <= 0.02f) return;
#if OP_HALO
  { float h = r * 1.75f * (open > 1 ? open : 1) + 2;
    quad(P_HALO, x - h, y - h, 2 * h, 2 * h, 1, 1, 1, 1);
    glUniform4f(prog[P_HALO].a, x, y, r, open);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); }
#endif
  quad(P_EYE, x - m, y - m, 2 * m, 2 * m, 1, 1, 1, 1);
  glBindTexture(GL_TEXTURE_2D, eyes);
  glUniform4f(prog[P_EYE].a, x, y, r, open);
  glUniform4f(prog[P_EYE].b, lx * reach, ly * reach, pupil * r, sign);
  glUniform4f(prog[P_EYE].c, OP_IRIS_R * r, OP_SIGN_U * r, OP_IRIS_R > 0 ? 0 : (float)which, 0);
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
  float wide = mix(OP_PUPIL_R, .985f, ease(seg(dive, 0, .62f)));
  float k = ease(seg(t, 1.3f, 1.62f)), hop = sinf(k * (float)M_PI) * -46.0f;
  float wipe = soft(seg(t, 1.36f, 1.85f));
  float cross = t > .95f && t < 1.3f ? ease(seg(t, .97f, 1.06f)) * (1 - ease(seg(t, 1.16f, 1.28f))) : 0;
  float wink = t > 2.18f && t < 2.46f ? 1 - sinf(seg(t, 2.18f, 2.46f) * (float)M_PI) * .93f : 1;
  float q, lx, ly; int n = 0, i;
  while (LOOK[n + 1][0] < t) n++;
  q = ease(seg(t, LOOK[n][0], LOOK[n + 1][0]));
  lx = mix(LOOK[n][1], LOOK[n + 1][1], q); ly = mix(LOOK[n][2], LOOK[n + 1][2], q);

  glActiveTexture(GL_TEXTURE0);
  // Inside the pupil the app shows through, coming out of the pupil's black.
  hole[2] = 0;
  if (dive > 0) {
    float in = 1 - ease(seg(dive, .12f, .6f)), r = OP_EYE_R * wide * z;
    discAt(px, py, r + 1, PUPIL, in, 0);
    hole[0] = px; hole[1] = py; hole[2] = r;
  }
#define X(v) (px + ((v) - px) * z)
#define Y(v) (py + ((v) - py) * z)
  discAt(960, 540, 4000, BLACK, 1, 0);
  discAt(960, 540, wipe * 1120, GROUND, 1, OP_BACK);
    for (i = 0; i < OP_LETTERS_N && z < 24; i++) {
    float s = pop(seg(t, 1.45f + OP_LETTERS[i].order * .028f, 1.76f + OP_LETTERS[i].order * .028f)) * z;
    if (s <= 0) continue;
    sprite(X(OP_LETTERS[i].x) + OP_LETTERS[i].left * s, Y(OP_BASE_Y) + OP_CELL_UP * s,
           OP_LETTERS[i].w * s, OP_CELL_H * s, OP_LETTERS[i].u, OP_LETTERS[i].uw, WHITE, 1);
  }
  for (i = 0; i < 2; i++) {
    float open = pop(seg(t, (i ? B2 : B1) - .04f, (i ? B2 : B1) + .24f));
    float x = mix(i ? 1172.0f : 748.0f, i ? OP_EYE_X1 : OP_EYE_X0, k), y = mix(540, OP_EYE_Y, k) + hop;
    float asleep = .6f * (1 - seg(open, .05f, .35f));
    if (asleep > 0) sprite((i ? 1172.0f : 748.0f) - OP_LID_W / 2, 540 - OP_CELL_H / 2, OP_LID_W, OP_CELL_H, OP_LID_U, OP_LID_UW, LIDS[i], asleep);
    eye(i, X(x), Y(y), mix(big, OP_EYE_R, k) * z, open * (i ? 1 : wink),
        mix(lx, i ? -.8f : .8f, cross), ly, i ? wide : OP_PUPIL_R, i ? 1 - seg(dive, .05f, .3f) : 1);
  }
#undef X
#undef Y
}

/* ---------- the module ---------- */
int opening_active(void) { return state != S_OFF; }
int opening_busy(void) { return state != S_OFF || (atomic_load(&audio) == A_READY && !atomic_load(&fading)); }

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
    static Uint32 fadeSince, movedAt;
    static unsigned lastPos;
    unsigned pos;
    if (atomic_load(&audio) == A_NONE || atomic_load(&audio) == A_OPENING) return;
    pos = atomic_load(&playPos);
    if (pos != lastPos || !movedAt) { lastPos = pos; movedAt = now; }
    if (atomic_load(&fading) && !fadeSince) fadeSince = now;
    // A device that stopped asking for sound must not hold the trailers back for good.
    if (!dev || pos >= wavLen || now - movedAt > STUCK_MS ||
        (fadeSince && now - fadeSince > (Uint32)(FADE_S * 1000) + 60u)) closeAudio();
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
