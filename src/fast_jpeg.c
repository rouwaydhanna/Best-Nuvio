#include "fast_jpeg.h"
#include "sdlcompat.h"
#include <stdio.h>
#include <string.h>

#ifdef __EMSCRIPTEN__
// ---------------------------------------------------------------- Tizen ----
//
// SOFTWARE AGAIN, ON PURPOSE (20/09/2026, #72, AU7000 log 10).
//
// 1.3.2 sent the decode to the browser (createImageBitmap + canvas) and 1.3.3
// moved that to a Worker. Both choke the screen the same way: the log shows
// `swap=3279 ms` with FIVE live threads and ZERO files — the main thread stuck
// in WebGL's SwapWindow while art decodes. The reading that fits everything:
// canvas and getImageData on this TV go through the GPU process, the SAME one
// our WebGL waits on; every art readback serializes with the frame. 1.0.26,
// which the person remembers as "fast", decoded in software (IMG_Load) — slow
// art, fluid screen.
//
// So JPEG goes back to software, but not to full-size IMG_Load (13 s on a 4K,
// #69): the Emscripten port's libjpeg with scale_denom, the same trick as the
// native branch below. PNG and WebP go to the browser (webp.c):
// createImageBitmap + canvas returns the pixels ALREADY at the requested size,
// and the full bitmap stays outside the WASM heap. There is no libpng or libwebp
// port in Emscripten here.
//
// PNG WENT TO THE BROWSER ON 21/09/2026 (log 1106, D1): a 3840x2160 PNG from the
// collections CDN (cdn.jsdelivr.net/gh/luckynumb3rs/...) went through the
// full-size IMG_Load — 33 MB in the fixed 256 MiB heap, a 1.5 to 3.5 s decode
// repeated 81 times in the same session, screen frozen meanwhile. The browser
// was already shrinking WebP that way; only PNG was missing from the same
// bridge (browser_decode, generic mime — the Worker only passes it on to
// the Blob). If the Worker doesn't come up, it falls back to the usual IMG_Load_RW.
#include "webp.h"
#include <stdlib.h>
#include <setjmp.h>
#include <SDL2/SDL_image.h>
#include <jpeglib.h>

typedef struct { struct jpeg_error_mgr pub; jmp_buf jump; } ErrorJump;
static void errorLeaves(j_common_ptr cinfo) {
  ErrorJump *e = (ErrorJump *)cinfo->err;
  { char msg[JMSG_LENGTH_MAX];
    (*cinfo->err->format_message)(cinfo, msg);
    printf("[jpeg] %s\n", msg); fflush(stdout); }
  longjmp(e->jump, 1);
}
static void noOut(j_common_ptr cinfo) { (void)cinfo; }

static SDL_Surface *jpegScaled(const unsigned char *data, size_t n, int largMax,
                                 int *widthOriginal, int *heightOriginal) {
  struct jpeg_decompress_struct cinfo;
  ErrorJump error;
  SDL_Surface * volatile s = NULL;
  unsigned char * volatile line = NULL;
  memset(&cinfo, 0, sizeof cinfo);
  cinfo.err = jpeg_std_error(&error.pub);
  error.pub.error_exit = errorLeaves;
  error.pub.output_message = noOut;
  if (setjmp(error.jump)) {
    jpeg_destroy_decompress(&cinfo);
    free(line);
    if (s) SDL_FreeSurface(s);
    return NULL;
  }
  jpeg_create_decompress(&cinfo);
  jpeg_mem_src(&cinfo, (unsigned char *)data, (unsigned long)n);
  jpeg_read_header(&cinfo, TRUE);
  if (widthOriginal) *widthOriginal = (int)cinfo.image_width;
  if (heightOriginal) *heightOriginal = (int)cinfo.image_height;
  // The largest reduction that still covers the request, same as the native branch.
  cinfo.scale_num = 1; cinfo.scale_denom = 1;
  if (largMax > 0)
    while (cinfo.scale_denom < 8 &&
           (int)((cinfo.image_width + cinfo.scale_denom * 2 - 1) / (cinfo.scale_denom * 2)) >= largMax)
      cinfo.scale_denom *= 2;
  // The port's libjpeg 9 has no JCS_EXT_RGBA (that is a turbo feature): it
  // outputs RGB and the row gets its alpha here.
  cinfo.out_color_space = JCS_RGB;
  if (cinfo.scale_denom > 1) { cinfo.dct_method = JDCT_IFAST; cinfo.do_fancy_upsampling = FALSE; }
  jpeg_calc_output_dimensions(&cinfo);
  s = nv_surface(0, (int)cinfo.output_width, (int)cinfo.output_height, 32, SDL_PIXELFORMAT_ABGR8888);
  line = malloc((size_t)cinfo.output_width * 3);
  if (!s || !line) { jpeg_destroy_decompress(&cinfo); free(line); if (s) SDL_FreeSurface(s); return NULL; }
  jpeg_start_decompress(&cinfo);
  if (cinfo.output_components != 3) { jpeg_destroy_decompress(&cinfo); free(line); SDL_FreeSurface(s); return NULL; }
  while (cinfo.output_scanline < cinfo.output_height) {
    unsigned char *dst = (unsigned char *)s->pixels + (size_t)cinfo.output_scanline * (size_t)s->pitch;
    JSAMPROW l = (JSAMPROW)line;
    unsigned x;
    jpeg_read_scanlines(&cinfo, &l, 1);
    for (x = 0; x < cinfo.output_width; x++) {
      dst[x * 4] = line[x * 3]; dst[x * 4 + 1] = line[x * 3 + 1];
      dst[x * 4 + 2] = line[x * 3 + 2]; dst[x * 4 + 3] = 255;
    }
  }
  jpeg_finish_decompress(&cinfo);
  jpeg_destroy_decompress(&cinfo);
  free(line);
  return s;
}

// COMMON PNG/WEBP BRIDGE: sends the data to the browser (browser_decode,
// in webp.c) and builds the SDL_Surface the way both formats need it — same
// construction, only the mime changes. NULL when the Worker did not answer (it
// did not start, or the 8 s futex timeout expired): the caller falls back to
// the local decoder.
static SDL_Surface *viaBrowser(const unsigned char *data, size_t n, const char *mime, int largMax,
                                 int *widthOriginal, int *heightOriginal) {
  int w = 0, h = 0, ow = 0, oh = 0; uint8_t *px; SDL_Surface *s;
  px = browser_decode(data, n, mime, largMax > 0 ? largMax : 0, &w, &h, &ow, &oh);
  if (!px) return NULL;
  s = nv_surface(0, w, h, 32, SDL_PIXELFORMAT_ABGR8888);
  if (s) { int y; for (y = 0; y < h; y++) memcpy((char *)s->pixels + y * s->pitch, px + (size_t)y * w * 4, (size_t)w * 4); }
  free(px);
  if (widthOriginal) *widthOriginal = ow > 0 ? ow : w;
  if (heightOriginal) *heightOriginal = oh > 0 ? oh : h;
  return s;
}

SDL_Surface *jpeg_fast_load_mem(const unsigned char *data, size_t n, int largMax,
                                      int *widthOriginal, int *heightOriginal) {
  if (widthOriginal) *widthOriginal = 0;
  if (heightOriginal) *heightOriginal = 0;
  if (!data || n < 16 || n > 32L * 1024 * 1024) return NULL;
  if (data[0] == 0xFF && data[1] == 0xD8)
    return jpegScaled(data, n, largMax, widthOriginal, heightOriginal);
  if (data[0] == 0x89 && data[1] == 'P' && data[2] == 'N' && data[3] == 'G') {
    // A SMALL PNG DOES NOT GO TO THE BROWSER (22/09/2026). The bridge exists for
    // the 3840x2160 PNG (33 MB in full on the heap); a 128x128 icon is 64 KB and
    // SDL_image's libpng decodes it in 0.07 to 0.21 ms (measured in Node/WASM,
    // audio/menu_home/play/legenda.png, 50 rounds). Through the bridge, on the
    // Samsung 1.4.1, the same icons took 8 to 17 s in the Worker queue, and with
    // them on that path the player showed a white square and the NBC logo in
    // place of an icon — the C/JS bridge does not swap pixels under test
    // (tests/decodefila-tizen.sh), so the remaining suspect is the TV browser's
    // own canvas. Up to 256x256 (IHDR) stays here: no queue, no canvas,
    // no deadline, identical to LG.
    SDL_Surface *s;
    if (n >= 24 && !memcmp(data + 12, "IHDR", 4)) {
      unsigned long w = ((unsigned long)data[16] << 24) | ((unsigned long)data[17] << 16) | ((unsigned long)data[18] << 8) | data[19];
      unsigned long h = ((unsigned long)data[20] << 24) | ((unsigned long)data[21] << 16) | ((unsigned long)data[22] << 8) | data[23];
      if (w > 0 && h > 0 && w <= 256 && h <= 256) {
        SDL_RWops *rw = SDL_RWFromConstMem(data, (int)n);
        s = rw ? IMG_Load_RW(rw, 1) : NULL;
        if (s) { if (widthOriginal) *widthOriginal = s->w; if (heightOriginal) *heightOriginal = s->h; }
        return s;
      }
    }
    // Large: browser first (already downscaled, outside the WASM heap);
    // full-size IMG_Load_RW only when the Worker did not answer.
    s = viaBrowser(data, n, "image/png", largMax, widthOriginal, heightOriginal);
    if (s) return s;
    { SDL_RWops *rw = SDL_RWFromConstMem(data, (int)n);
      s = rw ? IMG_Load_RW(rw, 1) : NULL;
      if (s) { if (widthOriginal) *widthOriginal = s->w; if (heightOriginal) *heightOriginal = s->h; }
      return s; }
  }
  if (!memcmp(data, "RIFF", 4) && !memcmp(data + 8, "WEBP", 4))
    return viaBrowser(data, n, "image/webp", largMax, widthOriginal, heightOriginal);
  // GIF: THE FIRST FRAME, STILL (24/09/2026). Tizen's SDL_image does not read
  // GIF ("Unsupported image format", magic 47494638): the .gif profile photo
  // out of focus showed only the initial, and the cache retried on every
  // backoff (records 2340/2351: the same 3.4 MB GIF read and refused every 3 s).
  // createImageBitmap on an animated GIF returns the first frame; and that is
  // what stays when gif.c does not animate (out of focus, or over the RAM budget).
  if (!memcmp(data, "GIF8", 4))
    return viaBrowser(data, n, "image/gif", largMax, widthOriginal, heightOriginal);
  return NULL;   // the rest: the usual IMG_Load
}

SDL_Surface *jpeg_fast_load(const char *path_str, int largMax,
                                  int *widthOriginal, int *heightOriginal) {
  FILE *f; long n; unsigned char *data; SDL_Surface *s;
  if (widthOriginal) *widthOriginal = 0;
  if (heightOriginal) *heightOriginal = 0;
  if (!path_str) return NULL;
  f = fopen(path_str, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); n = ftell(f); rewind(f);
  if (n < 16 || n > 32L * 1024 * 1024) { fclose(f); return NULL; }
  data = malloc((size_t)n);
  if (!data || fread(data, 1, (size_t)n, f) != (size_t)n) { free(data); fclose(f); return NULL; }
  fclose(f);
  s = jpeg_fast_load_mem(data, (size_t)n, largMax, widthOriginal, heightOriginal);
  free(data);
  return s;
}
#else

#include <dlfcn.h>
#include <setjmp.h>
#include <pthread.h>
#include <stddef.h>
// THE RIGHT HEADER FOR EACH LIBRARY. On the TV the .so.62 has the 6b layout, and
// the vendored header says JPEG_LIB_VERSION 62; on the Mac the brew libjpeg is
// API 8 and the header is brew's own. Swapping one for the other gives
// "Wrong JPEG library version" in jpeg_CreateDecompress — which this module
// catches and answers with NULL, without bringing anything down.
#ifdef __APPLE__
#include <jpeglib.h>
#else
#include "vendor/jpeg62/jpeglib.h"
#endif

typedef struct jpeg_error_mgr *(*FnStdError)(struct jpeg_error_mgr *);
typedef void (*FnCreate)(j_decompress_ptr, int, size_t);
typedef void (*FnStdioSrc)(j_decompress_ptr, FILE *);
typedef int  (*FnReadHeader)(j_decompress_ptr, boolean);
typedef boolean (*FnStart)(j_decompress_ptr);
typedef JDIMENSION (*FnScanlines)(j_decompress_ptr, JSAMPARRAY, JDIMENSION);
typedef boolean (*FnFinish)(j_decompress_ptr);
typedef void (*FnDestroy)(j_decompress_ptr);
typedef void (*FnCalc)(j_decompress_ptr);

static struct {
  void *h;
  FnStdError stdError; FnCreate create; FnStdioSrc stdioSrc; FnReadHeader readHeader;
  FnStart start; FnScanlines scanlines; FnFinish finish; FnDestroy destroy; FnCalc calc;
  int tried, ok;
} lib;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static void *sym(const char *n) { return lib.h ? dlsym(lib.h, n) : NULL; }

static int open_(void) {
  pthread_mutex_lock(&lock);
  if (!lib.tried) {
    static const char *NAMES[] = {
#ifdef __APPLE__
      "/opt/homebrew/lib/libjpeg.8.dylib", "libjpeg.8.dylib", "libjpeg.dylib",
#else
      "libjpeg.so.62", "/usr/lib/libjpeg.so.62",
#endif
      NULL };
    int i;
    lib.tried = 1;
    for (i = 0; NAMES[i] && !lib.h; i++) lib.h = dlopen(NAMES[i], RTLD_NOW | RTLD_LOCAL);
    if (lib.h) {
      lib.stdError   = (FnStdError)sym("jpeg_std_error");
      lib.create     = (FnCreate)sym("jpeg_CreateDecompress");
      lib.stdioSrc   = (FnStdioSrc)sym("jpeg_stdio_src");
      lib.readHeader = (FnReadHeader)sym("jpeg_read_header");
      lib.start      = (FnStart)sym("jpeg_start_decompress");
      lib.scanlines  = (FnScanlines)sym("jpeg_read_scanlines");
      lib.finish     = (FnFinish)sym("jpeg_finish_decompress");
      lib.destroy    = (FnDestroy)sym("jpeg_destroy_decompress");
      lib.calc       = (FnCalc)sym("jpeg_calc_output_dimensions");
      lib.ok = lib.stdError && lib.create && lib.stdioSrc && lib.readHeader &&
               lib.start && lib.scanlines && lib.finish && lib.destroy && lib.calc;
    }
    printf("[jpeg] scaled decode: %s\n", lib.ok ? "system libjpeg opened" : "no libjpeg, using IMG_Load");
    fflush(stdout);
  }
  pthread_mutex_unlock(&lock);
  return lib.ok;
}

// A libjpeg ERROR IS A longjmp, as the manual says: error_exit must not return.
// The jmp_buf lives with the cinfo, one per decode, so two decode threads do
// not trample each other.
typedef struct { struct jpeg_error_mgr pub; jmp_buf jump; } ErrorJump;
static void errorLeaves(j_common_ptr cinfo) {
  ErrorJump *e = (ErrorJump *)cinfo->err;
  // The message goes to the log once per file: it is the only clue that an
  // artwork fell onto the slow path. No credential at all in an artwork url.
  { char msg[JMSG_LENGTH_MAX];
    (*cinfo->err->format_message)(cinfo, msg);
    printf("[jpeg] %s\n", msg); fflush(stdout); }
  longjmp(e->jump, 1);
}
static void noOut(j_common_ptr cinfo) { (void)cinfo; }   // avisos: silencio

static SDL_Surface *loadOfFILE(FILE *f, int largMax,
                                   int *widthOriginal, int *heightOriginal) {
  struct jpeg_decompress_struct cinfo;
  ErrorJump error;
  SDL_Surface * volatile s = NULL;   /* volatile: sobrevive ao longjmp */
  unsigned char magic[2];
  // Only JPEG gets in: PNG and WebP keep going through the usual readers.
  if (fread(magic, 1, 2, f) != 2 || magic[0] != 0xFF || magic[1] != 0xD8) { fclose(f); return NULL; }
  rewind(f);

  memset(&cinfo, 0, sizeof cinfo);
  cinfo.err = lib.stdError(&error.pub);
  error.pub.error_exit = errorLeaves;
  error.pub.output_message = noOut;
  if (setjmp(error.jump)) {
    lib.destroy(&cinfo);
    fclose(f);
    if (s) SDL_FreeSurface(s);
    return NULL;
  }
  lib.create(&cinfo, JPEG_LIB_VERSION, sizeof(struct jpeg_decompress_struct));
  lib.stdioSrc(&cinfo, f);
  lib.readHeader(&cinfo, TRUE);
  if (widthOriginal) *widthOriginal = (int)cinfo.image_width;
  if (heightOriginal) *heightOriginal = (int)cinfo.image_height;

  // THE LARGEST REDUCTION THAT STILL COVERS THE REQUEST: 1/2 while the half is >=
  // largMax, and so on up to 1/8. A 1920 requested at 736 comes out 960; requested
  // at 1920 it comes out whole; a 500 requested at 256 comes out whole (250 would not cover).
  cinfo.scale_num = 1; cinfo.scale_denom = 1;
  while (cinfo.scale_denom < 8 &&
         (int)((cinfo.image_width + cinfo.scale_denom * 2 - 1) / (cinfo.scale_denom * 2)) >= largMax)
    cinfo.scale_denom *= 2;
  // R,G,B,A bytes in memory = SDL_PIXELFORMAT_ABGR8888, the format of every app
  // texture: nothing to convert afterwards. JCS_EXT_RGBA has existed in turbo
  // since 1.1 — the TV's .so.62 is 1.5.
  cinfo.out_color_space = JCS_EXT_RGBA;
  // Cheaper where it is not noticed: the fast DCT and simple upsampling cost
  // less and the difference vanishes in artwork that will still be downscaled. At
  // 1:1 scale (the 1920 hero) the usual decode stays, pixel by pixel.
  if (cinfo.scale_denom > 1) { cinfo.dct_method = JDCT_IFAST; cinfo.do_fancy_upsampling = FALSE; }
  lib.calc(&cinfo);

  s = nv_surface(0, (int)cinfo.output_width, (int)cinfo.output_height, 32,
                    SDL_PIXELFORMAT_ABGR8888);
  if (!s) { lib.destroy(&cinfo); fclose(f); return NULL; }
  lib.start(&cinfo);
  if (cinfo.output_components != 4) {   // the library refused RGBA: do not risk it
    lib.destroy(&cinfo); fclose(f); SDL_FreeSurface(s); return NULL;
  }
  while (cinfo.output_scanline < cinfo.output_height) {
    JSAMPROW line = (JSAMPROW)((unsigned char *)s->pixels + (size_t)cinfo.output_scanline * (size_t)s->pitch);
    lib.scanlines(&cinfo, &line, 1);
  }
  lib.finish(&cinfo);
  lib.destroy(&cinfo);
  fclose(f);
  return s;
}

SDL_Surface *jpeg_fast_load(const char *path_str, int largMax,
                                  int *widthOriginal, int *heightOriginal) {
  FILE *f;
  if (widthOriginal) *widthOriginal = 0;
  if (heightOriginal) *heightOriginal = 0;
  if (!path_str || largMax < 1) return NULL;
  if (!open_()) return NULL;
  f = fopen(path_str, "rb");
  if (!f) return NULL;
  return loadOfFILE(f, largMax, widthOriginal, heightOriginal);
}

// THE DOWNLOAD BYTES, WITHOUT GOING THROUGH THE DISK (22/09/2026). On LG the
// network thread now hands the body to the decode right away and the cache write
// goes to a background thread (tex_cache.c, queueGrav). fmemopen and not
// jpeg_mem_src: the TV's .so.62 is ABI 6b, where jpeg_mem_src is not guaranteed;
// the usual stdio_src reads from the memory FILE just as it reads from the file.
// JPEG only: PNG and WebP have their own in-memory readers (IMG_Load_RW,
// webp_load_larg_mem).
SDL_Surface *jpeg_fast_load_mem(const unsigned char *data, size_t n, int largMax,
                                      int *widthOriginal, int *heightOriginal) {
  FILE *f;
  if (widthOriginal) *widthOriginal = 0;
  if (heightOriginal) *heightOriginal = 0;
  if (!data || n < 16 || largMax < 1 || data[0] != 0xFF || data[1] != 0xD8) return NULL;
  if (!open_()) return NULL;
  f = fmemopen((void *)data, n, "rb");
  if (!f) return NULL;
  return loadOfFILE(f, largMax, widthOriginal, heightOriginal);
}
#endif
