#ifndef NV_SDLCOMPAT_H
#define NV_SDLCOMPAT_H

#include <SDL2/SDL.h>

/*
 * 32-bit surface in a named pixel format, without
 * SDL_CreateRGBSurfaceWithFormat.
 *
 * WHY THIS EXISTS. Comparing the undefined symbols of the ARM binary against
 * the webosbrew retail firmware dumps (dev-toolbox-cli, common/data),
 * taking the C9 as the baseline because it is where the app provably runs, of
 * the 199 entries exactly ONE is not exported by the older TVs:
 *
 *   webOS 3.4.0 (2016, W16N)  missing SDL_CreateRGBSurfaceWithFormat
 *   webOS 3.9.2 (2017, W17H)  missing SDL_CreateRGBSurfaceWithFormat
 *   webOS 2.2.3 (2015, W15M)  missing SDL_CreateRGBSurfaceWithFormat
 *   webOS 4.10.0 (2019, W19P) nothing missing
 *
 * It arrived in SDL 2.0.5. webOS 3.4 ships 2.0.2, 3.9 ships 2.0.4, and the
 * C9 ships a 2.0.4 that LG evidently patched, because it exports the symbol.
 * A single symbol was the whole distance between this binary and a 2016 TV.
 *
 * The path below exists since SDL 2.0.0 and is present in the three older
 * dumps. It replaces the three call sites UNCONDITIONALLY, and not behind a
 * dlsym, on purpose: that way the C9 exercises exactly the same code the old
 * TV will run, instead of leaving a branch that only exists where nobody
 * can test it.
 *
 * SDL_PixelFormatEnumToMasks instead of hand-written masks: ABGR8888 has a
 * different byte order depending on endianness, and SDL already knows the answer.
 */
static SDL_INLINE SDL_Surface *nv_superficie(Uint32 bandeiras, int w, int h, int bits,
                                             Uint32 formato) {
  int profundidade = 0;
  Uint32 rm = 0, gm = 0, bm = 0, am = 0;
  if (!SDL_PixelFormatEnumToMasks(formato, &profundidade, &rm, &gm, &bm, &am)) {
    return NULL;
  }
  (void)bits; /* kept in the signature to match the call sites */
  return SDL_CreateRGBSurface(bandeiras, w, h, profundidade, rm, gm, bm, am);
}


/*
 * HARDENING OF THE SHARED PIXEL FORMATS — the fix for the crash in
 * issue #65 ("the app closes by itself after a while on the home / at the end
 * of the row / when the TV enters the screensaver").
 *
 * WHAT THE CORE SHOWED (C9, 19/09/2026 01:26, build e673b39): SIGABRT with
 * "free(): invalid pointer" inside SDL_FreeSurface, called by
 * tex_bombear on the main thread, with two decode threads inside tex_reduzir
 * at the same instant. The surface already had refcount 0 and the invalid
 * pointer pointed into the malloc_state of a thread arena.
 *
 * THE CAUSE IS NOT OURS AND IS NOT NEW: in SDL 2.0.x, SDL_AllocFormat and
 * SDL_FreeFormat keep a global list of SHARED SDL_PixelFormat
 * (one per non-indexed enum) and their refcount is ++ and -- WITHOUT a lock or
 * atomics (libsdl-org/SDL issue #2475, "SDL_FreeSurface is NOT thread safe",
 * fixed only in 2.0.22). Every surface created or freed — IMG_Load,
 * SDL_CreateRGBSurface, SDL_ConvertSurfaceFormat, SDL_ConvertPixels (which creates
 * two surfaces internally), TTF_Render*, SDL_FreeSurface — goes through
 * that counter. Here THREE threads do this: two decode threads and the
 * main one. An increment is lost, the counter reaches zero with the structure
 * still in use, SDL_FreeFormat frees it and takes it off the list, and the next
 * SDL_FreeSurface walks over freed memory. The C9 ships SDL 2.0.4.
 *
 * It is the same pattern as the unexplained crash of 03/09 ("refcount decrement
 * followed by free" in libSDL2, recorded in memory as open).
 *
 * THE FIX: ask for each format once, on the main thread, BEFORE any thread
 * exists, and add 2^28 to the refcount. A ++/-- race shifts the
 * counter by units; with this cushion it never reaches zero, and
 * SDL_FreeFormat never frees nor removes from the list a structure that another thread
 * is using. Indexed formats (palette) are not in the list — each
 * surface has its own — and stay as they are. Serializing everything with a lock of
 * our own would be the alternative, and would cost holding the draw thread while a
 * 2 s decode runs; this costs zero per frame.
 *
 * It holds on any SDL: in a version with the lock (2.0.22+) it is just a
 * high refcount that nobody reads.
 */
static SDL_INLINE void nv_blindar_formatos(void) {
  static const Uint32 fmts[] = {
    SDL_PIXELFORMAT_RGB332,   SDL_PIXELFORMAT_RGB444,   SDL_PIXELFORMAT_RGB555,
    SDL_PIXELFORMAT_BGR555,   SDL_PIXELFORMAT_ARGB4444, SDL_PIXELFORMAT_RGBA4444,
    SDL_PIXELFORMAT_ABGR4444, SDL_PIXELFORMAT_BGRA4444, SDL_PIXELFORMAT_ARGB1555,
    SDL_PIXELFORMAT_RGBA5551, SDL_PIXELFORMAT_ABGR1555, SDL_PIXELFORMAT_BGRA5551,
    SDL_PIXELFORMAT_RGB565,   SDL_PIXELFORMAT_BGR565,   SDL_PIXELFORMAT_RGB24,
    SDL_PIXELFORMAT_BGR24,    SDL_PIXELFORMAT_RGB888,   SDL_PIXELFORMAT_RGBX8888,
    SDL_PIXELFORMAT_BGR888,   SDL_PIXELFORMAT_BGRX8888, SDL_PIXELFORMAT_ARGB8888,
    SDL_PIXELFORMAT_RGBA8888, SDL_PIXELFORMAT_ABGR8888, SDL_PIXELFORMAT_BGRA8888,
    SDL_PIXELFORMAT_ARGB2101010,
  };
  size_t i;
  for (i = 0; i < sizeof fmts / sizeof fmts[0]; i++) {
    SDL_PixelFormat *f = SDL_AllocFormat(fmts[i]);
    if (f) f->refcount += 1 << 28;   /* never returned: it is the cushion */
  }
}

#endif
