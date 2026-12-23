#include "scene_shot.h"
#include "data.h"
#include "film_light.h"
#include "gfx.h"
#include "js.h"
#include "jsw.h"
#include "lang.h"
#include "layout.h"
#include "net.h"
#include "subtitle_engine.h"
#include "text.h"
#include "video.h"
#include <SDL2/SDL_image.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SCENE_WAIT_MS   1000u    // paused this long: not just a slip of the thumb
#define SCENE_SHOWS_MS 25000u    // how long the answer stays
#define SCENE_CARDS        8     // answers shown on this TV before the test goes quiet
#define SCENE_FADE_MS   240.0f
#define KEY_FILE   "tv-remote-key.txt"
#define COUNT_FILE "scene-test.txt"

enum { NOT_ASKED, ASKING, ANSWERED };
enum { NO_PICTURE, BLACK, FILM };
typedef struct { unsigned gen; int kind, w, h, refused; char how[120], why[160]; SDL_Surface *pic; } Answer;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static Answer *arrived;                      // from the worker, taken by the draw thread
static unsigned gen;
static int phase, done, refusedOnce, firstTime, cardsShown = -1;
static Uint32 stillSince, shownSince, leftSince;
static Answer card;                          // what is on screen; its picture is in `tex`
static GLuint tex;

int scene_shot_has_film(const unsigned char *px, int w, int h, int pitch) {
  // Above the controls and between the page's margins. A dark scene still has light
  // somewhere; a hole in the screenshot is 0,0,0 from edge to edge.
  int x0 = w / 10, x1 = w - w / 10, y0 = h * 16 / 100, y1 = h * 45 / 100, lit = 0, n = 0;
  double sum = 0, sq = 0;
  for (int y = y0; y < y1; y += 2) for (int x = x0; x < x1; x += 2) {
    const unsigned char *p = px + y * pitch + x * 4;
    int most = p[0] > p[1] ? p[0] : p[1];
    if (p[2] > most) most = p[2];
    lit += most > 20; n++; sum += most; sq += (double)most * most;
  }
  if (!n) return 0;
  sum /= n;
  return lit * 10 > n && sq / n - sum * sum > 9.0;
}

static const char *address(void) {
#ifdef __arm__
  return "http://127.0.0.1:2742/scene-shot";
#else
  return getenv("NUVIO_SCENE_SHOT_URL");     // the PC build has no TV to ask
#endif
}

static SDL_Surface *decode(const unsigned char *jpg, size_t n) {
  SDL_RWops *rw = n ? SDL_RWFromConstMem(jpg, (int)n) : NULL;
  SDL_Surface *raw = rw ? IMG_Load_RW(rw, 1) : NULL, *s = NULL;
  if (raw) { s = SDL_ConvertSurfaceFormat(raw, SDL_PIXELFORMAT_ABGR8888, 0); SDL_FreeSurface(raw); }
  return s;
}

// Every try is in the log; the best one is the answer: the film, else a black picture,
// else the last reason there was none.
static void readAnswer(const char *json, Answer *out) {
  for (const char *p = js_array(json, NULL, "attempts"), *e; p; p = js_next(e)) {
    char route[24] = "", method[40] = "", why[160] = "";
    size_t n = 0;
    e = js_end(p);
    js_text(p, e, "route", route, sizeof route);
    js_text(p, e, "method", method, sizeof method);
    js_text(p, e, "error", why, sizeof why);
    int ms = (int)js_num(p, e, "ms", 0), kind = NO_PICTURE;
    unsigned char *jpg = js_bytes(p, e, "jpg", &n);
    SDL_Surface *s = jpg ? decode(jpg, n) : NULL;
    free(jpg);
    if (s) kind = scene_shot_has_film(s->pixels, s->w, s->h, s->pitch) ? FILM : BLACK;
    printf("[scene] %s %s: %s, %d ms%s%s\n", route, method,
           kind == FILM ? "film" : kind == BLACK ? "black" : "no picture", ms, why[0] ? ", " : "", why);
    if (s && kind > out->kind) {
      if (out->pic) SDL_FreeSurface(out->pic);
      out->pic = s; s = NULL; out->kind = kind; out->w = out->pic->w; out->h = out->pic->h;
      snprintf(out->how, sizeof out->how, "%s, %s, %d x %d, %.1f s", route, method, out->w, out->h, ms / 1000.0);
    }
    if (s) SDL_FreeSurface(s);
    if (why[0]) snprintf(out->why, sizeof out->why, "%s", why);
  }
  if (!out->kind) {
    char why[160] = "";
    if (js_text_root(json, "error", why, sizeof why) && why[0]) snprintf(out->why, sizeof out->why, "%s", why);
    // Somebody said no on the TV: not asked again until the app is opened again.
    out->refused = strstr(why, "reject") != NULL || strstr(why, "403") != NULL;
  }
}

static void *askTv(void *arg) {
  Answer *out = arg;
  char key[140] = "", *kept = data_read(KEY_FILE), *json;
  int status = 0;
  Jsw w;
  if (kept) { snprintf(key, sizeof key, "%s", kept); free(kept); }
  tv_service_wake();
  jsw_start(&w); jsw_obj_ini(&w); jsw_cs(&w, "clientKey", key); jsw_obj_end(&w);
  json = net_post_st(address(), 70, (const char *const[]){ "Content-Type: application/json", NULL },
                     jsw_text_final(&w), &status);
  jsw_free(&w);
  if (json && status == 200) {
    char fresh[140] = "";
    readAnswer(json, out);
    if (js_text_root(json, "clientKey", fresh, sizeof fresh) && fresh[0] && strcmp(fresh, key)) data_write(KEY_FILE, fresh);
  } else snprintf(out->why, sizeof out->why, "local service: %d", status);
  free(json);
  if (out->kind == NO_PICTURE) printf("[scene] no picture: %s\n", out->why);
  fflush(stdout);
  pthread_mutex_lock(&lock);
  if (out->gen == gen) { arrived = out; out = NULL; }
  pthread_mutex_unlock(&lock);
  if (out) { if (out->pic) SDL_FreeSurface(out->pic); free(out); }
  return NULL;
}

static void cardGone(void) {
  if (tex) { gfx_tex_forget(tex); glDeleteTextures(1, &tex); tex = 0; }
  phase = NOT_ASKED; shownSince = leftSince = 0;
}

void scene_shot_reset(void) {
  Answer *late;
  pthread_mutex_lock(&lock);
  gen++; late = arrived; arrived = NULL;
  pthread_mutex_unlock(&lock);
  if (late) { if (late->pic) SDL_FreeSurface(late->pic); free(late); }
  cardGone();
  done = 0; stillSince = 0;
}

static int cards(void) {
  if (cardsShown < 0) { char *v = data_read(COUNT_FILE); cardsShown = v ? atoi(v) : 0; free(v); }
  return cardsShown;
}

static void begin(Uint32 now) {
  pthread_t thread;
  Answer *q = calloc(1, sizeof *q);
  char *key;
  if (!q) return;
  pthread_mutex_lock(&lock); q->gen = gen; pthread_mutex_unlock(&lock);
  key = data_read(KEY_FILE); firstTime = !key || !*key; free(key);
  if (pthread_create(&thread, NULL, askTv, q)) { free(q); return; }
  pthread_detach(thread);
  memset(&card, 0, sizeof card);
  phase = ASKING; done = 1; shownSince = now ? now : 1; leftSince = 0;
}

static void take(Answer *a, Uint32 now) {
  char n[16];
  card = *a; free(a);
  if (card.pic) {
    glGenTextures(1, &tex); glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, card.w, card.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, card.pic->pixels);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gfx_tex_forget(0); SDL_FreeSurface(card.pic); card.pic = NULL;
  }
  if (card.refused) refusedOnce = 1;
  // Anything but the film is worth another try at the next pause.
  if (card.kind != FILM) done = 0;
  phase = ANSWERED; shownSince = now ? now : 1;
  snprintf(n, sizeof n, "%d", cardsShown = cards() + 1);
  data_write(COUNT_FILE, n);
}

int scene_shot_is_open(void) { return phase != NOT_ASKED && !leftSince; }

void scene_shot_step(Uint32 now, int still) {
  static int tried;                          // once per pause
  Answer *a = NULL;
  if (!address() || !*address()) return;
  if (!still) { stillSince = 0; tried = 0; }
  else if (!stillSince) stillSince = now ? now : 1;
  if (phase == ASKING) {
    pthread_mutex_lock(&lock); a = arrived; arrived = NULL; pthread_mutex_unlock(&lock);
    if (a) take(a, now);
  }
  if (phase != NOT_ASKED && !leftSince &&
      ((phase == ANSWERED && now - shownSince > SCENE_SHOWS_MS) || !still)) leftSince = now ? now : 1;
  if (leftSince && now - leftSince > (Uint32)SCENE_FADE_MS) {
    // Resumed while the TV was still being asked: what comes later belongs to no pause.
    if (phase == ASKING) { pthread_mutex_lock(&lock); gen++; pthread_mutex_unlock(&lock); done = 0; }
    cardGone();
  }
  if (phase == NOT_ASKED && still && !tried && !done && !refusedOnce && cards() < SCENE_CARDS &&
      now - stillSince >= SCENE_WAIT_MS) { tried = 1; begin(now); }
}

// The picture on the left, the words beside it. Between the clock and the big minutes
// left, so nothing of the player is covered.
void scene_shot_draw(float screen) {
  static Uint32 from;
  static int wasPhase;
  static float boxW, boxH, oldW, oldH;       // the card grows from its question to its answer
  Uint32 now = SDL_GetTicks();
  const float PAD = 28, PIC = 480, TOP = 130, RIGHT = NV_SCREEN_W - 96;
  float a, in, wide = 0, picH, words = 0, x, y, k;
  const char *say[4] = { NULL, NULL, NULL, NULL };
  TxtLine l[4];
  int n = 0;
  if (phase == NOT_ASKED) { from = 0; wasPhase = NOT_ASKED; boxW = 0; return; }
  if (!from) from = now;
  if (phase != wasPhase) { oldW = boxW; oldH = boxH; wasPhase = phase; }
  a = (float)(now - from) / SCENE_FADE_MS; if (a > 1) a = 1;
  if (leftSince) { float left = 1 - (float)(now - leftSince) / SCENE_FADE_MS; a = left > 0 ? left : 0; }
  a *= screen;
  if (a <= .004f) return;
  in = (float)(now - shownSince) / SCENE_FADE_MS; if (in > 1) in = 1;
  if (phase == ASKING) {
    say[n++] = i18n("Taking a picture of the scene");
    if (firstTime) say[n++] = i18n("If the TV asks to allow a connection, choose Yes.");
  } else if (card.kind == NO_PICTURE) {
    say[n++] = i18n("Your TV did not share a picture");
    if (card.why[0]) say[n++] = card.why;
  } else {
    say[n++] = card.kind == FILM ? i18n("Your TV shared this picture") : i18n("The film is black in this picture");
    say[n++] = card.kind == FILM ? i18n("If this is the paused scene, the test worked.") : i18n("Pause once more in a bright scene.");
    say[n++] = card.how;
    if (video_hdr() && *video_hdr()) say[n++] = strcmp(video_hdr(), "none") ? video_hdr() : "SDR";
  }
  picH = tex && card.w > 0 ? PIC * card.h / card.w : 0;
  if (picH > 300) picH = 300;
  for (int i = 0; i < n; i++) {
    l[i] = film_line(i ? TXT_DK_SUB : TXT_DK_TEXT, say[i], picH > 0 ? 660 : 1100);
    if (l[i].w > wide) wide = (float)l[i].w;
    words += i ? 42 : 52;
  }
  boxW = PAD * 2 + wide + (picH > 0 ? PIC + 32 : 0);
  boxH = PAD * 2 + (picH > words ? picH : words);
  k = oldW > 0 ? in * in * (3 - 2 * in) : 1;
  { float w = oldW + (boxW - oldW) * k, h = oldH + (boxH - oldH) * k, r = PAD / (h < w ? h : w);
    const float *lit = film_light(FILM_LIT);
    GfxRect box = { RIGHT + PAD - w, TOP, w, h };
    gfx_color(box, r, .03f, .03f, .04f, .92f * a);
    gfx_ring(box, r, 2, lit[0], lit[1], lit[2], .35f * a); }
  x = RIGHT + PAD * 2 - boxW; y = TOP + PAD;
  in *= a;
  if (picH > 0) {
    gfx_rect((GfxRect){ x, y, PIC, picH }, tex, GFX_ART, 0, 0, 0, 12 / picH, 0, 0, 0, in);
    x += PIC + 32;
  }
  y = TOP + (boxH - words) * .5f;
  for (int i = 0; i < n; i++) { film_ink(l[i], x, y, i ? FILM_SOFT : FILM_WHITE, in); y += i ? 42 : 52; }
}
